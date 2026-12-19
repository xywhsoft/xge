@echo off
setlocal
cd /d "%~dp0\..\.."
call tools\build\ensure_xge_dll.bat
if errorlevel 1 exit /b 1
if not exist build\document mkdir build\document || exit /b 1
python tests\xui\run_internal.py --sdk "build" --link gcc -std=c11 -O2 -g -Wall -Wextra -Werror -o build\document\xui_document_boundary_delete_test.exe tests\xui\xui_document_boundary_delete_test.c -lm -lws2_32 -liphlpapi -lgdi32 -luser32 -lshell32 -lole32 -lwinmm -lavrt
if errorlevel 1 exit /b 1
set PATH=%CD%\build;%PATH%
build\document\xui_document_boundary_delete_test.exe
exit /b %errorlevel%
