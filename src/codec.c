/*
 * oar32 codecs: RLE, block sorting, move-to-front and 0-1-2 arithmetic coder.
 * This is a C89 port of RunLength.sbp, BlockSorting.sbp, MoveToFront.sbp
 * and 012coding.sbp from the original Orange Archiver sources.
 */
#include <windows.h>
#include <stdlib.h>
#include <string.h>
#if defined(__SSE2__) || defined(_M_X64)
#include <emmintrin.h>
#endif
#include "oar.h"
#include "oar_internal.h"

#define RLE_BUF_SIZE   0x100000UL
#define MTF_BUF_SIZE   0x100000UL
#define BS_BUF_SIZE    0x100000UL
#define MIN_LEN        3
#define MAX_LEN        0xFF

#define CODE_SIZE      0x100
#define CODE_SIZE_2    (CODE_SIZE * CODE_SIZE)
#define ISORT_NUM      10

#define MIN_RANGE      0x800UL
#define MASK           0xFF000000UL
#define MAX_SUM1       0x100
#define MAX_SUM2       0x200
#define MAX_SUM3       0x800
#define GR1            3
#define GR1_3          27
#define GR2            8
#define INC            4
#define CODE_SIZE_RC   257
#define EOF_SYM        256
#define RC_BUF_SIZE    0x100000UL

#if defined(_MSC_VER)
#define OAR_INLINE __inline
#elif defined(__GNUC__)
#define OAR_INLINE __inline__
#else
#define OAR_INLINE
#endif

volatile LONG g_oar_thread_flag = 0;
double g_oar_thread_rate = 0.0;
int g_oar_is_win9x = 0;

/* Reusable codec scratch space (4 MiB).  Codec stages run sequentially,
   so one buffer is enough for all stage buffers. */
static BYTE g_codec_work[RC_BUF_SIZE * 4];

/* ------------------------------------------------------------------ */
/* Shared helpers                                                     */
/* ------------------------------------------------------------------ */

static DWORD g_oar_rnd_state = 0;
static int g_oar_rnd_inited = 0;

void oar_randomize(void)
{
    g_oar_rnd_state = (DWORD)GetTickCount();
    g_oar_rnd_inited = 1;
}

static DWORD next_rand_state(void)
{
    if (!g_oar_rnd_inited) {
        oar_randomize();
    }
    g_oar_rnd_state = g_oar_rnd_state * 1103515245UL + 12345UL;
    return g_oar_rnd_state;
}

static DWORD rnd15(void)
{
    DWORD s;
    s = next_rand_state();
    return (s >> 16) & 0x7FFFU;
}

double oar_rnd(void)
{
    ULONGLONG a;
    ULONGLONG b;
    a = (ULONGLONG)rnd15();
    b = (ULONGLONG)rnd15();
    return (double)((a * b) % 100000UL) / 100000.0;
}

void oar_random_string(char *out7)
{
    static const char alphabet[] =
        "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz-_";
    int i;
    int n;
    out7[0] = 'O';
    out7[1] = 'a';
    out7[2] = 'r';
    n = (int)strlen(alphabet);
    for (i = 0; i < 4; i++) {
        int idx;
        idx = (int)(oar_rnd() * (double)n);
        if (idx < 0) idx = 0;
        if (idx >= n) idx = n - 1;
        out7[3 + i] = alphabet[idx];
    }
    out7[7] = '\0';
}

ULONGLONG oar_get_file_size64(HANDLE hFile)
{
    DWORD lo;
    DWORD hi;
    hi = 0;
    SetLastError(0);
    lo = GetFileSize(hFile, &hi);
    if (lo == INVALID_FILE_SIZE && GetLastError() != 0) {
        return (ULONGLONG)(LONGLONG)-1;
    }
    return ((ULONGLONG)hi << 32) | (ULONGLONG)lo;
}

ULONGLONG oar_set_file_pointer64(HANDLE hFile, LONGLONG llDistanceToMove,
                                 DWORD dwMoveMethod)
{
    LONG high;
    DWORD ret;
    USHORT low16;
    if (g_oar_is_win9x) {
        high = (llDistanceToMove < 0) ? -1 : 0;
    } else {
        high = (LONG)(DWORD)(((ULONGLONG)llDistanceToMove >> 32) & 0xFFFFFFFFUL);
    }
    low16 = (USHORT)((ULONGLONG)llDistanceToMove & 0xFFFFUL);
    (void)low16;
    SetLastError(0);
    ret = SetFilePointer(hFile,
                         (LONG)(DWORD)((ULONGLONG)llDistanceToMove & 0xFFFFFFFFUL),
                         &high, dwMoveMethod);
    if (ret == INVALID_SET_FILE_POINTER && GetLastError() != 0) {
        return (ULONGLONG)(LONGLONG)-1;
    }
    return ((ULONGLONG)(DWORD)high << 32) | (ULONGLONG)ret;
}

static HANDLE open_read_only(const char *path)
{
    return CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL,
                       OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, NULL);
}

static HANDLE create_write_file(const char *path)
{
    return CreateFileA(path, GENERIC_WRITE, 0, NULL,
                       CREATE_ALWAYS, FILE_FLAG_SEQUENTIAL_SCAN, NULL);
}

static void read_file_bytes(HANDLE h, LPVOID buf, DWORD n, DWORD *got)
{
    DWORD r;
    r = 0;
    if (!ReadFile(h, buf, n, &r, NULL)) {
        r = 0;
    }
    *got = r;
}

static void write_file_bytes(HANDLE h, LPCVOID buf, DWORD n, DWORD *written)
{
    DWORD w;
    w = 0;
    if (!WriteFile(h, buf, n, &w, NULL)) {
        w = 0;
    }
    *written = w;
}


