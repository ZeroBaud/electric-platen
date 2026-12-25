// Reads Word files with the C reader and with the C++ one, and compares all they found:
// every letter with its format, every paragraph, every section, footnote and bookmark. Then saves
// each file with the C writer and compares the result with what the C++ one writes.
#include <algorithm>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <tuple>
#include <vector>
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

// Footnote, bookmark and sequence places in a form that both readers can be put into.
using Place = std::tuple<size_t, int, std::string, unsigned, unsigned, std::string>;
std::vector<Place> places_of(const Document& document, const Paragraph* paragraph) {
    std::vector<Place> places;
    for (unsigned number = 0; number < paragraph->link_count; ++number) {
        const Link& link = paragraph_links(paragraph)[number];
        size_t letters = 0;
        for (size_t place = 0, size; place < link.place; place += size, ++letters)
            letter_at(paragraph_text(paragraph), paragraph->text_length, place, &size);
        const bool reference = link.kind == SEQUENCE_REFERENCE;
        places.emplace_back(letters, link.kind, bytes_of(document.names, link.name), reference ? 0 : link.value, link.action,
                            reference ? bytes_of(document.names, link.value) : "");
    }
    std::sort(places.begin(), places.end());
    return places;
}
std::vector<Place> places_of(const std::vector<ep::Anchor>& anchors) {
    std::vector<Place> places;
    for (const auto& anchor : anchors)
        places.emplace_back(anchor.offset, anchor.kind, anchor.name, anchor.value, anchor.action, anchor.bookmark_name);
    std::sort(places.begin(), places.end());
    return places;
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
    if (places_of(document, paragraph) != places_of(expected.anchors(number))) return "footnote or bookmark places";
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

std::string read_all(const std::string& path) {
    std::ifstream file(path, std::ios::binary);
    return {(std::istreambuf_iterator<char>(file)), {}};
}

// What the C++ reader finds in two files must be the same, header and summary included.
std::string meaning_difference(const std::string& saved, const std::string& wanted) {
    ep::WordInfo one, other;
    const ep::Document first = ep::parse_word(saved, one), second = ep::parse_word(wanted, other);
    size_t lost = 0;
    if (ep::format_word(first, one, lost) != ep::format_word(second, other, lost)) return "saved file means something else";
    return one.not_understood.empty() ? "" : "saved file: " + one.not_understood.front();
}

// Saves the document in C and compares it with the C++ version's file. `note` tells how alike they are.
std::string save_difference(const Document& document, const ep::Document& expected, const ep::WordInfo& info, std::string& note) {
    const std::string path = "build/compare/SAVED.DOC";
    const char* problem = "";
    if (!word_write(&document, path.c_str(), &problem)) return std::string("not saved: ") + problem;
    size_t lost = 0;
    const std::string saved = read_all(path), wanted = ep::format_word(expected, info, lost);
    note = saved == wanted ? ", saves the same bytes" : ", saves the same contents";
    return saved == wanted ? "" : meaning_difference(saved, wanted);
}

// True if both readers agree about a file, also when both refuse it.
bool compare(const char* path) {
    const std::string bytes = read_all(path);
    std::string note;
    Document document;
    const char* problem = "";
    const bool opened = word_read(&document, path, &problem) != 0;
    std::string result;
    try {
        ep::WordInfo info;
        const ep::Document expected = ep::parse_word(bytes, info);
        result = opened ? difference(document, expected) : std::string("refused: ") + problem;
        if (result.empty() && document.cannot_save) note = std::string(", can't be saved: ") + document.cannot_save;
        else if (result.empty()) result = save_difference(document, expected, info, note);
    } catch (const std::runtime_error& error) {
        if (opened) result = std::string("opened, but C++ says: ") + error.what();
        else { std::printf("both refuse  %s (%s)\n", path, problem); return memory_in_use() == 0; }
    }
    const size_t used = memory_in_use();
    if (opened) std::printf("%s  %s: %zu paragraphs, %zu bytes in memory%s\n", result.empty() ? "same " : "WRONG", path,
                            document.paragraph_count, used, note.c_str());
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
