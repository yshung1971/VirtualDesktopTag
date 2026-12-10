#define WIN32_LEAN_AND_MEAN
#define UNICODE
#define _UNICODE

#include <windows.h>
#include <shellapi.h>
#include <stddef.h>
#include "../res/resource.h"

#define APP_NAME L"Virtual Desktop Tag"
#define APP_VERSION L"1.0.0"
#ifndef APP_BUILD_DATE_TEXT
#define APP_BUILD_DATE_TEXT "dev"
#endif
#define WIDEN2(value) L##value
#define WIDEN(value) WIDEN2(value)
#define APP_BUILD_DATE WIDEN(APP_BUILD_DATE_TEXT)
#define WINDOW_CLASS L"VirtualDesktopTag.Window"
#define OVERLAY_CLASS L"VirtualDesktopTag.Overlay"
#define MUTEX_NAME L"Local\\VirtualDesktopTag.SingleInstance"
#define DESKTOP_KEY L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\VirtualDesktops"
#define RUN_KEY L"Software\\Microsoft\\Windows\\CurrentVersion\\Run"
#define RUN_VALUE_NAME L"VirtualDesktopTag"

#define WM_TRAY_ICON (WM_APP + 1)
#define WM_DESKTOPS_CHANGED (WM_APP + 2)

#define TRAY_ICON_ID 1
#define MENU_TASK_VIEW 1001
#define MENU_EXIT 1002
#define MENU_SETTINGS 1003
#define MENU_ABOUT 1004

#define OVERLAY_ANIMATION_TIMER_ID 1
#define OVERLAY_HIDE_TIMER_ID 2
#define OVERLAY_ANIMATION_INTERVAL_MS 16
#define OVERLAY_FADE_DURATION_MS 350
#define OVERLAY_TRANSLUCENT_ALPHA 102
#define OVERLAY_CORNER_RADIUS 18
#define PERMANENT_OVERLAY_SIZE 60
#define PERMANENT_OVERLAY_MARGIN 10
#define PERMANENT_OVERLAY_CORNER_RADIUS 12
#define DESKTOP_NAME_CHARS 256
#define MAX_DESKTOP_IDS 64
#define MAX_OVERLAY_WINDOWS 16
#define GUIDSIZE 16

typedef struct {
    BOOL overlay_enabled;
    int overlay_duration_ms;
    BOOL overlay_animate;
    BOOL overlay_translucent;
    BOOL overlay_all_monitors;
    int overlay_position;
    BOOL permanent_enabled;
    BOOL permanent_animate;
    BOOL permanent_translucent;
    BOOL permanent_all_monitors;
    int permanent_position;
    BOOL task_view_on_click;
    BOOL startup_with_windows;
    BOOL hotkeys_enabled;
    BOOL recent_hotkey_enabled;
} AppSettings;

typedef struct {
    HWND hwnd;
    int alpha;
    int target_alpha;
    int fading_out;
    BOOL animated;
    BOOL permanent;
    DWORD animation_started_at;
    int animation_start_alpha;
} OverlayWindow;

static AppSettings g_settings = {
    TRUE, 2000, TRUE, TRUE, FALSE, 4,
    FALSE, TRUE, TRUE, FALSE, 4,
    TRUE, FALSE, FALSE, FALSE
};

static HINSTANCE g_instance;
static HICON g_app_icon;
static HWND g_hwnd;
static OverlayWindow g_switch_overlays[MAX_OVERLAY_WINDOWS];
static OverlayWindow g_permanent_overlays[MAX_OVERLAY_WINDOWS];
static NOTIFYICONDATAW g_nid;
static HICON g_icon;
static HMENU g_menu;
static HANDLE g_monitor_thread;
static HANDLE g_stop_event;
static UINT g_taskbar_created_message;
static int g_desktop_number;
static int g_desktop_count;
static WCHAR g_desktop_name[DESKTOP_NAME_CHARS];
static WCHAR g_settings_path[MAX_PATH];
static AppSettings g_settings_draft;
static HFONT g_about_title_font;

void *memset(void *destination, int value, size_t count)
{
    unsigned char *bytes = (unsigned char *)destination;
    while (count--) {
        *bytes++ = (unsigned char)value;
    }
    return destination;
}

static void build_settings_path(void)
{
    DWORD length = GetModuleFileNameW(NULL, g_settings_path, MAX_PATH);
    DWORD i = length;

    if (length == 0 || length >= MAX_PATH) {
        g_settings_path[0] = 0;
        return;
    }

    while (i > 0 && g_settings_path[i - 1] != L'\\') {
        --i;
    }
    g_settings_path[i] = 0;

    {
        static const WCHAR file_name[] = L"settings.ini";
        DWORD j = 0;
        while (file_name[j] && i + j + 1 < MAX_PATH) {
            g_settings_path[i + j] = file_name[j];
            ++j;
        }
        g_settings_path[i + j] = 0;
    }
}

static BOOL startup_is_enabled(void)
{
    HKEY key;
    WCHAR value[MAX_PATH + 2];
    DWORD size = sizeof(value);
    DWORD type;
    BOOL enabled = FALSE;

    if (RegOpenKeyExW(HKEY_CURRENT_USER, RUN_KEY, 0,
                      KEY_QUERY_VALUE, &key) != ERROR_SUCCESS) {
        return FALSE;
    }

    if (RegQueryValueExW(key, RUN_VALUE_NAME, NULL, &type,
                         (BYTE *)value, &size) == ERROR_SUCCESS &&
        type == REG_SZ && size >= sizeof(WCHAR)) {
        enabled = value[0] != 0;
    }

    RegCloseKey(key);
    return enabled;
}

static BOOL set_startup_enabled(BOOL enabled)
{
    HKEY key;
    LONG result;

    result = RegCreateKeyExW(HKEY_CURRENT_USER, RUN_KEY, 0, NULL, 0,
                             KEY_SET_VALUE, NULL, &key, NULL);
    if (result != ERROR_SUCCESS) {
        return FALSE;
    }

    if (enabled) {
        WCHAR executable[MAX_PATH];
        WCHAR command[MAX_PATH + 4];
        DWORD length;
        DWORD i;

        length = GetModuleFileNameW(NULL, executable, MAX_PATH);
        if (length == 0 || length >= MAX_PATH) {
            RegCloseKey(key);
            return FALSE;
        }

        command[0] = L'"';
        for (i = 0; i < length; ++i) {
            command[i + 1] = executable[i];
        }
        command[length + 1] = L'"';
        command[length + 2] = 0;
        result = RegSetValueExW(
            key, RUN_VALUE_NAME, 0, REG_SZ,
            (const BYTE *)command,
            (DWORD)((length + 3) * sizeof(WCHAR)));
    } else {
        result = RegDeleteValueW(key, RUN_VALUE_NAME);
        if (result == ERROR_FILE_NOT_FOUND) {
            result = ERROR_SUCCESS;
        }
    }

    RegCloseKey(key);
    return result == ERROR_SUCCESS;
}

