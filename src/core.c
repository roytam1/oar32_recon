/*
 * oar32 archive engine, Common Archivers Library API, GUI glue and CLI core.
 * C89 port of orig/src/oar.abp.
 */
#include <windows.h>
#include <commctrl.h>
#include <imagehlp.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include "oar.h"
#include "oar_internal.h"

#ifndef MAX_PATH
#define MAX_PATH 260
#endif

#define PROGRESS_BAR1 1000
#define STATIC1       1001
#define STATIC2       1002
#define COMMAND_BUTTON1 1003
#define EDIT_BOX1     1004
#define GROUP_BOX1    1005

LONG g_oar_is_running = 0;
DWORD g_oar_dw_arc_extract = 0;
HWND g_oar_h_arc_extract = 0;
HWND g_oar_h_arc_extract_ex = 0;
LPARCHIVERPROC g_oar_arc_proc = NULL;
DWORD g_oar_extract_size = 0;
EXTRACTINGINFOEX64 g_oar_extract_info;
HMODULE g_oar_h_dll = NULL;
WORD g_oar_language = 0x0411;
int g_oar_headless = 0;
static int g_oar_cli_mode = 0;
static const char *g_oar_rename_name = NULL;

static HANDLE g_oar_main_thread = NULL;
static HANDLE g_oar_sub_thread = NULL;
static LONG g_oar_thread_priority = THREAD_PRIORITY_NORMAL;
static HFONT g_oar_font_progress = NULL;
static HBRUSH g_oar_3dface_brush = NULL;
static HWND g_oar_progress = NULL;
static DWORD g_oar_dlg_flag = 0;
static char g_oar_named_ret[512];
static ULONG_PTR g_oar_thread_param[6];
static WORD g_oar_version[5] = { 0, 6, 0, 0, 0 };

/* ------------------------------------------------------------------ */
/* String / memory utilities                                          */
/* ------------------------------------------------------------------ */

static void copy_fixed(char *dst, size_t cap, const char *src)
{
    size_t n;
    if (cap == 0) return;
    if (!src) {
        dst[0] = '\0';
        return;
    }
    n = strlen(src);
    if (n >= cap) n = cap - 1;
    memcpy(dst, src, n);
    dst[n] = '\0';
}

static char *xstrdup(const char *s)
{
    size_t n;
    char *p;
    if (!s) s = "";
    n = strlen(s) + 1;
    p = (char *)malloc(n);
    if (p) memcpy(p, s, n);
    return p;
}

static char *xstrndup(const char *s, size_t n)
{
    char *p;
    if (!s) s = "";
    p = (char *)malloc(n + 1);
    if (p) {
        memcpy(p, s, n);
        p[n] = '\0';
    }
    return p;
}

static int ci_charlower(int c)
{
    if (c >= 'A' && c <= 'Z') return c + 32;
    return c;
}

static int ci_strcmp(const char *a, const char *b)
{
    while (*a || *b) {
        int ca;
        int cb;
        ca = ci_charlower((unsigned char)*a);
        cb = ci_charlower((unsigned char)*b);
        if (ca != cb) return ca - cb;
        a++;
        b++;
    }
    return 0;
}

static int ci_strncmp(const char *a, const char *b, int n)
{
    int i;
    for (i = 0; i < n; i++) {
        int ca;
        int cb;
        ca = ci_charlower((unsigned char)a[i]);
        cb = ci_charlower((unsigned char)b[i]);
        if (ca != cb) return ca - cb;
        if (ca == 0) return 0;
    }
    return 0;
}

static int upper2byte(unsigned char c)
{
    return ((c & 0x80) == 0x80) &&
           ((c & 0x40) == ((c & 0x20) << 1));
}

int oar_end_yen(const char *s)
{
    int len;
    const char *end;
    const char *prev;
    len = (int)strlen(s);
    if (len == 0) return 0;
    if (s[len - 1] != '\\') return 0;
    end = s + len;
    prev = CharPrevA(s, end);
    return (end - prev == 1) ? 1 : 0;
}

int oar_instr2(int start, const char *buf1, const char *buf2)
{
    int len1;
    int len2;
    int i;
    int j;
    int jj;
    int pos;

    len1 = (int)strlen(buf1);
    len2 = (int)strlen(buf2);
    if (len2 == 0) return start;
    start--;
    if (start < 0) return 0;
    for (i = start; i <= len1 - len2; i++) {
        j = 0;
        while (j < len2 && buf1[i + j] == buf2[j]) j++;
        if (j == len2) {
            pos = i + 1;
            if (upper2byte((unsigned char)buf2[0]) || pos == 1) {
                return pos;
            }
            jj = i - 1;
            while (jj >= 0) {
                if (!upper2byte((unsigned char)buf1[jj])) break;
                jj--;
            }
            if ((i - jj) & 1) {
                return pos;
            }
        }
    }
    return 0;
}

int oar_instrrev(const char *buf1, const char *buf2)
{
    int len1;
    int len2;
    const char *start;
    const char *ptr;

    len1 = (int)strlen(buf1);
    len2 = (int)strlen(buf2);
    if (len2 == 0) return 0;
    if (len1 < len2) return 0;
    start = buf1;
    ptr = buf1 + (len1 - len2 + 1);
    for (;;) {
        ptr = CharPrevA(start, ptr);
        if (memcmp(ptr, buf2, (size_t)len2) == 0) {
            return (int)(ptr - start) + 1;
        } else if (ptr == start) {
            return 0;
        }
    }
}

int oar_str_match(const char *ptn, const char *str)
{
    int n;
    unsigned char p0;
    p0 = (unsigned char)ptn[0];
    if (p0 == 0) {
        return (str[0] == 0) ? 1 : 0;
    }
    if (p0 == '*') {
        if (oar_str_match(CharNextA(ptn), str)) return 1;
        if (str[0]) {
            return oar_str_match(ptn, CharNextA(str));
        }
        return 0;
    }
    if (p0 == '?') {
        return (str[0] != 0) &&
               oar_str_match(CharNextA(ptn), CharNextA(str));
    }
    n = IsDBCSLeadByte(p0) ? 2 : 1;
    if (ci_strncmp(ptn, str, n) == 0) {
        return oar_str_match(CharNextA(ptn), CharNextA(str));
    }
    return 0;
}

void oar_attr_to_string(DWORD attr, char *out5)
{
    out5[0] = (attr & FILE_ATTRIBUTE_ARCHIVE) ? 'a' : '-';
    out5[1] = (attr & FILE_ATTRIBUTE_SYSTEM) ? 's' : '-';
    out5[2] = (attr & FILE_ATTRIBUTE_HIDDEN) ? 'h' : '-';
    out5[3] = (attr & FILE_ATTRIBUTE_READONLY) ? 'o' : 'w';
    out5[4] = '\0';
}

static void append_out(char *buf, DWORD bufsize, DWORD *pos, const char *s)
{
    size_t len;
    len = strlen(s);
    if (*pos < bufsize) {
        if (*pos + (DWORD)len >= bufsize) {
            DWORD avail;
            avail = bufsize - *pos - 1;
            if (buf && avail > 0) {
                memcpy(buf + *pos, s, avail);
                buf[*pos + avail] = '\0';
            }
        } else if (buf) {
            memcpy(buf + *pos, s, len);
            buf[*pos + (DWORD)len] = '\0';
        }
    }
    *pos += (DWORD)len;
}

/* ------------------------------------------------------------------ */
/* Filesystem and PE helpers                                          */
/* ------------------------------------------------------------------ */

static HANDLE open_read_seq_share(const char *path, DWORD share)
{
    return CreateFileA(path, GENERIC_READ, share, NULL,
                       OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, NULL);
}

static void read_exact_or_short(HANDLE h, void *buf, DWORD n, DWORD *got)
{
    DWORD r;
    r = 0;
    if (!ReadFile(h, buf, n, &r, NULL)) r = 0;
    if (got) *got = r;
}

static void write_bytes(HANDLE h, const void *buf, DWORD n, DWORD *w)
{
    DWORD r;
    r = 0;
    if (!WriteFile(h, buf, n, &r, NULL)) r = 0;
    if (w) *w = r;
}

int oar_get_exe_size2(HANDLE hFile)
{
    WORD ti;
    WORD base;
    BYTE tb;
    DWORD i;
    DWORD j;
    DWORD dummy;

    ti = 0;
    base = 0;
    tb = 0;
    i = 0;
    j = 0;
    dummy = 0;
    oar_set_file_pointer64(hFile, 0, FILE_BEGIN);
    read_exact_or_short(hFile, &ti, sizeof(WORD), &dummy);
    if (ti != 0x5A4D) return 0;
    oar_set_file_pointer64(hFile, 0x3C, FILE_BEGIN);
    read_exact_or_short(hFile, &ti, sizeof(WORD), &dummy);
    base = ti;
    oar_set_file_pointer64(hFile, (LONGLONG)base, FILE_BEGIN);
    read_exact_or_short(hFile, &ti, sizeof(WORD), &dummy);
    if (ti != 0x4550) return 0;
    oar_set_file_pointer64(hFile, (LONGLONG)base + 6, FILE_BEGIN);
    read_exact_or_short(hFile, &tb, sizeof(BYTE), &dummy);
    oar_set_file_pointer64(hFile,
        (LONGLONG)base + ((LONGLONG)tb - 1) * 40 + 0xF8 + 16, FILE_BEGIN);
    read_exact_or_short(hFile, &i, sizeof(DWORD), &dummy);
    read_exact_or_short(hFile, &j, sizeof(DWORD), &dummy);
    return (int)(i + j);
}

int oar_get_exe_size(const char *filename)
{
    HANDLE h;
    int r;
    h = open_read_seq_share(filename, FILE_SHARE_READ);
    if (h == INVALID_HANDLE_VALUE) return 0;
    r = oar_get_exe_size2(h);
    CloseHandle(h);
    return r;
}

int oar_is_enable_filename(const char *filename)
{
    char work[1024];
    char tempdir[MAX_PATH + 2];
    char full[1400];
    char comp[1100];
    int ret;
    int pos;
    int len;
    int clen;
    DWORD n;
    HANDLE h;

    copy_fixed(work, sizeof(work), filename);
    if (oar_instr2(1, work, ":\\") != 0) {
        len = (int)strlen(work);
        if (len > 3) {
            memmove(work, work + 3, (size_t)(len - 3 + 1));
        } else {
            work[0] = '\0';
        }
    }
    n = GetTempPathA(MAX_PATH, tempdir);
    if (n == 0 || n >= MAX_PATH) tempdir[0] = '\0';
    if (!oar_end_yen(tempdir)) {
        strcat(tempdir, "\\");
    }
    ret = 1;
    len = (int)strlen(work);
    for (;;) {
        pos = oar_instr2(ret, work, "\\");
        if (pos != 0) {
            clen = pos - ret;
            if (clen < 0) clen = 0;
            if (clen > (int)sizeof(comp) - 1) clen = (int)sizeof(comp) - 1;
            memcpy(comp, work + (ret - 1), (size_t)clen);
            comp[clen] = '\0';
            strcpy(full, tempdir);
            strcat(full, comp);
            h = CreateFileA(full, GENERIC_READ, FILE_SHARE_READ, NULL,
                            CREATE_NEW, FILE_FLAG_DELETE_ON_CLOSE, NULL);
            if (h == INVALID_HANDLE_VALUE && GetLastError() == 123) {
                return 0;
            }
            if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
            ret = pos + 1;
        } else if (ret - 1 < len && work[ret - 1] != '\0') {
            clen = len - (ret - 1);
            if (clen < 0) clen = 0;
            if (clen > (int)sizeof(comp) - 1) clen = (int)sizeof(comp) - 1;
            memcpy(comp, work + (ret - 1), (size_t)clen);
            comp[clen] = '\0';
            strcpy(full, tempdir);
            strcat(full, comp);
            h = CreateFileA(full, GENERIC_READ, FILE_SHARE_READ, NULL,
                            CREATE_NEW, FILE_FLAG_DELETE_ON_CLOSE, NULL);
            if (h == INVALID_HANDLE_VALUE && GetLastError() == 123) {
                return 0;
            }
            if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
            break;
        } else {
            break;
        }
    }
    return 1;
}

int oar_check_archive2(const char *filename, int imode)
{
    HANDLE hFile;
    int ret;
    DWORD i;
    DWORD dw_exe_size;
    BYTE fname_len;
    char fname[260];
    DWORD dummy;
    DWORD comp_size;
    ULONGLONG fsize;
    ULONGLONG cur;

    if (imode != OAR_CHECKARCHIVE_RAPID &&
        imode != OAR_CHECKARCHIVE_BASIC) {
        return -2;
    }
    hFile = open_read_seq_share(filename, FILE_SHARE_READ);
    if (hFile == INVALID_HANDLE_VALUE) return -2;
    dw_exe_size = (DWORD)oar_get_exe_size(filename);
    fsize = oar_get_file_size64(hFile);
    if (fsize >= (((ULONGLONG)0x10000) << 16) && g_oar_is_win9x) {
        CloseHandle(hFile);
        return -2;
    }

    ret = 0;
    for (i = dw_exe_size; i <= dw_exe_size + 32; i += 32) {
        oar_set_file_pointer64(hFile, (LONGLONG)i, FILE_BEGIN);
        ret = (int)i;
        do {
            read_exact_or_short(hFile, &fname_len, 1, &dummy);
            if (dummy == 0) break;
            if (fname_len == 0) {
                ret = -1;
                break;
            }
            memset(fname, 0, sizeof(fname));
            read_exact_or_short(hFile, fname, fname_len, &dummy);
            if ((DWORD)dummy != (DWORD)fname_len) {
                ret = -1;
                break;
            }
            if (!oar_is_enable_filename(fname)) {
                ret = -1;
                break;
            }
            oar_set_file_pointer64(hFile, 30, FILE_CURRENT);
            read_exact_or_short(hFile, &comp_size, sizeof(DWORD), &dummy);
            if (dummy != 4) {
                ret = -1;
                break;
            }
            cur = oar_set_file_pointer64(hFile, 0, FILE_CURRENT);
            if (cur + (ULONGLONG)comp_size > fsize) {
                ret = -1;
                break;
            }
            if (imode == OAR_CHECKARCHIVE_RAPID) {
                if (oar_set_file_pointer64(hFile, (LONGLONG)comp_size,
                                           FILE_CURRENT) >= 0x20000) {
                    break;
                }
            } else {
                break;
            }
        } while (1);
        if (i == 0) break;
        if ((DWORD)ret == i) break;
    }
    CloseHandle(hFile);
    return ret;
}

/* Read the wildcard matching result used by OarFindFirst/OarFindNext and
 * OarFindFile.  All comparisons are case-insensitive. */
static int oar_find_file_internal(HANDLE hFile, const char *arc_name,
                                  DWORD exe_size)
{
    ULONGLONG all_size;
    ULONGLONG file_ptr;
    BYTE fname_len;
    char fname[260];
    DWORD dummy;
    DWORD compressed_size;

    oar_set_file_pointer64(hFile, (LONGLONG)exe_size, FILE_BEGIN);
    all_size = oar_get_file_size64(hFile);
    for (;;) {
        file_ptr = oar_set_file_pointer64(hFile, 0, FILE_CURRENT);
        if (all_size <= file_ptr) break;
        fname_len = 0;
        read_exact_or_short(hFile, &fname_len, 1, &dummy);
        memset(fname, 0, sizeof(fname));
        read_exact_or_short(hFile, fname, fname_len, &dummy);
        if (ci_strcmp(arc_name, fname) == 0) return 1;
        oar_set_file_pointer64(hFile, 30, FILE_CURRENT);
        read_exact_or_short(hFile, &compressed_size, 4, &dummy);
        oar_set_file_pointer64(hFile, (LONGLONG)compressed_size,
                               FILE_CURRENT);
    }
    return 0;
}

/* ------------------------------------------------------------------ */
/* Progress dialog and callback plumbing                              */
/* ------------------------------------------------------------------ */

static LRESULT CALLBACK ProgressProc(HWND hWnd, UINT message,
                                     WPARAM wParam, LPARAM lParam)
{
    char tempdir[MAX_PATH + 2];
    char fname[257];
    char full[MAX_PATH + 300];
    HWND edit;
    int ret2;
    int len;
    int i;
    int ok;
    DWORD n;
    int clen;

    switch (message) {
    case WM_DESTROY:
        return 0;
    case WM_COMMAND:
        if (LOWORD(wParam) == COMMAND_BUTTON1 && HIWORD(wParam) == BN_CLICKED) {
            if (g_oar_dlg_flag == 0) {
                g_oar_thread_flag = OAR_ERROR_USER_CANCEL;
                EnableWindow(GetDlgItem(g_oar_progress, COMMAND_BUTTON1), FALSE);
            } else if (g_oar_dlg_flag == 1) {
                n = GetTempPathA(MAX_PATH, tempdir);
                if (n == 0 || n >= MAX_PATH) tempdir[0] = '\0';
                if (!oar_end_yen(tempdir)) strcat(tempdir, "\\");
                edit = GetDlgItem(g_oar_progress, EDIT_BOX1);
                ok = 1;
                if (GetWindowTextLengthA(edit) == 0) {
                    ok = 0;
                    if (!g_oar_headless) {
                        MessageBoxA(g_oar_progress,
                            "Please input a file name.",
                            "Error", MB_ICONEXCLAMATION);
                    }
                } else {
                    GetWindowTextA(edit, fname, 256);
                    fname[256] = '\0';
                    len = (int)strlen(fname);
                    for (i = 0; i < len; i++) {
                        if (fname[i] == '/') fname[i] = '\\';
                    }
                    if (!oar_is_enable_filename(fname)) {
                        ok = 0;
                        if (!g_oar_headless) {
                            MessageBoxA(g_oar_progress,
                                "The file name is invalid.",
                                "Error", MB_ICONEXCLAMATION);
                            SetFocus(edit);
                            SendDlgItemMessageA(g_oar_progress, EDIT_BOX1,
                                                EM_SETSEL, 0,
                                                GetWindowTextLengthA(edit));
                        }
                    }
                }
                if (ok) {
                    copy_fixed(g_oar_named_ret, sizeof(g_oar_named_ret), fname);
                    DestroyWindow(hWnd);
                }
                (void)ret2; (void)full; (void)clen;
            }
            return 0;
        }
        return DefWindowProcA(hWnd, message, wParam, lParam);
    default:
        return DefWindowProcA(hWnd, message, wParam, lParam);
    }
}

