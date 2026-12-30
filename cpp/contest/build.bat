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
if "%~1"=="part" goto part
set OBJS=
for %%f in (module fieldday qsoparty sectmap) do (
  echo Compiling shared\%%f.cpp
  g++ %CXXFLAGS% -c shared\%%f.cpp -o ..\build\contest\%%f.o || exit /b 1
  call set "OBJS=%%OBJS%% ..\build\contest\%%f.o"
)
rem a library, so that each module takes only the shared files it uses
if exist ..\build\contest\libshared.a del ..\build\contest\libshared.a
call ar rcs ..\build\contest\libshared.a %%OBJS%% || exit /b 1
rem four at a time; each worker takes every fourth module and leaves a file when it is done
del ..\build\contest\part*.* 2>nul
for /l %%k in (0,1,3) do start "" /b cmd /c ""%~f0" part %%k"
:wait
ping -n 2 127.0.0.1 >nul
for /l %%k in (0,1,3) do if not exist ..\build\contest\part%%k.done goto wait
if exist ..\build\contest\part*.fail (echo A module failed & exit /b 1)
echo Built the contest modules in ..\..\contest
exit /b 0

:part
setlocal enabledelayedexpansion
set /a n=0
for %%s in (*.cpp) do (
  set /a m=n %% 4, n+=1
  if !m!==%2 (
    echo Building %%~ns.dll
    call :one "%%~ns" || echo %%~ns> ..\build\contest\part%2.fail
  )
)
echo done> ..\build\contest\part%2.done
exit /b 0

:one
windres "%~1.rc" -O coff -o ..\build\contest\this%m%.res.o || exit /b 1
g++ %CXXFLAGS% -c "%~1.cpp" -o ..\build\contest\this%m%.o || exit /b 1
g++ -B..\build\nomanifest\ -shared -static -s -Wl,--gc-sections,--exclude-all-symbols -o "..\..\contest\%~1.dll" ..\build\contest\this%m%.o ..\build\contest\this%m%.res.o ..\build\contest\libshared.a ..\build\util.o ..\build\ui.o ..\build\night.o ..\build\bands.o -lgdiplus -lcomctl32 -lshlwapi -luxtheme -lole32 -luuid -lcomdlg32 -lshell32 -lgdi32 -luser32 -ladvapi32
exit /b
