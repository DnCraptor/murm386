/*
 * pe_w32.h - the functions of KERNEL32, USER32, GDI32 and WINSPOOL that
 * are not in pe_sigs.h: their list (module, dwords of arguments, name) and
 * who has them: pe_nls.c (code pages, locales, Unicode strings), pe_w32.c
 * (the rest, and the Unicode functions made of the ANSI ones).
 *
 * Copyright (c) 2026 murm386 contributors. MIT License.
 */
#ifndef WINN_PE_W32_H
#define WINN_PE_W32_H

#include "pe_int.h"

#define PE_W32_NLS(X) \
    X(KERNEL32, 6, CompareStringW) X(KERNEL32, 5, FoldStringA) X(KERNEL32, 5, FoldStringW) \
    X(KERNEL32, 5, GetStringTypeExW) X(KERNEL32, 2, IsDBCSLeadByteEx) \
    X(KERNEL32, 1, lstrlenW) X(KERNEL32, 2, lstrcpyW) X(KERNEL32, 3, lstrcpynW) \
    X(KERNEL32, 2, lstrcatW) X(KERNEL32, 2, lstrcmpW) X(KERNEL32, 2, lstrcmpiW) \
    X(KERNEL32, 2, IsBadStringPtrW) \
    X(KERNEL32, 2, EnumSystemCodePagesA) X(KERNEL32, 2, EnumSystemCodePagesW) \
    X(KERNEL32, 2, EnumSystemLocalesA) X(KERNEL32, 2, EnumSystemLocalesW) \
    X(KERNEL32, 4, EnumCalendarInfoA) X(KERNEL32, 3, EnumDateFormatsA) \
    X(KERNEL32, 3, EnumTimeFormatsA) \
    X(KERNEL32, 6, GetNumberFormatA) X(KERNEL32, 6, GetCurrencyFormatA) \
    X(KERNEL32, 3, SetLocaleInfoA) X(KERNEL32, 1, SetThreadLocale) X(KERNEL32, 2, ConvertDefaultLocale) \
    X(KERNEL32, 7, FormatMessageW) \
    X(USER32, 1, CharUpperW) X(USER32, 1, CharLowerW) X(USER32, 2, CharUpperBuffW) \
    X(USER32, 2, CharLowerBuffW) X(USER32, 1, CharNextW) X(USER32, 2, CharPrevW) \
    X(USER32, 1, IsCharAlphaW) X(USER32, 1, IsCharAlphaNumericW) X(USER32, 1, IsCharUpperW) \
    X(USER32, 1, IsCharLowerW) X(USER32, 3, CharNextExA) X(USER32, 4, CharPrevExA)

