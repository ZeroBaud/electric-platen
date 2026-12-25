#include "ui/mouse.hpp"
#include "ui/curses.hpp"
#include "ui/appearance.hpp"
#include <algorithm>

namespace ep::ui {
// One decoder belongs to the terminal, including across nested boxes.
static MouseClicks clicks;

bool MouseRect::contains(int row, int column) const {
    return row >= top && column >= left && row - top < height && column - left < width;
}
void MouseClicks::reset() { previous_.reset(); }
MouseEvent MouseClicks::apply(MouseEvent event, uint64_t milliseconds) {
    if ((event.kind == MouseKind::Move || event.kind == MouseKind::Release) && previous_ &&
        (event.row != previous_->row || event.column != previous_->column)) reset();
    if (event.kind == MouseKind::Press) {
        event.double_click = previous_ && milliseconds >= pressed_at_ && milliseconds - pressed_at_ <= 400 &&
            event.row == previous_->row && event.column == previous_->column && event.button == previous_->button;
        if (event.double_click) reset();
        else previous_ = event;
        pressed_at_ = milliseconds;
    }
    if (event.kind == MouseKind::WheelUp || event.kind == MouseKind::WheelDown) reset();
    return event;
}
int MouseButton::update(const MouseEvent& event, int hit) {
    if (event.button != 1) return -1;
    if (event.kind == MouseKind::Press) pressed_ = hit;
    if (event.kind != MouseKind::Release) return -1;
    const int activated = pressed_ == hit ? hit : -1;
    pressed_ = -1;
    return activated;
}
int MouseScroll::update(const MouseEvent& event, MouseRect bounds, bool vertical,
                        int total, int visible, int first) {
    const int maximum = std::max(0, total - visible);
    const int length = vertical ? bounds.height : bounds.width;
    const int cell = vertical ? event.row - bounds.top : event.column - bounds.left;
    const bool inside = bounds.contains(event.row, event.column);
    const auto thumb = scroll_thumb(total, visible, first, std::max(0, length - 2));
    if (event.kind == MouseKind::Release) { grab_ = -1; return first; }
    if (inside && (event.kind == MouseKind::WheelUp || event.kind == MouseKind::WheelDown))
        return std::clamp(first + (event.kind == MouseKind::WheelUp ? -3 : 3), 0, maximum);
    if (event.button != 1 || length < 3) return first;
    if (event.kind == MouseKind::Move && grab_ >= 0) {
        const int travel = length - 2 - thumb.length;
        return travel > 0 ? static_cast<int>(static_cast<int64_t>(std::clamp(cell - 1 - grab_, 0, travel)) * maximum / travel) : 0;
    }
    if (!inside || event.kind != MouseKind::Press) return first;
    if (cell == 0) return std::max(0, first - 1);
    if (cell == length - 1) return std::min(maximum, first + 1);
    if (cell >= thumb.offset + 1 && cell < thumb.offset + 1 + thumb.length) {
        grab_ = cell - thumb.offset - 1;
        return first;
    }
    return std::clamp(first + (cell <= thumb.offset ? -visible : visible), 0, maximum);
}
std::optional<MouseEvent> read_mouse() {
    auto event = terminal_mouse_event();
    if (!event) return {};
    return clicks.apply(*event, terminal_mouse_milliseconds());
}
void enable_mouse(bool enabled) { clicks.reset(); terminal_mouse_enable(enabled); }
MouseSession::MouseSession(bool enabled) { enable_mouse(enabled); }
MouseSession::~MouseSession() { enable_mouse(false); }
}
