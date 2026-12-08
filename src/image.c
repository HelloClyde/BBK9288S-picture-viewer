#include "image.h"
#include <stdlib.h>
#include <string.h>

#ifdef VIEWER_9288S
typedef bb9288_file_t PictureFile;
#define picture_open bb9288_fs_fopen
#define picture_close bb9288_fs_fclose
#define picture_read bb9288_fs_fread
/* Firmware fseek returns the new offset on success. */
#define picture_seek(file, offset, origin) (bb9288_fs_fseek(file, offset, origin) < 0 ? -1 : 0)
#define picture_tell bb9288_fs_ftell
#else
#include <stdio.h>
typedef FILE PictureFile;
#define picture_open fopen
#define picture_close fclose
#define picture_read fread
#define picture_seek fseek
#define picture_tell ftell
#endif

enum {
    FILE_BYTES_MAX = 32 * 1024 * 1024,
    SOURCE_SIDE_MAX = 8192,
    SOURCE_PIXELS_MAX = 16 * 1000 * 1000,
    CACHE_SIDE_MAX = 768,
    CACHE_PIXELS_MAX = 320 * 1024,
    STB_BYTES_MAX = 1248 * 1024
};

typedef struct {
    PictureFile *file;
    unsigned size;
    unsigned position;
} ImageInput;

static size_t input_read(ImageInput *input, void *data, size_t count)
{
    unsigned available = input->size - input->position;
    if (count > available)
        count = available;
    if (!count)
        return 0;
    size_t got = picture_read(data, 1, count, input->file);
    if (got > count)
        return 0;
    input->position += (unsigned)got;
    return got;
}

static int input_seek(ImageInput *input, unsigned position)
{
    if (position > input->size)
        return 0;
    if (position != input->position && picture_seek(input->file, (long)position, SEEK_SET) != 0)
        return 0;
    input->position = position;
    return 1;
}

static unsigned little16(const uint8_t *data)
{
    return data[0] | ((unsigned)data[1] << 8);
}

static uint32_t little32(const uint8_t *data)
{
    return little16(data) | ((uint32_t)little16(data + 2) << 16);
}

static uint32_t big32(const uint8_t *data)
{
    return ((uint32_t)data[0] << 24) | ((uint32_t)data[1] << 16) |
           ((uint32_t)data[2] << 8) | data[3];
}

static ImageResult check_dimensions(unsigned width, unsigned height)
{
    if (!width || !height)
        return IMAGE_READ_ERROR;
    if (width > SOURCE_SIDE_MAX || height > SOURCE_SIDE_MAX || width * height > SOURCE_PIXELS_MAX)
        return IMAGE_TOO_LARGE;
    return IMAGE_OK;
}

static unsigned cache_shift(unsigned width, unsigned height)
{
    unsigned shift = 0;
    while (width > CACHE_SIDE_MAX || height > CACHE_SIDE_MAX || width * height > CACHE_PIXELS_MAX) {
        width = (width + 1) >> 1;
        height = (height + 1) >> 1;
        ++shift;
    }
    return shift;
}

static ImageResult allocate_image(Image *image, unsigned width, unsigned height, unsigned shift)
{
    unsigned mask = (1u << shift) - 1;
    image->width = (width + mask) >> shift;
    image->height = (height + mask) >> shift;
    image->gray = malloc(image->width * image->height);
    return image->gray ? IMAGE_OK : IMAGE_MEMORY;
}

static uint8_t luminance(unsigned red, unsigned green, unsigned blue)
{
    return (uint8_t)((77 * red + 150 * green + 29 * blue + 128) >> 8);
}

static uint8_t on_white(unsigned gray, unsigned alpha)
{
    if (alpha == 255)
        return (uint8_t)gray;
    unsigned value = gray * alpha + 255 * (255 - alpha) + 127;
    return (uint8_t)((value + 1 + (value >> 8)) >> 8);
}

#include "../third_party/tjpgd/tjpgd.c"

typedef struct {
    ImageInput *input;
    Image *image;
    unsigned shift;
} JpegImage;

static size_t jpeg_input(JDEC *decoder, uint8_t *buffer, size_t size)
{
    ImageInput *input = ((JpegImage *)decoder->device)->input;
    if (buffer)
        return input_read(input, buffer, size);
    return input_seek(input, input->position + (unsigned)size) ? size : 0;
}

static int jpeg_output(JDEC *decoder, void *pixels, JRECT *rect)
{
    JpegImage *target = decoder->device;
    const unsigned step = 1u << target->shift;
    const unsigned mask = step - 1;
    unsigned width = rect->right - rect->left + 1;
    for (unsigned y = (rect->top + mask) & ~mask; y <= rect->bottom; y += step) {
        const uint8_t *row = (const uint8_t *)pixels + (y - rect->top) * width;
        uint8_t *out = target->image->gray + (y >> target->shift) * target->image->width;
        for (unsigned x = (rect->left + mask) & ~mask; x <= rect->right; x += step)
            out[x >> target->shift] = row[x - rect->left];
    }
    return 1;
}

