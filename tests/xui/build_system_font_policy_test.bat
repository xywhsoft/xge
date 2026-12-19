@echo off
setlocal

call tools\build\ensure_xge_dll.bat
if %errorlevel% neq 0 exit /b %errorlevel%

python tests\xui\run_internal.py --sdk "build" --link gcc -std=c11 -O2 -Wall -Wextra -Werror -Wno-unused-parameter -Wno-unused-function ^
 ^
    -o build\xui_system_font_policy_test.exe ^
    tests\xui\xui_system_font_policy_test.c ^
 -lm -lws2_32 -liphlpapi -lgdi32 -luser32 -lshell32 -lole32 -lwinmm -lavrt
if %errorlevel% neq 0 exit /b %errorlevel%

build\xui_system_font_policy_test.exe
exit /b %errorlevel%
