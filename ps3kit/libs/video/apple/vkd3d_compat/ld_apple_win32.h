/* Win32 names the live draw engine uses beyond runtime/platform/win32_compat.h,
 * for its Apple build on vkd3d (PS3_LD_VKD3D). Text is drawn by a small GDI
 * subset on CoreText (ld_apple_gdi.c); windows, monitors, the keyboard and the
 * performance counters answer "not there", which every caller already handles
 * because they can fail on Windows too. */
#ifndef PS3_LD_APPLE_WIN32_H
#define PS3_LD_APPLE_WIN32_H

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <wchar.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef intptr_t  INT_PTR;
typedef void*     HWND;
typedef void*     HMONITOR;
typedef DWORD     COLORREF;
typedef struct _RECT RECT_FWD;

/** The engine spells its paths with backslashes; on Apple each becomes a slash (a thread's last eight are kept). */
const char* ld_apple_path(const char* path);
FILE* ld_apple_wfopen(const wchar_t* path, const wchar_t* mode);

#define fopen(p, m)                        fopen(ld_apple_path(p), m)
#define remove(p)                          remove(ld_apple_path(p))
#define CreateFileA(p, a, s, sa, d, f, t)  CreateFileA(ld_apple_path(p), a, s, sa, d, f, t)
#define MoveFileExA(a, b, f)               MoveFileExA(ld_apple_path(a), ld_apple_path(b), f)
#define DeleteFileA(p)                     DeleteFileA(ld_apple_path(p))
#define CreateDirectoryA(p, sa)            CreateDirectoryA(ld_apple_path(p), sa)
#define FindFirstFileA(p, d)               FindFirstFileA(ld_apple_path(p), d)
#define GetFileAttributesA(p)              GetFileAttributesA(ld_apple_path(p))
#define GetFileAttributesExA(p, l, i)      GetFileAttributesExA(ld_apple_path(p), l, i)
#define _wfopen(p, m)                      ld_apple_wfopen(p, m)

static inline unsigned long long __rdtsc(void)
{
#if defined(__aarch64__)
    unsigned long long v;
    __asm__ __volatile__("mrs %0, cntvct_el0" : "=r"(v));
    return v;
#else
    return __builtin_readcyclecounter();
#endif
}
#define _strtoui64 strtoull
#define _strtoi64  strtoll
#define _atoi64    atoll
#define _popen     popen
#define _pclose    pclose
#define _wcsicmp   wcscasecmp
#define _wcsnicmp  wcsncasecmp
#define _snwprintf swprintf
#ifndef IsEqualIID
#define IsEqualIID(a, b) IsEqualGUID(a, b)
#endif

static inline BOOL IsProcessorFeaturePresent(DWORD feature) { (void)feature; return FALSE; }
static inline BOOL SetProcessAffinityMask(HANDLE process, DWORD_PTR mask) { (void)process; (void)mask; return TRUE; }

#define WRITE_WATCH_FLAG_RESET 0x01u
static inline UINT GetWriteWatch(DWORD flags, PVOID base, SIZE_T size, PVOID* addresses, ULONG_PTR* count, ULONG* granularity)
{
    (void)flags; (void)base; (void)size; (void)addresses; (void)granularity;
    if (count) *count = 0;
    return 1u;
}

typedef struct {
    DWORD   dwOSVersionInfoSize;
    DWORD   dwMajorVersion;
    DWORD   dwMinorVersion;
    DWORD   dwBuildNumber;
    DWORD   dwPlatformId;
    wchar_t szCSDVersion[128];
} OSVERSIONINFOW;

#define COINIT_MULTITHREADED     0x0u
#define COINIT_APARTMENTTHREADED 0x2u
#define CLSCTX_INPROC_SERVER     0x1u
static inline HRESULT CoInitializeEx(void* reserved, DWORD flags) { (void)reserved; (void)flags; return S_FALSE; }
static inline void    CoUninitialize(void) {}