/* ------------------------------------------------------------------ */
/* Run-length encoding                                                */
/* ------------------------------------------------------------------ */

static LONG rle_encode2(const BYTE *in, BYTE *out, LONG size, LONG n,
                        DWORD max, DWORD th)
{
    const BYTE *limit;
    const BYTE *basep;
    BYTE *wp;
    LONG c;
    LONG k;
    LONG m;
    DWORD tick;

    tick = 0;
    limit = in + size;
    basep = in;
    wp = out;

    do {
        c = (LONG)(*in);
        in++;
        k = 1;
        while (in < limit) {
            if (k >= n + MAX_LEN) break;
            if ((LONG)(*in) != c) break;
            k++;
            in++;
        }
        if (k >= n) {
            for (m = 0; m < n; m++) {
                *wp++ = (BYTE)c;
            }
            k = k - n;
            *wp++ = (BYTE)k;
        } else {
            for (m = k; m >= 1; m--) {
                *wp++ = (BYTE)c;
            }
        }
        if (g_oar_thread_flag) return 0;
        tick++;
        if ((tick & 1023UL) == 0) {
            g_oar_thread_rate =
                ((double)((DWORD)th * RLE_BUF_SIZE + (DWORD)(in - basep)) /
                 (double)max) * 25.0;
        }
    } while (in < limit);

    return (LONG)(wp - out);
}

int oar_rle_encode(const char *infile, const char *outfile, int n)
{
    HANDLE in;
    HANDLE out;
    DWORD read_size;
    DWORD dummy;
    BYTE *inbuf;
    BYTE *outbuf;
    DWORD i;
    DWORD aftersize;
    DWORD fsize;

    if (n == 0) n = MIN_LEN;

    in = open_read_only(infile);
    if (in == INVALID_HANDLE_VALUE) {
        g_oar_thread_flag = OAR_ERROR_FILE_OPEN;
        return 0;
    }
    oar_set_file_pointer64(in, 0, FILE_BEGIN);

    out = create_write_file(outfile);
    if (out == INVALID_HANDLE_VALUE) {
        g_oar_thread_flag = OAR_ERROR_TMP_OPEN;
        CloseHandle(in);
        return 0;
    }
    oar_set_file_pointer64(out, 0, FILE_BEGIN);

    inbuf = g_codec_work;
    outbuf = g_codec_work + RLE_BUF_SIZE;

    i = 0;
    do {
        read_file_bytes(in, inbuf, RLE_BUF_SIZE, &read_size);
        fsize = GetFileSize(in, NULL);
        aftersize = (DWORD)rle_encode2(inbuf, outbuf, (LONG)read_size, n,
                                       fsize, i);
        if (g_oar_thread_flag) break;
        write_file_bytes(out, &aftersize, 3, &dummy);
        write_file_bytes(out, outbuf, aftersize, &dummy);
        i++;
    } while (read_size == RLE_BUF_SIZE);

    CloseHandle(in);
    CloseHandle(out);
    return 1;
}

static LONG rle_decode2(const BYTE *in, BYTE *out, LONG size, LONG n,
                        DWORD max, DWORD sum_before)
{
    const BYTE *limit;
    const BYTE *basep;
    BYTE *wp;
    LONG c;
    LONG k;
    DWORD tick;

    tick = 0;
    limit = in + size;
    basep = in;
    wp = out;

    do {
        c = (LONG)(*in);
        in++;
        k = 1;
        while (in < limit) {
            if (k >= n) break;
            if ((LONG)(*in) != c) break;
            k++;
            in++;
        }
        if (k == n) {
            k = k + (LONG)(*in);
            in++;
        }
        while (k > 0) {
            *wp++ = (BYTE)c;
            k--;
        }
        if (g_oar_thread_flag) return 0;
        tick++;
        if ((tick & 1023UL) == 0) {
            g_oar_thread_rate =
                ((double)((DWORD)(sum_before + (DWORD)(in - basep))) /
                 (double)max) * 25.0 + 75.0;
        }
    } while (in < limit);

    return (LONG)(wp - out);
}

int oar_rle_decode(const char *infile, const char *outfile, int n)
{
    HANDLE in;
    HANDLE out;
    DWORD before_size;
    DWORD after_size;
    DWORD read_size;
    DWORD dummy;
    BYTE *inbuf;
    BYTE *outbuf;
    DWORD sum_before;
    DWORD fsize;

    if (n == 0) n = MIN_LEN;

    in = open_read_only(infile);
    if (in == INVALID_HANDLE_VALUE) return 0;
    oar_set_file_pointer64(in, 0, FILE_BEGIN);

    out = create_write_file(outfile);
    if (out == INVALID_HANDLE_VALUE) {
        CloseHandle(in);
        return 0;
    }
    oar_set_file_pointer64(out, 0, FILE_BEGIN);

    inbuf = g_codec_work;
    outbuf = g_codec_work + (RLE_BUF_SIZE << 1);

    sum_before = 0;
    before_size = 0;
    after_size = 0;
    do {
        read_file_bytes(in, &before_size, 3, &dummy);
        if (dummy < 3) break;
        read_file_bytes(in, inbuf, before_size, &read_size);
        if (before_size != read_size) break;
        fsize = GetFileSize(in, NULL);
        after_size = (DWORD)rle_decode2(inbuf, outbuf, (LONG)read_size, n,
                                        fsize, sum_before);
        if (g_oar_thread_flag) break;
        write_file_bytes(out, outbuf, after_size, &dummy);
        sum_before = sum_before + before_size + 3;
    } while (after_size == RLE_BUF_SIZE);

    CloseHandle(in);
    CloseHandle(out);
    return g_oar_thread_flag ? 2 : 1;
}

