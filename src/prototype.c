#define WIN32_LEAN_AND_MEAN
#define UNICODE
#define _UNICODE

#include <windows.h>
#include <commctrl.h>
#include <stddef.h>
#include "../res/resource.h"

#define CONTROL_CLASS L"VirtualDesktopTag.LayoutPrototype.Control"
#define SETTINGS_CLASS L"VirtualDesktopTag.LayoutPrototype.Settings"
#define ABOUT_CLASS L"VirtualDesktopTag.LayoutPrototype.About"
#define PROTOTYPE_NAME L"Layout Prototype"

#define ID_ROW_TRACK 3001
#define ID_SECTION_TRACK 3002
#define ID_PADDING_TRACK 3003
#define ID_SAVE 3004
#define ID_RESET 3005
#define ID_VALUES 3006

static HINSTANCE g_instance;
static HICON g_icon;
static HWND g_control;
static HWND g_settings;
static HWND g_about;
static HWND g_values;
static HFONT g_font;
static HFONT g_bold_font;
static HFONT g_title_font;
static int g_row_gap = 16;
static int g_section_gap = 12;
static int g_padding = 16;
static WCHAR g_ini_path[MAX_PATH];

void *memset(void *destination, int value, size_t count)
{
    unsigned char *bytes = (unsigned char *)destination;
    while (count--) {
        *bytes++ = (unsigned char)value;
    }
    return destination;
}

static int scale(int value)
{
    HDC dc = GetDC(NULL);
    int dpi = GetDeviceCaps(dc, LOGPIXELSY);
    ReleaseDC(NULL, dc);
    return MulDiv(value, dpi, 96);
}

static int text_length(const WCHAR *text)
{
    int length = 0;
    while (text[length]) {
        ++length;
    }
    return length;
}

static void build_ini_path(void)
{
    DWORD length = GetModuleFileNameW(NULL, g_ini_path, MAX_PATH);
    DWORD i = length;
    static const WCHAR file_name[] = L"prototype-layout.ini";
    DWORD j = 0;

    if (length == 0 || length >= MAX_PATH) {
        g_ini_path[0] = 0;
        return;
    }
    while (i > 0 && g_ini_path[i - 1] != L'\\') {
        --i;
    }
    while (file_name[j] && i + j + 1 < MAX_PATH) {
        g_ini_path[i + j] = file_name[j];
        ++j;
    }
    g_ini_path[i + j] = 0;
}

static void load_values(void)
{
    build_ini_path();
    if (!g_ini_path[0]) {
        return;
    }
    g_row_gap = GetPrivateProfileIntW(L"layout", L"row_gap", 16, g_ini_path);
    g_section_gap =
        GetPrivateProfileIntW(L"layout", L"section_gap", 12, g_ini_path);
    g_padding = GetPrivateProfileIntW(L"layout", L"padding", 16, g_ini_path);
    if (g_row_gap < 8) g_row_gap = 8;
    if (g_row_gap > 32) g_row_gap = 32;
    if (g_section_gap < 4) g_section_gap = 4;
    if (g_section_gap > 28) g_section_gap = 28;
    if (g_padding < 8) g_padding = 8;
    if (g_padding > 28) g_padding = 28;
}

static void update_values_label(void)
{
    WCHAR text[160];
    wsprintfW(text, L"Row %d px    Section %d px    Padding %d px",
              g_row_gap, g_section_gap, g_padding);
    SetWindowTextW(g_values, text);
}

static void update_preview_sizes(void)
{
    int row = scale(g_row_gap);
    int section = scale(g_section_gap);
    int padding = scale(g_padding);
    int settings_height = padding * 2 + scale(30) + row * 16 + section * 7;
    int about_height = padding * 2 + scale(72) + row * 5;
    RECT settings_rect = {0, 0, scale(620), settings_height};
    RECT about_rect = {0, 0, scale(460), about_height};
    DWORD preview_style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU;

    AdjustWindowRectEx(&settings_rect, preview_style, FALSE, WS_EX_TOOLWINDOW);
    AdjustWindowRectEx(&about_rect, preview_style, FALSE, WS_EX_TOOLWINDOW);

    if (g_settings) {
        SetWindowPos(g_settings, NULL, 0, 0,
                     settings_rect.right - settings_rect.left,
                     settings_rect.bottom - settings_rect.top,
                     SWP_NOMOVE | SWP_NOACTIVATE | SWP_NOZORDER);
        InvalidateRect(g_settings, NULL, TRUE);
    }
    if (g_about) {
        SetWindowPos(g_about, NULL, 0, 0,
                     about_rect.right - about_rect.left,
                     about_rect.bottom - about_rect.top,
                     SWP_NOMOVE | SWP_NOACTIVATE | SWP_NOZORDER);
        InvalidateRect(g_about, NULL, TRUE);
    }
    update_values_label();
}

