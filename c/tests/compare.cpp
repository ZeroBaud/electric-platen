// Reads Word files with the C reader and with the C++ one, and compares all they found:
// every letter with its format, every paragraph, and every section.
#include <cstdio>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string>

#include "core/worddoc.hpp"
extern "C" {
#include "document.h"
#include "memory.h"
#include "word_file.h"
}

namespace {

std::string bytes_of(const FormatTable& table, unsigned number) {
    size_t length;
    const uint8_t* bytes = format_bytes(&table, number, &length);
    return {reinterpret_cast<const char*>(bytes), length};
}

// The C reader keeps a section's stored bytes; the C++ one what they mean.
bool same_section(const Document& document, uint16_t section, const ep::SectionProperties& expected) {
    ep::WordInfo info;
    const std::string bytes = bytes_of(document.section_formats, section - 1u);
    return (bytes.empty() ? ep::SectionProperties{} : ep::decode_section(bytes, info)) == expected;
}

// The first difference in a paragraph, or nothing.
std::string paragraph_difference(const Document& document, size_t number, const ep::Document& expected) {
    const Paragraph* paragraph = document.paragraphs[number];
    const LetterRun* run = paragraph_runs(paragraph);
    const std::u32string& text = expected[number];
    size_t place = 0, run_end = paragraph->run_count ? run->length : 0;
    uint16_t section = 0;
    for (size_t letter = 0; letter < text.size(); ++letter) {
        if (place >= paragraph->text_length) return "text too short";
        while (place >= run_end) run_end += (++run)->length;
        size_t size;
        if (letter_at(paragraph_text(paragraph), paragraph->text_length, place, &size) != ep::stored_char(text[letter]))
            return "letter " + std::to_string(letter);
        if (bytes_of(document.letter_formats, run->format) != expected.char_format(number, letter))
            return "format of letter " + std::to_string(letter);
        if (ep::is_section_break(text[letter])) {
            section = paragraph->section;
            if (!section || !same_section(document, section, expected.section_format(text[letter]))) return "section";
        }
        place += size;
    }
    if (place != paragraph->text_length) return "text too long";
    if (section != paragraph->section) return "section that isn't there";
    if (bytes_of(document.letter_formats, paragraph->mark_format) != expected.mark_format(number)) return "format of the mark";
    if (bytes_of(document.paragraph_formats, paragraph->paragraph_format) != expected.para_format(number)) return "paragraph format";
    return {};
}

std::string difference(const Document& document, const ep::Document& expected) {
    if (document.paragraph_count != expected.size())
        return std::to_string(document.paragraph_count) + " paragraphs, not " + std::to_string(expected.size());
    for (size_t number = 0; number < expected.size(); ++number) {
        const std::string found = paragraph_difference(document, number, expected);
        if (!found.empty()) return "paragraph " + std::to_string(number) + ": " + found;
    }
    if ((document.final_section != 0) != expected.has_final_section) return "final section";
    if (document.final_section && !same_section(document, document.final_section, expected.final_section)) return "final section's format";
    return {};
}

// True if both readers agree about a file, also when both refuse it.
bool compare(const char* path) {
    std::ifstream file(path, std::ios::binary);
    const std::string bytes((std::istreambuf_iterator<char>(file)), {});
    Document document;
    const char* problem = "";
    const bool opened = word_read(&document, path, &problem) != 0;
    std::string result;
    try {
        ep::WordInfo info;
        const ep::Document expected = ep::parse_word(bytes, info);
        result = opened ? difference(document, expected) : std::string("refused: ") + problem;
    } catch (const std::runtime_error& error) {
        if (opened) result = std::string("opened, but C++ says: ") + error.what();
        else { std::printf("both refuse  %s (%s)\n", path, problem); return memory_in_use() == 0; }
    }
    const size_t used = memory_in_use();
    if (opened) std::printf("%s  %s: %zu paragraphs, %zu bytes in memory (most %zu)%s%s\n", result.empty() ? "same " : "WRONG", path,
                            document.paragraph_count, used, memory_most_used(), document.cannot_save ? "; " : "", document.cannot_save ? document.cannot_save : "");
    if (!result.empty()) std::printf("WRONG  %s: %s\n", path, result.c_str());
    if (opened) document_free(&document);
    if (memory_in_use()) { std::printf("WRONG  %s: memory not given back\n", path); return false; }
    return result.empty();
}

}  // namespace

int main(int argument_count, char** arguments) {
    int wrong = 0;
    for (int number = 1; number < argument_count; ++number) wrong += !compare(arguments[number]);
    std::printf("%d files, %d wrong\n", argument_count - 1, wrong);
    return wrong != 0;
}
