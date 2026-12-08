#include <assert.h>
#include <stdio.h>
#include "../src/image.c"
#include "../src/viewer.c"

int main(int argc, char **argv)
{
    assert(argc == 4);
    Viewer view = {0};
    ImageResult result = image_load(argv[1], &view.image);
    if (result != IMAGE_OK) {
        fprintf(stderr, "Could not decode %s (result %d)\n", argv[1], result);
        return 1;
    }
    assert(stb_used == 0);

    FILE *raster = fopen(argv[2], "wb");
    assert(raster);
    fprintf(raster, "P5\n%u %u\n255\n", view.image.width, view.image.height);
    size_t size = view.image.width * view.image.height;
    assert(fwrite(view.image.gray, 1, size, raster) == size);
    assert(fclose(raster) == 0);

    initialize_grays();
    scale_image(&view, FIT_LEVEL, 1, 1);
    assert(view.width <= LCD_WIDTH && view.height <= TOOLBAR_Y);
    draw_viewer(&view, ACTION_NONE);
    Gesture gesture = {ACTION_CANVAS, 80, 100, view.left, view.top, 0};
    assert(!gesture_move(&view, &gesture, 81, 101) && !gesture.dragging);
    assert(!gesture_move(&view, &gesture, 120, 140) && gesture.dragging);

    scale_image(&view, FIT_LEVEL + 5, 1, 0);
    int left = view.left;
    int top = view.top;
    assert(move_image(&view, left + 12, top + 14));
    assert(view.left == left + 12 && view.top == top + 14);
    scale_image(&view, FIT_LEVEL + 5, 0, 0);
    assert(hit_test(&view, 80, 223) == ACTION_CANVAS);

    uint8_t *previous = view.image.gray;
    assert(image_load(argv[3], &view.image) == IMAGE_READ_ERROR);
    assert(view.image.gray == previous);
    image_release(&view.image);
    assert(!view.image.gray);
    return 0;
}
