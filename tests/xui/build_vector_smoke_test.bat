@echo off
setlocal
cd /d "%~dp0..\.." || exit /b 1
python tests\xui\run_internal.py xui_vector_smoke_test %*
exit /b %errorlevel%
