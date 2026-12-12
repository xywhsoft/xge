@echo off
setlocal
rem Usage: build_terminal_win32_conpty_resize_test.bat SDK_DIR [OUT_DIR]
if "%~1"=="" exit /b 2
set "SDK_DIR=%~f1"
set "OUT_DIR=%~f2"
cd /d "%~dp0..\.." || exit /b 2
if not defined OUT_DIR set "OUT_DIR=%TEMP%\xui-terminal-conpty-resize-%RANDOM%-%RANDOM%"
if not exist "%SDK_DIR%\xge.dll" exit /b 2
if not exist "%SDK_DIR%\xge.lib" exit /b 2
if not exist "%OUT_DIR%" mkdir "%OUT_DIR%" || exit /b 2
if /i not "%SDK_DIR%"=="%OUT_DIR%" copy /Y "%SDK_DIR%\xge.dll" "%OUT_DIR%\xge.dll" >nul || exit /b 2
if not defined CC set "CC=gcc"
set "TEST=%OUT_DIR%\xui_terminal_win32_conpty_queue_test.exe"
"%CC%" -std=c11 -O2 -Wall -Wextra -Werror -Wno-unused-parameter -Wno-unused-function -Wno-cast-function-type -DXGE_DLL -DXUI_DLL -DXGE_DEBUGMODE=0 @config/includes.rsp -o "%TEST%" tests\xui\xui_terminal_win32_conpty_queue_test.c tests\xui\xui_test_proxy.c "%SDK_DIR%\xge.lib"
if errorlevel 1 exit /b 1
cd /d "%OUT_DIR%" || exit /b 2
for %%M in (--resize --resize-scroll --resize-coalesce --resize-paste --resize-select --resize-compound --resize-split-line --resize-close --resize-terminate --resize-close-paste --input-terminate --input-destroy) do (
    "%TEST%" %%M || exit /b 1
)
exit /b 0