static ImageResult jpeg_stream(ImageInput *input, Image *image)
{
    static uint32_t pool[2048];
    JpegImage target = {input, image, 0};
    JDEC decoder;
    JRESULT prepared = jd_prepare(&decoder, jpeg_input, pool, sizeof(pool), &target);
    if (prepared != JDR_OK)
        return prepared == JDR_INP ? IMAGE_READ_ERROR : IMAGE_FORMAT;

    ImageResult result = check_dimensions(decoder.width, decoder.height);
    if (result != IMAGE_OK)
        return result;

    unsigned scale = cache_shift(decoder.width, decoder.height);
    if (scale > 3)
        scale = 3;
    while (!(decoder.width >> scale) || !(decoder.height >> scale))
        --scale;

    unsigned width = decoder.width >> scale;
    unsigned height = decoder.height >> scale;
    target.shift = cache_shift(width, height);
    result = allocate_image(image, width, height, target.shift);
    if (result != IMAGE_OK)
        return result;
    return jd_decomp(&decoder, jpeg_output, (uint8_t)scale) == JDR_OK ? IMAGE_OK : IMAGE_READ_ERROR;
}

#define PNGLE_NO_GAMMA_CORRECTION
#define MINIZ_NO_MALLOC
#include "../third_party/pngle/miniz.c"
#include "../third_party/pngle/pngle.c"

typedef struct {
    Image *image;
    unsigned shift;
    unsigned mask;
    unsigned written;
    int done;
} PngImage;

static void png_output(pngle_t *decoder, uint32_t x, uint32_t y,
                       uint32_t width, uint32_t height, const uint8_t rgba[4])
{
    (void)width;
    (void)height;
    PngImage *target = pngle_get_user_data(decoder);
    if ((x | y) & target->mask)
        return;
    x >>= target->shift;
    y >>= target->shift;
    if (x >= target->image->width || y >= target->image->height)
        return;
    target->image->gray[y * target->image->width + x] =
        on_white(luminance(rgba[0], rgba[1], rgba[2]), rgba[3]);
    ++target->written;
}

static void png_done(pngle_t *decoder)
{
    PngImage *target = pngle_get_user_data(decoder);
    target->done = 1;
}

static ImageResult png_stream(ImageInput *input, Image *image, const uint8_t *header, size_t size)
{
    static uint8_t buffer[4096];
    if (size < 24 || big32(header + 8) != 13 || memcmp(header + 12, "IHDR", 4))
        return IMAGE_READ_ERROR;
    unsigned width = big32(header + 16);
    unsigned height = big32(header + 20);
    ImageResult result = check_dimensions(width, height);
    if (result != IMAGE_OK)
        return result;
    unsigned shift = cache_shift(width, height);
    result = allocate_image(image, width, height, shift);
    if (result != IMAGE_OK)
        return result;

    pngle_t *decoder = pngle_new();
    if (!decoder)
        return IMAGE_MEMORY;
    PngImage target = {image, shift, (1u << shift) - 1, 0, 0};
    pngle_set_user_data(decoder, &target);
    pngle_set_draw_callback(decoder, png_output);
    pngle_set_done_callback(decoder, png_done);

    size_t remaining = 0;
    result = IMAGE_READ_ERROR;
    while (!target.done && remaining < sizeof(buffer)) {
        size_t got = input_read(input, buffer + remaining, sizeof(buffer) - remaining);
        if (!got)
            break;
        remaining += got;
        int consumed = pngle_feed(decoder, buffer, remaining);
        if (consumed < 0) {
            if (!strcmp(pngle_error(decoder), "Insufficient memory"))
                result = IMAGE_MEMORY;
            break;
        }
        remaining -= (unsigned)consumed;
        memmove(buffer, buffer + consumed, remaining);
    }
    if (target.done && target.written == image->width * image->height)
        result = IMAGE_OK;
    pngle_destroy(decoder);
    return result;
}

#include "bitmap.c"

/* STB handles GIF's first frame and JPEG variants that the streaming decoder
 * cannot read. Its coefficient and frame buffers share a bounded budget. */
static size_t stb_used;
static int stb_out_of_memory;

static void *stb_allocate(size_t size)
{
    if (size > STB_BYTES_MAX - stb_used) {
        stb_out_of_memory = 1;
        return NULL;
    }
    size_t *block = malloc(sizeof(*block) + size);
    if (!block) {
        stb_out_of_memory = 1;
        return NULL;
    }
    *block = size;
    stb_used += size;
    return block + 1;
}

static void stb_release(void *memory)
{
    if (memory) {
        size_t *block = (size_t *)memory - 1;
        stb_used -= *block;
        free(block);
    }
}

