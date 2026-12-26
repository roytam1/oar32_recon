/*
 * oar32 standalone command-line executable.
 * Uses the same command line syntax as the Oar() export:
 *   oar a archive [-r] [-n] [-i] files...
 *   oar e archive [directory] [patterns...]
 *   oar x archive [directory] [patterns...]
 *   oar l archive [patterns...]
 *   oar d archive patterns...
 *   oar n archive pattern newname   (CLI extension for headless rename)
 *   oar s archive [output.exe]
 */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "oar.h"

static void append_quoted(char **buf, size_t *len, size_t *cap,
                          const char *arg)
{
    size_t n;
    size_t need;
    int quote;
    n = strlen(arg);
    quote = (strchr(arg, ' ') != NULL || strchr(arg, '\t') != NULL);
    need = *len + n + (quote ? 4 : 2);
    if (need > *cap) {
        size_t ncap;
        char *nb;
        ncap = *cap * 2;
        if (ncap < need) ncap = need + 64;
        nb = (char *)realloc(*buf, ncap);
        if (!nb) return;
        *buf = nb;
        *cap = ncap;
    }
    if (*len > 0) (*buf)[(*len)++] = ' ';
    if (quote) (*buf)[(*len)++] = '"';
    memcpy(*buf + *len, arg, n);
    *len += n;
    if (quote) (*buf)[(*len)++] = '"';
    (*buf)[*len] = '\0';
}

int main(int argc, char **argv)
{
    char *cmd;
    size_t cmdlen;
    size_t cmdlen_cap;
    char *out;
    DWORD outsize;
    int result;
    int i;
    int is_rename;
    int is_error;

    oar_global_init(GetModuleHandleA(NULL));
    oar_set_headless(1);
    oar_set_cli_mode(1);

    if (argc < 2) {
        fprintf(stderr,
            "Usage: oar a|x|e|l|d|n|s archive [options] [files...]\n");
        return 1;
    }

    is_rename = 0;
    if (argc >= 5 && (argv[1][0] == 'n' || argv[1][0] == 'N') &&
        argv[1][1] == '\0') {
        is_rename = 1;
        oar_set_rename_name(argv[argc - 1]);
    }

    cmdlen_cap = 256;
    cmdlen = 0;
    cmd = (char *)malloc(cmdlen_cap);
    if (!cmd) return 1;
    cmd[0] = '\0';
    for (i = 1; i < argc; i++) {
        append_quoted(&cmd, &cmdlen, &cmdlen_cap, argv[i]);
        if (!cmd) return 1;
    }

    outsize = 1024 * 1024;
    out = (char *)calloc(outsize, 1);
    if (!out) {
        free(cmd);
        return 1;
    }
    result = oar_command_line(cmd, out, outsize);
    if (out[0] != '\0') {
        DWORD written;
        HANDLE hOut;
        hOut = GetStdHandle(STD_OUTPUT_HANDLE);
        if (hOut != NULL && hOut != INVALID_HANDLE_VALUE) {
            WriteFile(hOut, out, (DWORD)strlen(out), &written, NULL);
        } else {
            fwrite(out, 1, strlen(out), stdout);
            fflush(stdout);
        }
    }
    is_error = 0;
    if (out[0] == '\0' && result != 0) {
        is_error = 1;
    }
    if (out[0] != '\0' && result >= 0x8000 && result <= 0x10000) {
        /* Listing return value is its output length.  Errors have zero
           output in practice; keep normal listing results successful. */
    }
    if (is_error) {
        fprintf(stderr, "oar: error 0x%X\n", (unsigned)result);
    }
    free(out);
    free(cmd);
    (void)is_rename;
    return is_error ? 1 : 0;
}
