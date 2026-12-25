// Print Preview on screens that can show pictures: the pages as they will look on paper.
#include "ui/screen_parts.hpp"

#include <algorithm>
#include <filesystem>
#include <map>

#include "core/page_image.hpp"
#include "core/textio.hpp"
#include "ui/graphic_screen.hpp"
#include "ui/mouse_furniture.hpp"
#include "ui/tui_parts.hpp"

namespace ep {

std::string Screen::font_folder() const {
    const auto beside = std::filesystem::path(printer_folder_).parent_path() / "fonts";
    return std::filesystem::is_directory(beside) ? beside.string() : "fonts";
}

bool Screen::graphic_preview(PrintPages& pages, std::string& reason) {
    std::map<std::string, std::optional<PictureImage>> pictures; // Read once each.
    const auto find_picture = [&](const std::string& name) -> const PictureImage* {
        auto known = pictures.find(name);
        if (known == pictures.end()) {
            known = pictures.emplace(name, std::nullopt).first;
            try {
                if (const auto path = find_picture_file(name, editor_.filename())) known->second = read_picture_image(read_file(path->string()));
            } catch (const std::exception&) {} // Its box stays, with the name.
        }
        return known->second ? &*known->second : nullptr;
    };
    std::unique_ptr<PageArtist> artist;
    try { artist = std::make_unique<PageArtist>(font_folder(), printer_, find_picture); }
    catch (const std::exception&) { reason = "the fonts folder is missing or damaged"; return false; }
    const auto screen = ui::open_graphic_screen(reason, settings_.preview_screen);
    if (!screen) return false;
    // Without rows of text around the pages, the title and the keys are part of the picture.
    const int bar = screen->covers_text() ? 18 : 0;

    const int last_page = static_cast<int>(pages.count()) - 1;
    std::vector<PrintPages::Paper> papers;
    int widest = 1, highest = 1;
    for (int page = 0; page <= last_page; ++page) {
        papers.push_back(pages.paper(static_cast<size_t>(page)));
        widest = std::max(widest, papers.back().width);
        highest = std::max(highest, papers.back().height);
    }
    std::map<int, PrintedPage> ready; // Only the pages in view.
    bool whole = false;               // Whole pages, rather than as wide as there is room for.
    long long place = -1;             // Twips from the first page's top to the window's.
    int drawn_lines = 0, drawn_columns = 0;
    while (true) {
        const int width = screen->width(), height = screen->height() - 2 * bar;
        constexpr int edge = 6, twips_per_inch = 1440, most_dots = 150; // An inch needn't be larger than on paper by far.
        int scale = std::min(width - 2 * edge, static_cast<int>(static_cast<long long>(widest) * most_dots / twips_per_inch)); // Dots for the widest page.
        if (whole) scale = std::min(scale, static_cast<int>(static_cast<long long>(height - 2 * edge) * widest / highest));
        scale = std::max(scale, 50);
        const auto dots = [&](long long twips) { return static_cast<int>(twips * scale / widest); };
        const auto twips = [&](int count) { return static_cast<long long>(count) * widest / scale; };
        std::vector<long long> tops; // Of each page, with the gaps between them.
        long long end = 0;
        for (const auto& paper : papers) { tops.push_back(end); end += paper.height + twips(2 * edge); }
        const auto page_at = [&](long long at) {
            return std::clamp(static_cast<int>(std::upper_bound(tops.begin(), tops.end(), at) - tops.begin()) - 1, 0, last_page);
        };
        if (place < 0) place = tops[static_cast<size_t>(std::clamp(static_cast<int>(editor_.page_number()) - 1, 0, last_page))];
        place = std::clamp(place, 0LL, std::max(0LL, end - twips(height)));
        const int shown = page_at(place + twips(height / 2));

        const std::string keys = std::string("PgUp/PgDn, arrows  Move    Home/End  First/last page    ") +
            (whole ? "W  Page width    Esc  Close" : "W  Whole page    Esc  Close");
        if (!bar && (LINES != drawn_lines || COLS != drawn_columns)) {
            clearok(stdscr, TRUE);
            ui::fill(1, 0, std::max(1, LINES - 2), COLS, ui::TEXT);
            screen->forget();
            drawn_lines = LINES;
            drawn_columns = COLS;
        }
        if (!bar) {
            preview_bars(shown + 1, last_page + 1, keys);
            refresh();
        }
        if (!screen->input_waiting()) {
            PageImage image(width, height + 2 * bar);
            const int first = page_at(place), last = page_at(place + twips(height));
            std::erase_if(ready, [&](const auto& page) { return page.first < first || page.first > last; });
            for (int page = first; page <= last; ++page) {
                const auto index = static_cast<size_t>(page);
                if (!ready.contains(page)) ready[page] = pages.page(index);
                const int page_width = dots(papers[index].width);
                artist->draw(image, ready[page], (width - page_width) / 2, bar + edge + dots(tops[index]) - dots(place), page_width);
            }
            if (bar) {
                constexpr uint8_t gray = 13; // Of the page's fifteen steps to white.
                paint(image, 0, 0, width, bar, gray);
                paint(image, 0, bar + height, width, height + 2 * bar, gray);
                const std::string page = "Page " + std::to_string(shown + 1) + " of " + std::to_string(last_page + 1);
                artist->write(image, "Print Preview: " + base_name(editor_.filename()), 8, bar - 5, 12, kPageBlack, true);
                artist->write(image, page, width - 8 - static_cast<int>(page.size()) * 36 / 5, bar - 5, 12, kPageBlack);
                artist->write(image, keys, 8, height + 2 * bar - 5, 12, kPageBlack);
            }
            screen->show(image);
        }

        wint_t key = 0;
        int status = 0;
        const auto input = ui::read_dialog_key(status, key);
        if (status == ERR) continue;
        if (input.key == ui::DialogKey::Escape) break;
        const long long line = twips(height / 12);
        const auto turn = [&](int by) { // A window's height, or in whole pages exactly one page.
            if (whole) place = tops[static_cast<size_t>(std::clamp(page_at(place + twips(height / 2)) + by, 0, last_page))];
            else place += by * twips(height * 9 / 10);
        };
        if (status == KEY_CODE_YES && key == KEY_MOUSE) {
            const auto event = ui::read_mouse();
            if (!event) continue;
            if (event->kind == ui::MouseKind::WheelUp) place -= line;
            if (event->kind == ui::MouseKind::WheelDown) place += line;
            if (event->kind == ui::MouseKind::Press && event->button == 1 && ui::close_area(0, COLS).contains(event->row, event->column)) break;
            place = std::max(place, 0LL);
            continue;
        }
        if (input.key == ui::DialogKey::Space) turn(1);
        else if (status != KEY_CODE_YES) {
            if (key == L'w' || key == L'W') {
                whole = !whole;
                place = tops[static_cast<size_t>(shown)]; // The page looked at, from its top.
            }
        } else switch (key) {
            case KEY_UP: place -= line; break;
            case KEY_DOWN: place += line; break;
            case KEY_PPAGE: turn(-1); break;
            case KEY_NPAGE: turn(1); break;
            case KEY_HOME: place = 0; break;
            case KEY_END: place = tops.back(); break;
            default: break;
        }
        place = std::max(place, 0LL);
    }
    if (bar) ui::enable_mouse(settings_.view.mouse);
    clearok(stdscr, TRUE); // The pictures have to go, and curses doesn't know of them.
    return true;
}

}  // namespace ep
