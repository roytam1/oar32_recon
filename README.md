# oar32 - Orange Archiver / Common Archivers Library reconstruction

C89 reconstruction of the original 32-bit ActiveBasic Common Archivers
Library DLL (`orig/oar32.dll`) and stand-alone command line executable.

The implementation is based on the original ActiveBasic sources in
`orig/src/`, the Hex-Rays decompilation in `orig/oar32.dll.c` and the IDA
listing.  It preserves the OAR archive format and all 64 DLL exports:

* `a`, `m` - add files / folders (the `m` command also deletes source files)
* `e`, `x` - extract (`e` flattens paths, `x` keeps paths)
* `l` - list archive to the output buffer
* `d` - delete archive members
* `n` - rename archive members (dialogue in the DLL; `n archive old new` in
  the stand-alone executable)
* `s` - append an SFX stub (original SFX resources are embedded)
* switches `-r`, `-p`, `-n`, `-n2`, `-i`, `--<prefix>`, response files `@file`

## Source files

* `src/oar.h` - public structures, constants and exported API declarations
* `src/oar_internal.h` - internal shared helpers
* `src/codec.c` - RLE, block sorting (BWT), move-to-front and 0-1-2 range
  coding, plus original file/PE/random helpers
* `src/core.c` - archive engine, command parser, lookup API, progress
  callbacks/dialogue glue, `DllMain`
* `src/cli.c` - stand-alone console front end using the same engine
* `src/oar32.def` - exports for the MinGW build (plain undecorated names)
* `src/oar32_x86.def` - exports for the optional MSVC6 32-bit build
* `src/resource.rc`, `res/sfx1.bin`, `res/sfx2.bin` - original SFX stubs
* `Makefile` - MinGW-w64 build
* `build_msvc.bat` - optional MSVC6 32-bit build into `x86/`

## Building

Add `C:\msys64\mingw64\bin` to `PATH`, then:

```sh
mingw32-make
```

This produces `oar32.dll` and `oar.exe` in the repository root (64-bit PE).

For a 32-bit x86 build matching the original DLL architecture:

```bat
call "C:\Program Files (x86)\Microsoft Visual Studio\VC98\Bin\VCVARS32.BAT"
pushd \\roy-xp\c\devel\oar32
build_msvc.bat
```

which writes `x86\oar32.dll` and `x86\oar.exe`.

## Stand-alone usage

```text
oar a [-r] [-n] [-i] archive files...
oar e archive [directory\] [patterns...]
oar x archive [directory\] [patterns...]
oar l archive [patterns...]
oar d archive patterns...
oar n archive oldname newname
oar s archive [output.exe]
```

The DLL exports all original API functions (`Oar`, `OarOpenArchive`,
`OarFindFirst`, `OarFindNext`, getters/setters, `DllMain`, etc.).
