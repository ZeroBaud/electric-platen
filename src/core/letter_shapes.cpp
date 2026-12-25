// TrueType outlines and their drawing. Written from the OpenType specification (version 1.9): the
// chapters "cmap" (format 4), "glyf", "head" and "loca". Hinting instructions are not followed.
#include "core/letter_shapes.hpp"

#include <algorithm>
#include <stdexcept>

namespace ep {
namespace {
// Numbers in the file have their high byte first. Reading outside the data gives zero.
int number(const std::string& bytes, size_t place) {
    return place + 2 > bytes.size() ? 0 : static_cast<uint8_t>(bytes[place]) << 8 | static_cast<uint8_t>(bytes[place + 1]);
}
int signed_number(const std::string& bytes, size_t place) { return static_cast<int16_t>(number(bytes, place)); }
size_t long_number(const std::string& bytes, size_t place) {
    return static_cast<size_t>(number(bytes, place)) << 16 | static_cast<size_t>(number(bytes, place + 2));
}

struct Dot { int across, down; }; // In 64ths of a dot.
struct Edge { Dot from, to; };

// A curve bent towards one point becomes short straight lines.
void add_curve(std::vector<Edge>& edges, Dot from, Dot bend, Dot to, int parts) {
    Dot last = from;
    for (int part = 1; part <= parts; ++part) {
        const int rest = parts - part;
        const auto mix = [&](int first, int middle, int end) {
            return (first * rest * rest + 2 * middle * rest * part + end * part * part) / (parts * parts);
        };
        const Dot next{mix(from.across, bend.across, to.across), mix(from.down, bend.down, to.down)};
        edges.push_back({last, next});
        last = next;
    }
}

int floor_dots(int sixty_fourths) { return sixty_fourths >> 6; }

LetterImage fill(const std::vector<Edge>& edges) {
    LetterImage image;
    if (edges.empty()) return image;
    int left = edges[0].from.across, right = left, top = edges[0].from.down, bottom = top;
    for (const auto& edge : edges) {
        left = std::min(left, edge.from.across); right = std::max(right, edge.from.across);
        top = std::min(top, edge.from.down); bottom = std::max(bottom, edge.from.down);
    }
    image.left = floor_dots(left);
    image.top = floor_dots(top);
    image.width = floor_dots(right) + 1 - image.left;
    image.height = floor_dots(bottom) + 1 - image.top;
    // Each row of dots is cut by eight lines. Along those, coverage is exact.
    constexpr int lines_per_dot = 8, line_step = 64 / lines_per_dot;
    struct Crossing { int across, turn; };
    std::vector<std::vector<Crossing>> crossings(static_cast<size_t>(image.height * lines_per_dot));
    const int origin = image.top * 64 + line_step / 2; // Where the first line cuts.
    for (const auto& edge : edges) {
        if (edge.from.down == edge.to.down) continue;
        const bool falls = edge.from.down < edge.to.down;
        const Dot high = falls ? edge.from : edge.to, low = falls ? edge.to : edge.from;
        for (int line = std::max(0, (high.down - origin + line_step - 1) / line_step); origin + line * line_step < low.down; ++line) {
            const int inside = origin + line * line_step - high.down;
            if (inside < 0) continue;
            crossings[static_cast<size_t>(line)].push_back({high.across + inside * (low.across - high.across) / (low.down - high.down), falls ? 1 : -1});
        }
    }
    std::vector<int> sums(static_cast<size_t>(image.width * image.height));
    for (size_t line = 0; line < crossings.size(); ++line) {
        auto& cuts = crossings[line];
        std::sort(cuts.begin(), cuts.end(), [](const Crossing& first, const Crossing& second) { return first.across < second.across; });
        int* row = sums.data() + line / lines_per_dot * static_cast<size_t>(image.width);
        int inside = 0;
        for (size_t cut = 0; cut + 1 < cuts.size(); ++cut) {
            inside += cuts[cut].turn;
            if (!inside) continue;
            const int from = cuts[cut].across - image.left * 64, to = cuts[cut + 1].across - image.left * 64;
            for (int dot = from / 64; dot * 64 < to && dot < image.width; ++dot)
                row[dot] += std::min(to, dot * 64 + 64) - std::max(from, dot * 64);
        }
    }
    image.ink.reserve(sums.size());
    for (const int sum : sums) image.ink.push_back(static_cast<uint8_t>(std::min(255, sum / 2))); // 8 lines of 64 are full.
    return image;
}
}  // namespace

LetterShapes::LetterShapes(const std::string& path) : file_(path, std::ios::binary) {
    const auto header = read(0, 12);
    if (long_number(header, 0) != 0x00010000) throw std::runtime_error("Not a TrueType font: " + path);
    const size_t count = static_cast<size_t>(number(header, 4));
    const auto list = read(12, count * 16);
    for (size_t entry = 0; entry < count; ++entry)
        tables_[list.substr(entry * 16, 4)] = {long_number(list, entry * 16 + 8), long_number(list, entry * 16 + 12)};
    const auto table = [&](const char* name) { return read(tables_[name].first, tables_[name].second); };
    const auto head = table("head");
    units_ = number(head, 18);
    long_places_ = number(head, 50);
    places_ = table("loca");
    letters_ = table("cmap");
    // The table for Windows, whose letters are Unicode numbers.
    for (size_t entry = 0; entry < static_cast<size_t>(number(letters_, 2)); ++entry) {
        const size_t place = 4 + entry * 8;
        if (number(letters_, place) == 3 && number(letters_, place + 2) == 1) letter_table_ = long_number(letters_, place + 4);
    }
    if (units_ < 16 || !letter_table_ || number(letters_, letter_table_) != 4 || places_.empty())
        throw std::runtime_error("Unusable font: " + path);
}

std::string LetterShapes::read(size_t place, size_t length) {
    constexpr size_t most = 1 << 20; // More is a damaged file.
    std::string bytes(std::min(length, most), '\0');
    file_.clear();
    file_.seekg(static_cast<std::streamoff>(place));
    file_.read(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    bytes.resize(static_cast<size_t>(std::max<std::streamsize>(0, file_.gcount())));
    return bytes;
}

// 0 for letters the font hasn't got.
size_t LetterShapes::shape_number(char32_t letter) const {
    if (letter > 0xFFFF) return 0;
    const int wanted = static_cast<int>(letter);
    const size_t count = static_cast<size_t>(number(letters_, letter_table_ + 6)) / 2;
    const size_t ends = letter_table_ + 14, starts = ends + count * 2 + 2, steps = starts + count * 2, ranges = steps + count * 2;
    for (size_t part = 0; part < count; ++part) {
        if (wanted > number(letters_, ends + part * 2)) continue;
        const int start = number(letters_, starts + part * 2);
        if (wanted < start) return 0;
        const int step = number(letters_, steps + part * 2), range = number(letters_, ranges + part * 2);
        if (!range) return static_cast<size_t>((wanted + step) & 0xFFFF);
        const int shape = number(letters_, ranges + part * 2 + static_cast<size_t>(range + 2 * (wanted - start)));
        return shape ? static_cast<size_t>((shape + step) & 0xFFFF) : 0;
    }
    return 0;
}

void LetterShapes::add_outline(size_t shape, Outline& outline, int depth) {
    const auto place = [&](size_t index) {
        return long_places_ ? long_number(places_, index * 4) : static_cast<size_t>(number(places_, index * 2)) * 2;
    };
    const size_t from = place(shape), to = place(shape + 1);
    if (to <= from) return; // A space has no outline.
    const auto bytes = read(tables_["glyf"].first + from, to - from);
    const int curves = signed_number(bytes, 0);
    size_t at = 10;
    if (curves < 0) { // Made of other shapes, such as a letter and its accent.
        constexpr int deepest = 5;
        if (depth >= deepest) return;
        int flags = 0;
        do {
            flags = number(bytes, at);
            const size_t part = static_cast<size_t>(number(bytes, at + 2));
            at += 4;
            int across = 0, up = 0;
            if (flags & 1) { across = signed_number(bytes, at); up = signed_number(bytes, at + 2); at += 4; }
            else if (at + 2 <= bytes.size()) { across = static_cast<int8_t>(bytes[at]); up = static_cast<int8_t>(bytes[at + 1]); at += 2; }
            constexpr int one = 1 << 14;
            int scale[4] = {one, 0, 0, one};
            if (flags & 8) { scale[0] = scale[3] = signed_number(bytes, at); at += 2; }
            else if (flags & 0x40) { scale[0] = signed_number(bytes, at); scale[3] = signed_number(bytes, at + 2); at += 4; }
            else if (flags & 0x80) { for (size_t value = 0; value < 4; ++value) scale[value] = signed_number(bytes, at + value * 2); at += 8; }
            if (!(flags & 2)) across = up = 0; // Matched by points rather than moved: no letter we print needs it.
            Outline added;
            add_outline(part, added, depth + 1);
            for (auto& curve : added) {
                for (auto& point : curve) {
                    const int old_across = point.across, old_up = point.up;
                    point.across = (old_across * scale[0] + old_up * scale[2]) / one + across;
                    point.up = (old_across * scale[1] + old_up * scale[3]) / one + up;
                }
                outline.push_back(std::move(curve));
            }
        } while ((flags & 0x20) && at < bytes.size());
        return;
    }
    std::vector<size_t> ends;
    for (int curve = 0; curve < curves; ++curve, at += 2) ends.push_back(static_cast<size_t>(number(bytes, at)));
    const size_t count = ends.empty() ? 0 : ends.back() + 1;
    if (count > bytes.size() * 256) return;
    at += 2 + static_cast<size_t>(number(bytes, at)); // Past the hinting instructions.
    std::vector<uint8_t> flags;
    while (flags.size() < count && at < bytes.size()) {
        const auto flag = static_cast<uint8_t>(bytes[at++]);
        const int repeats = (flag & 8) && at < bytes.size() ? static_cast<uint8_t>(bytes[at++]) : 0;
        flags.insert(flags.end(), static_cast<size_t>(repeats) + 1, flag);
    }
    if (flags.size() < count) return;
    std::vector<Point> points(count);
    const auto places = [&](int short_flag, int same_flag, auto field) {
        int value = 0;
        for (size_t point = 0; point < count; ++point) {
            if (flags[point] & short_flag) {
                const int step = at < bytes.size() ? static_cast<uint8_t>(bytes[at]) : 0;
                ++at;
                value += flags[point] & same_flag ? step : -step;
            } else if (!(flags[point] & same_flag)) { value += signed_number(bytes, at); at += 2; }
            points[point].*field = value;
        }
    };
    places(2, 16, &Point::across);
    places(4, 32, &Point::up);
    size_t first = 0;
    for (const size_t end : ends) {
        if (end < first || end >= count) return;
        std::vector<Point> curve;
        for (size_t point = first; point <= end; ++point) {
            curve.push_back(points[point]);
            curve.back().on_line = flags[point] & 1;
        }
        outline.push_back(std::move(curve));
        first = end + 1;
    }
}

LetterImage LetterShapes::draw(char32_t letter, int size, int shift) {
    Outline outline;
    const size_t shape = shape_number(letter);
    if (shape) add_outline(shape, outline, 0);
    else { // These fonts' own shape for a missing letter is empty; a box shows that something is there.
        const int low = 0, high = units_ * 2 / 3, left = units_ / 16, right = units_ / 2, pen = units_ / 20;
        outline.push_back({{left, low, true}, {left, high, true}, {right, high, true}, {right, low, true}});
        outline.push_back({{left + pen, low + pen, true}, {right - pen, low + pen, true}, {right - pen, high - pen, true}, {left + pen, high - pen, true}});
    }
    const auto dot = [&](const Point& point) {
        const auto scaled = [&](int value) { return static_cast<int>(static_cast<long long>(value) * size / units_); };
        return Dot{scaled(point.across) + shift, -scaled(point.up)};
    };
    const auto between = [](Dot first, Dot second) { return Dot{(first.across + second.across) / 2, (first.down + second.down) / 2}; };
    const int parts = std::clamp(size / 64 / 6, 3, 10); // Larger letters show their corners sooner.
    std::vector<Edge> edges;
    for (const auto& curve : outline) {
        if (curve.size() < 2) continue;
        // Two bends in a row have a point of the line halfway between them.
        const Dot start = curve[0].on_line ? dot(curve[0]) : curve.back().on_line ? dot(curve.back()) : between(dot(curve[0]), dot(curve.back()));
        Dot last = start;
        std::optional<Dot> bend;
        const auto to = [&](Dot next) {
            if (bend) add_curve(edges, last, *bend, next, parts);
            else edges.push_back({last, next});
            last = next;
            bend.reset();
        };
        for (size_t index = curve[0].on_line ? 1 : 0; index < curve.size(); ++index) {
            const Dot next = dot(curve[index]);
            if (curve[index].on_line) { to(next); continue; }
            if (bend) to(between(*bend, next));
            bend = next;
        }
        to(start);
    }
    return fill(edges);
}

}  // namespace ep
