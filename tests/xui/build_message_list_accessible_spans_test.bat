@echo off
setlocal
call tools\build\ensure_xge_dll.bat
if %errorlevel% neq 0 exit /b 1
if not exist build\document mkdir build\document
python tests\xui\run_internal.py --sdk "build" --link gcc -std=c11 -O2 -Wall -Wextra -Werror -o build\document\xui_message_list_accessible_spans_test.exe tests\xui\xui_message_list_accessible_spans_test.c -lm -lws2_32 -liphlpapi -lgdi32 -luser32 -lshell32 -lole32 -lwinmm -lavrt
if %errorlevel% neq 0 exit /b 1
set PATH=%CD%\build;%PATH%
build\document\xui_message_list_accessible_spans_test.exe %*
exit /b %errorlevel%
