// PCX: a 128 byte header, then rows of packed bytes, color plane after color plane
// (ZSoft Technical Reference Manual, revision 5). Checked against Word 5.5's RIBBON.SCR sample.
#include "core/picture_image.hpp"

#include <algorithm>

#include "core/file_browser.hpp"
#include "core/picture_file.hpp"

namespace ep {

uint32_t PictureImage::color(int across, int down) const {
    const size_t dot = static_cast<size_t>(down) * static_cast<size_t>(width) + static_cast<size_t>(across);
    if (!palette.empty()) return palette[std::min<size_t>(dots[dot], palette.size() - 1)];
    return static_cast<uint32_t>(dots[dot * 3]) << 16 | static_cast<uint32_t>(dots[dot * 3 + 1]) << 8 | dots[dot * 3 + 2];
}

std::optional<PictureImage> read_picture_image(const std::string& bytes) {
    constexpr size_t header = 128;
    const auto byte = [&](size_t place) { return static_cast<uint8_t>(bytes[place]); };
    const auto pair = [&](size_t place) { return byte(place) | byte(place + 1) << 8; };
    if (bytes.size() <= header || (byte(0) != 0x0A && byte(0) != 0xCD) || byte(2) != 1) return {};
    const int bits = byte(3), planes = byte(65);
    PictureImage image;
    image.width = pair(8) - pair(4) + 1;
    image.height = pair(10) - pair(6) + 1;
    const size_t row_bytes = static_cast<size_t>(pair(66));
    constexpr int largest = 8000; // Damaged headers mustn't ask for all memory.
    const bool by_plane = bits == 1 && planes >= 1 && planes <= 4;
    const bool by_byte = bits == 8 && (planes == 1 || planes == 3);
    if ((!by_plane && !by_byte) || image.width < 1 || image.height < 1 || image.width > largest || image.height > largest ||
        static_cast<long>(image.width) * image.height > 16'000'000L ||
        row_bytes * 8 < static_cast<size_t>(image.width) * static_cast<size_t>(bits)) return {};
    const auto color_at = [&](size_t place) {
        return static_cast<uint32_t>(byte(place)) << 16 | static_cast<uint32_t>(byte(place + 1)) << 8 | byte(place + 2);
    };
    if (by_plane && planes == 1) image.palette = {0x000000, 0xFFFFFF};
    else if (by_plane) for (size_t entry = 0; entry < (size_t(1) << planes); ++entry) image.palette.push_back(color_at(16 + entry * 3));
    else if (planes == 1) { // 256 colors stand at the end of the file, after a byte of 12.
        constexpr size_t table = 768;
        if (bytes.size() < header + table + 1 || byte(bytes.size() - table - 1) != 12) return {};
        for (size_t entry = 0; entry < 256; ++entry) image.palette.push_back(color_at(bytes.size() - table + entry * 3));
    }
    const size_t width = static_cast<size_t>(image.width), dot_bytes = planes == 3 && bits == 8 ? 3 : 1;
    image.dots.assign(width * static_cast<size_t>(image.height) * dot_bytes, 0);
    size_t at = header;
    int repeat = 0;
    uint8_t value = 0;
    for (size_t row = 0; row < static_cast<size_t>(image.height); ++row)
        for (size_t plane = 0; plane < static_cast<size_t>(planes); ++plane)
            for (size_t place = 0; place < row_bytes; ++place) {
                if (!repeat) { // Two high bits set: the others count how often the next byte comes.
                    if (at >= bytes.size()) return {};
                    value = byte(at++);
                    repeat = 1;
                    if (value >= 0xC0) {
                        repeat = value & 0x3F;
                        if (at >= bytes.size() || !repeat) return {};
                        value = byte(at++);
                    }
                }
                --repeat;
                if (by_byte) {
                    if (place < width) image.dots[(row * width + place) * dot_bytes + (dot_bytes == 3 ? plane : 0)] = value;
                } else for (size_t bit = 0; bit < 8 && place * 8 + bit < width; ++bit)
                    if (value & 0x80 >> bit) image.dots[row * width + place * 8 + bit] |= static_cast<uint8_t>(1 << plane);
            }
    return image;
}

std::optional<std::filesystem::path> find_picture_file(const std::string& name, const std::filesystem::path& document) {
    std::error_code error;
    const auto path = picture_link_path(name, document);
    const auto wanted = folded_name(path.filename().string());
    for (std::filesystem::directory_iterator entry(containing_folder(path), error), end; !error && entry != end; entry.increment(error))
        if (folded_name(entry->path().filename().string()) == wanted) return entry->path();
    return {};
}
}  // namespace ep