static void create_dlg(HWND hOwnerWnd)
{
    HWND progressBar;
    HWND static1;
    HWND static2;
    HWND button;
    RECT rect;
    int screenX;
    int screenY;
    HMODULE hmod;

    g_oar_dlg_flag = 0;
    if (g_oar_headless) {
        g_oar_progress = NULL;
        return;
    }
    hmod = GetModuleHandleA(NULL);
    g_oar_progress = CreateWindowExA(0x80, "NORMALDLG",
        "Progress [oar32.dll]", 0x00c00000,
        CW_USEDEFAULT, CW_USEDEFAULT, 435, 108,
        hOwnerWnd, NULL, hmod, NULL);
    progressBar = CreateWindowExA(0x00020000, "msctls_progress32", "",
        0x50000001, 10, 51, 410, 24,
        g_oar_progress, (HMENU)(ULONG_PTR)PROGRESS_BAR1, hmod, NULL);
    SendMessageA(progressBar, WM_SETFONT, (WPARAM)g_oar_font_progress, 0);
    static1 = CreateWindowExA(0, "STATIC", "", 0x50000000,
        10, 9, 354, 34, g_oar_progress,
        (HMENU)(ULONG_PTR)STATIC1, hmod, NULL);
    SendMessageA(static1, WM_SETFONT, (WPARAM)g_oar_font_progress, 0);
    static2 = CreateWindowExA(0, "STATIC", "", 0x50000002,
        375, 9, 41, 16, g_oar_progress,
        (HMENU)(ULONG_PTR)STATIC2, hmod, NULL);
    SendMessageA(static2, WM_SETFONT, (WPARAM)g_oar_font_progress, 0);
    button = CreateWindowExA(0, "BUTTON", "Cancel", 0x50000000,
        370, 29, 52, 17, g_oar_progress,
        (HMENU)(ULONG_PTR)COMMAND_BUTTON1, hmod, NULL);
    SendMessageA(button, WM_SETFONT, (WPARAM)g_oar_font_progress, 0);

    screenX = GetSystemMetrics(SM_CXSCREEN);
    screenY = GetSystemMetrics(SM_CYSCREEN);
    GetWindowRect(g_oar_progress, &rect);
    MoveWindow(g_oar_progress,
               (screenX - (rect.right - rect.left)) / 2,
               (screenY - (rect.bottom - rect.top)) / 2,
               rect.right - rect.left, rect.bottom - rect.top, FALSE);
    ShowWindow(g_oar_progress, SW_SHOW);
}

static void create_name_dlg(HWND hOwnerWnd)
{
    HWND w;
    RECT rect;
    int screenX;
    int screenY;
    HMODULE hmod;

    g_oar_dlg_flag = 1;
    g_oar_named_ret[0] = '\0';
    if (g_oar_headless) {
        if (g_oar_rename_name) {
            copy_fixed(g_oar_named_ret, sizeof(g_oar_named_ret),
                       g_oar_rename_name);
        }
        g_oar_progress = NULL;
        return;
    }
    hmod = GetModuleHandleA(NULL);
    g_oar_progress = CreateWindowExA(0x80, "NORMALDLG",
        "Rename [oar32.dll]", 0x00c80000,
        CW_USEDEFAULT, CW_USEDEFAULT, 367, 133,
        hOwnerWnd, NULL, hmod, NULL);
    w = CreateWindowExA(0, "STATIC", "", 0x50000000,
        9, 6, 343, 25, g_oar_progress,
        (HMENU)(ULONG_PTR)STATIC1, hmod, NULL);
    SendMessageA(w, WM_SETFONT, (WPARAM)g_oar_font_progress, 0);
    w = CreateWindowExA(0x200, "EDIT", "", 0x50000080,
        9, 52, 344, 19, g_oar_progress,
        (HMENU)(ULONG_PTR)EDIT_BOX1, hmod, NULL);
    SendMessageA(w, WM_SETFONT, (WPARAM)g_oar_font_progress, 0);
    w = CreateWindowExA(0, "BUTTON", "Input a new name.", 0x50000007,
        3, 34, 355, 72, g_oar_progress,
        (HMENU)(ULONG_PTR)GROUP_BOX1, hmod, NULL);
    SendMessageA(w, WM_SETFONT, (WPARAM)g_oar_font_progress, 0);
    w = CreateWindowExA(0, "BUTTON", "OK", 0x50000000,
        278, 78, 70, 19, g_oar_progress,
        (HMENU)(ULONG_PTR)COMMAND_BUTTON1, hmod, NULL);
    SendMessageA(w, WM_SETFONT, (WPARAM)g_oar_font_progress, 0);

    screenX = GetSystemMetrics(SM_CXSCREEN);
    screenY = GetSystemMetrics(SM_CYSCREEN);
    GetWindowRect(g_oar_progress, &rect);
    MoveWindow(g_oar_progress,
               (screenX - (rect.right - rect.left)) / 2,
               (screenY - (rect.bottom - rect.top)) / 2,
               rect.right - rect.left, rect.bottom - rect.top, FALSE);
    ShowWindow(g_oar_progress, SW_SHOW);
}

static void del_wnd(HWND h)
{
    if (h && IsWindow(h)) {
        DestroyWindow(h);
    }
    g_oar_progress = NULL;
}

static void do_events(void)
{
    MSG msg;
    if (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE)) {
        TranslateMessage(&msg);
        DispatchMessageA(&msg);
        RedrawWindow(GetActiveWindow(), NULL, NULL, RDW_INVALIDATE);
    }
}

int oar_send_arc_message(int imode)
{
    EXTRACTINGINFO exinfo;
    EXTRACTINGINFOEX ex;
    EXTRACTINGINFOEX32 ex32;
    EXTRACTINGINFOEX64 ex64;
    LRESULT ret;
    char attr[5];
    int r;

    memset(&exinfo, 0, sizeof(exinfo));
    exinfo.dwFileSize = (DWORD)g_oar_extract_info.llFileSize;
    exinfo.dwWriteSize = (DWORD)g_oar_extract_info.llWriteSize;
    memcpy(exinfo.szSourceFileName,
           g_oar_extract_info.szSourceFileName, 513);
    memcpy(exinfo.szDestFileName,
           g_oar_extract_info.szDestFileName, 513);

    ret = 0;
    if (IsWindow(g_oar_h_arc_extract)) {
        ret = SendMessageA(g_oar_h_arc_extract, g_oar_dw_arc_extract,
                           (WPARAM)imode, (LPARAM)&exinfo);
    }
    if (ret) return (int)ret;

    if (IsWindow(g_oar_h_arc_extract_ex)) {
        if (g_oar_extract_size == sizeof(EXTRACTINGINFOEX)) {
            memset(&ex, 0, sizeof(ex));
            memcpy(&ex.exinfo, &exinfo, sizeof(EXTRACTINGINFO));
            ex.dwCompressedSize =
                (DWORD)g_oar_extract_info.llCompressedSize;
            ex.dwCRC = g_oar_extract_info.dwCRC;
            ex.uOSType = g_oar_extract_info.uOSType;
            ex.wRatio = g_oar_extract_info.wRatio;
            FileTimeToDosDateTime(&g_oar_extract_info.ftWriteTime,
                                  &ex.wDate, &ex.wTime);
            oar_attr_to_string(g_oar_extract_info.dwAttributes, attr);
            ex.szAttribute[0] = '\0';
            lstrcpyA(ex.szAttribute, attr);
            r = g_oar_arc_proc(g_oar_h_arc_extract_ex,
                               g_oar_dw_arc_extract,
                               (DWORD)imode, &ex);
            return (r == 0) ? -1 : 0;
        } else if (g_oar_extract_size == sizeof(EXTRACTINGINFOEX32)) {
            memset(&ex32, 0, sizeof(ex32));
            ex32.dwStructSize = g_oar_extract_size;
            memcpy(&ex32.exinfo, &exinfo, sizeof(EXTRACTINGINFO));
            ex32.dwFileSize = (DWORD)g_oar_extract_info.llFileSize;
            ex32.dwWriteSize = (DWORD)g_oar_extract_info.llWriteSize;
            ex32.dwCompressedSize =
                (DWORD)g_oar_extract_info.llCompressedSize;
            memcpy(&ex32.dwAttributes, &g_oar_extract_info.dwAttributes,
                   1080);
            r = g_oar_arc_proc(g_oar_h_arc_extract_ex,
                               g_oar_dw_arc_extract,
                               (DWORD)imode, &ex32);
            return (r == 0) ? -1 : 0;
        } else if (g_oar_extract_size == sizeof(EXTRACTINGINFOEX64)) {
            memset(&ex64, 0, sizeof(ex64));
            ex64.dwStructSize = g_oar_extract_size;
            memcpy(&ex64.exinfo, &exinfo, sizeof(EXTRACTINGINFO));
            memcpy(((char *)&ex64) + 1044,
                   ((char *)&g_oar_extract_info) + 1044, 1108);
            r = g_oar_arc_proc(g_oar_h_arc_extract_ex,
                               g_oar_dw_arc_extract,
                               (DWORD)imode, &ex64);
            return (r == 0) ? -1 : 0;
        }
    }
    return 0;
}

static int oar_msgbox(HWND owner, const char *text, const char *title,
                      UINT flags)
{
    if (g_oar_headless) {
        if ((flags & MB_YESNO) == MB_YESNO ||
            (flags & MB_YESNOCANCEL) == MB_YESNOCANCEL) {
            return IDYES;
        }
        return IDOK;
    }
    if (owner == (HWND)-1) {
        return IDOK;
    }
    return MessageBoxA(owner, text, title, flags);
}

/* ------------------------------------------------------------------ */
/* Add / extract helpers                                              */
/* ------------------------------------------------------------------ */

static void make_temp_base(char *out, size_t cap)
{
    char cur[MAX_PATH + 2];
    char rnd[8];
    char p1[1024];
    char p2[1024];
    DWORD n;

    n = GetTempPathA(MAX_PATH, cur);
    if (n == 0 || n >= MAX_PATH) cur[0] = '\0';
    if (!oar_end_yen(cur)) {
        if (strlen(cur) + 1 < sizeof(cur)) strcat(cur, "\\");
    }
    for (;;) {
        oar_random_string(rnd);
        copy_fixed(p1, sizeof(p1), cur);
        strcat(p1, rnd);
        strcat(p1, "1.tmp");
        copy_fixed(p2, sizeof(p2), cur);
        strcat(p2, rnd);
        strcat(p2, "2.tmp");
        if (GetFileAttributesA(p1) == INVALID_FILE_ATTRIBUTES &&
            GetFileAttributesA(p2) == INVALID_FILE_ATTRIBUTES) {
            break;
        }
    }
    copy_fixed(out, cap, cur);
    if (strlen(out) + strlen(rnd) < cap) {
        strcat(out, rnd);
    }
}

typedef struct AddFileThreadArgs {
    const char *filename;
    const char *tempbase;
} AddFileThreadArgs;

static DWORD WINAPI add_file_thread_proc(LPVOID p)
{
    AddFileThreadArgs *a;
    char temp0[1024];
    char temp1[1024];

    a = (AddFileThreadArgs *)p;
    if (IsWindow(g_oar_progress)) {
        if (!IsWindowEnabled(GetDlgItem(g_oar_progress, COMMAND_BUTTON1))) {
            g_oar_thread_flag = OAR_ERROR_USER_CANCEL;
            return 0;
        }
    }
    copy_fixed(temp0, sizeof(temp0), a->tempbase);
    strcat(temp0, "1.tmp");
    copy_fixed(temp1, sizeof(temp1), a->tempbase);
    strcat(temp1, "2.tmp");

    g_oar_thread_flag = 0;
    g_oar_thread_rate = 0.0;

    oar_rle_encode(a->filename, temp0, 4);
    if (g_oar_thread_flag) {
        DeleteFileA(temp0);
        return 0;
    }
    g_oar_thread_rate = 25.0;
    oar_blocksort_encode(temp0, temp1);
    if (g_oar_thread_flag) {
        DeleteFileA(temp0);
        DeleteFileA(temp1);
        return 0;
    }
    g_oar_thread_rate = 50.0;
    oar_mtf_encode(temp1, temp0);
    if (g_oar_thread_flag) {
        DeleteFileA(temp0);
        DeleteFileA(temp1);
        return 0;
    }
    g_oar_thread_rate = 75.0;
    oar_coding012_encode(temp0, temp1);
    if (g_oar_thread_flag) {
        DeleteFileA(temp0);
        DeleteFileA(temp1);
        return 0;
    }
    g_oar_thread_rate = 100.0;
    return 0;
}

typedef struct MeltFileThreadArgs {
    const char *tempbase;
    const char *meltdir;
    const char *compname_suffix;
    HWND msgbox_owner;
    DWORD flags;
} MeltFileThreadArgs;

static DWORD WINAPI melt_file_thread_proc(LPVOID p)
{
    MeltFileThreadArgs *a;
    char temp0[1024];
    char temp1[1024];
    char target[2048];
    char tildes[300];
    int i;
    int ret;
    DWORD dummy;
    int cplen;
    int mlen;

    a = (MeltFileThreadArgs *)p;
    if (IsWindow(g_oar_progress)) {
        if (!IsWindowEnabled(GetDlgItem(g_oar_progress, COMMAND_BUTTON1))) {
            g_oar_thread_flag = OAR_ERROR_USER_CANCEL;
            return 1;
        }
    }
    copy_fixed(temp0, sizeof(temp0), a->tempbase);
    strcat(temp0, "1.tmp");
    copy_fixed(temp1, sizeof(temp1), a->tempbase);
    strcat(temp1, "2.tmp");

    g_oar_thread_flag = 0;
    g_oar_thread_rate = 0.0;

    if (!oar_coding012_decode(temp0, temp1, (int)(a->flags & 1))) {
        DeleteFileA(temp0);
        DeleteFileA(temp1);
        return (DWORD)-1;
    }
    if (g_oar_thread_flag) {
        DeleteFileA(temp0);
        DeleteFileA(temp1);
        return 1;
    }
    g_oar_thread_rate = 25.0;
    oar_mtf_decode(temp1, temp0);
    if (g_oar_thread_flag) {
        DeleteFileA(temp0);
        DeleteFileA(temp1);
        return 1;
    }
    g_oar_thread_rate = 50.0;
    oar_blocksort_decode(temp0, temp1);
    if (g_oar_thread_flag) {
        DeleteFileA(temp0);
        DeleteFileA(temp1);
        return 1;
    }
    g_oar_thread_rate = 75.0;
    if (g_oar_thread_flag) {
        DeleteFileA(temp0);
        DeleteFileA(temp1);
        return 1;
    }
    ret = oar_rle_decode(temp1, temp0, 4);
    if (ret == 1) {
        for (i = 0; i <= 260; i++) {
            int k;
            copy_fixed(target, sizeof(target), a->meltdir);
            mlen = (int)strlen(target);
            for (k = 0; k < i; k++) {
                if (mlen + 1 < (int)sizeof(target)) {
                    target[mlen++] = '~';
                    target[mlen] = '\0';
                }
            }
            cplen = (int)strlen(a->compname_suffix);
            if (mlen + cplen < (int)sizeof(target)) {
                strcat(target, a->compname_suffix);
            }
            SetFileAttributesA(target, 0);
            if (CopyFileA(temp0, target, FALSE)) break;
        }
        if (i == 261) {
            if (a->msgbox_owner != (HWND)-1) {
                char msg[2400];
                copy_fixed(msg, sizeof(msg), a->meltdir);
                strcat(msg, a->compname_suffix);
                strcat(msg, " - cannot extract.");
                oar_msgbox(a->msgbox_owner, msg, "Information",
                           MB_ICONEXCLAMATION);
            }
        } else if (i > 0) {
            if (a->msgbox_owner != (HWND)-1) {
                char msg[2400];
                char num[32];
                sprintf(num, "%d", i);
                copy_fixed(msg, sizeof(msg), target);
                strcat(msg, " - extracted with leading '~' characters: ");
                strcat(msg, num);
                oar_msgbox(a->msgbox_owner, msg, "Information",
                           MB_ICONINFORMATION);
            }
        }
    } else if (ret == 2) {
        DeleteFileA(temp0);
        DeleteFileA(temp1);
        return 1;
    }
    g_oar_thread_rate = 100.0;
    DeleteFileA(temp0);
    DeleteFileA(temp1);
    (void)tildes;
    (void)dummy;
    return 0;
}

static void set_progress_ui(const char *name, int rate)
{
    HWND dlgItem;
    char buf[1024];
    char num[32];
    if (!IsWindow(g_oar_progress)) return;
    if (name) {
        copy_fixed(buf, sizeof(buf), name);
        strcat(buf, " ...");
        dlgItem = GetDlgItem(g_oar_progress, STATIC1);
        SetWindowTextA(dlgItem, buf);
    }
    sprintf(num, "%d%%", rate);
    dlgItem = GetDlgItem(g_oar_progress, STATIC2);
    SetWindowTextA(dlgItem, num);
    dlgItem = GetDlgItem(g_oar_progress, PROGRESS_BAR1);
    SendMessageA(dlgItem, PBM_SETPOS, (WPARAM)rate, 0);
}

static int can_inline_worker(void)
{
    return !IsWindow(g_oar_progress) &&
           !IsWindow(g_oar_h_arc_extract) &&
           !IsWindow(g_oar_h_arc_extract_ex);
}

