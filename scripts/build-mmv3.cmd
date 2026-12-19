@echo off
setlocal
rem Usage from a recursive checkout with the retcomm cmake-clang-v1 pack installed:
rem scripts\build-mmv3.cmd "path to the original PAL .cue"
if "%~1"=="" (
    echo Supply the path to your PAL disc cue file.
    exit /b 2
)
set "disc=%~f1"
if not exist "%disc%" exit /b 2
if not defined RETCOMM_TOOLCHAIN_DIR set "RETCOMM_TOOLCHAIN_DIR=%USERPROFILE%\.local\share\retcomm\toolchains\cmake-clang-v1\latest"
set "tc=%RETCOMM_TOOLCHAIN_DIR%"
if not exist "%tc%\python\python.exe" (
    echo Install the retcomm cmake-clang-v1 toolchain first.
    exit /b 2
)
pushd "%~dp0.." || exit /b 2
set "PATH=%tc%\bin;%tc%\python;%tc%\deps\bin;%PATH%"
set "CMAKE_PREFIX_PATH=%tc%\deps"
set "CMAKE_BUILD_PARALLEL_LEVEL=2"
set "PYTHONUTF8=1"
set "PYTHONDONTWRITEBYTECODE=1"
set "CC=%tc%\bin\clang.exe"
set "CXX=%tc%\bin\clang++.exe"
rem Use the interpreter for overlays, as in the eight-controller playtest.
if exist "generated\overlays_static.c" (
    echo This checkout already contains a static overlay shard. Use a clean checkout.
    goto failed
)
python -Bu psxrecomp/psxrecomp_cli.py generate --config game.toml --project-root . --disc "%disc%" --no-toolchain-download --no-aot-static
if errorlevel 1 goto failed
python -Bu psxrecomp/psxrecomp_cli.py rebuild --config game.toml --project-root . --build-dir build --no-toolchain-download --no-pgo ^
    --cmake-extra=-DCMAKE_BUILD_TYPE=Release --cmake-extra=-DPSX_BUILD_MODE=release --cmake-extra=-DPSX_DEBUG_TOOLS=OFF ^
    --cmake-extra=-DMMV3_MAX_PLAYERS=8 --cmake-extra=-DMMV3_WINDOWS_RAW_MULTITAP=ON --cmake-extra=-DPSX_SDL_BACKEND=SDL3 ^
    --cmake-extra=-DPSXRECOMP_BIOS_STEMS=OpenBIOS --cmake-extra=-DCMAKE_EXPORT_COMPILE_COMMANDS=ON "--cmake-extra=-DZLIB_ROOT=%tc%/deps"
if errorlevel 1 goto failed
popd
exit /b 0
:failed
popd
exit /b 1