/* ------------------------------------------------------------------ */
/* Block sorting (Larsson-Sadakane suffix array + multikey quicksort)  */
/* ------------------------------------------------------------------ */

static BYTE sort_buffer[BS_BUF_SIZE * 2 + 16];
static BYTE work_buffer[BS_BUF_SIZE + 16];
static LONG index_table[BS_BUF_SIZE + 16];
static LONG rank_table[BS_BUF_SIZE + 16];
static DWORD bs_rank_count[CODE_SIZE_2];
static DWORD bs_rank_sum[CODE_SIZE_2 + 1];
static LONG g_bs_data_size = 0;

#define BS_GET_RANK(n) \
    (((n) < g_bs_data_size) ? rank_table[(n)] : \
                              rank_table[(n) - g_bs_data_size])

static DWORD bs_rand2(DWORD maxplus1)
{
    DWORD s;
    s = next_rand_state();
    return ((s >> 16) % maxplus1);
}

#define BS_GET_CODE(n) \
    (((LONG)sort_buffer[(n)] << 8) | (LONG)sort_buffer[(n) + 1])

static LONG bs_rankcmp(LONG p1, LONG p2, LONG length)
{
    LONG i;
    LONG r;
    for (i = length; i < g_bs_data_size; i += length) {
        r = BS_GET_RANK(p1 + i) - BS_GET_RANK(p2 + i);
        if (r) return r;
    }
    return 0;
}

#define BS_SWAP(a, b) do { \
    LONG bs_tmp_ = index_table[(a)]; \
    index_table[(a)] = index_table[(b)]; \
    index_table[(b)] = bs_tmp_; \
} while (0)

static void bs_insert_sort(LONG low, LONG high, LONG length)
{
    LONG i;
    LONG j;
    LONG tmp;
    LONG k;

    for (i = low + 1; i <= high; i++) {
        tmp = index_table[i];
        for (j = i - 1; j >= low; j--) {
            if (bs_rankcmp(tmp, index_table[j], length) >= 0) break;
            index_table[j + 1] = index_table[j];
        }
        index_table[j + 1] = tmp;
    }
    for (k = low; k <= high; k++) {
        rank_table[index_table[k]] = k;
        index_table[k] = -1;
    }
}

static void bs_mquicksort(LONG low, LONG high, LONG length)
{
    LONG pivot;
    LONG i;
    LONG j;
    LONG k;
    LONG l;
    LONG m1;
    LONG m2;
    LONG rank;
    LONG n;

    if (high - low < ISORT_NUM) {
        bs_insert_sort(low, high, length);
        return;
    }

    n = high - low + 1;
    pivot = BS_GET_RANK(index_table[low + (LONG)bs_rand2((DWORD)n)] + length);
    i = low;
    m1 = low;
    j = high;
    m2 = high;

    do {
        while (i <= j) {
            k = BS_GET_RANK(index_table[i] + length) - pivot;
            if (k > 0) break;
            if (k == 0) {
                BS_SWAP(i, m1);
                m1++;
            }
            i++;
        }
        while (i <= j) {
            k = BS_GET_RANK(index_table[j] + length) - pivot;
            if (k < 0) break;
            if (k == 0) {
                BS_SWAP(j, m2);
                m2--;
            }
            j--;
        }
        if (i > j) break;
        BS_SWAP(i, j);
        i++;
        j--;
    } while (1);

    k = (m1 - low) < (i - m1) ? (m1 - low) : (i - m1);
    for (l = 0; l < k; l++) {
        BS_SWAP(low + l, j - l);
    }
    m1 = low + i - m1;

    k = (high - m2) < (m2 - j) ? (high - m2) : (m2 - j);
    for (l = 0; l < k; l++) {
        BS_SWAP(i + l, high - l);
    }
    m2 = high - m2 + j + 1;

    if (low < m1) bs_mquicksort(low, m1 - 1, length);

    if (m2 > m1) {
        if (m2 - m1 == 1) {
            rank_table[index_table[m1]] = m1;
            index_table[m1] = -1;
        } else {
            rank = m2 - 1;
            while (m1 < m2) {
                rank_table[index_table[m1]] = rank;
                m1++;
            }
        }
    }

    if (m2 <= high) bs_mquicksort(m2, high, length);
}

static void bs_make_rank_table(LONG size)
{
    DWORD *count;
    DWORD *count_sum;
    LONG i;
    LONG c;

    count = bs_rank_count;
    count_sum = bs_rank_sum;
    memset(count, 0, sizeof(bs_rank_count));

    sort_buffer[size] = sort_buffer[0];
    for (i = 0; i < size; i++) {
        count[BS_GET_CODE(i)]++;
    }
    count_sum[0] = 0;
    for (i = 1; i <= CODE_SIZE_2; i++) {
        count_sum[i] = count[i - 1] + count_sum[i - 1];
    }
    for (i = 1; i < CODE_SIZE_2; i++) {
        count[i] = count[i] + count[i - 1];
    }
    for (i = size - 1; i >= 0; i--) {
        c = BS_GET_CODE(i);
        count[c]--;
        index_table[count[c]] = i;
        rank_table[i] = (LONG)(count_sum[c + 1] - 1);
    }
}

static void bs_ls_sort(LONG size)
{
    LONG i;
    LONG length;
    LONG low;
    LONG high;
    LONG flag;
    LONG tmp;

    g_bs_data_size = size;
    bs_make_rank_table(size);

    for (length = 2; length <= size - 1; length <<= 1) {
        low = 0;
        flag = 1;
        while (low < size) {
            tmp = low;
            while (tmp < size && index_table[tmp] < 0) {
                tmp = tmp - index_table[tmp];
            }
            if (low < tmp) {
                index_table[low] = -tmp + low;
                low = tmp;
            }
            if (low < size) {
                high = rank_table[index_table[low]];
                bs_mquicksort(low, high, length);
                low = high + 1;
                flag = 0;
            }
        }
        if (flag) break;
        if (g_oar_thread_flag) return;
    }

    for (i = 0; i < size; i++) {
        index_table[rank_table[i]] = i;
    }
}

