@echo off
setlocal
rem Use a prebuilt SDK and a separate output directory.
if "%~2"=="" exit /b 2
set "runtime=%~f1"
set "output=%~f2"
if /i "%runtime%"=="%output%" exit /b 2
cd /d "%~dp0\..\.." || exit /b 1
if not exist "%runtime%\link.rsp" exit /b 1
if not exist "%output%" mkdir "%output%" || exit /b 1
copy /y "%runtime%\xge.dll" "%output%\xge.dll" >nul || exit /b 1
python tests\xui\run_internal.py --sdk "%runtime%" --link gcc -std=c11 -O2 -Wall -Wextra -Werror -Wno-unused-parameter ^
    -o "%output%\xui_document_editor_win32_retained_range_test.exe" ^
    tests\xui\xui_document_editor_win32_retained_range_test.c ^
 -lole32 -loleaut32 -luuid -lgdi32 -luser32
if errorlevel 1 exit /b 1
"%output%\xui_document_editor_win32_retained_range_test.exe" || exit /b 1
for %%M in (--nested-editor --nested-view --clone-scale --table-geometry --source-geometry --live-geometry --reverse-live --rtl-rendered) do (
    "%output%\xui_document_editor_win32_retained_range_test.exe" %%M || exit /b 1
)
exit /b 0
