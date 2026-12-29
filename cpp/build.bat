@echo off
rem Build openlogbook.exe (native Win32) with MinGW-w64 g++ and put it in the openlogbook folder.
rem Output: ..\openlogbook.exe  plus  ..\libsqlite3-0.dll  (unless third_party\sqlite3.c is present: then one exe only)
setlocal
cd /d "%~dp0"
where g++ >nul 2>nul
if errorlevel 1 set "PATH=%LOCALAPPDATA%\Microsoft\WinGet\Packages\BrechtSanders.WinLibs.POSIX.UCRT_Microsoft.Winget.Source_8wekyb3d8bbwe\mingw64\bin;%PATH%"
where g++ >nul 2>nul || (echo g++ not found - install MinGW-w64 ^(winget install BrechtSanders.WinLibs.POSIX.UCRT^) & exit /b 1)
if not exist build mkdir build
rem HAMLOG_OUT: write the exe somewhere else (e.g. while openlogbook.exe is running)
if defined HAMLOG_OUT (set "OUT=%HAMLOG_OUT%") else (set OUT=..\openlogbook.exe)
set CXXFLAGS=-std=c++17 -O2 -ffunction-sections -fdata-sections -Wall -Wextra -Wno-missing-field-initializers -DUNICODE -D_UNICODE -D_WIN32_WINNT=0x0A00 -DWINVER=0x0A00
set SRCS=util sqlite database fields_gen bands adif net cat gps radios_gen rigctl rigdata rigdata_gen rigfile rigpanel voicekey cwcode cwkeyer cwdecode unzip datasources qrz backup ui night mapview splash app dialogs qsl spots clusters spotpost lan lan_ui contests grids guide undo logtools fillblanks wsjtx propwin timestats hears rfexposure cardview calendar programs formlayout netlog main
set OBJS=
for %%f in (%SRCS%) do (
  echo Compiling %%f.cpp
  g++ %CXXFLAGS% -c src\%%f.cpp -o build\%%f.o || exit /b 1
  call set "OBJS=%%OBJS%% build\%%f.o"
)
echo Compiling resources
windres -I res res\openlogbook.rc -O coff -o build\openlogbook_res.o || exit /b 1

if exist third_party\sqlite3.c (
  echo Compiling SQLite amalgamation
  gcc -O2 -DSQLITE_THREADSAFE=1 -DSQLITE_DEFAULT_WAL_SYNCHRONOUS=1 -c third_party\sqlite3.c -o build\sqlite3.o || exit /b 1
  set SQLITE=build\sqlite3.o
) else (
  if not exist build\libsqlite3dll.a (
    for /f "delims=" %%d in ('where libsqlite3-0.dll') do copy /y "%%d" build\ >nul
    pushd build
    gendef libsqlite3-0.dll && dlltool -d libsqlite3-0.def -l libsqlite3dll.a -D libsqlite3-0.dll
    popd
  )
  set SQLITE=build\libsqlite3dll.a
  copy /y build\libsqlite3-0.dll ..\ >nul
)
rem MinGW links its own default manifest; an empty stand-in lets ours (visual styles, DPI, UTF-8) be the only one
if not exist build\nomanifest\default-manifest.o (
  if not exist build\nomanifest mkdir build\nomanifest
  echo.> build\nomanifest\empty.c
  gcc -c build\nomanifest\empty.c -o build\nomanifest\default-manifest.o || exit /b 1
)
echo Linking %OUT%
rem -s and --gc-sections: no debug symbols and no unused code in the exe (a third smaller)
g++ -Bbuild\nomanifest\ -municode -mwindows -static -s -Wl,--gc-sections -o %OUT% %OBJS% build\openlogbook_res.o %SQLITE% ^
  -lgdiplus -lwinmm -lwinhttp -lcomctl32 -lws2_32 -lsetupapi -lshlwapi -luxtheme -lole32 -luuid -lcomdlg32 -lshell32 -lgdi32 -luser32 -ladvapi32 || exit /b 1
echo Built %OUT%
