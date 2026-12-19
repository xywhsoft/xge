@echo off
setlocal
cd /d "%~dp0\..\..\.."
call tools\build\ensure_xge_dll.bat
if errorlevel 1 exit /b 1
gcc -std=c11 -O2 -Wall -Wextra -DXGE_DLL -DXUI_DLL -include build\xge_build_config.h @config\includes.rsp examples\xui\xui_editors_indicators\main.c build\xge.lib -o build\xui_editors_indicators.exe
exit /b %errorlevel%
