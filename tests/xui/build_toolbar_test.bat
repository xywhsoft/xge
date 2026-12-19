@echo off
setlocal
cd /d "%~dp0..\.." || exit /b 1
python tests\xui\run_internal.py xui_toolbar_test %*
exit /b %errorlevel%
