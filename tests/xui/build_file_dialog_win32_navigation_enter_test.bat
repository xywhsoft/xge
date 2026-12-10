@echo off
setlocal
rem Usage: build_file_dialog_win32_navigation_enter_test.bat [SDK_DIR] [OUT_DIR] [/build-only ^| --inaccessible-address ^| --inaccessible-row ^| --directory-scroll ^| --toolbar-failure ^| --places-failure ^| --selected-folder-failure ^| --active-rename ^| --find-reentry]
set "SDK_DIR=%~f1"
set "OUT_DIR=%~f2"
cd /d "%~dp0..\.." || exit /b 1
if not defined SDK_DIR (
    call tools\build\ensure_xge_dll.bat || exit /b 1
    set "SDK_DIR=%CD%\build"
)
if not exist "%SDK_DIR%\xge.dll" exit /b 1
if not exist "%SDK_DIR%\xge.lib" exit /b 1
if not defined OUT_DIR set "OUT_DIR=%TEMP%\xui-file-dialog-navigation-enter-%RANDOM%-%RANDOM%"
if exist "%OUT_DIR%" exit /b 1
mkdir "%OUT_DIR%" || exit /b 1
copy /b "%SDK_DIR%\xge.dll" "%OUT_DIR%\xge.dll" >nul || exit /b 1
set "TEST=%OUT_DIR%\xui_file_dialog_win32_navigation_enter_test.exe"
gcc -std=c11 -O2 -Wall -Wextra -Werror -Wno-unused-parameter -Wno-unused-function -Wno-cast-function-type -DXGE_DLL -DXUI_DLL -DXGE_DEBUGMODE=0 "-I%SDK_DIR%/source/include" @config/includes.rsp tests\xui\xui_file_dialog_win32_navigation_enter_test.c tests\xui\xui_test_proxy.c "%SDK_DIR%\xge.lib" -o "%TEST%" -Wl,--no-insert-timestamp -lm -lws2_32 -liphlpapi -lgdi32 -luser32 -lshell32 -lopengl32 -lole32 -loleaut32 -lwinmm -lavrt -ladvapi32
if errorlevel 1 exit /b 1
if /i "%~3"=="/build-only" exit /b 0
cd /d "%OUT_DIR%" || exit /b 1
if /i "%~3"=="--find-reentry" (
    "%TEST%" --find-reentry
    exit /b
)
if /i "%~3"=="--active-rename" (
    "%TEST%" --active-rename
    exit /b
)
if /i "%~3"=="--selected-folder-failure" (
    "%TEST%" --selected-folder-failure
    exit /b
)
if /i "%~3"=="--places-failure" (
    "%TEST%" --places-failure
    exit /b
)
if /i "%~3"=="--toolbar-failure" (
    "%TEST%" --toolbar-failure
    exit /b
)
if /i "%~3"=="--directory-scroll" (
    "%TEST%" --directory-scroll
    exit /b
)
if /i "%~3"=="--inaccessible-address" (
    "%TEST%" --inaccessible-address
    exit /b
)
if /i "%~3"=="--inaccessible-row" (
    "%TEST%" --inaccessible-row
    exit /b
)
"%TEST%"
exit /b %errorlevel%
