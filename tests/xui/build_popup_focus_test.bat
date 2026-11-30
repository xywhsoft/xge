@echo off
setlocal
cd /d "%~dp0..\.."
set OUT=build\xui_popup_focus_test.exe
call tools\build\ensure_xge_dll.bat
if errorlevel 1 exit /b %errorlevel%
gcc -O1 -g -Wall -Wextra -Wno-unused-parameter -Wno-unused-function -Wno-cast-function-type -DXGE_DLL -DXGE_DEBUGMODE=0 @config/includes.rsp -o %OUT% tests\xui\xui_popup_focus_test.c build\xge.lib -lm -lws2_32 -liphlpapi -lgdi32 -luser32 -lshell32 -lopengl32 -lole32 -loleaut32 -lwinmm -lavrt
if errorlevel 1 exit /b %errorlevel%
%OUT% %*
exit /b %errorlevel%
