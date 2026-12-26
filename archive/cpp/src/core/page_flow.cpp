// Section bands, column balancing and obstacle wrapping share this page-local pass.
#include "core/page_flow.hpp"
#include <algorithm>
#include <limits>

namespace ep {
namespace {
struct FlowCursor {
    size_t line = 0, offset = 0;
    int spacing = 0;
    bool operator==(const FlowCursor&) const = default;
};
struct FreeInterval { int left, width; };

// Removing rows and narrowing rows are both restrictions on the same column grid.
FreeInterval free_interval(int row, int column, const SectionGeometry& geometry,
                           const std::vector<FrameObstacle>& frames) {
    const int left = 2 + column * (geometry.width + geometry.gap);
    if (frames.empty()) return {left, geometry.width};
    // Sweep the union of the exclusions. This needs no row-sized scratch storage
    // and preserves the leftmost interval when equally wide gaps are available.
    const int right = left + geometry.width;
    FreeInterval widest{left, 0};
    int cursor = left;
    while (cursor < right) {
        int covered_end = cursor, next = right;
        for (const auto& frame : frames) {
            if (row < frame.top - frame.vertical_gap || row >= frame.top + frame.height + frame.vertical_gap) continue;
            const bool whole_column = frame.width == geometry.width &&
                (frame.left - 2) % (geometry.width + geometry.gap) == 0;
            const int cursor_gap = whole_column ? 0 : 1;
            const int before = frame.left - frame.horizontal_gap - cursor_gap;
            const int after = frame.left + frame.width + frame.horizontal_gap + cursor_gap;
            if (after <= cursor || before >= right) continue;
            if (before <= cursor) covered_end = std::max(covered_end, after);
            else next = std::min(next, before);
        }
        if (covered_end > cursor) cursor = covered_end;
        else {
            if (next - cursor > widest.width) widest = {cursor, next - cursor};
            cursor = next;
        }
    }
    return widest;
}

class SectionFlow {
public:
    SectionFlow(ViewPage& page, const Document& document, const Layout& layout,
                const std::vector<FrameObstacle>& frames, int top, int first_column, int height, size_t limit)
        : page_(page), document_(document), layout_(layout), frames_(frames),
          geometry_(layout.section_for(layout.line(page.next).paragraph)),
          top_(top), column_(first_column), row_(top), height_(height), limit_(limit),
          cursor_{page.next, page.next_offset, page.next_spacing}, band_begin_(page.lines.size()), band_line_(page.next) {}
    void run();
    bool complete = false, page_end = false, forced_column = false, kept = false;
    unsigned break_kind = 0;
    int column() const { return column_; }
private:
    const FrameObstacle* frame_for(size_t paragraph) const;
    void place(size_t index, int row, FreeInterval interval, const Line* fragment = nullptr);
    void find_frames_beside_column();
    bool find_row(); // Leaves the free part of that row in `room_`.
    void advance_fragment(const Line& fragment);
    void place_rule(const Line& source);
    void place_spacing();
    void place_body(const Line& source, FreeInterval interval);
    bool keep_fits(size_t end, int column, int row) const;
    void keep_group(const Line& source);
    ViewPage& page_;
    const Document& document_;
    const Layout& layout_;
    const std::vector<FrameObstacle>& frames_;
    const SectionGeometry& geometry_;
    int top_, column_, row_, height_;
    size_t limit_;
    int last_column_ = geometry_.count;
    bool obey_keeps_ = true;
    FlowCursor cursor_;
    size_t band_begin_, band_line_;
    FreeInterval room_{};
    int frames_column_ = -1, frames_top_ = 0, frames_end_ = 0; // Rows of this column that a frame may narrow.
    mutable size_t frame_paragraph_ = static_cast<size_t>(-1);
    mutable const FrameObstacle* cached_frame_ = nullptr;
    size_t rewrapped_ = std::numeric_limits<size_t>::max();
};

const FrameObstacle* SectionFlow::frame_for(size_t paragraph) const {
    if (frames_.empty()) return nullptr;
    if (paragraph == frame_paragraph_) return cached_frame_;
    frame_paragraph_ = paragraph;
    cached_frame_ = nullptr;
    const auto after = std::upper_bound(frames_.begin(), frames_.end(), paragraph,
        [](size_t wanted, const auto& frame) { return wanted < frame.paragraph; });
    if (after == frames_.begin()) return nullptr;
    const auto& frame = *std::prev(after);
    cached_frame_ = paragraph <= frame.last_paragraph ? &frame : nullptr;
    return cached_frame_;
}
void SectionFlow::place(size_t index, int row, FreeInterval interval, const Line* fragment) {
    count_layout_work(&LayoutWork::placed_lines);
    page_.lines.push_back({index, page_.top + static_cast<size_t>(std::max(0, row)), interval.left,
        interval.width, page_.number, top_ - page_.body_top, fragment});
}
// Most rows have no frame beside them: knowing the first and the last that do answers for the others.
void SectionFlow::find_frames_beside_column() {
    frames_column_ = column_;
    frames_top_ = std::numeric_limits<int>::max(); frames_end_ = std::numeric_limits<int>::min();
    const int left = 2 + column_ * (geometry_.width + geometry_.gap);
    for (const auto& frame : frames_) {
        if (frame.left - frame.horizontal_gap - 1 >= left + geometry_.width ||
            frame.left + frame.width + frame.horizontal_gap + 1 <= left) continue;
        frames_top_ = std::min(frames_top_, frame.top - frame.vertical_gap);
        frames_end_ = std::max(frames_end_, frame.top + frame.height + frame.vertical_gap);
    }
}
bool SectionFlow::find_row() {
    while (column_ < last_column_) {
        if (frames_column_ != column_) find_frames_beside_column();
        while (row_ < top_ + height_) {
            if (row_ < frames_top_ || row_ >= frames_end_) {
                room_ = {2 + column_ * (geometry_.width + geometry_.gap), geometry_.width};
                return true;
            }
            room_ = free_interval(row_, column_, geometry_, frames_);
            if (room_.width) return true;
            ++row_;
        }
        ++column_; row_ = top_;
    }
    return false;
}
// A fragment may cross several old line ends. Decorations after its last text stay in order.
void SectionFlow::advance_fragment(const Line& fragment) {
    const size_t end = fragment.start + fragment.length;
    while (cursor_.line < limit_) {
        const auto& base = layout_.line(cursor_.line);
        if (base.paragraph != fragment.paragraph || base.break_rule || base.picture_row) break;
        // Original inter-line spacing belongs to the old wrapping. Replace it once
        // per new row, while keeping the paragraph's final spacing and borders.
        if (base.blank && !base.outside && !base.border_rule && !base.footnotes && base.start <= end && !fragment.last) {
            ++cursor_.line; continue;
        }
        if (base.blank && base.start >= end) break;
        if (!base.blank && base.start + base.length > end) break;
        ++cursor_.line;
    }
    cursor_.offset = !fragment.last ? end : 0;
    // At a paragraph end the next base row may be spacing or a border.
    if (fragment.last) rewrapped_ = std::numeric_limits<size_t>::max();
}
void SectionFlow::place_rule(const Line& source) {
    bool fixed_rule = false;
    if (!frames_.empty()) {
        const bool only_frames = std::all_of(page_.lines.begin() + static_cast<std::ptrdiff_t>(band_begin_), page_.lines.end(),
            [&](const auto& place) {
                const auto& line = place.text(layout_);
                return line.running || frame_for(line.paragraph);
            });
        // A section made entirely of frames has no body rows to end. Put its
        // nonprinting break at the block's foot, without adding an empty body row.
        if (only_frames) for (const auto& frame : frames_)
            if (frame.first < cursor_.line && frame.end > band_line_) {
                row_ = std::max(row_, std::min(page_.height, frame.top + frame.height - 1));
                fixed_rule = true;
            }
    }
    if (!fixed_rule && row_ >= top_ + height_ && column_ + 1 < geometry_.count) { ++column_; row_ = top_; }
    place(cursor_.line++, row_++, {2 + column_ * (geometry_.width + geometry_.gap), geometry_.width});
    cursor_.offset = 0;
    const bool section_end = is_section_break(document_[source.paragraph][source.start]);
    complete = section_end;
    page_end = !section_end;
    if (section_end && cursor_.line < layout_.line_count())
        break_kind = layout_.section_for(layout_.line(cursor_.line).paragraph).start;
}
void SectionFlow::place_body(const Line& source, FreeInterval interval) {
    const bool text = !source.blank && !source.footnotes && !source.picture_row;
    const bool rewrap = text && (interval.width != geometry_.width || cursor_.offset || rewrapped_ == source.paragraph);
    if (rewrap) {
        rewrapped_ = source.paragraph;
        const size_t start = cursor_.offset ? cursor_.offset : source.start;
        page_.fragments.push_back(page_.wrapped ? page_.wrapped->row(document_, layout_, source.paragraph, start, interval.width) :
            layout_.wrap_fragment(document_, source.paragraph, start, interval.width));
        const auto* fragment = &page_.fragments.back();
        const bool column_break = fragment->column_break;
        place(cursor_.line, row_++, interval, fragment);
        advance_fragment(*fragment);
        if (!fragment->last) {
            const auto properties = paragraph_layout(document_.shown_para_format(source.paragraph));
            cursor_.spacing = properties.styled ? 0 : std::max(0, (properties.spacing + 120) / 240 - 1);
        }
        if (column_break) { forced_column = true; row_ = top_ + height_; }
    } else {
        place(cursor_.line++, row_++, interval);
        cursor_.offset = 0;
        if (source.column_break) { forced_column = true; row_ = top_ + height_; }
    }
}
// Spacing follows each new text row; old wrap boundaries no longer decide its position.
void SectionFlow::place_spacing() {
    const auto& base = layout_.line(cursor_.line);
    page_.fragments.push_back(Line{base.paragraph, cursor_.offset, 0, false});
    auto* blank = &page_.fragments.back();
    blank->blank = true;
    place(cursor_.line, row_++, room_, blank);
    --cursor_.spacing;
}

// Probe only the bounded keep group with the same wrapper and free intervals as placement.
// If it cannot fit in an empty column, splitting it is the existing oversized-group policy.
bool SectionFlow::keep_fits(size_t end, int column, int row) const {
    ViewPage scratch;
    scratch.first = scratch.next = cursor_.line;
    scratch.first_offset = scratch.next_offset = cursor_.offset;
    scratch.top = page_.top; scratch.number = page_.number;
    scratch.wrapped = page_.wrapped;
    scratch.height = page_.height; scratch.body_top = page_.body_top;
    SectionFlow probe(scratch, document_, layout_, frames_, top_, column, height_, end);
    probe.cursor_.spacing = cursor_.spacing;
    probe.row_ = row; probe.last_column_ = column + 1;
    probe.obey_keeps_ = false; probe.rewrapped_ = rewrapped_;
    probe.run();
    return scratch.next >= end;
}
void SectionFlow::keep_group(const Line&) {
    const size_t required = layout_.keep_requirement(cursor_.line, static_cast<size_t>(height_));
    kept = kept || required > 1;
    if (frames_.empty()) {
        if (required > static_cast<size_t>(top_ + height_ - row_)) { ++column_; row_ = top_; }
        return;
    }
    const size_t end = std::min(limit_, cursor_.line + required);
    if (keep_fits(end, column_, row_)) return;
    const int next_column = column_ + 1;
    // At the last column, test the next sheet's available full height conservatively.
    if (next_column == geometry_.count || keep_fits(end, next_column, top_)) {
        ++column_; row_ = top_;
    }
}

void SectionFlow::run() {
    while (cursor_.line < limit_) {
        if (cursor_.spacing) {
            if (!find_row()) break;
            place_spacing(); continue;
        }
        const auto& source = layout_.line(cursor_.line);
        if (source.running && !source.break_rule) {
            place(cursor_.line++, 0, {2, geometry_.width}); continue;
        }
        const auto* frame = frame_for(source.paragraph);
        if (frame && !source.break_rule) {
            const int row = frame->top + static_cast<int>(cursor_.line - frame->first);
            if (row > page_.height && cursor_.line > page_.first) break;
            const int whole = geometry_.width * geometry_.count + geometry_.gap * (geometry_.count - 1);
            place(cursor_.line++, std::min(row, page_.height),
                {frame->left, std::max(1, std::min(frame->width, 2 + whole - frame->left))});
            cursor_.offset = 0; continue;
        }
        if (source.break_rule) { place_rule(source); break; }
        if (!find_row()) break;
        if (obey_keeps_ && source.keep && !cursor_.offset) {
            keep_group(source);
            if (!find_row()) break;
        }
        place_body(source, room_);
    }
    page_.next = cursor_.line; page_.next_offset = cursor_.offset; page_.next_spacing = cursor_.spacing;
    complete = complete || cursor_.line == layout_.line_count();
}

// Trials retain the cursor and discard only the rectangles for the section being tried.
struct BandStart {
    size_t line, offset, places, fragments;
    int spacing;
    void restore(ViewPage& page) const {
        page.next = line; page.next_offset = offset; page.next_spacing = spacing;
        page.lines.resize(places); page.fragments.resize(fragments);
    }
};
// The height at which a plain section divides evenly over its columns, found by counting its lines;
// 0 if only laying it out can tell: a break that ends the page or column, lines kept together, more
// rows than there is room for, or a frame standing beside the text.
int counted_height(const Document& document, const Layout& layout, const std::vector<FrameObstacle>& frames,
                   const BandStart& begin, int top, int columns, int room, size_t limit, size_t& end) {
    if (begin.offset || begin.spacing) return 0;
    int rows = 0;
    bool closing_break = false;
    end = begin.line;
    for (; end < limit && !closing_break; ++end) {
        const auto& line = layout.line(end);
        if (line.break_rule) {
            if (!is_section_break(document[line.paragraph][line.start])) return 0;
            if (end + 1 < layout.line_count() && layout.section_for(layout.line(end + 1).paragraph).start) return 0;
            closing_break = true;
        } else if (line.keep || line.column_break) return 0;
        else if (!line.running && ++rows > columns * room) return 0;
    }
    if (!closing_break && end < layout.line_count()) return 0;
    // Beside frames the break may stand below the last column; without them it has a row of its own.
    if (frames.empty() && closing_break) ++rows;
    const int height = std::clamp((rows + columns - 1) / columns, 1, room);
    for (const auto& frame : frames) if (frame.first < end && frame.end > begin.line) return 0;
    // Rows that a frame blocks from side to side, such as those under a wide title, are passed over.
    const auto& geometry = layout.section_for(layout.line(begin.line).paragraph);
    int found = 0;
    for (int row = top; row < top + room; ++row) {
        const bool beside = std::any_of(frames.begin(), frames.end(), [&](const auto& frame) {
            return row >= frame.top - frame.vertical_gap && row < frame.top + frame.height + frame.vertical_gap; });
        int whole = columns;
        if (beside) for (int column = geometry.count - columns; column < geometry.count; ++column) {
            const int width = free_interval(row, column, geometry, frames).width;
            if (width && width != geometry.width) return 0;
            if (!width) --whole;
        }
        if (whole && whole != columns) return 0; // Some columns only: they no longer divide evenly.
        if (whole && ++found == height) return row - top + 1;
    }
    return 0;
}
SectionFlow compose_band(ViewPage& page, const Document& document, const Layout& layout,
                         const std::vector<FrameObstacle>& frames, int top, int first_column, int room, size_t limit, int& previous_height) {
    const BandStart begin{page.next, page.next_offset, page.lines.size(), page.fragments.size(), page.next_spacing};
    const int columns = layout.section_for(layout.line(begin.line).paragraph).count - first_column;
    size_t end = 0;
    if (const int height = counted_height(document, layout, frames, begin, top, columns, room, limit, end)) {
        SectionFlow even(page, document, layout, frames, top, first_column, height, limit);
        even.run();
        return even;
    }
    SectionFlow full(page, document, layout, frames, top, first_column, room, limit);
    full.run();
    if (!full.complete || full.page_end || full.forced_column || full.kept || full.break_kind) return full;
    const FlowCursor target{page.next, page.next_offset, page.next_spacing};
    int shortest = 1, longest = room;
    // With no obstacles this has the same rounded division and no trials or character work.
    if (frames.empty() && !begin.offset && !begin.spacing) {
        size_t consumed = 0;
        for (size_t index = begin.line; index < target.line; ++index)
            if (!layout.line(index).running || layout.line(index).break_rule) ++consumed;
        shortest = longest = std::clamp(static_cast<int>((consumed + columns - 1) / columns), 1, room);
    }
    // Try the old answer and its lower neighbor first. Both directions still
    // prove the same shortest height as the bounded binary search below.
    const auto fits = [&](int height) {
        begin.restore(page);
        SectionFlow trial(page, document, layout, frames, top, first_column, height, limit);
        trial.run();
        return FlowCursor{page.next, page.next_offset, page.next_spacing} == target;
    };
    if (shortest < longest && previous_height > 0) {
        const int hint = std::clamp(previous_height, shortest, longest);
        if (hint > shortest && fits(hint - 1)) longest = hint - 1;
        else for (int height = hint, step = 1; ; height = std::min(height + step, longest)) {
            // One height below is too small, so the first that fits is the shortest if it is the next one up.
            begin.restore(page);
            SectionFlow again(page, document, layout, frames, top, first_column, height, limit);
            again.run();
            const bool fitting = FlowCursor{page.next, page.next_offset, page.next_spacing} == target;
            if (fitting && height <= hint + 1) { previous_height = height; return again; }
            if (fitting) { longest = height; break; }
            shortest = std::min(height + 1, longest);
            if (height >= hint + 1) step *= 2;
            if (height == longest) break;
        }
    }
    while (shortest < longest) {
        const int height = shortest + (longest - shortest) / 2;
        if (fits(height)) longest = height;
        else shortest = height + 1;
    }
    if (!frames.empty()) previous_height = shortest;
    begin.restore(page);
    SectionFlow balanced(page, document, layout, frames, top, first_column, shortest, limit);
    balanced.run();
    // Section bands include their break rule, as ordinary Layout has always done.
    return balanced;
}
}

void compose_sections(ViewPage& page, const Document& document, const Layout& layout,
                      const std::vector<FrameObstacle>& frames, size_t limit, bool only_frames) {
    page.next = page.first; page.next_offset = page.first_offset; page.next_spacing = page.first_spacing;
    page.lines.clear(); page.fragments.clear();
    int top = page.body_top, first_column = 0;
    size_t band = 0;
    while (page.next < limit && top < page.body_top + page.body_height) {
        const auto& geometry = layout.section_for(layout.line(page.next).paragraph);
        if (first_column >= geometry.count) break;
        const int room = std::min(page.body_height, geometry.height) - (top - page.body_top);
        if (room <= 0) break;
        if (only_frames) {
            const auto& positioned = layout.positioned_paragraphs();
            const BandStart start{page.next, page.next_offset, 0, 0, page.next_spacing};
            size_t end = 0;
            const int height = counted_height(document, layout, frames, start, top, geometry.count - first_column, room, limit, end);
            const auto next_frame = std::lower_bound(positioned.begin(), positioned.end(), layout.line(page.next).paragraph);
            const bool holds_frame = next_frame != positioned.end() && layout.paragraph_line(*next_frame) < end;
            if (height && !holds_frame && !layout.line(page.next).running) {
                page.next = end; top += height; first_column = 0; ++band;
                continue;
            }
        }
        const auto begin = page.lines.size();
        // The frame-only pass can skip several bands before needing a cached height.
        if (page.band_heights.size() <= band) page.band_heights.resize(band + 1, 0);
        const auto flow = compose_band(page, document, layout, frames, top, first_column, room, limit, page.band_heights[band++]);
        if (flow.page_end || !flow.complete || flow.break_kind >= 2) break;
        if (flow.break_kind == 1) first_column = flow.column() + 1;
        else {
            // Frames have fixed page coordinates. They do not set the height of their anchor's band.
            int bottom = top;
            for (size_t place = begin; place < page.lines.size(); ++place) {
                const auto& line = page.lines[place];
                if (!layout.line(line.line).running &&
                    !std::binary_search(layout.positioned_paragraphs().begin(), layout.positioned_paragraphs().end(), line.text(layout).paragraph))
                    bottom = std::max(bottom, static_cast<int>(line.row - page.top) + 1);
            }
            top = bottom;
            first_column = 0;
        }
    }
}
} // namespace ep
