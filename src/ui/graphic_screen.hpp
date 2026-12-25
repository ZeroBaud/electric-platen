#pragma once
// Pictures on a text screen, for systems that can show them. Terminals do it with Sixel, a way to send
// pictures as text that DEC's printers and terminals began; Windows Terminal, xterm and others know it.
#include <memory>
#include <string>

#include "core/page_image.hpp"

namespace ep::ui {

// The part of an image from row `top`, `height` rows high, as Sixel data without its wrapping.
std::string sixel_data(const PageImage& image, int top, int height);

class GraphicScreen {
public:
    virtual ~GraphicScreen() = default;
    // The dots there are: between the first and last row of the screen, which stay text, or on all of it.
    virtual int width() const = 0;
    virtual int height() const = 0;
    virtual bool covers_text() const { return false; }
    // Shows an image of exactly that size. Only what changed since the last one is sent.
    virtual void show(const PageImage& image) = 0;
    // The screen was drawn over, or has another size: send everything next time.
    virtual void forget() = 0;
    // Whether keys are waiting: then drawing can wait until they are dealt with.
    virtual bool input_waiting() const = 0;
};
// Nothing if this screen can't show pictures; `reason` then says why, if there is something to do about it.
// `mode` is the video mode wanted on DOS, by name; the best one if there is none of that name.
std::unique_ptr<GraphicScreen> open_graphic_screen(std::string& reason, const std::string& mode);

}  // namespace ep::ui
