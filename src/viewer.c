#include "image.h"
#include <string.h>

enum {
    LCD_WIDTH = 160,
    LCD_HEIGHT = 240,
    LCD_STRIDE = LCD_WIDTH / 2,
    LCD_BYTES = LCD_STRIDE * LCD_HEIGHT,
    TOOLBAR_Y = 204,
    TOOL_WIDTH = 32,
    FIT_LEVEL = 2,
    DRAG_THRESHOLD = 4
};

typedef enum {
    ACTION_NONE, ACTION_OPEN, ACTION_ZOOM_OUT, ACTION_ZOOM_IN, ACTION_FIT,
    ACTION_BACK, ACTION_EXIT, ACTION_CANVAS, ACTION_DISMISS
} Action;

typedef struct {
    Image image;
    int zoom;
    int tools_visible;
    int width, height;
    int left, top;
    int loading;
    ImageResult error;
} Viewer;

typedef struct {
    Action action;
    int x, y;
    int view_left, view_top;
    int dragging;
} Gesture;

static const unsigned zoom_levels[] = {50, 75, 100, 125, 160, 200, 300, 400, 600};
static const Action toolbar_actions[] = {
    ACTION_OPEN, ACTION_ZOOM_OUT, ACTION_ZOOM_IN, ACTION_FIT, ACTION_BACK
};

static uint32_t frame_words[LCD_BYTES / 4];
static uint8_t *const frame = (uint8_t *)frame_words;
static uint8_t gray_table[4][4][256];

static void initialize_grays(void)
{
    static const uint8_t threshold[4][4] = {
        {0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}
    };
    for (unsigned y = 0; y < 4; ++y)
        for (unsigned x = 0; x < 4; ++x)
            for (unsigned gray = 0; gray < 256; ++gray)
                gray_table[y][x][gray] = (uint8_t)(((gray + threshold[y][x]) * 241) >> 12);
}

static int viewport_height(const Viewer *viewer)
{
    return viewer->tools_visible ? TOOLBAR_Y : LCD_HEIGHT;
}

static int bound_origin(int origin, int size, int span)
{
    if (size <= span)
        return (span - size) / 2;
    if (origin > 0)
        return 0;
    return origin < span - size ? span - size : origin;
}

static int move_image(Viewer *viewer, int left, int top)
{
    left = bound_origin(left, viewer->width, LCD_WIDTH);
    top = bound_origin(top, viewer->height, viewport_height(viewer));
    if (left == viewer->left && top == viewer->top)
        return 0;
    viewer->left = left;
    viewer->top = top;
    return 1;
}

static void scale_image(Viewer *viewer, int zoom, int tools_visible, int centered)
{
    const int old_span = viewport_height(viewer);
    int old_image_width = viewer->width;
    int old_image_height = viewer->height;
    int focus_x = LCD_WIDTH / 2 - viewer->left;
    int focus_y = old_span / 2 - viewer->top;
    viewer->zoom = zoom;
    viewer->tools_visible = tools_visible;

    const int span = viewport_height(viewer);
    unsigned width = viewer->image.width;
    unsigned height = viewer->image.height;
    unsigned percent = zoom_levels[zoom];
    if (width * (unsigned)span > height * LCD_WIDTH) {
        viewer->width = (int)((LCD_WIDTH * percent + 50) / 100);
        viewer->height = (int)((viewer->width * height + width / 2) / width);
    } else {
        viewer->height = (int)((span * percent + 50) / 100);
        viewer->width = (int)((viewer->height * width + height / 2) / height);
    }
    if (!viewer->width)
        viewer->width = 1;
    if (!viewer->height)
        viewer->height = 1;

    int left = (LCD_WIDTH - viewer->width) / 2;
    int top = (span - viewer->height) / 2;
    if (!centered && old_image_width && old_image_height) {
        left = LCD_WIDTH / 2 - (focus_x * viewer->width + old_image_width / 2) / old_image_width;
        top = span / 2 - (focus_y * viewer->height + old_image_height / 2) / old_image_height;
    }
    move_image(viewer, left, top);
}

