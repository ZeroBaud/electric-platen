// Actual curses cells verify stable shading colours and the limited-screen patterns.
#include "ui/tui_parts.hpp"
#include <algorithm>
#include <cstdio>
#include <iostream>
#include <stdexcept>
#include <vector>

namespace {
// Assertions remain active in release and DOS builds.
void require(bool condition,const char* message) {
    if (!condition) throw std::runtime_error(message);
}
// Read a cell's colour identity without its character or emphasis attributes.
short cell_pair(int row,int column) {
    cchar_t cell{}; wchar_t characters[CCHARW_MAX]{}; attr_t attributes=0; short pair=0;
    require(mvin_wch(row,column,&cell)==OK,"read shading cell");
    getcchar(&cell,characters,&attributes,&pair,nullptr);
    return pair;
}
// Compare both the pair identities and their live backgrounds after drawing other paragraphs.
void stable_shades() {
    ep::ui::init_theme(ep::color_scheme(ep::ColorScheme::Platen));
    ep::ui::fill(1,1,3,10,ep::ui::TEXT);
    ep::ui::paragraph_shade(1,1,10,20,0);
    const auto first=cell_pair(1,1);
    short foreground=0, before=0;
    pair_content(first,&foreground,&before);
    ep::ui::paragraph_shade(2,1,10,75,0);
    ep::ui::paragraph_shade(3,1,10,75,1);
    if (COLORS>=256 && COLOR_PAIRS>2048) {
        short after=0, other=0;
        pair_content(first,&foreground,&after);
        pair_content(cell_pair(2,1),&foreground,&other);
        require(before==after && before!=other,"percentages keep independent backgrounds");
        require(cell_pair(2,1)!=cell_pair(3,1),"stored shading colour changes the surface");
        require(cell_pair(1,1)==first,"later shades do not replace an earlier pair");
    }
    // Every scheme shows light, medium and heavy shading as different from the page and each other.
    if (COLORS >= 256 && COLOR_PAIRS > 2048)
        for (int number = 0; number < ep::kColorSchemeCount; ++number) {
            const auto scheme = static_cast<ep::ColorScheme>(number);
            if (scheme == ep::ColorScheme::BlackAndWhite) continue; // It has patterns instead.
            ep::ui::init_theme(ep::color_scheme(scheme));
            ep::ui::fill(1, 1, 4, 10, ep::ui::TEXT);
            std::vector<short> surfaces;
            for (int row = 1; row <= 4; ++row) {
                constexpr unsigned amounts[] = {0, 10, 30, 75};
                ep::ui::paragraph_shade(row, 1, 10, amounts[row - 1], 0);
                short surface = 0;
                pair_content(cell_pair(row, 1), &foreground, &surface);
                require(std::find(surfaces.begin(), surfaces.end(), surface) == surfaces.end(), (std::string(ep::scheme_name(number)) + ": each amount of shading looks different").c_str());
                surfaces.push_back(surface);
            }
        }
    ep::ui::init_theme(ep::color_scheme(ep::ColorScheme::BlackAndWhite));
    ep::ui::fill(1,1,1,10,ep::ui::TEXT);
    ep::ui::paragraph_shade(1,1,10,10);
    require((mvinch(1,1)&A_CHARTEXT)==' ',"limited-screen field labels retain their old path");
    attrset(ep::ui::attribute(ep::ui::TEXT)); mvaddch(1,2,'A');
    ep::ui::paragraph_shade(1,1,10,50,2);
    require((mvinch(1,2)&A_CHARTEXT)=='A',"pattern preserves paragraph letters");
    require((mvinch(1,1)&A_CHARTEXT)!=' ',"limited screens show a shading pattern");
    cchar_t patterned{}; wchar_t characters[CCHARW_MAX]{}; attr_t attributes=0; short pair=0;
    mvin_wch(1,1,&patterned); getcchar(&patterned,characters,&attributes,&pair,nullptr);
    const auto expected=ep::from_utf8(ep::ui::symbol(ep::ui::Symbol::ShadeMedium)).front();
#if defined(__DJGPP__)
    require(characters[0]==dos_screen_byte(expected),"DOS shading uses the CP437 table glyph");
#else
    require(characters[0]==static_cast<wchar_t>(expected),"shading uses the appearance table glyph");
#endif
}
} // namespace

// Linux uses a private curses screen; DOS exercises its native PDCurses screen.
int main() {
#if defined(NCURSES_VERSION)
    FILE* output=std::tmpfile(); FILE* input=std::tmpfile();
    if (!output || !input) return 1;
    SCREEN* screen=newterm("xterm-256color",output,input);
    if (!screen) return 1;
    set_term(screen);
#else
    initscr();
#endif
    int result=0;
    try { stable_shades(); }
    catch(const std::exception& error) { std::cout<<"Shading tests: "<<error.what()<<'\n'; result=1; }
    endwin();
#if defined(NCURSES_VERSION)
    delscreen(screen); std::fclose(output); std::fclose(input);
#endif
    if (!result) std::cout<<"Shading tests passed\n";
    return result;
}
