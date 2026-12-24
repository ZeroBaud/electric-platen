// The start-up picture, which is also the About box.
#include "ui/tui_parts.hpp"

#include <algorithm>
#include <chrono>
#include <string>
#include <vector>

#include "core/splash.hpp"
#include "core/utf8.hpp"

namespace ep::ui {

// Paint with temporary pairs, restoring the editor palette before returning.
void splash(const Palette& palette, const std::string& version, bool animate) {
    const auto sheet = splash_sheet(version);
    const auto colors = splash_colors(palette);
    const bool colored = usable_colors() && !palette.monochrome;
    if (colored && may_load_colors()) {
        // The picture replaces the whole screen, so it may use all sixteen colours itself.
        constexpr int even_weight = 10;
        std::vector<UsedColors> used;
        for (const auto& surface : colors) used.push_back({surface, even_weight, even_weight});
        screen_colors = choose_screen_colors(used, {});
        load_colors(screen_colors);
        colors_matched = true;
    }
    for (size_t surface = 0; surface < colors.size(); ++surface) {
        if (colored && colors_matched) install_pair(static_cast<short>(surface + 1), colors[surface]);
        else if (colored) install_pair(static_cast<short>(surface + 1), display_color(colors[surface], COLORS >= 256 ? 256 : shown_color_count()), true);
    }
    // Every cell is clipped so a resize to a small terminal remains harmless.
    const auto cell = [&](int row, int column, const std::string& glyph, int surface, bool bold = false) {
        if (row < 0 || row >= LINES || column < 0 || column >= COLS) return;
        int attributes = colored ? COLOR_PAIR(surface + 1) : ((surface >= SplashPaper && surface <= SplashSoft) || (surface >= SplashRollerLight && surface <= SplashStrip) ? A_REVERSE : A_NORMAL);
        if (bold) attributes |= A_BOLD;
        attrset(attributes);
        text(row, column, glyph, 1);
    };
    // One paper row, from one column to another, as a single piece of text: quick enough for a 386.
    const auto paper = [&](int screen_row, int left, const SplashStep& step, int row, int from, int to) {
        if (screen_row < 0 || screen_row >= LINES) return;
        from = std::max(from, -left);
        to = std::min({to, COLS - left, kSplashWidth});
        if (from >= to) return;
        std::string shown;
        for (int column = from; column < to; ++column) {
            const char mark = sheet.rows[static_cast<size_t>(row)][static_cast<size_t>(column)];
            const bool visible = row < step.typing || column < step.typed;
            shown += !visible ? " " : mark == '#' ? symbol(Symbol::BorderBlock) : mark == '~' ? symbol(Symbol::MiddleDot) :
                     mark == '@' ? symbol(Symbol::Copyright) : std::string(1, mark);
        }
        const int surface = row < kSplashFirstWord + kSplashLetterHeight ? SplashAccent : row == kSplashCreditRow ? SplashSoft : SplashPaper;
        attrset((colored ? COLOR_PAIR(surface + 1) : A_REVERSE) | (row != kSplashCreditRow ? A_BOLD : A_NORMAL));
        text(screen_row, left + from, shown, to - from);
    };
    // The strip under the roller, with a marker where the carriage stands.
    const auto strip_cell = [&](int ruler_row, int left, int column, int typed) {
        if (typed && column == std::min(typed, kSplashWidth - 1)) {
            cell(ruler_row, left + column, symbol(Symbol::CarriageMarker), SplashMarker, true);
            return;
        }
        std::string mark = " ";
        if (column >= 0 && column < kSplashWidth)
            mark = column && column % 10 == 0 ? std::to_string(column / 10) : column % 5 == 0 ? symbol(Symbol::RulerTick) : symbol(Symbol::MiddleDot);
        cell(ruler_row, left + column, mark, SplashStrip);
    };
    size_t step_index = animate ? 0 : sheet.steps.size() - 1;
    curs_set(0);
    const auto started = std::chrono::steady_clock::now();
    const auto elapsed = [&] {
        return static_cast<long>(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - started).count());
    };
    constexpr int kRollerRows = 3; // Three bands give the cylinder its rounded lighting.
    constexpr int kRollerOverhang = 3; // Roller extends beyond both paper edges.
    constexpr int kKnobOffset = 7; // Four-cell knobs leave the roller unobstructed.
    bool finished = false;
    SplashStep drawn{0, -1, 0, 0}; // What the screen shows; no rows means nothing yet.
    while (!finished) {
        const auto& step = sheet.steps[step_index];
        const int left = (COLS - kSplashWidth) / 2;
        const int roller = std::max(kSplashHeight, (LINES - kSplashHeight - 5) / 2 + kSplashHeight);
        const int ruler_row = roller + kRollerRows;
        if (!drawn.showing) {
            // The desk and the roller stay put, so they are drawn only once.
            attrset(colored ? COLOR_PAIR(SplashDesk + 1) : A_NORMAL);
            for (int row = 0; row < LINES; ++row) mvhline(row, 0, ' ', COLS);
            for (int band = 0; band < kRollerRows; ++band) {
                for (int column = -kRollerOverhang; column < kSplashWidth + kRollerOverhang; ++column)
                    cell(roller + band, left + column, " ", SplashRollerLight + band);
                for (int side : {left - kKnobOffset, left + kSplashWidth + kRollerOverhang})
                    for (int rib = 0; rib < 4; ++rib)
                        cell(roller + band, side + rib, symbol(rib == 0 ? Symbol::KnobLeft : rib == 3 ? Symbol::KnobRight : band == 1 ? Symbol::BorderDoubleSide : Symbol::BorderSide), SplashKnobLight + band);
            }
            for (int column = -kRollerOverhang; column < kSplashWidth + kRollerOverhang; ++column) strip_cell(ruler_row, left, column, step.typed);
        }
        if (step.showing != drawn.showing || step.typing != drawn.typing) {
            // The paper has moved up, or a new line has begun: draw all of it.
            for (int row = 0; row < step.showing; ++row) {
                const int screen_row = roller - step.showing + row;
                paper(screen_row, left, step, row, 0, kSplashWidth);
                if (row > 0) {
                    cell(screen_row, left + kSplashWidth, " ", SplashShadow);
                    cell(screen_row, left + kSplashWidth + 1, " ", SplashShadow);
                }
            }
        } else {
            // Only typing: draw what was typed since the last picture.
            for (int row = std::max(0, step.typing); row < step.showing; ++row)
                paper(roller - step.showing + row, left, step, row, drawn.typed, step.typed);
        }
        if (drawn.showing && step.typed != drawn.typed) {
            strip_cell(ruler_row, left, std::min(drawn.typed, kSplashWidth - 1), step.typed);
            strip_cell(ruler_row, left, std::min(step.typed, kSplashWidth - 1), step.typed);
        }
        if (!animate) {
            // NOTICE requires the attribution; the licence and warranty stay visible too.
            const std::array<std::string, 3> legal = {{"Original author: ZeroBaud. Copyright (C) 2026 ZeroBaud",
                "Free software under GNU GPL version 3 or later; attribution term: see NOTICE.", "There is NO WARRANTY."}};
            for (size_t line = 0; line < legal.size(); ++line) {
                attrset(colored ? COLOR_PAIR(SplashDesk + 1) : A_NORMAL);
                text(LINES - 3 + static_cast<int>(line), std::max(0, (COLS - static_cast<int>(legal[line].size())) / 2), legal[line]);
            }
        }
        drawn = step;
        refresh();
        while (true) {
            // Wait for the next step that is due; drawing may already have used up its time.
            const auto moment = animate ? splash_moment(sheet, elapsed()) : SplashMoment{step_index, 0};
            wint_t key = 0;
            const int status = wait_for_key(&key, !animate ? -1 : moment.step == step_index ? static_cast<int>(moment.remaining) : 0);
            if (status == KEY_CODE_YES && key == KEY_RESIZE) { drawn.showing = 0; break; }
            if (status != ERR) {
                // Only an escape prefix needs a tail; later ordinary typing remains queued.
                if (status == OK && key == 27) {
                    timeout(50);
                    if (get_wch(&key) == OK && (key == '[' || key == 'O')) {
                        while (get_wch(&key) == OK && !(key >= 0x40 && key <= 0x7e)) {}
                    }
                }
                finished = true;
                break;
            }
            if (animate) {
                const size_t due = splash_moment(sheet, elapsed()).step;
                if (due == step_index) continue; // Woken a moment early.
                step_index = due;
                if (step_index >= sheet.steps.size()) finished = true;
                break;
            }
        }
    }
    timeout(-1);
    init_theme(palette);
    clear();
}

}  // namespace ep::ui
