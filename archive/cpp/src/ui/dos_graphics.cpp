// Video modes on DOS. BIOS calls: IBM's video BIOS, interrupt 10h, functions 0, 10h, 11h, 12h and 1Ah.
// SVGA: VESA BIOS Extension 1.2, functions 4F00h, 4F01h, 4F02h and 4F05h (memory in banks at A000h).
// 16 colors: four planes at A000h, chosen with the sequencer's map mask (port 3C4h, register 2).
#include "ui/dos_graphics.hpp"

#include <algorithm>

#include "ui/curses.hpp"
#include "ui/tui.hpp"

#if defined(__DJGPP__)
#include <dpmi.h>
#include <go32.h>
#include <pc.h>
#include <sys/farptr.h>
#include <sys/movedata.h>
#endif

namespace ep::ui {

const std::array<uint8_t, 16>& few_colors() {
    static const auto colors = [] {
        constexpr std::array<uint32_t, 16> wanted{0x000000, 0x444444, 0x777777, 0xAAAAAA, 0xDDDDDD, 0xFFFFFF, 0xFF0000, 0x00FF00,
            0x0000FF, 0xFFFF00, 0x00FFFF, 0xFF00FF, 0x990000, 0x009900, 0x000099, 0x009999};
        std::array<uint8_t, 16> found{};
        for (size_t index = 0; index < wanted.size(); ++index) found[index] = nearest_page_color(wanted[index]);
        return found;
    }();
    return colors;
}

uint8_t few_color(uint8_t color, int row, int column) {
    // For each color, the answer at each dot of a square of four by four.
    static const auto table = [] {
        std::vector<uint8_t> answers(static_cast<size_t>(kPageColors) * 16);
        constexpr std::array<int, 16> order{0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5}; // Bayer's.
        for (int number = 0; number < kPageColors; ++number) {
            const auto& few = few_colors();
            const bool solid = number < kPageGrays || std::find(few.begin(), few.end(), number) != few.end();
            for (size_t dot = 0; dot < 16; ++dot) {
                const auto shown = page_color(number);
                const int moved = solid ? 0 : (order[dot] * 2 - 15) * 5; // Up to 75 lighter or darker.
                long nearest = 0;
                for (size_t choice = 0; choice < few_colors().size(); ++choice) {
                    const auto other = page_color(few_colors()[choice]);
                    long away = 0;
                    for (const int shift : {0, 8, 16}) {
                        const long far = std::clamp(static_cast<int>(shown >> shift & 255) + moved, 0, 255) - static_cast<int>(other >> shift & 255);
                        away += far * far;
                    }
                    if (choice && away >= nearest) continue;
                    nearest = away;
                    answers[static_cast<size_t>(number) * 16 + dot] = static_cast<uint8_t>(choice);
                }
            }
        }
        return answers;
    }();
    return table[static_cast<size_t>(color) * 16 + static_cast<size_t>((row & 3) * 4 + (column & 3))];
}

const VideoMode* choose_video_mode(const std::vector<VideoMode>& modes, const std::string& name) {
    const VideoMode* best = nullptr;
    for (const auto& mode : modes) {
        if (mode.name() == name) return &mode;
        if (mode.width <= 800) best = &mode;
    }
    return best;
}

#if defined(__DJGPP__)
namespace {
__dpmi_regs video_call(unsigned short ax, unsigned short bx = 0, unsigned short cx = 0, unsigned short dx = 0) {
    __dpmi_regs registers{};
    registers.x.ax = ax; registers.x.bx = bx; registers.x.cx = cx; registers.x.dx = dx;
    __dpmi_int(0x10, &registers);
    return registers;
}
// A VESA call that answers in memory; false if the card doesn't know it.
bool vesa_answer(unsigned short function, unsigned short mode, std::array<uint8_t, 512>& answer) {
    answer.fill(0);
    dosmemput(answer.data(), answer.size(), __tb);
    __dpmi_regs registers{};
    registers.x.ax = function;
    registers.x.cx = mode;
    registers.x.es = __tb >> 4;
    registers.x.di = __tb & 15;
    __dpmi_int(0x10, &registers);
    dosmemget(__tb, answer.size(), answer.data());
    return registers.x.ax == 0x004F;
}
bool is_vga() { return video_call(0x1A00).h.al == 0x1A; }

constexpr unsigned kVideoMemory = 0xA0000, kBankSize = 0x10000;

class VideoScreen : public GraphicScreen {
public:
    explicit VideoScreen(const VideoMode& mode) : mode_(mode), vga_(is_vga()) {
        // BIOS data: rows less one and the height of a letter, for the way back.
        text_mode_ = _farpeekb(_dos_ds, 0x449) & 127;
        text_rows_ = _farpeekb(_dos_ds, 0x484) + 1;
        letter_height_ = _farpeekw(_dos_ds, 0x485);
        enable_mouse(false); // The driver would draw its pointer into the page.
    }
    ~VideoScreen() override { if (begun_) back_to_text(); }
    VideoScreen(const VideoScreen&) = delete;
    VideoScreen& operator=(const VideoScreen&) = delete;

