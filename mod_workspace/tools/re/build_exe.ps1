$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\env.ps1"
$sw = [Diagnostics.Stopwatch]::StartNew()
& "$RecompBuild\toolchain\ninja\ninja.exe" -C $BuildDir harmonyrecomp.exe 2>&1 | Where-Object { $_ -match 'error|warning: unused|FAILED|Linking|^ninja' } | Select-Object -First 80
$code = $LASTEXITCODE
Write-Output ("BUILD_EXIT={0} ({1:N0}s)" -f $code, $sw.Elapsed.TotalSeconds)