static LONG blocksort_encode2(LONG size)
{
    LONG i;
    LONG top;
    LONG n;

    top = 0;
    bs_ls_sort(size);
    if (g_oar_thread_flag) return 0;

    i = 0;
    while (i < size) {
        n = index_table[i];
        if (n == 0) {
            top = i;
            work_buffer[i] = sort_buffer[size - 1];
        } else {
            work_buffer[i] = sort_buffer[n - 1];
        }
        if (g_oar_thread_flag) break;
        i++;
    }
    return top;
}

static void output_data(const BYTE *buff, LONG top, LONG size, HANDLE out)
{
    BYTE buf;
    DWORD dummy;

    buf = (BYTE)(top >> 16);
    write_file_bytes(out, &buf, 1, &dummy);
    buf = (BYTE)(top >> 8);
    write_file_bytes(out, &buf, 1, &dummy);
    buf = (BYTE)(top);
    write_file_bytes(out, &buf, 1, &dummy);

    buf = (BYTE)(size >> 16);
    write_file_bytes(out, &buf, 1, &dummy);
    buf = (BYTE)(size >> 8);
    write_file_bytes(out, &buf, 1, &dummy);
    buf = (BYTE)(size);
    write_file_bytes(out, &buf, 1, &dummy);

    write_file_bytes(out, buff, (DWORD)size, &dummy);
}

int oar_blocksort_encode(const char *infile, const char *outfile)
{
    HANDLE in;
    HANDLE out;
    LONG top;
    DWORD size;
    DWORD th;
    ULONGLONG max;
    DWORD dummy;

    in = open_read_only(infile);
    if (in == INVALID_HANDLE_VALUE) {
        g_oar_thread_flag = OAR_ERROR_TMP_OPEN;
        return 0;
    }
    oar_set_file_pointer64(in, 0, FILE_BEGIN);

    out = create_write_file(outfile);
    if (out == INVALID_HANDLE_VALUE) {
        g_oar_thread_flag = OAR_ERROR_TMP_OPEN;
        CloseHandle(in);
        return 0;
    }
    oar_set_file_pointer64(out, 0, FILE_BEGIN);

    th = 0;
    max = oar_get_file_size64(in);
    top = 0;
    for (;;) {
        read_file_bytes(in, sort_buffer, BS_BUF_SIZE, &size);
        if (size == 0) break;
        top = blocksort_encode2((LONG)size);
        if (g_oar_thread_flag) break;
        output_data(work_buffer, top, (LONG)size, out);
        th++;
        if (size == BS_BUF_SIZE) {
            g_oar_thread_rate =
                (double)th * (double)BS_BUF_SIZE / (double)max * 25.0 + 25.0;
        }
        (void)dummy;
    }

    CloseHandle(in);
    CloseHandle(out);
    return 1;
}

static void blocksort_decode2(BYTE *buff, LONG top, LONG size, HANDLE out,
                              DWORD max, DWORD th)
{
    LONG n;
    LONG i;
    LONG count[CODE_SIZE];
    DWORD dummy;
    BYTE outbuf[65536];
    DWORD outpos;

    memset(count, 0, sizeof(count));
    for (i = 0; i < size; i++) {
        count[buff[i]]++;
    }
    for (i = 1; i < CODE_SIZE; i++) {
        count[i] = count[i] + count[i - 1];
    }
    for (i = size - 1; i >= 0; i--) {
        count[buff[i]]--;
        index_table[count[buff[i]]] = i;
        if (g_oar_thread_flag) return;
        if ((i & 1023L) == 0) {
            g_oar_thread_rate =
                ((double)((DWORD)th * (BS_BUF_SIZE + 6UL) + (DWORD)size -
                          (DWORD)i - 1UL) / (double)max) * 25.0 + 50.0;
        }
    }

    n = index_table[top];
    outpos = 0;
    for (i = 0; i < size; i++) {
        outbuf[outpos++] = buff[n];
        n = index_table[n];
        if (outpos == sizeof(outbuf)) {
            write_file_bytes(out, outbuf, outpos, &dummy);
            outpos = 0;
        }
    }
    if (outpos > 0) {
        write_file_bytes(out, outbuf, outpos, &dummy);
    }
}

int oar_blocksort_decode(const char *infile, const char *outfile)
{
    HANDLE in;
    HANDLE out;
    LONG top;
    LONG size;
    BYTE buf;
    DWORD dummy;
    DWORD i;
    DWORD fsize;

    in = open_read_only(infile);
    if (in == INVALID_HANDLE_VALUE) return 0;
    oar_set_file_pointer64(in, 0, FILE_BEGIN);

    out = create_write_file(outfile);
    if (out == INVALID_HANDLE_VALUE) {
        CloseHandle(in);
        return 0;
    }
    oar_set_file_pointer64(out, 0, FILE_BEGIN);

    i = 0;
    top = 0;
    size = 0;
    do {
        read_file_bytes(in, &buf, 1, &dummy);
        if (dummy == 0) break;
        top = (LONG)buf;
        read_file_bytes(in, &buf, 1, &dummy);
        top = (top << 8) | (LONG)buf;
        read_file_bytes(in, &buf, 1, &dummy);
        top = (top << 8) | (LONG)buf;
        read_file_bytes(in, &buf, 1, &dummy);
        size = (LONG)buf;
        read_file_bytes(in, &buf, 1, &dummy);
        size = (size << 8) | (LONG)buf;
        read_file_bytes(in, &buf, 1, &dummy);
        size = (size << 8) | (LONG)buf;

        read_file_bytes(in, sort_buffer, (DWORD)size, &dummy);
        if ((LONG)dummy != size) break;
        fsize = GetFileSize(in, NULL);
        blocksort_decode2(sort_buffer, top, size, out, fsize, i);
        if (g_oar_thread_flag) break;
        i++;
    } while (size == (LONG)BS_BUF_SIZE);

    CloseHandle(in);
    CloseHandle(out);
    return 1;
}

