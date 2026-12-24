#pragma once
// Portable cell events and hit policies keep curses out of the editor and tests.
#include <cstdint>
#include <optional>

namespace ep::ui {
// Only held-button motion is requested; wheel directions have their own kinds.
enum class MouseKind { Press, Release, Move, WheelUp, WheelDown };
// One event uses screen cells, with no library-specific button bits.
struct MouseEvent {
    MouseKind kind = MouseKind::Move; // Distinguish gestures without querying the driver.
    int row = 0, column = 0; // Screen cell, counted from zero.
    int button = 0; // One is the primary button; zero means no button.
    bool shift = false; // Extend selection when the terminal supplies this modifier.
    bool double_click = false; // Computed from presses without delaying single clicks.
};
// Half-open rectangles are shared by painting and hit testing.
struct MouseRect {
    int top = 0, left = 0, height = 0, width = 0; // Cell bounds, excluding shadows.
    // Empty controls never receive input.
    bool contains(int row, int column) const;
};
// Pair presses only when no drag has intervened.
class MouseClicks {
public:
    // Time is supplied so boundary cases can be tested without sleeping.
    MouseEvent apply(MouseEvent event, uint64_t milliseconds);
    // Forget gestures when mouse capture changes.
    void reset();
private:
    std::optional<MouseEvent> previous_; // Last eligible press, including its cell and button.
    uint64_t pressed_at_ = 0; // Monotonic time of that press.
};
// Buttons activate only on a matching release, never on an outside click.
class MouseButton {
public:
    // The caller supplies its current hit, or -1 outside any control.
    int update(const MouseEvent& event, int hit);
private:
    int pressed_ = -1; // Control which owns the current press.
};
// A scrollbar uses exactly the thumb metrics used for its drawing.
class MouseScroll {
public:
    // Return the new first item, retaining the grab point while dragging.
    int update(const MouseEvent& event, MouseRect bounds, bool vertical,
               int total, int visible, int first);
private:
    int grab_ = -1; // Offset within the marker; -1 means no drag.
};
// Read only after KEY_MOUSE, so ordinary keys never ask the mouse driver.
std::optional<MouseEvent> read_mouse();
// Change terminal ownership immediately, including when Preferences disables it.
void enable_mouse(bool enabled);
// Give mouse modes back on normal exit and C++ unwinding.
class MouseSession {
public:
    // Capture starts after curses has initialized the terminal.
    explicit MouseSession(bool enabled);
    // Release before curses tears down its screen.
    ~MouseSession();
};
}
