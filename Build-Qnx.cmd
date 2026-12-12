@echo off
setlocal
if not defined QNX_HOST (
  if "%~1"=="" (
    echo Usage: Build-Qnx.cmd "C:\path\to\qnxsdp-env.bat"
    exit /b 2
  )
  if not exist "%~1" (
    echo QNX SDK environment file was not found.
    exit /b 2
  )
  call "%~1" >nul
  if errorlevel 1 exit /b 1
)
where qcc >nul 2>nul
if errorlevel 1 exit /b 2
pushd "%~dp0" || exit /b 1
qcc -Vgcc_ntox86_64 -std=c11 -O2 -g -Wall -Wextra -Werror -o flood_demo src\main.c src\edge.c src\transport.c
set "CC_STATUS=%ERRORLEVEL%"
popd
exit /b %CC_STATUS%
