@echo off
setlocal
set "ROOT=%~dp0"
if "%ROOT:~-1%"=="\" set "ROOT=%ROOT:~0,-1%"

set "VANILLA_SAVE=C:\Users\Gamble\OneDrive\Documents\harmonyrecomp\B13EBABEBABEBABE\58410A7A"
set "MODDED_SAVE=%ROOT%\user_data\B13EBABEBABEBABE\58410A7A"

if not exist "%VANILLA_SAVE%\00000001\dchd_savedata\savedata.dat" (
  echo ERROR: Vanilla savedata.dat not found at:
  echo   %VANILLA_SAVE%\00000001\dchd_savedata\savedata.dat
  pause
  exit /b 1
)

for /f %%i in ('powershell -NoProfile -Command "Get-Date -Format yyyyMMdd_HHmmss"') do set "TS=%%i"
if exist "%MODDED_SAVE%\00000001\dchd_savedata\savedata.dat" (
  echo Backing up current modded save to vanilla_backup\modded_save_backups\%TS% ...
  mkdir "%ROOT%\vanilla_backup\modded_save_backups\%TS%" >nul 2>&1
  xcopy /E /I /Y "%MODDED_SAVE%" "%ROOT%\vanilla_backup\modded_save_backups\%TS%" >nul
)

echo Copying vanilla save (ONE-WAY: Vanilla -^> Modded) ...
xcopy /E /I /Y "%VANILLA_SAVE%" "%MODDED_SAVE%" >nul
echo Done! Vanilla save was NOT modified.
pause
endlocal