static void draw_check(HDC dc, int x, int y, BOOL checked)
{
    RECT box;
    HBRUSH brush = checked ? CreateSolidBrush(RGB(10, 132, 255))
                           : (HBRUSH)GetStockObject(WHITE_BRUSH);
    HGDIOBJ old_brush;
    HGDIOBJ old_pen;
    HPEN border_pen;
    HPEN check_pen;

    box.left = x;
    box.top = y;
    box.right = x + scale(10);
    box.bottom = y + scale(10);
    border_pen = CreatePen(PS_SOLID, 1, RGB(132, 142, 154));
    old_pen = SelectObject(dc, border_pen);
    old_brush = SelectObject(dc, brush);
    RoundRect(dc, box.left, box.top, box.right, box.bottom,
              scale(3), scale(3));
    if (checked) {
        check_pen = CreatePen(PS_SOLID, scale(2), RGB(255, 255, 255));
        SelectObject(dc, check_pen);
        MoveToEx(dc, x + scale(2), y + scale(5), NULL);
        LineTo(dc, x + scale(4), y + scale(8));
        LineTo(dc, x + scale(8), y + scale(2));
        SelectObject(dc, border_pen);
        DeleteObject(check_pen);
    }
    SelectObject(dc, old_brush);
    SelectObject(dc, old_pen);
    DeleteObject(border_pen);
    if (brush != GetStockObject(WHITE_BRUSH)) {
        DeleteObject(brush);
    }
}

static void draw_label(HDC dc, const WCHAR *text, int x, int y,
                       int width, HFONT font)
{
    HGDIOBJ old_font = SelectObject(dc, font);
    RECT rect;
    rect.left = x;
    rect.top = y;
    rect.right = x + width;
    rect.bottom = y + scale(18);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, RGB(30, 39, 50));
    DrawTextW(dc, text, text_length(text), &rect,
              DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
    SelectObject(dc, old_font);
}

static void draw_settings(HDC dc, const RECT *client)
{
    int padding = scale(g_padding);
    int row = scale(g_row_gap);
    int section = scale(g_section_gap);
    int x = padding;
    int y = padding;
    HBRUSH card = CreateSolidBrush(RGB(238, 241, 246));
    HBRUSH white = (HBRUSH)GetStockObject(WHITE_BRUSH);
    RECT area = *client;
    int i;
    static const WCHAR *rows[] = {
        L"Show overlay when switching desktop",
        L"Duration    500 ms    1000 ms    2000 ms    3000 ms",
        L"Animate In/Out (fade)",
        L"Translucent",
        L"Show on all monitors",
        L"Show permanent overlay",
        L"Animate In/Out (fade)",
        L"Translucent",
        L"Show on all monitors",
        L"Clicking desktop number opens Task View",
        L"Startup with Windows",
        L"Overlay position presets    Desktop number hotkeys"
    };

    FillRect(dc, &area, card);
    SelectObject(dc, GetStockObject(NULL_PEN));
    SelectObject(dc, white);
    RoundRect(dc, padding / 2, padding / 2, client->right - padding / 2,
              client->bottom - padding / 2, scale(6), scale(6));

    draw_label(dc, L"Desktop switching overlay", x, y, scale(240), g_bold_font);
    y += row + section;
    for (i = 0; i < 5; ++i) {
        draw_check(dc, x + scale(6), y + scale(1), i == 0 || i == 2 || i == 3);
        draw_label(dc, rows[i], x + scale(24), y, client->right - x - scale(34),
                   g_font);
        y += row;
    }
    y += section;
    draw_label(dc, L"Permanent overlay", x, y, scale(220), g_bold_font);
    y += row + section;
    for (i = 5; i < 9; ++i) {
        draw_check(dc, x + scale(6), y + scale(1), i == 6 || i == 7);
        draw_label(dc, rows[i], x + scale(24), y, client->right - x - scale(34),
                   g_font);
        y += row;
    }
    y += section;
    draw_label(dc, L"Behavior", x, y, scale(180), g_bold_font);
    y += row + section;
    for (i = 9; i < 11; ++i) {
        draw_check(dc, x + scale(6), y + scale(1), i == 9);
        draw_label(dc, rows[i], x + scale(24), y, client->right - x - scale(34),
                   g_font);
        y += row;
    }
    y += section;
    draw_label(dc, L"Coming later", x, y, scale(180), g_bold_font);
    y += row + section;
    draw_check(dc, x + scale(6), y + scale(1), FALSE);
    draw_label(dc, rows[11], x + scale(24), y, client->right - x - scale(34),
               g_font);

    DeleteObject(card);
}

