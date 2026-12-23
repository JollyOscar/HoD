param([int]$Seconds = 9, [string]$DumpDir = '', [string]$Tag = 'smoke')
$ErrorActionPreference = 'Stop'
$userProcs = @(Get-Process -Name harmonyrecomp -ErrorAction SilentlyContinue)
Write-Output ("USER_RUNNING_COUNT=" + $userProcs.Count)
. "$PSScriptRoot\env.ps1"
$buildExe = Join-Path $BuildDir 'harmonyrecomp.exe'
$smokeDir = Join-Path $env:TEMP "hod_smoke_$Tag"
if (Test-Path $smokeDir) { Remove-Item -Recurse -Force $smokeDir }
New-Item -ItemType Directory -Force -Path "$smokeDir\user_data" | Out-Null
Copy-Item $buildExe "$smokeDir\harmonyrecomp.exe"
Copy-Item "$ModRoot\game\*.dll" $smokeDir
if (Test-Path "$ModRoot\game\harmonyrecomp.toml") { Copy-Item "$ModRoot\game\harmonyrecomp.toml" "$smokeDir\harmonyrecomp.toml" }
$logFile = "$smokeDir\smoke.log"
$env:HRMOD_TEST_AUDIO = 'mute'  # tests are never heard
if ($DumpDir) { $env:HRMOD_DUMP_IMAGE = $DumpDir; New-Item -ItemType Directory -Force -Path $DumpDir | Out-Null }
$argsList = @("--game_data_root=$ModRoot\game\assets", "--user_data_root=$smokeDir\user_data", "--log_file=$logFile", '--log_level=info', '--audio_mute=true')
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
$env:HRMOD_TEST_AUDIO = $null
Remove-Item -Recurse -Force $smokeDir -ErrorAction SilentlyContinue