#define PE_W32_KERNEL(X) \
    X(KERNEL32, 3, RtlMoveMemory) X(KERNEL32, 3, RtlFillMemory) X(KERNEL32, 2, RtlZeroMemory) \
    X(KERNEL32, 6, CreateFileMappingA) X(KERNEL32, 3, OpenFileMappingA) \
    X(KERNEL32, 5, MapViewOfFile) X(KERNEL32, 6, MapViewOfFileEx) \
    X(KERNEL32, 1, UnmapViewOfFile) X(KERNEL32, 2, FlushViewOfFile) \
    X(KERNEL32, 3, OpenEventA) X(KERNEL32, 3, OpenMutexA) X(KERNEL32, 3, OpenSemaphoreA) \
    X(KERNEL32, 3, OpenProcess) X(KERNEL32, 5, ReadProcessMemory) X(KERNEL32, 5, WriteProcessMemory) \
    X(KERNEL32, 5, VirtualProtectEx) X(KERNEL32, 4, VirtualQueryEx) \
    X(KERNEL32, 2, VirtualLock) X(KERNEL32, 2, VirtualUnlock) \
    X(KERNEL32, 1, HeapLock) X(KERNEL32, 1, HeapUnlock) X(KERNEL32, 2, HeapWalk) \
    X(KERNEL32, 4, HeapSetInformation) X(KERNEL32, 2, InitializeCriticalSectionAndSpinCount) \
    X(KERNEL32, 1, TryEnterCriticalSection) X(KERNEL32, 2, SetCriticalSectionSpinCount) \
    X(KERNEL32, 2, SleepEx) X(KERNEL32, 0, SwitchToThread) X(KERNEL32, 3, WaitForSingleObjectEx) \
    X(KERNEL32, 5, WaitForMultipleObjectsEx) X(KERNEL32, 2, FreeLibraryAndExitThread) \
    X(KERNEL32, 1, ExitThread) \
    X(KERNEL32, 3, GetProcessAffinityMask) X(KERNEL32, 2, SetThreadAffinityMask) \
    X(KERNEL32, 5, GetProcessTimes) X(KERNEL32, 5, GetThreadTimes) \
    X(KERNEL32, 3, GetProcessWorkingSetSize) X(KERNEL32, 3, SetProcessWorkingSetSize) \
    X(KERNEL32, 3, FlushInstructionCache) X(KERNEL32, 1, IsProcessorFeaturePresent) \
    X(KERNEL32, 1, GetSystemPowerStatus) X(KERNEL32, 2, GetFileInformationByHandle) \
    X(KERNEL32, 2, GetCompressedFileSizeA) X(KERNEL32, 3, GetFileAttributesExA) \
    X(KERNEL32, 3, GetLongPathNameA) X(KERNEL32, 4, GetDiskFreeSpaceExA) \
    X(KERNEL32, 4, GetOverlappedResult) X(KERNEL32, 6, LockFileEx) X(KERNEL32, 5, UnlockFileEx) \
    X(KERNEL32, 4, EnumResourceNamesA) X(KERNEL32, 3, EnumResourceTypesA) \
    X(KERNEL32, 5, EnumResourceLanguagesA) \
    X(KERNEL32, 4, EnumResourceNamesW) X(KERNEL32, 3, EnumResourceTypesW) \
    X(KERNEL32, 5, EnumResourceLanguagesW) \
    X(KERNEL32, 1, SetLocalTime) X(KERNEL32, 1, SetSystemTime) \
    X(KERNEL32, 2, Beep) X(KERNEL32, 0, GetConsoleCP) X(KERNEL32, 0, GetConsoleOutputCP) \
    X(KERNEL32, 0, GetEnvironmentStringsW) X(KERNEL32, 1, FreeEnvironmentStringsW) \
    X(KERNEL32, 1, GetStartupInfoW) X(KERNEL32, 1, GetVersionExW) \
    X(KERNEL32, 2, FindFirstFileW) X(KERNEL32, 2, FindNextFileW) \
    \
    X(KERNEL32, 2, GetCommState) X(KERNEL32, 2, SetCommState) X(KERNEL32, 3, SetupComm) \
    X(KERNEL32, 2, PurgeComm) X(KERNEL32, 2, GetCommTimeouts) X(KERNEL32, 2, SetCommTimeouts) \
    X(KERNEL32, 3, ClearCommError) X(KERNEL32, 2, EscapeCommFunction) \
    X(KERNEL32, 2, GetCommModemStatus) X(KERNEL32, 2, GetCommMask) X(KERNEL32, 2, SetCommMask) \
    X(KERNEL32, 3, WaitCommEvent) X(KERNEL32, 2, BuildCommDCBA) X(KERNEL32, 1, SetCommBreak) \
    X(KERNEL32, 1, ClearCommBreak) X(KERNEL32, 2, TransmitCommChar) X(KERNEL32, 2, GetCommProperties)

#define PE_W32_USER(X) \
    X(USER32, 3, GetScrollInfo) X(USER32, 4, SetScrollInfo) \
    X(USER32, 4, GetMenuItemInfoA) X(USER32, 4, SetMenuItemInfoA) X(USER32, 4, InsertMenuItemA) \
    X(USER32, 6, TrackPopupMenuEx) \
    X(USER32, 3, EnumThreadWindows) X(USER32, 3, EnumDesktopWindows) \
    X(USER32, 2, EnumPropsA) X(USER32, 3, EnumPropsExA) \
    X(USER32, 6, SendMessageCallbackA) X(USER32, 2, ShowWindowAsync) X(USER32, 10, CreateMDIWindowA) \
    X(USER32, 1, IsWindowUnicode) X(USER32, 1, GetWindowContextHelpId) \
    X(USER32, 2, SetWindowContextHelpId) \
    X(USER32, 0, GetProcessWindowStation) X(USER32, 1, GetThreadDesktop) \
    X(USER32, 2, ActivateKeyboardLayout) X(USER32, 2, LoadKeyboardLayoutA) \
    X(USER32, 2, GetKeyboardLayoutList) X(USER32, 1, UnloadKeyboardLayout) \
    X(USER32, 6, ToAsciiEx) X(USER32, 3, MapVirtualKeyExA) X(USER32, 2, VkKeyScanExA) \
    X(USER32, 3, EnumDisplaySettingsA) X(USER32, 2, ChangeDisplaySettingsA) \
    X(USER32, 1, CreateIconIndirect) X(USER32, 10, DrawStateA) \
    X(USER32, 4, DrawCaption) \
    X(USER32, 4, LoadStringW) X(USER32, -1, wsprintfW) X(USER32, 3, wvsprintfW) \
    X(USER32, 5, MessageBoxExA)

