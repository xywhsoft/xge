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
if not exist "%SDK_DIR%\link.rsp" exit /b 1

if not defined OUT_DIR set "OUT_DIR=%TEMP%\xui-table-grid-popup-anchor-%RANDOM%-%RANDOM%"
if exist "%OUT_DIR%" (
    echo Output directory already exists: "%OUT_DIR%" 1>&2
    exit /b 1
)
md "%OUT_DIR%" || exit /b 1
copy /y "%SDK_DIR%\xge.dll" "%OUT_DIR%\xge.dll" >nul || exit /b 1
set "TMP=%OUT_DIR%"
set "TEMP=%OUT_DIR%"
set "TMPDIR=%OUT_DIR%"

set "TEST=xui_table_grid_win32_popup_anchor_test.exe"
python tests\xui\run_internal.py --sdk "%SDK_DIR%" --link gcc -std=c11 -O2 -Wall -Wextra -Werror -o "%OUT_DIR%\%TEST%" tests\xui\xui_table_grid_win32_popup_anchor_test.c -Wl,--no-insert-timestamp -lgdi32 -luser32 -lm
if errorlevel 1 exit /b 1
pushd "%OUT_DIR%" || exit /b 1
"%TEST%"
set "RESULT=%errorlevel%"
popd
exit /b %RESULT%