static void add_file(HWND hMsgBoxOwner, HANDLE hFile, DWORD dwExeSize,
                     const char *FileName, int bDeleteOnClose,
                     const char *Dir)
{
    char compname[1024];
    char dir[1024];
    char base[1024];
    char msg[2048];
    int compnameLen;
    int pos;
    HANDLE compFile;
    FILETIME fileTime[3];
    ULONGLONG fileSize;
    DWORD dummy;
    ULONGLONG compSize;
    WORD wCompAttr;
    BYTE compNameLenByte;
    AddFileThreadArgs args;
    HANDLE hThread;
    DWORD tid;
    DWORD exitcode;
    int lastRate;
    int rate;
    char tempBase[1024];
    char temp0[1024];
    char temp1[1024];
    BYTE *buf;
    DWORD readSize;
    DWORD written;

    if (g_oar_thread_flag) return;

    /* Base name and archive directory prefix */
    pos = oar_instrrev(FileName, "\\");
    copy_fixed(base, sizeof(base), FileName + pos);
    copy_fixed(dir, sizeof(dir), Dir ? Dir : "");
    if (dir[0] != '\0' && !oar_end_yen(dir)) {
        if (strlen(dir) + 1 < sizeof(dir)) strcat(dir, "\\");
    }
    compname[0] = '\0';
    if (dir[0] != '\0') {
        copy_fixed(compname, sizeof(compname), dir);
        if (strlen(compname) + strlen(base) < sizeof(compname)) {
            strcat(compname, base);
        }
    } else {
        copy_fixed(compname, sizeof(compname), base);
    }
    compnameLen = (int)strlen(compname);

    if (IsWindow(g_oar_progress)) {
        set_progress_ui(compname, 0);
    }

    if (compnameLen >= 256) {
        if (hMsgBoxOwner != (HWND)-1) {
            copy_fixed(msg, sizeof(msg), FileName);
            strcat(msg, " - archive path name exceeds 256 bytes.");
            oar_msgbox(hMsgBoxOwner, msg, "Error", MB_ICONEXCLAMATION);
        }
        return;
    }
    if (oar_find_file_internal(hFile, compname, dwExeSize)) {
        if (hMsgBoxOwner != (HWND)-1) {
            copy_fixed(msg, sizeof(msg), FileName);
            strcat(msg, " - same name already exists in archive.");
            oar_msgbox(hMsgBoxOwner, msg, "Error", MB_ICONEXCLAMATION);
        }
        return;
    }

    compFile = CreateFileA(FileName, GENERIC_READ, FILE_SHARE_READ, NULL,
                           OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, NULL);
    if (compFile == INVALID_HANDLE_VALUE) {
        if (hMsgBoxOwner != (HWND)-1) {
            copy_fixed(msg, sizeof(msg), FileName);
            strcat(msg, " - cannot open file.");
            oar_msgbox(hMsgBoxOwner, msg, "Error", MB_ICONEXCLAMATION);
        }
        return;
    }
    memset(fileTime, 0, sizeof(fileTime));
    GetFileTime(compFile, &fileTime[0], &fileTime[1], &fileTime[2]);
    fileSize = oar_get_file_size64(compFile);
    CloseHandle(compFile);

    if (fileSize >= (((ULONGLONG)0x10000) << 16)) {
        if (hMsgBoxOwner != (HWND)-1) {
            copy_fixed(msg, sizeof(msg), FileName);
            strcat(msg, " - files larger than 4GB are not supported.");
            oar_msgbox(hMsgBoxOwner, msg, "Error", MB_ICONEXCLAMATION);
        }
        return;
    }

    g_oar_extract_info.llFileSize = fileSize;
    g_oar_extract_info.llWriteSize = 0;
    g_oar_extract_info.llCompressedSize = 0;
    g_oar_extract_info.dwAttributes = GetFileAttributesA(FileName);
    memcpy(&g_oar_extract_info.ftCreateTime, fileTime, sizeof(FILETIME) * 3);
    copy_fixed(g_oar_extract_info.szSourceFileName, 513, FileName);
    copy_fixed(g_oar_extract_info.szDestFileName, 513, compname);
    if (oar_send_arc_message(0)) {
        g_oar_thread_flag = OAR_ERROR_USER_CANCEL;
        return;
    }

    if (fileSize > 0) {
        make_temp_base(tempBase, sizeof(tempBase));
        copy_fixed(temp0, sizeof(temp0), tempBase);
        strcat(temp0, "1.tmp");
        copy_fixed(temp1, sizeof(temp1), tempBase);
        strcat(temp1, "2.tmp");

        args.filename = FileName;
        args.tempbase = tempBase;
        g_oar_sub_thread = NULL;
        if (can_inline_worker()) {
            add_file_thread_proc(&args);
        } else {
            hThread = CreateThread(NULL, 0, add_file_thread_proc, &args, 0, &tid);
            g_oar_sub_thread = hThread;
            if (hThread) {
                SetThreadPriority(hThread, g_oar_thread_priority);
            } else {
                add_file_thread_proc(&args);
            }
            lastRate = -1000;
            exitcode = STILL_ACTIVE;
            do {
                rate = (int)(g_oar_thread_rate + 0.5);
                if (rate != lastRate) {
                    lastRate = rate;
                    set_progress_ui(NULL, rate);
                }
                g_oar_extract_info.llWriteSize =
                    (ULONGLONG)((double)fileSize * g_oar_thread_rate / 100.0);
                if (oar_send_arc_message(1)) {
                    g_oar_thread_flag = OAR_ERROR_USER_CANCEL;
                }
                Sleep(1);
                do_events();
                if (hThread) {
                    GetExitCodeThread(hThread, &exitcode);
                } else {
                    exitcode = 0;
                }
            } while (exitcode == STILL_ACTIVE);
            g_oar_sub_thread = NULL;
            if (hThread) CloseHandle(hThread);
        }
        if (g_oar_thread_flag) {
            DeleteFileA(temp0);
            DeleteFileA(temp1);
            return;
        }

        compFile = CreateFileA(temp1, GENERIC_READ, FILE_SHARE_READ, NULL,
                               OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, NULL);
        if (compFile == INVALID_HANDLE_VALUE) {
            DeleteFileA(temp0);
            DeleteFileA(temp1);
            return;
        }
        compSize = oar_get_file_size64(compFile);
        if (compSize >= (((ULONGLONG)0x10000) << 16)) {
            if (hMsgBoxOwner != (HWND)-1) {
                copy_fixed(msg, sizeof(msg), FileName);
                strcat(msg, " - compressed file exceeds 4GB.");
                oar_msgbox(hMsgBoxOwner, msg, "Error", MB_ICONEXCLAMATION);
            }
        } else if ((oar_get_file_size64(hFile) +
                    (ULONGLONG)compnameLen + (ULONGLONG)35 + compSize) >=
                       (((ULONGLONG)0x10000) << 16) && g_oar_is_win9x) {
            if (hMsgBoxOwner != (HWND)-1) {
                copy_fixed(msg, sizeof(msg), FileName);
                strcat(msg, " - archive exceeds 4GB on Windows 95/98.");
                oar_msgbox(hMsgBoxOwner, msg, "Error", MB_ICONEXCLAMATION);
            }
        } else {
            oar_set_file_pointer64(hFile, 0, FILE_END);
            compNameLenByte = (BYTE)compnameLen;
            write_bytes(hFile, &compNameLenByte, 1, &dummy);
            write_bytes(hFile, compname, (DWORD)compnameLen, &dummy);
            write_bytes(hFile, fileTime, 24, &dummy);
            wCompAttr = (WORD)((DWORD)GetFileAttributesA(FileName) & ~0x2000UL);
            write_bytes(hFile, &wCompAttr, 2, &dummy);
            {
                DWORD loSize;
                DWORD loComp;
                loSize = (DWORD)fileSize;
                loComp = (DWORD)compSize;
                write_bytes(hFile, &loSize, 4, &dummy);
                write_bytes(hFile, &loComp, 4, &dummy);
            }
            buf = (BYTE *)malloc(0x100000);
            if (buf) {
                do {
                    readSize = 0;
                    if (!ReadFile(compFile, buf, 0x100000, &readSize, NULL)) {
                        readSize = 0;
                    }
                    write_bytes(hFile, buf, readSize, &written);
                    if (readSize != written) {
                        g_oar_thread_flag = OAR_ERROR_TMP_COPY;
                        break;
                    }
                    if (readSize != 0x100000) break;
                    (void)0;
                } while (1);
                free(buf);
            }
        }
        CloseHandle(compFile);
        DeleteFileA(temp0);
        DeleteFileA(temp1);
        if ((DWORD)g_oar_thread_flag < 0x8000UL && bDeleteOnClose) {
            DeleteFileA(FileName);
        }
    } else {
        if ((oar_get_file_size64(hFile) +
             (ULONGLONG)compnameLen + (ULONGLONG)35) >= (((ULONGLONG)0x10000) << 16) &&
            g_oar_is_win9x) {
            if (hMsgBoxOwner != (HWND)-1) {
                copy_fixed(msg, sizeof(msg), FileName);
                strcat(msg, " - archive exceeds 4GB on Windows 95/98.");
                oar_msgbox(hMsgBoxOwner, msg, "Error", MB_ICONEXCLAMATION);
            }
        } else {
            DWORD zero;
            oar_set_file_pointer64(hFile, 0, FILE_END);
            compNameLenByte = (BYTE)compnameLen;
            write_bytes(hFile, &compNameLenByte, 1, &dummy);
            write_bytes(hFile, compname, (DWORD)compnameLen, &dummy);
            write_bytes(hFile, fileTime, 24, &dummy);
            wCompAttr = (WORD)((DWORD)GetFileAttributesA(FileName) & ~0x2000UL);
            write_bytes(hFile, &wCompAttr, 2, &dummy);
            zero = 0;
            write_bytes(hFile, &zero, 4, &dummy);
            write_bytes(hFile, &zero, 4, &dummy);
            if (dummy != 4) {
                g_oar_thread_flag = OAR_ERROR_TMP_COPY;
            }
            if ((DWORD)g_oar_thread_flag < 0x8000UL && bDeleteOnClose) {
                DeleteFileA(FileName);
            }
        }
    }
}

static int write_folder_entry(HANDLE hFile, const char *name,
                              const char *attr_source_path)
{
    BYTE len;
    WORD attr;
    DWORD zero;
    DWORD dummy;
    FILETIME ft[3];
    int n;

    n = (int)strlen(name);
    memset(ft, 0, sizeof(ft));
    oar_set_file_pointer64(hFile, 0, FILE_END);
    len = (BYTE)n;
    write_bytes(hFile, &len, 1, &dummy);
    if (n > 0) write_bytes(hFile, name, (DWORD)n, &dummy);
    write_bytes(hFile, ft, 24, &dummy);
    attr = (WORD)((DWORD)GetFileAttributesA(attr_source_path) & ~0x2000UL);
    write_bytes(hFile, &attr, 2, &dummy);
    zero = 0;
    write_bytes(hFile, &zero, 4, &dummy);
    write_bytes(hFile, &zero, 4, &dummy);
    return (dummy == 4) ? 1 : 0;
}

static void add_folder(HWND hMsgBoxOwner, HANDLE hFile, DWORD dwExeSize,
                       const char *FolderName, int bDeleteOnClose,
                       const char *Dir)
{
    char folder[1024];
    char dir[1024];
    char dir2[1024];
    char dir2full[1400];
    char findpattern[1400];
    char msg[2048];
    int flen;
    int ret;
    int len;
    WIN32_FIND_DATAA fd;
    HANDLE hFind;
    int dummy;
    char child[1800];
    char childdir[1800];

    copy_fixed(folder, sizeof(folder), FolderName);
    flen = (int)strlen(folder);
    if (oar_end_yen(folder) && flen > 0) {
        folder[flen - 1] = '\0';
    }
    copy_fixed(dir, sizeof(dir), Dir ? Dir : "");
    if (dir[0] != '\0' && !oar_end_yen(dir)) {
        if (strlen(dir) + 1 < sizeof(dir)) strcat(dir, "\\");
    }

    ret = 0;
    for (;;) {
        ret = oar_instr2(ret + 1, folder, "\\");
        if (ret == 0) break;
        len = ret;
        copy_fixed(dir2, sizeof(dir2), folder);
        dir2[len] = '\0';
        if (!oar_find_file_internal(hFile, dir2, dwExeSize)) {
            if (len >= 256) {
                if (hMsgBoxOwner != (HWND)-1) {
                    copy_fixed(msg, sizeof(msg), dir2);
                    strcat(msg, " - path length is 256 bytes or more.");
                    oar_msgbox(hMsgBoxOwner, msg, "Error",
                               MB_ICONEXCLAMATION);
                }
                return;
            }
            if ((oar_get_file_size64(hFile) + (ULONGLONG)len + (ULONGLONG)35) >=
                    (((ULONGLONG)0x10000) << 16) && g_oar_is_win9x) {
                if (hMsgBoxOwner != (HWND)-1) {
                    copy_fixed(msg, sizeof(msg), dir2);
                    strcat(msg, " - archive exceeds 4GB on Windows 95/98.");
                    oar_msgbox(hMsgBoxOwner, msg, "Error",
                               MB_ICONEXCLAMATION);
                }
                return;
            }
            copy_fixed(dir2full, sizeof(dir2full), dir2);
            write_folder_entry(hFile, dir2, dir2full);
        }
    }

    copy_fixed(findpattern, sizeof(findpattern), folder);
    strcat(findpattern, "\\*");
    hFind = FindFirstFileA(findpattern, &fd);
    if (hFind == INVALID_HANDLE_VALUE) return;

    do {
        if (lstrcmpA(fd.cFileName, ".") == 0) {
            if (!oar_find_file_internal(hFile, dir, dwExeSize)) {
                len = (int)strlen(dir);
                if (len >= 256) {
                    if (hMsgBoxOwner != (HWND)-1) {
                        copy_fixed(msg, sizeof(msg), folder);
                        strcat(msg, "\\ - path length is 256 bytes or more.");
                        oar_msgbox(hMsgBoxOwner, msg, "Error",
                                   MB_ICONEXCLAMATION);
                    }
                    break;
                }
                if ((oar_get_file_size64(hFile) + (ULONGLONG)len + (ULONGLONG)35) >=
                        (((ULONGLONG)0x10000) << 16) && g_oar_is_win9x) {
                    if (hMsgBoxOwner != (HWND)-1) {
                        copy_fixed(msg, sizeof(msg), dir2);
                        strcat(msg,
                            " - archive exceeds 4GB on Windows 95/98.");
                        oar_msgbox(hMsgBoxOwner, msg, "Error",
                                   MB_ICONEXCLAMATION);
                    }
                    break;
                }
                if (!write_folder_entry(hFile, dir, folder)) {
                    g_oar_thread_flag = OAR_ERROR_CANNOT_WRITE;
                    break;
                }
            }
        } else if (lstrcmpA(fd.cFileName, "..") == 0) {
            /* skip */
        } else if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0) {
            copy_fixed(child, sizeof(child), folder);
            strcat(child, "\\");
            strcat(child, fd.cFileName);
            add_file(hMsgBoxOwner, hFile, dwExeSize, child,
                     bDeleteOnClose, dir);
            if (g_oar_thread_flag) break;
        } else {
            copy_fixed(child, sizeof(child), folder);
            strcat(child, "\\");
            strcat(child, fd.cFileName);
            copy_fixed(childdir, sizeof(childdir), dir);
            strcat(childdir, fd.cFileName);
            add_folder(hMsgBoxOwner, hFile, dwExeSize, child,
                       bDeleteOnClose, childdir);
            if (g_oar_thread_flag) break;
        }
    } while (FindNextFileA(hFind, &fd));
    FindClose(hFind);
    (void)dummy;
}

static void move_disk_data(HANDLE hFile, ULONGLONG dest, ULONGLONG src)
{
    BYTE *buf;
    DWORD dummy;
    char curdir[MAX_PATH + 2];
    char rnd[8];
    char tempName[1024];
    HANDLE hTemp;
    DWORD n;

    buf = (BYTE *)malloc(0x100000);
    if (!buf) return;
    n = GetCurrentDirectoryA(MAX_PATH, curdir);
    if (n == 0 || n >= MAX_PATH) curdir[0] = '\0';
    if (!oar_end_yen(curdir)) {
        if (strlen(curdir) + 1 < sizeof(curdir)) strcat(curdir, "\\");
    }
    for (;;) {
        oar_random_string(rnd);
        copy_fixed(tempName, sizeof(tempName), curdir);
        strcat(tempName, rnd);
        strcat(tempName, ".tmp");
        if (GetFileAttributesA(tempName) == INVALID_FILE_ATTRIBUTES) break;
    }
    hTemp = CreateFileA(tempName, GENERIC_READ | GENERIC_WRITE, 0, NULL,
                        CREATE_ALWAYS,
                        FILE_FLAG_SEQUENTIAL_SCAN | FILE_FLAG_DELETE_ON_CLOSE,
                        NULL);
    if (hTemp == INVALID_HANDLE_VALUE) {
        free(buf);
        return;
    }
    oar_set_file_pointer64(hTemp, 0, FILE_BEGIN);
    oar_set_file_pointer64(hFile, (LONGLONG)src, FILE_BEGIN);
    do {
        read_exact_or_short(hFile, buf, 0x100000, &dummy);
        write_bytes(hTemp, buf, dummy, &n);
    } while (dummy == 0x100000);
    oar_set_file_pointer64(hTemp, 0, FILE_BEGIN);
    oar_set_file_pointer64(hFile, (LONGLONG)dest, FILE_BEGIN);
    do {
        read_exact_or_short(hTemp, buf, 0x100000, &dummy);
        write_bytes(hFile, buf, dummy, &n);
    } while (dummy == 0x100000);
    CloseHandle(hTemp);
    free(buf);
}

static int split_parent_base(const char *path, char *parent, size_t pcap,
                             char *base, size_t bcap)
{
    char tmp[2048];
    int len;
    int i;
    copy_fixed(tmp, sizeof(tmp), path);
    len = (int)strlen(tmp);
    while (len > 1 && (tmp[len - 1] == '\\' || tmp[len - 1] == '/')) {
        tmp[--len] = '\0';
    }
    i = len - 1;
    while (i >= 0 && tmp[i] != '\\' && tmp[i] != '/') i--;
    if (i < 0) {
        copy_fixed(parent, pcap, "");
        copy_fixed(base, bcap, tmp);
        return 0;
    }
    copy_fixed(base, bcap, tmp + i + 1);
    tmp[i + 1] = '\0';
    copy_fixed(parent, pcap, tmp);
    return 1;
}

static void add_folder_by_full_path(HWND hMsgBoxOwner, HANDLE hFile,
                                    DWORD dwExeSize, const char *fullpath,
                                    int bDeleteOnClose)
{
    char oldcwd[1024];
    char parent[2048];
    char base[1024];
    char farg[1200];
    char darg[1200];

    GetCurrentDirectoryA(1024, oldcwd);
    if (!split_parent_base(fullpath, parent, sizeof(parent),
                           base, sizeof(base))) {
        return;
    }
    copy_fixed(farg, sizeof(farg), base);
    if (strlen(farg) + 1 < sizeof(farg)) strcat(farg, "\\");
    copy_fixed(darg, sizeof(darg), farg);
    if (parent[0] != '\0') {
        if (!SetCurrentDirectoryA(parent)) return;
    }
    add_folder(hMsgBoxOwner, hFile, dwExeSize, farg,
               bDeleteOnClose, darg);
    if (oldcwd[0] != '\0') SetCurrentDirectoryA(oldcwd);
}

static void remove_file(HANDLE hFile)
{
    BYTE name_len;
    char comp_name[260];
    DWORD dummy;
    ULONGLONG dest;
    ULONGLONG src;
    DWORD comp_size;

    name_len = 0;
    read_exact_or_short(hFile, &name_len, 1, &dummy);
    if (dummy == 0) return;
    memset(comp_name, 0, sizeof(comp_name));
    read_exact_or_short(hFile, comp_name, name_len, &dummy);
    dest = oar_set_file_pointer64(hFile, 0, FILE_CURRENT) -
           (ULONGLONG)name_len - (ULONGLONG)1;
    oar_set_file_pointer64(hFile, 30, FILE_CURRENT);
    comp_size = 0;
    read_exact_or_short(hFile, &comp_size, 4, &dummy);
    src = dest + (ULONGLONG)comp_size + (ULONGLONG)35 + (ULONGLONG)name_len;
    move_disk_data(hFile, dest, src);
    oar_set_file_pointer64(hFile,
        (LONGLONG)dest - (LONGLONG)src +
        (LONGLONG)oar_get_file_size64(hFile), FILE_BEGIN);
    SetEndOfFile(hFile);
    oar_set_file_pointer64(hFile, (LONGLONG)dest, FILE_BEGIN);
}