static void *stb_resize(void *memory, size_t size)
{
    if (!memory)
        return stb_allocate(size);
    size_t *block = (size_t *)memory - 1;
    size_t old_size = *block;
    if (size > STB_BYTES_MAX - (stb_used - old_size)) {
        stb_out_of_memory = 1;
        return NULL;
    }
    block = realloc(block, sizeof(*block) + size);
    if (!block) {
        stb_out_of_memory = 1;
        return NULL;
    }
    *block = size;
    stb_used = stb_used - old_size + size;
    return block + 1;
}

#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_STATIC
#define STBI_ONLY_GIF
#define STBI_ONLY_JPEG
#define STBI_NO_STDIO
#define STBI_NO_LINEAR
#define STBI_NO_HDR
#define STBI_NO_SIMD
#define STBI_NO_THREAD_LOCALS
#define STBI_NO_FAILURE_STRINGS
#define STBI_MAX_DIMENSIONS SOURCE_SIDE_MAX
#define STBI_MALLOC(size) stb_allocate(size)
#define STBI_REALLOC(memory, size) stb_resize(memory, size)
#define STBI_FREE(memory) stb_release(memory)
#include "../third_party/stb/stb_image.h"

static int stb_input_read(void *user, char *data, int size)
{
    return (int)input_read(user, data, (size_t)size);
}

static void stb_input_skip(void *user, int size)
{
    ImageInput *input = user;
    input_seek(input, input->position + (unsigned)size);
}

static int stb_input_eof(void *user)
{
    const ImageInput *input = user;
    return input->position >= input->size;
}

static ImageResult stb_image(ImageInput *input, Image *image, int gif)
{
    const stbi_io_callbacks callbacks = {stb_input_read, stb_input_skip, stb_input_eof};
    int width, height, components;
    stb_out_of_memory = 0;
    if (!stbi_info_from_callbacks(&callbacks, input, &width, &height, &components))
        return stb_out_of_memory ? IMAGE_MEMORY : IMAGE_READ_ERROR;
    ImageResult result = check_dimensions((unsigned)width, (unsigned)height);
    if (result != IMAGE_OK)
        return result;
    if (!input_seek(input, 0))
        return IMAGE_READ_ERROR;

    /* Request luma plus alpha for GIF and luma alone for JPEG. */
    int channels = gif ? 2 : 1;
    uint8_t *data = stbi_load_from_callbacks(&callbacks, input, &width, &height, &components, channels);
    if (!data)
        return stb_out_of_memory ? IMAGE_MEMORY : IMAGE_READ_ERROR;
    unsigned shift = cache_shift((unsigned)width, (unsigned)height);
    result = allocate_image(image, (unsigned)width, (unsigned)height, shift);
    if (result == IMAGE_OK) {
        for (unsigned y = 0; y < image->height; ++y) {
            const uint8_t *row = data + ((y << shift) * (unsigned)width * (unsigned)channels);
            for (unsigned x = 0; x < image->width; ++x) {
                const uint8_t *sample = row + (x << shift) * (unsigned)channels;
                image->gray[y * image->width + x] = gif ? on_white(sample[0], sample[1]) : sample[0];
            }
        }
    }
    stbi_image_free(data);
    return result;
}

void image_release(Image *image)
{
    free(image->gray);
    *image = (Image){0};
}

ImageResult image_load(const char *path, Image *image)
{
    static const uint8_t png_signature[] = {137, 'P', 'N', 'G', 13, 10, 26, 10};
    PictureFile *file = picture_open(path, "rb");
    if (!file || file == (PictureFile *)(intptr_t)-1)
        return IMAGE_READ_ERROR;

    Image decoded = {0};
    ImageResult result = IMAGE_READ_ERROR;
    if (picture_seek(file, 0, SEEK_END) == 0) {
        long size = picture_tell(file);
        if (size > FILE_BYTES_MAX) {
            result = IMAGE_TOO_LARGE;
        } else if (size > 0 && picture_seek(file, 0, SEEK_SET) == 0) {
            ImageInput input = {file, (unsigned)size, 0};
            uint8_t header[54];
            size_t got = input_read(&input, header, sizeof(header));
            if (got >= 2 && input_seek(&input, 0)) {
                if (header[0] == 0xff && header[1] == 0xd8) {
                    result = jpeg_stream(&input, &decoded);
                    if (result == IMAGE_FORMAT && input_seek(&input, 0))
                        result = stb_image(&input, &decoded, 0);
                } else if (got >= sizeof(png_signature) && !memcmp(header, png_signature, sizeof(png_signature))) {
                    result = png_stream(&input, &decoded, header, got);
                } else if (header[0] == 'B' && header[1] == 'M') {
                    result = bmp_stream(&input, &decoded, header, got);
                } else if (got >= 6 && (!memcmp(header, "GIF87a", 6) || !memcmp(header, "GIF89a", 6))) {
                    result = stb_image(&input, &decoded, 1);
                } else {
                    result = IMAGE_FORMAT;
                }
            }
        }
    }
    picture_close(file);

    if (result == IMAGE_OK) {
        image_release(image);
        *image = decoded;
    } else {
        image_release(&decoded);
    }
    return result;
}