static BOOL valid_overlay_duration(int duration)
{
    return duration == 500 || duration == 1000 ||
           duration == 2000 || duration == 3000;
}

static void load_settings(void)
{
    int duration;

    build_settings_path();
    if (!g_settings_path[0]) {
        return;
    }

    g_settings.overlay_enabled =
        GetPrivateProfileIntW(L"overlay", L"enabled", 1, g_settings_path) != 0;
    duration = GetPrivateProfileIntW(
        L"overlay", L"duration_ms", 2000, g_settings_path);
    g_settings.overlay_duration_ms =
        valid_overlay_duration(duration) ? duration : 2000;
    g_settings.overlay_animate =
        GetPrivateProfileIntW(L"overlay", L"animate", 1, g_settings_path) != 0;
    g_settings.overlay_translucent =
        GetPrivateProfileIntW(L"overlay", L"translucent", 1, g_settings_path) != 0;
    g_settings.overlay_all_monitors =
        GetPrivateProfileIntW(L"overlay", L"all_monitors", 0, g_settings_path) != 0;
    g_settings.overlay_position =
        GetPrivateProfileIntW(L"overlay", L"position", 4, g_settings_path);

    g_settings.permanent_enabled =
        GetPrivateProfileIntW(L"permanent", L"enabled", 0, g_settings_path) != 0;
    g_settings.permanent_animate =
        GetPrivateProfileIntW(L"permanent", L"animate", 1, g_settings_path) != 0;
    g_settings.permanent_translucent =
        GetPrivateProfileIntW(L"permanent", L"translucent", 1, g_settings_path) != 0;
    g_settings.permanent_all_monitors =
        GetPrivateProfileIntW(L"permanent", L"all_monitors", 0, g_settings_path) != 0;
    g_settings.permanent_position =
        GetPrivateProfileIntW(L"permanent", L"position", 4, g_settings_path);

    g_settings.task_view_on_click =
        GetPrivateProfileIntW(L"behavior", L"task_view_on_click", 1,
                              g_settings_path) != 0;
    g_settings.hotkeys_enabled =
        GetPrivateProfileIntW(L"reserved", L"hotkeys_enabled", 0,
                              g_settings_path) != 0;
    g_settings.recent_hotkey_enabled =
        GetPrivateProfileIntW(L"reserved", L"recent_hotkey_enabled", 0,
                              g_settings_path) != 0;
    g_settings.startup_with_windows = startup_is_enabled();
}

static BOOL save_settings(void)
{
    WCHAR value[32];
    BOOL ok = TRUE;

    if (!g_settings_path[0]) {
        return FALSE;
    }

    wsprintfW(value, L"%d", g_settings.overlay_enabled ? 1 : 0);
    ok = WritePrivateProfileStringW(
        L"overlay", L"enabled", value, g_settings_path) && ok;
    wsprintfW(value, L"%d", g_settings.overlay_duration_ms);
    ok = WritePrivateProfileStringW(
        L"overlay", L"duration_ms", value, g_settings_path) && ok;
    wsprintfW(value, L"%d", g_settings.overlay_animate ? 1 : 0);
    ok = WritePrivateProfileStringW(
        L"overlay", L"animate", value, g_settings_path) && ok;
    wsprintfW(value, L"%d", g_settings.overlay_translucent ? 1 : 0);
    ok = WritePrivateProfileStringW(
        L"overlay", L"translucent", value, g_settings_path) && ok;
    wsprintfW(value, L"%d", g_settings.overlay_all_monitors ? 1 : 0);
    ok = WritePrivateProfileStringW(
        L"overlay", L"all_monitors", value, g_settings_path) && ok;
    wsprintfW(value, L"%d", g_settings.overlay_position);
    ok = WritePrivateProfileStringW(
        L"overlay", L"position", value, g_settings_path) && ok;

    wsprintfW(value, L"%d", g_settings.permanent_enabled ? 1 : 0);
    ok = WritePrivateProfileStringW(
        L"permanent", L"enabled", value, g_settings_path) && ok;
    wsprintfW(value, L"%d", g_settings.permanent_animate ? 1 : 0);
    ok = WritePrivateProfileStringW(
        L"permanent", L"animate", value, g_settings_path) && ok;
    wsprintfW(value, L"%d", g_settings.permanent_translucent ? 1 : 0);
    ok = WritePrivateProfileStringW(
        L"permanent", L"translucent", value, g_settings_path) && ok;
    wsprintfW(value, L"%d", g_settings.permanent_all_monitors ? 1 : 0);
    ok = WritePrivateProfileStringW(
        L"permanent", L"all_monitors", value, g_settings_path) && ok;
    wsprintfW(value, L"%d", g_settings.permanent_position);
    ok = WritePrivateProfileStringW(
        L"permanent", L"position", value, g_settings_path) && ok;

    wsprintfW(value, L"%d", g_settings.task_view_on_click ? 1 : 0);
    ok = WritePrivateProfileStringW(
        L"behavior", L"task_view_on_click", value, g_settings_path) && ok;
    wsprintfW(value, L"%d", g_settings.hotkeys_enabled ? 1 : 0);
    ok = WritePrivateProfileStringW(
        L"reserved", L"hotkeys_enabled", value, g_settings_path) && ok;
    wsprintfW(value, L"%d", g_settings.recent_hotkey_enabled ? 1 : 0);
    ok = WritePrivateProfileStringW(
        L"reserved", L"recent_hotkey_enabled", value, g_settings_path) && ok;
    return ok;
}

static BOOL same_desktop_id(const BYTE *left, const BYTE *right)
{
    int i;
    for (i = 0; i < GUIDSIZE; ++i) {
        if (left[i] != right[i]) {
            return FALSE;
        }
    }
    return TRUE;
}

static void load_desktop_name(const BYTE *desktop_id)
{
    const GUID *guid = (const GUID *)desktop_id;
    HKEY key;
    WCHAR subkey[256];
    DWORD type;
    DWORD size = sizeof(g_desktop_name);

    g_desktop_name[0] = 0;
    wsprintfW(
        subkey,
        L"%s\\Desktops\\{%08lX-%04X-%04X-%02X%02X-%02X%02X%02X%02X%02X%02X}",
        DESKTOP_KEY,
        guid->Data1, guid->Data2, guid->Data3,
        guid->Data4[0], guid->Data4[1], guid->Data4[2], guid->Data4[3],
        guid->Data4[4], guid->Data4[5], guid->Data4[6], guid->Data4[7]);

    if (RegOpenKeyExW(HKEY_CURRENT_USER, subkey, 0,
                      KEY_QUERY_VALUE, &key) != ERROR_SUCCESS) {
        return;
    }

    if (RegQueryValueExW(key, L"Name", NULL, &type,
                         (BYTE *)g_desktop_name,
                         &size) != ERROR_SUCCESS ||
        type != REG_SZ ||
        size < sizeof(WCHAR)) {
        g_desktop_name[0] = 0;
    } else {
        DWORD chars = size / sizeof(WCHAR);
        g_desktop_name[chars - 1] = 0;
    }
    RegCloseKey(key);
}

