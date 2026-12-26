/* Lists what the C++ version prints on each page, for comparing it with print_check.c: sort both lists first. */
#include "../archive/cpp/src/core/print_pages.hpp"
#include "../archive/cpp/src/core/textio.hpp"
#include "../archive/cpp/src/core/utf8.hpp"
#include "../archive/cpp/src/core/worddoc.hpp"
#include "../archive/cpp/src/core/style_sheet.hpp"
#include <cstdio>
#include <ctime>

/* Arguments: a document and a printer's description. */
int main(int count, char **arguments) {
    if (count != 3) return 2;
    ep::WordInfo info;
    auto document = ep::parse_word(ep::read_file(arguments[1]), info);
    const auto printer = ep::parse_printer(ep::read_file(arguments[2]));
    const auto now = std::time(nullptr);
    ep::PageSetup setup;
    setup.columns = 0;
    ep::PrintPages pages(document, info.default_tab_width ? info.default_tab_width : 720, *std::localtime(&now), &printer, setup);
    for (size_t number = 0; number < pages.count(); ++number) {
        const auto page = pages.page(number);
        std::printf("%zu paper %d %d\n", number, page.width, page.height);
        for (const auto& shade : page.shades) std::printf("%zu shade %d %d %d %d %u\n", number, shade.left, shade.top, shade.width, shade.height, shade.percent);
        for (const auto& run : page.runs) {
            const auto text = ep::to_utf8(run.text);
            std::printf("%zu run %d %d %d %d %d%d%d%d%d %d %d [%s]\n", number, run.top, run.left, run.width, run.advance, run.look.bold, run.look.italic,
                run.look.strike, run.look.underlines, run.look.baseline, run.look.font, run.look.half_points, text.c_str());
        }
        for (const auto& picture : page.pictures)
            std::printf("%zu picture %d %d %d %d/%d %s\n", number, picture.left, picture.top, picture.width, picture.part, picture.parts, picture.name.c_str());
    }
}
