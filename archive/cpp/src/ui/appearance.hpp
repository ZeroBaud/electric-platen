#pragma once
// Screen-independent measurements and glyph fallbacks keep every control consistent.
#include <algorithm>
#include <array>
#include <chrono>
#include <ctime>
#include <string>
#include "core/utf8.hpp"
#include "core/settings.hpp"

namespace ep::ui {
// All new Unicode furniture has an explicit CP437 substitute for DOS screens.
enum class Symbol { KnobLeft, KnobRight, RulerTick, CarriageMarker, MiddleDot, Copyright, LeftEdge, RightEdge, Bottom, Top, HalfLower, HalfUpper, RadioOn, RadioOff, Step, Ellipsis, Check, Folder, Place, Up, Home, BorderSingle, BorderDouble, BorderBlock, BorderSide, BorderDoubleSide, BorderTopLeft, BorderTopRight, BorderBottomLeft, BorderBottomRight, BorderDoubleTopLeft, BorderDoubleTopRight, BorderDoubleBottomLeft, BorderDoubleBottomRight, MenuMark, ShadeLight, ShadeMedium, ShadeDark, AlignLeft, AlignCenter, AlignRight, AlignJustified, BorderJoinsBelow, BorderJoinsAbove, BorderDoubleJoinsBelow, BorderDoubleJoinsAbove };
// Choose a glyph without asking the terminal to render unsupported characters.
inline std::string symbol(Symbol kind, bool dos =
#if defined(__DJGPP__) || defined(__MSDOS__)
true
#else
false
#endif
) {
    constexpr std::array<const char*, 46> unicode = {"▐", "▌", "┴", "▲", "·", "©", "▏", "▕", "▁", "▔", "▄", "▀", "◉", "○", "▸", "…", "√", "▪", "◊", "↑", "⌂", "─", "═", "█", "│", "║", "┌", "┐", "└", "┘", "╔", "╗", "╚", "╝", "•", "░", "▒", "▓", "◄", "↔", "►", "≡", "┬", "┴", "╤", "╧"};
    constexpr std::array<const char*, 46> cp437 = {"▐", "▌", "┴", "▲", "·", "C", "│", "│", "─", "─", "▄", "▀", "●", "○", ">", "...", "√", "■", "♦", "↑", "⌂", "─", "═", "█", "│", "║", "┌", "┐", "└", "┘", "╔", "╗", "╚", "╝", "•", "░", "▒", "▓", "◄", "↔", "►", "≡", "┬", "┴", "╤", "╧"};
    return (dos ? cp437 : unicode)[static_cast<size_t>(kind)];
}
// Negative scheme identifiers are headings, never choices for keyboard navigation.
inline std::vector<std::pair<std::string, int>> scheme_list_entries() {
    std::vector<std::pair<std::string, int>> entries;
    std::string_view previous;
    for (int scheme = 0; scheme < kColorSchemeCount; ++scheme) {
        if (scheme_group(scheme) != previous) {
            previous = scheme_group(scheme);
            entries.push_back({std::string(previous), -1});
        }
        entries.push_back({std::string(scheme_name(scheme)), scheme});
    }
    return entries;
}
// A thumb describes visible content, rather than the cursor within it.
struct ScrollThumb {
    int offset; // Track cells preceding the visible range.
    int length; // Zero means all content fits and the track has no thumb.
};
// Round the thumb size up and map both endpoints exactly to the track ends.
inline ScrollThumb scroll_thumb(int total, int visible, int first, int track) {
    if (total <= visible || track <= 0 || visible <= 0) return {0, 0};
    const int length = std::clamp(static_cast<int>((static_cast<long long>(track) * visible + total - 1) / total), 1, track);
    return {static_cast<int>(static_cast<long long>(std::clamp(first, 0, total-visible)) * (track-length) / (total-visible)), length};
}
// Centre the page inside available text cells; narrow screens keep their full viewport.
inline int page_inset(int available, int page) { return std::max(0, (available - page) / 2); }
// Shorten names by code points, retaining valid UTF-8 and a visible ellipsis.
inline std::string shortened_name(const std::string& name, int cells, bool tail = false) {
    auto letters = from_utf8(name);
    if (cells <= 0) return {};
    if (static_cast<int>(letters.size()) <= cells) return name;
    const auto mark = from_utf8(symbol(Symbol::Ellipsis));
    if (cells < static_cast<int>(mark.size())) return std::string(static_cast<size_t>(cells), '.');
    const int kept = std::max(0, cells - static_cast<int>(mark.size()));
    return to_utf8(tail ? mark + letters.substr(letters.size()-kept) : letters.substr(0, kept) + mark);
}
// Binary units remain compact enough for a narrow file list.
inline std::string file_size_label(std::uintmax_t bytes) {
    if (bytes < 1024) return std::to_string(bytes) + " B";
    if (bytes < 1024*1024) return std::to_string(bytes/1024 + (bytes%1024 != 0)) + " K";
    return std::to_string(bytes/(1024*1024) + (bytes%(1024*1024) != 0)) + " M";
}
// Compare local civil days, so daylight-saving transitions still say Yesterday.
inline std::string file_date_label(std::time_t changed, std::time_t now) {
    const auto changed_day = *std::localtime(&changed);
    const auto today = *std::localtime(&now);
    auto previous = today;
    previous.tm_mday -= 1;
    previous.tm_isdst = -1;
    std::mktime(&previous);
    if (changed_day.tm_year == today.tm_year && changed_day.tm_yday == today.tm_yday) return "Today";
    if (changed_day.tm_year == previous.tm_year && changed_day.tm_yday == previous.tm_yday) return "Yesterday";
    constexpr const char* months[] = {"Jan","Feb","Mar","Apr","May","Jun","Jul","Aug","Sep","Oct","Nov","Dec"};
    std::string label = std::string(months[changed_day.tm_mon]) + " " + std::to_string(changed_day.tm_mday);
    if (changed_day.tm_year != today.tm_year) label += " " + std::to_string(changed_day.tm_year+1900);
    return label;
}
} // namespace ep::ui
