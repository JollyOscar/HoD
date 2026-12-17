param([int]$Seconds = 9, [string]$DumpDir = '', [string]$Tag = 'smoke')
$ErrorActionPreference = 'Stop'
$userProcs = @(Get-Process -Name harmonyrecomp -ErrorAction SilentlyContinue)
Write-Output ("USER_RUNNING_COUNT=" + $userProcs.Count)
$buildExe = 'E:\Games\HoD_Modded\mod_workspace\recomp_build\pkg\src\out\build\win-amd64-release\harmonyrecomp.exe'
$smokeDir = Join-Path $env:TEMP "hod_smoke_$Tag"
if (Test-Path $smokeDir) { Remove-Item -Recurse -Force $smokeDir }
New-Item -ItemType Directory -Force -Path "$smokeDir\user_data" | Out-Null
Copy-Item $buildExe "$smokeDir\harmonyrecomp.exe"
Copy-Item 'E:\Games\HoD_Modded\game\*.dll' $smokeDir
if (Test-Path 'E:\Games\HoD_Modded\game\harmonyrecomp.toml') { Copy-Item 'E:\Games\HoD_Modded\game\harmonyrecomp.toml' "$smokeDir\harmonyrecomp.toml" }
$logFile = "$smokeDir\smoke.log"
if ($DumpDir) { $env:HRMOD_DUMP_IMAGE = $DumpDir; New-Item -ItemType Directory -Force -Path $DumpDir | Out-Null }
$argsList = @('--game_data_root=E:\Games\HoD_Modded\game\assets', "--user_data_root=$smokeDir\user_data", "--log_file=$logFile", '--log_level=info')
$p = Start-Process -FilePath "$smokeDir\harmonyrecomp.exe" -ArgumentList $argsList -WorkingDirectory $smokeDir -PassThru
Start-Sleep -Seconds $Seconds
$p.Refresh()
$alive = -not $p.HasExited
Write-Output ("ALIVE_AT_{0}S={1}" -f $Seconds, $alive)
if ($alive) { Stop-Process -Id $p.Id -Force -ErrorAction SilentlyContinue; try { $p.WaitForExit(4000) | Out-Null } catch {} } else { Write-Output ("EXIT_CODE=" + $p.ExitCode) }
$crashes = @(Get-ChildItem -Path $smokeDir -Recurse -Include '*.dmp','*crash*' -ErrorAction SilentlyContinue)
Write-Output ("CRASH_COUNT=" + $crashes.Count)
if (Test-Path $logFile) {
  $lines = Get-Content $logFile
  Write-Output ("LOG_LINES=" + $lines.Count)
  $lines | Select-String -Pattern '\[mod\]|\[extras\]|\[netplay\] game version|\[stage_flow\]|\[jukebox\] Lobby|\berror\b|critical|exception' -CaseSensitive:$false | Select-Object -First 30 | ForEach-Object { $_.Line }
}
Start-Sleep -Milliseconds 500
Remove-Item -Recurse -Force $smokeDir -ErrorAction SilentlyContinue