/* ------------------------------------------------------------------ */
/* Move-to-front coding                                               */
/* ------------------------------------------------------------------ */

static OAR_INLINE LONG mtf_find_byte(const BYTE *table, LONG c)
{
#if defined(__SSE2__) || defined(_M_X64)
    __m128i target;
    int k;
    target = _mm_set1_epi8((char)c);
    for (k = 0; k < 256; k += 16) {
        __m128i v;
        int mask;
        v = _mm_loadu_si128((const __m128i *)(const void *)(table + k));
        mask = _mm_movemask_epi8(_mm_cmpeq_epi8(v, target));
        if (mask) {
#if defined(__GNUC__)
            return (LONG)(k + __builtin_ctz((unsigned)mask));
#else
            {
                int b;
                for (b = 0; b < 16; b++) {
                    if (mask & (1 << b)) return (LONG)(k + b);
                }
            }
#endif
        }
    }
    return 0;
#else
    {
        ULONGLONG pat;
        ULONGLONG ones;
        ULONGLONG highs;
        int k;
        pat = (ULONGLONG)(BYTE)c * ((ULONGLONG)0x01010101UL |
              (((ULONGLONG)0x01010101UL) << 32));
        ones = (ULONGLONG)0x01010101UL |
               (((ULONGLONG)0x01010101UL) << 32);
        highs = (ULONGLONG)0x80808080UL |
                (((ULONGLONG)0x80808080UL) << 32);
        for (k = 0; k < 256; k += 8) {
            ULONGLONG v;
            ULONGLONG z;
            memcpy(&v, table + k, sizeof(v));
            v ^= pat;
            z = (v - ones) & ~v & highs;
            if (z) {
                int b;
                for (b = 0; b < 8; b++) {
                    if (table[k + b] == (BYTE)c) return (LONG)(k + b);
                }
            }
        }
        return 0;
    }
#endif
}

static void mtf_encode2(const BYTE *in, BYTE *out, LONG size, DWORD max,
                        DWORD th)
{
    LONG i;
    LONG j;
    LONG prev;
    LONG c;
    BYTE mtf_table[256];

    prev = 1;
    for (i = 0; i < 256; i++) mtf_table[i] = (BYTE)i;
    for (i = 0; i < size; i++) {
        c = (LONG)(*in++);
        j = mtf_find_byte(mtf_table, c);
        if (j == 1) {
            if (prev) {
                mtf_table[1] = mtf_table[0];
                mtf_table[0] = (BYTE)c;
            }
        } else if (j > 1) {
            memmove(mtf_table + 2, mtf_table + 1, (size_t)j - 1);
            mtf_table[1] = (BYTE)c;
        }
        *out++ = (BYTE)j;
        prev = j;
        if (g_oar_thread_flag) return;
        if ((i & 1023L) == 0) {
            g_oar_thread_rate =
                ((double)((DWORD)th * MTF_BUF_SIZE + (DWORD)i) /
                 (double)max) * 25.0 + 50.0;
        }
    }
}

int oar_mtf_encode(const char *infile, const char *outfile)
{
    HANDLE in;
    HANDLE out;
    DWORD read_size;
    DWORD dummy;
    BYTE *inbuf;
    BYTE *outbuf;
    DWORD i;
    DWORD fsize;

    in = open_read_only(infile);
    if (in == INVALID_HANDLE_VALUE) return 0;
    oar_set_file_pointer64(in, 0, FILE_BEGIN);

    out = create_write_file(outfile);
    if (out == INVALID_HANDLE_VALUE) {
        CloseHandle(in);
        return 0;
    }
    oar_set_file_pointer64(out, 0, FILE_BEGIN);

    inbuf = g_codec_work;
    outbuf = g_codec_work + MTF_BUF_SIZE;

    i = 0;
    do {
        read_file_bytes(in, inbuf, MTF_BUF_SIZE, &read_size);
        fsize = GetFileSize(in, NULL);
        mtf_encode2(inbuf, outbuf, (LONG)read_size, fsize, i);
        if (g_oar_thread_flag) break;
        write_file_bytes(out, outbuf, read_size, &dummy);
        i++;
    } while (read_size == MTF_BUF_SIZE);

    CloseHandle(in);
    CloseHandle(out);
    return 1;
}

static void mtf_decode2(const BYTE *in, BYTE *out, LONG size, DWORD max,
                        DWORD th)
{
    LONG i;
    LONG j;
    LONG prev;
    LONG c;
    BYTE mtf_table[256];

    prev = 1;
    for (i = 0; i < 256; i++) mtf_table[i] = (BYTE)i;
    for (i = 0; i < size; i++) {
        j = (LONG)(*in++);
        c = (LONG)mtf_table[j];
        if (j == 1) {
            if (prev) {
                mtf_table[1] = mtf_table[0];
                mtf_table[0] = (BYTE)c;
            }
        } else if (j > 1) {
            memmove(mtf_table + 2, mtf_table + 1, (size_t)j - 1);
            mtf_table[1] = (BYTE)c;
        }
        *out++ = (BYTE)c;
        prev = j;
        if (g_oar_thread_flag) return;
        if ((i & 1023L) == 0) {
            g_oar_thread_rate =
                ((double)((DWORD)th * MTF_BUF_SIZE + (DWORD)i) /
                 (double)max) * 25.0 + 25.0;
        }
    }
}

