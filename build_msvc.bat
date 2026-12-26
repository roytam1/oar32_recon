@echo off
rem Optional MSVC6 (32-bit x86) build.  The default mingw32-make build produces
rem the 64-bit oar32.dll/oar.exe in the repository root.
call "C:\Program Files (x86)\Microsoft Visual Studio\VC98\Bin\VCVARS32.BAT"
if not exist x86 mkdir x86
cl /nologo /c /O2 /W3 /Isrc /Fox86\ src\codec.c src\core.c src\cli.c
if errorlevel 1 exit /b 1
rc /fo x86\resource.res src\resource.rc
if errorlevel 1 exit /b 1
link /nologo /DLL /DEF:src\oar32_x86.def /OUT:x86\oar32.dll x86\codec.obj x86\core.obj x86\resource.res kernel32.lib user32.lib gdi32.lib comctl32.lib imagehlp.lib
if errorlevel 1 exit /b 1
link /nologo /SUBSYSTEM:CONSOLE /OUT:x86\oar.exe x86\cli.obj x86\codec.obj x86\core.obj x86\resource.res kernel32.lib user32.lib gdi32.lib comctl32.lib imagehlp.lib
if errorlevel 1 exit /b 1
echo Built x86\oar32.dll and x86\oar.exe
