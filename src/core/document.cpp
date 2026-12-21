#include "core/document.hpp"

#include <algorithm>

namespace ep {

Document::Document() : paras_(1), fmt_(1), mark_(1, 0), papi_(1, 0) {}

Document::Document(std::vector<std::u32string> paras) : paras_(std::move(paras)) {
    if (paras_.empty()) paras_.emplace_back();
    for (const auto& p : paras_) fmt_.emplace_back(p.size(), 0);
    mark_.assign(paras_.size(), 0);
    papi_.assign(paras_.size(), 0);
}

Document::Document(std::vector<ParagraphData> paras) {
    if (paras.empty()) paras.emplace_back();
    for (auto& p : paras) {
        std::vector<uint32_t> f(p.text.size(), 0);
        for (size_t i = 0; i < p.chars.size() && i < f.size(); ++i) f[i] = intern(chp_, p.chars[i]);
        fmt_.push_back(std::move(f));
        mark_.push_back(intern(chp_, p.mark));
        papi_.push_back(intern(pap_, p.pap));
        paras_.push_back(std::move(p.text));
    }
}

uint32_t Document::intern(std::vector<Props>& table, const Props& p) {
    auto it = std::find(table.begin(), table.end(), p);
    if (it != table.end()) return static_cast<uint32_t>(it - table.begin());
    table.push_back(p);
    return static_cast<uint32_t>(table.size() - 1);
}

Position Document::clamp(Position p) const {
    p.para = std::min(p.para, paras_.size() - 1);
    p.offset = std::min(p.offset, paras_[p.para].size());
    return p;
}

Position Document::insert(Position at, std::u32string_view text) {
    at = clamp(at);
    auto& f = fmt_[at.para];
    uint32_t style = at.offset > 0 ? f[at.offset - 1] : !f.empty() ? f[0] : mark_[at.para];
    paras_[at.para].insert(at.offset, text);
    f.insert(f.begin() + static_cast<std::ptrdiff_t>(at.offset), text.size(), style);
    return {at.para, at.offset + text.size()};
}

Position Document::split(Position at) {
    // Both halves keep the paragraph's properties and mark, as in Word.
    at = clamp(at);
    const auto cut = static_cast<std::ptrdiff_t>(at.offset);
    const auto next = static_cast<std::ptrdiff_t>(at.para) + 1;
    std::u32string tail = paras_[at.para].substr(at.offset);
    paras_[at.para].erase(at.offset);
    std::vector<uint32_t> tail_fmt(fmt_[at.para].begin() + cut, fmt_[at.para].end());
    fmt_[at.para].erase(fmt_[at.para].begin() + cut, fmt_[at.para].end());
    paras_.insert(paras_.begin() + next, std::move(tail));
    fmt_.insert(fmt_.begin() + next, std::move(tail_fmt));
    mark_.insert(mark_.begin() + next, mark_[at.para]);
    papi_.insert(papi_.begin() + next, papi_[at.para]);
    return {at.para + 1, 0};
}

void Document::join(size_t para) {
    // Deleting a paragraph mark: the joined paragraph takes the formatting of
    // the mark that remains, the second one, as Word does.
    const auto next = static_cast<std::ptrdiff_t>(para) + 1;
    paras_[para] += paras_[para + 1];
    fmt_[para].insert(fmt_[para].end(), fmt_[para + 1].begin(), fmt_[para + 1].end());
    mark_[para] = mark_[para + 1];
    papi_[para] = papi_[para + 1];
    paras_.erase(paras_.begin() + next);
    fmt_.erase(fmt_.begin() + next);
    mark_.erase(mark_.begin() + next);
    papi_.erase(papi_.begin() + next);
}

Position Document::erase_before(Position at) {
    at = clamp(at);
    if (at.offset > 0) {
        paras_[at.para].erase(at.offset - 1, 1);
        fmt_[at.para].erase(fmt_[at.para].begin() + static_cast<std::ptrdiff_t>(at.offset) - 1);
        return {at.para, at.offset - 1};
    }
    if (at.para == 0) return at;
    size_t where = paras_[at.para - 1].size();
    join(at.para - 1);
    return {at.para - 1, where};
}

Position Document::erase_at(Position at) {
    at = clamp(at);
    if (at.offset < paras_[at.para].size()) {
        paras_[at.para].erase(at.offset, 1);
        fmt_[at.para].erase(fmt_[at.para].begin() + static_cast<std::ptrdiff_t>(at.offset));
    } else if (at.para + 1 < paras_.size()) {
        join(at.para);
    }
    return at;
}

}  // namespace ep
