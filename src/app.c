#define VIEWER_9288S 1
#include "9288s_sdk.h"

/* The SDK build accepts one application translation unit. */
#include "runtime.c"
#include "image.c"
#include "viewer.c"

#define LCD_MODE (*(volatile uint8_t *)0x00380200u)
#define LCD_VRAM ((volatile uint32_t *)0x003c0000u)

enum { LCD_FORMAT_MASK = 0x17, LCD_GRAY16 = 0x12 };

static Viewer viewer;
static Gesture gesture;
static T_GUI_HWND app_window;
static uint8_t saved_lcd_mode;
static T_BOOL saved_instant_paint;
static int dirty = 1;
static int quitting, picker_pending, picker_active;
static int enter_down, escape_down;
static char directory[FDLG_MAX_PATH] = "A:\\";
static char selected_path[FDLG_MAX_PATH];

static void present(void)
{
    uint8_t mode = LCD_MODE;
    if ((mode & LCD_FORMAT_MASK) != LCD_GRAY16) {
        LCD_MODE = (uint8_t)((mode & ~LCD_FORMAT_MASK) | LCD_GRAY16);
        dirty = 1;
    }
    if (!dirty)
        return;
    if (!tpDL_GUITable->CheckInstantPaint())
        tpDL_GUITable->SetInstantPaint(TRUE);
    draw_viewer(&viewer, gesture.dragging ? ACTION_NONE : gesture.action);
    for (unsigned i = 0; i < LCD_BYTES / 4; ++i)
        LCD_VRAM[i] = frame_words[i];
    dirty = 0;
}

static void restore_native_display(void)
{
    for (unsigned i = 0; i < LCD_BYTES / 4; ++i)
        LCD_VRAM[i] = 0xffffffffu;
    LCD_MODE = saved_lcd_mode;
    tpDL_GUITable->SetInstantPaint(saved_instant_paint);
}

static void clear_gesture(void)
{
    gesture = (Gesture){0};
}

static void remember_directory(const char *path)
{
    unsigned length = 0;
    for (unsigned i = 0; path[i]; ++i) {
        unsigned byte = (uint8_t)path[i];
        /* A GBK trail byte can have the same value as a backslash. */
        if (byte >= 0x81 && byte <= 0xfe && path[i + 1]) {
            ++i;
        } else if (byte == '\\' || byte == '/') {
            length = i + 1;
        }
    }
    if (length) {
        memcpy(directory, path, length);
        directory[length] = 0;
    }
}

static void open_picker(void)
{
    T_GUI_FileDlgInf dialog = {0};
    dialog.num = 1;
    dialog.bOpenFileDlg = TRUE;
    dialog.attrib = 0xff;
    dialog.defualtDir = directory;
    dialog.filter = "*.jpg|*.jpeg|*.png|*.bmp|*.gif||";

    picker_pending = 0;
    clear_gesture();
    enter_down = escape_down = 0;
    picker_active = 1;
    restore_native_display();
    tpDL_GUITable->ShowStatusBarAndDesktop(TRUE, FALSE);
    tpDL_GUITable->FileDlgInit();
    int result = tpDL_GUITable->FileDialog(app_window, &dialog);

    int selected = 0;
    if (result == IDOK) {
        const T_GUI_FileDlgFPath *paths = tpDL_GUITable->FDlg_GetFPathHead();
        if (paths) {
            int length = tpDL_GUITable->FDlg_GetPathNameLen(paths);
            selected_path[0] = 0;
            selected_path[sizeof(selected_path) - 1] = 0;
            if (length > 0 && (unsigned)length < sizeof(selected_path) &&
                tpDL_GUITable->FDlg_GetPathName(selected_path, paths) == 0 && selected_path[0])
                selected = 1;
            else
                viewer.error = IMAGE_BAD_PATH;
            tpDL_GUITable->FDlg_MemFree((T_GUI_pFileDlgFPath)paths);
        } else {
            viewer.error = IMAGE_READ_ERROR;
        }
    }

    picker_active = 0;
    tpDL_GUITable->ShowStatusBarAndDesktop(FALSE, FALSE);
    tpDL_GUITable->SetActiveWindow(app_window);
    tpDL_GUITable->SetFocus(app_window);
    tpDL_GUITable->SetInstantPaint(TRUE);
    dirty = 1;

    if (selected) {
        remember_directory(selected_path);
        viewer.loading = 1;
        present();
        viewer.error = image_load(selected_path, &viewer.image);
        viewer.loading = 0;
        if (viewer.error == IMAGE_OK)
            scale_image(&viewer, FIT_LEVEL, 1, 1);
        dirty = 1;
    }
}