static void draw_about(HDC dc, const RECT *client)
{
    int padding = scale(g_padding);
    int row = scale(g_row_gap);
    int x = padding;
    int y = padding;
    RECT area = *client;
    HBRUSH white = (HBRUSH)GetStockObject(WHITE_BRUSH);

    FillRect(dc, &area, white);
    if (g_icon) {
        DrawIconEx(dc, x, y, g_icon, scale(48), scale(48), 0, NULL, DI_NORMAL);
    }
    x += scale(64);
    draw_label(dc, L"Virtual Desktop Tag", x, y, client->right - x - padding,
               g_title_font);
    y += row + scale(4);
    draw_label(dc, L"Version 1.0.0", x, y, client->right - x - padding, g_font);
    y += row;
    draw_label(dc, L"Build 2026-12-10", x, y,
               client->right - x - padding, g_font);
    y += row + scale(2);
    draw_label(dc, L"A small Pure C + Win32 virtual desktop tray utility.",
               x, y, client->right - x - padding, g_font);
    y += row;
    draw_label(dc, L"Vibe Coder: Allen Hung", x, y,
               client->right - x - padding, g_font);
}

static LRESULT CALLBACK preview_proc(HWND hwnd, UINT message,
                                     WPARAM wparam, LPARAM lparam)
{
    switch (message) {
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT paint;
        HDC dc = BeginPaint(hwnd, &paint);
        RECT client;
        GetClientRect(hwnd, &client);
        if (GetWindowLongPtrW(hwnd, GWLP_USERDATA) == 1) {
            draw_settings(dc, &client);
        } else {
            draw_about(dc, &client);
        }
        EndPaint(hwnd, &paint);
        return 0;
    }
    }
    return DefWindowProcW(hwnd, message, wparam, lparam);
}

static void save_values(HWND owner)
{
    WCHAR value[32];
    BOOL ok = g_ini_path[0] != 0;

    wsprintfW(value, L"%d", g_row_gap);
    ok = WritePrivateProfileStringW(L"layout", L"row_gap", value, g_ini_path) && ok;
    wsprintfW(value, L"%d", g_section_gap);
    ok = WritePrivateProfileStringW(L"layout", L"section_gap", value,
                                    g_ini_path) && ok;
    wsprintfW(value, L"%d", g_padding);
    ok = WritePrivateProfileStringW(L"layout", L"padding", value, g_ini_path) && ok;

    MessageBoxW(owner, ok ? L"Layout values saved to prototype-layout.ini."
                          : L"Could not save prototype-layout.ini.",
                PROTOTYPE_NAME, MB_OK | (ok ? MB_ICONINFORMATION : MB_ICONERROR));
}

static void create_preview_windows(void)
{
    g_settings = CreateWindowExW(
        WS_EX_TOOLWINDOW, SETTINGS_CLASS, L"Settings Preview",
        WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU,
        scale(90), scale(380), scale(620), scale(520),
        NULL, NULL, g_instance, NULL);
    g_about = CreateWindowExW(
        WS_EX_TOOLWINDOW, ABOUT_CLASS, L"About Preview",
        WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU,
        scale(760), scale(380), scale(460), scale(260),
        NULL, NULL, g_instance, NULL);
    if (g_settings) {
        SetWindowLongPtrW(g_settings, GWLP_USERDATA, 1);
        if (g_icon) {
            SendMessageW(g_settings, WM_SETICON, ICON_SMALL, (LPARAM)g_icon);
        }
        ShowWindow(g_settings, SW_SHOWNOACTIVATE);
    }
    if (g_about) {
        SetWindowLongPtrW(g_about, GWLP_USERDATA, 0);
        if (g_icon) {
            SendMessageW(g_about, WM_SETICON, ICON_SMALL, (LPARAM)g_icon);
        }
        ShowWindow(g_about, SW_SHOWNOACTIVATE);
    }
    update_preview_sizes();
}

static BOOL CALLBACK set_child_font(HWND child, LPARAM font)
{
    SendMessageW(child, WM_SETFONT, (WPARAM)font, TRUE);
    return TRUE;
}

