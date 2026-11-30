@echo off
setlocal
python "%~dp0build_text_consumer_display_test.py"
exit /b %errorlevel%