static int inside(int x, int y, int left, int top, int width, int height)
{
    return x >= left && x < left + width && y >= top && y < top + height;
}

static int action_enabled(const Viewer *viewer, Action action)
{
    if (action == ACTION_ZOOM_IN)
        return (unsigned)viewer->zoom + 1 < sizeof(zoom_levels) / sizeof(zoom_levels[0]);
    if (action == ACTION_ZOOM_OUT)
        return viewer->zoom > 0;
    return 1;
}

static Action hit_test(const Viewer *viewer, int x, int y)
{
    if (!inside(x, y, 0, 0, LCD_WIDTH, LCD_HEIGHT) || viewer->loading)
        return ACTION_NONE;
    if (viewer->error != IMAGE_OK)
        return inside(x, y, 49, 125, 62, 27) ? ACTION_DISMISS : ACTION_NONE;
    if (!viewer->image.gray) {
        if (inside(x, y, 0, 0, 34, 27))
            return ACTION_EXIT;
        return inside(x, y, 15, 147, 130, 34) ? ACTION_OPEN : ACTION_NONE;
    }
    if (viewer->tools_visible && y >= TOOLBAR_Y) {
        Action action = toolbar_actions[x / TOOL_WIDTH];
        return action_enabled(viewer, action) ? action : ACTION_NONE;
    }
    return ACTION_CANVAS;
}

static int gesture_move(Viewer *viewer, Gesture *gesture, int x, int y)
{
    int dx = x - gesture->x;
    int dy = y - gesture->y;
    if (dx < -DRAG_THRESHOLD || dx > DRAG_THRESHOLD || dy < -DRAG_THRESHOLD || dy > DRAG_THRESHOLD)
        gesture->dragging = 1;
    if (gesture->dragging && gesture->action == ACTION_CANVAS)
        return move_image(viewer, gesture->view_left + dx, gesture->view_top + dy);
    return 0;
}

static void pixel(int x, int y, unsigned shade)
{
    uint8_t *cell = frame + y * LCD_STRIDE + x / 2;
    if (x & 1)
        *cell = (uint8_t)((*cell & 0xf0) | shade);
    else
        *cell = (uint8_t)((*cell & 0x0f) | (shade << 4));
}

static void fill(int x, int y, int width, int height, unsigned shade)
{
    unsigned pair = shade * 17;
    for (int row = y; row < y + height; ++row) {
        int left = x;
        int right = x + width;
        if (left & 1)
            pixel(left++, row, shade);
        if (left == right)
            continue;
        if (right & 1)
            pixel(--right, row, shade);
        memset(frame + row * LCD_STRIDE + left / 2, (int)pair, (unsigned)(right - left) / 2);
    }
}

static void outline(int x, int y, int width, int height, unsigned shade)
{
    fill(x, y, width, 1, shade);
    fill(x, y + height - 1, width, 1, shade);
    fill(x, y + 1, 1, height - 2, shade);
    fill(x + width - 1, y + 1, 1, height - 2, shade);
}

static void line(int x, int y, int end_x, int end_y, unsigned shade)
{
    int dx = end_x > x ? end_x - x : x - end_x;
    int dy = end_y > y ? y - end_y : end_y - y;
    int sx = x < end_x ? 1 : -1;
    int sy = y < end_y ? 1 : -1;
    int error = dx + dy;
    for (;;) {
        pixel(x, y, shade);
        if (x == end_x && y == end_y)
            return;
        int twice = error * 2;
        if (twice >= dy) {
            error += dy;
            x += sx;
        }
        if (twice <= dx) {
            error += dx;
            y += sy;
        }
    }
}

#include "ui_font.h"

static const Glyph *read_glyph(const char **text)
{
    const uint8_t *input = (const uint8_t *)*text;
    unsigned code = *input++;
    if (code >= 0xe0 && code <= 0xef) {
        code = ((code & 15) << 12) | ((input[0] & 63) << 6) | (input[1] & 63);
        input += 2;
    }
    *text = (const char *)input;
    for (unsigned i = 0; i < sizeof(glyphs) / sizeof(glyphs[0]); ++i)
        if (glyphs[i].code == code)
            return &glyphs[i];
    return &glyphs[0];
}

