#include "ui/graphic_screen.hpp"

#include <algorithm>
#include <array>
#include <numeric>
#include <vector>

#if !defined(_WIN32) && !defined(__DJGPP__) && !defined(__MSDOS__)
#define EP_SIXEL_TERMINAL 1
#include <sys/ioctl.h>
#include <sys/select.h>
#include <unistd.h>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#endif

#include "ui/curses.hpp"
#include "ui/dos_graphics.hpp"

namespace ep::ui {

// Each character holds a column of six dots of one color; "$" goes back for the next color, "-" to the next six rows.
std::string sixel_data(const PageImage& image, int top, int height) {
    constexpr int band = 6;
    const auto dot = [&](int row, int column) { return image.dots[static_cast<size_t>(row) * static_cast<size_t>(image.width) + static_cast<size_t>(column)]; };
    const int bottom = std::min(top + height, image.height);
    std::string data = "\"1;1;" + std::to_string(image.width) + ';' + std::to_string(bottom - top);
    std::array<bool, 256> named{};
    std::vector<std::string> columns(256); // Of each color in this band.
    for (int row = top; row < bottom; row += band) {
        std::array<bool, 256> used{};
        std::vector<int> colors;
        for (int column = 0; column < image.width; ++column)
            for (int line = row; line < std::min(row + band, bottom); ++line) {
                const auto color = dot(line, column);
                if (!used[color]) {
                    used[color] = true;
                    colors.push_back(color);
                    columns[color].assign(static_cast<size_t>(image.width), '?'); // No dots.
                }
                columns[color][static_cast<size_t>(column)] = static_cast<char>(columns[color][static_cast<size_t>(column)] + (1 << (line - row)));
            }
        bool first = true;
        for (const int color : colors) {
            if (!first) data += '$';
            first = false;
            data += '#' + std::to_string(color);
            if (!named[static_cast<size_t>(color)]) {
                named[static_cast<size_t>(color)] = true;
                const auto shown = page_color(color);
                const auto percent = [&](int shift) { return ';' + std::to_string(((shown >> shift & 255) * 100 + 127) / 255); };
                data += ";2" + percent(16) + percent(8) + percent(0) + '#' + std::to_string(color);
            }
            const auto& dots = columns[static_cast<size_t>(color)];
            const size_t end = dots.find_last_not_of('?') + 1; // Nothing needs sending after the last dot.
            for (size_t at = 0; at < end;) {
                size_t next = at + 1;
                while (next < end && dots[next] == dots[at]) ++next;
                if (next - at > 3) data += '!' + std::to_string(next - at) + dots[at];
                else data.append(next - at, dots[at]);
                at = next;
            }
        }
        data += '-';
    }
    return data;
}

#ifdef EP_SIXEL_TERMINAL
namespace {
void send(const std::string& bytes) {
    size_t sent = 0;
    while (sent < bytes.size()) {
        const auto count = write(STDOUT_FILENO, bytes.data() + sent, bytes.size() - sent);
        if (count > 0) { sent += static_cast<size_t>(count); continue; }
        if (count < 0 && errno == EINTR) continue;
        if (count < 0 && errno == EAGAIN) { fd_set out; FD_ZERO(&out); FD_SET(STDOUT_FILENO, &out); select(STDOUT_FILENO + 1, nullptr, &out, nullptr, nullptr); continue; }
        return;
    }
}

bool waiting(int milliseconds) {
    fd_set in;
    FD_ZERO(&in);
    FD_SET(STDIN_FILENO, &in);
    timeval limit{milliseconds / 1000, milliseconds % 1000 * 1000};
    return select(STDIN_FILENO + 1, &in, nullptr, nullptr, &limit) > 0;
}

// Asks the terminal for the size of a character and for what it can do. Every terminal answers the second.
std::string ask_terminal() {
    send("\033[16t\033[c");
    std::string answer;
    while (answer.size() < 200 && waiting(1500)) {
        char byte = 0;
        if (read(STDIN_FILENO, &byte, 1) != 1) break;
        answer += byte;
        if (byte == 'c' && answer.find("\033[?") != std::string::npos) break;
    }
    return answer;
}

// The numbers in an answer after some mark, up to its last letter.
std::vector<int> numbers_after(const std::string& answer, const std::string& mark) {
    std::vector<int> numbers;
    size_t at = answer.find(mark);
    if (at == std::string::npos) return numbers;
    for (at += mark.size(); at < answer.size() && (answer[at] == ';' || (answer[at] >= '0' && answer[at] <= '9')); ++at) {
        if (answer[at] == ';') { numbers.push_back(0); continue; }
        if (numbers.empty()) numbers.push_back(0);
        numbers.back() = std::min(numbers.back() * 10 + answer[at] - '0', 100000);
    }
    return numbers;
}

// Windows' ssh program says that every window has 640 by 480 dots, whatever its size.
bool made_up(int columns, int rows, int cell_width, int cell_height) {
    return columns > 0 && rows > 0 && 640 / columns == cell_width && 480 / rows == cell_height;
}
constexpr int kUsualWidth = 10, kUsualHeight = 20; // Windows Terminal's for Sixel, whatever its font.

// What tmux knows of the terminal around it. It answers for itself, so that has to be asked separately.
struct Tmux { bool known = false, sixel = false, passes = false; int left = 0, top = 0, columns = 0, rows = 0, width = 0, height = 0; };
Tmux ask_tmux() {
    Tmux tmux;
    FILE* answer = popen("tmux display-message -p -t \"$TMUX_PANE\" '#{pane_left} #{pane_top} #{client_width} #{client_height} "
        "#{client_cell_width} #{client_cell_height} #{status} #{status-position} #{allow-passthrough} #{client_termfeatures}' 2>/dev/null", "r");
    if (!answer) return tmux;
    char status[16] = "", position[16] = "", passes[16] = "", features[400] = "";
    const int count = std::fscanf(answer, "%d %d %d %d %d %d %15s %15s %15s %399s", &tmux.left, &tmux.top, &tmux.columns, &tmux.rows,
        &tmux.width, &tmux.height, status, position, passes, features);
    pclose(answer);
    tmux.known = count == 10;
    tmux.sixel = std::string(features).find("sixel") != std::string::npos;
    tmux.passes = std::string(passes) == "on" || std::string(passes) == "all";
    if (std::string(position) == "top" && std::string(status) != "off") tmux.top += std::string(status) == "on" ? 1 : std::max(1, std::atoi(status));
    return tmux;
}

class SixelScreen : public GraphicScreen {
public:
    SixelScreen(int cell_width, int cell_height, std::optional<Tmux> around) :
        cell_width_(cell_width), cell_height_(cell_height), around_(around) {}
    int width() const override { return std::max(1, COLS) * cell_width_; }
    int height() const override { return std::max(1, std::max(1, LINES - 2) * cell_height_ / 6) * 6; } // Sixel rows are six dots.
    void forget() override { shown_.reset(); }
    bool input_waiting() const override { return waiting(0); }
    void show(const PageImage& image) override {
        if (shown_ && (shown_->width != image.width || shown_->height != image.height)) shown_.reset();
        // Strips that begin both on a row of text and on a row of Sixel.
        const int strip = std::lcm(cell_height_, 6);
        for (int top = 0; top < image.height; top += strip) {
            const int bottom = std::min(top + strip, image.height);
            const auto from = image.dots.begin() + static_cast<std::ptrdiff_t>(top) * image.width;
            const auto to = image.dots.begin() + static_cast<std::ptrdiff_t>(bottom) * image.width;
            if (shown_ && std::equal(from, to, shown_->dots.begin() + static_cast<std::ptrdiff_t>(top) * image.width)) continue;
            const int row = 2 + top / cell_height_ + (around_ ? around_->top : 0), column = 1 + (around_ ? around_->left : 0);
            const std::string data = "\0337\033[" + std::to_string(row) + ';' + std::to_string(column) + "H\033P0;1q" +
                sixel_data(image, top, bottom - top) + "\033\\\0338";
            if (!around_) { send(data); continue; }
            std::string wrapped = "\033Ptmux;"; // tmux then hands it to the terminal as it is.
            for (const char byte : data) { if (byte == '\033') wrapped += byte; wrapped += byte; }
            send(wrapped + "\033\\");
        }
        shown_ = image;
    }

private:
    int cell_width_, cell_height_;
    std::optional<Tmux> around_; // Set when the pictures go past tmux.
    std::optional<PageImage> shown_;
};
}  // namespace
#endif

std::unique_ptr<GraphicScreen> open_graphic_screen(std::string& reason, [[maybe_unused]] const std::string& mode) {
    reason.clear();
#ifdef EP_SIXEL_TERMINAL
    const auto answer = ask_terminal();
    const auto abilities = numbers_after(answer, "\033[?");
    constexpr int sixel = 4;
    if (std::find(abilities.begin() + !abilities.empty(), abilities.end(), sixel) == abilities.end()) {
        reason = "this terminal can't show pictures (Sixel)";
        return nullptr;
    }
    int cell_width = 0, cell_height = 0;
    if (const auto size = numbers_after(answer, "\033[6;"); size.size() >= 2) { cell_height = size[0]; cell_width = size[1]; }
    else {
        winsize window{};
        if (!ioctl(STDOUT_FILENO, TIOCGWINSZ, &window) && window.ws_col && window.ws_row) {
            cell_width = window.ws_xpixel / window.ws_col;
            cell_height = window.ws_ypixel / window.ws_row;
        }
        if (made_up(window.ws_col, window.ws_row, cell_width, cell_height)) cell_width = cell_height = 0;
    }
    std::optional<Tmux> around;
    if (std::getenv("TMUX")) {
        const auto tmux = ask_tmux();
        if (tmux.known && !tmux.sixel) { reason = "the terminal around tmux can't show pictures (Sixel)"; return nullptr; }
        if (tmux.known && made_up(tmux.columns, tmux.rows, tmux.width, tmux.height)) {
            // tmux would shrink the pictures to fit those sizes, so they have to go past it.
            if (!tmux.passes) { reason = "for real pages, type: tmux set -g allow-passthrough on"; return nullptr; }
            around = tmux;
            cell_width = kUsualWidth;
            cell_height = kUsualHeight;
        }
    }
    if (cell_width < 4 || cell_height < 6 || cell_width > 200 || cell_height > 200) { cell_width = kUsualWidth; cell_height = kUsualHeight; }
    return std::make_unique<SixelScreen>(cell_width, cell_height, around);
#else
    const auto modes = video_modes();
    const auto* chosen = choose_video_mode(modes, mode);
    if (!chosen) { reason = "this video card can't show pictures"; return nullptr; }
    try { return open_video_mode(*chosen); }
    catch (const std::exception& error) { reason = error.what(); return nullptr; }
#endif
}

}  // namespace ep::ui