#define PE_W32_GDI(X) \
    X(GDI32, 1, CreateDIBPatternBrush) X(GDI32, 0, GdiFlush) X(GDI32, 1, CancelDC) X(GDI32, 0, GdiGetBatchLimit) \
    X(GDI32, 1, GdiSetBatchLimit) X(GDI32, 1, GetObjectType) X(GDI32, 2, GetCurrentObject) \
    X(GDI32, 4, EnumMetaFile) X(GDI32, 4, PlayMetaFileRecord) X(GDI32, 3, GetMetaFileBitsEx) \
    X(GDI32, 2, SetMetaFileBitsEx) X(GDI32, 3, GetOutlineTextMetricsA) \
    X(GDI32, 5, EnumFontFamiliesExA) X(GDI32, 4, EnumObjects) X(GDI32, 5, ExtCreatePen) \
    X(GDI32, 3, GetRegionData) X(GDI32, 3, PolylineTo) X(GDI32, 3, PolyTextOutA) \
    X(GDI32, 1, GetGraphicsMode) X(GDI32, 2, SetGraphicsMode) X(GDI32, 2, GetWorldTransform) \
    X(GDI32, 3, GetTextCharsetInfo) X(GDI32, 3, TranslateCharsetInfo) \
    X(GDI32, 4, GetCharWidthFloatA) X(GDI32, 4, GetCharABCWidthsFloatA) \
    \
    X(GDI32, 4, GetCharWidthW) X(GDI32, 4, GetCharWidth32W) \
    X(GDI32, 4, GetCharABCWidthsW) X(GDI32, 1, CreateFontIndirectW) \
    X(GDI32, 2, GetTextMetricsW) X(GDI32, 3, GetObjectW) X(GDI32, 2, StartDocW)

#define PE_W32_SPOOL(X) \
    X(WINSPOOL, 3, OpenPrinterA) X(WINSPOOL, 1, ClosePrinter) X(WINSPOOL, 6, DocumentPropertiesA) \
    X(WINSPOOL, 5, DeviceCapabilitiesA) X(WINSPOOL, 7, EnumPrintersA) \
    X(WINSPOOL, 5, GetPrinterA) \
    X(ADVAPI32, 6, RegQueryValueExW) X(ADVAPI32, 8, RegEnumValueW) X(ADVAPI32, 6, RegSetValueExW)

enum {
#define X(module, words, name) W_##name,
    PE_W32_NLS(X)
    W_NLS_END,
    W_KERNEL = W_NLS_END - 1,
    PE_W32_KERNEL(X)
    W_KERNEL_END,
    W_USER = W_KERNEL_END - 1,
    PE_W32_USER(X)
    W_USER_END,
    W_GDI = W_USER_END - 1,
    PE_W32_GDI(X)
    W_GDI_END,
    W_SPOOL = W_GDI_END - 1,
    PE_W32_SPOOL(X)
    W_COUNT
#undef X
};

/* the result of a call: 1 done (*v), WINX86_SERVICE_EXIT the program ends */
int pe_nls(pe_args *a, unsigned fn, uint32_t *v);
/* KERNEL32's own of pe_api.c that are NLS's (PEF_GetACP ...): 0 it is none */
int pe_nls_api(pe_args *a, uint16_t service, uint32_t *v);

/* pe_nls.c: a character's Unicode, and back (a similar one, '?' if there is
 * none) */
char pe_narrow(uint16_t u);
/* a Unicode string of the program's (n characters, -1 up to its NUL) as a
 * new ANSI one (free it), NULL: none, not its memory */
char *pe_narrow_str(pe_args *a, uint32_t addr, int32_t n, uint32_t *len);
/* n ANSI characters into the program's memory as Unicode ones */
int pe_widen(pe_args *a, uint32_t addr, const char *s, uint32_t n);
/* GetLocaleInfo's values (WIN.INI's [intl]), the user's language */
int pe_locale_info(uint32_t type, char *out, size_t cap);
uint16_t pe_langid(void);
/* GetDateFormat's and GetTimeFormat's pictures */
void pe_format_time(const SYSTEMTIME_N *t, const char *pic, char *out, size_t cap);

/* ---- pe_w32.c */

/* a function of WINN's by its name: a thunk, 0 if it has none (one Win32s
 * has not either, for a program linked to it: win_pe_absent) */
