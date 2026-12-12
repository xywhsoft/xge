@echo off
setlocal
rem Optional arguments: SDK directory, executable output directory.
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
set "TEST=%OUT_DIR%\xui_table_view_win32_identity_test.exe"
gcc -std=c11 -O2 -Wall -Wextra -Werror -Wno-unused-parameter -Wno-unused-function -DXGE_DLL -DXUI_DLL -DXGE_DEBUGMODE=0 @config/includes.rsp -o "%TEST%" tests\xui\xui_table_view_win32_accessibility_test.c tests\xui\xui_test_proxy.c "%SDK_DIR%\xge.lib" -luser32 -lole32 -loleaut32 -luuid -lm || exit /b 1
"%TEST%" || exit /b 1
for %%M in (--column-identity --row-identity --virtual-row-identity --owned-row-identity --merge-identity --owned-merge-identity --merge-selection --merge-refresh --inline-merge-refresh --merge-refresh-work --merge-refresh-events --inline-merge-refresh-events --batch-merge-refresh-events --inline-batch-merge-refresh-events --reenter-merge-refresh-events --inline-reenter-merge-refresh-events --selection-work --action-reentry --grid-edit) do (
    "%TEST%" %%M || exit /b 1
)
"%TEST%" --merge-refresh-late-work || exit /b 1
"%TEST%" --merge-spans-work || exit /b 1
exit /b 0