static void perform_action(Action action)
{
    switch (action) {
    case ACTION_OPEN:
        picker_pending = 1;
        break;
    case ACTION_ZOOM_OUT:
        scale_image(&viewer, viewer.zoom - 1, viewer.tools_visible, 0);
        break;
    case ACTION_ZOOM_IN:
        scale_image(&viewer, viewer.zoom + 1, viewer.tools_visible, 0);
        break;
    case ACTION_FIT:
        scale_image(&viewer, FIT_LEVEL, viewer.tools_visible, 1);
        break;
    case ACTION_CANVAS:
        scale_image(&viewer, viewer.zoom, !viewer.tools_visible, 0);
        break;
    case ACTION_BACK:
        image_release(&viewer.image);
        break;
    case ACTION_EXIT:
        quitting = 1;
        break;
    case ACTION_DISMISS:
        viewer.error = IMAGE_OK;
        break;
    default:
        return;
    }
    dirty = 1;
}

static void preview_key(T_WORD message, unsigned key)
{
    int down = message == MSG_KEYDOWN;
    if (key == SCANCODE_ENTER || key == SCANCODE_KEYPADENTER) {
        if (!down && enter_down)
            perform_action(viewer.error != IMAGE_OK ? ACTION_DISMISS :
                           viewer.image.gray ? ACTION_CANVAS : ACTION_OPEN);
        enter_down = down;
    } else if (key == SCANCODE_ESCAPE || key == SCANCODE_BACKSPACE) {
        if (!down && escape_down)
            perform_action(viewer.error != IMAGE_OK ? ACTION_DISMISS :
                           viewer.image.gray ? ACTION_BACK : ACTION_EXIT);
        escape_down = down;
    } else if (down && viewer.image.gray && viewer.error == IMAGE_OK && gesture.action == ACTION_NONE) {
        int x = viewer.left;
        int y = viewer.top;
        switch (key) {
        case SCANCODE_CURSORRIGHT: case SCANCODE_CURSORBLOCKRIGHT: x -= 16; break;
        case SCANCODE_CURSORLEFT: case SCANCODE_CURSORBLOCKLEFT: x += 16; break;
        case SCANCODE_CURSORDOWN: case SCANCODE_CURSORBLOCKDOWN: y -= 16; break;
        case SCANCODE_CURSORUP: case SCANCODE_CURSORBLOCKUP: y += 16; break;
        default: return;
        }
        dirty |= move_image(&viewer, x, y);
    }
}

static void preview_touch(T_WORD message, T_GUI_LPARAM data)
{
    int x = (int16_t)(data & 0xffff);
    int y = (int16_t)((uint32_t)data >> 16);
    if (message == MSG_LBUTTONDOWN || message == MSG_LBUTTONDBLCLK || message == MSG_NCLBUTTONDBLCLK) {
        clear_gesture();
        Action action = hit_test(&viewer, x, y);
        if (action != ACTION_NONE) {
            gesture = (Gesture){action, x, y, viewer.left, viewer.top, 0};
            dirty |= action != ACTION_CANVAS;
        }
    } else if (gesture.action != ACTION_NONE) {
        int was_dragging = gesture.dragging;
        dirty |= gesture_move(&viewer, &gesture, x, y);
        if (gesture.action != ACTION_CANVAS && !was_dragging && gesture.dragging)
            dirty = 1;
        if (message == MSG_LBUTTONUP || message == MSG_NCLBUTTONUP) {
            Action action = gesture.action;
            int clicked = !gesture.dragging && hit_test(&viewer, x, y) == action;
            clear_gesture();
            dirty |= action != ACTION_CANVAS;
            if (clicked)
                perform_action(action);
        }
    }
}

