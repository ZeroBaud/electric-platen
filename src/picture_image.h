#ifndef EP_PICTURE_IMAGE_H
#define EP_PICTURE_IMAGE_H
#include <stdint.h>
/* A disk-backed PCX or SCR image. Only one decoded row stays in memory. */
typedef struct PictureImage PictureImage;
PictureImage *picture_image_open(const char *path);
void picture_image_close(PictureImage *picture);
int picture_image_width(const PictureImage *picture);
int picture_image_height(const PictureImage *picture);
/* The returned RGB row stays valid until the next read. NULL means damaged data or no memory. */
const uint32_t *picture_image_row(PictureImage *picture, int row);
#endif
