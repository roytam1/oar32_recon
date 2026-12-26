#ifndef OAR_INTERNAL_H
#define OAR_INTERNAL_H

#include "oar.h"

ULONGLONG oar_get_file_size64(HANDLE hFile);
ULONGLONG oar_set_file_pointer64(HANDLE hFile, LONGLONG llDistanceToMove,
                                 DWORD dwMoveMethod);
void  oar_randomize(void);
double oar_rnd(void);
void  oar_random_string(char *out7);

int   oar_end_yen(const char *s);
int   oar_instr2(int start, const char *buf1, const char *buf2);
int   oar_instrrev(const char *buf1, const char *buf2);
int   oar_str_match(const char *ptn, const char *str);
void  oar_attr_to_string(DWORD attr, char *out5);
int   oar_get_exe_size2(HANDLE hFile);
int   oar_get_exe_size(const char *filename);
int   oar_is_enable_filename(const char *filename);
int   oar_check_archive2(const char *filename, int imode);

/* Shared between API and command engine */
extern DWORD g_oar_dw_arc_extract;
extern HWND  g_oar_h_arc_extract;
extern HWND  g_oar_h_arc_extract_ex;
extern LPARCHIVERPROC g_oar_arc_proc;
extern DWORD g_oar_extract_size;
extern EXTRACTINGINFOEX64 g_oar_extract_info;
extern LONG  g_oar_is_running;
extern HMODULE g_oar_h_dll;
extern WORD  g_oar_language;
extern int   g_oar_headless;

int  oar_send_arc_message(int imode);

#endif
