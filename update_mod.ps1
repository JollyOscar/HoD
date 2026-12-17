<#
.SYNOPSIS
  Castlevania: Harmony of Despair (HarmonyRecomp) Expansion Mod Auto-Updater.

.DESCRIPTION
  Zero-dependency Windows PowerShell 5.1 delta updater for friends' modded installs.
  - Fetches tiny manifest_sha256.json (~7 KB) first; exits in <0.5s when already up to date.
  - Smart delta download (smallest transfer first):
      1. Individual changed files from <feed_url>/files/<rel_path> (Cloudflare R2 / Pages / static host)
      2. Split HoD_DataPatch.zip (~500 KB) + standalone harmonyrecomp.exe (ONLY if exe SHA-256 changed!)
         (ideal for GitHub Releases — drag-and-drop 3 files!)
      3. Fallback to HoD_ModPack.zip (single-zip hosts / Dropbox / Google Drive)
  - Never modifies player save data (B13EBABEBABEBABE), mod_progress.toml, or harmonyrecomp.toml.
  - Preserves vanilla_backup_before_mod\ for any newly added modded files.
  - Fails open when offline / unreachable during -AutoLaunch so players can always still play.
#>

param(
    [switch]$AutoLaunch,
    [switch]$Force,
    [string]$SetUrl = "",
    [string]$TargetDir = ""
)

$ErrorActionPreference = "Stop"
$ProgressPreference = "SilentlyContinue"