static void create_controls(HWND hwnd)
{
    int x = scale(22);
    int y = scale(48);
    int width = scale(410);

    CreateWindowExW(0, L"STATIC", L"ROW SPACING",
                    WS_CHILD | WS_VISIBLE | SS_LEFT,
                    x, scale(16), width, scale(20),
                    hwnd, NULL, g_instance, NULL);
    CreateWindowExW(0, TRACKBAR_CLASSW, L"",
                    WS_CHILD | WS_VISIBLE | TBS_HORZ | TBS_AUTOTICKS,
                    x, y, width, scale(28),
                    hwnd, (HMENU)ID_ROW_TRACK, g_instance, NULL);
    SendDlgItemMessageW(hwnd, ID_ROW_TRACK, TBM_SETRANGE, TRUE,
                        MAKELPARAM(8, 32));
    SendDlgItemMessageW(hwnd, ID_ROW_TRACK, TBM_SETPOS, TRUE, g_row_gap);

    y += scale(48);
    CreateWindowExW(0, L"STATIC", L"SECTION SPACING",
                    WS_CHILD | WS_VISIBLE | SS_LEFT,
                    x, y - scale(22), width, scale(20),
                    hwnd, NULL, g_instance, NULL);
    CreateWindowExW(0, TRACKBAR_CLASSW, L"",
                    WS_CHILD | WS_VISIBLE | TBS_HORZ | TBS_AUTOTICKS,
                    x, y, width, scale(28),
                    hwnd, (HMENU)ID_SECTION_TRACK, g_instance, NULL);
    SendDlgItemMessageW(hwnd, ID_SECTION_TRACK, TBM_SETRANGE, TRUE,
                        MAKELPARAM(4, 28));
    SendDlgItemMessageW(hwnd, ID_SECTION_TRACK, TBM_SETPOS, TRUE, g_section_gap);

    y += scale(48);
    CreateWindowExW(0, L"STATIC", L"PADDING",
                    WS_CHILD | WS_VISIBLE | SS_LEFT,
                    x, y - scale(22), width, scale(20),
                    hwnd, NULL, g_instance, NULL);
    CreateWindowExW(0, TRACKBAR_CLASSW, L"",
                    WS_CHILD | WS_VISIBLE | TBS_HORZ | TBS_AUTOTICKS,
                    x, y, width, scale(28),
                    hwnd, (HMENU)ID_PADDING_TRACK, g_instance, NULL);
    SendDlgItemMessageW(hwnd, ID_PADDING_TRACK, TBM_SETRANGE, TRUE,
                        MAKELPARAM(8, 28));
    SendDlgItemMessageW(hwnd, ID_PADDING_TRACK, TBM_SETPOS, TRUE, g_padding);

    g_values = CreateWindowExW(
        0, L"STATIC", L"", WS_CHILD | WS_VISIBLE | SS_LEFT,
        x, scale(208), scale(440), scale(22), hwnd, (HMENU)ID_VALUES,
        g_instance, NULL);
    CreateWindowExW(
        0, L"BUTTON", L"Save values", WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON,
        scale(468), scale(54), scale(118), scale(30),
        hwnd, (HMENU)ID_SAVE, g_instance, NULL);
    CreateWindowExW(
        0, L"BUTTON", L"Reset", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
        scale(468), scale(96), scale(118), scale(30),
        hwnd, (HMENU)ID_RESET, g_instance, NULL);

    SendMessageW(GetDlgItem(hwnd, ID_ROW_TRACK), WM_SETFONT, (WPARAM)g_font, TRUE);
    SendMessageW(GetDlgItem(hwnd, ID_SECTION_TRACK), WM_SETFONT,
                 (WPARAM)g_font, TRUE);
    SendMessageW(GetDlgItem(hwnd, ID_PADDING_TRACK), WM_SETFONT,
                 (WPARAM)g_font, TRUE);
    SendMessageW(g_values, WM_SETFONT, (WPARAM)g_font, TRUE);
    EnumChildWindows(hwnd, set_child_font, (LPARAM)g_font);
}