int oar_mtf_decode(const char *infile, const char *outfile)
{
    HANDLE in;
    HANDLE out;
    DWORD read_size;
    DWORD dummy;
    BYTE *inbuf;
    BYTE *outbuf;
    DWORD i;
    DWORD fsize;

    in = open_read_only(infile);
    if (in == INVALID_HANDLE_VALUE) {
        g_oar_thread_flag = OAR_ERROR_TMP_OPEN;
        return 0;
    }
    oar_set_file_pointer64(in, 0, FILE_BEGIN);

    out = create_write_file(outfile);
    if (out == INVALID_HANDLE_VALUE) {
        g_oar_thread_flag = OAR_ERROR_TMP_OPEN;
        CloseHandle(in);
        return 0;
    }
    oar_set_file_pointer64(out, 0, FILE_BEGIN);

    inbuf = g_codec_work;
    outbuf = g_codec_work + MTF_BUF_SIZE;

    i = 0;
    do {
        read_file_bytes(in, inbuf, MTF_BUF_SIZE, &read_size);
        fsize = GetFileSize(in, NULL);
        mtf_decode2(inbuf, outbuf, (LONG)read_size, fsize, i);
        if (g_oar_thread_flag) break;
        write_file_bytes(out, outbuf, read_size, &dummy);
        i++;
    } while (read_size == MTF_BUF_SIZE);

    CloseHandle(in);
    CloseHandle(out);
    return 1;
}

/* ------------------------------------------------------------------ */
/* 0-1-2 range / arithmetic coding                                    */
/* ------------------------------------------------------------------ */

typedef struct Frequency {
    WORD code_size;
    WORD max_sum;
    WORD *count;
    WORD *count_sum;
} Frequency;

static Frequency *freq_012[GR1_3];
static Frequency *freq_first;
static Frequency *freq_second[GR2];
static LONG group_table[CODE_SIZE_RC];

static BYTE *g_code_buffer;
static DWORD g_code_pos;
static BYTE *g_l_buffer;
static BYTE *g_s_buffer;
static DWORD g_l_pos;
static DWORD g_s_pos;
static DWORD g_rc_all_size;

static Frequency g_freq_012_store[GR1_3];
static WORD g_freq_012_count[GR1_3 * GR1];
static WORD g_freq_012_sum[GR1_3 * (GR1 + 1)];
static Frequency g_freq_first_store;
static WORD g_freq_first_count[GR2];
static WORD g_freq_first_sum[GR2 + 1];
static Frequency g_freq_second_store[GR2];
static WORD g_freq_second_count[254];
static WORD g_freq_second_sum[261];

static void init_frequency_static(Frequency *freq, WORD *count,
                                  WORD *count_sum, LONG size, LONG max)
{
    freq->code_size = (WORD)size;
    freq->max_sum = (WORD)max;
    freq->count = count;
    freq->count_sum = count_sum;
    memset(count, 0, (size_t)size * sizeof(WORD));
    memset(count_sum, 0, (size_t)(size + 1) * sizeof(WORD));
    count_sum[0] = 0;
}

static void init_global(void)
{
    LONG i;
    LONG j;
    LONG k;
    LONG off_count;
    LONG off_sum;

    i = 0;
    j = 0;
    while (i < GR2) {
        k = 0;
        while (k < (1L << i)) {
            group_table[j] = i;
            j++;
            k++;
        }
        i++;
    }
    for (i = 0; i < GR1_3; i++) {
        init_frequency_static(&g_freq_012_store[i],
                              &g_freq_012_count[i * GR1],
                              &g_freq_012_sum[i * (GR1 + 1)],
                              GR1, MAX_SUM1);
        freq_012[i] = &g_freq_012_store[i];
    }
    init_frequency_static(&g_freq_first_store, g_freq_first_count,
                          g_freq_first_sum, GR2, MAX_SUM2);
    freq_first = &g_freq_first_store;
    off_count = 0;
    off_sum = 0;
    for (i = 1; i < GR2; i++) {
        LONG size;
        size = 1L << i;
        init_frequency_static(&g_freq_second_store[i],
                              &g_freq_second_count[off_count],
                              &g_freq_second_sum[off_sum],
                              size, MAX_SUM3);
        freq_second[i] = &g_freq_second_store[i];
        off_count += size;
        off_sum += size + 1;
    }
    freq_second[0] = NULL;
}

static void free_frequency(void)
{
    /* Frequency tables are static and reset by init_global(). */
}
static OAR_INLINE void update_frequency(Frequency *freq, LONG c, int fNewType)
{
    LONG size;
    WORD *count;
    WORD *count_sum;
    LONG i;
    ULONGLONG add4;

    size = (LONG)freq->code_size;
    count = freq->count;
    count_sum = freq->count_sum;
    count[c] = (WORD)(count[c] + INC);
    add4 = ((ULONGLONG)INC) |
           (((ULONGLONG)INC) << 16) |
           (((ULONGLONG)INC) << 32) |
           (((ULONGLONG)INC) << 48);
    i = c + 1;
    while (i + 3 <= size) {
        ULONGLONG v;
        memcpy(&v, count_sum + i, sizeof(v));
        v += add4;
        memcpy(count_sum + i, &v, sizeof(v));
        i += 4;
    }
    while (i <= size) {
        count_sum[i] = (WORD)(count_sum[i] + INC);
        i++;
    }
    if (count_sum[size] >= freq->max_sum) {
        count_sum[0] = 0;
        for (i = 0; i < size; i++) {
            count[i] = (WORD)(count[i] >> 1);
            if (fNewType) count[i] = (WORD)(count[i] | 1);
            count_sum[i + 1] = (WORD)(count_sum[i] + count[i]);
        }
    }
}
static OAR_INLINE DWORD output_code(DWORD low, HANDLE out)
{
    DWORD dummy;
    g_code_buffer[g_code_pos] = (BYTE)(low >> 24);
    g_code_pos++;
    if (g_code_pos == RC_BUF_SIZE) {
        g_code_pos = 0;
        write_file_bytes(out, g_code_buffer, RC_BUF_SIZE, &dummy);
    }
    return low << 8;
}

