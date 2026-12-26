# C89 reconstruction of Common Archivers Library oar32.dll
# Works with mingw32-make (C:\msys64\mingw64\bin on PATH).

CC = gcc
WINDRES = windres
CFLAGS = -std=c89 -pedantic -Wall -O2 -Isrc
LDLIBS = -limagehlp -lcomctl32 -lgdi32 -luser32 -lkernel32

OBJS = src/codec.o src/core.o

all: oar32.dll oar.exe

src/resource.o: src/resource.rc res/sfx1.bin res/sfx2.bin
	$(WINDRES) src/resource.rc -O coff -o src/resource.o

src/%.o: src/%.c src/oar.h src/oar_internal.h
	$(CC) $(CFLAGS) -c $< -o $@

oar32.dll: $(OBJS) src/resource.o src/oar32.def
	$(CC) -shared -o oar32.dll $(OBJS) src/resource.o src/oar32.def $(LDLIBS)

oar.exe: src/cli.o $(OBJS) src/resource.o
	$(CC) $(CFLAGS) -o oar.exe src/cli.o $(OBJS) src/resource.o $(LDLIBS)

clean:
	-powershell -NoProfile -Command "Remove-Item -Force -ErrorAction SilentlyContinue src\*.o,oar32.dll,oar.exe"

.PHONY: all clean
