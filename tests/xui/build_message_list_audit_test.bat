@echo off
setlocal
set OUT_DIR=build
set OUT=%OUT_DIR%\xui_message_list_audit_test.exe
set SRC=tests\xui\xui_message_list_audit_test.c
set FLAGS=-O2 -g -Wall -Wextra -Wno-unused-parameter -Wno-unused-function -Wno-cast-function-type %MESSAGE_LIST_TEST_FLAGS%
set LIBS= -lm -lws2_32 -liphlpapi -lgdi32 -luser32 -lshell32 -lole32 -loleaut32 -luuid -limm32 -lwinmm -lavrt
call tools\build\ensure_xge_dll.bat
if errorlevel 1 exit /b 1
if not exist %OUT_DIR% mkdir %OUT_DIR% || exit /b 1
python tests\xui\run_internal.py --sdk "build" --link gcc %FLAGS% -o %OUT% %SRC% %LIBS%
if errorlevel 1 exit /b 1
set PATH=%CD%\build;%PATH%
%OUT% %*
exit /b %errorlevel%
