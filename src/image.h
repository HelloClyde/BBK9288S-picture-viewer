#ifndef VIEWER_IMAGE_H
#define VIEWER_IMAGE_H

#include <stdint.h>

typedef struct {
    uint8_t *gray;
    unsigned width;
    unsigned height;
} Image;

typedef enum {
    IMAGE_OK,
    IMAGE_READ_ERROR,
    IMAGE_FORMAT,
    IMAGE_TOO_LARGE,
    IMAGE_MEMORY,
    IMAGE_BAD_PATH
} ImageResult;

ImageResult image_load(const char *path, Image *image);
void image_release(Image *image);

#endif