static LRESULT CALLBACK control_proc(HWND hwnd, UINT message,
                                     WPARAM wparam, LPARAM lparam)
{
    switch (message) {
    case WM_CREATE:
        create_controls(hwnd);
        return 0;
    case WM_HSCROLL:
        g_row_gap = (int)SendDlgItemMessageW(hwnd, ID_ROW_TRACK,
                                             TBM_GETPOS, 0, 0);
        g_section_gap = (int)SendDlgItemMessageW(hwnd, ID_SECTION_TRACK,
                                                 TBM_GETPOS, 0, 0);
        g_padding = (int)SendDlgItemMessageW(hwnd, ID_PADDING_TRACK,
                                            TBM_GETPOS, 0, 0);
        update_preview_sizes();
        return 0;
    case WM_COMMAND:
        if (LOWORD(wparam) == ID_SAVE) {
            save_values(hwnd);
        } else if (LOWORD(wparam) == ID_RESET) {
            g_row_gap = 16;
            g_section_gap = 12;
            g_padding = 16;
            SendDlgItemMessageW(hwnd, ID_ROW_TRACK, TBM_SETPOS, TRUE, g_row_gap);
            SendDlgItemMessageW(hwnd, ID_SECTION_TRACK, TBM_SETPOS, TRUE,
                                g_section_gap);
            SendDlgItemMessageW(hwnd, ID_PADDING_TRACK, TBM_SETPOS, TRUE,
                                g_padding);
            update_preview_sizes();
        }
        return 0;
    case WM_CLOSE:
        DestroyWindow(hwnd);
        return 0;
    case WM_DESTROY:
        if (g_settings) DestroyWindow(g_settings);
        if (g_about) DestroyWindow(g_about);
        if (g_font) DeleteObject(g_font);
        if (g_bold_font) DeleteObject(g_bold_font);
        if (g_title_font) DeleteObject(g_title_font);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, message, wparam, lparam);
}

static void center_window(HWND hwnd)
{
    RECT rect;
    RECT work;
    int width;
    int height;

    GetWindowRect(hwnd, &rect);
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    width = rect.right - rect.left;
    height = rect.bottom - rect.top;
    MoveWindow(hwnd,
               work.left + (work.right - work.left - width) / 2,
               work.top + scale(50),
               width, height, FALSE);
}

static int run_application(HINSTANCE instance)
{
    WNDCLASSEXW control_class;
    WNDCLASSEXW preview_class;
    INITCOMMONCONTROLSEX common;
    MSG message;
    RECT control_rect;

    g_instance = instance;
    g_icon = LoadIconW(instance, MAKEINTRESOURCEW(IDI_APP_ICON));
    load_values();
    SetProcessDPIAware();

    common.dwSize = sizeof(common);
    common.dwICC = ICC_BAR_CLASSES;
    InitCommonControlsEx(&common);

    memset(&control_class, 0, sizeof(control_class));
    control_class.cbSize = sizeof(control_class);
    control_class.lpfnWndProc = control_proc;
    control_class.hInstance = instance;
    control_class.hCursor = LoadCursorW(NULL, IDC_ARROW);
    control_class.hIcon = g_icon;
    control_class.hIconSm = g_icon;
    control_class.lpszClassName = CONTROL_CLASS;
    RegisterClassExW(&control_class);

    memset(&preview_class, 0, sizeof(preview_class));
    preview_class.cbSize = sizeof(preview_class);
    preview_class.lpfnWndProc = preview_proc;
    preview_class.hInstance = instance;
    preview_class.hCursor = LoadCursorW(NULL, IDC_ARROW);
    preview_class.hIcon = g_icon;
    preview_class.hIconSm = g_icon;
    preview_class.lpszClassName = SETTINGS_CLASS;
    RegisterClassExW(&preview_class);
    preview_class.lpszClassName = ABOUT_CLASS;
    RegisterClassExW(&preview_class);

    g_font = CreateFontW(-scale(15), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                         DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                         CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE,
                         L"Segoe UI");
    g_bold_font = CreateFontW(-scale(15), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
                              DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                              CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE,
                              L"Segoe UI");
    g_title_font = CreateFontW(-scale(22), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
                               DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                               CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE,
                               L"Segoe UI");

    control_rect.left = 0;
    control_rect.top = 0;
    control_rect.right = scale(620);
    control_rect.bottom = scale(255);
    AdjustWindowRectEx(&control_rect, WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU,
                       FALSE, 0);
    g_control = CreateWindowExW(
        0, CONTROL_CLASS, PROTOTYPE_NAME,
        WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU,
        0, 0, control_rect.right - control_rect.left,
        control_rect.bottom - control_rect.top, NULL, NULL, instance, NULL);
    if (!g_control) {
        return 1;
    }
    center_window(g_control);
    create_preview_windows();
    ShowWindow(g_control, SW_SHOW);
    UpdateWindow(g_control);

    while (GetMessageW(&message, NULL, 0, 0) > 0) {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    return 0;
}

__attribute__((noreturn))
void WINAPI wWinMainCRTStartup(void)
{
    HINSTANCE instance = GetModuleHandleW(NULL);
    ExitProcess((UINT)run_application(instance));
}
