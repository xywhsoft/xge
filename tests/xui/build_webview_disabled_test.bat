@echo off
setlocal
cd /d "%~dp0\..\.."

rem Verify the public WebView API remains available when the optional WebView2
rem backend is not compiled. Enable test exports in this isolated DLL for the
rem internal provider assertions; regular production builds do not export them.
set "XUI_ENABLE_WEBVIEW2="
set "XUI_WEBVIEW_TEST_EXPORTS="
call tools\build\build_dll.bat default build\webview-disabled --define XUI_WEBVIEW_TEST_EXPORTS=1
if errorlevel 1 exit /b 1

gcc -std=c11 -O2 -Wall -Wextra -Werror -DXGE_DLL -DXUI_DLL -DXUI_WEBVIEW_TEST_EXPORTS @config/includes.rsp ^
    -o build\webview-disabled\xui_webview_disabled_test.exe ^
    tests\xui\xui_webview_disabled_test.c ^
    build\webview-disabled\xge.lib -lole32 -luuid -lgdi32 -luser32
if errorlevel 1 exit /b 1

build\webview-disabled\xui_webview_disabled_test.exe
exit /b %errorlevel%
