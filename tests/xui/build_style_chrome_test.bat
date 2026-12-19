@echo off
setlocal
cd /d "%~dp0..\.." || exit /b 1
call tools\build\ensure_xge_dll.bat || exit /b 1
python tests\xui\run_internal.py --sdk "build" --link gcc -O1 -g -Wall -Wextra -Werror -Wno-unused-parameter -Wno-unused-function -Wno-cast-function-type tests\xui\xui_style_chrome_test.c -o build\xui_style_chrome_test.exe || exit /b 1
build\xui_style_chrome_test.exe %*
exit /b %errorlevel%
