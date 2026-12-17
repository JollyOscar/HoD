@echo off
setlocal
title Castlevania HoD Expansion Mod Launcher
set "ROOT=%~dp0"
if "%ROOT:~-1%"=="\" set "ROOT=%ROOT:~0,-1%"
set "SKIP_UPD=0"
if /I "%~1"=="--no-update" set "SKIP_UPD=1"
if "%SKIP_UPD%"=="0" (
  if exist "%ROOT%\update_mod.ps1" (
    powershell -NoProfile -ExecutionPolicy Bypass -File "%ROOT%\update_mod.ps1" -AutoLaunch
  )
)
start "" /D "%ROOT%\game" "%ROOT%\game\harmonyrecomp.exe" ^
  --game_data_root="%ROOT%\game\assets" ^
  --user_data_root="%ROOT%\user_data" ^
  --cache_path="%ROOT%\user_data\cache" ^
  %*
endlocal
exit /b 0