# Ensure TLS 1.2 for GitHub Releases / Cloudflare / modern HTTPS hosts on PS 5.1
try {
    [Net.ServicePointManager]::SecurityProtocol = [Net.ServicePointManager]::SecurityProtocol -bor [Net.SecurityProtocolType]::Tls12
} catch {
    [Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12
}

Add-Type -AssemblyName System.IO.Compression.FileSystem

$RootDir = if ($TargetDir) { (Resolve-Path $TargetDir).Path } else { Split-Path -Parent $MyInvocation.MyCommand.Path }
$ConfigPath = Join-Path $RootDir "updater_config.json"
$InstalledManifestPath = Join-Path $RootDir "installed_manifest.json"
$BackupDir = Join-Path $RootDir "vanilla_backup_before_mod"

# Detect compartmentalized (TARGET\game\harmonyrecomp.exe) vs flat (TARGET\harmonyrecomp.exe)
if (Test-Path (Join-Path $RootDir "game\harmonyrecomp.exe")) {
    $GameDir = Join-Path $RootDir "game"
    $BaseDst = Join-Path $RootDir "game\assets\data"
    $UserRoot = Join-Path $RootDir "user_data"
} elseif (Test-Path (Join-Path $RootDir "harmonyrecomp.exe")) {
    $GameDir = $RootDir
    $BaseDst = Join-Path $RootDir "assets\data"
    $UserRoot = Join-Path $RootDir "user_data"
} else {
    Write-Host "[ERROR] Could not find harmonyrecomp.exe in '$RootDir' or '$RootDir\game'." -ForegroundColor Red
    exit 1
}
$DlcDst = Join-Path $UserRoot "0000000000000000\58410A7A\00000002"

function Normalize-FeedUrl([string]$u) {
    if (-not $u) { return "" }
    $u = $u.Trim()
    # Auto-convert standard Dropbox share link (?dl=0 -> ?dl=1)
    if ($u -match "dropbox\.com" -and $u -match "dl=0") {
        $u = $u -replace "dl=0", "dl=1"
    }
    return $u.TrimEnd("/")
}

function Load-Config {
    $default = [ordered]@{
        feed_url = ""
        auto_check_on_launch = $true
        timeout_seconds = 5
    }
    if (Test-Path $ConfigPath) {
        try {
            $obj = Get-Content -Path $ConfigPath -Raw -Encoding UTF8 | ConvertFrom-Json
            if ($null -ne $obj.feed_url) { $default.feed_url = [string]$obj.feed_url }
            if ($null -ne $obj.auto_check_on_launch) { $default.auto_check_on_launch = [bool]$obj.auto_check_on_launch }
            if ($null -ne $obj.timeout_seconds) { $default.timeout_seconds = [int]$obj.timeout_seconds }
        } catch {
            Write-Host "[WARN] Could not parse updater_config.json; using defaults." -ForegroundColor Yellow
        }
    }
    return $default
}

function Save-Config($cfg) {
    $json = $cfg | ConvertTo-Json -Depth 4
    Set-Content -Path $ConfigPath -Value $json -Encoding UTF8
}

function Resolve-TargetPath([string]$arcKey) {
    if ($arcKey.StartsWith("base_data/")) {
        return Join-Path $BaseDst ($arcKey.Substring(10) -replace "/", "\")
    } elseif ($arcKey.StartsWith("dlc_data/")) {
        return Join-Path $DlcDst ($arcKey.Substring(9) -replace "/", "\")
    } elseif ($arcKey.StartsWith("game_bin/")) {
        return Join-Path $GameDir ($arcKey.Substring(9) -replace "/", "\")
    }
    return $null
}

function Backup-PreModIfMissing([string]$arcKey, [string]$targetPath) {
    if (-not (Test-Path $targetPath)) { return }
    # Extra tier stage files never existed in vanilla
    if ($arcKey -like "*_set_hardplus.dat" -or $arcKey -like "*_set_legend.dat") { return }
    $bkPath = $null
    if ($arcKey.StartsWith("base_data/")) {
        $bkPath = Join-Path $BackupDir ("base_data\" + ($arcKey.Substring(10) -replace "/", "\"))
    } elseif ($arcKey.StartsWith("dlc_data/")) {
        $bkPath = Join-Path $BackupDir ("dlc_data\" + ($arcKey.Substring(9) -replace "/", "\"))
    } elseif ($arcKey -eq "game_bin/harmonyrecomp.exe") {
        $bkPath = Join-Path $BackupDir "harmonyrecomp.exe"
    }
    if ($bkPath -and -not (Test-Path $bkPath)) {
        $parent = Split-Path -Parent $bkPath
        if ($parent -and -not (Test-Path $parent)) { New-Item -ItemType Directory -Force -Path $parent | Out-Null }
        Copy-Item -Force $targetPath $bkPath
    }
}

function Get-FileSha256([string]$path) {
    if (-not (Test-Path $path)) { return "" }
    return (Get-FileHash -Algorithm SHA256 -Path $path).Hash.ToLowerInvariant()
}

function Http-GetBytes([string]$url, [int]$timeoutSec) {
    $req = [System.Net.HttpWebRequest]::Create($url)
    $req.Method = "GET"
    $req.Timeout = $timeoutSec * 1000
    $req.ReadWriteTimeout = [Math]::Max(15000, $timeoutSec * 1000)
    $req.AllowAutoRedirect = $true
    $req.UserAgent = "HoD-Expansion-Updater/2.4"
    $req.Headers.Add("Cache-Control", "no-cache")
    $resp = $req.GetResponse()
    try {
        $stream = $resp.GetResponseStream()
        $ms = New-Object System.IO.MemoryStream
        $buf = New-Object byte[] 65536
        while (($read = $stream.Read($buf, 0, $buf.Length)) -gt 0) {
            $ms.Write($buf, 0, $read)
        }
        return $ms.ToArray()
    } finally {
        $resp.Close()
    }
}

function Http-DownloadFile([string]$url, [string]$destPath, [int]$timeoutSec, [string]$label = "") {
    $req = [System.Net.HttpWebRequest]::Create($url)
    $req.Method = "GET"
    $req.Timeout = $timeoutSec * 1000
    $req.ReadWriteTimeout = 60000
    $req.AllowAutoRedirect = $true
    $req.UserAgent = "HoD-Expansion-Updater/2.4"
    $req.Headers.Add("Cache-Control", "no-cache")
    $resp = $req.GetResponse()
    try {
        $total = $resp.ContentLength
        $inStream = $resp.GetResponseStream()
        $parent = Split-Path -Parent $destPath
        if ($parent -and -not (Test-Path $parent)) { New-Item -ItemType Directory -Force -Path $parent | Out-Null }
        $outStream = [System.IO.File]::Create($destPath)
        try {
            $buf = New-Object byte[] 65536
            $got = 0L
            $lastPct = -1
            while (($read = $inStream.Read($buf, 0, $buf.Length)) -gt 0) {
                $outStream.Write($buf, 0, $read)
                $got += $read
                if ($label -and $total -gt 0) {
                    $pct = [int][Math]::Floor(($got * 100.0) / $total)
                    if ($pct -ge $lastPct + 20 -or $pct -eq 100) {
                        $mbGot = [Math]::Round($got / 1MB, 2)
                        $mbTot = [Math]::Round($total / 1MB, 2)
                        Write-Host ("  {0}: {1}% ({2} / {3} MB)" -f $label, $pct, $mbGot, $mbTot) -ForegroundColor DarkCyan
                        $lastPct = $pct
                    }
                }
            }
        } finally {
            $outStream.Close()
        }
    } finally {
        $resp.Close()
    }
}

function Test-GameRunning {
    $exeFull = (Join-Path $GameDir "harmonyrecomp.exe").ToLowerInvariant()
    $procs = Get-Process -Name "harmonyrecomp" -ErrorAction SilentlyContinue
    foreach ($p in $procs) {
        try {
            if ($p.Path -and $p.Path.ToLowerInvariant() -eq $exeFull) { return $true }
        } catch {
            return $true
        }
    }
    return $false
}

function Atomic-ReplaceFile([string]$tmpPath, [string]$destPath, [string]$expectedSha) {
    $actual = Get-FileSha256 $tmpPath
    if ($actual -ne $expectedSha) {
        Remove-Item -Force -ErrorAction SilentlyContinue $tmpPath
        throw "SHA-256 mismatch on downloaded file for '$destPath' (expected $expectedSha, got $actual)"
    }
    $parent = Split-Path -Parent $destPath
    if ($parent -and -not (Test-Path $parent)) { New-Item -ItemType Directory -Force -Path $parent | Out-Null }
    Move-Item -Force $tmpPath $destPath
}

function Join-Url([string]$baseUrl, [string]$relPath) {
    $b = $baseUrl.TrimEnd("/")
    $r = $relPath.TrimStart("/")
    return "$b/$r"
}

# ---- Handle --SetUrl configuration mode ----------------------------------------
$cfg = Load-Config
if ($SetUrl) {
    $cfg.feed_url = Normalize-FeedUrl $SetUrl
    Save-Config $cfg
    Write-Host "[OK] Saved update URL to updater_config.json:" -ForegroundColor Green
    Write-Host "     $($cfg.feed_url)" -ForegroundColor Cyan
    if (-not $Force) { exit 0 }
}

$feedUrl = Normalize-FeedUrl $cfg.feed_url
if ($AutoLaunch -and -not $cfg.auto_check_on_launch) {
    exit 0
}

if (-not $feedUrl) {
    if ($AutoLaunch) {
        # Quietly skip auto-check when no cloud feed URL is configured yet
        exit 0
    }
    Write-Host "============================================================================" -ForegroundColor Cyan
    Write-Host "  Castlevania HoD Expansion Mod - Cloud Auto-Updater Setup" -ForegroundColor Cyan
    Write-Host "============================================================================" -ForegroundColor Cyan
    Write-Host ""
    Write-Host "No update URL is configured in updater_config.json yet." -ForegroundColor Yellow
    Write-Host "Example: https://github.com/YourName/HoD-Mod/releases/latest/download"
    Write-Host "     or: https://pub-xxxx.r2.dev/hod-mod"
    Write-Host ""
    $entered = Read-Host "Paste your host's update URL (or press Enter to cancel)"
    if (-not $entered) { exit 0 }
    $feedUrl = Normalize-FeedUrl $entered
    $cfg.feed_url = $feedUrl
    Save-Config $cfg
    Write-Host "[OK] Saved update URL to updater_config.json." -ForegroundColor Green
    Write-Host ""
}

# Resolve manifest URL vs base folder URL
if ($feedUrl -match "/manifest_sha256\.json(\?.*)?$") {
    $manifestUrl = $feedUrl
    $baseFeedUrl = ($feedUrl -replace "/manifest_sha256\.json(\?.*)?$", "")
} else {
    $baseFeedUrl = $feedUrl
    $manifestUrl = Join-Url $baseFeedUrl "manifest_sha256.json"
}

$timeoutSec = [Math]::Max(3, [int]$cfg.timeout_seconds)

# ---- 1. Fetch remote manifest_sha256.json (~7 KB) ------------------------------
Write-Host "[Updater] Checking for mod updates..." -ForegroundColor Cyan
$manifestText = $null
try {
    $rawBytes = Http-GetBytes $manifestUrl $timeoutSec
    $manifestText = [System.Text.Encoding]::UTF8.GetString($rawBytes)
    $remote = $manifestText | ConvertFrom-Json
} catch {
    if ($AutoLaunch) {
        Write-Host "[Updater] Update server unreachable (offline or timeout) - launching installed version." -ForegroundColor Yellow
        exit 0
    }
    Write-Host "[ERROR] Could not fetch remote manifest from:" -ForegroundColor Red
    Write-Host "        $manifestUrl" -ForegroundColor Red
    Write-Host "        $($_.Exception.Message)" -ForegroundColor DarkRed
    exit 1
}

if (-not $remote -or -not $remote.files -or -not $remote.pack_hash_short) {
    Write-Host "[ERROR] Remote manifest_sha256.json is invalid." -ForegroundColor Red
    exit $(if ($AutoLaunch) { 0 } else { 1 })
}

$remoteVer = [string]$remote.mod_version
$remoteHash = [string]$remote.pack_hash_short
$localVer = ""
if (Test-Path $InstalledManifestPath) {
    try {
        $prevMan = Get-Content -Path $InstalledManifestPath -Raw -Encoding UTF8 | ConvertFrom-Json
        if ($prevMan.mod_version) { $localVer = [string]$prevMan.mod_version }
    } catch { }
}

# Fast path during AutoLaunch: if installed_manifest.json hash matches AND harmonyrecomp.exe exists -> launch immediately!
if ($AutoLaunch -and -not $Force -and (Test-Path $InstalledManifestPath)) {
    try {
        $localMan = Get-Content -Path $InstalledManifestPath -Raw -Encoding UTF8 | ConvertFrom-Json
        if ($localMan.pack_hash_short -eq $remoteHash -and (Test-Path (Join-Path $GameDir "harmonyrecomp.exe"))) {
            Write-Host "[Updater] Up to date! (v$remoteVer | Sync Hash: $remoteHash) - Launching game..." -ForegroundColor Green
            exit 0
        }
    } catch { }
}

# ---- 2. Compute exact per-file delta against local install ---------------------
$changedData = New-Object System.Collections.Generic.List[object]
$changedExe = $null
$totalFiles = 0

foreach ($prop in $remote.files.PSObject.Properties) {
    $arc = [string]$prop.Name
    $expHash = ([string]$prop.Value).ToLowerInvariant()
    $dst = Resolve-TargetPath $arc
    if (-not $dst) { continue }
    $totalFiles++
    $curHash = Get-FileSha256 $dst
    if ($curHash -ne $expHash) {
        $item = [PSCustomObject]@{ Arc = $arc; Dst = $dst; Sha = $expHash }
        if ($arc -eq "game_bin/harmonyrecomp.exe") {
            $changedExe = $item
        } else {
            $changedData.Add($item)
        }
    }
}

$totalChanged = $changedData.Count + $(if ($changedExe) { 1 } else { 0 })
if ($totalChanged -eq 0) {
    Set-Content -Path $InstalledManifestPath -Value $manifestText -Encoding UTF8
    Write-Host "[Updater] All $totalFiles files verified up to date! (v$remoteVer | Sync Hash: $remoteHash)" -ForegroundColor Green
    exit 0
}

$verBanner = if ($localVer -and $localVer -ne $remoteVer) { "v$localVer -> v$remoteVer" } else { "v$remoteVer" }
Write-Host ""
Write-Host "============================================================================" -ForegroundColor Yellow
Write-Host ("  UPDATE FOUND!  {0}  (Sync Hash: {1})" -f $verBanner, $remoteHash) -ForegroundColor Yellow
Write-Host ("  Updating {0} file(s): {1} data, {2} exe" -f $totalChanged, $changedData.Count, $(if ($changedExe) { 1 } else { 0 })) -ForegroundColor Cyan
Write-Host "============================================================================" -ForegroundColor Yellow

if ($changedExe -and (Test-GameRunning)) {
    Write-Host "[ERROR] harmonyrecomp.exe is currently running! Close the game first, then re-run update_mod.bat." -ForegroundColor Red
    exit 1
}

$tmpRoot = Join-Path $RootDir ".updater_tmp"
if (Test-Path $tmpRoot) { Remove-Item -Recurse -Force $tmpRoot }
New-Item -ItemType Directory -Force -Path $tmpRoot | Out-Null

try {
    # Determine optional custom asset URLs declared inside manifest_sha256.json
    $assetFilesBase = $null
    $assetDataPatch = $null
    $assetExe = $null
    $assetFullZip = $null
    if ($remote.assets) {
        if ($remote.assets.files_base_url) { $assetFilesBase = [string]$remote.assets.files_base_url }
        if ($remote.assets.data_patch_url) { $assetDataPatch = [string]$remote.assets.data_patch_url }
        if ($remote.assets.exe_url)        { $assetExe = [string]$remote.assets.exe_url }
        if ($remote.assets.full_zip_url)   { $assetFullZip = [string]$remote.assets.full_zip_url }
    }

    # Helper to extract ONLY needed entries from a downloaded zip (data patch or full pack)
    function Apply-FromZip([string]$zipPath, $targetsList) {
        $zip = [System.IO.Compression.ZipFile]::OpenRead($zipPath)
        try {
            $applied = 0
            foreach ($item in $targetsList) {
                $entry = $zip.GetEntry($item.Arc)
                if (-not $entry) {
                    throw "Zip archive missing expected entry '$($item.Arc)'"
                }
                $tmpFile = Join-Path $tmpRoot ("entry_" + [Guid]::NewGuid().ToString("N") + ".tmp")
                [System.IO.Compression.ZipFileExtensions]::ExtractToFile($entry, $tmpFile, $true)
                Backup-PreModIfMissing $item.Arc $item.Dst
                Atomic-ReplaceFile $tmpFile $item.Dst $item.Sha
                $applied++
            }
            # Self-update update_mod.ps1 if shipped inside zip (does not affect currently executing script)
            $updEntry = $zip.GetEntry("update_mod.ps1")
            if ($updEntry) {
                $selfDst = Join-Path $RootDir "update_mod.ps1"
                $selfTmp = Join-Path $tmpRoot "update_mod.ps1.tmp"
                [System.IO.Compression.ZipFileExtensions]::ExtractToFile($updEntry, $selfTmp, $true)
                Move-Item -Force $selfTmp $selfDst
            }
            return $applied
        } finally {
            $zip.Dispose()
        }
    }

    # ---- Strategy 1: Individual delta files (fastest when hosted on R2 / Pages / static folder) ----
    $dataDone = ($changedData.Count -eq 0)
    $exeDone = ($null -eq $changedExe)

    $useIndividualFiles = $false
    if ($changedData.Count -gt 0 -and $changedData.Count -le 12) {
        # Probe first changed file under <base>/files/<arc> (skip if GitHub Releases URL which is flat)
        if ($assetFilesBase -or ($baseFeedUrl -notmatch "github\.com/.+/releases/")) {
            $probeBase = if ($assetFilesBase) { $assetFilesBase } else { Join-Url $baseFeedUrl "files" }
            $probeUrl = Join-Url $probeBase $changedData[0].Arc
            try {
                $tmpProbe = Join-Path $tmpRoot "probe.tmp"
                Http-DownloadFile $probeUrl $tmpProbe $timeoutSec ""
                if ((Get-FileSha256 $tmpProbe) -eq $changedData[0].Sha) {
                    $useIndividualFiles = $true
                    Backup-PreModIfMissing $changedData[0].Arc $changedData[0].Dst
                    Atomic-ReplaceFile $tmpProbe $changedData[0].Dst $changedData[0].Sha
                    for ($i = 1; $i -lt $changedData.Count; $i++) {
                        $it = $changedData[$i]
                        $fUrl = Join-Url $probeBase $it.Arc
                        $tFile = Join-Path $tmpRoot ("delta_$i.tmp")
                        Http-DownloadFile $fUrl $tFile $timeoutSec ""
                        Backup-PreModIfMissing $it.Arc $it.Dst
                        Atomic-ReplaceFile $tFile $it.Dst $it.Sha
                    }
                    Write-Host ("  [Delta] Downloaded {0} changed data file(s) directly." -f $changedData.Count) -ForegroundColor Green
                    $dataDone = $true
                }
            } catch {
                # Individual files not hosted; fall through cleanly to split zip / full zip!
            }
        }
    }

    # ---- Strategy 2: Split HoD_DataPatch.zip (~500 KB) + standalone harmonyrecomp.exe ----
    if (-not $dataDone) {
        $patchUrl = if ($assetDataPatch) { $assetDataPatch } else { Join-Url $baseFeedUrl "HoD_DataPatch.zip" }
        $patchZip = Join-Path $tmpRoot "HoD_DataPatch.zip"
        try {
            Write-Host "  Downloading delta data patch (HoD_DataPatch.zip)..." -ForegroundColor Cyan
            Http-DownloadFile $patchUrl $patchZip $timeoutSec "DataPatch"
            $n = Apply-FromZip $patchZip $changedData
            Write-Host "  [Delta] Applied $n updated data file(s) from HoD_DataPatch.zip." -ForegroundColor Green
            $dataDone = $true
        } catch {
            Write-Host "  [Info] HoD_DataPatch.zip unavailable ($($_.Exception.Message)); falling back to full pack..." -ForegroundColor DarkYellow
        }
    }

    if (-not $exeDone -and $dataDone) {
        # Download standalone harmonyrecomp.exe ONLY when exe actually changed!
        $exeUrl = if ($assetExe) { $assetExe } else { Join-Url $baseFeedUrl "harmonyrecomp.exe" }
        $exeTmp = Join-Path $tmpRoot "harmonyrecomp.exe.tmp"
        try {
            Write-Host "  Downloading updated harmonyrecomp.exe..." -ForegroundColor Cyan
            Http-DownloadFile $exeUrl $exeTmp $timeoutSec "harmonyrecomp.exe"
            Backup-PreModIfMissing $changedExe.Arc $changedExe.Dst
            Atomic-ReplaceFile $exeTmp $changedExe.Dst $changedExe.Sha
            Write-Host "  [Delta] Updated harmonyrecomp.exe." -ForegroundColor Green
            $exeDone = $true
        } catch {
            Write-Host "  [Info] Standalone harmonyrecomp.exe unavailable; falling back to HoD_ModPack.zip..." -ForegroundColor DarkYellow
        }
    }

    # ---- Strategy 3: Fallback to HoD_ModPack.zip (extracting ONLY changed files) ----
    if (-not $dataDone -or -not $exeDone) {
        $fullUrl = if ($assetFullZip) { $assetFullZip } else { Join-Url $baseFeedUrl "HoD_ModPack.zip" }
        $fullZip = Join-Path $tmpRoot "HoD_ModPack.zip"
        Write-Host "  Downloading HoD_ModPack.zip..." -ForegroundColor Cyan
        Http-DownloadFile $fullUrl $fullZip $timeoutSec "HoD_ModPack.zip"
        $needList = New-Object System.Collections.Generic.List[object]
        if (-not $dataDone) { foreach ($d in $changedData) { $needList.Add($d) } }
        if (-not $exeDone) { $needList.Add($changedExe) }
        $n = Apply-FromZip $fullZip $needList
        Write-Host "  Applied $n updated file(s) from HoD_ModPack.zip." -ForegroundColor Green
    }

    # ---- 3. Final full SHA-256 verification of ALL files in manifest ---------------
    $bad = 0
    foreach ($prop in $remote.files.PSObject.Properties) {
        $arc = [string]$prop.Name
        $expHash = ([string]$prop.Value).ToLowerInvariant()
        $dst = Resolve-TargetPath $arc
        if (-not $dst) { continue }
        $act = Get-FileSha256 $dst
        if ($act -ne $expHash) {
            Write-Host "[MISMATCH] $arc" -ForegroundColor Red
            $bad++
        }
    }
    if ($bad -gt 0) {
        throw "Final verification failed on $bad file(s)!"
    }

    Set-Content -Path $InstalledManifestPath -Value $manifestText -Encoding UTF8

    # Hand off structured patch notes to the game so an unintrusive in-game popup shows once on launch!
    try {
        if (-not (Test-Path $UserRoot)) { New-Item -ItemType Directory -Force -Path $UserRoot | Out-Null }
        $pendingNotesPath = Join-Path $UserRoot "pending_update_notes.toml"
        function Escape-TomlStr([string]$s) {
            return ($s -replace "\\", "\\\\" -replace '"', '\"' -replace "`r", "" -replace "`n", " ")
        }
        $tomlLines = New-Object System.Collections.Generic.List[string]
        $tomlLines.Add('version = "' + (Escape-TomlStr $remoteVer) + '"')
        $tomlLines.Add('prev_version = "' + (Escape-TomlStr $localVer) + '"')
        $tomlLines.Add('sync_hash = "' + (Escape-TomlStr $remoteHash) + '"')
        $tomlLines.Add("files_updated = $totalChanged")
        $notesArr = @()
        if ($remote.patch_notes) {
            foreach ($n in $remote.patch_notes) {
                if ($n) { $notesArr += ('"' + (Escape-TomlStr ([string]$n)) + '"') }
            }
        }
        $tomlLines.Add("notes = [" + ($notesArr -join ", ") + "]")
        Set-Content -Path $pendingNotesPath -Value ($tomlLines -join "`r`n") -Encoding UTF8
    } catch { }

    Write-Host ""
    Write-Host "============================================================================" -ForegroundColor Green
    Write-Host ("  [UPDATED] Installed {0}!  All {1} files verified ({2})" -f $verBanner, $totalFiles, $remoteHash) -ForegroundColor Green
    if ($AutoLaunch) {
        Write-Host "  Launching game now (patch notes will appear in-game)..." -ForegroundColor Cyan
    }
    Write-Host "============================================================================" -ForegroundColor Green
    if ($AutoLaunch) {
        Start-Sleep -Milliseconds 1400
    }
} finally {
    if (Test-Path $tmpRoot) {
        Remove-Item -Recurse -Force -ErrorAction SilentlyContinue $tmpRoot
    }
}
exit 0