static OAR_INLINE void rc_encode(Frequency *freq, LONG sym, DWORD *range, DWORD *low,
                      HANDLE out)
{
    DWORD tmp;
    DWORD sum;
    DWORD csum;
    DWORD freqval;

    sum = (DWORD)freq->count_sum[freq->code_size] + (DWORD)freq->code_size;
    tmp = (*range) / sum;
    csum = (DWORD)freq->count_sum[sym] + (DWORD)sym;
    *low = (*low) + tmp * csum;
    freqval = (DWORD)freq->count[sym] + 1UL;
    *range = tmp * freqval;
    update_frequency(freq, sym, 1);
    while (((*low) & MASK) == (((*low) + (*range)) & MASK)) {
        *low = output_code(*low, out);
        *range = (*range) << 8;
    }
    while ((*range) < MIN_RANGE) {
        *range = (MIN_RANGE - ((*low) & (MIN_RANGE - 1UL))) << 8;
        *low = output_code(*low, out);
    }
}

int oar_coding012_encode(const char *infile, const char *outfile)
{
    LONG i;
    LONG c;
    LONG c0;
    LONG c00;
    LONG c000;
    LONG c1;
    LONG c2;
    DWORD range;
    DWORD low;
    Frequency *freq;
    BYTE *buffer;
    DWORD pos;
    DWORD read_size;
    DWORD all_size;
    HANDLE in;
    HANDLE out;
    ULONGLONG fsize;

    in = open_read_only(infile);
    if (in == INVALID_HANDLE_VALUE) {
        g_oar_thread_flag = OAR_ERROR_TMP_OPEN;
        return 0;
    }
    oar_set_file_pointer64(in, 0, FILE_BEGIN);

    out = create_write_file(outfile);
    if (out == INVALID_HANDLE_VALUE) {
        g_oar_thread_flag = OAR_ERROR_TMP_OPEN;
        CloseHandle(in);
        return 0;
    }
    oar_set_file_pointer64(out, 0, FILE_BEGIN);

    range = 0xFFFFFFFFUL;
    low = 0;
    c0 = 0;
    c00 = 0;
    c000 = 0;
    init_global();
    buffer = g_codec_work;
    g_code_buffer = g_codec_work + RC_BUF_SIZE;
    pos = RC_BUF_SIZE;
    g_code_pos = 0;
    all_size = 0;
    fsize = oar_get_file_size64(in);
    read_size = 0;
    c = 0;

    do {
        if (pos == RC_BUF_SIZE) {
            pos = 0;
            read_file_bytes(in, buffer, RC_BUF_SIZE, &read_size);
        }
        if (pos == read_size && pos != RC_BUF_SIZE) {
            c = EOF_SYM;
        } else {
            c = (LONG)buffer[pos];
        }
        pos++;
        all_size++;

        freq = freq_012[c000 * 9 + c00 * 3 + c0];
        if (c < 2) c1 = c; else c1 = 2;
        rc_encode(freq, c1, &range, &low, out);
        c000 = c00;
        c00 = c0;
        c0 = c1;
        if (c >= 2) {
            c1 = group_table[c - 2];
            c2 = c - 2 - (1L << c1) + 1;
            rc_encode(freq_first, c1, &range, &low, out);
            if (c1 > 0) {
                freq = freq_second[c1];
                rc_encode(freq, c2, &range, &low, out);
            }
        }

        if (g_oar_thread_flag) goto thread_end;
        if ((all_size & 1023UL) == 0) {
            g_oar_thread_rate =
                ((double)all_size / (double)fsize) * 25.0 + 75.0;
        }
    } while (c != EOF_SYM);

    for (i = 0; i < 4; i++) {
        low = output_code(low, out);
    }
    write_file_bytes(out, g_code_buffer, g_code_pos, &read_size);

thread_end:
    CloseHandle(in);
    CloseHandle(out);
    free_frequency();
    g_code_buffer = NULL;
    return 1;
}

static OAR_INLINE LONG search_code(Frequency *freq, WORD value)
{
    LONG c;
    LONG size;
    LONG min;
    LONG max;
    WORD count_sum;
    LONG sum;
    LONG ret;

    ret = 0;
    size = (LONG)freq->code_size;
    min = 0;
    max = size - 1;
    c = 0;

    do {
        c = (min + max) / 2;
        count_sum = (WORD)(freq->count_sum[c] + c);
        if (count_sum == value) break;
        else if (count_sum < value) {
            count_sum = (WORD)(freq->count_sum[c + 1] + c + 1);
            if (count_sum > value) break;
            else min = c + 1;
        } else {
            max = c - 1;
        }
        if (min > max) return -1;
    } while (1);

    (void)sum;
    if (c == size) return ret;
    return c;
}

