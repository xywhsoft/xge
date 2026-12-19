@echo off
setlocal
set "runtime=%~f1"
cd /d "%~dp0\..\.." || exit /b 1
if not defined runtime (
    call tools\build\ensure_xge_dll.bat || exit /b 1
    set "runtime=%CD%\build"
)
if not exist "%runtime%\xge.dll" exit /b 1
if not exist "%runtime%\link.rsp" exit /b 1
for %%T in (xui_page_focus_outline_test xui_scroll_view_nested_focus_test) do (
    python tests\xui\run_internal.py --sdk "%runtime%" --link gcc -O2 -Wall -Wextra -Werror -Wno-unused-parameter -Wno-unused-function -Wno-cast-function-type -o "%runtime%\%%T.exe" tests\xui\%%T.c -lm -luser32 -lole32
    if errorlevel 1 exit /b 1
    "%runtime%\%%T.exe"
    if errorlevel 1 exit /b 1
)
exit /b 0
