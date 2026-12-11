/* Bookr GUI - functions that newer Windows versions have and Windows 7
 * does not. Each is looked up when first needed; without it the Windows 7
 * way is used. (Linking to them directly would stop the program starting on
 * Windows 7 at all.) */
#include "gui.h"

typedef UINT(WINAPI *dpi_for_window_fn)(HWND);
typedef BOOL(WINAPI *spi_for_dpi_fn)(UINT, UINT, PVOID, UINT, UINT);
typedef int(WINAPI *metrics_for_dpi_fn)(int, UINT);

static struct {
    bool loaded;
    dpi_for_window_fn dpi_for_window;  /* Windows 10 1607 */
    spi_for_dpi_fn spi_for_dpi;        /* Windows 10 1607 */
    metrics_for_dpi_fn metrics_for_dpi; /* Windows 10 1607 */
    int system_dpi;
} C;

static void load(void)
{
    if (C.loaded)
        return;
    C.loaded = true;
    HMODULE user32 = GetModuleHandleW(L"user32.dll");
    if (user32) {
        C.dpi_for_window = (dpi_for_window_fn)(void (*)(void))GetProcAddress(
            user32, "GetDpiForWindow");
        C.spi_for_dpi = (spi_for_dpi_fn)(void (*)(void))GetProcAddress(
            user32, "SystemParametersInfoForDpi");
        C.metrics_for_dpi = (metrics_for_dpi_fn)(void (*)(void))GetProcAddress(
            user32, "GetSystemMetricsForDpi");
    }
    HDC dc = GetDC(NULL);
    C.system_dpi = dc ? GetDeviceCaps(dc, LOGPIXELSY) : 96;
    if (dc)
        ReleaseDC(NULL, dc);
    if (C.system_dpi <= 0)
        C.system_dpi = 96;
}

UINT ui_dpi(HWND w)
{
    load();
    UINT dpi = C.dpi_for_window && w ? C.dpi_for_window(w) : 0;
    return dpi ? dpi : (UINT)C.system_dpi;
}

HFONT ui_message_font(HWND w)
{
    load();
    NONCLIENTMETRICSW ncm = {0};
    ncm.cbSize = sizeof ncm;
    if (!(C.spi_for_dpi &&
          C.spi_for_dpi(SPI_GETNONCLIENTMETRICS, sizeof ncm, &ncm, 0, ui_dpi(w)))) {
        /* Windows 7: the system DPI, which is the only one */
        ncm.cbSize = sizeof ncm;
        SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof ncm, &ncm, 0);
    }
    return CreateFontIndirectW(&ncm.lfMessageFont);
}

int ui_metric(HWND w, int index)
{
    load();
    if (C.metrics_for_dpi)
        return C.metrics_for_dpi(index, ui_dpi(w));
    return GetSystemMetrics(index);
}

bool ui_windows_build_at_least(DWORD major, DWORD build)
{
    /* RtlGetVersion tells the truth; GetVersionEx is capped by the manifest */
    typedef LONG(WINAPI * rtl_fn)(OSVERSIONINFOW *);
    static OSVERSIONINFOW v;
    if (!v.dwOSVersionInfoSize) {
        v.dwOSVersionInfoSize = sizeof v;
        HMODULE nt = GetModuleHandleW(L"ntdll.dll");
        rtl_fn rtl = nt ? (rtl_fn)(void (*)(void))GetProcAddress(nt, "RtlGetVersion") : NULL;
        if (!rtl || rtl(&v) != 0)
            v.dwMajorVersion = 6; /* assume Windows 7 */
    }
    return v.dwMajorVersion > major || (v.dwMajorVersion == major && v.dwBuildNumber >= build);
}

void ui_menu_logfont(HWND w, LOGFONTW *lf)
{
    load();
    NONCLIENTMETRICSW ncm = {0};
    ncm.cbSize = sizeof ncm;
    if (!(C.spi_for_dpi &&
          C.spi_for_dpi(SPI_GETNONCLIENTMETRICS, sizeof ncm, &ncm, 0, ui_dpi(w)))) {
        ncm.cbSize = sizeof ncm;
        SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof ncm, &ncm, 0);
    }
    *lf = ncm.lfMenuFont;
}
