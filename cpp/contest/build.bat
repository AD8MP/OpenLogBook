@echo off
rem Build every contest module: "contest\Name.cpp" and .rc make ..\..\contest\Name.dll. Run ..\build.bat (the program) first:
rem the modules use some of its object files.
setlocal
cd /d "%~dp0"
where g++ >nul 2>nul
if errorlevel 1 set "PATH=%LOCALAPPDATA%\Microsoft\WinGet\Packages\BrechtSanders.WinLibs.POSIX.UCRT_Microsoft.Winget.Source_8wekyb3d8bbwe\mingw64\bin;%PATH%"
if not exist ..\build\ui.o (echo Run ..\build.bat first & exit /b 1)
if not exist ..\build\contest mkdir ..\build\contest
if not exist ..\..\contest mkdir ..\..\contest
set CXXFLAGS=-std=c++17 -O2 -ffunction-sections -fdata-sections -Wall -Wextra -Wno-missing-field-initializers -DUNICODE -D_UNICODE -D_WIN32_WINNT=0x0A00 -DWINVER=0x0A00
set OBJS=
for %%f in (module fieldday qsoparty sectmap) do (
  echo Compiling shared\%%f.cpp
  g++ %CXXFLAGS% -c shared\%%f.cpp -o ..\build\contest\%%f.o || exit /b 1
  call set "OBJS=%%OBJS%% ..\build\contest\%%f.o"
)
rem a library, so that each module takes only the shared files it uses
if exist ..\build\contest\libshared.a del ..\build\contest\libshared.a
call ar rcs ..\build\contest\libshared.a %%OBJS%% || exit /b 1
for %%s in (*.cpp) do (
  echo Building %%~ns.dll
  windres "%%~ns.rc" -O coff -o ..\build\contest\this.res.o || exit /b 1
  g++ %CXXFLAGS% -c "%%s" -o ..\build\contest\this.o || exit /b 1
  call g++ -B..\build\nomanifest\ -shared -static -s -Wl,--gc-sections,--exclude-all-symbols -o "..\..\contest\%%~ns.dll" ..\build\contest\this.o ..\build\contest\this.res.o ..\build\contest\libshared.a ..\build\util.o ..\build\ui.o ..\build\bands.o -lgdiplus -lcomctl32 -lshlwapi -luxtheme -lole32 -luuid -lcomdlg32 -lshell32 -lgdi32 -luser32 -ladvapi32 || exit /b 1
)
echo Built the contest modules in ..\..\contest
