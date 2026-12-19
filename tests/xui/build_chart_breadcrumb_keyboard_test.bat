@echo off
setlocal

set OUT_DIR=build
set OUT=%OUT_DIR%\xui_chart_breadcrumb_keyboard_test.exe
set SRC=tests\xui\xui_chart_breadcrumb_keyboard_test.c
set FLAGS=-O2 -Wall -Wextra -Wno-unused-parameter -Wno-unused-function -Wno-cast-function-type
set LIBS= -lm -lws2_32 -liphlpapi -lgdi32 -luser32 -lshell32 -lopengl32 -lole32 -lwinmm -lavrt

where gcc >nul 2>nul
if errorlevel 1 exit /b 1
if not exist %OUT_DIR% mkdir %OUT_DIR%
call tools\build\ensure_xge_dll.bat
if errorlevel 1 exit /b 1

python tests\xui\run_internal.py --sdk "build" --link gcc %FLAGS% -o %OUT% %SRC% %LIBS%
if errorlevel 1 exit /b 1
%OUT%
exit /b %errorlevel%
