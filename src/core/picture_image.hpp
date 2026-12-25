#pragma once
// The pictures themselves, for showing and printing. Only PCX files and Word's own screen captures can
// be read so far; a capture is a PCX file with another first byte.
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace ep {
struct PictureImage {
    int width = 0, height = 0;
    std::vector<uint32_t> palette; // Red, green and blue in the low 24 bits; empty when each dot has its own color.
    std::vector<uint8_t> dots;     // One byte for each dot with a palette, otherwise three.
    uint32_t color(int across, int down) const;
};
// Nothing when the bytes are damaged or of a kind that can't be read.
std::optional<PictureImage> read_picture_image(const std::string& bytes);
// The file a document's picture link means. DOS names match without letter case.
std::optional<std::filesystem::path> find_picture_file(const std::string& name, const std::filesystem::path& document);
}  // namespace ep