static void melt_file(HWND hMsgBoxOwner, HANDLE hFile, const char *MeltDirIn,
                      int TrueFileNameLen)
{
    char melt_dir[1024];
    char comp_name[1024];
    char target[2048];
    char tempBase[1024];
    char temp0[1024];
    char msg[2400];
    BYTE name_len;
    WORD wCompAttr;
    DWORD dummy;
    DWORD fileSize;
    DWORD compSize;
    FILETIME fileTime[3];
    HANDLE hFile2;
    HANDLE hMeltFile;
    HANDLE hTempFile;
    BYTE *buffer;
    int i;
    int pos;
    int len;
    int compLen;
    DWORD written;
    DWORD exitcode;
    MeltFileThreadArgs args;
    HANDLE hThread;
    DWORD tid;
    int lastRate;
    int rate;
    char suffix[1024];

    copy_fixed(melt_dir, sizeof(melt_dir), MeltDirIn ? MeltDirIn : "");
    if (melt_dir[0] == '\0') {
        DWORD n;
        n = GetCurrentDirectoryA(MAX_PATH, melt_dir);
        if (n == 0 || n >= MAX_PATH) melt_dir[0] = '\0';
    }
    if (!oar_end_yen(melt_dir)) {
        if (strlen(melt_dir) + 1 < sizeof(melt_dir)) strcat(melt_dir, "\\");
    }

    name_len = 0;
    read_exact_or_short(hFile, &name_len, 1, &dummy);
    if (dummy == 0) return;
    memset(comp_name, 0, sizeof(comp_name));
    read_exact_or_short(hFile, comp_name, name_len, &dummy);
    comp_name[name_len] = '\0';

    if (oar_end_yen(comp_name)) {
        int off;
        off = TrueFileNameLen;
        if (off < 0) off = 0;
        if (off > (int)strlen(comp_name)) off = (int)strlen(comp_name);
        copy_fixed(msg, sizeof(msg), melt_dir);
        strcat(msg, comp_name + off);
        MakeSureDirectoryPathExists(msg);
        memset(fileTime, 0, sizeof(fileTime));
        read_exact_or_short(hFile, fileTime, 24, &dummy);
        read_exact_or_short(hFile, &wCompAttr, 2, &dummy);
        copy_fixed(msg, sizeof(msg), melt_dir);
        strcat(msg, comp_name + off);
        SetFileAttributesA(msg, (DWORD)(wCompAttr & 0x1FFF));
        oar_set_file_pointer64(hFile, 8, FILE_CURRENT);
        if (fileTime[0].dwLowDateTime || fileTime[0].dwHighDateTime) {
            hMeltFile = CreateFileA(msg, GENERIC_WRITE, 0, NULL,
                                    OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS,
                                    NULL);
            if (hMeltFile != INVALID_HANDLE_VALUE) {
                SetFileTime(hMeltFile, &fileTime[0], &fileTime[1],
                            &fileTime[2]);
                CloseHandle(hMeltFile);
            }
        }
        return;
    }

    if (TrueFileNameLen == 0) {
        pos = oar_instrrev(comp_name, "\\");
        if (pos > 0) {
            copy_fixed(msg, sizeof(msg), melt_dir);
            {
                int l2;
                l2 = (int)strlen(msg);
                if (l2 + pos < (int)sizeof(msg)) {
                    memcpy(msg + l2, comp_name, (size_t)pos);
                    msg[l2 + pos] = '\0';
                }
            }
            MakeSureDirectoryPathExists(msg);
        }
    }

    if (IsWindow(g_oar_progress)) {
        set_progress_ui(comp_name, 0);
    }

    copy_fixed(target, sizeof(target), melt_dir);
    len = TrueFileNameLen;
    if (len < 0) len = 0;
    if (len > (int)strlen(comp_name)) len = (int)strlen(comp_name);
    if (strlen(target) + strlen(comp_name + len) < sizeof(target)) {
        strcat(target, comp_name + len);
    }

    if (GetFileAttributesA(target) != INVALID_FILE_ATTRIBUTES) {
        if (hMsgBoxOwner != (HWND)-1) {
            copy_fixed(msg, sizeof(msg), target);
            strcat(msg, " - file exists. Overwrite?");
            dummy = (DWORD)oar_msgbox(hMsgBoxOwner, msg, "Overwrite",
                MB_ICONEXCLAMATION | MB_YESNOCANCEL);
        } else {
            dummy = IDYES;
        }
        if (dummy == IDNO) {
            oar_set_file_pointer64(hFile, 30, FILE_CURRENT);
            compSize = 0;
            read_exact_or_short(hFile, &compSize, 4, &dummy);
            oar_set_file_pointer64(hFile, (LONGLONG)compSize, FILE_CURRENT);
            return;
        }
        if (dummy == IDCANCEL) {
            g_oar_thread_flag = OAR_ERROR_USER_CANCEL;
            return;
        }
    }

    memset(fileTime, 0, sizeof(fileTime));
    read_exact_or_short(hFile, fileTime, 24, &dummy);
    read_exact_or_short(hFile, &wCompAttr, 2, &dummy);
    fileSize = 0;
    read_exact_or_short(hFile, &fileSize, 4, &dummy);
    compSize = 0;
    read_exact_or_short(hFile, &compSize, 4, &dummy);

    g_oar_extract_info.llFileSize = (ULONGLONG)fileSize;
    g_oar_extract_info.llWriteSize = 0;
    g_oar_extract_info.llCompressedSize = (ULONGLONG)compSize;
    g_oar_extract_info.dwAttributes = (DWORD)(wCompAttr & 0x1FFF);
    if (fileSize != 0) {
        g_oar_extract_info.wRatio =
            (WORD)((int)((double)compSize / (double)fileSize * 1000.0 + 0.5));
    } else {
        g_oar_extract_info.wRatio = 0;
    }
    memcpy(&g_oar_extract_info.ftCreateTime, fileTime, sizeof(FILETIME) * 3);
    copy_fixed(g_oar_extract_info.szSourceFileName, 513, comp_name);
    copy_fixed(g_oar_extract_info.szDestFileName, 513, target);
    if (oar_send_arc_message(0)) {
        g_oar_thread_flag = OAR_ERROR_USER_CANCEL;
        return;
    }

    if (fileSize != 0) {
        make_temp_base(tempBase, sizeof(tempBase));
        copy_fixed(temp0, sizeof(temp0), tempBase);
        strcat(temp0, "1.tmp");

        buffer = (BYTE *)malloc(0x100000);
        if (!buffer) {
            g_oar_thread_flag = OAR_ERROR_TMP_OPEN;
            return;
        }
        hFile2 = CreateFileA(temp0, GENERIC_WRITE, 0, NULL,
                             CREATE_ALWAYS, FILE_FLAG_SEQUENTIAL_SCAN, NULL);
        if (hFile2 == INVALID_HANDLE_VALUE) {
            g_oar_thread_flag = OAR_ERROR_TMP_OPEN;
            free(buffer);
            return;
        }
        do {
            if (compSize <= 0x100000) {
                read_exact_or_short(hFile, buffer, compSize, &dummy);
                if (dummy != compSize) {
                    g_oar_thread_flag = OAR_ERROR_CANNOT_READ;
                    free(buffer);
                    CloseHandle(hFile2);
                    return;
                }
                write_bytes(hFile2, buffer, compSize, &written);
                if (written != compSize) {
                    g_oar_thread_flag = OAR_ERROR_CANNOT_WRITE;
                    free(buffer);
                    CloseHandle(hFile2);
                    return;
                }
                break;
            } else {
                read_exact_or_short(hFile, buffer, 0x100000, &dummy);
                if (dummy != 0x100000) {
                    g_oar_thread_flag = OAR_ERROR_CANNOT_READ;
                    free(buffer);
                    CloseHandle(hFile2);
                    return;
                }
                write_bytes(hFile2, buffer, 0x100000, &written);
                if (written != 0x100000) {
                    g_oar_thread_flag = OAR_ERROR_CANNOT_WRITE;
                    free(buffer);
                    CloseHandle(hFile2);
                    return;
                }
                compSize -= 0x100000;
            }
        } while (1);
        CloseHandle(hFile2);
        free(buffer);

        copy_fixed(suffix, sizeof(suffix), comp_name);
        if (TrueFileNameLen >= 0 &&
            TrueFileNameLen <= (int)strlen(comp_name)) {
            memmove(suffix, comp_name + TrueFileNameLen,
                    strlen(comp_name + TrueFileNameLen) + 1);
        }
        args.tempbase = tempBase;
        args.meltdir = melt_dir;
        args.compname_suffix = suffix;
        args.msgbox_owner = hMsgBoxOwner;
        args.flags = (DWORD)(wCompAttr >> 13);
        g_oar_sub_thread = NULL;
        if (can_inline_worker()) {
            exitcode = melt_file_thread_proc(&args);
        } else {
            hThread = CreateThread(NULL, 0, melt_file_thread_proc, &args, 0, &tid);
            g_oar_sub_thread = hThread;
            if (hThread) SetThreadPriority(hThread, g_oar_thread_priority);
            else exitcode = melt_file_thread_proc(&args);
            lastRate = -1000;
            if (hThread) exitcode = STILL_ACTIVE;
            do {
                if (hThread) {
                    rate = (int)(g_oar_thread_rate + 0.5);
                    if (rate != lastRate) {
                        lastRate = rate;
                        set_progress_ui(NULL, rate);
                    }
                    g_oar_extract_info.llWriteSize =
                        (ULONGLONG)((double)fileSize * g_oar_thread_rate / 100.0);
                    if (oar_send_arc_message(1)) {
                        g_oar_thread_flag = OAR_ERROR_USER_CANCEL;
                    }
                    Sleep(1);
                    do_events();
                    GetExitCodeThread(hThread, &exitcode);
                }
            } while (hThread && exitcode == STILL_ACTIVE);
            g_oar_sub_thread = NULL;
            if (hThread) CloseHandle(hThread);
        }
        if (exitcode == (DWORD)-1) {
            if (!g_oar_headless) {
                copy_fixed(msg, sizeof(msg), comp_name);
                strcat(msg, " - the file is corrupted.");
                oar_msgbox(g_oar_progress, msg, "Error",
                           MB_ICONEXCLAMATION);
            }
        }
        if (exitcode != 0) return;
    } else {
        hTempFile = CreateFileA(target, GENERIC_WRITE, 0, NULL,
                                CREATE_ALWAYS, 0, NULL);
        if (hTempFile == INVALID_HANDLE_VALUE) {
            for (i = 1; i <= 260; i++) {
                int k;
                copy_fixed(target, sizeof(target), melt_dir);
                len = (int)strlen(target);
                for (k = 0; k < i; k++) {
                    if (len + 1 < (int)sizeof(target)) {
                        target[len++] = '~';
                        target[len] = '\0';
                    }
                }
                if (TrueFileNameLen >= 0 &&
                    TrueFileNameLen <= (int)strlen(comp_name)) {
                    compLen = (int)strlen(comp_name + TrueFileNameLen);
                    if (len + compLen < (int)sizeof(target)) {
                        strcat(target, comp_name + TrueFileNameLen);
                    }
                }
                hTempFile = CreateFileA(target, GENERIC_WRITE, 0, NULL,
                                        CREATE_ALWAYS, 0, NULL);
                if (hTempFile != INVALID_HANDLE_VALUE) break;
            }
            if (i == 261) {
                if (hMsgBoxOwner != (HWND)-1) {
                    copy_fixed(msg, sizeof(msg), target);
                    strcat(msg, " - cannot extract.");
                    oar_msgbox(hMsgBoxOwner, msg, "Information",
                               MB_ICONEXCLAMATION);
                }
                g_oar_thread_flag = OAR_ERROR_FILE_OPEN;
            } else {
                CloseHandle(hTempFile);
                if (hMsgBoxOwner != (HWND)-1) {
                    copy_fixed(msg, sizeof(msg), target);
                    strcat(msg,
                        " - extracted with leading '~' characters.");
                    oar_msgbox(hMsgBoxOwner, msg, "Information",
                               MB_ICONEXCLAMATION);
                }
            }
        } else {
            CloseHandle(hTempFile);
        }
    }

    if (IsWindow(g_oar_progress)) {
        set_progress_ui(NULL, 100);
    }

    hMeltFile = CreateFileA(target, GENERIC_WRITE, 0, NULL,
                            OPEN_EXISTING, 0, NULL);
    if (hMeltFile != INVALID_HANDLE_VALUE) {
        SetFileTime(hMeltFile, &fileTime[0], &fileTime[1], &fileTime[2]);
        CloseHandle(hMeltFile);
    }
    SetFileAttributesA(target, (DWORD)(wCompAttr & 0x1FFF));
}

/* ------------------------------------------------------------------ */
/* Command line parser and Oar() worker                               */
/* ------------------------------------------------------------------ */

typedef struct ParamList {
    char **v;
    DWORD count;
    DWORD cap;
} ParamList;

static void params_init(ParamList *pl)
{
    pl->v = NULL;
    pl->count = 0;
    pl->cap = 0;
}

static void params_free(ParamList *pl)
{
    DWORD i;
    if (!pl) return;
    for (i = 0; i < pl->count; i++) {
        if (pl->v[i]) free(pl->v[i]);
    }
    if (pl->v) free(pl->v);
    pl->v = NULL;
    pl->count = 0;
    pl->cap = 0;
}

static int params_push_take(ParamList *pl, char *s)
{
    if (pl->count == pl->cap) {
        DWORD ncap;
        char **nv;
        ncap = pl->cap ? pl->cap * 2 : 8;
        nv = (char **)realloc(pl->v, ncap * sizeof(char *));
        if (!nv) return 0;
        pl->v = nv;
        pl->cap = ncap;
    }
    pl->v[pl->count++] = s;
    return 1;
}

static int params_push_copy(ParamList *pl, const char *s)
{
    char *d;
    d = xstrdup(s);
    if (!d) return 0;
    if (!params_push_take(pl, d)) {
        free(d);
        return 0;
    }
    return 1;
}

static ParamList parse_cmdline(const char *line)
{
    ParamList pl;
    const char *p;
    DWORD ret;
    DWORD ret2;
    DWORD ret3;
    DWORD ret4;
    DWORD i;
    char *tok;

    params_init(&pl);
    p = line ? line : "";
    for (;;) {
        ret = (DWORD)oar_instr2(1, p, " ");
        ret2 = (DWORD)oar_instr2(1, p, "\r\n");
        if (ret == 0) ret = 0xFFFFFFFFUL;
        if (ret2 == 0) ret2 = 0xFFFFFFFFUL;

        if (ret < ret2) {
            ret3 = (DWORD)oar_instr2(1, p, "\"");
            ret4 = (DWORD)oar_instr2((int)ret3 + 1, p, "\"");
            if (ret > ret3 && ret < ret4) {
                do {
                    ret = (DWORD)oar_instr2((int)ret + 1, p, " ");
                } while (!(ret > ret4 || ret == 0));
            }
            if (ret != 0) {
                tok = xstrndup(p, (size_t)(ret - 1));
                if (tok) params_push_take(&pl, tok);
                p += ret;
            } else {
                params_push_copy(&pl, p);
                break;
            }
        } else if (ret > ret2) {
            tok = xstrndup(p, (size_t)(ret2 - 1));
            if (tok) params_push_take(&pl, tok);
            p += ret2 + 1;
        } else {
            params_push_copy(&pl, p);
            break;
        }
        if (*p == '\0') break;
    }

    if (pl.count == 0) {
        params_push_copy(&pl, "");
    }
    for (i = 0; i < pl.count; i++) {
        char *s;
        char *ns;
        size_t len;
        s = pl.v[i];
        if (s[0] == '"') {
            len = strlen(s);
            if (len >= 2) {
                memmove(s, s + 1, len - 2);
                s[len - 2] = '\0';
            } else {
                s[0] = '\0';
            }
            ns = xstrdup(s);
            if (ns) {
                free(pl.v[i]);
                pl.v[i] = ns;
            }
        }
    }
    return pl;
}

static void params_remove_at(ParamList *pl, DWORD idx)
{
    DWORD i;
    if (idx >= pl->count) return;
    free(pl->v[idx]);
    for (i = idx; i + 1 < pl->count; i++) {
        pl->v[i] = pl->v[i + 1];
    }
    pl->count--;
}

static char *read_entire_file_text(const char *path, DWORD *out_size)
{
    HANDLE h;
    ULONGLONG sz;
    char *buf;
    DWORD dummy;
    h = open_read_seq_share(path, FILE_SHARE_READ);
    if (h == INVALID_HANDLE_VALUE) return NULL;
    sz = oar_get_file_size64(h);
    if (sz > (ULONGLONG)0xFFFFFF) sz = (ULONGLONG)0xFFFFFF;
    buf = (char *)calloc((size_t)sz + 1, 1);
    if (!buf) {
        CloseHandle(h);
        return NULL;
    }
    oar_set_file_pointer64(h, 0, FILE_BEGIN);
    read_exact_or_short(h, buf, (DWORD)sz, &dummy);
    CloseHandle(h);
    *out_size = (DWORD)sz;
    return buf;
}

static int is_directory_arg(const char *s)
{
    if (oar_end_yen(s) && oar_instr2(1, s, ":\\") != 0) return 1;
    if (g_oar_cli_mode) {
        DWORD a;
        if (!s || !s[0]) return 0;
        if (strchr(s, '*') || strchr(s, '?')) return 0;
        if (oar_end_yen(s)) return 1;
        a = GetFileAttributesA(s);
        if (a != INVALID_FILE_ATTRIBUTES &&
            (a & FILE_ATTRIBUTE_DIRECTORY)) return 1;
    }
    return 0;
}

