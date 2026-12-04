@echo off
setlocal
rem Optional arguments: SDK directory and executable output directory.
set "SDK_DIR=%~f1"
set "OUT_DIR=%~f2"
cd /d "%~dp0..\.." || exit /b 1
if not defined SDK_DIR (
    call tools\build\ensure_xge_dll.bat || exit /b 1
    set "SDK_DIR=%CD%\build"
)
if not defined OUT_DIR set "OUT_DIR=%SDK_DIR%"
if not exist "%SDK_DIR%\xge.dll" exit /b 1
if not exist "%SDK_DIR%\xge.lib" exit /b 1
if not exist "%OUT_DIR%" mkdir "%OUT_DIR%" || exit /b 1
if /i not "%SDK_DIR%"=="%OUT_DIR%" copy /Y "%SDK_DIR%\xge.dll" "%OUT_DIR%\xge.dll" >nul || exit /b 1
set "TEST=%OUT_DIR%\xui_split_layout_win32_range_test.exe"
gcc -std=c11 -O2 -Wall -Wextra -Werror -Wno-unused-parameter -Wno-unused-function -DXGE_DLL -DXUI_DLL @config/includes.rsp -o "%TEST%" tests\xui\xui_split_layout_win32_range_test.c tests\xui\xui_test_proxy.c "%SDK_DIR%\xge.lib" -lm -lole32 -loleaut32 -luuid -lgdi32 -luser32 || exit /b 1
for %%C in (0 1 2 3) do (
    "%TEST%" %%C || exit /b 1
)
exit /b 0
