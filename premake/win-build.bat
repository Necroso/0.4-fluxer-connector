@echo off
setlocal
pushd "%~dp0.."

premake\premake5.exe vs2026
if errorlevel 1 goto :error

popd
exit /b 0

:error
set "BUILD_ERROR=%ERRORLEVEL%"
popd
exit /b %BUILD_ERROR%
