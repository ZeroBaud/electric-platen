#pragma once
// A list with a gap of unused places kept where the last change was. Adding or removing an
// item there moves nothing, so Enter takes as long in a long document as in a short one.
// Only going to work somewhere else moves the items between the two places, once.
#include <algorithm>
#include <cstddef>
#include <initializer_list>
#include <utility>
#include <vector>

namespace ep {

template <typename Item>
class GapList {
public:
    GapList() = default;
    explicit GapList(size_t count) { assign(std::vector<Item>(count)); }
    explicit GapList(std::vector<Item> items) { assign(std::move(items)); }

    size_t size() const { return store_.size() - gap_size_; }
    bool empty() const { return size() == 0; }
    const Item& operator[](size_t index) const { return store_[place(index)]; }
    Item& operator[](size_t index) { return store_[place(index)]; }
    const Item& front() const { return (*this)[0]; }
    const Item& back() const { return (*this)[size() - 1]; }

    // Start again with these items.
    void assign(std::vector<Item> items) {
        store_ = std::move(items);
        gap_start_ = store_.size();
        // Make room now, while opening a document, rather than at the first Enter.
        gap_size_ = spare_for(gap_start_);
        store_.resize(gap_start_ + gap_size_);
    }
    // Start again with this many equal items.
    void assign(size_t count, const Item& item) { assign(std::vector<Item>(count, item)); }
    // Bring the gap closer to where the next change is expected, moving no more than
    // `most_moves` items. True once it is there.
    bool prepare(size_t index, size_t most_moves) {
        const size_t distance = index < gap_start_ ? gap_start_ - index : index - gap_start_;
        const size_t moves = std::min(distance, most_moves);
        if (moves) move_gap(index < gap_start_ ? gap_start_ - moves : gap_start_ + moves);
        return moves == distance;
    }
    void insert(size_t index, Item item) {
        open_gap(index, 1);
        fill_gap(std::move(item));
    }
    void push_back(Item item) { insert(size(), std::move(item)); }
    void erase(size_t first, size_t count = 1) {
        if (!count) return;
        move_gap(first);
        // The removed items, just after the gap, become part of it. Free what they held.
        for (size_t index = 0; index < count; ++index) store_[gap_start_ + gap_size_ + index] = Item{};
        gap_size_ += count;
    }
    // Put `added` in the place of `removed` items from `first` on.
    void replace(size_t first, size_t removed, std::vector<Item> added) {
        // Most changes keep the number of items: put those straight in place.
        size_t taken = 0;
        for (; taken < removed && taken < added.size(); ++taken) (*this)[first + taken] = std::move(added[taken]);
        erase(first + taken, removed - taken);
        if (taken == added.size()) return;
        open_gap(first + taken, added.size() - taken);
        for (; taken < added.size(); ++taken) fill_gap(std::move(added[taken]));
    }

    // Put `added` equal items in the place of `removed` items from `first` on, without a list of them.
    void replace(size_t first, size_t removed, size_t added, const Item& item) {
        const size_t kept = std::min(removed, added);
        for (size_t index = 0; index < kept; ++index) (*this)[first + index] = item;
        erase(first + kept, removed - kept);
        if (added == kept) return;
        open_gap(first + kept, added - kept);
        for (size_t index = kept; index < added; ++index) fill_gap(item);
    }

    // Just enough of an iterator to go through all items in order.
    template <typename List, typename Reference>
    class Walk {
    public:
        Walk(List& list, size_t index) : list_(&list), index_(index) {}
        Reference operator*() const { return (*list_)[index_]; }
        Walk& operator++() { ++index_; return *this; }
        bool operator!=(const Walk& other) const { return index_ != other.index_; }
    private:
        List* list_;
        size_t index_;
    };
    Walk<const GapList, const Item&> begin() const { return {*this, 0}; }
    Walk<const GapList, const Item&> end() const { return {*this, size()}; }
    Walk<GapList, Item&> begin() { return {*this, 0}; }
    Walk<GapList, Item&> end() { return {*this, size()}; }

    // Equal items in equal order; where the gaps are does not matter.
    bool operator==(const GapList& other) const {
        if (size() != other.size()) return false;
        for (size_t index = 0; index < size(); ++index)
            if (!((*this)[index] == other[index])) return false;
        return true;
    }

private:
    // Room for a good many more items, so that making room happens rarely.
    static size_t spare_for(size_t items) { return std::max<size_t>(32, items / 16); }
    size_t place(size_t index) const { return index < gap_start_ ? index : index + gap_size_; }
    // Let the gap start before the item with this index.
    void move_gap(size_t index) {
        if (gap_size_) {
            while (gap_start_ > index) {
                --gap_start_;
                store_[gap_start_ + gap_size_] = std::move(store_[gap_start_]);
            }
            while (gap_start_ < index) {
                store_[gap_start_] = std::move(store_[gap_start_ + gap_size_]);
                ++gap_start_;
            }
        }
        gap_start_ = index;
    }
    // Have at least `needed` unused places before the item with this index.
    void open_gap(size_t index, size_t needed) {
        move_gap(index);
        if (gap_size_ >= needed) return;
        const size_t wider = needed + spare_for(size());
        std::vector<Item> bigger;
        bigger.reserve(size() + wider);
        for (size_t position = 0; position < gap_start_; ++position) bigger.push_back(std::move(store_[position]));
        bigger.resize(gap_start_ + wider);
        for (size_t position = gap_start_ + gap_size_; position < store_.size(); ++position) bigger.push_back(std::move(store_[position]));
        store_ = std::move(bigger);
        gap_size_ = wider;
    }
    void fill_gap(Item item) {
        store_[gap_start_++] = std::move(item);
        --gap_size_;
    }

    std::vector<Item> store_;   // items, then the gap, then the other items
    size_t gap_start_ = 0, gap_size_ = 0;
};

}  // namespace ep