static void process_command(const char *szCmdLine, char *szOutput,
                            DWORD dwSize, HWND hwnd_start)
{
    ParamList pl;
    DWORD i;
    DWORD j;
    DWORD k;
    DWORD l;
    DWORD dummy;
    int IsEnableSubDir;
    int IsSearchAllPath;
    int IsVisibleProgress;
    int IsVisibleMessage;
    char response_buf[512];
    const char *response_str;
    HANDLE hFile;
    HANDLE hFind;
    WIN32_FIND_DATAA fd;
    DWORD dwExeSize;
    DWORD ret;
    HWND hWnd;
    HWND hMsgBoxOwner;
    char *buffer;
    char hit[2048];
    char pathbuf[MAX_PATH + 2];
    char msg[2400];
    DWORD dwWrittenSize;
    DWORD listCount;
    DWORD listOriginal;
    DWORD listCompressed;
    double rate;
    BYTE fileLen;
    DWORD compSize;
    char *arg0;

    hWnd = hwnd_start;
    if (!IsWindow(hWnd)) hWnd = NULL;
    g_oar_thread_flag = 0;
    g_oar_extract_info.dwStructSize = 0;
    memset(&g_oar_extract_info, 0, sizeof(g_oar_extract_info));

    pl = parse_cmdline(szCmdLine);
    if (pl.count == 0) {
        g_oar_thread_param[4] = OAR_ERROR_COMMAND_NAME;
        params_free(&pl);
        return;
    }
    i = pl.count - 1;

    /* Response file / option expansion */
    j = 0;
    strcpy(response_buf, "@");
    response_str = response_buf;
    while (j <= i) {
        char *arg;
        arg = pl.v[j];
        if (!g_oar_cli_mode && oar_end_yen(arg) &&
            oar_instr2(1, arg, ":\\") != 0) {
            SetCurrentDirectoryA(arg);
        } else if (strncmp(arg, "--", 2) == 0) {
            copy_fixed(response_buf, sizeof(response_buf), arg + 2);
            response_str = response_buf;
            params_remove_at(&pl, j);
            i = pl.count - 1;
            if (j > i) break;
            continue;
        } else if (response_str && response_str[0] != '\0' &&
                   strncmp(arg, response_str, strlen(response_str)) == 0) {
            const char *fname;
            DWORD fsize;
            char *content;
            fname = arg + strlen(response_str);
            content = read_entire_file_text(fname, &fsize);
            if (content) {
                ParamList sub;
                DWORD oldcount;
                DWORD newcount;
                DWORD idx;
                DWORD inserted;
                char **nv;
                sub = parse_cmdline(content);
                oldcount = pl.count;
                inserted = sub.count;
                newcount = oldcount - 1 + inserted;
                if (newcount > pl.cap) {
                    nv = (char **)realloc(pl.v, newcount * sizeof(char *));
                    if (nv) {
                        pl.v = nv;
                        pl.cap = newcount;
                    }
                }
                if (newcount <= pl.cap && pl.v) {
                    free(pl.v[j]);
                    if (j + 1 < oldcount) {
                        memmove(&pl.v[j + inserted], &pl.v[j + 1],
                                (size_t)(oldcount - j - 1) * sizeof(char *));
                    }
                    for (idx = 0; idx < inserted; idx++) {
                        pl.v[j + idx] = sub.v[idx];
                        sub.v[idx] = NULL;
                    }
                    sub.count = 0;
                    pl.count = newcount;
                    i = pl.count - 1;
                    j = j + inserted - 1;
                }
                params_free(&sub);
                free(content);
            }
        }
        j++;
        if (j > i) break;
    }
    if (pl.count == 0) {
        params_free(&pl);
        return;
    }
    i = pl.count - 1;

    CharLowerA(pl.v[0]);
    arg0 = pl.v[0];

    IsEnableSubDir = 0;
    IsSearchAllPath = 0;
    IsVisibleProgress = 1;
    IsVisibleMessage = 1;

    if (strcmp(arg0, "a") == 0 || strcmp(arg0, "m") == 0) {
        j = 1;
        while (j <= i &&
               (pl.v[j][0] == '-' || oar_end_yen(pl.v[j]))) {
            if (ci_strncmp(pl.v[j], "-r", 2) == 0) {
                unsigned char c;
                c = (unsigned char)pl.v[j][2];
                if (c == '+' || c == '1' || c == 0) IsEnableSubDir = 1;
                else IsEnableSubDir = 0;
            } else if (ci_strncmp(pl.v[j], "-n", 2) == 0) {
                unsigned char c;
                c = (unsigned char)pl.v[j][2];
                if (c == '+' || c == '1' || c == 0) IsVisibleProgress = 0;
                else if (c == '2') IsVisibleProgress = 2;
                else IsVisibleProgress = 1;
            } else if (ci_strncmp(pl.v[j], "-i", 2) == 0) {
                unsigned char c;
                c = (unsigned char)pl.v[j][2];
                if (c == '+' || c == '1' || c == 0) IsVisibleMessage = 0;
                else IsVisibleMessage = 1;
            }
            j++;
        }
        g_oar_thread_param[5] = (ULONG_PTR)IsVisibleProgress;
        if (j > i) {
            g_oar_thread_param[4] = OAR_ERROR_COMMAND_NAME;
            params_free(&pl);
            return;
        }
        dwExeSize = (DWORD)oar_check_archive2(pl.v[j], OAR_CHECKARCHIVE_BASIC);
        ret = GetFileAttributesA(pl.v[j]);
        if (ret != 0xFFFFFFFFUL && (ret & FILE_ATTRIBUTE_READONLY)) {
            g_oar_thread_param[4] = OAR_ERROR_ARC_READ_ONLY;
            params_free(&pl);
            return;
        }
        hFile = CreateFileA(pl.v[j], GENERIC_READ | GENERIC_WRITE, 0, NULL,
                            OPEN_ALWAYS, FILE_FLAG_SEQUENTIAL_SCAN, NULL);
        if (hFile == INVALID_HANDLE_VALUE) {
            g_oar_thread_param[4] = OAR_ERROR_ARC_FILE_OPEN;
            params_free(&pl);
            return;
        }
        if (oar_get_file_size64(hFile) >= (ULONGLONG)0xFFFFFFDCUL &&
            g_oar_is_win9x) {
            g_oar_thread_param[4] = OAR_ERROR_TOO_BIG;
            CloseHandle(hFile);
            params_free(&pl);
            return;
        }
        g_oar_extract_info.llFileSize = 0;
        g_oar_extract_info.llWriteSize = 0;
        g_oar_extract_info.llCompressedSize = 0;
        copy_fixed(g_oar_extract_info.szSourceFileName, 513, pl.v[j]);
        g_oar_extract_info.szDestFileName[0] = '\0';
        if (oar_send_arc_message(3)) g_oar_thread_flag = OAR_ERROR_USER_CANCEL;
        l = j;
        j++;
        if (IsVisibleProgress == 1 && !g_oar_headless) {
            create_dlg(hWnd);
            hMsgBoxOwner = g_oar_progress;
        } else {
            hMsgBoxOwner = hWnd;
        }
        if (g_oar_headless || !IsVisibleMessage) hMsgBoxOwner = (HWND)-1;

        for (; j <= i; j++) {
            DWORD dwAttr;
            char *arg;
            int is_abs;
            arg = pl.v[j];
            is_abs = (oar_instr2(1, arg, ":\\") != 0);
            dwAttr = GetFileAttributesA(arg);
            if (oar_end_yen(arg) && is_abs && !g_oar_cli_mode && j < i) {
                if (!SetCurrentDirectoryA(arg)) {
                    for (k = j + 1; k <= i; k++) {
                        if (oar_end_yen(pl.v[k]) &&
                            oar_instr2(1, pl.v[k], ":\\") != 0) {
                            if (SetCurrentDirectoryA(pl.v[k])) {
                                j = k;
                                break;
                            }
                        }
                    }
                }
            } else if ((dwAttr & FILE_ATTRIBUTE_DIRECTORY) &&
                       dwAttr != 0xFFFFFFFFUL) {
                if (is_abs) {
                    add_folder_by_full_path(hMsgBoxOwner, hFile, dwExeSize,
                                            arg, (arg0[0] == 'm'));
                } else {
                    char darg[2048];
                    copy_fixed(darg, sizeof(darg), arg);
                    if (!oar_end_yen(darg) &&
                        strlen(darg) + 1 < sizeof(darg)) {
                        strcat(darg, "\\");
                    }
                    add_folder(hMsgBoxOwner, hFile, dwExeSize, arg,
                               (arg0[0] == 'm'), darg);
                }
                if ((((DWORD)g_oar_thread_flag >= 0x8000UL))) break;
            } else {
                int closed;
                if (is_abs) {
                    char prefix[1200];
                    int pos;
                    pos = oar_instrrev(arg, "\\");
                    copy_fixed(prefix, sizeof(prefix), arg);
                    if (pos >= 0 && pos < (int)sizeof(prefix)) {
                        prefix[pos] = '\0';
                    } else {
                        prefix[0] = '\0';
                    }
                    hFind = FindFirstFileA(arg, &fd);
                    if (hFind == INVALID_HANDLE_VALUE) continue;
                    closed = 0;
                    do {
                        char fullsrc[2400];
                        if ((((DWORD)g_oar_thread_flag >= 0x8000UL))) {
                            g_oar_thread_param[4] =
                                (ULONG_PTR)g_oar_thread_flag;
                            FindClose(hFind);
                            closed = 1;
                            break;
                        }
                        if (strcmp(fd.cFileName, ".") == 0 ||
                            strcmp(fd.cFileName, "..") == 0) continue;
                        copy_fixed(fullsrc, sizeof(fullsrc), prefix);
                        if (strlen(fullsrc) + strlen(fd.cFileName) <
                            sizeof(fullsrc)) {
                            strcat(fullsrc, fd.cFileName);
                        }
                        if (fd.dwFileAttributes &
                            FILE_ATTRIBUTE_DIRECTORY) {
                            if (IsEnableSubDir) {
                                add_folder_by_full_path(hMsgBoxOwner, hFile,
                                    dwExeSize, fullsrc, (arg0[0] == 'm'));
                            }
                        } else {
                            add_file(hMsgBoxOwner, hFile, dwExeSize,
                                     fullsrc, (arg0[0] == 'm'), "");
                        }
                        if ((((DWORD)g_oar_thread_flag >= 0x8000UL))) {
                            g_oar_thread_param[4] =
                                (ULONG_PTR)g_oar_thread_flag;
                            FindClose(hFind);
                            closed = 1;
                            break;
                        }
                    } while (FindNextFileA(hFind, &fd));
                    if (!closed) FindClose(hFind);
                    continue;
                }
                hFind = FindFirstFileA(arg, &fd);
                if (hFind == INVALID_HANDLE_VALUE) continue;
                closed = 0;
                do {
                    char filename[2048];
                    int pos;
                    if ((((DWORD)g_oar_thread_flag >= 0x8000UL))) {
                        g_oar_thread_param[4] = (ULONG_PTR)g_oar_thread_flag;
                        FindClose(hFind);
                        closed = 1;
                        break;
                    }
                    pos = oar_instrrev(arg, "\\");
                    copy_fixed(filename, sizeof(filename), arg);
                    filename[pos] = '\0';
                    if (strlen(filename) + strlen(fd.cFileName) <
                        sizeof(filename)) {
                        strcat(filename, fd.cFileName);
                    }
                    ret = 0;
                    if (strcmp(fd.cFileName, ".") != 0 &&
                        strcmp(fd.cFileName, "..") != 0) {
                        char dirpart[2048];
                        DWORD searchpos;
                        int pos2;
                        if (fd.dwFileAttributes &
                            FILE_ATTRIBUTE_DIRECTORY) {
                            if (strlen(filename) + 1 <
                                sizeof(filename)) {
                                strcat(filename, "\\");
                            }
                        }
                        /* Add parent directory members */
                        searchpos = 0;
                        for (;;) {
                            pos2 = oar_instr2((int)searchpos + 1,
                                              filename, "\\");
                            if (pos2 == 0) break;
                            searchpos = (DWORD)pos2;
                            copy_fixed(dirpart, sizeof(dirpart), filename);
                            dirpart[pos2] = '\0';
                            if (!oar_find_file_internal(hFile, dirpart,
                                                        dwExeSize)) {
                                if (strlen(dirpart) >= 256) {
                                    if (hMsgBoxOwner != (HWND)-1) {
                                        copy_fixed(msg, sizeof(msg),
                                                   dirpart);
                                        strcat(msg,
                                            " - path length is 256 bytes or more.");
                                        oar_msgbox(hMsgBoxOwner, msg,
                                            "Error", MB_ICONEXCLAMATION);
                                    }
                                    break;
                                }
                                write_folder_entry(hFile, dirpart, dirpart);
                            }
                        }
                        if (fd.dwFileAttributes &
                            FILE_ATTRIBUTE_DIRECTORY) {
                            if (IsEnableSubDir) {
                                add_folder(hMsgBoxOwner, hFile, dwExeSize,
                                           filename, (arg0[0] == 'm'),
                                           filename);
                                if ((((DWORD)g_oar_thread_flag >= 0x8000UL))) {
                                    g_oar_thread_param[4] =
                                        (ULONG_PTR)g_oar_thread_flag;
                                    FindClose(hFind);
                                    closed = 1;
                                    break;
                                }
                            }
                        } else {
                            char dirpart2[2048];
                            int p2;
                            p2 = oar_instrrev(filename, "\\");
                            copy_fixed(dirpart2, sizeof(dirpart2), filename);
                            if (p2 < (int)sizeof(dirpart2)) {
                                dirpart2[p2] = '\0';
                            } else {
                                dirpart2[0] = '\0';
                            }
                            add_file(hMsgBoxOwner, hFile, dwExeSize,
                                     filename, (arg0[0] == 'm'), dirpart2);
                            if ((((DWORD)g_oar_thread_flag >= 0x8000UL))) {
                                g_oar_thread_param[4] =
                                    (ULONG_PTR)g_oar_thread_flag;
                                FindClose(hFind);
                                closed = 1;
                                break;
                            }
                        }
                    }
                } while (FindNextFileA(hFind, &fd));
                if (!closed) FindClose(hFind);
            }
        }
        if (IsVisibleProgress == 1) del_wnd(g_oar_progress);
        CloseHandle(hFile);
        g_oar_extract_info.llFileSize = 0;
        g_oar_extract_info.llWriteSize = 0;
        g_oar_extract_info.llCompressedSize = 0;
        copy_fixed(g_oar_extract_info.szSourceFileName, 513, pl.v[l]);
        g_oar_extract_info.szDestFileName[0] = '\0';
        if (oar_send_arc_message(2)) g_oar_thread_flag = OAR_ERROR_USER_CANCEL;
        if ((((DWORD)g_oar_thread_flag >= 0x8000UL))) {
            g_oar_thread_param[4] = (ULONG_PTR)g_oar_thread_flag;
        }
        params_free(&pl);
        return;
    }

    if (strcmp(arg0, "e") == 0 || strcmp(arg0, "x") == 0) {
        j = 1;
        while (j <= i && (pl.v[j][0] == '-' || oar_end_yen(pl.v[j]))) {
            if (ci_strncmp(pl.v[j], "-p", 2) == 0) {
                unsigned char c;
                c = (unsigned char)pl.v[j][2];
                if (c == '+' || c == '1' || c == 0) IsSearchAllPath = 1;
                else IsSearchAllPath = 0;
            } else if (ci_strncmp(pl.v[j], "-n", 2) == 0) {
                unsigned char c;
                c = (unsigned char)pl.v[j][2];
                if (c == '+' || c == '1' || c == 0) IsVisibleProgress = 0;
                else if (c == '2') IsVisibleProgress = 2;
                else IsVisibleProgress = 1;
            } else if (ci_strncmp(pl.v[j], "-i", 2) == 0) {
                unsigned char c;
                c = (unsigned char)pl.v[j][2];
                if (c == '+' || c == '1' || c == 0) IsVisibleMessage = 0;
                else IsVisibleMessage = 1;
            }
            j++;
        }
        g_oar_thread_param[5] = (ULONG_PTR)IsVisibleProgress;
        if (j > i) {
            g_oar_thread_param[4] = OAR_ERROR_COMMAND_NAME;
            params_free(&pl);
            return;
        }
        dwExeSize = (DWORD)oar_check_archive2(pl.v[j], OAR_CHECKARCHIVE_BASIC);
        hFile = CreateFileA(pl.v[j], GENERIC_READ, 0, NULL,
                            OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, NULL);
        if (hFile == INVALID_HANDLE_VALUE) {
            g_oar_thread_param[4] = OAR_ERROR_ARC_FILE_OPEN;
            params_free(&pl);
            return;
        }
        l = j;
        j++;
        if (j <= i && is_directory_arg(pl.v[j])) {
            DWORD err;
            if (!SetCurrentDirectoryA(pl.v[j])) {
                err = GetLastError();
                if (err == 2) {
                    char tmp[1024];
                    copy_fixed(tmp, sizeof(tmp), pl.v[j]);
                    if (g_oar_cli_mode && !oar_end_yen(tmp)) {
                        if (strlen(tmp) + 2 < sizeof(tmp)) strcat(tmp, "\\");
                    }
                    MakeSureDirectoryPathExists(tmp);
                    if (!SetCurrentDirectoryA(pl.v[j]) &&
                        g_oar_cli_mode) {
                        /* also try the slash-terminated version */
                        SetCurrentDirectoryA(tmp);
                    }
                } else if (err == 161) {
                    g_oar_thread_param[4] = OAR_ERROR_MAKEDIRECTORY;
                    CloseHandle(hFile);
                    params_free(&pl);
                    return;
                }
            }
            j++;
        }
        g_oar_extract_info.llFileSize = 0;
        g_oar_extract_info.llWriteSize = 0;
        g_oar_extract_info.llCompressedSize = 0;
        copy_fixed(g_oar_extract_info.szSourceFileName, 513, pl.v[l]);
        g_oar_extract_info.szDestFileName[0] = '\0';
        if (oar_send_arc_message(3)) g_oar_thread_flag = OAR_ERROR_USER_CANCEL;
        if (IsVisibleProgress == 1 && !g_oar_headless) {
            create_dlg(hWnd);
            hMsgBoxOwner = g_oar_progress;
        } else {
            hMsgBoxOwner = hWnd;
        }
        if (g_oar_headless || !IsVisibleMessage) hMsgBoxOwner = (HWND)-1;

        oar_set_file_pointer64(hFile, (LONGLONG)dwExeSize, FILE_BEGIN);
        do {
            fileLen = 0;
            read_exact_or_short(hFile, &fileLen, 1, &dummy);
            if (dummy == 0) break;
            buffer = (char *)calloc((size_t)fileLen + 1, 1);
            if (!buffer) break;
            read_exact_or_short(hFile, buffer, fileLen, &dummy);
            if (j > i) {
                i = j;
                params_push_copy(&pl, "*");
            }
            for (k = j; k <= i; k++) {
                if (strcmp(pl.v[k], "*.*") == 0) {
                    free(pl.v[k]);
                    pl.v[k] = xstrdup("*");
                }
                ret = 0;
                if (IsSearchAllPath) {
                    if (oar_str_match(pl.v[k], buffer)) {
                        oar_set_file_pointer64(hFile,
                            -(LONGLONG)fileLen - 1, FILE_CURRENT);
                        if (strlen(pl.v[k]) ==
                            (size_t)oar_instrrev(pl.v[k], "\\") ||
                            arg0[0] == 'x') {
                            melt_file(hMsgBoxOwner, hFile, "", 0);
                        } else {
                            melt_file(hMsgBoxOwner, hFile, "",
                                oar_instrrev(buffer, "\\"));
                        }
                        ret = 1;
                    } else {
                        ret = 0;
                    }
                } else {
                    copy_fixed(hit, sizeof(hit), "*");
                    if (strlen(hit) + strlen(pl.v[k]) < sizeof(hit)) {
                        strcat(hit, pl.v[k]);
                    }
                    if (oar_str_match(hit, buffer)) {
                        int skip;
                        oar_set_file_pointer64(hFile,
                            -(LONGLONG)fileLen - 1, FILE_CURRENT);
                        skip = oar_instrrev(buffer, "\\");
                        if (arg0[0] != 'e') skip = 0;
                        melt_file(hMsgBoxOwner, hFile, "", skip);
                        ret = 1;
                    } else {
                        ret = 0;
                    }
                }
                if (ret) break;
                if ((((DWORD)g_oar_thread_flag >= 0x8000UL))) break;
            }
            if (ret == 0) {
                oar_set_file_pointer64(hFile, 30, FILE_CURRENT);
                compSize = 0;
                read_exact_or_short(hFile, &compSize, 4, &dummy);
                oar_set_file_pointer64(hFile, (LONGLONG)compSize,
                                       FILE_CURRENT);
            }
            free(buffer);
            if ((((DWORD)g_oar_thread_flag >= 0x8000UL))) break;
        } while (1);

        if (IsVisibleProgress == 1) del_wnd(g_oar_progress);
        CloseHandle(hFile);
        g_oar_extract_info.llFileSize = 0;
        g_oar_extract_info.llWriteSize = 0;
        g_oar_extract_info.llCompressedSize = 0;
        copy_fixed(g_oar_extract_info.szSourceFileName, 513, pl.v[l]);
        g_oar_extract_info.szDestFileName[0] = '\0';
        if (oar_send_arc_message(2)) g_oar_thread_flag = OAR_ERROR_USER_CANCEL;
        if ((((DWORD)g_oar_thread_flag >= 0x8000UL))) {
            g_oar_thread_param[4] = (ULONG_PTR)g_oar_thread_flag;
        }
        params_free(&pl);
        return;
    }

    if (strcmp(arg0, "d") == 0) {
        j = 1;
        while (j <= i && (pl.v[j][0] == '-' || oar_end_yen(pl.v[j]))) {
            if (ci_strncmp(pl.v[j], "-p", 2) == 0) {
                unsigned char c;
                c = (unsigned char)pl.v[j][2];
                if (c == '+' || c == 0) IsSearchAllPath = 1;
                else IsSearchAllPath = 0;
            }
            j++;
        }
        g_oar_thread_param[5] = 1;
        if (j > i) {
            g_oar_thread_param[4] = OAR_ERROR_COMMAND_NAME;
            params_free(&pl);
            return;
        }
        dwExeSize = (DWORD)oar_check_archive2(pl.v[j], OAR_CHECKARCHIVE_BASIC);
        ret = GetFileAttributesA(pl.v[j]);
        if (ret != 0xFFFFFFFFUL && (ret & FILE_ATTRIBUTE_READONLY)) {
            g_oar_thread_param[4] = OAR_ERROR_ARC_READ_ONLY;
            params_free(&pl);
            return;
        }
        hFile = CreateFileA(pl.v[j], GENERIC_READ | GENERIC_WRITE, 0, NULL,
                            OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, NULL);
        if (hFile == INVALID_HANDLE_VALUE) {
            g_oar_thread_param[4] = OAR_ERROR_ARC_FILE_OPEN;
            params_free(&pl);
            return;
        }
        j++;
        oar_set_file_pointer64(hFile, (LONGLONG)dwExeSize, FILE_BEGIN);
        do {
            fileLen = 0;
            read_exact_or_short(hFile, &fileLen, 1, &dummy);
            if (dummy == 0) break;
            buffer = (char *)calloc((size_t)fileLen + 1, 1);
            if (!buffer) break;
            read_exact_or_short(hFile, buffer, fileLen, &dummy);
            ret = 0;
            for (k = j; k <= i; k++) {
                char *pat;
                const char *basep;
                if (strcmp(pl.v[k], "*.*") == 0) {
                    free(pl.v[k]);
                    pl.v[k] = xstrdup("*");
                }
                pat = pl.v[k];
                basep = buffer + oar_instrrev(buffer, "\\");
                if (strchr(pat, '\\')) {
                    if (strlen(pat) >= 3 && pat[1] == ':' &&
                        pat[2] == '\\') {
                        ret = 0;
                    } else if (oar_end_yen(pat)) {
                        copy_fixed(hit, sizeof(hit), "*");
                        strcat(hit, pat);
                        strcat(hit, "*");
                        ret = (DWORD)oar_str_match(hit, buffer);
                    } else {
                        if (IsSearchAllPath)
                            ret = (DWORD)oar_str_match(pat, buffer);
                        else
                            ret = (DWORD)oar_str_match(pat, basep);
                    }
                } else {
                    if (IsSearchAllPath)
                        ret = (DWORD)oar_str_match(pat, buffer);
                    else
                        ret = (DWORD)oar_str_match(pat, basep);
                }
                if (ret) break;
            }
            if (ret) {
                oar_set_file_pointer64(hFile, -(LONGLONG)fileLen - 1,
                                       FILE_CURRENT);
                remove_file(hFile);
            } else {
                oar_set_file_pointer64(hFile, 30, FILE_CURRENT);
                compSize = 0;
                read_exact_or_short(hFile, &compSize, 4, &dummy);
                oar_set_file_pointer64(hFile, (LONGLONG)compSize,
                                       FILE_CURRENT);
            }
            free(buffer);
        } while (1);
        CloseHandle(hFile);
        params_free(&pl);
        return;
    }

    if (strcmp(arg0, "l") == 0) {
        j = 1;
        while (j <= i && (pl.v[j][0] == '-' || oar_end_yen(pl.v[j]))) {
            if (ci_strncmp(pl.v[j], "-p", 2) == 0) {
                unsigned char c;
                c = (unsigned char)pl.v[j][2];
                if (c == '+' || c == 0) IsSearchAllPath = 1;
                else IsSearchAllPath = 0;
            }
            j++;
        }
        g_oar_thread_param[5] = 1;
        if (j > i) {
            g_oar_thread_param[4] = OAR_ERROR_COMMAND_NAME;
            params_free(&pl);
            return;
        }
        dwExeSize = (DWORD)oar_check_archive2(pl.v[j], OAR_CHECKARCHIVE_BASIC);
        hFile = CreateFileA(pl.v[j], GENERIC_READ, 0, NULL,
                            OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, NULL);
        if (hFile == INVALID_HANDLE_VALUE) {
            g_oar_thread_param[4] = OAR_ERROR_ARC_FILE_OPEN;
            params_free(&pl);
            return;
        }
        memset(pathbuf, 0, sizeof(pathbuf));
        if (oar_instr2(1, pl.v[j], ":\\") != 0) {
            copy_fixed(pathbuf, sizeof(pathbuf), pl.v[j]);
        } else {
            GetCurrentDirectoryA(MAX_PATH, pathbuf);
            if (strlen(pathbuf) + strlen(pl.v[j]) < sizeof(pathbuf)) {
                strcat(pathbuf, pl.v[j]);
            }
        }
        j++;
        dwWrittenSize = 0;
        append_out(szOutput, dwSize, &dwWrittenSize,
                   "\r\nListing of Archive: ");
        append_out(szOutput, dwSize, &dwWrittenSize, pathbuf);
        append_out(szOutput, dwSize, &dwWrittenSize, "\r\n\r\n");
        append_out(szOutput, dwSize, &dwWrittenSize,
            "  Name          Original    Packed  Ratio   Date     Time   Attr\r\n");
        append_out(szOutput, dwSize, &dwWrittenSize,
            "--------------  --------  -------- ------ -------- -------- ----\r\n");
        oar_set_file_pointer64(hFile, (LONGLONG)dwExeSize, FILE_BEGIN);
        listCount = 0;
        listOriginal = 0;
        listCompressed = 0;
        do {
            BYTE header[34];
            DWORD origSize;
            DWORD compSz;
            WORD wAttr;
            FILETIME ftWrite;
            SYSTEMTIME st;
            long rateInt;
            char numbuf[128];
            char attrbuf[5];

            fileLen = 0;
            read_exact_or_short(hFile, &fileLen, 1, &dummy);
            if (dummy == 0) break;
            buffer = (char *)calloc((size_t)fileLen + 1, 1);
            if (!buffer) break;
            read_exact_or_short(hFile, buffer, fileLen, &dummy);
            if (j > i) {
                i = j;
                params_push_copy(&pl, "*");
            }
            ret = 0;
            for (k = j; k <= i; k++) {
                char *pat;
                const char *basep;
                if (strcmp(pl.v[k], "*.*") == 0) {
                    free(pl.v[k]);
                    pl.v[k] = xstrdup("*");
                }
                pat = pl.v[k];
                basep = buffer + oar_instrrev(buffer, "\\");
                if (strchr(pat, '\\')) {
                    if (!oar_end_yen(pat)) {
                        if (IsSearchAllPath)
                            ret = (DWORD)oar_str_match(pat, buffer);
                        else
                            ret = (DWORD)oar_str_match(pat, basep);
                    } else {
                        ret = 0;
                    }
                } else {
                    if (IsSearchAllPath)
                        ret = (DWORD)oar_str_match(pat, buffer);
                    else
                        ret = (DWORD)oar_str_match(pat, basep);
                }
                if (ret) break;
            }
            if (ret) {
                append_out(szOutput, dwSize, &dwWrittenSize, buffer);
                append_out(szOutput, dwSize, &dwWrittenSize,
                           "\r\n              ");
                memset(header, 0, sizeof(header));
                read_exact_or_short(hFile, header, 34, &dummy);
                memcpy(&ftWrite, header + 16, sizeof(FILETIME));
                wAttr = (WORD)(header[24] | ((WORD)header[25] << 8));
                origSize = (DWORD)header[26] |
                    ((DWORD)header[27] << 8) |
                    ((DWORD)header[28] << 16) |
                    ((DWORD)header[29] << 24);
                compSz = (DWORD)header[30] |
                    ((DWORD)header[31] << 8) |
                    ((DWORD)header[32] << 16) |
                    ((DWORD)header[33] << 24);
                oar_set_file_pointer64(hFile, (LONGLONG)compSz, FILE_CURRENT);
                if (origSize != 0) {
                    rate = (double)compSz / (double)origSize;
                } else {
                    rate = 0.0;
                }
                if (((long)(rate * 10000.0) % 10) >= 5) {
                    rate += 0.001;
                }
                memset(&st, 0, sizeof(st));
                FileTimeToSystemTime(&ftWrite, &st);
                rateInt = (long)(rate * 100.0);
                sprintf(numbuf,
                    "%10u%10u%4ld.%ld%% %02u-%02u-%02u %02u:%02u:%02u ",
                    (unsigned)origSize, (unsigned)compSz, rateInt,
                    ((long)(rate * 1000.0)) % 10,
                    (unsigned)(st.wYear % 100), (unsigned)st.wMonth,
                    (unsigned)st.wDay, (unsigned)st.wHour, (unsigned)st.wMinute,
                    (unsigned)st.wSecond);
                append_out(szOutput, dwSize, &dwWrittenSize, numbuf);
                oar_attr_to_string(wAttr, attrbuf);
                append_out(szOutput, dwSize, &dwWrittenSize, attrbuf);
                append_out(szOutput, dwSize, &dwWrittenSize, "\r\n");
                listCount++;
                listOriginal += origSize;
                listCompressed += compSz;
            } else {
                oar_set_file_pointer64(hFile, 30, FILE_CURRENT);
                compSize = 0;
                read_exact_or_short(hFile, &compSize, 4, &dummy);
                oar_set_file_pointer64(hFile, (LONGLONG)compSize,
                                       FILE_CURRENT);
            }
            free(buffer);
        } while (1);
        append_out(szOutput, dwSize, &dwWrittenSize,
            "--------------  --------  -------- ------ -------- -------- ----\r\n");
        if (listOriginal != 0) {
            rate = (double)listCompressed / (double)listOriginal;
        } else {
            rate = 0.0;
        }
        if (((long)(rate * 10000.0) % 10) >= 5) rate += 0.001;
        {
            FILETIME ft[2];
            SYSTEMTIME st;
            char footer[160];
            memset(ft, 0, sizeof(ft));
            memset(&st, 0, sizeof(st));
            GetFileTime(hFile, NULL, NULL, &ft[0]);
            FileTimeToLocalFileTime(&ft[0], &ft[1]);
            FileTimeToSystemTime(&ft[1], &st);
            sprintf(footer,
                "%6u files  %10u%10u%4ld.%ld%% %02u-%02u-%02u %02u:%02u:%02u\r\n\r\n",
                (unsigned)listCount, (unsigned)listOriginal,
                (unsigned)listCompressed, (long)(rate * 100.0),
                ((long)(rate * 1000.0)) % 10,
                (unsigned)(st.wYear % 100), (unsigned)st.wMonth,
                (unsigned)st.wDay, (unsigned)st.wHour, (unsigned)st.wMinute,
                (unsigned)st.wSecond);
            append_out(szOutput, dwSize, &dwWrittenSize, footer);
        }
        g_oar_thread_param[4] = (ULONG_PTR)dwWrittenSize;
        CloseHandle(hFile);
        params_free(&pl);
        return;
    }

    if (strcmp(arg0, "n") == 0) {
        j = 1;
        while (j <= i && (pl.v[j][0] == '-' || oar_end_yen(pl.v[j]))) {
            if (ci_strncmp(pl.v[j], "-p", 2) == 0) {
                unsigned char c;
                c = (unsigned char)pl.v[j][2];
                if (c == '+' || c == 0) IsSearchAllPath = 1;
                else IsSearchAllPath = 0;
            }
            j++;
        }
        g_oar_thread_param[5] = 1;
        if (j > i) {
            g_oar_thread_param[4] = OAR_ERROR_COMMAND_NAME;
            params_free(&pl);
            return;
        }
        dwExeSize = (DWORD)oar_check_archive2(pl.v[j], OAR_CHECKARCHIVE_BASIC);
        ret = GetFileAttributesA(pl.v[j]);
        if (ret != 0xFFFFFFFFUL && (ret & FILE_ATTRIBUTE_READONLY)) {
            g_oar_thread_param[4] = OAR_ERROR_ARC_READ_ONLY;
            params_free(&pl);
            return;
        }
        hFile = CreateFileA(pl.v[j], GENERIC_READ | GENERIC_WRITE, 0, NULL,
                            OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, NULL);
        if (hFile == INVALID_HANDLE_VALUE) {
            g_oar_thread_param[4] = OAR_ERROR_ARC_FILE_OPEN;
            params_free(&pl);
            return;
        }
        j++;
        oar_set_file_pointer64(hFile, (LONGLONG)dwExeSize, FILE_BEGIN);
        do {
            ULONGLONG entryStart;
            int changed;
            fileLen = 0;
            read_exact_or_short(hFile, &fileLen, 1, &dummy);
            if (dummy == 0) break;
            buffer = (char *)calloc((size_t)fileLen + 1, 1);
            if (!buffer) break;
            read_exact_or_short(hFile, buffer, fileLen, &dummy);
            entryStart = oar_set_file_pointer64(hFile, 0, FILE_CURRENT) -
                         (ULONGLONG)fileLen - (ULONGLONG)1;
            changed = 0;
            if (!oar_end_yen(buffer)) {
                ret = 0;
                for (k = j; k <= i; k++) {
                    char *pat;
                    const char *basep;
                    if (strcmp(pl.v[k], "*.*") == 0) {
                        free(pl.v[k]);
                        pl.v[k] = xstrdup("*");
                    }
                    pat = pl.v[k];
                    basep = buffer + oar_instrrev(buffer, "\\");
                    if (strchr(pat, '\\')) {
                        if (!oar_end_yen(pat)) {
                            if (IsSearchAllPath)
                                ret = (DWORD)oar_str_match(pat, buffer);
                            else
                                ret = (DWORD)oar_str_match(pat, basep);
                        } else {
                            ret = 0;
                        }
                    } else {
                        if (IsSearchAllPath)
                            ret = (DWORD)oar_str_match(pat, buffer);
                        else
                            ret = (DWORD)oar_str_match(pat, basep);
                    }
                    if (ret) break;
                }
                if (ret) {
                    int d3;
                    int oldLen;
                    int newLen;
                    char newName[512];
                    if (!g_oar_headless) {
                        EnableWindow(hWnd, FALSE);
                        create_name_dlg(hWnd);
                        SetDlgItemTextA(g_oar_progress, STATIC1, buffer);
                        d3 = oar_instrrev(buffer, "\\");
                        SetDlgItemTextA(g_oar_progress, EDIT_BOX1,
                                        buffer + d3);
                        SendDlgItemMessageA(g_oar_progress, EDIT_BOX1,
                                            EM_SETLIMITTEXT, 255 - d3, 0);
                        SetFocus(GetDlgItem(g_oar_progress, EDIT_BOX1));
                        SendDlgItemMessageA(g_oar_progress, EDIT_BOX1,
                                            EM_SETSEL, 0, fileLen - d3);
                        while (IsWindow(g_oar_progress)) {
                            do_events();
                            Sleep(1);
                        }
                    } else {
                        create_name_dlg(hWnd);
                        d3 = oar_instrrev(buffer, "\\");
                    }
                    newName[0] = '\0';
                    if (g_oar_named_ret[0] != '\0') {
                        copy_fixed(newName, sizeof(newName),
                                   g_oar_named_ret);
                        oldLen = (int)fileLen;
                        newLen = d3 + (int)strlen(newName);
                        if (newLen > 255) newLen = 255;
                        if (oldLen != newLen) {
                            ULONGLONG oldDataPos;
                            oldDataPos = entryStart + 1 +
                                         (ULONGLONG)oldLen;
                            move_disk_data(hFile, oldDataPos +
                                           (ULONGLONG)newLen -
                                           (ULONGLONG)oldLen, oldDataPos);
                            if (newLen < oldLen) {
                                oar_set_file_pointer64(hFile,
                                    (LONGLONG)(oar_get_file_size64(hFile) -
                                    (ULONGLONG)(oldLen - newLen)),
                                    FILE_BEGIN);
                                SetEndOfFile(hFile);
                            }
                        }
                        oar_set_file_pointer64(hFile,
                            (LONGLONG)entryStart, FILE_BEGIN);
                        {
                            BYTE nlb;
                            DWORD dd;
                            nlb = (BYTE)newLen;
                            write_bytes(hFile, &nlb, 1, &dd);
                        }
                        if (d3 > 0) {
                            write_bytes(hFile, buffer, (DWORD)d3, &dummy);
                        }
                        write_bytes(hFile, newName,
                                    (DWORD)strlen(newName), &dummy);
                        oar_set_file_pointer64(hFile,
                            (LONGLONG)entryStart + 1 + newLen, FILE_BEGIN);
                        changed = 1;
                    }
                }
            }
            if (!changed) {
                oar_set_file_pointer64(hFile, (LONGLONG)entryStart + 1 +
                                       fileLen, FILE_BEGIN);
            }
            oar_set_file_pointer64(hFile, 30, FILE_CURRENT);
            compSize = 0;
            read_exact_or_short(hFile, &compSize, 4, &dummy);
            oar_set_file_pointer64(hFile, (LONGLONG)compSize, FILE_CURRENT);
            free(buffer);
        } while (1);
        CloseHandle(hFile);
        params_free(&pl);
        return;
    }

    if (strcmp(arg0, "s") == 0) {
        int sfxType;
        DWORD sfxTypeD;
        HRSRC hRes;
        DWORD resSize;
        HGLOBAL hResData;
        LPVOID pRes;
        HANDLE hFile2;
        BYTE *copybuf;
        DWORD rd;
        DWORD wd;
        j = 1;
        sfxType = -1;
        while (j <= i && (pl.v[j][0] == '-' || oar_end_yen(pl.v[j]))) {
            if (ci_strncmp(pl.v[j], "-g", 2) == 0) {
                sfxType = 0;
            } else if (ci_strncmp(pl.v[j], "-c", 2) == 0) {
                if (sfxType == -1) sfxType = 1;
            }
            j++;
        }
        if (sfxType == -1) sfxType = 0;
        sfxTypeD = (DWORD)sfxType;
        g_oar_thread_param[5] = 1;
        if (j > i) {
            g_oar_thread_param[4] = OAR_ERROR_COMMAND_NAME;
            params_free(&pl);
            return;
        }
        dwExeSize = (DWORD)oar_check_archive2(pl.v[j], OAR_CHECKARCHIVE_BASIC);
        if (dwExeSize != 0) {
            g_oar_thread_param[4] = OAR_ERROR_FILE_STYLE;
            params_free(&pl);
            return;
        }
        hFile = CreateFileA(pl.v[j], GENERIC_READ, 0, NULL,
                            OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, NULL);
        if (hFile == INVALID_HANDLE_VALUE) {
            g_oar_thread_param[4] = OAR_ERROR_ARC_FILE_OPEN;
            params_free(&pl);
            return;
        }
        j++;
        k = j;
        if (j <= i && is_directory_arg(pl.v[j])) {
            DWORD err;
            if (!SetCurrentDirectoryA(pl.v[j])) {
                err = GetLastError();
                if (err == 2) {
                    char tmp[1024];
                    copy_fixed(tmp, sizeof(tmp), pl.v[j]);
                    if (g_oar_cli_mode && !oar_end_yen(tmp)) {
                        if (strlen(tmp) + 2 < sizeof(tmp)) strcat(tmp, "\\");
                    }
                    MakeSureDirectoryPathExists(tmp);
                    if (!SetCurrentDirectoryA(pl.v[j]) && g_oar_cli_mode) {
                        SetCurrentDirectoryA(tmp);
                    }
                } else if (err == 161) {
                    g_oar_thread_param[4] = OAR_ERROR_MAKEDIRECTORY;
                    CloseHandle(hFile);
                    params_free(&pl);
                    return;
                }
            }
            j++;
        }
        if (j > i) {
            char newname[2048];
            int pos;
            int pos2;
            pos = oar_instrrev(pl.v[k - 1], ".");
            pos2 = oar_instrrev(pl.v[k - 1], "\\");
            if (pos == 0 || pos < pos2) {
                copy_fixed(newname, sizeof(newname), pl.v[k - 1]);
                if (strlen(newname) + 4 < sizeof(newname)) {
                    strcat(newname, ".exe");
                }
            } else {
                copy_fixed(newname, sizeof(newname), pl.v[k - 1]);
                newname[pos] = '\0';
                if (strlen(newname) + 3 < sizeof(newname)) {
                    strcat(newname, "exe");
                }
            }
            if (j != k) {
                int ppos;
                ppos = oar_instrrev(newname, "\\");
                if (ppos > 0) {
                    memmove(newname, newname + ppos,
                            strlen(newname + ppos) + 1);
                }
            }
            params_push_copy(&pl, newname);
            i = pl.count - 1;
        }
        if (!oar_is_enable_filename(pl.v[j])) {
            CloseHandle(hFile);
            g_oar_thread_param[4] = OAR_ERROR_FILE_OPEN;
            params_free(&pl);
            return;
        }
        if (GetFileAttributesA(pl.v[j]) != INVALID_FILE_ATTRIBUTES) {
            char dirbuf[2048];
            int ans;
            copy_fixed(dirbuf, sizeof(dirbuf), pl.v[j]);
            if (oar_instr2(1, dirbuf, ":\\") == 0) {
                char cur[MAX_PATH + 2];
                GetCurrentDirectoryA(MAX_PATH, cur);
                if (!oar_end_yen(cur)) strcat(cur, "\\");
                strcat(cur, dirbuf);
                copy_fixed(dirbuf, sizeof(dirbuf), cur);
            }
            strcat(dirbuf, " already exists. Overwrite?");
            ans = oar_msgbox(hWnd, dirbuf, "Confirm",
                MB_ICONEXCLAMATION | MB_YESNO | MB_DEFBUTTON2);
            if (ans == IDNO) {
                CloseHandle(hFile);
                g_oar_thread_param[4] = OAR_ERROR_USER_CANCEL;
                params_free(&pl);
                return;
            }
        }
        hFile2 = CreateFileA(pl.v[j], GENERIC_WRITE, 0, NULL,
                             CREATE_ALWAYS, FILE_FLAG_SEQUENTIAL_SCAN, NULL);
        if (hFile2 == INVALID_HANDLE_VALUE) {
            CloseHandle(hFile);
            g_oar_thread_param[4] = OAR_ERROR_FILE_OPEN;
            params_free(&pl);
            return;
        }
        oar_set_file_pointer64(hFile, 0, FILE_BEGIN);
        oar_set_file_pointer64(hFile2, 0, FILE_BEGIN);
        hRes = FindResourceA(g_oar_h_dll,
                             (LPCSTR)(ULONG_PTR)(sfxTypeD + 1), "SFX");
        resSize = 0;
        pRes = NULL;
        hResData = NULL;
        if (hRes) {
            resSize = SizeofResource(g_oar_h_dll, hRes);
            hResData = LoadResource(g_oar_h_dll, hRes);
            pRes = hResData ? LockResource(hResData) : NULL;
        }
        if (pRes && resSize) {
            write_bytes(hFile2, pRes, resSize, &dummy);
        }
        copybuf = (BYTE *)malloc(0x100000);
        if (copybuf) {
            do {
                read_exact_or_short(hFile, copybuf, 0x100000, &rd);
                write_bytes(hFile2, copybuf, rd, &wd);
            } while (rd == 0x100000);
            free(copybuf);
        }
        if (hResData) FreeResource(hResData);
        CloseHandle(hFile);
        CloseHandle(hFile2);
        params_free(&pl);
        return;
    }

    g_oar_thread_param[5] = 1;
    g_oar_thread_param[4] = OAR_ERROR_COMMAND_NAME;
    params_free(&pl);
    return;
}

