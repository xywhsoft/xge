@echo off
setlocal
rem Arguments: immutable SDK directory and a separate writable output directory.
set "SDK_DIR=%~f1"
set "OUT_DIR=%~f2"
if not defined SDK_DIR exit /b 2
if not defined OUT_DIR exit /b 2
if /i "%SDK_DIR%"=="%OUT_DIR%" exit /b 2
if not exist "%SDK_DIR%\xge.dll" exit /b 2
if not exist "%SDK_DIR%\xge.lib" exit /b 2
if not exist "%OUT_DIR%\tmp" mkdir "%OUT_DIR%\tmp" || exit /b 2
set "TMP=%OUT_DIR%\tmp"
set "TEMP=%TMP%"
set "TMPDIR=%TMP%"
if not defined CC set "CC=gcc"
cd /d "%~dp0..\.." || exit /b 2
copy /Y "%SDK_DIR%\xge.dll" "%OUT_DIR%\xge.dll" >nul || exit /b 2
set "TEST=%OUT_DIR%\xui_text_edit_win32_selection_test.exe"
"%CC%" -std=c11 -O2 -Wall -Wextra -Werror -DXGE_DLL -DXUI_DLL -DXGE_DEBUGMODE=0 @config/includes.rsp ^
    -o "%TEST%" tests\xui\xui_text_edit_win32_selection_test.c "%SDK_DIR%\xge.lib" -Wl,--no-insert-timestamp -luser32
if errorlevel 1 exit /b 2
"%TEST%"
if errorlevel 1 exit /b %errorlevel%
"%TEST%" "res/xui/document_web/fonts/KaTeX_Typewriter-Regular.ttf" --rejected-ime-pixels
if errorlevel 1 exit /b %errorlevel%
"%TEST%" "res/xui/document_web/fonts/KaTeX_Typewriter-Regular.ttf" --explicit-ime-range
if errorlevel 1 exit /b %errorlevel%
"%TEST%" "res/xui/document_web/fonts/KaTeX_Typewriter-Regular.ttf" --horizontal-pixels
if errorlevel 1 exit /b %errorlevel%
"%TEST%" "%SystemRoot%\Fonts\arial.ttf" --wrap-affinity
if errorlevel 1 exit /b %errorlevel%
"%TEST%" "%SystemRoot%\Fonts\arial.ttf" --bidi
if errorlevel 1 exit /b %errorlevel%
"%TEST%" "%SystemRoot%\Fonts\arial.ttf" --bidi-ime
if errorlevel 1 exit /b %errorlevel%
"%TEST%" "%SystemRoot%\Fonts\arial.ttf" --bidi-ime-wrap
if errorlevel 1 exit /b %errorlevel%
"%TEST%" "%SystemRoot%\Fonts\arial.ttf" --bidi-shy
if errorlevel 1 exit /b %errorlevel%
"%TEST%" "%SystemRoot%\Fonts\arial.ttf" --bidi-paragraphs
exit /b %errorlevel%
