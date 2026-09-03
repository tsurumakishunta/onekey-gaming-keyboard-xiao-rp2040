@echo off
setlocal
set "SCRIPT=%~dp0tools\serve_configurator.py"
set "PIO_PYTHON=%USERPROFILE%\.platformio\penv\Scripts\python.exe"

if exist "%PIO_PYTHON%" (
  "%PIO_PYTHON%" "%SCRIPT%"
  goto :eof
)

where py >nul 2>nul
if not errorlevel 1 (
  py -3 "%SCRIPT%"
  goto :eof
)

where python >nul 2>nul
if not errorlevel 1 (
  python "%SCRIPT%"
  goto :eof
)

echo Python was not found. Install PlatformIO or Python 3, then try again.
pause