/* ------------------------------------------------------------------ */
/* Thread entry and Oar() API                                         */
/* ------------------------------------------------------------------ */

typedef struct OarWorkerArgs {
    const char *cmdline;
    char *output;
    DWORD outsize;
    HWND hwnd;
} OarWorkerArgs;

static OarWorkerArgs g_oar_worker_args;

static DWORD WINAPI oar_worker_proc(LPVOID p)
{
    OarWorkerArgs *a;
    a = (OarWorkerArgs *)p;
    process_command(a->cmdline, a->output, a->outsize, a->hwnd);
    g_oar_is_running = 0;
    return 0;
}

int __stdcall Oar(HWND hWnd, const char *szCmdLine, char *szOutput,
                  DWORD dwSize)
{
    DWORD tid;
    if (g_oar_is_running) return (int)OAR_ERROR_ALREADY_RUNNING;
    g_oar_is_running = 1;
    if (!IsWindow(hWnd)) hWnd = NULL;
    g_oar_thread_param[0] = (ULONG_PTR)hWnd;
    g_oar_thread_param[1] = (ULONG_PTR)szCmdLine;
    g_oar_thread_param[2] = (ULONG_PTR)szOutput;
    g_oar_thread_param[3] = (ULONG_PTR)dwSize;
    g_oar_thread_param[4] = 0;
    g_oar_thread_param[5] = (ULONG_PTR)-1;
    g_oar_worker_args.cmdline = szCmdLine;
    g_oar_worker_args.output = szOutput;
    g_oar_worker_args.outsize = dwSize;
    g_oar_worker_args.hwnd = hWnd;
    g_oar_main_thread = CreateThread(NULL, 0, oar_worker_proc,
                                     &g_oar_worker_args, 0, &tid);
    if (!g_oar_main_thread) {
        /* Fallback: run synchronously */
        process_command(szCmdLine, szOutput, dwSize, hWnd);
        g_oar_is_running = 0;
        return (int)g_oar_thread_param[4];
    }
    SetThreadPriority(g_oar_main_thread, g_oar_thread_priority);
    while (g_oar_thread_param[5] == (ULONG_PTR)-1) {
        Sleep(1);
    }
    if (g_oar_thread_param[5] != 2) {
        while (g_oar_is_running) {
            Sleep(1);
            do_events();
        }
        return (int)g_oar_thread_param[4];
    }
    return 0;
}

