@echo off
setlocal
set OUT=build\xui_table_view_pixel_test.exe
set EVIDENCE=build\table-view-pixels
call tools\build\ensure_xge_dll.bat
if errorlevel 1 exit /b %errorlevel%
python tests/xui/run_internal.py --sdk build --link gcc -O2 -Wall -Wextra -Wno-unused-parameter tests\xui\xui_table_view_pixel_test.c -o "%OUT%"
if errorlevel 1 exit /b %errorlevel%
if not exist "%EVIDENCE%" mkdir "%EVIDENCE%"
if errorlevel 1 exit /b %errorlevel%
"%OUT%" "%EVIDENCE%" thin
exit /b %errorlevel%
