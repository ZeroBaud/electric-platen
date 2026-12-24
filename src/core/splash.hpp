#pragma once
// The approved sheet and its feed schedule are portable data, independent of curses.
#include <algorithm>
#include <array>
#include <string>
#include <vector>

namespace ep {
inline constexpr int kSplashWidth = 68; // Paper fits between knobs at eighty columns.
inline constexpr int kSplashHeight = 17; // Leaves room for the roller and legal text.
// Named surfaces keep screen code independent of positions in the colour table.
enum SplashSurface { SplashDesk, SplashPaper, SplashAccent, SplashSoft, SplashShadow,
    SplashRollerLight, SplashRoller, SplashRollerDark, SplashKnobLight, SplashKnob,
    SplashKnobDark, SplashStrip, SplashMarker };
inline constexpr int kSplashFirstWord = 1; // Top of the five-row title.
inline constexpr int kSplashSecondWord = 7; // One blank row separates the words.
inline constexpr int kSplashSloganRow = 13; // Slogan follows the title.
inline constexpr int kSplashCreditRow = 15; // Muted credit above the roller.
inline constexpr int kSplashLetterHeight = 5; // All block letters share this height.
inline constexpr char kSplashSlogan[] = "A word processor for people who print";
// A step reveals rows from the bottom and types through one block of the sheet.
struct SplashStep {
    int showing; // Rows above the roller.
    int typing; // First row of the active text block.
    int typed; // Right edge reached by the carriage.
    int milliseconds; // Input timeout before advancing.
};
// Store plain dots so every screen can choose its own block glyph.
struct SplashSheet {
    std::array<std::string, kSplashHeight> rows; // Complete paper contents.
    std::vector<SplashStep> steps; // Feed and typing order, ending with the complete sheet.
};
// Build the sheet from letter shapes rather than terminal drawing commands.
inline SplashSheet splash_sheet(const std::string& version) {
    SplashSheet sheet;
    for (auto& row : sheet.rows) row.assign(kSplashWidth, ' ');
    constexpr const char* alphabet = "ELCT RIPAN";
    constexpr std::array<std::array<const char*, 5>, 10> letters = {{
        {{"######", "##    ", "##### ", "##    ", "######"}},
        {{"##    ", "##    ", "##    ", "##    ", "######"}},
        {{" #####", "##    ", "##    ", "##    ", " #####"}},
        {{"######", "  ##  ", "  ##  ", "  ##  ", "  ##  "}},
        {{"", "", "", "", ""}},
        {{"##### ", "##  ##", "##### ", "## ## ", "##  ##"}},
        {{"##", "##", "##", "##", "##"}},
        {{"##### ", "##  ##", "##### ", "##    ", "##    "}},
        {{" #### ", "##  ##", "######", "##  ##", "##  ##"}},
        {{"##  ##", "### ##", "######", "## ###", "##  ##"}}
    }};
    sheet.steps.push_back({1, 0, 0, 120});
    int showing = 1;
    // Feeding always precedes typing, keeping new marks above the roller.
    const auto feed = [&](int top, int height) {
        while (showing < top + height) {
            showing = std::min(top + height, showing + 2);
            sheet.steps.push_back({showing, top, 0, 30});
        }
    };
    // Centre each word using its actual narrow-I width.
    const auto word = [&](int top, const std::string& name) {
        int width = -2;
        for (char letter : name) width += letter == 'I' ? 4 : 8;
        int column = (kSplashWidth - width) / 2;
        feed(top, kSplashLetterHeight);
        for (char letter : name) {
            const auto index = std::string(alphabet).find(letter);
            for (int row = 0; row < kSplashLetterHeight; ++row)
                sheet.rows[top + row].replace(column, std::string(letters[index][row]).size(), letters[index][row]);
            column += letter == 'I' ? 4 : 8;
            sheet.steps.push_back({showing, top, column - 2, 70});
        }
    };
    word(kSplashFirstWord, "ELECTRIC");
    word(kSplashSecondWord, "PLATEN");
    // Short text advances three cells at a time, as in the approved drawing.
    const auto line = [&](int top, const std::string& text, int pace) {
        const auto clipped = text.substr(0, kSplashWidth);
        const int column = (kSplashWidth - static_cast<int>(clipped.size())) / 2;
        sheet.rows[top].replace(column, clipped.size(), clipped);
        feed(top, 1);
        for (int stop = column + 3; stop < column + static_cast<int>(clipped.size()) + 3; stop += 3)
            sheet.steps.push_back({showing, top, stop, pace});
    };
    line(kSplashSloganRow, kSplashSlogan, 20);
    line(kSplashCreditRow, "Version " + version + "   ~   @ 2026 ZeroBaud", 15);
    sheet.steps.push_back({kSplashHeight, kSplashHeight, 0, 1300});
    return sheet;
}
// The step to show this long after the start, and how long it still stays. Following the clock
// instead of adding pauses makes a slow computer skip steps rather than take longer.
struct SplashMoment {
    size_t step; // Beyond the last step once the picture has had its time.
    long remaining; // Milliseconds until the next one is due.
};
inline SplashMoment splash_moment(const SplashSheet& sheet, long elapsed) {
    long ends = 0;
    for (size_t step = 0; step < sheet.steps.size(); ++step) {
        ends += sheet.steps[step].milliseconds;
        if (elapsed < ends) return {step, ends - elapsed};
    }
    return {sheet.steps.size(), 0};
}
// Startup policy is testable without opening a terminal.
inline bool show_splash(bool enabled, bool named_file, bool input_terminal, bool output_terminal) {
    return enabled && !named_file && input_terminal && output_terminal;
}
} // namespace ep