int __stdcall OarRun(HWND hWnd, HINSTANCE hInst, const char *lpszCmdLine,
                     int nCmdShow)
{
    (void)hInst;
    (void)nCmdShow;
    return Oar(hWnd, lpszCmdLine, NULL, 0);
}

int oar_command_line(const char *cmdline, char *output, DWORD outsize)
{
    g_oar_is_running = 1;
    g_oar_thread_param[4] = 0;
    g_oar_thread_param[5] = 0;
    process_command(cmdline, output, outsize, NULL);
    g_oar_is_running = 0;
    return (int)g_oar_thread_param[4];
}

/* ------------------------------------------------------------------ */
/* Common Archivers Library API functions                             */
/* ------------------------------------------------------------------ */

static void fill_individual_info(OAR_HARC *pArc, HANDLE hFile,
                                 const char *fname)
{
    INDIVIDUALINFO *info;
    WORD wAttr;
    DWORD dummy;
    double ratio;

    info = &pArc->udtIndividualInfo;
    info->szFileName[0] = '\0';
    copy_fixed(info->szFileName, sizeof(info->szFileName), fname);
    read_exact_or_short(hFile, pArc->ftFileTime, 24, &dummy);
    FileTimeToDosDateTime(&pArc->ftFileTime[2], &info->wDate, &info->wTime);
    wAttr = 0;
    read_exact_or_short(hFile, &wAttr, 2, &dummy);
    read_exact_or_short(hFile, &info->dwOriginalSize, 4, &dummy);
    read_exact_or_short(hFile, &info->dwCompressedSize, 4, &dummy);
    pArc->wAttr = wAttr;
    pArc->dwArcOriginalSize += info->dwOriginalSize;
    pArc->dwArcCompressedSize += info->dwCompressedSize;
    oar_set_file_pointer64(hFile, (LONGLONG)info->dwCompressedSize,
                           FILE_CURRENT);
    if (info->dwOriginalSize != 0) {
        ratio = (double)info->dwCompressedSize /
                (double)info->dwOriginalSize * 1000.0 + 0.5;
        info->wRatio = (WORD)(int)ratio;
    } else {
        info->wRatio = 0;
    }
    info->szAttribute[0] = '\0';
    {
        char attr[5];
        oar_attr_to_string(wAttr, attr);
        lstrcatA(info->szAttribute, attr);
    }
    info->dwCRC = 0;
    info->uFlag = 0;
    info->uOSType = 0;
    info->szMode[0] = '\0';
}

static void skip_individual_info(HANDLE hFile)
{
    DWORD dummy;
    DWORD compressed_size;
    oar_set_file_pointer64(hFile, 30, FILE_CURRENT);
    compressed_size = 0;
    read_exact_or_short(hFile, &compressed_size, 4, &dummy);
    oar_set_file_pointer64(hFile, (LONGLONG)compressed_size, FILE_CURRENT);
}

int __stdcall OarFindFirst(HARC hArc, const char *pWildName,
                           INDIVIDUALINFO *pSubInfo)
{
    OAR_HARC *pArc;
    HANDLE hFile;
    DWORD dwMode;
    BYTE fnLen;
    char fname[260];
    DWORD dummy;
    int result;
    char wild[260];
    int len;

    pArc = (OAR_HARC *)GlobalLock(hArc);
    if (!pArc) return 1;
    hFile = pArc->hFile;
    pArc->dwArcOriginalSize = 0;
    pArc->dwArcCompressedSize = 0;
    if (oar_set_file_pointer64(hFile, (LONGLONG)pArc->dwExeSize,
                               FILE_BEGIN) == (ULONGLONG)-1) {
        GlobalUnlock(hArc);
        return 1;
    }
    copy_fixed(wild, sizeof(wild), pWildName);
    len = (int)strlen(wild);
    if (len >= 256) {
        memcpy(pArc->cWildName, pWildName, 255);
        pArc->cWildName[255] = '\0';
        wild[255] = '\0';
    } else {
        memcpy(pArc->cWildName, pWildName, (size_t)len);
        pArc->cWildName[len] = '\0';
    }
    memset(&pArc->udtIndividualInfo, 0, sizeof(INDIVIDUALINFO));

    result = 0;
    for (;;) {
        fnLen = 0;
        read_exact_or_short(hFile, &fnLen, 1, &dummy);
        if (dummy != 1) {
            result = -1;
            break;
        }
        memset(fname, 0, sizeof(fname));
        read_exact_or_short(hFile, fname, fnLen, &dummy);
        dwMode = pArc->dwMode;
        if (dwMode & OAR_M_CHECK_ALL_PATH) {
            if (ci_strcmp(pWildName, fname) == 0) {
                fill_individual_info(pArc, hFile, fname);
                result = 0;
                break;
            } else {
                skip_individual_info(hFile);
            }
        } else {
            if (oar_str_match(pWildName, fname)) {
                fill_individual_info(pArc, hFile, fname);
                result = 0;
                break;
            } else {
                skip_individual_info(hFile);
            }
        }
    }
    if (pSubInfo) {
        memcpy(pSubInfo, &pArc->udtIndividualInfo, sizeof(INDIVIDUALINFO));
    }
    GlobalUnlock(hArc);
    return result;
}

int __stdcall OarFindNext(HARC hArc, INDIVIDUALINFO *pSubInfo)
{
    OAR_HARC *pArc;
    HANDLE hFile;
    DWORD dwMode;
    BYTE fnLen;
    char fname[260];
    DWORD dummy;
    int result;

    pArc = (OAR_HARC *)GlobalLock(hArc);
    if (!pArc) return 1;
    hFile = pArc->hFile;
    if (oar_set_file_pointer64(hFile, 0, FILE_CURRENT) == (ULONGLONG)-1) {
        GlobalUnlock(hArc);
        return 1;
    }
    result = 0;
    for (;;) {
        fnLen = 0;
        read_exact_or_short(hFile, &fnLen, 1, &dummy);
        if (dummy != 1) {
            result = -1;
            break;
        }
        memset(fname, 0, sizeof(fname));
        read_exact_or_short(hFile, fname, fnLen, &dummy);
        dwMode = pArc->dwMode;
        if (dwMode & OAR_M_CHECK_ALL_PATH) {
            if (ci_strcmp(pArc->cWildName, fname) == 0) {
                fill_individual_info(pArc, hFile, fname);
                result = 0;
                break;
            } else {
                skip_individual_info(hFile);
            }
        } else {
            if (oar_str_match(pArc->cWildName, fname)) {
                fill_individual_info(pArc, hFile, fname);
                result = 0;
                break;
            } else {
                skip_individual_info(hFile);
            }
        }
    }
    if (pSubInfo) {
        memcpy(pSubInfo, &pArc->udtIndividualInfo, sizeof(INDIVIDUALINFO));
    }
    GlobalUnlock(hArc);
    return result;
}

int __stdcall OarCloseArchive(HARC hArc)
{
    OAR_HARC *pArc;
    if (g_oar_is_running >= 0) return 1;
    pArc = (OAR_HARC *)GlobalLock(hArc);
    if (!pArc) return 1;
    if (!CloseHandle(pArc->hFile)) {
        return 1;
    }
    GlobalUnlock(hArc);
    GlobalFree(hArc);
    return 0;
}

HGLOBAL __stdcall OarOpenArchive(HWND hWnd, const char *pFileName,
                                 DWORD dwMode)
{
    HANDLE hFile;
    HGLOBAL hArc;
    OAR_HARC *pArc;
    if (g_oar_is_running > 0) return NULL;
    if (dwMode & (OAR_M_CHECK_ALL_PATH | OAR_M_CHECK_FILENAME_ONLY)) {
        return NULL;
    }
    (void)oar_check_archive2(pFileName, OAR_CHECKARCHIVE_BASIC);
    hFile = CreateFileA(pFileName, GENERIC_READ, 0, NULL,
                        OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, NULL);
    if (hFile == INVALID_HANDLE_VALUE) return NULL;
    g_oar_is_running = g_oar_is_running - 1;
    hArc = GlobalAlloc(GHND, sizeof(OAR_HARC));
    if (!hArc) return NULL;
    pArc = (OAR_HARC *)GlobalLock(hArc);
    if (!pArc) {
        GlobalFree(hArc);
        return NULL;
    }
    memset(pArc, 0, sizeof(OAR_HARC));
    pArc->hFile = hFile;
    pArc->dwExeSize = (DWORD)oar_get_exe_size2(hFile);
    copy_fixed(pArc->cArcName, sizeof(pArc->cArcName), pFileName);
    pArc->hWnd = hWnd;
    pArc->dwMode = dwMode;
    pArc->dwArcOriginalSize = 0;
    pArc->dwArcCompressedSize = 0;
    GlobalUnlock(hArc);
    return hArc;
}

WORD __stdcall OarGetVersion(void) { return (WORD)(g_oar_version[0] * 100 + g_oar_version[1]); }
WORD __stdcall OarGetSubVersion(void) { return (WORD)(g_oar_version[2] * 100 + g_oar_version[3]); }
WORD __stdcall OarGetBuild(void) { return g_oar_version[4]; }
WORD __stdcall OarGetCursorInterval(void) { return 80; }
int __stdcall OarSetCursorInterval(WORD Interval) { (void)Interval; return 0; }
int __stdcall OarGetBackGroundMode(void) { return 0; }
int __stdcall OarSetBackGroundMode(int bBackGroundMode) { (void)bBackGroundMode; return 0; }
int __stdcall OarGetCursorMode(void) { return 1; }
int __stdcall OarSetCursorMode(int CursorMode) { (void)CursorMode; return 0; }
int __stdcall OarGetRunning(void) { return g_oar_is_running ? 1 : 0; }
int __stdcall OarCheckArchive(const char *szFileName, int iMode)
{
    int r;
    r = oar_check_archive2(szFileName, iMode);
    return (r < 0) ? 0 : 1;
}
int __stdcall OarConfigDialog(HWND hWnd, char *szOutputBuffer, int iMode)
{
    (void)hWnd; (void)szOutputBuffer; (void)iMode;
    return 0;
}

int __stdcall OarGetFileCount(const char *pArcFile)
{
    HANDLE hFile;
    BYTE fnLen;
    DWORD compSize;
    DWORD dummy;
    int count;
    if (oar_check_archive2(pArcFile, OAR_CHECKARCHIVE_BASIC) < 0) return -1;
    hFile = CreateFileA(pArcFile, GENERIC_READ, FILE_SHARE_READ, NULL,
                        OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, NULL);
    if (hFile == INVALID_HANDLE_VALUE) return -1;
    count = 0;
    oar_set_file_pointer64(hFile, 0, FILE_BEGIN);
    for (;;) {
        fnLen = 0;
        read_exact_or_short(hFile, &fnLen, 1, &dummy);
        if (dummy != 1) break;
        oar_set_file_pointer64(hFile, (LONGLONG)fnLen + 30, FILE_CURRENT);
        compSize = 0;
        read_exact_or_short(hFile, &compSize, 4, &dummy);
        oar_set_file_pointer64(hFile, (LONGLONG)compSize, FILE_CURRENT);
        count++;
    }
    CloseHandle(hFile);
    return count;
}

