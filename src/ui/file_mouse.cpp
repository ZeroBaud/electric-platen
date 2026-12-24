#include "ui/file_mouse.hpp"
namespace ep::ui {
FileMouseResult FileMouse::update(const MouseEvent& event, const FileMouseAreas& areas,
                                  const std::array<int,2>& counts, int& folder_scroll, int& file_scroll) {
    FileMouseResult result;
    int hit = -1, item = -1;
    if (areas.name.contains(event.row,event.column)) hit = NameFocus;
    bool on_bar = false;
    for (size_t list=0;list<areas.lists.size();++list) {
        const auto area = areas.lists[list];
        auto& scroll = list == 0 ? folder_scroll : file_scroll;
        const MouseRect bounds{area.top,area.left+area.width-1,area.height,1};
        auto adjusted = event;
        const bool wheel = event.kind == MouseKind::WheelUp || event.kind == MouseKind::WheelDown;
        if (area.contains(event.row,event.column)) {
            if (wheel) adjusted.column = bounds.left;
            const int picked = scroll+event.row-area.top;
            if (picked < counts[list]) { hit = list == 0 ? FolderFocus : FilesFocus; item = picked; }
        }
        const int next = bars_[list].update(adjusted,bounds,true,counts[list],area.height,scroll);
        result.scrolled = result.scrolled || next != scroll;
        scroll = next;
        on_bar = on_bar || (counts[list] > area.height && bounds.contains(event.row,event.column));
    }
    if (event.kind == MouseKind::WheelUp || event.kind == MouseKind::WheelDown || on_bar) return result;
    for (size_t choice=0;choice<areas.types.size();++choice)
        if (areas.types[choice].contains(event.row,event.column)) { hit = TypeFocus; item = static_cast<int>(choice); }
    for (size_t button=0;button<areas.buttons.size();++button)
        if (areas.buttons[button].contains(event.row,event.column)) hit = OkFocus+static_cast<int>(button);
    if (event.kind == MouseKind::Press) double_pick_ = event.double_click;
    // List rows, not merely whole lists, must own their matching release.
    const int identity = hit == FolderFocus || hit == FilesFocus ? 100+item*2+(hit-FolderFocus) :
        hit == TypeFocus ? 1000000+item : hit;
    if (capture_.update(event,identity) < 0) return result;
    result.control = hit;
    result.item = item;
    result.field_column = event.column-areas.name.left;
    result.accept = hit >= OkFocus || ((hit == FolderFocus || hit == FilesFocus) && double_pick_);
    return result;
}
}
