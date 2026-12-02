@echo off
setlocal
rem Optional: pass a prebuilt DLL/import directory and a separate output directory.
set "runtime=%~f1"
set "output=%~f2"
cd /d "%~dp0\..\.." || exit /b 1
if defined runtime if not defined output exit /b 2
if not defined runtime (
    call tools\build\ensure_xge_dll.bat
    if errorlevel 1 exit /b 1
    set "runtime=%CD%\build"
)
if not defined output set "output=%CD%\build\document\cell-line-keys"
if /i "%runtime%"=="%output%" exit /b 2
if not exist "%runtime%\xge.dll" exit /b 1
if not exist "%runtime%\xge.lib" exit /b 1
if not exist "%output%" mkdir "%output%" || exit /b 1
copy /y "%runtime%\xge.dll" "%output%\xge.dll" >nul || exit /b 1
gcc -std=c11 -O2 -Wall -Wextra -Werror -DXGE_DLL -DXUI_DLL @config/includes.rsp ^
    -o "%output%\xui_document_win32_cell_line_keys_test.exe" ^
    tests\xui\xui_document_win32_cell_line_keys_test.c "%runtime%\xge.lib" -luser32
if errorlevel 1 exit /b 1
"%output%\xui_document_win32_cell_line_keys_test.exe" "%SystemRoot%\Fonts\arial.ttf"
exit /b %errorlevel%
