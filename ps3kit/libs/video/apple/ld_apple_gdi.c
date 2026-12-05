/* The GDI subset the live draw engine draws its menus, trophy cards and
 * credit line with, on CoreText: memory DCs over 32-bit top-down DIB sections
 * (BGRX in memory, as GDI keeps them), fonts by face and weight, text drawn
 * antialiased in the DC's colour over what is already there. "Segoe UI" is
 * the system font; other faces are looked up by name and, when CoreText does
 * not have them, are the system font too (GetTextFaceW then says so, which is
 * how the engine finds out). Also the engine's path spelling and ImageIO
 * decoding for the trophy icons. */
#if defined(PS3_LD_VKD3D)

#include <CoreFoundation/CoreFoundation.h>
#include <CoreGraphics/CoreGraphics.h>
#include <CoreText/CoreText.h>
#include <ImageIO/ImageIO.h>
#include <limits.h>
#include <windows.h>

#define LD_GDI_MAGIC 0x47444931u

enum { LD_GDI_DC = 1, LD_GDI_BITMAP, LD_GDI_FONT };

typedef struct ld_gdi_obj {
    uint32_t     magic;
    int          kind;
    int          stock;
    void*        bits;
    int          w, h;
    CTFontRef    font;
    LONG         em;
    wchar_t      face[64];
} ld_gdi_obj;

typedef struct {
    uint32_t     magic;
    int          kind;
    ld_gdi_obj*  bitmap;
    ld_gdi_obj*  font;
    COLORREF     color;
    int          bk_mode;
    CGContextRef ctx;
} ld_gdi_dc;

static ld_gdi_obj* gdi_obj(HGDIOBJ h, int kind)
{
    ld_gdi_obj* o = (ld_gdi_obj*)h;
    return o && o->magic == LD_GDI_MAGIC && o->kind == kind ? o : NULL;
}

static ld_gdi_dc* gdi_dc(HDC h)
{
    ld_gdi_dc* d = (ld_gdi_dc*)h;
    return d && d->magic == LD_GDI_MAGIC && d->kind == LD_GDI_DC ? d : NULL;
}

/** CoreText's weight trait for a GDI weight (the values UIKit's system font weights use). */
static double gdi_weight_trait(int weight)
{
    static const struct { int w; double t; } k[] = {
        { 100, -0.80 }, { 200, -0.60 }, { 300, -0.40 }, { 400, 0.0 }, { 500, 0.23 },
        { 600, 0.30 }, { 700, 0.40 }, { 800, 0.56 }, { 900, 0.62 } };
    if (weight <= 0) return 0.0;
    for (size_t i = 0; i < sizeof k / sizeof k[0]; i++)
        if (weight <= k[i].w) return k[i].t;
    return 0.62;
}

static CFStringRef gdi_cfstring(const wchar_t* s, int n)
{
    if (n < 0) n = (int)wcslen(s);
    return CFStringCreateWithBytes(NULL, (const UInt8*)s, (CFIndex)n * (CFIndex)sizeof(wchar_t),
                                   sizeof(wchar_t) == 4 ? kCFStringEncodingUTF32LE : kCFStringEncodingUTF16LE, false);
}

static void gdi_wcs_from_cf(CFStringRef s, wchar_t* out, size_t cap)
{
    out[0] = 0;
    if (!s || !cap) return;
    char u8[256];
    if (!CFStringGetCString(s, u8, sizeof u8, kCFStringEncodingUTF8)) return;
    const size_t n = mbstowcs(out, u8, cap - 1);
    out[n == (size_t)-1 ? 0 : n] = 0;
}

