@echo off
setlocal
cd /d "%~dp0\..\.."
python tests\xui\run_internal.py --memory xui_text_shape_paint_oom_test
exit /b %errorlevel%
