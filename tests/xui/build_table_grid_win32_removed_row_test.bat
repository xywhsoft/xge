@echo off
setlocal
set "SDK_DIR=%~f1"
set "OUT_DIR=%~f2"
cd /d "%~dp0..\.." || exit /b 1

if not defined SDK_DIR (
    call tools\build\ensure_xge_dll.bat || exit /b 1
    set "SDK_DIR=build"
)
if not exist "%SDK_DIR%\xge.dll" exit /b 1
if not exist "%SDK_DIR%\xge.lib" exit /b 1

if not defined OUT_DIR set "OUT_DIR=%TEMP%\xui-table-grid-removed-row-%RANDOM%-%RANDOM%"
if exist "%OUT_DIR%" (
    echo Output directory already exists: "%OUT_DIR%" 1>&2
    exit /b 1
)
md "%OUT_DIR%" || exit /b 1
copy /y "%SDK_DIR%\xge.dll" "%OUT_DIR%\xge.dll" >nul || exit /b 1

set "TEST=%OUT_DIR%\xui_table_grid_win32_removed_row_test.exe"
gcc -std=c11 -O2 -Wall -Wextra -Werror -DXGE_DLL -DXUI_DLL -DXGE_DEBUGMODE=0 @config/includes.rsp -o "%TEST%" tests\xui\xui_table_grid_win32_removed_row_test.c tests\xui\xui_test_proxy.c "%SDK_DIR%\xge.lib" -Wl,--no-insert-timestamp -lgdi32 -luser32 -lm
if errorlevel 1 exit /b 1
"%TEST%"
exit /b %errorlevel%
