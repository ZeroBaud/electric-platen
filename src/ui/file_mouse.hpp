#pragma once
// File-browser gestures are separate from filesystem navigation and dialog drawing.
#include "ui/mouse.hpp"
#include <array>
#include <vector>
namespace ep::ui {
// Keyboard stops and pointer controls share their visual order.
enum FileFocus { NameFocus, FolderFocus, FilesFocus, TypeFocus, OkFocus, CancelFocus, FileFocusCount };
// Bounds returned by the drawing helpers, excluding their shadows.
struct FileMouseAreas {
    MouseRect name; // Editable cells, without the label.
    std::array<MouseRect,2> lists; // Folder and filename wells, including bars.
    std::vector<MouseRect> types; // Each radio choice includes its marker.
    std::vector<MouseRect> buttons; // Enabled action buttons only.
};
// Pointer policy returns intentions; navigation and field editing stay with the dialog.
struct FileMouseResult {
    int control = -1; // No released control means the dialog stays open.
    int item = -1; // Released list row or radio choice, when applicable.
    int field_column = 0; // Insertion cell relative to the editable name.
    bool accept = false; // Double-click lists and action buttons accept.
    bool scrolled = false; // Only changed list scroll positions need repainting.
};
// One browser owns independent thumb grabs and one button capture.
class FileMouse {
public:
    // Geometry and counts come from the visible browser; no directory is read here.
    FileMouseResult update(const MouseEvent& event, const FileMouseAreas& areas,
                           const std::array<int,2>& counts, int& folder_scroll, int& file_scroll);
private:
    MouseButton capture_; // Match a release to its pressed control or list row.
    std::array<MouseScroll,2> bars_; // Each list retains its own grab offset.
    bool double_pick_ = false; // Remember the second press until its matching release.
};
}