static void center_text(int center, int y, const char *text, unsigned shade)
{
    const char *cursor = text;
    int width = 0;
    while (*cursor)
        width += read_glyph(&cursor)->advance;
    int x = center - width / 2;
    while (*text) {
        const Glyph *glyph = read_glyph(&text);
        for (int row = 0; row < 12; ++row) {
            uint16_t bits = glyph->rows[row];
            for (int col = 0; bits; bits <<= 1, ++col)
                if (bits & 0x8000)
                    pixel(x + col, y + row, shade);
        }
        x += glyph->advance;
    }
}

static void folder_icon(int x, int y, unsigned shade)
{
    fill(x + 1, y + 1, 6, 2, shade);
    outline(x, y + 3, 16, 11, shade);
    fill(x + 2, y + 6, 12, 1, shade);
}

static void magnifier_icon(int x, int y, int plus, unsigned shade)
{
    fill(x + 3, y, 5, 1, shade);
    fill(x + 3, y + 9, 5, 1, shade);
    fill(x + 1, y + 2, 1, 6, shade);
    fill(x + 9, y + 2, 1, 6, shade);
    pixel(x + 2, y + 1, shade);
    pixel(x + 8, y + 1, shade);
    pixel(x + 2, y + 8, shade);
    pixel(x + 8, y + 8, shade);
    line(x + 9, y + 9, x + 14, y + 14, shade);
    line(x + 9, y + 10, x + 13, y + 14, shade);
    fill(x + 3, y + 4, 5, 1, shade);
    if (plus)
        fill(x + 5, y + 2, 1, 5, shade);
}

static void fit_icon(int x, int y, unsigned shade)
{
    for (int i = 0; i <= 11; i += 11) {
        for (int j = 0; j <= 11; j += 11) {
            fill(x + i, y + j + (j ? 4 : 0), 5, 1, shade);
            fill(x + i + (i ? 4 : 0), y + j, 1, 5, shade);
        }
    }
    outline(x + 4, y + 5, 8, 6, shade);
}

static void back_icon(int x, int y, unsigned shade)
{
    line(x + 1, y + 7, x + 7, y + 1, shade);
    line(x + 1, y + 7, x + 7, y + 13, shade);
    fill(x + 2, y + 7, 12, 2, shade);
}

static void draw_home(Action pressed)
{
    memset(frame, 0xee, LCD_BYTES);
    fill(0, 0, LCD_WIDTH, 28, 15);
    fill(0, 27, LCD_WIDTH, 1, 9);
    if (pressed == ACTION_EXIT)
        fill(0, 0, 34, 27, 12);
    back_icon(10, 6, 2);
    center_text(80, 8, "图片浏览", 1);

    outline(37, 54, 89, 66, 8);
    fill(34, 50, 89, 66, 15);
    outline(34, 50, 89, 66, 2);
    fill(39, 55, 79, 56, 12);
    fill(96, 64, 9, 9, 15);
    for (int x = 39; x < 118; ++x) {
        int slope = x < 88 ? 88 - x : x - 88;
        int ridge = 74 + slope * 3 / 4;
        if (ridge < 111)
            fill(x, ridge, 1, 111 - ridge, 7);
        slope = x < 57 ? 57 - x : x - 57;
        ridge = 83 + slope;
        if (ridge < 111)
            fill(x, ridge, 1, 111 - ridge, 3);
    }
    center_text(80, 126, "JPG  PNG  BMP  GIF", 5);

    fill(15, 147, 130, 34, pressed == ACTION_OPEN ? 5 : 2);
    folder_icon(34, 156, 15);
    center_text(90, 158, "打开图片", 15);
}

