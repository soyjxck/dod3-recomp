@echo off
rem Windows build: clang-cl (LLVM) inside a Visual Studio developer environment.
rem Usage:  tools\build_win.bat [configure|build|all] [ninja args]   (default: all)
rem Builds the 1.01 update's lift (recompiled_101/) into build. DOD3_EBOOT=100
rem builds the disc version (recompiled/, unmaintained) into build_100.
rem
rem Needs Visual Studio 2022 or newer (the Build Tools are enough), LLVM with
rem clang-cl (on PATH, or in C:\Program Files\LLVM), CMake and Ninja, and
rem vcpkg (VCPKG_ROOT, or C:\vcpkg): the configure step builds zlib and SDL2
rem into the build folder as vcpkg.json pins them (docs\BUILDING.md).
rem PS3RECOMP_DLSS_SDK=<the DLSS folder of NVIDIA's DLSS SDK> in the environment
rem configures a build with DLSS (docs\BUILDING.md); a build folder keeps it.
rem DOD3_X86_LEVEL=<level> in the environment sets the lifted code's x86 level
rem (CMake's option of that name; default x86-64-v3, which needs AVX2):
rem x86-64-v2 makes the NoAVX2 build (docs\BUILDING.md). The build folder
rem keeps the level it was given until it is given another.
rem DOD3_VS_PATH=<a Visual Studio's folder> in the environment builds with that
rem Visual Studio where more than one is installed (default: the newest). A
rem release is built with Visual Studio 2022's, the one whose runtime
rem tools\package_win.sh ships (docs\BUILDING.md).
setlocal
set ACTION=%1
if "%ACTION%"=="" set ACTION=all
set BDIR=build
set EBOOT_ARG=-DDOD3_EBOOT=101
set RECOMP=recompiled_101
if "%DOD3_EBOOT%"=="100" set BDIR=build_100
if "%DOD3_EBOOT%"=="100" set EBOOT_ARG=-DDOD3_EBOOT=100
if "%DOD3_EBOOT%"=="100" set RECOMP=recompiled
if not defined VCPKG_ROOT set VCPKG_ROOT=C:\vcpkg
set DLSS_ARG=
if defined PS3RECOMP_DLSS_SDK set DLSS_ARG=-DPS3RECOMP_DLSS_SDK="%PS3RECOMP_DLSS_SDK:\=/%"
set LEVEL_ARG=
if defined DOD3_X86_LEVEL set LEVEL_ARG=-DDOD3_X86_LEVEL=%DOD3_X86_LEVEL%

set VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe
set VCVARS=
if exist "%VSWHERE%" for /f "usebackq delims=" %%i in (`"%VSWHERE%" -products * -latest -property installationPath`) do set VCVARS=%%i\VC\Auxiliary\Build\vcvars64.bat
if not exist "%VCVARS%" set VCVARS=%ProgramFiles(x86)%\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat
if defined DOD3_VS_PATH set VCVARS=%DOD3_VS_PATH%\VC\Auxiliary\Build\vcvars64.bat
if not exist "%VCVARS%" echo build_win: Visual Studio was not found (vcvars64.bat) & exit /b 1
rem A Visual Studio that carries its own vcpkg sets VCPKG_ROOT to it in its
rem prompt: the one chosen above is kept.
set DOD3_VCPKG_ROOT=%VCPKG_ROOT%
call "%VCVARS%" >nul
set VCPKG_ROOT=%DOD3_VCPKG_ROOT%
rem vcpkg builds its libraries with the Visual Studio this build uses, not
rem the newest one installed: they then need no newer Visual C++ runtime
rem than dod3.exe does.
if not defined VCPKG_VISUAL_STUDIO_PATH for %%d in ("%VCVARS%\..\..\..\..") do set VCPKG_VISUAL_STUDIO_PATH=%%~fd
for %%c in (clang-cl.exe) do set CLANGCL=%%~$PATH:c
if not defined CLANGCL set CLANGCL=%ProgramFiles%\LLVM\bin\clang-cl.exe
if not exist "%CLANGCL%" echo build_win: clang-cl was not found (install LLVM) & exit /b 1
for %%c in (cmake.exe) do set CMAKE=%%~$PATH:c
if not defined CMAKE set CMAKE=%ProgramFiles%\CMake\bin\cmake.exe
if not exist "%CMAKE%" echo build_win: cmake was not found & exit /b 1

cd /d "%~dp0.."
if "%ACTION%"=="build" goto build
rem RECOMP_DIR is passed every time: a build folder's cache would otherwise
rem keep the other version's lift. VCPKG_MANIFEST_MODE=ON makes vcpkg stop
rem at a build folder first configured before vcpkg.json was there (its
rem cache holds the libraries of vcpkg's own folder; docs\BUILDING.md).
"%CMAKE%" -S . -B %BDIR% -G Ninja %EBOOT_ARG% %LEVEL_ARG% -DRECOMP_DIR="%CD:\=/%/%RECOMP%" ^
  -DCMAKE_BUILD_TYPE=Release %DLSS_ARG% ^
  -DCMAKE_C_COMPILER="%CLANGCL:\=/%" ^
  -DCMAKE_CXX_COMPILER="%CLANGCL:\=/%" ^
  -DCMAKE_TOOLCHAIN_FILE="%VCPKG_ROOT:\=/%/scripts/buildsystems/vcpkg.cmake" ^
  -DVCPKG_TARGET_TRIPLET=x64-windows ^
  -DVCPKG_MANIFEST_MODE=ON
if %errorlevel% neq 0 exit /b 1
if "%ACTION%"=="configure" exit /b 0
:build
"%CMAKE%" --build %BDIR% -- %2 %3 %4
exit /b %errorlevel%