/* the window and the monitor: there is no HWND on Apple */
#define GA_ROOT                  2u
#define MONITOR_DEFAULTTONEAREST 0x00000002u
#define ENUM_CURRENT_SETTINGS    ((DWORD)-1)
#define CCHDEVICENAME            32
typedef struct { DWORD cbSize; struct { LONG left, top, right, bottom; } rcMonitor, rcWork; DWORD dwFlags; } MONITORINFO;
typedef struct { DWORD cbSize; struct { LONG left, top, right, bottom; } rcMonitor, rcWork; DWORD dwFlags;
                 wchar_t szDevice[CCHDEVICENAME]; } MONITORINFOEXW;
typedef struct { wchar_t dmDeviceName[32]; WORD dmSpecVersion, dmDriverVersion, dmSize, dmDriverExtra; DWORD dmFields;
                 DWORD dmPelsWidth, dmPelsHeight, dmDisplayFlags, dmDisplayFrequency; } DEVMODEW;
static inline HWND     GetForegroundWindow(void) { return NULL; }
static inline DWORD    GetWindowThreadProcessId(HWND w, DWORD* pid) { (void)w; if (pid) *pid = 0; return 0; }
static inline HWND     GetAncestor(HWND w, UINT flags) { (void)flags; return w; }
static inline HMONITOR MonitorFromWindow(HWND w, DWORD flags) { (void)w; (void)flags; return NULL; }
static inline BOOL     GetMonitorInfoW(HMONITOR m, MONITORINFO* mi) { (void)m; (void)mi; return FALSE; }
static inline BOOL     EnumDisplaySettingsW(const wchar_t* dev, DWORD mode, DEVMODEW* dm) { (void)dev; (void)mode; (void)dm; return FALSE; }
/** The drawable's size in pixels from the Apple host (ld_apple_device.c); FALSE when it runs headless. */
BOOL GetClientRect(HWND w, RECT_FWD* r);

/* the keyboard: input comes from the pad (cellPad) on Apple */
static inline SHORT GetAsyncKeyState(int key) { (void)key; return 0; }
#define VK_LBUTTON  0x01
#define VK_RBUTTON  0x02
#define VK_MBUTTON  0x04
#define VK_XBUTTON1 0x05
#define VK_XBUTTON2 0x06
#define VK_BACK     0x08
#define VK_TAB      0x09
#define VK_RETURN   0x0D
#define VK_SHIFT    0x10
#define VK_CONTROL  0x11
#define VK_MENU     0x12
#define VK_CAPITAL  0x14
#define VK_ESCAPE   0x1B
#define VK_SPACE    0x20
#define VK_PRIOR    0x21
#define VK_NEXT     0x22
#define VK_END      0x23
#define VK_HOME     0x24
#define VK_LEFT     0x25
#define VK_UP       0x26
#define VK_RIGHT    0x27
#define VK_DOWN     0x28
#define VK_INSERT   0x2D
#define VK_DELETE   0x2E
#define VK_F1       0x70
#define VK_F2       0x71
#define VK_F3       0x72
#define VK_F4       0x73
#define VK_F5       0x74
#define VK_F6       0x75
#define VK_F7       0x76
#define VK_F8       0x77
#define VK_F9       0x78
#define VK_F10      0x79
#define VK_F11      0x7A
#define VK_F12      0x7B
#define VK_LSHIFT   0xA0
#define VK_RSHIFT   0xA1
#define VK_LCONTROL 0xA2
#define VK_RCONTROL 0xA3
#define VK_LMENU    0xA4
#define VK_RMENU    0xA5
#define VK_OEM_1      0xBA
#define VK_OEM_PLUS   0xBB
#define VK_OEM_COMMA  0xBC
#define VK_OEM_MINUS  0xBD
#define VK_OEM_PERIOD 0xBE
#define VK_OEM_2      0xBF
#define VK_OEM_3      0xC0
#define VK_OEM_4      0xDB
#define VK_OEM_5      0xDC
#define VK_OEM_6      0xDD
#define VK_OEM_7      0xDE

