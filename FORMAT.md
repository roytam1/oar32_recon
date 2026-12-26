# OAR Archive Format

This document describes the on-disk format and compression pipeline of the
Orange Archiver (`oar32.dll`) archives reconstructed from `orig/src/` and
`orig/oar32.dll`.

## 1. File-level layout

An `.oar` archive is a plain sequence of member records with no global
header, no footer and no central directory.

```text
[optional PE SFX stub]
member 1
member 2
...
member N
```

### Start offset / SFX archives

For a normal archive, the first member starts at offset `0`.

For a self-extracting archive, the member data starts after the PE image
contained in the file. The start offset is found by:

1. Reading the DOS header word at offset `0` and checking `MZ` (`0x5A4D`).
2. Reading the 16-bit low word of `e_lfanew` at offset `0x3C`.
3. Checking the `PE\0\0` signature (`0x4550` at the base offset).
4. Reading `NumberOfSections` at `Base + 6`.
5. Reading two little-endian DWORDs from the last section header at
   `Base + (NumberOfSections - 1) * 40 + 0x108`:
   `SizeOfRawData` and `PointerToRawData`.
6. The SFX header size is `SizeOfRawData + PointerToRawData`.

### Member record

All integers are little-endian.  Each member starts with a one-byte name
length and has a fixed 35-byte header overhead before the name:

```text
offset  size  field
------  ----  ---------------------------------------------------------
0       1     name length (1..255)
1       n     member name, no terminating NUL
1+n     8     creation time   (FILETIME: 64-bit little-endian)
9+n     8     last access time (FILETIME)
17+n    8     last write time  (FILETIME)
25+n    2     attribute/flag word
27+n    4     original (uncompressed) size, DWORD
31+n    4     compressed payload size, DWORD
35+n    c     compressed payload (c = compressed size)
```

Total overhead for a member is `35 + name_length` bytes.

