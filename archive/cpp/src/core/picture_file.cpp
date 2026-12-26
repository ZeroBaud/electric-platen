#include "core/picture_file.hpp"

#include <algorithm>
#include <cstdint>
#include <fstream>
#include <stdexcept>

#include "core/file_browser.hpp"

namespace ep {
namespace {
constexpr size_t kBytesToRead = 4096; // Enough for every header, and for a PostScript file's comments.

// A number stored in `length` bytes, or 0 past the end of what was read.
uint32_t number_at(const std::string& bytes, size_t place, size_t length, bool high_first = false) {
    if (place > bytes.size() || bytes.size() - place < length) return 0;
    uint32_t value = 0;
    for (size_t index = 0; index < length; ++index) {
        const size_t from = high_first ? place + index : place + length - 1 - index;
        value = value << 8 | static_cast<unsigned char>(bytes[from]);
    }
    return value;
}

// The shape is only used as a proportion, so sizes no picture has count as unknown.
void set_shape(PictureFile& picture, int64_t across, int64_t down) {
    constexpr int64_t largest = 100000;
    if (across <= 0 || down <= 0 || across > largest || down > largest) return;
    picture.across = static_cast<int>(across);
    picture.down = static_cast<int>(down);
}

// A TIFF file lists its facts in a table; entries 256 and 257 are width and height in dots.
void tiff_shape(const std::string& bytes, PictureFile& picture) {
    const bool high_first = bytes[0] == 'M';
    const uint32_t table = number_at(bytes, 4, 4, high_first);
    if (table >= bytes.size()) return;
    int64_t across = 0, down = 0;
    const uint32_t entries = number_at(bytes, table, 2, high_first);
    constexpr size_t entry_length = 12;
    for (size_t entry = 0; entry < entries; ++entry) {
        const size_t place = table + 2 + entry * entry_length;
        if (place + entry_length > bytes.size()) break;
        const uint32_t fact = number_at(bytes, place, 2, high_first);
        const size_t length = number_at(bytes, place + 2, 2, high_first) == 3 ? 2 : 4; // Type 3 is a short number.
        if (fact == 256) across = number_at(bytes, place + 8, length, high_first);
        if (fact == 257) down = number_at(bytes, place + 8, length, high_first);
    }
    set_shape(picture, across, down);
}

// "%%BoundingBox: left bottom right top" gives the corners of a PostScript picture.
void postscript_shape(const std::string& bytes, PictureFile& picture) {
    const std::string label = "%%BoundingBox:";
    const size_t found = bytes.find(label);
    if (found == std::string::npos) return;
    int64_t corners[4] = {};
    size_t place = found + label.size();
    for (auto& corner : corners) {
        while (place < bytes.size() && bytes[place] == ' ') ++place;
        const bool negative = place < bytes.size() && bytes[place] == '-';
        if (negative) ++place;
        if (place >= bytes.size() || bytes[place] < '0' || bytes[place] > '9') return; // Such as "(atend)".
        while (place < bytes.size() && bytes[place] >= '0' && bytes[place] <= '9' && corner < 1000000)
            corner = corner * 10 + bytes[place++] - '0';
        if (negative) corner = -corner;
    }
    set_shape(picture, corners[2] - corners[0], corners[3] - corners[1]);
}

bool begins_with(const std::string& bytes, const std::string& beginning) {
    return bytes.compare(0, beginning.size(), beginning) == 0;
}
} // namespace

const std::vector<std::string>& picture_kinds() {
    // Seen in Word 5.5's own Picture box, which was given one file of each kind (COVERAGE: pictures).
    static const std::vector<std::string> kinds = {"Capture", "PCX", "TIFF", "Lotus PIC", "HPGL", "Postscript", "print file"};
    return kinds;
}

PictureFile recognize_picture(const std::string& first_bytes) {
    PictureFile picture;
    const int first = first_bytes.empty() ? -1 : static_cast<unsigned char>(first_bytes[0]);
    // Word's screen captures are PCX files with another first byte. Both hold the corners in dots.
    constexpr int pcx_mark = 10, capture_mark = 205;
    constexpr size_t pcx_header = 128;
    if ((first == pcx_mark || first == capture_mark) && first_bytes.size() >= pcx_header && first_bytes[2] <= 1) {
        picture.kind = first == pcx_mark ? "PCX" : "Capture";
        const auto corner = [&](size_t place) { return static_cast<int64_t>(number_at(first_bytes, place, 2)); };
        set_shape(picture, corner(8) - corner(4) + 1, corner(10) - corner(6) + 1);
    } else if (begins_with(first_bytes, std::string("II*\0", 4)) || begins_with(first_bytes, std::string("MM\0*", 4))) {
        picture.kind = "TIFF";
        tiff_shape(first_bytes, picture);
    } else if (begins_with(first_bytes, "%!PS")) {
        picture.kind = "Postscript";
        postscript_shape(first_bytes, picture);
    } else if (begins_with(first_bytes, std::string("\1\0\0\0\1\0\10\0", 8))) {
        picture.kind = "Lotus PIC";
    }
    return picture;
}

PictureFile read_picture_file(const std::string& path) {
    std::ifstream file(path, std::ios::binary);
    std::string bytes(kBytesToRead, '\0');
    if (file) file.read(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    if (file.gcount() <= 0) throw std::runtime_error("This file can't be read, or is empty.");
    bytes.resize(static_cast<size_t>(file.gcount()));
    return recognize_picture(bytes);
}

std::string picture_link_name(const std::filesystem::path& picture, const std::filesystem::path& document) {
    const auto whole = full_path(picture).lexically_normal();
    std::filesystem::path name = whole;
    if (!document.empty()) {
        const auto below = whole.lexically_relative(containing_folder(full_path(document).lexically_normal()));
        if (!below.empty() && *below.begin() != "..") name = below;
    }
    auto text = name.string();
    if (name.is_relative() || starts_at_drive(text)) std::replace(text.begin(), text.end(), '/', '\\');
    return text;
}

std::filesystem::path picture_link_path(const std::string& name, const std::filesystem::path& document) {
    auto text = name;
    std::replace(text.begin(), text.end(), '\\', '/');
    const std::filesystem::path path(text);
    if (path.is_absolute() || starts_at_drive(text)) return path;
    const auto folder = containing_folder(document);
    return (folder.empty() ? std::filesystem::path(".") : folder) / path;
}
} // namespace ep