/** The system UI font at size px and the given weight. */
static CTFontRef gdi_system_font(double px, int weight)
{
    CTFontRef base = CTFontCreateUIFontForLanguage(kCTFontUIFontSystem, (CGFloat)px, NULL);
    if (!base) return NULL;
    const double t = gdi_weight_trait(weight);
    if (t == 0.0) return base;
    CFNumberRef wn = CFNumberCreate(NULL, kCFNumberDoubleType, &t);
    const void* tk[] = { kCTFontWeightTrait };
    const void* tv[] = { wn };
    CFDictionaryRef traits = CFDictionaryCreate(NULL, tk, tv, 1, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    const void* ak[] = { kCTFontTraitsAttribute };
    const void* av[] = { traits };
    CFDictionaryRef attrs = CFDictionaryCreate(NULL, ak, av, 1, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    CTFontDescriptorRef bd = CTFontCopyFontDescriptor(base);
    CTFontDescriptorRef wd = CTFontDescriptorCreateCopyWithAttributes(bd, attrs);
    CTFontRef f = CTFontCreateWithFontDescriptor(wd, (CGFloat)px, NULL);
    CFRelease(wd); CFRelease(bd); CFRelease(attrs); CFRelease(traits); CFRelease(wn);
    if (!f) return base;
    CFRelease(base);
    return f;
}

/** The named face when CoreText really has it (its family or full name starts with the request); NULL otherwise. */
static CTFontRef gdi_named_font(const wchar_t* face, double px, int weight)
{
    CFStringRef name = gdi_cfstring(face, -1);
    if (!name) return NULL;
    CTFontRef f = CTFontCreateWithName(name, (CGFloat)px, NULL);
    int found = 0;
    if (f) {
        CFStringRef fam = CTFontCopyFamilyName(f), full = CTFontCopyFullName(f);
        const CFIndex n = CFStringGetLength(name);
        const CFRange head = CFRangeMake(0, n);
        found = (fam && CFStringGetLength(fam) >= n && CFStringCompareWithOptions(fam, name, head, kCFCompareCaseInsensitive) == 0) ||
                (full && CFStringGetLength(full) >= n && CFStringCompareWithOptions(full, name, head, kCFCompareCaseInsensitive) == 0) ||
                (fam && CFStringGetLength(name) >= CFStringGetLength(fam) &&
                 CFStringCompareWithOptions(name, fam, CFRangeMake(0, CFStringGetLength(fam)), kCFCompareCaseInsensitive) == 0);
        if (fam) CFRelease(fam);
        if (full) CFRelease(full);
    }
    CFRelease(name);
    if (!found) { if (f) CFRelease(f); return NULL; }
    if (weight >= FW_BOLD && !(CTFontGetSymbolicTraits(f) & kCTFontBoldTrait)) {
        CTFontRef b = CTFontCreateCopyWithSymbolicTraits(f, 0.0, NULL, kCTFontBoldTrait, kCTFontBoldTrait);
        if (b) { CFRelease(f); f = b; }
    }
    return f;
}

static int gdi_is_segoe_ui(const wchar_t* face)
{
    return !face || !face[0] || !wcscasecmp(face, L"Segoe UI") || !wcsncasecmp(face, L"Segoe UI ", 9);
}

HFONT CreateFontW(int height, int width, int escapement, int orientation, int weight, DWORD italic, DWORD underline,
                  DWORD strike, DWORD charset, DWORD out_precision, DWORD clip_precision, DWORD quality,
                  DWORD pitch_and_family, const wchar_t* face)
{
    (void)width; (void)escapement; (void)orientation; (void)italic; (void)underline; (void)strike; (void)charset;
    (void)out_precision; (void)clip_precision; (void)quality; (void)pitch_and_family;
    double px = height < 0 ? -height : height ? height : 12;
    CTFontRef f = gdi_is_segoe_ui(face) ? NULL : gdi_named_font(face, px, weight);
    if (!f) f = gdi_system_font(px, weight);
    if (!f) return NULL;
    if (height > 0) {
        const double cell = CTFontGetAscent(f) + CTFontGetDescent(f);
        if (cell > 0.0) {
            const double em = px * px / cell;
            CTFontRef g = CTFontCreateCopyWithAttributes(f, (CGFloat)em, NULL, NULL);
            if (g) { CFRelease(f); f = g; px = em; }
        }
    }
    ld_gdi_obj* o = (ld_gdi_obj*)calloc(1, sizeof *o);
    if (!o) { CFRelease(f); return NULL; }
    o->magic = LD_GDI_MAGIC;
    o->kind = LD_GDI_FONT;
    o->font = f;
    o->em = (LONG)(px + 0.5);
    CFStringRef fam = CTFontCopyFamilyName(f);
    gdi_wcs_from_cf(fam, o->face, sizeof o->face / sizeof o->face[0]);
    if (fam) CFRelease(fam);
    return (HFONT)o;
}

/** The objects a new DC starts with: a 1x1 bitmap and the system font at 12 px, never deleted. */
static ld_gdi_obj* gdi_stock(int kind)
{
    static ld_gdi_obj bmp = { LD_GDI_MAGIC, LD_GDI_BITMAP, 1, NULL, 1, 1, NULL, 0, { 0 } };
    static ld_gdi_obj* font;
    static uint32_t pixel;
    if (kind == LD_GDI_BITMAP) { bmp.bits = &pixel; return &bmp; }
    if (!font) {
        ld_gdi_obj* f = (ld_gdi_obj*)CreateFontW(-12, 0, 0, 0, FW_NORMAL, 0, 0, 0, 0, 0, 0, 0, 0, L"Segoe UI");
        if (f) f->stock = 1;
        if (!__sync_bool_compare_and_swap(&font, NULL, f) && f) { CFRelease(f->font); free(f); }
    }
    return font;
}

HDC CreateCompatibleDC(HDC dc)
{
    (void)dc;
    ld_gdi_dc* d = (ld_gdi_dc*)calloc(1, sizeof *d);
    if (!d) return NULL;
    d->magic = LD_GDI_MAGIC;
    d->kind = LD_GDI_DC;
    d->bitmap = gdi_stock(LD_GDI_BITMAP);
    d->font = gdi_stock(LD_GDI_FONT);
    d->bk_mode = OPAQUE;
    return (HDC)d;
}

BOOL DeleteDC(HDC h)
{
    ld_gdi_dc* d = gdi_dc(h);
    if (!d) return FALSE;
    if (d->ctx) CGContextRelease(d->ctx);
    d->magic = 0;
    free(d);
    return TRUE;
}

HDC GetDC(HWND w) { (void)w; return CreateCompatibleDC(NULL); }
int ReleaseDC(HWND w, HDC dc) { (void)w; return DeleteDC(dc); }
int GetDeviceCaps(HDC dc, int index) { (void)dc; return index == 88 || index == 90 ? 96 : 0; }

HBITMAP CreateDIBSection(HDC dc, const BITMAPINFO* bi, UINT usage, void** bits, HANDLE section, DWORD offset)
{
    (void)dc; (void)usage; (void)section; (void)offset;
    if (bits) *bits = NULL;
    if (!bi || bi->bmiHeader.biBitCount != 32 || bi->bmiHeader.biCompression != BI_RGB) return NULL;
    const int w = (int)bi->bmiHeader.biWidth, h = bi->bmiHeader.biHeight < 0 ? -(int)bi->bmiHeader.biHeight : (int)bi->bmiHeader.biHeight;
    if (w <= 0 || h <= 0 || bi->bmiHeader.biHeight > 0) return NULL;
    ld_gdi_obj* o = (ld_gdi_obj*)calloc(1, sizeof *o);
    if (!o) return NULL;
    o->bits = calloc((size_t)w * (size_t)h, 4u);
    if (!o->bits) { free(o); return NULL; }
    o->magic = LD_GDI_MAGIC;
    o->kind = LD_GDI_BITMAP;
    o->w = w; o->h = h;
    if (bits) *bits = o->bits;
    return (HBITMAP)o;
}

/** The DC's drawing context over its bitmap, made when a bitmap is selected; NULL for the stock 1x1 one. */
static void gdi_bind(ld_gdi_dc* d)
{
    if (d->ctx) { CGContextRelease(d->ctx); d->ctx = NULL; }
    if (d->bitmap->stock) return;
    CGColorSpaceRef cs = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    d->ctx = CGBitmapContextCreate(d->bitmap->bits, (size_t)d->bitmap->w, (size_t)d->bitmap->h, 8, (size_t)d->bitmap->w * 4u, cs,
                                   (CGBitmapInfo)kCGImageAlphaNoneSkipFirst | kCGBitmapByteOrder32Little);
    CGColorSpaceRelease(cs);
    if (!d->ctx) return;
    CGContextSetShouldAntialias(d->ctx, true);
    CGContextSetAllowsFontSmoothing(d->ctx, false);
    CGContextSetShouldSmoothFonts(d->ctx, false);
    CGContextSetAllowsFontSubpixelPositioning(d->ctx, true);
    CGContextSetShouldSubpixelPositionFonts(d->ctx, true);
}

HGDIOBJ SelectObject(HDC h, HGDIOBJ obj)
{
    ld_gdi_dc* d = gdi_dc(h);
    ld_gdi_obj* o = (ld_gdi_obj*)obj;
    if (!d || !o || o->magic != LD_GDI_MAGIC) return NULL;
    if (o->kind == LD_GDI_BITMAP) {
        ld_gdi_obj* old = d->bitmap;
        if (old != o) { d->bitmap = o; gdi_bind(d); }
        return old;
    }
    if (o->kind == LD_GDI_FONT) {
        ld_gdi_obj* old = d->font;
        d->font = o;
        return old;
    }
    return NULL;
}

BOOL DeleteObject(HGDIOBJ obj)
{
    ld_gdi_obj* o = (ld_gdi_obj*)obj;
    if (!o || o->magic != LD_GDI_MAGIC || o->kind == LD_GDI_DC) return FALSE;
    if (o->stock) return TRUE;
    if (o->kind == LD_GDI_FONT && o->font) CFRelease(o->font);
    if (o->kind == LD_GDI_BITMAP) free(o->bits);
    o->magic = 0;
    free(o);
    return TRUE;
}

BOOL GdiFlush(void) { return TRUE; }

int SetBkMode(HDC h, int mode)
{
    ld_gdi_dc* d = gdi_dc(h);
    if (!d) return 0;
    const int old = d->bk_mode;
    d->bk_mode = mode;
    return old;
}

COLORREF SetTextColor(HDC h, COLORREF color)
{
    ld_gdi_dc* d = gdi_dc(h);
    if (!d) return (COLORREF)0xFFFFFFFFu;
    const COLORREF old = d->color;
    d->color = color;
    return old;
}

/** A CoreText line for s in the DC's font, its colour taken from the context. */
static CTLineRef gdi_line(ld_gdi_dc* d, const wchar_t* s, int n)
{
    CFStringRef str = gdi_cfstring(s, n);
    if (!str) return NULL;
    const void* k[] = { kCTFontAttributeName, kCTForegroundColorFromContextAttributeName };
    const void* v[] = { d->font->font, kCFBooleanTrue };
    CFDictionaryRef attrs = CFDictionaryCreate(NULL, k, v, 2, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    CFAttributedStringRef as = CFAttributedStringCreate(NULL, str, attrs);
    CTLineRef line = as ? CTLineCreateWithAttributedString(as) : NULL;
    if (as) CFRelease(as);
    CFRelease(attrs);
    CFRelease(str);
    return line;
}

static LONG gdi_ascent(const ld_gdi_obj* f) { return (LONG)ceil(CTFontGetAscent(f->font)); }
static LONG gdi_descent(const ld_gdi_obj* f) { return (LONG)ceil(CTFontGetDescent(f->font)); }

/** The UTF-16 offset of character i of s (wchar_t holds whole code points here). */
static CFIndex gdi_u16_index(const wchar_t* s, int i)
{
    CFIndex k = 0;
    for (int j = 0; j < i; j++) k += (uint32_t)s[j] > 0xFFFFu ? 2 : 1;
    return k;
}

BOOL GetTextExtentExPointW(HDC h, const wchar_t* s, int n, int max_extent, int* fit, int* dx, SIZE* size)
{
    ld_gdi_dc* d = gdi_dc(h);
    if (!d || !s || n < 0) return FALSE;
    const LONG cy = gdi_ascent(d->font) + gdi_descent(d->font);
    if (n == 0) {
        if (fit) *fit = 0;
        if (size) { size->cx = 0; size->cy = cy; }
        return TRUE;
    }
    CTLineRef line = gdi_line(d, s, n);
    if (!line) return FALSE;
    const double width = CTLineGetTypographicBounds(line, NULL, NULL, NULL);
    if (fit || dx) {
        int k = 0;
        for (int i = 1; i <= n; i++) {
            const double x = CTLineGetOffsetForStringIndex(line, gdi_u16_index(s, i), NULL);
            if (dx) dx[i - 1] = (int)ceil(x);
            if (max_extent >= 0 && x <= (double)max_extent + 0.01) k = i;
        }
        if (fit) *fit = max_extent < 0 ? n : k;
    }
    CFRelease(line);
    if (size) { size->cx = (LONG)ceil(width); size->cy = cy; }
    return TRUE;
}

BOOL GetTextExtentPoint32W(HDC h, const wchar_t* s, int n, SIZE* size)
{
    return GetTextExtentExPointW(h, s, n, -1, NULL, NULL, size);
}

BOOL TextOutW(HDC h, int x, int y, const wchar_t* s, int n)
{
    ld_gdi_dc* d = gdi_dc(h);
    if (!d || !s || n < 0) return FALSE;
    if (!d->ctx || n == 0) return TRUE;
    CTLineRef line = gdi_line(d, s, n);
    if (!line) return FALSE;
    const CGFloat r = (CGFloat)(d->color & 0xFFu) / 255.0f, g = (CGFloat)((d->color >> 8) & 0xFFu) / 255.0f,
                  b = (CGFloat)((d->color >> 16) & 0xFFu) / 255.0f;
    if (d->bk_mode == OPAQUE) {
        SIZE sz;
        GetTextExtentPoint32W(h, s, n, &sz);
        CGContextSetRGBFillColor(d->ctx, 1.0, 1.0, 1.0, 1.0);
        CGContextFillRect(d->ctx, CGRectMake(x, d->bitmap->h - y - sz.cy, sz.cx, sz.cy));
    }
    CGContextSetRGBFillColor(d->ctx, r, g, b, 1.0);
    CGContextSetTextMatrix(d->ctx, CGAffineTransformIdentity);
    CGContextSetTextPosition(d->ctx, (CGFloat)x, (CGFloat)(d->bitmap->h - y) - (CGFloat)CTFontGetAscent(d->font->font));
    CTLineDraw(line, d->ctx);
    CGContextFlush(d->ctx);
    CFRelease(line);
    return TRUE;
}

BOOL GetTextMetricsW(HDC h, TEXTMETRICW* tm)
{
    ld_gdi_dc* d = gdi_dc(h);
    if (!d || !tm) return FALSE;
    memset(tm, 0, sizeof *tm);
    const ld_gdi_obj* f = d->font;
    tm->tmAscent = gdi_ascent(f);
    tm->tmDescent = gdi_descent(f);
    tm->tmHeight = tm->tmAscent + tm->tmDescent;
    tm->tmInternalLeading = tm->tmHeight > f->em ? tm->tmHeight - f->em : 0;
    tm->tmExternalLeading = (LONG)ceil(CTFontGetLeading(f->font));
    SIZE sz;
    tm->tmAveCharWidth = GetTextExtentPoint32W(h, L"x", 1, &sz) ? sz.cx : f->em / 2;
    tm->tmMaxCharWidth = (LONG)ceil(CTFontGetBoundingBox(f->font).size.width);
    tm->tmWeight = (CTFontGetSymbolicTraits(f->font) & kCTFontBoldTrait) ? FW_BOLD : FW_NORMAL;
    tm->tmDigitizedAspectX = tm->tmDigitizedAspectY = 96;
    tm->tmFirstChar = 0x20; tm->tmLastChar = 0xFFFD; tm->tmDefaultChar = 0x20; tm->tmBreakChar = 0x20;
    tm->tmPitchAndFamily = 0x06;
    tm->tmCharSet = DEFAULT_CHARSET;
    return TRUE;
}

int GetTextFaceW(HDC h, int n, wchar_t* face)
{
    ld_gdi_dc* d = gdi_dc(h);
    if (!d) return 0;
    const int len = (int)wcslen(d->font->face);
    if (!face) return len + 1;
    if (n <= 0) return 0;
    const int k = len < n - 1 ? len : n - 1;
    memcpy(face, d->font->face, (size_t)k * sizeof(wchar_t));
    face[k] = 0;
    return k;
}

DWORD GetGlyphIndicesW(HDC h, const wchar_t* s, int n, WORD* glyphs, DWORD flags)
{
    ld_gdi_dc* d = gdi_dc(h);
    if (!d || !s || n < 0 || !glyphs) return (DWORD)-1;
    for (int i = 0; i < n; i++) {
        UniChar u[2];
        CGGlyph g[2] = { 0, 0 };
        const uint32_t c = (uint32_t)s[i];
        CFIndex len = 1;
        if (c > 0xFFFFu) { u[0] = (UniChar)(0xD800u + ((c - 0x10000u) >> 10)); u[1] = (UniChar)(0xDC00u + ((c - 0x10000u) & 0x3FFu)); len = 2; }
        else u[0] = (UniChar)c;
        const bool ok = CTFontGetGlyphsForCharacters(d->font->font, u, g, len);
        glyphs[i] = ok && g[0] ? (WORD)g[0] : (flags & GGI_MARK_NONEXISTING_GLYPHS) ? (WORD)0xFFFF : 0;
    }
    return (DWORD)n;
}

int AddFontResourceExW(const wchar_t* path, DWORD flags, void* reserved)
{
    (void)flags; (void)reserved;
    char u8[PATH_MAX];
    if (!path || WideCharToMultiByte(CP_UTF8, 0, path, -1, u8, sizeof u8, NULL, NULL) <= 0) return 0;
    CFURLRef url = CFURLCreateFromFileSystemRepresentation(NULL, (const UInt8*)u8, (CFIndex)strlen(u8), false);
    if (!url) return 0;
    const bool ok = CTFontManagerRegisterFontsForURL(url, kCTFontManagerScopeProcess, NULL);
    CFRelease(url);
    return ok ? 1 : 0;
}

int ld_apple_image_bgra(const char* path_utf8, int side, unsigned char* out)
{
    if (!path_utf8 || !path_utf8[0] || side <= 0 || !out) return 0;
    const char* p = ld_apple_path(path_utf8);
    CFURLRef url = CFURLCreateFromFileSystemRepresentation(NULL, (const UInt8*)p, (CFIndex)strlen(p), false);
    if (!url) return 0;
    CGImageSourceRef src = CGImageSourceCreateWithURL(url, NULL);
    CFRelease(url);
    if (!src) return 0;
    CGImageRef img = CGImageSourceCreateImageAtIndex(src, 0, NULL);
    CFRelease(src);
    if (!img) return 0;
    CGColorSpaceRef cs = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    CGContextRef ctx = CGBitmapContextCreate(out, (size_t)side, (size_t)side, 8, (size_t)side * 4u, cs,
                                             (CGBitmapInfo)kCGImageAlphaPremultipliedFirst | kCGBitmapByteOrder32Little);
    CGColorSpaceRelease(cs);
    if (!ctx) { CGImageRelease(img); return 0; }
    memset(out, 0, (size_t)side * (size_t)side * 4u);
    CGContextSetInterpolationQuality(ctx, kCGInterpolationHigh);
    CGContextDrawImage(ctx, CGRectMake(0, 0, side, side), img);
    CGContextRelease(ctx);
    CGImageRelease(img);
    for (size_t i = 0, n = (size_t)side * (size_t)side; i < n; i++) {
        unsigned char* px = out + i * 4u;
        const unsigned a = px[3];
        if (a && a < 255u)
            for (int c = 0; c < 3; c++) { const unsigned v = (px[c] * 255u + a / 2u) / a; px[c] = (unsigned char)(v > 255u ? 255u : v); }
    }
    return 1;
}

const char* ld_apple_path(const char* path)
{
    static _Thread_local char ring[8][PATH_MAX];
    static _Thread_local unsigned next;
    if (!path || !strchr(path, '\\')) return path;
    char* o = ring[next++ & 7u];
    size_t i = 0;
    for (; path[i] && i < PATH_MAX - 1; i++) o[i] = path[i] == '\\' ? '/' : path[i];
    o[i] = 0;
    return o;
}

FILE* ld_apple_wfopen(const wchar_t* path, const wchar_t* mode)
{
    char p[PATH_MAX], m[16];
    if (!path || !mode || WideCharToMultiByte(CP_UTF8, 0, path, -1, p, sizeof p, NULL, NULL) <= 0 ||
        WideCharToMultiByte(CP_UTF8, 0, mode, -1, m, sizeof m, NULL, NULL) <= 0)
        return NULL;
    return (fopen)(ld_apple_path(p), m);
}

#endif
