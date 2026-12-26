/* The same pages as page_picture.c, drawn by the C++ version. Arguments: a document, a printer's description, the width and the output. */
#include "../archive/cpp/src/core/page_image.hpp"
#include "../archive/cpp/src/core/print_pages.hpp"
#include "../archive/cpp/src/core/textio.hpp"
#include "../archive/cpp/src/core/worddoc.hpp"
#include "../archive/cpp/src/core/style_sheet.hpp"
#include <cstdio>
#include <ctime>
#include <map>

int main(int count, char **arguments) {
    if (count != 5) return 2;
    const int width = std::atoi(arguments[3]);
    ep::WordInfo info;
    auto document = ep::parse_word(ep::read_file(arguments[1]), info);
    const auto printer = ep::parse_printer(ep::read_file(arguments[2]));
    const auto now = std::time(nullptr);
    ep::PageSetup setup;
    setup.columns = 0;
    ep::PrintPages pages(document, info.default_tab_width ? info.default_tab_width : 720, *std::localtime(&now), &printer, setup);
    std::map<std::string, std::optional<ep::PictureImage>> pictures;
    ep::PageArtist artist("fonts", printer, [&](const std::string& name) -> const ep::PictureImage* {
        auto& known = pictures[name];
        if (!known) if (const auto path = ep::find_picture_file(name, arguments[1])) try { known = ep::read_picture_image(ep::read_file(path->string())); } catch (...) {}
        return known ? &*known : nullptr;
    });
    FILE *output = std::fopen(arguments[4], "wb");
    for (size_t number = 0; number < pages.count() && number < 12; ++number) {
        const auto page = pages.page(number);
        ep::PageImage image(width, static_cast<int>(static_cast<long long>(page.height) * width / page.width));
        artist.draw(image, page, 0, 0, width);
        std::fwrite(image.dots.data(), 1, image.dots.size(), output);
    }
    return std::fclose(output);
}