static T_WORD window_proc(T_GUI_HWND window, T_WORD message, T_GUI_WPARAM key, T_GUI_LPARAM data)
{
    if (message == MSG_PAINT) {
        T_GUI_HDC paint = tpDL_GUITable->BeginPaint(window);
        tpDL_GUITable->EndPaint(window, paint);
        dirty = 1;
        return 0;
    }
    if (message == MSG_ERASEBKGND)
        return 0;
    if (picker_active)
        return tpDL_GUITable->DefaultMainWinProc(window, message, key, data);

    switch (message) {
    case MSG_KEYDOWN: case MSG_KEYUP:
        preview_key(message, key);
        return 0;
    case MSG_MOUSEMOVE: case MSG_NCMOUSEMOVE:
    case MSG_LBUTTONDOWN: case MSG_LBUTTONDBLCLK: case MSG_LBUTTONUP: case MSG_NCLBUTTONUP:
    case MSG_NCLBUTTONDBLCLK:
        preview_touch(message, data);
        /* Firmware pairs capture and pen-up in its normal window procedure. */
        return tpDL_GUITable->DefaultMainWinProc(window, message, key, data);
    case MSG_KILLFOCUS:
        clear_gesture();
        enter_down = escape_down = 0;
        dirty = 1;
        return 0;
    case MSG_SETFOCUS:
        dirty = 1;
        return 0;
    case MSG_CLOSE:
        quitting = 1;
        return 0;
    default:
        return tpDL_GUITable->DefaultMainWinProc(window, message, key, data);
    }
}

T_WORD App_Main(void)
{
    if (!tpDL_GUITable || !tpDL_FSTable || !tpDL_CRTLTable)
        return -1;
    if (tpDL_GUITable->GetScrWidth() != LCD_WIDTH || tpDL_GUITable->GetScrHeight() != LCD_HEIGHT)
        return -1;

    saved_lcd_mode = LCD_MODE;
    saved_instant_paint = tpDL_GUITable->CheckInstantPaint();
    T_GUI_MainWinCreate create = {0};
    create.dwStyle = WS_VISIBLE;
    create.dwExStyle = WS_EX_NONE;
    create.spCaption = (const T_BYTE *)"Picture Viewer";
    create.MainWindowProc = window_proc;
    create.rx = LCD_WIDTH;
    create.by = LCD_HEIGHT;
    create.iBkColor = 15;
    app_window = tpDL_GUITable->CreateMainWindow(&create);
    if (!app_window || app_window == HWND_INVALID)
        return -1;

    initialize_grays();
    tpDL_GUITable->ShowStatusBarAndDesktop(FALSE, FALSE);
    tpDL_GUITable->ShowWindow(app_window, SW_SHOWNORMAL);
    tpDL_GUITable->SetActiveWindow(app_window);
    tpDL_GUITable->SetFocus(app_window);
    tpDL_GUITable->EnableKeyBoard();
    present();

    T_GUI_Msg message;
    while (!quitting && tpDL_GUITable->GetMessage(&message, app_window) > 0) {
        tpDL_GUITable->TranslateMessage(&message);
        tpDL_GUITable->DispatchMessage(&message);
        if (picker_pending && !quitting)
            open_picker();
        if (!quitting)
            present();
    }

    clear_gesture();
    image_release(&viewer.image);
    restore_native_display();
    tpDL_GUITable->DestroyMainWindow(app_window);
    tpDL_GUITable->ThrowAwayMessages(app_window);
    tpDL_GUITable->ShowStatusBarAndDesktop(TRUE, TRUE);
    tpDL_GUITable->MainWindowCleanup(app_window);
    return 0;
}
