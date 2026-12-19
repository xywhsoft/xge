@echo off
setlocal
cd /d "%~dp0\..\.."
set "OUT_DIR=build\text-item-no-hb"
if not exist "%OUT_DIR%" mkdir "%OUT_DIR%"
if %errorlevel% neq 0 exit /b 1
python tools/build/build.py default "%OUT_DIR%" --define XGE_ENABLE_HARFBUZZ=0
if errorlevel 1 exit /b 1
gcc -std=c11 -O2 -Wall -Wextra -Werror -DXGE_DLL -DXUI_DLL @config/includes.rsp tests\xui\xui_text_item_no_hb_test.c "%OUT_DIR%\xge.lib" -o "%OUT_DIR%\xui_text_item_no_hb_test.exe" -lm
if %errorlevel% neq 0 exit /b 1
"%OUT_DIR%\xui_text_item_no_hb_test.exe"
if %errorlevel% neq 0 exit /b 1
python tests/xui/run_internal.py --sdk "%OUT_DIR%" --link gcc -std=c11 -O2 -Wall -Wextra -Werror -DTEST_NO_HB tests\xui\xui_document_input_features_native_test.c -o "%OUT_DIR%\xui_document_input_features_test.exe" -lm
if %errorlevel% neq 0 exit /b 1
"%OUT_DIR%\xui_document_input_features_test.exe"
if %errorlevel% neq 0 exit /b 1
python tests/xui/run_internal.py --sdk "%OUT_DIR%" --link gcc -std=c11 -O2 -Wall -Wextra -Werror -DTEST_NO_HB -o "%OUT_DIR%\xui_document_shy_span_spans_test.exe" tests\xui\xui_document_shy_span_native_test.c -lm
if %errorlevel% neq 0 exit /b 1
"%OUT_DIR%\xui_document_shy_span_spans_test.exe"
if %errorlevel% neq 0 exit /b 1
gcc -std=c11 -O2 -Wall -Wextra -Werror -DXGE_DLL -DXUI_DLL -DTEST_NO_HB @config/includes.rsp tests\xui\xui_text_range_native_test.c "%OUT_DIR%\xge.lib" -o "%OUT_DIR%\xui_text_range_native_test.exe" -lm
if errorlevel 1 exit /b 1
"%OUT_DIR%\xui_text_range_native_test.exe"
if errorlevel 1 exit /b 1
exit /b 0
