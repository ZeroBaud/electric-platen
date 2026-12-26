#ifndef EP_LETTER_SHAPES_H
#define EP_LETTER_SHAPES_H
#include <stdint.h>
/* Disk-backed TrueType outlines, without hinting, as in the C++ version. */
typedef struct LetterShapes LetterShapes;
typedef struct { int left, top, width, height; uint8_t *ink; } LetterImage;
LetterShapes *letter_shapes_open(const char *path);
void letter_shapes_close(LetterShapes *font);
/* Size and shift are in 64ths of a dot. Size is limited to 8192; ink to 8192 bytes,
   outlines to 768 points per component and 1024 flattened edges. Zero reports any limit or read/allocation failure. */
int letter_shapes_draw(LetterShapes *font, uint32_t letter, int32_t size, int shift, LetterImage *image);
void letter_image_free(LetterImage *image);
#endif