static void draw_toolbar(const Viewer *viewer, Action pressed)
{
    static const char *const labels[] = {"打开", "缩小", "放大", "适屏", "返回"};
    fill(0, TOOLBAR_Y, LCD_WIDTH, LCD_HEIGHT - TOOLBAR_Y, 14);
    for (int i = 0; i < 5; ++i) {
        int left = i * TOOL_WIDTH;
        int x = left + 8;
        int y = TOOLBAR_Y + 5;
        Action action = toolbar_actions[i];
        unsigned ink = action_enabled(viewer, action) ? 1 : 8;
        if (pressed == action)
            fill(left, TOOLBAR_Y + 1, TOOL_WIDTH, LCD_HEIGHT - TOOLBAR_Y - 1, 11);
        if (i)
            fill(left, TOOLBAR_Y + 5, 1, 27, 10);
        switch (action) {
        case ACTION_OPEN: folder_icon(x, y, ink); break;
        case ACTION_ZOOM_OUT: magnifier_icon(x, y, 0, ink); break;
        case ACTION_ZOOM_IN: magnifier_icon(x, y, 1, ink); break;
        case ACTION_FIT: fit_icon(x, y, ink); break;
        case ACTION_BACK: back_icon(x, y, ink); break;
        default: break;
        }
        center_text(left + TOOL_WIDTH / 2, TOOLBAR_Y + 22, labels[i], ink);
    }
    fill(0, TOOLBAR_Y, LCD_WIDTH, 1, 7);
}

static void draw_image(const Viewer *viewer)
{
    unsigned x_source[LCD_WIDTH];
    memset(frame, 0x11, LCD_BYTES);

    int left = viewer->left < 0 ? 0 : viewer->left;
    int top = viewer->top < 0 ? 0 : viewer->top;
    int right = viewer->left + viewer->width;
    int bottom = viewer->top + viewer->height;
    if (right > LCD_WIDTH)
        right = LCD_WIDTH;
    if (bottom > viewport_height(viewer))
        bottom = viewport_height(viewer);

    unsigned step_x = (viewer->image.width << 16) / (unsigned)viewer->width;
    unsigned step_y = (viewer->image.height << 16) / (unsigned)viewer->height;
    unsigned source_x = (unsigned)(left - viewer->left) * step_x + step_x / 2;
    unsigned source_y = (unsigned)(top - viewer->top) * step_y + step_y / 2;
    for (int x = left; x < right; ++x, source_x += step_x)
        x_source[x] = source_x >> 16;

    for (int y = top; y < bottom; ++y, source_y += step_y) {
        const uint8_t *row = viewer->image.gray + (source_y >> 16) * viewer->image.width;
        const uint8_t (*shade)[256] = gray_table[y & 3];
        uint8_t *out = frame + y * LCD_STRIDE;
        int x = left;
        if (x & 1) {
            pixel(x, y, shade[x & 3][row[x_source[x]]]);
            ++x;
        }
        for (; x + 1 < right; x += 2) {
            unsigned high = shade[x & 3][row[x_source[x]]];
            unsigned low = shade[(x + 1) & 3][row[x_source[x + 1]]];
            out[x >> 1] = (uint8_t)((high << 4) | low);
        }
        if (x < right)
            pixel(x, y, shade[x & 3][row[x_source[x]]]);
    }
}

static const char *error_message(ImageResult error)
{
    switch (error) {
    case IMAGE_FORMAT: return "图片格式不支持";
    case IMAGE_TOO_LARGE: return "图片尺寸或文件过大";
    case IMAGE_MEMORY: return "可用内存不足";
    case IMAGE_BAD_PATH: return "文件路径过长";
    default: return "图片损坏或读取失败";
    }
}

static void draw_viewer(const Viewer *viewer, Action pressed)
{
    if (viewer->image.gray) {
        draw_image(viewer);
        if (viewer->tools_visible)
            draw_toolbar(viewer, pressed);
    } else {
        draw_home(pressed);
    }

    if (viewer->loading) {
        fill(20, 99, 120, 42, 15);
        outline(20, 99, 120, 42, 3);
        center_text(80, 114, "正在读取图片", 1);
    } else if (viewer->error != IMAGE_OK) {
        fill(10, 78, 140, 84, 15);
        outline(10, 78, 140, 84, 2);
        center_text(80, 87, "无法打开图片", 1);
        center_text(80, 105, error_message(viewer->error), 4);
        fill(49, 125, 62, 27, pressed == ACTION_DISMISS ? 5 : 2);
        center_text(80, 133, "确定", 15);
    }
}
