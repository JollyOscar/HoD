# Dot-source this (. .\env.ps1) to put the portable LLVM/CMake/Ninja on PATH and the portable
# MSVC headers/libs on INCLUDE/LIB. Paths are built from this clone's location, so env.json
# (which only supplies the two version numbers) never needs editing.
$script:ModWorkspace = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$script:RecompBuild = Join-Path $ModWorkspace 'recomp_build'
$script:ModRoot = Split-Path -Parent $ModWorkspace
$ver = Get-Content (Join-Path $RecompBuild 'msvc\env.json') -Raw | ConvertFrom-Json
$msvc = Join-Path $RecompBuild 'msvc'
$vc = Join-Path $msvc "VC\Tools\MSVC\$($ver.msvc_version)"
$kit = Join-Path $msvc 'Windows Kits\10'
$kv = $ver.sdk_version
$env:INCLUDE = (@("$vc\include") + @('ucrt', 'shared', 'um', 'winrt', 'cppwinrt' | ForEach-Object { "$kit\Include\$kv\$_" })) -join ';'
$env:LIB = @("$vc\lib\x64", "$kit\Lib\$kv\ucrt\x64", "$kit\Lib\$kv\um\x64") -join ';'
$env:PATH = "$RecompBuild\toolchain\llvm\bin;$RecompBuild\toolchain\cmake\bin;$RecompBuild\toolchain\ninja;$RecompBuild\pkg\python;" + $env:PATH
$script:BuildDir = Join-Path $RecompBuild 'pkg\src\out\build\win-amd64-release'
