/* PDH (performance counters) has no Apple equivalent: every query fails to
 * open, and the performance overlay shows no GPU figure. */
#ifndef PS3_LD_APPLE_PDH_H
#define PS3_LD_APPLE_PDH_H
typedef void* PDH_HQUERY;
typedef void* PDH_HCOUNTER;
typedef LONG  PDH_STATUS;
#define PDH_FMT_DOUBLE 0x00000200u
#define PDH_NO_DATA    ((PDH_STATUS)0x800007D5)
typedef struct {
    DWORD CStatus;
    union { LONG longValue; double doubleValue; LONGLONG largeValue; const wchar_t* WideStringValue; };
} PDH_FMT_COUNTERVALUE;
typedef struct { wchar_t* szName; PDH_FMT_COUNTERVALUE FmtValue; } PDH_FMT_COUNTERVALUE_ITEM_W;
static inline PDH_STATUS PdhOpenQueryW(const wchar_t* src, DWORD_PTR user, PDH_HQUERY* q)
{ (void)src; (void)user; if (q) *q = NULL; return PDH_NO_DATA; }
static inline PDH_STATUS PdhAddEnglishCounterW(PDH_HQUERY q, const wchar_t* path, DWORD_PTR user, PDH_HCOUNTER* c)
{ (void)q; (void)path; (void)user; if (c) *c = NULL; return PDH_NO_DATA; }
static inline PDH_STATUS PdhCollectQueryData(PDH_HQUERY q) { (void)q; return PDH_NO_DATA; }
static inline PDH_STATUS PdhCloseQuery(PDH_HQUERY q) { (void)q; return 0; }
static inline PDH_STATUS PdhGetFormattedCounterArrayW(PDH_HCOUNTER c, DWORD fmt, DWORD* size, DWORD* count,
                                                      PDH_FMT_COUNTERVALUE_ITEM_W* items)
{ (void)c; (void)fmt; (void)items; if (size) *size = 0; if (count) *count = 0; return PDH_NO_DATA; }
#endif
