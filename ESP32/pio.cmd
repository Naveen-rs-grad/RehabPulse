@echo off
setlocal
rem Use VS Code's PlatformIO installation without requiring pio on PATH.
set "PIO_EXE=%USERPROFILE%\.platformio\penv\Scripts\platformio.exe"
if not exist "%PIO_EXE%" (
    echo Install the PlatformIO IDE extension in VS Code and let its initial setup finish. 1>&2
    exit /b 1
)
pushd "%~dp0"
"%PIO_EXE%" %*
set "PIO_RESULT=%ERRORLEVEL%"
popd
exit /b %PIO_RESULT%
