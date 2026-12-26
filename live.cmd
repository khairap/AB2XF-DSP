@echo off
setlocal
set "PATH=%~dp0out\audio\bin;%~dp0out\tools\mingw64\bin;%PATH%"
"%~dp0out\live\ab2xf_live.exe" %*
exit /b %errorlevel%
