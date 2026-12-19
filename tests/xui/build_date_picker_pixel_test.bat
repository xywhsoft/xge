@echo off
setlocal
call tools\build\ensure_xge_dll.bat
if errorlevel 1 exit /b %errorlevel%
python tests\xui\run_internal.py --sdk "build" --link gcc -O2 -Wall -Wextra -Werror -Wno-unused-parameter -Wno-unused-function -Wno-cast-function-type -o build\xui_date_picker_pixel_test.exe tests\xui\xui_date_picker_pixel_test.c -lm -lws2_32 -liphlpapi -lgdi32 -luser32 -lshell32 -lopengl32 -lole32 -lwinmm -lavrt
if errorlevel 1 exit /b %errorlevel%
build\xui_date_picker_pixel_test.exe
exit /b %errorlevel%
