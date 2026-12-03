@echo off
setlocal
cd /d "%~dp0"

where uv >nul 2>&1
if %ERRORLEVEL%==0 (
    uv run --with rich python "%~dp0scripts\demo_showcase.py" %*
    exit /b %ERRORLEVEL%
)

python "%~dp0scripts\demo_showcase.py" %*
exit /b %ERRORLEVEL%