#define WIN_PE_SERVICE_W32    0x5000u   /* + W_name */
#define WIN_PE_SERVICE_WIDE   0x5200u   /* + its place in the Unicode ones' table */
#define WIN_PE_SERVICE_ABSENT 0x5400u   /* + the dwords of its arguments; + 80h: -1, not 0 */
#define IS_W32_SERVICE(s) ((s) >= WIN_PE_SERVICE_W32 && (s) < WIN_PE_SERVICE_ABSENT + 0x100u)
uint32_t win_pe_w32_proc(win_pe_image *img, int module, const char *name);
uint32_t win_pe_absent(win_pe_image *img, int module, const char *name);
const char *win_pe_w32_name(uint16_t service, char *buf, size_t cap);
int win_pe_w32_api(pe_args *a, uint16_t service, uint32_t *eax);
/* the program ends: its mappings written back, its objects and ports given
 * up */
void win_pe_w32_end(win_pe_ctx *ctx);

/* KERNEL32's of pe_api.c that are objects' (PEF_CreateEventA ...): 0 it is
 * none */
int pe_objects(pe_args *a, uint16_t service, uint32_t *v);
/* a handle's object: 1 signaled (take: an auto-reset event reset, a
 * semaphore's count taken, a mutex owned), 0 not yet, -1 no handle; one
 * another program may set */
int pe_signaled(win_pe_ctx *ctx, uint32_t h, int take);
int pe_shared(win_pe_ctx *ctx, uint32_t h);
void pe_set_event(win_pe_ctx *ctx, uint32_t h);
/* a serial port (CreateFile "COM1"): its handle, -1 an error, 0 no port's
 * name; ReadFile, WriteFile on it (now: what there is, no wait): 1 (*got),
 * WINX86_SERVICE_EXIT */
uint32_t pe_comm_open(win_pe_ctx *ctx, const char *name);
int pe_comm_io(win_pe_ctx *ctx, int i, int write, int now, uint8_t *p, uint32_t n,
               uint32_t *got);

/* pe_dlls.c's function's service, -1 none; its arguments' bytes */
int win_pe_dll_service(int module, const char *name, int *args);
/* pe.c: the i-th type (level 0), name of type (1), language of type and
 * name (2) of module m's resources: 0 no more; its number, or its name in
 * text (*id then 0) */
int win_pe_resource_at(win_pe_image *img, int m, int level, const char *type, const char *name,
                       unsigned i, uint32_t *id, char *text, size_t cap);
/* a block of memory taken from the program (its allocation *raw), given to
 * it; pagefile mappings, which programs share */
int win_pe_mem_take(win_pe_image *img, uint32_t base, uint32_t *raw);
int win_pe_mem_put(win_pe_image *img, uint32_t base, uint32_t size, uint32_t raw);

/* ---- pe_api.c's */

#define PE_HANDLE(i) (0x100u + (uint32_t)(i))
#define CURRENT_PROCESS 0xffffffffu
#define CURRENT_THREAD 0xfffffffeu

enum {
    ERROR_FILE_NOT_FOUND = 2, ERROR_PATH_NOT_FOUND = 3, ERROR_TOO_MANY_OPEN_FILES = 4,
    ERROR_ACCESS_DENIED = 5, ERROR_INVALID_HANDLE = 6, ERROR_NOT_ENOUGH_MEMORY = 8,
    ERROR_NO_MORE_FILES = 18, ERROR_HANDLE_EOF = 38, ERROR_NOT_SUPPORTED = 50, ERROR_FILE_EXISTS = 80,
    ERROR_INVALID_PARAMETER = 87, ERROR_CALL_NOT_IMPLEMENTED = 120,
    ERROR_INSUFFICIENT_BUFFER = 122, ERROR_MOD_NOT_FOUND = 126, ERROR_PROC_NOT_FOUND = 127,
    ERROR_ALREADY_EXISTS = 183, ERROR_ENVVAR_NOT_FOUND = 203, ERROR_MORE_DATA = 234,
    ERROR_NO_MORE_ITEMS = 259, ERROR_INVALID_ADDRESS = 487, ERROR_INVALID_FLAGS = 1004
};

int pe_new_handle(win_pe_ctx *ctx, uint8_t kind, int32_t fd, uint32_t value);
int pe_handle_index(win_pe_ctx *ctx, uint32_t h, uint8_t kind);
int pe_module_index(win_pe_ctx *ctx, uint32_t h);
/* 100 ns since 1601 */
uint64_t pe_ft_of_dos(uint16_t date, uint16_t time);

/* pe_user.c's */
void pe_textmetric(const TEXTMETRIC *t, uint8_t *g);
uint32_t pe_format(pe_args *a, char *out, uint32_t cap, const char *fmt, uint32_t list, int wide);
extern int pe_track_pos;            /* the last SB_THUMBTRACK's position */

#endif