static BOOL refresh_desktop_number(void)
{
    HKEY key;
    BYTE desktop_ids[MAX_DESKTOP_IDS * GUIDSIZE];
    BYTE current_id[GUIDSIZE];
    DWORD ids_size = sizeof(desktop_ids);
    DWORD current_size = sizeof(current_id);
    DWORD type;
    DWORD count;
    DWORD i;

    if (RegOpenKeyExW(HKEY_CURRENT_USER, DESKTOP_KEY, 0, KEY_QUERY_VALUE, &key) != ERROR_SUCCESS) {
        return FALSE;
    }

    if (RegQueryValueExW(key, L"VirtualDesktopIDs", NULL, &type,
                         desktop_ids, &ids_size) != ERROR_SUCCESS ||
        type != REG_BINARY || ids_size < GUIDSIZE ||
        RegQueryValueExW(key, L"CurrentVirtualDesktop", NULL, &type,
                         current_id, &current_size) != ERROR_SUCCESS ||
        type != REG_BINARY || current_size != GUIDSIZE) {
        RegCloseKey(key);
        return FALSE;
    }

    RegCloseKey(key);
    count = ids_size / GUIDSIZE;
    if (count > MAX_DESKTOP_IDS) {
        count = MAX_DESKTOP_IDS;
    }

    for (i = 0; i < count; ++i) {
        if (same_desktop_id(current_id, desktop_ids + (i * GUIDSIZE))) {
            g_desktop_number = (int)i + 1;
            g_desktop_count = (int)count;
            load_desktop_name(current_id);
            if (!g_desktop_name[0]) {
                wsprintfW(g_desktop_name, L"Desktop %d", g_desktop_number);
            }
            return TRUE;
        }
    }

    return FALSE;
}

static void format_tooltip(void)
{
    if (g_desktop_number > 0) {
        wsprintfW(g_nid.szTip, L"Virtual Desktop %d of %d",
                  g_desktop_number, g_desktop_count);
    } else {
        wsprintfW(g_nid.szTip, L"Virtual Desktop unavailable");
    }
}

