/* BMP rows can be read directly, including indexed and bitfield images. */
typedef struct {
    uint32_t mask;
    unsigned shift;
    unsigned range;
} BmpChannel;

static int bmp_channel(BmpChannel *channel, uint32_t mask, unsigned depth)
{
    if (!mask || (depth < 32 && (mask >> depth)))
        return 0;
    unsigned shift = 0;
    uint32_t range = mask;
    while (!(range & 1)) {
        ++shift;
        range >>= 1;
    }
    if (range & (range + 1))
        return 0;
    /* More than eight bits of precision cannot survive grayscale conversion. */
    while (range > 255) {
        ++shift;
        range >>= 1;
    }
    channel->mask = mask;
    channel->shift = shift;
    channel->range = (unsigned)range;
    return 1;
}

static unsigned bmp_value(uint32_t pixel, BmpChannel channel)
{
    unsigned value = (pixel & channel.mask) >> channel.shift;
    if (channel.range == 255)
        return value;
    return (value * 255 + (channel.range >> 1)) / channel.range;
}

static ImageResult bmp_stream(ImageInput *input, Image *image, const uint8_t *header, size_t size)
{
    if (size < 26)
        return IMAGE_READ_ERROR;
    unsigned offset = little32(header + 10);
    unsigned dib_size = little32(header + 14);
    int core = dib_size == 12;
    if (!core && (dib_size < 40 || dib_size > 124 || size < 54))
        return IMAGE_FORMAT;
    unsigned metadata_end = 14 + dib_size;
    if (offset < metadata_end || offset > input->size)
        return IMAGE_READ_ERROR;

    unsigned width, height, planes, depth, compression, colors;
    int top_down = 0;
    if (core) {
        width = little16(header + 18);
        height = little16(header + 20);
        planes = little16(header + 22);
        depth = little16(header + 24);
        compression = colors = 0;
    } else {
        width = little32(header + 18);
        height = little32(header + 22);
        top_down = (height & 0x80000000u) != 0;
        if (top_down)
            height = 0u - height;
        planes = little16(header + 26);
        depth = little16(header + 28);
        compression = little32(header + 30);
        colors = little32(header + 46);
    }
    ImageResult result = check_dimensions(width, height);
    if (result != IMAGE_OK)
        return result;
    if (planes != 1 || (compression != 0 && compression != 3 && compression != 6))
        return IMAGE_FORMAT;
    if (depth != 1 && depth != 4 && depth != 8 && depth != 16 && depth != 24 && depth != 32)
        return IMAGE_FORMAT;
    if (compression && depth != 16 && depth != 32)
        return IMAGE_FORMAT;

    unsigned stride = ((width * depth + 31) >> 5) << 2;
    if (stride * height > input->size - offset)
        return IMAGE_READ_ERROR;

    uint8_t palette[256];
    if (depth <= 8) {
        unsigned entries = 1u << depth;
        unsigned entry_bytes = core ? 3 : 4;
        if (!colors)
            colors = entries;
        if (colors > entries || colors * entry_bytes > offset - metadata_end)
            return IMAGE_READ_ERROR;
        if (!input_seek(input, metadata_end))
            return IMAGE_READ_ERROR;
        for (unsigned i = 0; i < colors; ++i) {
            uint8_t entry[4];
            if (input_read(input, entry, entry_bytes) != entry_bytes)
                return IMAGE_READ_ERROR;
            palette[i] = luminance(entry[2], entry[1], entry[0]);
        }
    }

    BmpChannel red = {0}, green = {0}, blue = {0}, alpha = {0};
    if (depth == 16 || compression) {
        uint32_t r = 0x7c00, g = 0x3e0, b = 0x1f, a = 0;
        if (compression) {
            uint8_t masks[16];
            unsigned mask_bytes = (compression == 6 || dib_size == 56 || dib_size >= 108) ? 16 : 12;
            if (offset < 54 + mask_bytes || !input_seek(input, 54) ||
                input_read(input, masks, mask_bytes) != mask_bytes)
                return IMAGE_READ_ERROR;
            r = little32(masks);
            g = little32(masks + 4);
            b = little32(masks + 8);
            if (mask_bytes == 16)
                a = little32(masks + 12);
        }
        if ((r & (g | b | a)) || (g & (b | a)) || (b & a) ||
            !bmp_channel(&red, r, depth) || !bmp_channel(&green, g, depth) ||
            !bmp_channel(&blue, b, depth) || (a && !bmp_channel(&alpha, a, depth)))
            return IMAGE_FORMAT;
    }

    unsigned shift = cache_shift(width, height);
    result = allocate_image(image, width, height, shift);
    if (result != IMAGE_OK)
        return result;
    uint8_t *row = malloc(stride);
    if (!row)
        return IMAGE_MEMORY;

    for (unsigned i = 0; i < image->height; ++i) {
        /* Iterate through the file in storage order even for bottom-up BMPs. */
        unsigned y = top_down ? i : image->height - 1 - i;
        unsigned file_row = top_down ? (y << shift) : height - 1 - (y << shift);
        if (!input_seek(input, offset + file_row * stride) || input_read(input, row, stride) != stride) {
            result = IMAGE_READ_ERROR;
            break;
        }
        uint8_t *out = image->gray + y * image->width;
        for (unsigned j = 0; j < image->width; ++j) {
            unsigned x = j << shift;
            if (depth <= 8) {
                unsigned bit = x * depth;
                unsigned index = (row[bit >> 3] >> (8 - depth - (bit & 7))) & ((1u << depth) - 1);
                if (index >= colors) {
                    result = IMAGE_READ_ERROR;
                    break;
                }
                out[j] = palette[index];
            } else {
                const uint8_t *pixel = row + x * (depth >> 3);
                if (red.mask) {
                    uint32_t value = depth == 16 ? little16(pixel) : little32(pixel);
                    uint8_t gray = luminance(bmp_value(value, red), bmp_value(value, green), bmp_value(value, blue));
                    out[j] = alpha.mask ? on_white(gray, bmp_value(value, alpha)) : gray;
                } else {
                    out[j] = luminance(pixel[2], pixel[1], pixel[0]);
                }
            }
        }
        if (result != IMAGE_OK)
            break;
    }
    free(row);
    return result;
}
