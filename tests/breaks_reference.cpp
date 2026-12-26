/* Dump the C++ reference's Draft line starts with measured PDF widths. */
#include "../archive/cpp/src/core/layout.hpp"
#include "../archive/cpp/src/core/printer.hpp"
#include "../archive/cpp/src/core/worddoc.hpp"
#include "../archive/cpp/src/core/textio.hpp"
#include <cstdio>
#include <cstdlib>

/* Read a sample and emit only stored text rows, excluding decoration. */
int main(int count, char **arguments) {
    if (count != 2) return 2;
    ep::WordInfo info;
    auto document = ep::parse_word(ep::read_file(arguments[1]), info);
    ep::PageSetup page;
    page.columns = 0;
    page.breaks = std::make_shared<const ep::PrinterDescription>(ep::parse_printer(ep::read_file("printers/pdf.epf")));
    if (std::getenv("EP_SCREEN_BREAKS")) page.breaks.reset();
    ep::Layout layout;
    layout.build(document, page, {}, info.default_tab_width ? info.default_tab_width : 720);
    size_t previous_paragraph = size_t(-1), previous_start = size_t(-1);
    for (const auto& line : layout.lines()) {
        if (line.blank || line.border_rule || line.picture_row > 1) continue;
        if (line.paragraph == previous_paragraph && line.start == previous_start) continue;
        std::printf("%zu %zu\n", line.paragraph, line.start);
        previous_paragraph = line.paragraph;
        previous_start = line.start;
    }
}
