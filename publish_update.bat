@echo off
setlocal
title Publish Castlevania HoD Expansion Mod Update to GitHub
set "ROOT=%~dp0"
if "%ROOT:~-1%"=="\" set "ROOT=%ROOT:~0,-1%"

python "%ROOT%\mod_workspace\publish_release.py" %*
echo.
pause
endlocal
