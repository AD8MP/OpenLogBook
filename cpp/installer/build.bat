@echo off
rem Build the installer, ..\..\OpenLogBook-Setup-x.y.z.exe, from the openlogbook.exe built before it (run ..\build.bat first).
setlocal
cd /d "%~dp0"
where g++ >nul 2>nul
if errorlevel 1 set "PATH=%LOCALAPPDATA%\Microsoft\WinGet\Packages\BrechtSanders.WinLibs.POSIX.UCRT_Microsoft.Winget.Source_8wekyb3d8bbwe\mingw64\bin;%PATH%"
where g++ >nul 2>nul || (echo g++ not found - see ..\build.bat & exit /b 1)
if not exist build\nomanifest mkdir build\nomanifest
echo.> build\nomanifest\empty.c
gcc -c build\nomanifest\empty.c -o build\nomanifest\default-manifest.o || exit /b 1
set FLAGS=-std=c++17 -O2 -Wall -Wextra -Wno-missing-field-initializers -DUNICODE -D_UNICODE -D_WIN32_WINNT=0x0A00 -static -s
set LIBS=-lcabinet -lversion -lcomctl32 -lole32 -luuid -lshell32 -lgdi32 -luser32 -ladvapi32
g++ %FLAGS% -o build\pack.exe pack.cpp -lcabinet -lversion || exit /b 1
for /f %%v in ('build\pack.exe version') do set VER=%%v
if not defined VER exit /b 1
windres -DUNINSTALL setup.rc -O coff -o build\uninstall_res.o || exit /b 1
g++ %FLAGS% -DUNINSTALL -Bbuild\nomanifest\ -municode -mwindows -o build\uninstall.exe setup.cpp build\uninstall_res.o %LIBS% || exit /b 1
build\pack.exe files || exit /b 1
windres setup.rc -O coff -o build\setup_res.o || exit /b 1
g++ %FLAGS% -Bbuild\nomanifest\ -municode -mwindows -o ..\..\OpenLogBook-Setup-%VER%.exe setup.cpp build\setup_res.o %LIBS% || exit /b 1
echo Built OpenLogBook-Setup-%VER%.exe
