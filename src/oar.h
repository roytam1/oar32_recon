/*
 * oar32 - Common Archivers Library DLL reconstruction (C89)
 *
 * Public types and exported functions of the Orange Archiver (OAR32)
 * archive format.  The structures intentionally have the same layout
 * as the ActiveBasic definitions in orig/src/oar.abp.
 */
#ifndef OAR_H
#define OAR_H

#include <windows.h>

#ifndef INVALID_SET_FILE_POINTER
#define INVALID_SET_FILE_POINTER ((DWORD)0xFFFFFFFFUL)
#endif
#ifndef INVALID_FILE_ATTRIBUTES
#define INVALID_FILE_ATTRIBUTES ((DWORD)0xFFFFFFFFUL)
#endif

#ifdef __cplusplus
extern "C" {
#endif

typedef HANDLE HARC;

typedef int (__stdcall *LPARCHIVERPROC)(HWND hWnd, DWORD uMsg,
                                        DWORD nState, LPVOID lpEis);

/* Archive / API error codes (ActiveBasic HRESULT-like values) */
#define OAR_ERROR_FILE_OPEN        0x800DUL
#define OAR_ERROR_MAKEDIRECTORY    0x8012UL
#define OAR_ERROR_CANNOT_WRITE     0x8013UL
#define OAR_ERROR_ARC_FILE_OPEN    0x8018UL
#define OAR_ERROR_CANNOT_READ      0x801AUL
#define OAR_ERROR_FILE_STYLE       0x801BUL
#define OAR_ERROR_COMMAND_NAME     0x801CUL
#define OAR_ERROR_ALREADY_RUNNING  0x801FUL
#define OAR_ERROR_USER_CANCEL      0x8020UL
#define OAR_ERROR_TMP_OPEN         0x8025UL
#define OAR_ERROR_ARC_READ_ONLY    0x8027UL
#define OAR_ERROR_TMP_COPY         0x802CUL
#define OAR_ERROR_TOO_BIG          0x804AUL

#define OAR_CHECKARCHIVE_RAPID     0
#define OAR_CHECKARCHIVE_BASIC     1

#define OAR_M_CHECK_ALL_PATH       0x100UL
#define OAR_M_CHECK_FILENAME_ONLY  0x200UL

/* Archive member information (560 bytes) */
typedef struct INDIVIDUALINFO {
    DWORD dwOriginalSize;
    DWORD dwCompressedSize;
    DWORD dwCRC;
    DWORD uFlag;
    DWORD uOSType;
    WORD  wRatio;
    WORD  wDate;
    WORD  wTime;
    char  szFileName[513];
    char  dummy1[3];
    char  szAttribute[8];
    char  szMode[8];
} INDIVIDUALINFO;

/* Extraction progress information (1040 bytes) */
typedef struct EXTRACTINGINFO {
    DWORD dwFileSize;
    DWORD dwWriteSize;
    char  szSourceFileName[513];
    char  dummy1[3];
    char  szDestFileName[513];
    char  dummy[3];
} EXTRACTINGINFO;

/* Extended extraction information (1076 bytes) */
typedef struct EXTRACTINGINFOEX {
    EXTRACTINGINFO exinfo;
    DWORD dwCompressedSize;
    DWORD dwCRC;
    DWORD uOSType;
    WORD  wRatio;
    WORD  wDate;
    WORD  wTime;
    char  szAttribute[8];
    char  szMode[8];
} EXTRACTINGINFOEX;

/* 32-bit extended extraction information (2136 bytes) */
typedef struct EXTRACTINGINFOEX32 {
    DWORD dwStructSize;
    EXTRACTINGINFO exinfo;
    DWORD dwFileSize;
    DWORD dwCompressedSize;
    DWORD dwWriteSize;
    DWORD dwAttributes;
    DWORD dwCRC;
    DWORD uOSType;
    WORD  wRatio;
    FILETIME ftCreateTime;
    FILETIME ftAccessTime;
    FILETIME ftWriteTime;
    char  szMode[8];
    char  szSourceFileName[513];
    char  dummy1[3];
    char  szDestFileName[513];
    char  dummy2[3];
} EXTRACTINGINFOEX32;

/* 64-bit extended extraction information (2152 bytes) */
typedef struct EXTRACTINGINFOEX64 {
    DWORD dwStructSize;
    EXTRACTINGINFO exinfo;
    ULONGLONG llFileSize;
    ULONGLONG llCompressedSize;
    ULONGLONG llWriteSize;
    DWORD dwAttributes;
    DWORD dwCRC;
    DWORD uOSType;
    WORD  wRatio;
    FILETIME ftCreateTime;
    FILETIME ftAccessTime;
    FILETIME ftWriteTime;
    char  szMode[8];
    char  szSourceFileName[513];
    char  dummy1[3];
    char  szDestFileName[513];
    char  dummy2[3];
} EXTRACTINGINFOEX64;

/* On-disk member header is 34 bytes (Align(2)) */
#pragma pack(push, 2)
typedef struct OAR_HEADER {
    FILETIME ftCreateTime;
    FILETIME ftAccessTime;
    FILETIME ftWriteTime;
    WORD  wAttributes;
    DWORD dwOriginalSize;
    DWORD dwCompressedSize;
} OAR_HEADER;
#pragma pack(pop)

/* Opaque archive handle structure */
typedef struct OAR_HARC {
    HANDLE hFile;
    DWORD  dwExeSize;
    char   cArcName[260];
    HWND   hWnd;
    DWORD  dwMode;
    DWORD  dwArcOriginalSize;
    DWORD  dwArcCompressedSize;
    FILETIME ftFileTime[3];
    WORD   wAttr;
    char   cWildName[256];
    INDIVIDUALINFO udtIndividualInfo;
} OAR_HARC;

/* Exported Common Archivers Library API */
BOOL  __stdcall DllMain(HINSTANCE hinstDLL, DWORD fdwReason, LPVOID lpReserved);
int   __stdcall Oar(HWND hWnd, const char *szCmdLine, char *szOutput, DWORD dwSize);
int   __stdcall OarRun(HWND hWnd, HINSTANCE hInst, const char *lpszCmdLine, int nCmdShow);

WORD  __stdcall OarGetVersion(void);
WORD  __stdcall OarGetSubVersion(void);
WORD  __stdcall OarGetBuild(void);
WORD  __stdcall OarGetCursorInterval(void);
int   __stdcall OarSetCursorInterval(WORD Interval);
int   __stdcall OarGetBackGroundMode(void);
int   __stdcall OarSetBackGroundMode(int bBackGroundMode);
int   __stdcall OarGetCursorMode(void);
int   __stdcall OarSetCursorMode(int CursorMode);
int   __stdcall OarGetRunning(void);
int   __stdcall OarCheckArchive(const char *szFileName, int iMode);
int   __stdcall OarConfigDialog(HWND hWnd, char *szOutputBuffer, int iMode);
int   __stdcall OarGetFileCount(const char *pArcFile);

HARC  __stdcall OarOpenArchive(HWND hWnd, const char *pFileName, DWORD dwMode);
int   __stdcall OarCloseArchive(HARC hArc);
int   __stdcall OarFindFirst(HARC hArc, const char *pWildName, INDIVIDUALINFO *pSubInfo);
int   __stdcall OarFindNext(HARC hArc, INDIVIDUALINFO *pSubInfo);

int   __stdcall OarGetArcFileName(HARC hArc, char *lpBuffer, int nSize);
DWORD __stdcall OarGetArcFileSize(HARC hArc);
DWORD __stdcall OarGetArcOriginalSize(HARC hArc);
DWORD __stdcall OarGetArcCompressedSize(HARC hArc);
WORD  __stdcall OarGetArcRatio(HARC hArc);
WORD  __stdcall OarGetArcDate(HARC hArc);
WORD  __stdcall OarGetArcTime(HARC hArc);
DWORD __stdcall OarGetArcOSType(HARC hArc);
int   __stdcall OarIsSFXFile(HARC hArc);

int   __stdcall OarGetFileName(HARC hArc, char *lpBuffer, int nSize);
DWORD __stdcall OarGetOriginalSize(HARC hArc);
DWORD __stdcall OarGetCompressedSize(HARC hArc);
WORD  __stdcall OarGetRatio(HARC hArc);
WORD  __stdcall OarGetDate(HARC hArc);
WORD  __stdcall OarGetTime(HARC hArc);
int   __stdcall OarGetAttribute(HARC hArc);

int   __stdcall OarSetOwnerWindowEx(HWND hWnd, LPARCHIVERPROC lpArcProc);
int   __stdcall OarKillOwnerWindowEx(HWND hWnd);
int   __stdcall OarSetOwnerWindowEx64(HWND hWnd, LPARCHIVERPROC lpArcProc, DWORD dwStructSize);
int   __stdcall OarKillOwnerWindowEx64(HWND hWnd);
int   __stdcall OarSetOwnerWindow(HWND hWnd);
int   __stdcall OarClearOwnerWindow(void);

int   __stdcall OarGetMethod(HARC hArc, char *lpBuffer, int nSize);

DWORD __stdcall OarGetWriteTime(HARC hArc);
DWORD __stdcall OarGetCreateTime(HARC hArc);
DWORD __stdcall OarGetAccessTime(HARC hArc);
BOOL  __stdcall OarGetWriteTimeEx(HARC hArc, FILETIME *lpftLastWriteTime);
BOOL  __stdcall OarGetCreateTimeEx(HARC hArc, FILETIME *lpftCreationTime);
BOOL  __stdcall OarGetAccessTimeEx(HARC hArc, FILETIME *lpftLastAccessTime);
BOOL  __stdcall OarGetArcCreateTimeEx(HARC hArc, FILETIME *lpftCreationTime);
BOOL  __stdcall OarGetArcAccessTimeEx(HARC hArc, FILETIME *lpftLastAccessTime);
BOOL  __stdcall OarGetArcWriteTimeEx(HARC hArc, FILETIME *lpftLastWriteTime);

BOOL  __stdcall OarGetArcFileSizeEx(HARC hArc, LONGLONG *lpllSize);
BOOL  __stdcall OarGetArcOriginalSizeEx(HARC hArc, LONGLONG *lpllSize);
BOOL  __stdcall OarGetArcCompressedSizeEx(HARC hArc, LONGLONG *lpllSize);
DWORD __stdcall OarGetArcReadSize(HARC hArc);
BOOL  __stdcall OarGetArcReadSizeEx(HARC hArc, LONGLONG *lpllSize);

void  __stdcall OarSetLangueSpecified(LANGID wLanguage);
void  __stdcall OarSetLangueJapanese(void);
void  __stdcall OarSetLangueEnglish(void);
void  __stdcall SetLangueSpecified(LANGID wLanguage);
void  __stdcall SetLangueJapanese(void);
void  __stdcall SetLangueEnglish(void);
void  __stdcall OarSetPriority(int nPriority);

/* Internal helpers shared by the DLL and the standalone program */
void  oar_global_init(HINSTANCE hinst);
void  oar_set_headless(int headless);
void  oar_set_cli_mode(int cli);
int   oar_command_line(const char *cmdline, char *output, DWORD outsize);
void  oar_set_rename_name(const char *name);

/* Codec entry points (used by core / tests) */
int oar_rle_encode(const char *infile, const char *outfile, int n);
int oar_rle_decode(const char *infile, const char *outfile, int n);
int oar_blocksort_encode(const char *infile, const char *outfile);
int oar_blocksort_decode(const char *infile, const char *outfile);
int oar_mtf_encode(const char *infile, const char *outfile);
int oar_mtf_decode(const char *infile, const char *outfile);
int oar_coding012_encode(const char *infile, const char *outfile);
int oar_coding012_decode(const char *infile, const char *outfile, int fNewType);

extern volatile LONG g_oar_thread_flag;
extern double g_oar_thread_rate;
extern int g_oar_is_win9x;

#ifdef __cplusplus
}
#endif

#endif /* OAR_H */
