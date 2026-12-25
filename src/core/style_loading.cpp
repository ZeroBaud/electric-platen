// Resolve portable and DOS sheet names only when opening a document, never while typing.
#include "core/editor.hpp"
#include "core/file_browser.hpp"
#include "core/style_sheet.hpp"
#include "core/textio.hpp"

#include <filesystem>
#include <memory>

namespace ep {
namespace {
// Try exact spelling first, then match every path component without regard to ASCII case.
std::optional<std::filesystem::path> existing_sheet(const std::filesystem::path& name) {
    namespace fs = std::filesystem;
    std::error_code error;
    if (fs::is_regular_file(name, error)) return name;
    fs::path matched = name.root_path();
    for (const auto& component : name.relative_path()) {
        if (component == "." || component == "..") { matched /= component; continue; }
        const fs::path exact = matched / component;
        if (fs::exists(exact, error)) { matched = exact; continue; }
        std::vector<std::string> matches;
        error.clear();
        fs::directory_iterator entries(matched.empty() ? fs::path(".") : matched, error);
        if (error) return {};
        for (const auto& entry : entries)
            if (folded_name(entry.path().filename().string()) == folded_name(component.string()))
                matches.push_back(entry.path().filename().string());
        if (matches.empty()) return {};
        // A case-sensitive host can contain both; use stable spelling if neither is exact.
        sort_file_names(matches);
        matched /= matches.front();
    }
    return fs::is_regular_file(matched, error) ? std::optional<fs::path>(matched) : std::nullopt;
}
} // namespace

// A relative name means beside the document; a sheet of that name in the current folder is only a last resort.
void Editor::load_display_styles() {
    style_warning_.clear();
    const auto& stored_name = word_info_.style_sheet_name;
    if (stored_name.empty()) return;
    std::string portable_name = stored_name;
    std::replace(portable_name.begin(), portable_name.end(), '\\', '/');
    const std::filesystem::path named(portable_name);
    const bool has_drive = portable_name.size() > 1 && std::isalpha(static_cast<unsigned char>(portable_name[0])) && portable_name[1] == ':';
    const std::filesystem::path without_drive(has_drive ? portable_name.substr(2) : portable_name);
    const auto folder = std::filesystem::path(filename_).parent_path();
    const bool relative = !named.is_absolute() && !starts_at_drive(portable_name);
    std::vector<std::filesystem::path> candidates{relative ? folder / without_drive : named, folder / without_drive.filename()};
    // The Normal sheet has a place of its own; one that happens to be in the current folder is not it.
    const bool normal = is_normal_sheet_name(stored_name);
    const bool own_normal = normal && !normal_sheet_path_.empty();
    if (relative && !own_normal) candidates.push_back(named);
    try {
        for (const auto& candidate : candidates) {
            const auto found = existing_sheet(candidate);
            if (!found) continue;
            auto sheet = std::make_shared<StyleSheet>(parse_style_sheet(read_file(found->string())));
            if (!sheet->info.not_understood.empty()) {
                style_warning_ = "Style sheet " + stored_name + ": " + sheet->info.not_understood.front();
                return;
            }
            style_session_ = track_style_sheet(found->string(), sheet);
            document_.display_styles(std::move(sheet));
            return;
        }
        if (own_normal) {
            auto sheet = read_normal_sheet();
            style_session_ = track_style_sheet(normal_sheet_path_, sheet);
            document_.display_styles(std::move(sheet));
            return;
        }
        if (!normal)
            style_warning_ = "Missing style sheet: " + stored_name;
    } catch (const std::exception& error) {
        style_warning_ = "Cannot read style sheet " + stored_name + ": " + error.what();
    }
}
} // namespace ep
