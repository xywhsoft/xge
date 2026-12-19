@echo off
setlocal
cd /d "%~dp0..\.." || exit /b 1
python tests\xui\run_internal.py xui_token_style_resolver_test --memory %*
exit /b %errorlevel%