Member names use backslash (`\`) as the path separator.  Directory entries
end with a backslash and have original and compressed sizes of `0`; they
carry no payload.  Names are limited to 255 bytes (the archive command
rejects paths of 256 bytes or more).

### Attribute/flag word

The 16-bit word after the timestamps is stored as:

```text
wCompAttr = (Windows file attributes) & ~0x2000
```

The lower 13 bits (`& 0x1FFF`) are the Windows file attribute bits
(`ARCHIVE`, `DIRECTORY`, `HIDDEN`, `SYSTEM`, `READONLY`, ...).  The upper
three bits are format flags:

* bit 13 (`0x2000`) selects the arithmetic-coder resampling mode
  (`fNewType`): `1` forces every rescaled frequency to be odd, `0` allows
  even/zero counts.  The original 0.06 encoder always set this bit; the
  reconstruction writes it as `0` (the decoder supports both modes, and
  mode `0` gives a better compression ratio).
* bits 14 and 15 are currently reserved/unused.

The library's attribute string formatter (`a--w`) only displays the
archive/system/hidden/readonly bits.

## 2. Compression pipeline

A member with original size `0` has a compressed size of `0` and no
payload.  A non-empty member is compressed by four reversible stages:

```text
original file
  -> RLE (chunked, run threshold 4)
      -> Block Sorting / BWT (1 MiB blocks)
          -> Move-To-Front (1 MiB blocks)
              -> 0-1-2 arithmetic/range coding
                  -> compressed payload
```

Decoding runs the stages in reverse order.  Intermediate streams are
implementation details between the temporary files; only the final
arithmetic stream is stored in the archive member.

### 2.1 Run-length encoding (RLE)

* Chunk size: `0x100000` (1 MiB) of raw input per chunk.
* Each encoded chunk is prefixed with its compressed chunk size as a
  3-byte little-endian integer, followed by the chunk bytes.
* Run threshold `n = 4` for file compression.
* Encoder reads a byte, counts consecutive identical bytes while the count
  is less than `n + 255` (maximum encoded run is `4 + 255` bytes).  If the
  count is at least `n`, it writes `n` copies of the byte followed by one
  byte containing `count - n`; otherwise it writes the literal bytes.
* Decoder reads one byte, counts up to `n - 1` following identical bytes;
  if exactly `n` equal bytes are seen, the next byte extends the run by
  that amount, and the byte is emitted `count` times.

### 2.2 Block sorting (BWT)

* Input is processed in blocks of up to `0x100000` (1 MiB) bytes.
* Each block is prefixed by six bytes:
  * 3-byte big-endian primary index (`top`),
  * 3-byte big-endian block size.
  * Followed by `size` bytes of the block-sorted (last column) data.
* Sorting uses a Larsson-Sadakane style suffix array construction with
  multikey quicksort and insertion sort for small partitions.  The last
  column is produced as `sort_buffer[index_table[i] - 1]`, with the
  wraparound byte from `sort_buffer[size - 1]` when the suffix starts at
  offset `0`.

### 2.3 Move-to-front (MTF)

* Processes 1 MiB chunks with no additional header.
* Maintains the 256-byte identity table `0..255`.
* Encoder outputs the table index of each input byte and moves that byte to
  index 1 (with the special `prev`/index-0 swap behaviour of the original
  implementation).  Index 0 stays at position 0.
* Decoder reads an index, outputs the byte at that index and updates the
  table in the same way.

### 2.4 0-1-2 arithmetic coding

* No file header; the stream ends with a 4-byte flush.
* Symbol EOF is `256`; ordinary bytes are `0..255`.
* Contexts for the high-level ternary symbol use the previous three
  symbols mapped to `0` (symbol 0), `1` (symbol 1), or `2` (any symbol
  `>= 2`).  This gives 27 context frequency tables.
* For symbols `>= 2`, the symbol is split using `group_table[value]`:
  group `0..7` with ranges `1, 2, 4, 8, 16, 32, 64, 128`; a first
  frequency table encodes the group, and for groups `> 0` a per-group
  second table encodes the offset `value - ((1 << group) + 1)`.
  Symbol `2` corresponds to group `0` with no second code.
* Each frequency table stores `count[code_size]` and prefix sums
  `count_sum[code_size + 1]`, initially zero.  On each symbol update,
  `count[c] += 4` and `count_sum[c+1..code_size] += 4`; when
  `count_sum[code_size] >= max_sum`, counts are halved (and optionally
  ORed with 1 when `fNewType` is set), and prefix sums are rebuilt.
  The reconstruction encodes with `fNewType = 0` (legacy resampling mode)
  and marks archive members accordingly; the decoder still accepts both
  modes.
* The range coder maintains 32-bit `range`, `low`, and `code`, uses
  `MIN_RANGE = 0x800`, and shifts out bytes while the top byte of `low`
  and `low + range` match or while `range < MIN_RANGE`.

## 3. Command line archive operations

The library's `Oar()` command line uses the original convention:

```text
a / m   add files (m also deletes source files after adding)
e / x   extract (e flattens paths, x preserves paths)
l       list archive into the output buffer
d       delete matching members
n       rename matching members
s       append an SFX stub to a valid non-SFX archive
```

Common switches are `-r` (recursive subdirectory matches), `-p` (strict
path matching), `-n` (hide progress; `-n2` return immediately), `-i`
(hide messages), `--<prefix>` (change response-file prefix from `@`), and
`@file` / `<prefix>file` response files.  Member filters accept `*` and
`?` wildcards case-insensitively.

## 4. Public API structures

`oar.h` defines the exact ActiveBasic-compatible layouts used by exported
functions:

* `INDIVIDUALINFO` — 560 bytes
* `EXTRACTINGINFO` — 1040 bytes
* `EXTRACTINGINFOEX` — 1076 bytes
* `EXTRACTINGINFOEX32` — 2136 bytes
* `EXTRACTINGINFOEX64` — 2152 bytes

The DLL exports the original 64 Common Archivers Library entry points,
including `DllMain`, `Oar`, archive-handle APIs (`OarOpenArchive`,
`OarCloseArchive`, `OarFindFirst`, `OarFindNext`), metadata getters,
owner-window callback registration, language selection, and
`OarRun`.

## 5. Compatibility notes

The reconstruction intentionally preserves several quirks of the
original implementation:

* Archives have no global header; an empty archive is simply a zero-byte
  file.
* The exact 1 MiB RLE chunking loop appends an extra one-byte chunk when a
  stream length is an exact multiple of 1 MiB; original archives made with
  such files therefore decode to the original length plus one byte.
* Folder entries are stored with trailing backslashes and zero sizes; the
  original folder-add logic can emit duplicate parent folder entries.
* The `s` command uses resource IDs `1` and `2` of resource type `SFX`
  (the original 32-bit SFX stubs are embedded in `res/`).
