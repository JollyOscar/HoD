$ErrorActionPreference = 'Stop'
$rb = 'E:\Games\HoD_Modded\mod_workspace\recomp_build'
$env_json = Get-Content "$rb\msvc\env.json" -Raw | ConvertFrom-Json
$env:INCLUDE = $env_json.INCLUDE
$env:LIB = $env_json.LIB
$env:PATH = "$rb\toolchain\llvm\bin;$rb\toolchain\cmake\bin;$rb\toolchain\ninja;" + $env:PATH
$bd = "$rb\pkg\src\out\build\win-amd64-release"
$sw = [Diagnostics.Stopwatch]::StartNew()
& "$rb\toolchain\ninja\ninja.exe" -C $bd harmonyrecomp.exe 2>&1 | Where-Object { $_ -match 'error|warning: unused|FAILED|Linking|^ninja' } | Select-Object -First 80
$code = $LASTEXITCODE
Write-Output ("BUILD_EXIT={0} ({1:N0}s)" -f $code, $sw.Elapsed.TotalSeconds)