    int width() const override { return mode_.width; }
    int height() const override { return mode_.height; }
    bool covers_text() const override { return true; }
    void forget() override { sums_.clear(); }
    bool input_waiting() const override {
        // Not before the first picture, so that there always is one.
        return begun_ && _farpeekw(_dos_ds, 0x41A) != _farpeekw(_dos_ds, 0x41C); // BIOS data: the keys' queue isn't empty.
    }
    void show(const PageImage& image) override {
        if (!begun_) begin(); // Not before there is something to see.
        const int rows = std::min(image.height, mode_.height);
        const bool all = sums_.empty();
        sums_.resize(static_cast<size_t>(rows));
        std::array<std::vector<uint8_t>, 4> planes;
        for (auto& plane : planes) plane.resize(static_cast<size_t>(mode_.width / 8));
        for (int row = 0; row < rows; ++row) {
            const uint8_t* dots = image.dots.data() + static_cast<size_t>(row) * static_cast<size_t>(image.width);
            uint32_t sum = 2166136261U; // Rows whose sum stays the same needn't be sent. (FNV-1a)
            for (int column = 0; column < mode_.width; ++column) sum = (sum ^ dots[column]) * 16777619U;
            if (!all && sums_[static_cast<size_t>(row)] == sum) continue;
            sums_[static_cast<size_t>(row)] = sum;
            if (mode_.colors == 256) { send_row(dots, static_cast<unsigned>(row)); continue; }
            for (int cell = 0; cell < mode_.width / 8; ++cell) {
                std::array<unsigned, 4> bits{};
                for (int dot = 0; dot < 8; ++dot) {
                    const unsigned color = few_color(dots[cell * 8 + dot], row, dot);
                    for (size_t plane = 0; plane < 4; ++plane) bits[plane] = bits[plane] << 1 | (color >> plane & 1);
                }
                for (size_t plane = 0; plane < 4; ++plane) planes[plane][static_cast<size_t>(cell)] = static_cast<uint8_t>(bits[plane]);
            }
            for (unsigned plane = 0; plane < 4; ++plane) {
                outportw(0x3C4, static_cast<unsigned short>(0x100U << plane | 2)); // Map mask.
                dosmemput(planes[plane].data(), planes[plane].size(), kVideoMemory + static_cast<unsigned>(row * mode_.width / 8));
            }
        }
        if (mode_.colors == 16) outportw(0x3C4, 0x0F02); // All planes again.
    }

private:
    void begin() {
        begun_ = true;
        if (mode_.number < 0x100) video_call(static_cast<unsigned short>(mode_.number));
        else {
            std::array<uint8_t, 512> about{};
            vesa_answer(0x4F01, static_cast<unsigned short>(mode_.number), about);
            const auto word = [&](size_t place) { return static_cast<unsigned>(about[place] | about[place + 1] << 8); };
            bank_step_ = std::max(1U, word(4)) * 1024;
            line_length_ = std::max(static_cast<unsigned>(mode_.width), word(16));
            if (video_call(0x4F02, static_cast<unsigned short>(mode_.number)).x.ax != 0x004F)
                throw std::runtime_error("The video card can't show " + mode_.label());
        }
        load_palette();
    }
    void send_row(const uint8_t* dots, unsigned row) {
        unsigned place = row * line_length_, left = static_cast<unsigned>(mode_.width);
        while (left) { // A row can lie across two banks.
            const unsigned bank = place / kBankSize, inside = place % kBankSize, count = std::min(left, kBankSize - inside);
            if (bank != bank_) {
                bank_ = bank;
                video_call(0x4F05, 0, 0, static_cast<unsigned short>(bank * (kBankSize / bank_step_)));
            }
            dosmemput(dots, count, kVideoMemory + inside);
            dots += count; place += count; left -= count;
        }
    }
    void load_palette() {
        for (int number = 0; number < (mode_.colors == 256 ? kPageColors : 16); ++number) {
            const auto color = page_color(mode_.colors == 256 ? number : few_colors()[static_cast<size_t>(number)]);
            if (mode_.colors == 16) {
                // An EGA has two bits for each color; a VGA is told to use its own table in order.
                const auto bits = [&](int shift, int high, int low) {
                    const auto level = ((color >> shift & 255) + 42) / 85;
                    return (level >> 1) << high | (level & 1) << low;
                };
                const auto ega = bits(16, 2, 5) | bits(8, 1, 4) | bits(0, 0, 3);
                video_call(0x1000, static_cast<unsigned short>((vga_ ? static_cast<unsigned>(number) : ega) << 8 | static_cast<unsigned>(number)));
            }
            if (!vga_) continue;
            outportb(0x3C8, static_cast<unsigned char>(number)); // The VGA's table has six bits for each part.
            for (const int shift : {16, 8, 0}) outportb(0x3C9, static_cast<unsigned char>((color >> shift & 255) >> 2));
        }
    }
    void back_to_text() {
        video_call(static_cast<unsigned short>(text_mode_));
        if (text_rows_ > 25) video_call(letter_height_ == 8 ? 0x1112 : 0x1111); // 43 or 50 rows: the small letters.
        video_call(0x1003); // Bright backgrounds instead of blinking, as curses had it.
        screen_was_replaced();
    }

