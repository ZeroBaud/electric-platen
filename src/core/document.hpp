#pragma once
// The document: a list of paragraphs. Each character and each paragraph also
// carries its formatting as Word for DOS stores it (the raw CHP and PAP
// bytes), so formatting read from a .DOC file survives editing and saving
// even before Electric Platen can show or change it. Empty bytes mean Word's default.
#include <cstdint>
#include <string>
#include <vector>

namespace ep {

struct Position {
    size_t para = 0;    // paragraph index
    size_t offset = 0;  // characters into the paragraph
    bool operator==(const Position&) const = default;
};

using Props = std::string;  // raw CHP or PAP bytes; empty = default

// A paragraph as read from a file, before it goes into a Document.
struct ParagraphData {
    std::u32string text;
    std::vector<Props> chars;   // one per character of text (may be empty: all default)
    Props mark;                 // CHP of the paragraph mark
    Props pap;                  // paragraph properties
};

class Document {
public:
    Document();
    explicit Document(std::vector<std::u32string> paras);
    explicit Document(std::vector<ParagraphData> paras);

    const std::vector<std::u32string>& paragraphs() const { return paras_; }
    size_t size() const { return paras_.size(); }
    const std::u32string& operator[](size_t i) const { return paras_[i]; }

    // Formatting
    const Props& char_props(size_t para, size_t offset) const { return chp_[fmt_[para][offset]]; }
    const Props& mark_props(size_t para) const { return chp_[mark_[para]]; }
    const Props& para_props(size_t para) const { return pap_[papi_[para]]; }

    Position clamp(Position p) const;
    Position end() const { return {paras_.size() - 1, paras_.back().size()}; }

    // Each edit returns where the cursor goes afterwards. Typed text takes the
    // formatting of the character before it, as in Word.
    Position insert(Position at, std::u32string_view text);  // no newlines
    Position split(Position at);                             // Enter
    Position erase_before(Position at);                      // Backspace
    Position erase_at(Position at);                          // Delete

private:
    uint32_t intern(std::vector<Props>& table, const Props& p);
    void join(size_t para);   // joins paragraph para+1 onto para

    std::vector<std::u32string> paras_;
    std::vector<std::vector<uint32_t>> fmt_;   // per character, index into chp_
    std::vector<uint32_t> mark_;               // per paragraph, index into chp_
    std::vector<uint32_t> papi_;               // per paragraph, index into pap_
    std::vector<Props> chp_{Props()};          // index 0 is the default
    std::vector<Props> pap_{Props()};
};

}  // namespace ep
