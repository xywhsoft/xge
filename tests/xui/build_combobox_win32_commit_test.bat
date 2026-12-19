@echo off
setlocal
rem Optional arguments: SDK directory, fresh output directory.
set "SDK_DIR=%~f1"
set "OUT_DIR=%~f2"
cd /d "%~dp0..\.." || exit /b 1

if not defined SDK_DIR (
    call tools\build\ensure_xge_dll.bat || exit /b 1
    set "SDK_DIR=%CD%\build"
)
if not exist "%SDK_DIR%\xge.dll" exit /b 1
if not exist "%SDK_DIR%\link.rsp" exit /b 1

if not defined OUT_DIR set "OUT_DIR=%TEMP%\xui_combobox_win32_commit_%RANDOM%_%RANDOM%"
rem Never write into an existing SDK or test directory.
if exist "%OUT_DIR%" (
    echo Output directory must not already exist: "%OUT_DIR%"
    exit /b 1
)
mkdir "%OUT_DIR%" || exit /b 1
copy /b "%SDK_DIR%\xge.dll" "%OUT_DIR%\xge.dll" >nul || exit /b 1

set "TEST=%OUT_DIR%\xui_combobox_win32_commit_test.exe"
python tests\xui\run_internal.py --sdk "%SDK_DIR%" --link gcc -std=c11 -O2 -Wall -Wextra -Werror -o "%TEST%" tests\xui\xui_combobox_win32_commit_test.c -lgdi32 -luser32 -lm
if errorlevel 1 exit /b 1
"%TEST%"
exit /b %errorlevel%
