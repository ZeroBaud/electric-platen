#pragma once
// Filesystem operations and name rules shared by the two file boxes and their tests.
#include <algorithm>
#include <cctype>
#include <filesystem>
#include <string>
#include <vector>

namespace ep {
// Open's choices also cover the two Save As formats.
enum class FileFilter { Documents, Word, Text, All };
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
// Append an ending on acceptance, preserving a document's existing full name.
inline std::filesystem::path accepted_file_path(const std::filesystem::path& path, bool word,
                                               const std::filesystem::path& existing) {
    if (!existing.empty() && path == std::filesystem::absolute(existing).lexically_normal()) return path;
    if (!path.extension().empty()) return path;
    return change_file_ending(path.string(), word, true);
}
// A parent transition remembers the child to highlight after reading the parent.
inline std::pair<std::filesystem::path, std::string> parent_folder(const std::filesystem::path& folder) {
    auto normalized = folder.lexically_normal();
    // A trailing separator must not turn the current folder into its own parent.
    while (normalized != normalized.root_path() && normalized.filename().empty())
        normalized = normalized.parent_path();
    return {normalized.parent_path(), normalized.filename().string()};
}
// Find the child just left in a freshly sorted parent list, defaulting to its first row.
inline int folder_selection(const std::vector<std::string>& folders, const std::string& child) {
    const auto found = std::find(folders.begin(), folders.end(), child);
    return found == folders.end() ? 0 : static_cast<int>(found - folders.begin());
}
// One read yields separate lists; errors leave navigation at its previous location.
struct FolderContents {
    std::vector<std::string> folders;
    std::vector<std::string> files;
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
                contents.files.push_back(name);
        }
        entry.increment(contents.error);
    }
    sort_file_names(contents.folders);
    sort_file_names(contents.files);
    return contents;
}
} // namespace ep
