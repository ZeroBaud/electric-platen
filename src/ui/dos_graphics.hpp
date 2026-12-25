#pragma once
// The graphics modes of a PC's video card, for the DOS version's Print Preview.
#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "ui/graphic_screen.hpp"

namespace ep::ui {

struct VideoMode {
    int number = 0; // The BIOS's, or VESA's from 100h.
    int width = 0, height = 0, colors = 0;
    std::string name() const { // As ep.ini has it, such as 640x480x16.
        return std::to_string(width) + 'x' + std::to_string(height) + 'x' + std::to_string(colors);
    }
    std::string label() const { return std::to_string(width) + 'x' + std::to_string(height) + ", " + std::to_string(colors) + " colors"; }
};

// Sixteen colors that do for a page: six grays, for smooth letters, and ten others. The numbers are page colors.
const std::array<uint8_t, 16>& few_colors();
// Which of those shows a page color at some dot. Grays take the nearest; other colors are mixed from dots.
uint8_t few_color(uint8_t color, int row, int column);

// What this card reports, the most capable last; nothing on other systems.
std::vector<VideoMode> video_modes();
// The mode of that name, or the best one that any later monitor shows, if there is none.
const VideoMode* choose_video_mode(const std::vector<VideoMode>& modes, const std::string& name);
// Switches the card to it, and back to the text screen when the result is deleted.
std::unique_ptr<GraphicScreen> open_video_mode(const VideoMode& mode);
// Shows a mode for a few seconds. True if a key says that the monitor can show it.
bool try_video_mode(const VideoMode& mode, PageArtist& artist);

}  // namespace ep::ui
