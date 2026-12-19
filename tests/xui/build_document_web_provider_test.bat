@echo off
setlocal
cd /d "%~dp0\..\.."
set "OUT_DIR=build\webview"
if not "%~1"=="" set "OUT_DIR=%~1"
if not exist "%OUT_DIR%\xge.lib" (
    echo Build the optional WebView2 DLL first with build_webview_widget_test.bat. 1>&2
    exit /b 1
)
python tests\xui\run_internal.py --sdk "%OUT_DIR%" --link gcc -std=c11 -O2 -Wall -Wextra -Werror -DXUI_WEBVIEW_TEST_EXPORTS -o "%OUT_DIR%\xui_document_web_provider_test.exe" tests\xui\xui_document_web_provider_test.c -lole32 -luuid -lgdi32 -luser32
if %errorlevel% neq 0 exit /b 1
"%OUT_DIR%\xui_document_web_provider_test.exe"
exit /b %errorlevel%