static OAR_INLINE int rc_decode(Frequency *freq, LONG *c, DWORD *range, DWORD *low,
                     DWORD *code, HANDLE in, int fNewType)
{
    DWORD tmp;
    DWORD sum;
    DWORD diff;
    WORD value;

    sum = (DWORD)freq->count_sum[freq->code_size] + (DWORD)freq->code_size;
    tmp = (*range) / sum;
    diff = (*code) - (*low);
    value = (WORD)(diff / tmp);
    *c = search_code(freq, value);
    if (*c == -1) return 0;
    *low = (*low) + ((DWORD)freq->count_sum[*c] + (DWORD)*c) * tmp;
    *range = ((DWORD)freq->count[*c] + 1UL) * tmp;
    update_frequency(freq, *c, fNewType);

    while (((*low) & MASK) == (((*low) + (*range)) & MASK)) {
        DWORD dummy;
        if (g_l_pos == RC_BUF_SIZE) {
            g_l_pos = 0;
            read_file_bytes(in, g_l_buffer, RC_BUF_SIZE, &dummy);
        }
        *code = ((*code) << 8) | (DWORD)g_l_buffer[g_l_pos];
        g_l_pos++;
        g_rc_all_size++;
        *low = (*low) << 8;
        *range = (*range) << 8;
    }
    while ((*range) < MIN_RANGE) {
        DWORD dummy;
        *range = (MIN_RANGE - ((*low) & (MIN_RANGE - 1UL))) << 8;
        if (g_l_pos == RC_BUF_SIZE) {
            g_l_pos = 0;
            read_file_bytes(in, g_l_buffer, RC_BUF_SIZE, &dummy);
        }
        *code = ((*code) << 8) | (DWORD)g_l_buffer[g_l_pos];
        g_l_pos++;
        g_rc_all_size++;
        *low = (*low) << 8;
    }
    return 1;
}

int oar_coding012_decode(const char *infile, const char *outfile, int fNewType)
{
    LONG c;
    LONG c0;
    LONG c00;
    LONG c000;
    LONG c1;
    LONG c2;
    DWORD range;
    DWORD low;
    DWORD code;
    Frequency *freq;
    HANDLE in;
    HANDLE out;
    DWORD dummy;
    ULONGLONG fsize;

    in = open_read_only(infile);
    if (in == INVALID_HANDLE_VALUE) return 0;
    oar_set_file_pointer64(in, 0, FILE_BEGIN);

    out = create_write_file(outfile);
    if (out == INVALID_HANDLE_VALUE) {
        CloseHandle(in);
        return 0;
    }
    oar_set_file_pointer64(out, 0, FILE_BEGIN);

    range = 0xFFFFFFFFUL;
    low = 0;
    code = 0;
    c0 = 0;
    c00 = 0;
    c000 = 0;
    g_l_buffer = g_codec_work;
    g_s_buffer = g_codec_work + RC_BUF_SIZE;
    init_global();
    read_file_bytes(in, g_l_buffer, RC_BUF_SIZE, &dummy);
    if (dummy < RC_BUF_SIZE) {
        memset(g_l_buffer + dummy, 0, RC_BUF_SIZE - dummy);
    }
    code = ((DWORD)g_l_buffer[0] << 24) |
           ((DWORD)g_l_buffer[1] << 16) |
           ((DWORD)g_l_buffer[2] << 8) |
           (DWORD)g_l_buffer[3];
    g_l_pos = 4;
    g_s_pos = 0;
    g_rc_all_size = 4;
    fsize = oar_get_file_size64(in);

    for (;;) {
        freq = freq_012[c000 * 9 + c00 * 3 + c0];
        if (!rc_decode(freq, &c, &range, &low, &code, in, fNewType)) {
            CloseHandle(in);
            CloseHandle(out);
            free_frequency();
            g_l_buffer = NULL;
            g_s_buffer = NULL;
            return 0;
        }
        c000 = c00;
        c00 = c0;
        c0 = c;
        if (c >= 2) {
            if (!rc_decode(freq_first, &c1, &range, &low, &code, in, fNewType)) {
                CloseHandle(in);
                CloseHandle(out);
                free_frequency();
                g_l_buffer = NULL;
                g_s_buffer = NULL;
                return 0;
            }
            if (c1 > 0) {
                freq = freq_second[c1];
                if (!rc_decode(freq, &c2, &range, &low, &code, in, fNewType)) {
                    CloseHandle(in);
                    CloseHandle(out);
                    free_frequency();
                    free(g_l_buffer);
                    free(g_s_buffer);
                    g_l_buffer = NULL;
                    g_s_buffer = NULL;
                    return 0;
                }
                c = (1L << c1) - 1 + c2 + 2;
            } else if (c1 == -1) {
                CloseHandle(in);
                CloseHandle(out);
                free_frequency();
                g_l_buffer = NULL;
                g_s_buffer = NULL;
                return 0;
            }
        }
        if (c == EOF_SYM) break;
        if (g_s_pos == RC_BUF_SIZE) {
            g_s_pos = 0;
            write_file_bytes(out, g_s_buffer, RC_BUF_SIZE, &dummy);
        }
        g_s_buffer[g_s_pos] = (BYTE)c;
        g_s_pos++;

        if (g_oar_thread_flag) {
            CloseHandle(in);
            CloseHandle(out);
            free_frequency();
            g_l_buffer = NULL;
            g_s_buffer = NULL;
            return 1;
        }
        if ((g_rc_all_size & 1023UL) == 0) {
            g_oar_thread_rate =
                ((double)g_rc_all_size / (double)fsize) * 25.0;
        }
    }

    write_file_bytes(out, g_s_buffer, g_s_pos, &dummy);
    CloseHandle(in);
    CloseHandle(out);
    free_frequency();
    g_l_buffer = NULL;
    g_s_buffer = NULL;
    return 1;
}