/* GDI: memory DCs over 32-bit top-down DIB sections, fonts and text (ld_apple_gdi.c) */
typedef void* HGDIOBJ;
typedef void* HDC;
typedef void* HFONT;
typedef void* HBITMAP;
typedef struct { LONG cx, cy; } SIZE;
typedef struct {
    DWORD biSize; LONG biWidth, biHeight; WORD biPlanes, biBitCount; DWORD biCompression, biSizeImage;
    LONG biXPelsPerMeter, biYPelsPerMeter; DWORD biClrUsed, biClrImportant;
} BITMAPINFOHEADER;
typedef struct { BYTE rgbBlue, rgbGreen, rgbRed, rgbReserved; } RGBQUAD;
typedef struct { BITMAPINFOHEADER bmiHeader; RGBQUAD bmiColors[1]; } BITMAPINFO;
typedef struct {
    LONG tmHeight, tmAscent, tmDescent, tmInternalLeading, tmExternalLeading, tmAveCharWidth, tmMaxCharWidth, tmWeight,
         tmOverhang, tmDigitizedAspectX, tmDigitizedAspectY;
    wchar_t tmFirstChar, tmLastChar, tmDefaultChar, tmBreakChar;
    BYTE tmItalic, tmUnderlined, tmStruckOut, tmPitchAndFamily, tmCharSet;
} TEXTMETRICW;

#define RGB(r, g, b) ((COLORREF)(((BYTE)(r)) | ((WORD)((BYTE)(g)) << 8) | (((DWORD)(BYTE)(b)) << 16)))
#define BI_RGB          0u
#define DIB_RGB_COLORS  0u
#define TRANSPARENT     1
#define OPAQUE          2
#define FW_DONTCARE     0
#define FW_THIN         100
#define FW_LIGHT        300
#define FW_NORMAL       400
#define FW_MEDIUM       500
#define FW_SEMIBOLD     600
#define FW_BOLD         700
#define FW_EXTRABOLD    800
#define FW_BLACK        900
#define DEFAULT_CHARSET 1
#define OUT_DEFAULT_PRECIS 0
#define OUT_TT_PRECIS   4
#define CLIP_DEFAULT_PRECIS 0
#define DEFAULT_QUALITY 0
#define ANTIALIASED_QUALITY 4
#define CLEARTYPE_QUALITY 5
#define DEFAULT_PITCH   0
#define FF_DONTCARE     0
#define FF_SWISS        0x20
#define GGI_MARK_NONEXISTING_GLYPHS 0x0001u
#define FR_PRIVATE      0x10u

HDC     CreateCompatibleDC(HDC dc);
BOOL    DeleteDC(HDC dc);
HDC     GetDC(HWND w);
int     ReleaseDC(HWND w, HDC dc);
int     GetDeviceCaps(HDC dc, int index);
HBITMAP CreateDIBSection(HDC dc, const BITMAPINFO* bi, UINT usage, void** bits, HANDLE section, DWORD offset);
HFONT   CreateFontW(int height, int width, int escapement, int orientation, int weight, DWORD italic, DWORD underline,
                    DWORD strike, DWORD charset, DWORD out_precision, DWORD clip_precision, DWORD quality,
                    DWORD pitch_and_family, const wchar_t* face);
HGDIOBJ SelectObject(HDC dc, HGDIOBJ obj);
BOOL    DeleteObject(HGDIOBJ obj);
BOOL    GdiFlush(void);
int     SetBkMode(HDC dc, int mode);
COLORREF SetTextColor(HDC dc, COLORREF color);
BOOL    TextOutW(HDC dc, int x, int y, const wchar_t* s, int n);
BOOL    GetTextExtentPoint32W(HDC dc, const wchar_t* s, int n, SIZE* size);
BOOL    GetTextExtentExPointW(HDC dc, const wchar_t* s, int n, int max_extent, int* fit, int* dx, SIZE* size);
BOOL    GetTextMetricsW(HDC dc, TEXTMETRICW* tm);
int     GetTextFaceW(HDC dc, int n, wchar_t* face);
DWORD   GetGlyphIndicesW(HDC dc, const wchar_t* s, int n, WORD* glyphs, DWORD flags);
int     AddFontResourceExW(const wchar_t* path, DWORD flags, void* reserved);

/** A PNG (or any ImageIO format) as side x side straight-alpha BGRA; 1 when done (the trophy toast's icon). */
int ld_apple_image_bgra(const char* path_utf8, int side, unsigned char* out);

#ifdef __cplusplus
}
#endif
#endif