int __stdcall OarGetArcFileName(HARC hArc, char *lpBuffer, int nSize)
{
    OAR_HARC *pArc;
    DWORD pos;
    pArc = (OAR_HARC *)GlobalLock(hArc);
    if (!pArc) return 1;
    if (lpBuffer && nSize > 0) lpBuffer[0] = '\0';
    pos = 0;
    if (nSize > 0) {
        append_out(lpBuffer, (DWORD)nSize, &pos, pArc->cArcName);
    }
    GlobalUnlock(hArc);
    return 0;
}

DWORD __stdcall OarGetArcFileSize(HARC hArc)
{
    OAR_HARC *pArc;
    DWORD r;
    pArc = (OAR_HARC *)GlobalLock(hArc);
    if (!pArc) return 0xFFFFFFFFUL;
    r = (DWORD)oar_get_file_size64(pArc->hFile);
    GlobalUnlock(hArc);
    return r;
}

DWORD __stdcall OarGetArcOriginalSize(HARC hArc)
{
    OAR_HARC *pArc;
    pArc = (OAR_HARC *)GlobalLock(hArc);
    if (!pArc) return 0xFFFFFFFFUL;
    { DWORD r; r = pArc->dwArcOriginalSize; GlobalUnlock(hArc); return r; }
}

DWORD __stdcall OarGetArcCompressedSize(HARC hArc)
{
    OAR_HARC *pArc;
    pArc = (OAR_HARC *)GlobalLock(hArc);
    if (!pArc) return 0xFFFFFFFFUL;
    { DWORD r; r = pArc->dwArcCompressedSize; GlobalUnlock(hArc); return r; }
}

WORD __stdcall OarGetArcRatio(HARC hArc)
{
    OAR_HARC *pArc;
    WORD r;
    pArc = (OAR_HARC *)GlobalLock(hArc);
    if (!pArc) return (WORD)0xFFFF;
    if (pArc->dwArcOriginalSize) {
        r = (WORD)(int)((double)pArc->dwArcCompressedSize /
                        (double)pArc->dwArcOriginalSize * 1000.0 + 0.5);
    } else {
        r = 0;
    }
    GlobalUnlock(hArc);
    return r;
}

WORD __stdcall OarGetArcDate(HARC hArc)
{
    OAR_HARC *pArc;
    FILETIME ft;
    WORD dosDate;
    WORD dosTime;
    pArc = (OAR_HARC *)GlobalLock(hArc);
    if (!pArc) return (WORD)0xFFFF;
    memset(&ft, 0, sizeof(ft));
    GetFileTime(pArc->hFile, NULL, NULL, &ft);
    dosDate = 0; dosTime = 0;
    FileTimeToDosDateTime(&ft, &dosDate, &dosTime);
    GlobalUnlock(hArc);
    return dosDate;
}

WORD __stdcall OarGetArcTime(HARC hArc)
{
    OAR_HARC *pArc;
    FILETIME ft;
    WORD dosDate;
    WORD dosTime;
    pArc = (OAR_HARC *)GlobalLock(hArc);
    if (!pArc) return (WORD)0xFFFF;
    memset(&ft, 0, sizeof(ft));
    GetFileTime(pArc->hFile, NULL, NULL, &ft);
    dosDate = 0; dosTime = 0;
    FileTimeToDosDateTime(&ft, &dosDate, &dosTime);
    GlobalUnlock(hArc);
    return dosTime;
}

DWORD __stdcall OarGetArcOSType(HARC hArc)
{
    (void)hArc;
    return 0xFFFFFFFFUL;
}

int __stdcall OarIsSFXFile(HARC hArc)
{
    OAR_HARC *pArc;
    int r;
    pArc = (OAR_HARC *)GlobalLock(hArc);
    if (!pArc) return -1;
    r = (pArc->dwExeSize != 0) ? 1 : 0;
    GlobalUnlock(hArc);
    return r;
}

int __stdcall OarGetFileName(HARC hArc, char *lpBuffer, int nSize)
{
    OAR_HARC *pArc;
    int len;
    pArc = (OAR_HARC *)GlobalLock(hArc);
    if (!pArc) return 1;
    len = (int)strlen(pArc->udtIndividualInfo.szFileName);
    if (lpBuffer) {
        if (nSize < len) {
            if (nSize > 0) {
                memcpy(lpBuffer, pArc->udtIndividualInfo.szFileName,
                       (size_t)nSize);
            }
        } else {
            memcpy(lpBuffer, pArc->udtIndividualInfo.szFileName,
                   (size_t)len);
            lpBuffer[len] = '\0';
        }
    }
    GlobalUnlock(hArc);
    return 0;
}

DWORD __stdcall OarGetOriginalSize(HARC hArc)
{
    OAR_HARC *pArc;
    pArc = (OAR_HARC *)GlobalLock(hArc);
    if (!pArc) return 0xFFFFFFFFUL;
    { DWORD r; r = pArc->udtIndividualInfo.dwOriginalSize; GlobalUnlock(hArc); return r; }
}

DWORD __stdcall OarGetCompressedSize(HARC hArc)
{
    OAR_HARC *pArc;
    pArc = (OAR_HARC *)GlobalLock(hArc);
    if (!pArc) return 0xFFFFFFFFUL;
    { DWORD r; r = pArc->udtIndividualInfo.dwCompressedSize; GlobalUnlock(hArc); return r; }
}

WORD __stdcall OarGetRatio(HARC hArc)
{
    OAR_HARC *pArc;
    WORD r;
    pArc = (OAR_HARC *)GlobalLock(hArc);
    if (!pArc) return (WORD)0xFFFF;
    r = pArc->udtIndividualInfo.wRatio;
    GlobalUnlock(hArc);
    return r;
}

WORD __stdcall OarGetDate(HARC hArc)
{
    OAR_HARC *pArc;
    WORD r;
    pArc = (OAR_HARC *)GlobalLock(hArc);
    if (!pArc) return (WORD)0xFFFF;
    r = pArc->udtIndividualInfo.wDate;
    GlobalUnlock(hArc);
    return r;
}

WORD __stdcall OarGetTime(HARC hArc)
{
    OAR_HARC *pArc;
    WORD r;
    pArc = (OAR_HARC *)GlobalLock(hArc);
    if (!pArc) return (WORD)0xFFFF;
    r = pArc->udtIndividualInfo.wTime;
    GlobalUnlock(hArc);
    return r;
}

int __stdcall OarGetAttribute(HARC hArc)
{
    OAR_HARC *pArc;
    pArc = (OAR_HARC *)GlobalLock(hArc);
    if (!pArc) return -1;
    return (int)pArc->wAttr;
}

int __stdcall OarSetOwnerWindowEx(HWND hWnd, LPARCHIVERPROC lpArcProc)
{
    return OarSetOwnerWindowEx64(hWnd, lpArcProc, sizeof(EXTRACTINGINFOEX));
}

int __stdcall OarKillOwnerWindowEx(HWND hWnd)
{
    return OarKillOwnerWindowEx64(hWnd);
}

int __stdcall OarSetOwnerWindowEx64(HWND hWnd, LPARCHIVERPROC lpArcProc,
                                    DWORD dwStructSize)
{
    if (g_oar_h_arc_extract_ex || !IsWindow(hWnd)) return 0;
    g_oar_h_arc_extract_ex = hWnd;
    g_oar_arc_proc = lpArcProc;
    g_oar_extract_size = dwStructSize;
    return 1;
}

int __stdcall OarKillOwnerWindowEx64(HWND hWnd)
{
    if (!g_oar_h_arc_extract_ex) return 0;
    if (hWnd != NULL && hWnd != g_oar_h_arc_extract_ex) return 0;
    g_oar_h_arc_extract_ex = NULL;
    return 1;
}

int __stdcall OarSetOwnerWindow(HWND hWnd)
{
    if (g_oar_h_arc_extract || !IsWindow(hWnd)) return 0;
    g_oar_h_arc_extract = hWnd;
    return 1;
}

int __stdcall OarClearOwnerWindow(void)
{
    if (g_oar_h_arc_extract) {
        g_oar_h_arc_extract = NULL;
        return 1;
    }
    return 0;
}

int __stdcall OarGetMethod(HARC hArc, char *lpBuffer, int nSize)
{
    (void)hArc; (void)lpBuffer; (void)nSize;
    return 1;
}

static DWORD filetime_to_unix(const FILETIME *ft)
{
    ULARGE_INTEGER u;
    ULONGLONG v;
    u.LowPart = ft->dwLowDateTime;
    u.HighPart = ft->dwHighDateTime;
    v = u.QuadPart - ((ULONGLONG)116444736 * (ULONGLONG)1000000000);
    return (DWORD)(v / (ULONGLONG)10000000);
}

DWORD __stdcall OarGetWriteTime(HARC hArc)
{
    OAR_HARC *pArc;
    DWORD r;
    pArc = (OAR_HARC *)GlobalLock(hArc);
    if (!pArc) return 0xFFFFFFFFUL;
    r = filetime_to_unix(&pArc->ftFileTime[2]);
    GlobalUnlock(hArc);
    return r;
}

DWORD __stdcall OarGetCreateTime(HARC hArc)
{
    OAR_HARC *pArc;
    DWORD r;
    pArc = (OAR_HARC *)GlobalLock(hArc);
    if (!pArc) return 0xFFFFFFFFUL;
    r = filetime_to_unix(&pArc->ftFileTime[0]);
    GlobalUnlock(hArc);
    return r;
}

DWORD __stdcall OarGetAccessTime(HARC hArc)
{
    OAR_HARC *pArc;
    DWORD r;
    pArc = (OAR_HARC *)GlobalLock(hArc);
    if (!pArc) return 0xFFFFFFFFUL;
    r = filetime_to_unix(&pArc->ftFileTime[1]);
    GlobalUnlock(hArc);
    return r;
}

BOOL __stdcall OarGetWriteTimeEx(HARC hArc, FILETIME *lpftLastWriteTime)
{
    OAR_HARC *pArc;
    pArc = (OAR_HARC *)GlobalLock(hArc);
    if (!pArc) return 0;
    memcpy(lpftLastWriteTime, &pArc->ftFileTime[2], sizeof(FILETIME));
    GlobalUnlock(hArc);
    return 1;
}

BOOL __stdcall OarGetCreateTimeEx(HARC hArc, FILETIME *lpftCreationTime)
{
    OAR_HARC *pArc;
    pArc = (OAR_HARC *)GlobalLock(hArc);
    if (!pArc) return 0;
    memcpy(lpftCreationTime, &pArc->ftFileTime[0], sizeof(FILETIME));
    GlobalUnlock(hArc);
    return 1;
}

BOOL __stdcall OarGetAccessTimeEx(HARC hArc, FILETIME *lpftLastAccessTime)
{
    OAR_HARC *pArc;
    pArc = (OAR_HARC *)GlobalLock(hArc);
    if (!pArc) return 0;
    memcpy(lpftLastAccessTime, &pArc->ftFileTime[1], sizeof(FILETIME));
    GlobalUnlock(hArc);
    return 1;
}

BOOL __stdcall OarGetArcCreateTimeEx(HARC hArc, FILETIME *lpftCreationTime)
{
    OAR_HARC *pArc;
    BOOL r;
    pArc = (OAR_HARC *)GlobalLock(hArc);
    if (!pArc) return 0;
    r = GetFileTime(pArc->hFile, lpftCreationTime, NULL, NULL);
    GlobalUnlock(hArc);
    return r;
}

BOOL __stdcall OarGetArcAccessTimeEx(HARC hArc, FILETIME *lpftLastAccessTime)
{
    OAR_HARC *pArc;
    BOOL r;
    pArc = (OAR_HARC *)GlobalLock(hArc);
    if (!pArc) return 0;
    r = GetFileTime(pArc->hFile, NULL, lpftLastAccessTime, NULL);
    GlobalUnlock(hArc);
    return r;
}

BOOL __stdcall OarGetArcWriteTimeEx(HARC hArc, FILETIME *lpftLastWriteTime)
{
    OAR_HARC *pArc;
    BOOL r;
    pArc = (OAR_HARC *)GlobalLock(hArc);
    if (!pArc) return 0;
    r = GetFileTime(pArc->hFile, NULL, NULL, lpftLastWriteTime);
    GlobalUnlock(hArc);
    return r;
}

BOOL __stdcall OarGetArcFileSizeEx(HARC hArc, LONGLONG *lpllSize)
{
    OAR_HARC *pArc;
    ULONGLONG sz;
    pArc = (OAR_HARC *)GlobalLock(hArc);
    if (!pArc) return 0;
    sz = oar_get_file_size64(pArc->hFile);
    if (sz == (ULONGLONG)-1) {
        GlobalUnlock(hArc);
        return 0;
    }
    memcpy(lpllSize, &sz, 8);
    GlobalUnlock(hArc);
    return 1;
}

BOOL __stdcall OarGetArcOriginalSizeEx(HARC hArc, LONGLONG *lpllSize)
{
    OAR_HARC *pArc;
    ULONGLONG sz;
    pArc = (OAR_HARC *)GlobalLock(hArc);
    if (!pArc) return 0;
    sz = (ULONGLONG)pArc->dwArcOriginalSize;
    memcpy(lpllSize, &sz, 8);
    GlobalUnlock(hArc);
    return 1;
}

BOOL __stdcall OarGetArcCompressedSizeEx(HARC hArc, LONGLONG *lpllSize)
{
    OAR_HARC *pArc;
    ULONGLONG sz;
    pArc = (OAR_HARC *)GlobalLock(hArc);
    if (!pArc) return 0;
    sz = (ULONGLONG)pArc->dwArcCompressedSize;
    memcpy(lpllSize, &sz, 8);
    GlobalUnlock(hArc);
    return 1;
}

DWORD __stdcall OarGetArcReadSize(HARC hArc)
{
    OAR_HARC *pArc;
    DWORD r;
    pArc = (OAR_HARC *)GlobalLock(hArc);
    if (!pArc) return 0xFFFFFFFFUL;
    r = (DWORD)oar_set_file_pointer64(pArc->hFile, 0, FILE_CURRENT);
    GlobalUnlock(hArc);
    return r;
}

BOOL __stdcall OarGetArcReadSizeEx(HARC hArc, LONGLONG *lpllSize)
{
    OAR_HARC *pArc;
    ULONGLONG sz;
    pArc = (OAR_HARC *)GlobalLock(hArc);
    if (!pArc) return 0;
    sz = oar_set_file_pointer64(pArc->hFile, 0, FILE_CURRENT);
    memcpy(lpllSize, &sz, 8);
    GlobalUnlock(hArc);
    return 1;
}

void __stdcall OarSetLangueSpecified(LANGID wLanguage)
{
    g_oar_language = wLanguage;
}
void __stdcall SetLangueSpecified(LANGID wLanguage)
{
    g_oar_language = wLanguage;
}
void __stdcall OarSetLangueJapanese(void)
{
    g_oar_language = MAKELANGID(LANG_JAPANESE, SUBLANG_DEFAULT);
}
void __stdcall SetLangueJapanese(void)
{
    g_oar_language = MAKELANGID(LANG_JAPANESE, SUBLANG_DEFAULT);
}
void __stdcall OarSetLangueEnglish(void)
{
    g_oar_language = MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US);
}
void __stdcall SetLangueEnglish(void)
{
    g_oar_language = MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US);
}

void __stdcall OarSetPriority(int nPriority)
{
    g_oar_thread_priority = nPriority;
    if (g_oar_main_thread) SetThreadPriority(g_oar_main_thread, nPriority);
    if (g_oar_sub_thread) SetThreadPriority(g_oar_sub_thread, nPriority);
}

/* ------------------------------------------------------------------ */
/* Global initialisation and DLL entry point                          */
/* ------------------------------------------------------------------ */

void oar_global_init(HINSTANCE hinst)
{
    OSVERSIONINFOA osv;
    WNDCLASSEXA wc;

    InitCommonControls();
    g_oar_is_running = 0;
    g_oar_h_arc_extract = NULL;
    g_oar_dw_arc_extract = RegisterWindowMessageA("wm_arcextract");
    memset(&osv, 0, sizeof(osv));
    osv.dwOSVersionInfoSize = sizeof(osv);
    GetVersionExA(&osv);
    if (osv.dwPlatformId == VER_PLATFORM_WIN32_WINDOWS &&
        (osv.dwMajorVersion * 100 + osv.dwMinorVersion) <= 410) {
        g_oar_is_win9x = 1;
    } else {
        g_oar_is_win9x = 0;
    }
    g_oar_font_progress = CreateFontA(-12, 0, 0, 0, FW_NORMAL, 0, 0, 0,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        DEFAULT_QUALITY, DEFAULT_PITCH | FF_SWISS, "MS PGothic");
    g_oar_3dface_brush = CreateSolidBrush(GetSysColor(COLOR_3DFACE));
    memset(&wc, 0, sizeof(wc));
    wc.cbSize = sizeof(wc);
    wc.hInstance = GetModuleHandleA(NULL);
    wc.style = CS_HREDRAW | CS_VREDRAW | CS_DBLCLKS;
    wc.hIcon = LoadIconA(NULL, (LPCSTR)IDI_APPLICATION);
    wc.hIconSm = LoadIconA(NULL, (LPCSTR)IDI_WINLOGO);
    wc.hCursor = LoadCursorA(NULL, (LPCSTR)IDC_ARROW);
    wc.lpszClassName = "NORMALDLG";
    wc.hbrBackground = g_oar_3dface_brush;
    wc.lpfnWndProc = ProgressProc;
    RegisterClassExA(&wc);
    oar_randomize();
    g_oar_h_dll = hinst;
    g_oar_main_thread = NULL;
    g_oar_sub_thread = NULL;
    g_oar_thread_priority = THREAD_PRIORITY_NORMAL;
    g_oar_language = MAKELANGID(LANG_JAPANESE, SUBLANG_DEFAULT);
    g_oar_progress = NULL;
}

void oar_set_headless(int headless) { g_oar_headless = headless; }
void oar_set_cli_mode(int cli) { g_oar_cli_mode = cli; }
void oar_set_rename_name(const char *name) { g_oar_rename_name = name; }

BOOL __stdcall DllMain(HINSTANCE hinstDLL, DWORD fdwReason, LPVOID lpReserved)
{
    (void)lpReserved;
    if (fdwReason == DLL_PROCESS_ATTACH) {
        oar_global_init(hinstDLL);
        return TRUE;
    } else if (fdwReason == DLL_PROCESS_DETACH) {
        Sleep(10);
        if (g_oar_main_thread) {
            if (WaitForSingleObject(g_oar_main_thread, 0) == WAIT_TIMEOUT) {
                g_oar_thread_flag = OAR_ERROR_USER_CANCEL;
                while (g_oar_is_running) Sleep(1);
            }
            CloseHandle(g_oar_main_thread);
            g_oar_main_thread = NULL;
        }
        if (g_oar_font_progress) DeleteObject(g_oar_font_progress);
        if (g_oar_3dface_brush) DeleteObject(g_oar_3dface_brush);
    }
    return TRUE;
}
