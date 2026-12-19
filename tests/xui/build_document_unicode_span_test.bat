@echo off
setlocal
cd /d "%~dp0\..\.."
call tools\build\ensure_xge_dll.bat
if errorlevel 1 exit /b 1
if not exist build\document mkdir build\document
python tests/xui/run_internal.py --sdk build --link gcc -std=c11 -O2 -Wall -Wextra -Werror -o build\document\xui_document_unicode_span_test.exe tests\xui\xui_document_unicode_span_native_test.c -lm
if errorlevel 1 exit /b 1
build\document\xui_document_unicode_span_test.exe
if errorlevel 1 exit /b 1
python tests/xui/run_internal.py --sdk build --link gcc -std=c11 -O2 -Wall -Wextra -Werror -o build\document\xui_document_unicode_bracket_test.exe tests\xui\xui_document_unicode_bracket_native_test.c -lm
if errorlevel 1 exit /b 1
build\document\xui_document_unicode_bracket_test.exe
if errorlevel 1 exit /b 1
exit /b 0
