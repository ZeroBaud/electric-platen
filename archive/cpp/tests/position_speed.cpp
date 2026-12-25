// Repeatable Linux timing and integer work counts; never runs DOS programs.
#include "core/editor.hpp"
#include <cstdio>
#include <ctime>

void ordinary_speed() {
    for (int view : {0, 1}) {
        ep::Editor editor;
        for (size_t paragraph = 0; paragraph < 100; ++paragraph) {
            if (paragraph) editor.enter();
            editor.type(U"Ordinary words in a long document, with enough text for two wrapped rows and a familiar sentence ending here.");
        }
        editor.view_width(view);
        editor.place_cursor({30, 20});
        const auto measure = [&](const char* name, auto operation, int count) {
            const auto start = std::clock();
            for (int step = 0; step < count; ++step) { operation(); (void)editor.page_number(); (void)editor.column(); }
            std::printf("%s %s %d %.6f seconds\n", view ? "Layout" : "Draft", name, count,
                static_cast<double>(std::clock() - start) / CLOCKS_PER_SEC);
        };
        measure("typing/Backspace", [&] { editor.type(U'x'); editor.backspace(); }, 200);
        measure("Enter/join", [&] { editor.enter(); editor.backspace(); }, 100);
        measure("scroll/Down-Up", [&] { editor.down(); editor.up(); }, 2000);
    }
}

int main(int argument_count, char** arguments) {
    ordinary_speed();
    const char* sample = argument_count > 1 ? arguments[1] : "var/samples/word55/NEWS.DOC";
    ep::Editor source;
    source.load(sample);
    source.view_width(65);
    const auto& document = source.document();
    size_t title = 0, four_columns = 0, picture_body = 0;
    for (size_t paragraph = 0; paragraph < document.size(); ++paragraph) {
        if (!title && ep::positioned_paragraph(document.para_format(paragraph)) && document[paragraph].size() > 10) title = paragraph;
        if (!four_columns && source.layout().section_for(paragraph).count == 4) four_columns = paragraph;
        if (ep::picture_place(document, paragraph)) picture_body = std::min(paragraph + 1, document.size() - 1);
    }
    const size_t last = document.size() - 1;
    const size_t paragraphs[] = {title, four_columns, picture_body, last};
    const char* labels[] = {"title", "four-column", "picture", "last-section"};
    for (size_t region = 0; region < 4; ++region) {
        for (int operation = 0; operation < 5; ++operation) {
            ep::Editor editor;
            editor.load(sample); editor.view_width(65);
            editor.place_cursor({paragraphs[region], std::min<size_t>(5, document[paragraphs[region]].size())});
            (void)editor.page_number(); (void)editor.column();
            ep::layout_work() = {};
            const auto start = std::clock();
            switch (operation) {
                case 0: editor.type(U'x'); break;
                case 1: editor.backspace(); break;
                case 2: editor.enter(); break;
                case 3: editor.right(); break;
                default: editor.down(); break;
            }
            (void)editor.page_number(); (void)editor.column();
            const auto elapsed = std::clock() - start;
            const auto work = ep::layout_work();
            const char* names[] = {"letter", "Backspace", "Enter", "Right", "Down"};
            std::printf("%s p%zu %s: fragments=%zu placed=%zu reused=%zu Linux=%.0f us\n", labels[region],
                paragraphs[region], names[operation], work.wrapped_fragments, work.placed_lines, work.reused_pages,
                static_cast<double>(elapsed) * 1000000 / CLOCKS_PER_SEC);
        }
    }
}