static HICON create_number_icon(void)
{
    int tray_size = GetSystemMetrics(SM_CXSMICON);
    int size;
    int font_height;
    int number_length;
    HDC screen;
    HDC color_dc;
    HDC mask_dc;
    HBITMAP color_bitmap;
    HBITMAP mask_bitmap;
    HGDIOBJ old_color_bitmap;
    HGDIOBJ old_mask_bitmap;
    HGDIOBJ old_font;
    HBRUSH accent_brush;
    HBRUSH white_brush;
    HBRUSH black_brush;
    HFONT font;
    ICONINFO icon_info;
    HICON icon;
    RECT rect;
    RECT text_rect;
    TEXTMETRICW metrics;
    SIZE text_size;
    WCHAR number[12];

    if (tray_size < 16) {
        tray_size = 16;
    } else if (tray_size > 64) {
        tray_size = 64;
    }
    size = tray_size;

    screen = GetDC(NULL);
    if (!screen) {
        return NULL;
    }

    color_dc = CreateCompatibleDC(screen);
    mask_dc = CreateCompatibleDC(screen);
    color_bitmap = CreateCompatibleBitmap(screen, size, size);
    mask_bitmap = CreateBitmap(size, size, 1, 1, NULL);
    ReleaseDC(NULL, screen);

    if (!color_dc || !mask_dc || !color_bitmap || !mask_bitmap) {
        if (color_dc) DeleteDC(color_dc);
        if (mask_dc) DeleteDC(mask_dc);
        if (color_bitmap) DeleteObject(color_bitmap);
        if (mask_bitmap) DeleteObject(mask_bitmap);
        return NULL;
    }

    old_color_bitmap = SelectObject(color_dc, color_bitmap);
    old_mask_bitmap = SelectObject(mask_dc, mask_bitmap);
    rect.left = 0;
    rect.top = 0;
    rect.right = size;
    rect.bottom = size;

    accent_brush = CreateSolidBrush(GetSysColor(COLOR_HIGHLIGHT));
    FillRect(color_dc, &rect, accent_brush);
    DeleteObject(accent_brush);

    black_brush = (HBRUSH)GetStockObject(BLACK_BRUSH);
    FillRect(mask_dc, &rect, black_brush);
    white_brush = (HBRUSH)GetStockObject(WHITE_BRUSH);
    FrameRect(color_dc, &rect, white_brush);

    if (g_desktop_number > 0) {
        wsprintfW(number, L"%d", g_desktop_number);
    } else {
        wsprintfW(number, L"?");
    }

    number_length = 0;
    while (number[number_length]) {
        ++number_length;
    }

    font = NULL;
    for (font_height = size - 2; font_height >= 7; --font_height) {
        font = CreateFontW(-font_height, 0, 0, 0, FW_BLACK, FALSE, FALSE, FALSE,
                           DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                           ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_DONTCARE,
                           L"Segoe UI");
        if (!font) {
            break;
        }

        old_font = SelectObject(color_dc, font);
        GetTextMetricsW(color_dc, &metrics);
        GetTextExtentPoint32W(color_dc, number, number_length, &text_size);
        SelectObject(color_dc, old_font);

        if (metrics.tmHeight <= size - 2 && text_size.cx <= size - 4) {
            break;
        }
        DeleteObject(font);
        font = NULL;
    }

    if (font) {
        old_font = SelectObject(color_dc, font);
        SetBkMode(color_dc, TRANSPARENT);
        SetTextColor(color_dc, GetSysColor(COLOR_HIGHLIGHTTEXT));
        text_rect.left = 2;
        text_rect.top = 1;
        text_rect.right = size;
        text_rect.bottom = size - 1;
        DrawTextW(color_dc, number, number_length, &text_rect,
                  DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        SelectObject(color_dc, old_font);
        DeleteObject(font);
    }

    SelectObject(mask_dc, old_mask_bitmap);
    SelectObject(color_dc, old_color_bitmap);
    DeleteDC(mask_dc);
    DeleteDC(color_dc);

    icon_info.fIcon = TRUE;
    icon_info.xHotspot = 0;
    icon_info.yHotspot = 0;
    icon_info.hbmMask = mask_bitmap;
    icon_info.hbmColor = color_bitmap;
    icon = CreateIconIndirect(&icon_info);

    DeleteObject(mask_bitmap);
    DeleteObject(color_bitmap);
    return icon;
}

static void update_tray_icon(BOOL add)
{
    HICON previous_icon = g_icon;

    g_icon = create_number_icon();
    if (g_icon) {
        g_nid.hIcon = g_icon;
    }
    format_tooltip();
    g_nid.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP | NIF_SHOWTIP;
    Shell_NotifyIconW(add ? NIM_ADD : NIM_MODIFY, &g_nid);

    if (previous_icon) {
        DestroyIcon(previous_icon);
    }
}

static void refresh_and_update_tray(void)
{
    refresh_desktop_number();
    update_tray_icon(FALSE);
}

typedef struct {
    RECT rects[MAX_OVERLAY_WINDOWS];
    int count;
} MonitorRects;

static BOOL CALLBACK collect_monitor(HMONITOR monitor, HDC dc,
                                     LPRECT rect, LPARAM parameter)
{
    MonitorRects *monitors = (MonitorRects *)parameter;
    (void)monitor;
    (void)dc;
    if (monitors->count < MAX_OVERLAY_WINDOWS) {
        monitors->rects[monitors->count++] = *rect;
    }
    return TRUE;
}

static void collect_monitors(MonitorRects *monitors, BOOL all_monitors)
{
    monitors->count = 0;
    if (all_monitors) {
        EnumDisplayMonitors(NULL, NULL, collect_monitor, (LPARAM)monitors);
        return;
    }

    {
        POINT cursor;
        HMONITOR monitor;
        MONITORINFO info;
        GetCursorPos(&cursor);
        monitor = MonitorFromPoint(cursor, MONITOR_DEFAULTTONEAREST);
        info.cbSize = sizeof(info);
        if (GetMonitorInfoW(monitor, &info)) {
            monitors->rects[0] = info.rcMonitor;
            monitors->count = 1;
        }
    }
}

static void set_overlay_alpha(OverlayWindow *overlay, int alpha)
{
    if (!overlay->hwnd) {
        return;
    }
    overlay->alpha = alpha;
    SetLayeredWindowAttributes(overlay->hwnd, 0, (BYTE)alpha, LWA_ALPHA);
}

static BOOL ensure_overlay_window(OverlayWindow *overlay)
{
    if (overlay->hwnd) {
        return TRUE;
    }

    overlay->hwnd = CreateWindowExW(
        WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_TOPMOST |
        WS_EX_NOACTIVATE | WS_EX_TRANSPARENT,
        OVERLAY_CLASS, L"", WS_POPUP,
        0, 0, 0, 0, NULL, NULL, g_instance, NULL);
    if (!overlay->hwnd) {
        return FALSE;
    }

    SetWindowLongPtrW(overlay->hwnd, GWLP_USERDATA, (LONG_PTR)overlay);
    set_overlay_alpha(overlay, 0);
    return TRUE;
}

static void hide_overlay_window(OverlayWindow *overlay)
{
    if (!overlay->hwnd) {
        return;
    }
    KillTimer(overlay->hwnd, OVERLAY_ANIMATION_TIMER_ID);
    KillTimer(overlay->hwnd, OVERLAY_HIDE_TIMER_ID);
    overlay->fading_out = FALSE;
    overlay->permanent = FALSE;
    ShowWindow(overlay->hwnd, SW_HIDE);
}

static void hide_overlay_windows(OverlayWindow *overlays, int used_count)
{
    int i;
    for (i = used_count; i < MAX_OVERLAY_WINDOWS; ++i) {
        hide_overlay_window(&overlays[i]);
    }
}

static void set_overlay_window_region(HWND hwnd, int width, int height,
                                      BOOL permanent)
{
    int radius = permanent
        ? PERMANENT_OVERLAY_CORNER_RADIUS
        : OVERLAY_CORNER_RADIUS;
    HRGN region = CreateRoundRectRgn(0, 0, width + 1, height + 1,
                                     radius, radius);

    if (!region) {
        return;
    }
    if (!SetWindowRgn(hwnd, region, TRUE)) {
        DeleteObject(region);
    }
}

static void start_overlay_fade(OverlayWindow *overlay, int target_alpha)
{
    if (overlay->alpha == target_alpha) {
        set_overlay_alpha(overlay, target_alpha);
        return;
    }

    overlay->animation_start_alpha = overlay->alpha;
    overlay->target_alpha = target_alpha;
    overlay->animation_started_at = GetTickCount();
    SetTimer(overlay->hwnd, OVERLAY_ANIMATION_TIMER_ID,
             OVERLAY_ANIMATION_INTERVAL_MS, NULL);
}

static void show_overlay_window(OverlayWindow *overlay, const RECT *monitor,
                                BOOL permanent, BOOL animate,
                                BOOL translucent)
{
    int width;
    int height;
    int left;
    int top;
    int target_alpha;
    BOOL was_visible;

    was_visible = overlay->hwnd && IsWindowVisible(overlay->hwnd);
    if (!ensure_overlay_window(overlay)) {
        return;
    }

    if (permanent) {
        width = PERMANENT_OVERLAY_SIZE;
        height = PERMANENT_OVERLAY_SIZE;
        left = monitor->left + PERMANENT_OVERLAY_MARGIN;
        top = monitor->top + PERMANENT_OVERLAY_MARGIN;
    } else {
        width = (monitor->right - monitor->left) / 6;
        height = (monitor->bottom - monitor->top) / 6;
        left = monitor->left + ((monitor->right - monitor->left) - width) / 2;
        top = monitor->top + ((monitor->bottom - monitor->top) - height) / 2;
    }
    target_alpha = translucent ? OVERLAY_TRANSLUCENT_ALPHA : 255;

    KillTimer(overlay->hwnd, OVERLAY_ANIMATION_TIMER_ID);
    KillTimer(overlay->hwnd, OVERLAY_HIDE_TIMER_ID);
    overlay->animated = animate;
    overlay->permanent = permanent;
    overlay->target_alpha = target_alpha;
    overlay->fading_out = FALSE;

    SetWindowPos(overlay->hwnd, HWND_TOPMOST, left, top, width, height,
                 SWP_NOACTIVATE | SWP_NOOWNERZORDER | SWP_SHOWWINDOW);
    set_overlay_window_region(overlay->hwnd, width, height, permanent);
    InvalidateRect(overlay->hwnd, NULL, TRUE);
    UpdateWindow(overlay->hwnd);

    if (animate && (!permanent || !was_visible)) {
        set_overlay_alpha(overlay, 0);
        start_overlay_fade(overlay, target_alpha);
    } else if (animate) {
        start_overlay_fade(overlay, target_alpha);
    } else {
        set_overlay_alpha(overlay, target_alpha);
    }

    if (!permanent) {
        int visible_ms = g_settings.overlay_duration_ms;
        if (animate) {
            if (visible_ms > OVERLAY_FADE_DURATION_MS * 2) {
                visible_ms -= OVERLAY_FADE_DURATION_MS;
            } else {
                visible_ms = OVERLAY_FADE_DURATION_MS;
            }
        }
        SetTimer(overlay->hwnd, OVERLAY_HIDE_TIMER_ID, (UINT)visible_ms, NULL);
    }
}

static LRESULT CALLBACK overlay_proc(HWND hwnd, UINT message,
                                     WPARAM wparam, LPARAM lparam)
{
    OverlayWindow *overlay =
        (OverlayWindow *)GetWindowLongPtrW(hwnd, GWLP_USERDATA);

    switch (message) {
    case WM_ERASEBKGND:
        return 1;

    case WM_PAINT: {
        PAINTSTRUCT paint;
        HDC dc = BeginPaint(hwnd, &paint);
        RECT rect;
        RECT text_rect;
        HBRUSH background;
        HFONT font;
        HGDIOBJ old_font;
        WCHAR number[12];
        const WCHAR *text;
        int height;
        int font_height;

        GetClientRect(hwnd, &rect);
        background = CreateSolidBrush(overlay && overlay->permanent
                                          ? GetSysColor(COLOR_HIGHLIGHT)
                                          : RGB(18, 21, 28));
        FillRect(dc, &rect, background);
        DeleteObject(background);

        height = rect.bottom - rect.top;
        if (overlay && overlay->permanent) {
            if (g_desktop_number > 0) {
                wsprintfW(number, L"%d", g_desktop_number);
            } else {
                wsprintfW(number, L"?");
            }
            text = number;
            font_height = height * 3 / 5;
            if (font_height < 24) {
                font_height = 24;
            } else if (font_height > 64) {
                font_height = 64;
            }
        } else {
            text = g_desktop_name;
            font_height = height / 4;
            if (font_height < 20) {
                font_height = 20;
            } else if (font_height > 96) {
                font_height = 96;
            }
        }
        font = CreateFontW(
            -font_height, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
            ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
        old_font = SelectObject(dc, font);
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, overlay && overlay->permanent
                         ? GetSysColor(COLOR_HIGHLIGHTTEXT)
                         : RGB(255, 255, 255));

        if (overlay && overlay->permanent) {
            text_rect = rect;
            ++text_rect.left;
            DrawTextW(dc, text, -1, &text_rect,
                      DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        } else {
            text_rect = rect;
            text_rect.left += (rect.right - rect.left) / 12;
            text_rect.right -= (rect.right - rect.left) / 12;
            text_rect.top += (rect.bottom - rect.top) / 8;
            text_rect.bottom -= (rect.bottom - rect.top) / 8;
            DrawTextW(dc, text, -1, &text_rect,
                      DT_CENTER | DT_VCENTER | DT_SINGLELINE |
                      DT_END_ELLIPSIS | DT_NOPREFIX);
        }

        SelectObject(dc, old_font);
        DeleteObject(font);
        EndPaint(hwnd, &paint);
        return 0;
    }

    case WM_TIMER:
        if (overlay) {
            if (wparam == OVERLAY_ANIMATION_TIMER_ID) {
                DWORD elapsed = GetTickCount() - overlay->animation_started_at;
                if (elapsed >= OVERLAY_FADE_DURATION_MS) {
                    set_overlay_alpha(overlay, overlay->target_alpha);
                    KillTimer(hwnd, OVERLAY_ANIMATION_TIMER_ID);
                    if (overlay->fading_out) {
                        overlay->fading_out = FALSE;
                        ShowWindow(hwnd, SW_HIDE);
                    }
                } else {
                    int alpha = overlay->animation_start_alpha +
                        ((overlay->target_alpha - overlay->animation_start_alpha) *
                         (int)elapsed) / OVERLAY_FADE_DURATION_MS;
                    set_overlay_alpha(overlay, alpha);
                }
            } else if (wparam == OVERLAY_HIDE_TIMER_ID) {
                KillTimer(hwnd, OVERLAY_HIDE_TIMER_ID);
                if (overlay->animated) {
                    overlay->fading_out = TRUE;
                    start_overlay_fade(overlay, 0);
                } else {
                    ShowWindow(hwnd, SW_HIDE);
                }
            }
        }
        return 0;

    case WM_NCHITTEST:
        return HTTRANSPARENT;
    }

    return DefWindowProcW(hwnd, message, wparam, lparam);
}

static void show_switch_overlays(void)
{
    MonitorRects monitors;
    int i;

    if (!g_settings.overlay_enabled) {
        hide_overlay_windows(g_switch_overlays, 0);
        return;
    }

    collect_monitors(&monitors, g_settings.overlay_all_monitors);
    for (i = 0; i < monitors.count; ++i) {
        show_overlay_window(&g_switch_overlays[i], &monitors.rects[i], FALSE,
                            g_settings.overlay_animate,
                            g_settings.overlay_translucent);
    }
    hide_overlay_windows(g_switch_overlays, monitors.count);
}

static void show_permanent_overlays(void)
{
    MonitorRects monitors;
    int i;

    if (!g_settings.permanent_enabled) {
        hide_overlay_windows(g_permanent_overlays, 0);
        return;
    }

    collect_monitors(&monitors, g_settings.permanent_all_monitors);
    for (i = 0; i < monitors.count; ++i) {
        show_overlay_window(&g_permanent_overlays[i], &monitors.rects[i], TRUE,
                            g_settings.permanent_animate,
                            g_settings.permanent_translucent);
    }
    hide_overlay_windows(g_permanent_overlays, monitors.count);
}

static void show_desktop_overlays(void)
{
    show_permanent_overlays();
    show_switch_overlays();
}

static void hide_all_overlays(void)
{
    hide_overlay_windows(g_switch_overlays, 0);
    hide_overlay_windows(g_permanent_overlays, 0);
}

static DWORD WINAPI desktop_monitor_thread(LPVOID parameter)
{
    HKEY key;
    HANDLE change_event;
    HANDLE handles[2];
    HWND hwnd = (HWND)parameter;

    if (RegOpenKeyExW(HKEY_CURRENT_USER, DESKTOP_KEY, 0,
                      KEY_NOTIFY, &key) != ERROR_SUCCESS) {
        return 1;
    }

    change_event = CreateEventW(NULL, FALSE, FALSE, NULL);
    if (!change_event) {
        RegCloseKey(key);
        return 1;
    }

    handles[0] = g_stop_event;
    handles[1] = change_event;
    for (;;) {
        LONG result = RegNotifyChangeKeyValue(
            key, TRUE, REG_NOTIFY_CHANGE_LAST_SET | REG_NOTIFY_CHANGE_NAME,
            change_event, TRUE);
        DWORD wait_result;

        if (result != ERROR_SUCCESS) {
            if (WaitForSingleObject(g_stop_event, 1000) == WAIT_OBJECT_0) {
                break;
            }
            continue;
        }

        wait_result = WaitForMultipleObjects(2, handles, FALSE, INFINITE);
        if (wait_result == WAIT_OBJECT_0) {
            break;
        }
        if (wait_result == WAIT_OBJECT_0 + 1) {
            PostMessageW(hwnd, WM_DESKTOPS_CHANGED, 0, 0);
        }
    }

    CloseHandle(change_event);
    RegCloseKey(key);
    return 0;
}

static void open_task_view(void)
{
    INPUT input[4];

    memset(input, 0, sizeof(input));
    input[0].type = INPUT_KEYBOARD;
    input[0].ki.wVk = VK_LWIN;
    input[1].type = INPUT_KEYBOARD;
    input[1].ki.wVk = VK_TAB;
    input[2].type = INPUT_KEYBOARD;
    input[2].ki.wVk = VK_TAB;
    input[2].ki.dwFlags = KEYEVENTF_KEYUP;
    input[3].type = INPUT_KEYBOARD;
    input[3].ki.wVk = VK_LWIN;
    input[3].ki.dwFlags = KEYEVENTF_KEYUP;
    SendInput(4, input, sizeof(INPUT));
}

static void center_dialog(HWND hwnd)
{
    RECT window;
    POINT cursor;
    HMONITOR monitor;
    MONITORINFO info;
    int width;
    int height;

    GetWindowRect(hwnd, &window);
    width = window.right - window.left;
    height = window.bottom - window.top;
    GetCursorPos(&cursor);
    monitor = MonitorFromPoint(cursor, MONITOR_DEFAULTTONEAREST);
    info.cbSize = sizeof(info);
    if (!GetMonitorInfoW(monitor, &info)) {
        return;
    }

    MoveWindow(
        hwnd,
        info.rcMonitor.left +
            ((info.rcMonitor.right - info.rcMonitor.left) - width) / 2,
        info.rcMonitor.top +
            ((info.rcMonitor.bottom - info.rcMonitor.top) - height) / 2,
        width, height, FALSE);
}

static int settings_duration_id(int duration)
{
    switch (duration) {
    case 500:
        return IDC_SET_DURATION_500;
    case 1000:
        return IDC_SET_DURATION_1000;
    case 3000:
        return IDC_SET_DURATION_3000;
    default:
        return IDC_SET_DURATION_2000;
    }
}

static int settings_duration_from_dialog(HWND dialog)
{
    if (IsDlgButtonChecked(dialog, IDC_SET_DURATION_500) == BST_CHECKED) {
        return 500;
    }
    if (IsDlgButtonChecked(dialog, IDC_SET_DURATION_1000) == BST_CHECKED) {
        return 1000;
    }
    if (IsDlgButtonChecked(dialog, IDC_SET_DURATION_3000) == BST_CHECKED) {
        return 3000;
    }
    return 2000;
}

static void update_settings_dependencies(HWND dialog)
{
    BOOL overlay_enabled =
        IsDlgButtonChecked(dialog, IDC_SET_OVERLAY_ENABLED) == BST_CHECKED;
    BOOL permanent_enabled =
        IsDlgButtonChecked(dialog, IDC_SET_PERMANENT_ENABLED) == BST_CHECKED;

    EnableWindow(GetDlgItem(dialog, IDC_SET_DURATION_500), overlay_enabled);
    EnableWindow(GetDlgItem(dialog, IDC_SET_DURATION_1000), overlay_enabled);
    EnableWindow(GetDlgItem(dialog, IDC_SET_DURATION_2000), overlay_enabled);
    EnableWindow(GetDlgItem(dialog, IDC_SET_DURATION_3000), overlay_enabled);
    EnableWindow(GetDlgItem(dialog, IDC_SET_OVERLAY_ANIMATE), overlay_enabled);
    EnableWindow(GetDlgItem(dialog, IDC_SET_OVERLAY_TRANSLUCENT), overlay_enabled);
    EnableWindow(GetDlgItem(dialog, IDC_SET_OVERLAY_ALL_MONITORS), overlay_enabled);

    EnableWindow(GetDlgItem(dialog, IDC_SET_PERMANENT_ANIMATE), permanent_enabled);
    EnableWindow(GetDlgItem(dialog, IDC_SET_PERMANENT_TRANSLUCENT), permanent_enabled);
    EnableWindow(GetDlgItem(dialog, IDC_SET_PERMANENT_ALL_MONITORS),
                 permanent_enabled);
}

static void read_settings_controls(HWND dialog)
{
    g_settings_draft.overlay_enabled =
        IsDlgButtonChecked(dialog, IDC_SET_OVERLAY_ENABLED) == BST_CHECKED;
    g_settings_draft.overlay_duration_ms =
        settings_duration_from_dialog(dialog);
    g_settings_draft.overlay_animate =
        IsDlgButtonChecked(dialog, IDC_SET_OVERLAY_ANIMATE) == BST_CHECKED;
    g_settings_draft.overlay_translucent =
        IsDlgButtonChecked(dialog, IDC_SET_OVERLAY_TRANSLUCENT) == BST_CHECKED;
    g_settings_draft.overlay_all_monitors =
        IsDlgButtonChecked(dialog, IDC_SET_OVERLAY_ALL_MONITORS) == BST_CHECKED;
    g_settings_draft.permanent_enabled =
        IsDlgButtonChecked(dialog, IDC_SET_PERMANENT_ENABLED) == BST_CHECKED;
    g_settings_draft.permanent_animate =
        IsDlgButtonChecked(dialog, IDC_SET_PERMANENT_ANIMATE) == BST_CHECKED;
    g_settings_draft.permanent_translucent =
        IsDlgButtonChecked(dialog, IDC_SET_PERMANENT_TRANSLUCENT) == BST_CHECKED;
    g_settings_draft.permanent_all_monitors =
        IsDlgButtonChecked(dialog, IDC_SET_PERMANENT_ALL_MONITORS) == BST_CHECKED;
    g_settings_draft.task_view_on_click =
        IsDlgButtonChecked(dialog, IDC_SET_TASK_VIEW_CLICK) == BST_CHECKED;
    g_settings_draft.startup_with_windows =
        IsDlgButtonChecked(dialog, IDC_SET_STARTUP) == BST_CHECKED;
}

static BOOL apply_settings_dialog(HWND dialog)
{
    AppSettings previous_settings;
    BOOL startup_changed;
    BOOL startup_saved;
    BOOL startup_before;

    read_settings_controls(dialog);
    previous_settings = g_settings;
    startup_before = startup_is_enabled();
    startup_changed =
        startup_before != g_settings_draft.startup_with_windows;
    startup_saved = !startup_changed ||
                    set_startup_enabled(g_settings_draft.startup_with_windows);
    if (!startup_saved) {
        MessageBoxW(dialog, L"Could not update the Windows startup setting.",
                    APP_NAME, MB_OK | MB_ICONERROR);
        return FALSE;
    }

    g_settings = g_settings_draft;
    if (!save_settings()) {
        g_settings = previous_settings;
        if (startup_changed) {
            set_startup_enabled(startup_before);
        }
        MessageBoxW(dialog, L"Could not save settings.ini beside the executable.",
                    APP_NAME, MB_OK | MB_ICONERROR);
        return FALSE;
    }

    hide_all_overlays();
    if (g_settings.permanent_enabled) {
        show_permanent_overlays();
    }
    return TRUE;
}

static INT_PTR CALLBACK settings_dialog_proc(HWND dialog, UINT message,
                                             WPARAM wparam, LPARAM lparam)
{
    switch (message) {
    case WM_INITDIALOG:
        g_settings_draft = *(const AppSettings *)lparam;
        g_settings_draft.startup_with_windows = startup_is_enabled();
        CheckDlgButton(dialog, IDC_SET_OVERLAY_ENABLED,
                       g_settings_draft.overlay_enabled ? BST_CHECKED : BST_UNCHECKED);
        CheckRadioButton(
            dialog, IDC_SET_DURATION_500, IDC_SET_DURATION_3000,
            settings_duration_id(g_settings_draft.overlay_duration_ms));
        CheckDlgButton(dialog, IDC_SET_OVERLAY_ANIMATE,
                       g_settings_draft.overlay_animate ? BST_CHECKED : BST_UNCHECKED);
        CheckDlgButton(dialog, IDC_SET_OVERLAY_TRANSLUCENT,
                       g_settings_draft.overlay_translucent ? BST_CHECKED : BST_UNCHECKED);
        CheckDlgButton(dialog, IDC_SET_OVERLAY_ALL_MONITORS,
                       g_settings_draft.overlay_all_monitors ? BST_CHECKED : BST_UNCHECKED);
        CheckDlgButton(dialog, IDC_SET_PERMANENT_ENABLED,
                       g_settings_draft.permanent_enabled ? BST_CHECKED : BST_UNCHECKED);
        CheckDlgButton(dialog, IDC_SET_PERMANENT_ANIMATE,
                       g_settings_draft.permanent_animate ? BST_CHECKED : BST_UNCHECKED);
        CheckDlgButton(dialog, IDC_SET_PERMANENT_TRANSLUCENT,
                       g_settings_draft.permanent_translucent ? BST_CHECKED : BST_UNCHECKED);
        CheckDlgButton(dialog, IDC_SET_PERMANENT_ALL_MONITORS,
                       g_settings_draft.permanent_all_monitors ? BST_CHECKED : BST_UNCHECKED);
        CheckDlgButton(dialog, IDC_SET_TASK_VIEW_CLICK,
                       g_settings_draft.task_view_on_click ? BST_CHECKED : BST_UNCHECKED);
        CheckDlgButton(dialog, IDC_SET_STARTUP,
                       g_settings_draft.startup_with_windows ? BST_CHECKED : BST_UNCHECKED);
        CheckDlgButton(dialog, IDC_SET_RESERVED_POSITION, BST_UNCHECKED);
        CheckDlgButton(dialog, IDC_SET_RESERVED_HOTKEYS, BST_UNCHECKED);
        if (g_app_icon) {
            SendMessageW(dialog, WM_SETICON, ICON_SMALL, (LPARAM)g_app_icon);
            SendMessageW(dialog, WM_SETICON, ICON_BIG, (LPARAM)g_app_icon);
        }
        center_dialog(dialog);
        update_settings_dependencies(dialog);
        return TRUE;

    case WM_COMMAND:
        if (LOWORD(wparam) == IDC_SET_OVERLAY_ENABLED ||
            LOWORD(wparam) == IDC_SET_PERMANENT_ENABLED) {
            update_settings_dependencies(dialog);
            return TRUE;
        }
        if (LOWORD(wparam) == IDOK) {
            if (apply_settings_dialog(dialog)) {
                EndDialog(dialog, IDOK);
            }
            return TRUE;
        }
        if (LOWORD(wparam) == IDC_SET_APPLY) {
            apply_settings_dialog(dialog);
            return TRUE;
        }
        if (LOWORD(wparam) == IDCANCEL) {
            EndDialog(dialog, IDCANCEL);
            return TRUE;
        }
        break;

    case WM_CLOSE:
        EndDialog(dialog, IDCANCEL);
        return TRUE;
    }

    return FALSE;
}

static INT_PTR CALLBACK about_dialog_proc(HWND dialog, UINT message,
                                          WPARAM wparam, LPARAM lparam)
{
    (void)lparam;
    switch (message) {
    case WM_INITDIALOG: {
        WCHAR text[128];
        HDC dc;
        int font_height;

        wsprintfW(text, L"Version %s", APP_VERSION);
        SetDlgItemTextW(dialog, IDC_ABOUT_VERSION, text);
        wsprintfW(text, L"Build %s", APP_BUILD_DATE);
        SetDlgItemTextW(dialog, IDC_ABOUT_BUILD, text);
        dc = GetDC(dialog);
        font_height = -MulDiv(12, GetDeviceCaps(dc, LOGPIXELSY), 72);
        ReleaseDC(dialog, dc);
        g_about_title_font = CreateFontW(
            font_height, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
            CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
        SendDlgItemMessageW(dialog, IDC_ABOUT_TITLE, WM_SETFONT,
                            (WPARAM)g_about_title_font, TRUE);
        if (g_app_icon) {
            SendDlgItemMessageW(dialog, IDC_ABOUT_ICON, STM_SETICON,
                                (WPARAM)g_app_icon, 0);
            SendMessageW(dialog, WM_SETICON, ICON_SMALL, (LPARAM)g_app_icon);
            SendMessageW(dialog, WM_SETICON, ICON_BIG, (LPARAM)g_app_icon);
        }
        center_dialog(dialog);
        return TRUE;
    }

    case WM_COMMAND:
        if (LOWORD(wparam) == IDOK || LOWORD(wparam) == IDCANCEL) {
            EndDialog(dialog, IDOK);
            return TRUE;
        }
        break;

    case WM_CLOSE:
        EndDialog(dialog, IDOK);
        return TRUE;

    case WM_DESTROY:
        if (g_about_title_font) {
            DeleteObject(g_about_title_font);
            g_about_title_font = NULL;
        }
        return TRUE;
    }
    return FALSE;
}

static void show_settings_dialog(HWND owner)
{
    DialogBoxParamW(
        g_instance, MAKEINTRESOURCEW(IDD_SETTINGS), owner,
        settings_dialog_proc, (LPARAM)&g_settings);
}

static void show_about_dialog(HWND owner)
{
    DialogBoxParamW(
        g_instance, MAKEINTRESOURCEW(IDD_ABOUT), owner,
        about_dialog_proc, 0);
}

static void show_context_menu(HWND hwnd)
{
    POINT point;
    UINT command;

    GetCursorPos(&point);
    SetForegroundWindow(hwnd);
    command = (UINT)TrackPopupMenu(
        g_menu, TPM_RIGHTBUTTON | TPM_RETURNCMD | TPM_NONOTIFY,
        point.x, point.y, 0, hwnd, NULL);
    PostMessageW(hwnd, WM_NULL, 0, 0);

    if (command == MENU_TASK_VIEW) {
        open_task_view();
    } else if (command == MENU_SETTINGS) {
        show_settings_dialog(hwnd);
    } else if (command == MENU_ABOUT) {
        show_about_dialog(hwnd);
    } else if (command == MENU_EXIT) {
        DestroyWindow(hwnd);
    }
}

static void remove_tray_icon(void)
{
    Shell_NotifyIconW(NIM_DELETE, &g_nid);
    if (g_icon) {
        DestroyIcon(g_icon);
        g_icon = NULL;
    }
}

static LRESULT CALLBACK window_proc(HWND hwnd, UINT message,
                                    WPARAM wparam, LPARAM lparam)
{
    if (g_taskbar_created_message && message == g_taskbar_created_message) {
        update_tray_icon(TRUE);
        return 0;
    }

    switch (message) {
    case WM_CREATE:
        g_hwnd = hwnd;
        g_nid.cbSize = sizeof(g_nid);
        g_nid.hWnd = hwnd;
        g_nid.uID = TRAY_ICON_ID;
        g_nid.uCallbackMessage = WM_TRAY_ICON;
        refresh_desktop_number();
        update_tray_icon(TRUE);

        g_stop_event = CreateEventW(NULL, TRUE, FALSE, NULL);
        if (g_stop_event) {
            g_monitor_thread = CreateThread(
                NULL, 0, desktop_monitor_thread, hwnd, 0, NULL);
        }
        return 0;

    case WM_DESKTOPS_CHANGED:
        refresh_and_update_tray();
        show_desktop_overlays();
        return 0;

    case WM_TRAY_ICON:
        switch (LOWORD(lparam)) {
        case NIN_SELECT:
        case NIN_KEYSELECT:
        case WM_LBUTTONUP:
            if (g_settings.task_view_on_click) {
                open_task_view();
            }
            return 0;
        case WM_CONTEXTMENU:
        case WM_RBUTTONUP:
            show_context_menu(hwnd);
            return 0;
        }
        return 0;

    case WM_COMMAND:
        if (LOWORD(wparam) == MENU_TASK_VIEW) {
            open_task_view();
        } else if (LOWORD(wparam) == MENU_SETTINGS) {
            show_settings_dialog(hwnd);
        } else if (LOWORD(wparam) == MENU_ABOUT) {
            show_about_dialog(hwnd);
        } else if (LOWORD(wparam) == MENU_EXIT) {
            DestroyWindow(hwnd);
        }
        return 0;

    case WM_DPICHANGED:
        refresh_and_update_tray();
        return 0;

    case WM_DISPLAYCHANGE:
        if (g_settings.permanent_enabled) {
            show_permanent_overlays();
        }
        return 0;

    case WM_CLOSE:
        DestroyWindow(hwnd);
        return 0;

    case WM_DESTROY:
        if (g_stop_event) {
            SetEvent(g_stop_event);
        }
        if (g_monitor_thread) {
            WaitForSingleObject(g_monitor_thread, 1000);
            CloseHandle(g_monitor_thread);
            g_monitor_thread = NULL;
        }
        if (g_stop_event) {
            CloseHandle(g_stop_event);
            g_stop_event = NULL;
        }
        hide_all_overlays();
        remove_tray_icon();
        PostQuitMessage(0);
        return 0;
    }

    return DefWindowProcW(hwnd, message, wparam, lparam);
}

static int run_application(HINSTANCE instance)
{
    HANDLE mutex;
    WNDCLASSEXW window_class;
    WNDCLASSEXW overlay_class;
    MSG message;

    mutex = CreateMutexW(NULL, FALSE, MUTEX_NAME);
    if (mutex && GetLastError() == ERROR_ALREADY_EXISTS) {
        CloseHandle(mutex);
        return 0;
    }

    g_instance = instance;
    g_app_icon = LoadIconW(instance, MAKEINTRESOURCEW(IDI_APP_ICON));
    load_settings();
    SetProcessDPIAware();
    memset(&window_class, 0, sizeof(window_class));
    window_class.cbSize = sizeof(window_class);
    window_class.lpfnWndProc = window_proc;
    window_class.hInstance = instance;
    window_class.hCursor = LoadCursorW(NULL, IDC_ARROW);
    window_class.hIcon = g_app_icon;
    window_class.hIconSm = g_app_icon;
    window_class.lpszClassName = WINDOW_CLASS;
    if (!RegisterClassExW(&window_class)) {
        if (mutex) CloseHandle(mutex);
        return 1;
    }

    memset(&overlay_class, 0, sizeof(overlay_class));
    overlay_class.cbSize = sizeof(overlay_class);
    overlay_class.lpfnWndProc = overlay_proc;
    overlay_class.hInstance = instance;
    overlay_class.lpszClassName = OVERLAY_CLASS;
    if (!RegisterClassExW(&overlay_class)) {
        if (mutex) CloseHandle(mutex);
        return 1;
    }

    g_taskbar_created_message = RegisterWindowMessageW(L"TaskbarCreated");
    g_menu = CreatePopupMenu();
    if (!g_menu) {
        if (mutex) CloseHandle(mutex);
        return 1;
    }
    AppendMenuW(g_menu, MF_STRING, MENU_TASK_VIEW, L"Task View");
    AppendMenuW(g_menu, MF_STRING, MENU_SETTINGS, L"Settings...");
    AppendMenuW(g_menu, MF_STRING, MENU_ABOUT, L"About...");
    AppendMenuW(g_menu, MF_SEPARATOR, 0, NULL);
    AppendMenuW(g_menu, MF_STRING, MENU_EXIT, L"Exit");

    g_hwnd = CreateWindowExW(
        0, WINDOW_CLASS, APP_NAME, WS_POPUP,
        0, 0, 0, 0, NULL, NULL, instance, NULL);
    if (!g_hwnd) {
        DestroyMenu(g_menu);
        if (mutex) CloseHandle(mutex);
        return 1;
    }

    if (g_settings.permanent_enabled) {
        show_permanent_overlays();
    }

    while (GetMessageW(&message, NULL, 0, 0) > 0) {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }

    DestroyMenu(g_menu);
    if (mutex) CloseHandle(mutex);
    return 0;
}

__attribute__((noreturn))
void WINAPI wWinMainCRTStartup(void)
{
    HINSTANCE instance = GetModuleHandleW(NULL);
    ExitProcess((UINT)run_application(instance));
}