    VideoMode mode_;
    bool vga_;
    bool begun_ = false; // The card is in that mode.
    int text_mode_ = 3, text_rows_ = 25, letter_height_ = 16;
    unsigned bank_step_ = kBankSize, line_length_ = 0, bank_ = ~0U;
    std::vector<uint32_t> sums_; // Of each row on the screen.
};
}  // namespace

std::vector<VideoMode> video_modes() {
    std::vector<VideoMode> modes;
    const bool vga = is_vga();
    const auto ega = video_call(0x1200, 0x10).h; // BL: 0 for 64 KB to 3 for 256 KB; unchanged on older cards.
    if (vga || (ega.bl >= 1 && ega.bl <= 3 && ega.bh == 0)) modes.push_back({0x10, 640, 350, 16});
    if (!vga) return modes;
    modes.push_back({0x12, 640, 480, 16});
    std::array<uint8_t, 512> answer{};
    if (!vesa_answer(0x4F00, 0, answer) || std::string(answer.begin(), answer.begin() + 4) != "VESA") return modes;
    for (const VideoMode mode : {VideoMode{0x101, 640, 480, 256}, VideoMode{0x103, 800, 600, 256}, VideoMode{0x105, 1024, 768, 256}}) {
        const bool known = vesa_answer(0x4F01, static_cast<unsigned short>(mode.number), answer);
        // Bits: the mode is there, and its memory can be written through the window at A000h.
        const unsigned window = answer[8] | answer[9] << 8, step = answer[4] | answer[5] << 8;
        if (known && (answer[0] & 1) && (answer[2] & 5) == 5 && window == kVideoMemory >> 4 && step && step <= 64 && 64 % step == 0) modes.push_back(mode);
    }
    return modes;
}
std::unique_ptr<GraphicScreen> open_video_mode(const VideoMode& mode) { return std::make_unique<VideoScreen>(mode); }
#else
std::vector<VideoMode> video_modes() { return {}; }
std::unique_ptr<GraphicScreen> open_video_mode(const VideoMode&) { return nullptr; }
#endif

bool try_video_mode(const VideoMode& mode, PageArtist& artist) {
    const auto screen = open_video_mode(mode);
    if (!screen) return false;
    PageImage image(screen->width(), screen->height(), kPageWhite);
    const int step = image.width / 16;
    for (int color = 0; color < 16; ++color)
        paint(image, color * step, image.height / 2, (color + 1) * step, image.height * 3 / 4, few_colors()[static_cast<size_t>(color)]);
    paint(image, 0, 0, image.width, 2, kPageBlack); // A frame, to see that nothing is cut off.
    paint(image, 0, image.height - 2, image.width, image.height, kPageBlack);
    paint(image, 0, 0, 2, image.height, kPageBlack);
    paint(image, image.width - 2, 0, image.width, image.height, kPageBlack);
    artist.write(image, mode.label(), 24, 60, 28, kPageBlack, true);
    artist.write(image, "Can you read this, with a line along all four edges?", 24, 100, 16, kPageBlack);
    artist.write(image, "Press Enter to use this screen, or any other key to go back.", 24, 125, 16, kPageBlack);
    constexpr int seconds = 10;
    for (int left = seconds; left > 0; --left) {
        paint(image, 24, 135, image.width - 24, 160, kPageWhite);
        artist.write(image, "Going back by itself in " + std::to_string(left), 24, 150, 16, kPageBlack);
        screen->show(image);
        wint_t key = 0;
        if (wait_for_key(&key, 1000) != ERR) return key == L'\n' || key == L'\r';
    }
    return false;
}

}  // namespace ep::ui
