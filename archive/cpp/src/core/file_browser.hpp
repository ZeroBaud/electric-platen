#pragma once
// Filesystem operations and name rules shared by the two file boxes and their tests.
#include <algorithm>
#include <cctype>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace ep {
// Open's choices also cover the two Save As formats.
enum class FileFilter { Documents, Word, Text, All, Pictures, Styles };
// Fold ASCII endings without changing UTF-8 bytes in names.
inline std::string folded_name(std::string name) {
    for (char& character : name)
        character = static_cast<char>(std::tolower(static_cast<unsigned char>(character)));
    return name;
}
// Break case-insensitive ties by spelling for reproducible lists.
inline void sort_file_names(std::vector<std::string>& names) {
    std::sort(names.begin(), names.end(), [](const auto& first, const auto& second) {
        const auto folded_first = folded_name(first), folded_second = folded_name(second);
        return folded_first == folded_second ? first < second : folded_first < folded_second;
    });
}
// Filters affect the list only, never a name entered by hand.
inline bool matches_file_filter(const std::string& name, FileFilter filter) {
    const auto ending = folded_name(std::filesystem::path(name).extension().string());
    if (filter == FileFilter::Styles) return ending == ".sty";
    if (filter == FileFilter::Pictures) {
        static const char* const endings[] = {".scr", ".pcx", ".tif", ".tiff", ".pic", ".plt", ".hgl", ".eps", ".ps"};
        return std::find(std::begin(endings), std::end(endings), ending) != std::end(endings);
    }
    return filter == FileFilter::All || (ending == ".doc" && filter != FileFilter::Text) ||
           (ending == ".txt" && filter != FileFilter::Word);
}
// Change only known document endings when the user changes format.
inline std::string change_file_ending(const std::string& name, bool word, bool add_missing = false) {
    std::filesystem::path path(name);
    const auto ending = folded_name(path.extension().string());
    if (ending == ".doc" || ending == ".txt" || (add_missing && ending.empty()))
        path.replace_extension(word ? ".DOC" : ".TXT");
    return path.string();
}
// DJGPP's library takes "C:" for an ordinary folder name, unlike the one on Windows.
#if defined(__DJGPP__)
constexpr bool kDriveLettersNeedHelp = true;
#else
constexpr bool kDriveLettersNeedHelp = false;
#endif
// Whether a path begins with a drive's own top folder, such as "C:/".
inline bool starts_at_drive(const std::string& path) {
    return path.size() > 2 && std::isalpha(static_cast<unsigned char>(path[0])) && path[1] == ':' &&
        (path[2] == '/' || path[2] == '\\');
}
// The full path of a file or folder; a path that begins with a drive already is one.
inline std::filesystem::path full_path(const std::filesystem::path& path, bool drive_letters = kDriveLettersNeedHelp) {
    return drive_letters && starts_at_drive(path.string()) ? path : std::filesystem::absolute(path);
}
// The folder holding a file or folder. The top folder keeps its slash: "C:" alone lists nothing.
inline std::filesystem::path containing_folder(const std::filesystem::path& path, bool drive_letters = kDriveLettersNeedHelp) {
    const auto parent = path.parent_path();
    const auto name = parent.string();
    return drive_letters && name.size() == 2 && name[1] == ':' ? std::filesystem::path(name + "/") : parent;
}
// A file's name counted from a folder, or its full path if it is on another drive.
// Worked out from the names alone: std::filesystem::relative always fails on DOS.
inline std::filesystem::path name_from_folder(const std::filesystem::path& file, const std::filesystem::path& folder) {
    const auto whole = full_path(file).lexically_normal();
    auto name = whole.string();
    const auto from = full_path(folder).lexically_normal();
    if (starts_at_drive(name) && starts_at_drive(from.string())) {
        if (folded_name(name.substr(0, 1)) != folded_name(from.string().substr(0, 1))) return whole;
        name[0] = from.string()[0]; // "c:" and "C:" are the same drive.
    }
    const auto relative = std::filesystem::path(name).lexically_relative(from);
    return relative.empty() ? whole : relative;
}
// Whether a folder has nothing above it.
inline bool is_top_folder(const std::filesystem::path& folder, bool drive_letters = kDriveLettersNeedHelp) {
    constexpr size_t top_length = 3; // As in "C:/".
    const auto name = folder.string();
    return folder == folder.root_path() || (drive_letters && name.size() == top_length && starts_at_drive(name));
}
// Append an ending on acceptance, preserving a document's existing full name.
inline std::filesystem::path accepted_file_path(const std::filesystem::path& path, bool word,
                                               const std::filesystem::path& existing) {
    if (!existing.empty() && path == full_path(existing).lexically_normal()) return path;
    if (!path.extension().empty()) return path;
    return change_file_ending(path.string(), word, true);
}
// A parent transition remembers the child to highlight after reading the parent.
inline std::pair<std::filesystem::path, std::string> parent_folder(const std::filesystem::path& folder) {
    auto normalized = folder.lexically_normal();
    // A trailing separator must not turn the current folder into its own parent.
    while (!is_top_folder(normalized) && normalized.filename().empty())
        normalized = normalized.parent_path();
    return {containing_folder(normalized), normalized.filename().string()};
}
// Find the child just left in a freshly sorted parent list, defaulting to its first row.
inline int folder_selection(const std::vector<std::string>& folders, const std::string& child) {
    const auto found = std::find(folders.begin(), folders.end(), child);
    return found == folders.end() ? 0 : static_cast<int>(found - folders.begin());
}
// Metadata belongs only to files discovered in the current folder.
struct FileMetadata {
    std::uintmax_t bytes = 0; // Size from the directory entry, never from a place destination.
    std::filesystem::file_time_type changed{}; // Modification time cached during listing.
    bool size_known = false; // An inaccessible size stays blank rather than guessed.
    bool date_known = false; // An inaccessible date stays blank rather than guessed.
};
// One read yields separate lists; errors leave navigation at its previous location.
struct FolderContents {
    std::vector<std::string> folders;
    std::vector<std::string> files;
    std::map<std::string, FileMetadata> metadata; // Cached alongside names for display without further I/O.
    std::error_code error;
};
// Read only the current folder, excluding hidden names and non-file objects.
inline FolderContents read_folder(const std::filesystem::path& folder, FileFilter filter) {
    FolderContents contents;
    std::filesystem::directory_iterator entry(folder, contents.error), end;
    while (!contents.error && entry != end) {
        const auto name = entry->path().filename().string();
        if (!name.empty() && name.front() != '.') {
            std::error_code kind_error;
            if (entry->is_directory(kind_error)) contents.folders.push_back(name);
            else if (entry->is_regular_file(kind_error) && matches_file_filter(name, filter))
            {
                contents.files.push_back(name);
                FileMetadata metadata;
                metadata.bytes = entry->file_size(kind_error);
                metadata.size_known = !kind_error;
                kind_error.clear();
                metadata.changed = entry->last_write_time(kind_error);
                metadata.date_known = !kind_error;
                contents.metadata.emplace(name, metadata);
            }
        }
        entry.increment(contents.error);
    }
    sort_file_names(contents.folders);
    sort_file_names(contents.files);
    return contents;
}
} // namespace ep
