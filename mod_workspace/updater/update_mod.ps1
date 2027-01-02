<#
.SYNOPSIS
  Castlevania: Harmony of Despair (HarmonyRecomp) Expansion Mod Auto-Updater and Installer.

.DESCRIPTION
  Zero-dependency Windows PowerShell 5.1 delta updater for friends' modded installs.
  - Fetches the small manifest_sha256.json first; exits in <0.5s when already up to date.
  - Smart delta download (smallest transfer first):
      1. Individual changed files from <feed_url>/files/<rel_path> (static hosts)
      2. Split HoD_DataPatch.zip + standalone harmonyrecomp.exe (ONLY if the exe changed)
      3. Fallback to HoD_ModPack.zip
  - Saves: an update never writes a save. Before anything is applied, every save profile folder and
    the mod's settings files are copied to save_backups\<time>_<what>\ (never deleted).
  - DLC-safe: mod files for a DLC package are only written into a package the game has fully
    unpacked (it has a 000info folder). For packages not unpacked yet they are staged in
    user_data\hrmod\dlc_overlay\, and the game copies them in right after it unpacks the package.
    Package folders that older versions created with only mod files inside (which made the game skip
    unpacking that DLC, then crash) are removed so the game can unpack the real package.
  - -Install -LocalPackDir <extracted pack>: used by install_mod.bat. Installs from local files,
    brings over the vanilla recomp save when the modded copy has none, and copies already-unpacked
    DLC from the vanilla user data when the modded copy lacks it.
  - -ImportVanillaSave [-VanillaUserRoot <folder>]: copies the vanilla recomp save into this
    install on request (the current modded save is backed up first).
  - Fails open when offline / unreachable during -AutoLaunch so players can always still play.
#>

param(
    [switch]$AutoLaunch,
    [switch]$Force,
    [string]$SetUrl = "",
    [string]$TargetDir = "",
    [string]$LocalPackDir = "",
    [switch]$Install,
    [switch]$ImportVanillaSave,
    [string]$VanillaUserRoot = ""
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
$SaveBackupRoot = Join-Path $RootDir "save_backups"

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
$DlcHeaders = Join-Path $UserRoot "0000000000000000\58410A7A\Headers\00000002"
$OverlayRoot = Join-Path $UserRoot "hrmod\dlc_overlay"
$ModSettingsFiles = @("mod_progress.toml", "mod_extras.toml", "mod_loadouts.toml", "stage_flow.toml", "jukebox.toml", "mod_ui_layout.toml",
    "mod_cards.toml", "mod_aura.toml", "mod_pity.toml", "mod_saved_palettes.toml", "mod_records.toml",
    "mod_achievements.toml", "mod_daily.toml", "mod_player_cards.toml", "mod_prestige.toml", "mod_rafe.toml")
$SaveRel = "58410A7A\00000001\dchd_savedata\savedata.dat"
$script:PendingDlc = [System.Collections.Generic.HashSet[string]]::new([StringComparer]::OrdinalIgnoreCase)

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

# A manifest entry must stay inside the mod's three folders: no "..", no drive or absolute paths.
function Test-SafeArc([string]$arcKey) {
    if (-not $arcKey -or $arcKey.Contains("\") -or $arcKey.Contains(":")) { return $false }
    foreach ($seg in $arcKey.Split("/")) {
        if ($seg -eq "" -or $seg -eq "." -or $seg -eq "..") { return $false }
    }
    return $true
}

function Resolve-TargetPath([string]$arcKey) {
    if (-not (Test-SafeArc $arcKey)) { return $null }
    if ($arcKey.StartsWith("base_data/")) {
        return Join-Path $BaseDst ($arcKey.Substring(10) -replace "/", "\")
    } elseif ($arcKey.StartsWith("dlc_data/")) {
        return Join-Path $DlcDst ($arcKey.Substring(9) -replace "/", "\")
    } elseif ($arcKey.StartsWith("game_bin/")) {
        return Join-Path $GameDir ($arcKey.Substring(9) -replace "/", "\")
    }
    return $null
}

function Get-DlcPackage([string]$arcKey) {
    if (-not $arcKey.StartsWith("dlc_data/")) { return $null }
    $parts = $arcKey.Substring(9).Split("/")
    if ($parts.Count -lt 2) { return $null }
    return $parts[0]
}

function Get-OverlayPath([string]$arcKey) {
    return Join-Path $OverlayRoot ($arcKey.Substring(9) -replace "/", "\")
}

# The game unpacked this DLC package (any folder counts as "installed" to the game, so a folder
# without 000info is one it will never unpack: never write mod files into it).
function Test-DlcUnpacked([string]$pkg) {
    return (Test-Path (Join-Path (Join-Path $DlcDst $pkg) "000info"))
}

# Where a manifest file lives in this install: DLC files of packages that aren't unpacked yet go to
# the staging folder the game applies after unpacking.
function Resolve-EffectivePath([string]$arcKey) {
    $dst = Resolve-TargetPath $arcKey
    if (-not $dst) { return $null }
    $pkg = Get-DlcPackage $arcKey
    if ($pkg -and $script:PendingDlc.Contains($pkg)) { return Get-OverlayPath $arcKey }
    return $dst
}

function Backup-PreModIfMissing([string]$arcKey, [string]$targetPath) {
    if (-not (Test-Path $targetPath)) { return }
    if ($targetPath.StartsWith($OverlayRoot, [StringComparison]::OrdinalIgnoreCase)) { return }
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
    $req.UserAgent = "HoD-Expansion-Updater/3.1"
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
    $req.UserAgent = "HoD-Expansion-Updater/3.1"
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

function Invoke-Robocopy([string]$src, [string]$dst) {
    & robocopy $src $dst /E /R:2 /W:1 /NFL /NDL /NJH /NJS /NP | Out-Null
    if ($LASTEXITCODE -ge 8) { throw "copy '$src' -> '$dst' failed (robocopy $LASTEXITCODE)" }
}

# ---- Saves -----------------------------------------------------------------------------

function Get-ProfileDirs([string]$root) {
    if (-not $root -or -not (Test-Path $root)) { return @() }
    return @(Get-ChildItem -Path $root -Directory -ErrorAction SilentlyContinue |
        Where-Object { $_.Name -match '^[0-9A-Fa-f]{16}$' -and $_.Name -ne "0000000000000000" })
}

function Get-NewestSave([string]$root) {
    $best = $null
    foreach ($d in Get-ProfileDirs $root) {
        $f = Join-Path $d.FullName $SaveRel
        if (Test-Path $f) {
            $item = Get-Item $f
            if (-not $best -or $item.LastWriteTimeUtc -gt $best.LastWriteTimeUtc) { $best = $item }
        }
    }
    return $best
}

# Copies every save profile folder + the mod's settings files. Never deletes anything.
function Backup-UserSaves([string]$label) {
    $dirs = Get-ProfileDirs $UserRoot
    $files = @($ModSettingsFiles | ForEach-Object { Join-Path $UserRoot $_ } | Where-Object { Test-Path $_ })
    if ($dirs.Count -eq 0 -and $files.Count -eq 0) { return $null }
    $safe = $label -replace '[^A-Za-z0-9._-]', '_'
    $dest = Join-Path $SaveBackupRoot ("{0}_{1}" -f (Get-Date -Format "yyyyMMdd_HHmmss"), $safe)
    $n = 2
    while (Test-Path $dest) { $dest = Join-Path $SaveBackupRoot ("{0}_{1}_{2}" -f (Get-Date -Format "yyyyMMdd_HHmmss"), $safe, $n); $n++ }
    New-Item -ItemType Directory -Force -Path $dest | Out-Null
    foreach ($d in $dirs) { Invoke-Robocopy $d.FullName (Join-Path $dest $d.Name) }
    foreach ($f in $files) { Copy-Item -Force -Path $f -Destination $dest }
    return $dest
}

# Folders the vanilla HarmonyRecomp may keep its user data in (saves + unpacked DLC).
function Find-VanillaUserRoots {
    $cands = New-Object System.Collections.Generic.List[string]
    if ($VanillaUserRoot) {
        # Named explicitly: use only that folder
        $out = New-Object System.Collections.Generic.List[string]
        if (Test-Path $VanillaUserRoot) { $out.Add([IO.Path]::GetFullPath($VanillaUserRoot).TrimEnd("\")) }
        return $out.ToArray()
    }
    # A copied recomp folder's own config usually names its user data folder
    $toml = Join-Path $GameDir "harmonyrecomp.toml"
    if (Test-Path $toml) {
        foreach ($line in Get-Content $toml -ErrorAction SilentlyContinue) {
            if ($line -match '^\s*user_data_root\s*=\s*''(.+)''\s*$') { $cands.Add($Matches[1]) }
            elseif ($line -match '^\s*user_data_root\s*=\s*"(.+)"\s*$') { $cands.Add(($Matches[1] -replace '\\\\', '\')) }
        }
    }
    $docs = [Environment]::GetFolderPath("MyDocuments")
    if ($docs) { $cands.Add((Join-Path $docs "harmonyrecomp")) }
    if ($env:USERPROFILE) {
        $cands.Add((Join-Path $env:USERPROFILE "Documents\harmonyrecomp"))
        foreach ($od in @(Get-ChildItem -Path $env:USERPROFILE -Directory -Filter "OneDrive*" -ErrorAction SilentlyContinue)) {
            $cands.Add((Join-Path $od.FullName "Documents\harmonyrecomp"))
        }
    }
    $self = [IO.Path]::GetFullPath($UserRoot).TrimEnd("\")
    $seen = @{}
    $out = New-Object System.Collections.Generic.List[string]
    foreach ($c in $cands) {
        if (-not $c) { continue }
        try { $full = [IO.Path]::GetFullPath($c).TrimEnd("\") } catch { continue }
        $key = $full.ToLowerInvariant()
        if ($full -ieq $self -or $seen.ContainsKey($key)) { continue }
        $seen[$key] = $true
        if (Test-Path $full) { $out.Add($full) }
    }
    return $out.ToArray()
}

# Copy the newest vanilla save into this install. $OnlyIfMissing: leave an existing modded save alone.
function Import-VanillaSave([bool]$OnlyIfMissing) {
    $existing = Get-NewestSave $UserRoot
    if ($existing -and $OnlyIfMissing) {
        Write-Host "  [Saves] This install already has a save; it was left as is." -ForegroundColor DarkCyan
        return $true
    }
    $best = $null
    foreach ($r in Find-VanillaUserRoots) {
        $s = Get-NewestSave $r
        if ($s -and (-not $best -or $s.LastWriteTimeUtc -gt $best.LastWriteTimeUtc)) { $best = $s }
    }
    if (-not $best) {
        Write-Host "  [Saves] No vanilla HarmonyRecomp save was found to bring over; the game starts a new one." -ForegroundColor Yellow
        Write-Host "          If yours is somewhere else: update_mod.bat --import-save ""<folder that contains B13EBABEBABEBABE>""" -ForegroundColor Yellow
        return $false
    }
    if ($existing) {
        $bk = Backup-UserSaves "before_vanilla_save_import"
        Write-Host "  [Saves] Backed up the current modded save to $bk" -ForegroundColor DarkCyan
    }
    # savedata.dat -> dchd_savedata -> 00000001 -> 58410A7A -> <profile>
    $profileDir = $best.Directory.Parent.Parent.Parent
    Invoke-Robocopy $profileDir.FullName (Join-Path $UserRoot $profileDir.Name)
    Write-Host ("  [Saves] Copied your vanilla save (last saved {0}) from {1}. The original was not touched." -f $best.LastWriteTime, $profileDir.FullName) -ForegroundColor Green
    return $true
}

# ---- DLC ---------------------------------------------------------------------------------

# Packages the game's own build can load (dlc_packages.txt next to the exe): only those are kept.
function Get-BuiltDlcPackages {
    $set = [System.Collections.Generic.HashSet[string]]::new([StringComparer]::OrdinalIgnoreCase)
    $list = Join-Path $GameDir "dlc_packages.txt"
    if (Test-Path $list) {
        foreach ($line in Get-Content $list -ErrorAction SilentlyContinue) {
            $name = ($line -split "`t")[0].Trim()
            if ($name) { [void]$set.Add($name) }
        }
    }
    return ,$set
}

# Install mode: copy complete, already-unpacked packages (000info + header) from the vanilla user data
# for packages this install lacks and its build can load. Saves unpacking them again.
# The game unpacks a package from a dlc folder next to assets\ or next to the exe.
function Get-DlcSourceFile([string]$pkg) {
    $assetsDir = Split-Path -Parent $BaseDst
    foreach ($dir in @((Join-Path (Split-Path -Parent $assetsDir) "dlc"), (Join-Path $GameDir "dlc"))) {
        $f = Join-Path $dir $pkg
        if (Test-Path -LiteralPath $f -PathType Leaf) { return $f }
    }
    return $null
}

function Copy-VanillaDlc($Only = $null) {
    $built = Get-BuiltDlcPackages
    if ($built.Count -eq 0) { return 0 }
    $copied = 0
    foreach ($r in Find-VanillaUserRoots) {
        $src = Join-Path $r "0000000000000000\58410A7A\00000002"
        $srcHdr = Join-Path $r "0000000000000000\58410A7A\Headers\00000002"
        if (-not (Test-Path $src)) { continue }
        foreach ($pkg in @(Get-ChildItem -Path $src -Directory -ErrorAction SilentlyContinue)) {
            if (-not $built.Contains($pkg.Name)) { continue }
            if ($null -ne $Only -and -not $Only.Contains($pkg.Name)) { continue }
            $hdr = Join-Path $srcHdr ($pkg.Name + ".header")
            if (-not (Test-Path (Join-Path $pkg.FullName "000info")) -or -not (Test-Path $hdr)) { continue }
            if (Test-Path (Join-Path $DlcDst $pkg.Name)) { continue }
            Invoke-Robocopy $pkg.FullName (Join-Path $DlcDst $pkg.Name)
            if (-not (Test-Path $DlcHeaders)) { New-Item -ItemType Directory -Force -Path $DlcHeaders | Out-Null }
            Copy-Item -Force $hdr (Join-Path $DlcHeaders ($pkg.Name + ".header"))
            $copied++
        }
    }
    return $copied
}

# A package folder without 000info that holds nothing but this mod's files was made by an older
# installer/updater before the DLC was unpacked. The game treats any folder as installed and never
# unpacks over it, which breaks that DLC. Remove it (only if every file in it is ours).
function Repair-BrokenDlcFolder([string]$pkg, $ourRels) {
    $dir = Join-Path $DlcDst $pkg
    if (-not (Test-Path $dir) -or (Test-Path (Join-Path $dir "000info"))) { return $false }
    $root = (Resolve-Path $dir).Path.TrimEnd("\") + "\"
    foreach ($f in @(Get-ChildItem -Path $dir -Recurse -File -Force -ErrorAction Stop)) {
        $rel = $f.FullName.Substring($root.Length).Replace("\", "/")
        if (-not $ourRels.Contains($rel)) {
            Write-Host "  [DLC] $pkg has no 000info but holds files that aren't the mod's ($rel); left alone." -ForegroundColor Yellow
            return $false
        }
    }
    Remove-Item -Recurse -Force $dir
    return $true
}

function Write-InstalledManifest([string]$text) {
    $obj = $text | ConvertFrom-Json
    if ($script:PendingDlc.Count -gt 0) {
        $obj | Add-Member -NotePropertyName pending_dlc -NotePropertyValue ([string[]]@($script:PendingDlc | Sort-Object)) -Force
    }
    # Which release's vanilla_files this install was checked against; the launch fast path runs the
    # check again whenever this doesn't match (first launch after an update, or files still unrestored).
    if ($obj.vanilla_files) {
        $mark = if ($script:VanillaUnrestored.Count -eq 0 -and $script:VanillaChecked) { [string]$obj.pack_hash_short } else { "" }
        $obj | Add-Member -NotePropertyName vanilla_checked -NotePropertyValue $mark -Force
    }
    Set-Content -Path $InstalledManifestPath -Value ($obj | ConvertTo-Json -Depth 10) -Encoding UTF8
}

function Clear-AppliedOverlays($packages) {
    foreach ($pkg in $packages) {
        if ($script:PendingDlc.Contains($pkg)) { continue }
        $dir = Join-Path $OverlayRoot $pkg
        if (Test-Path $dir) { Remove-Item -Recurse -Force -ErrorAction SilentlyContinue $dir }
    }
}

# ---- Files a release no longer ships go back to vanilla ----------------------------------
# The manifest's "vanilla_files" lists every game table the current release does NOT change, with the
# SHA-256 of the clean vanilla file. Older releases shipped some of them modded (v3.0.9 and older:
# boosted Normal/Hard stage files and enemy tables), and the updater only writes files a release
# lists, so those old copies stayed. Each one that differs is replaced by a clean copy from this PC
# (only a file whose hash matches vanilla is used): the backup made before the mod first replaced it,
# the dev vanilla_backup folder, or for DLC the vanilla HarmonyRecomp's unpacked DLC.
# Nothing is downloaded: game data never comes from the mod's host.
$script:VanillaUnrestored = @()
$script:VanillaRootsCache = $null

function Get-VanillaCandidates([string]$arcKey) {
    $out = New-Object System.Collections.Generic.List[string]
    $rel = $null
    if ($arcKey.StartsWith("base_data/")) {
        $rel = $arcKey.Substring(10) -replace "/", "\"
        $out.Add((Join-Path $BackupDir ("base_data\" + $rel)))
        $out.Add((Join-Path $RootDir ("vanilla_backup\base_data\" + $rel)))
    } elseif ($arcKey.StartsWith("dlc_data/")) {
        $rel = $arcKey.Substring(9) -replace "/", "\"
        $out.Add((Join-Path $BackupDir ("dlc_data\" + $rel)))
        $out.Add((Join-Path $RootDir ("vanilla_backup\dlc_data\" + $rel)))
        if ($null -eq $script:VanillaRootsCache) { $script:VanillaRootsCache = @(Find-VanillaUserRoots) }
        foreach ($r in $script:VanillaRootsCache) {
            $out.Add((Join-Path $r ("0000000000000000\58410A7A\00000002\" + $rel)))
        }
    }
    return $out.ToArray()
}

function Restore-VanillaFiles($vanillaFiles) {
    $restored = 0
    $missing = New-Object System.Collections.Generic.List[string]
    if (-not $vanillaFiles) { $script:VanillaUnrestored = @(); return 0 }
    $hashCache = @{}
    foreach ($prop in $vanillaFiles.PSObject.Properties) {
        $arc = [string]$prop.Name
        $want = ([string]$prop.Value).ToLowerInvariant()
        if (-not (Test-SafeArc $arc)) { continue }
        $pkg = Get-DlcPackage $arc
        if ($pkg) {
            # An old staged copy would be copied in when the game unpacks the package: drop it.
            $ov = Get-OverlayPath $arc
            if (Test-Path -LiteralPath $ov) { Remove-Item -Force -LiteralPath $ov -ErrorAction SilentlyContinue }
            # DLC the game hasn't unpacked yet comes out of the package clean.
            if (-not (Test-DlcUnpacked $pkg)) { continue }
        }
        $dst = Resolve-TargetPath $arc
        if (-not $dst -or -not (Test-Path -LiteralPath $dst)) { continue }
        if ((Get-FileSha256 $dst) -eq $want) { continue }
        $src = $null
        foreach ($c in Get-VanillaCandidates $arc) {
            if (-not (Test-Path -LiteralPath $c -PathType Leaf)) { continue }
            if (-not $hashCache.ContainsKey($c)) { $hashCache[$c] = Get-FileSha256 $c }
            if ($hashCache[$c] -eq $want) { $src = $c; break }
        }
        if (-not $src) { $missing.Add($arc); continue }
        $tmp = "$dst.hrmod_vanilla.tmp"
        Copy-Item -Force -LiteralPath $src -Destination $tmp
        Atomic-ReplaceFile $tmp $dst $want
        $restored++
    }
    $script:VanillaUnrestored = [string[]]@($missing)
    if ($restored -gt 0) {
        Write-Host ("  [Vanilla] Put back {0} game file(s) that an older mod version had changed and this version leaves vanilla (e.g. old boosted Normal/Hard chest tables)." -f $restored) -ForegroundColor Green
    }
    if ($missing.Count -gt 0) {
        Write-Host ("  [Vanilla] {0} game file(s) still hold changes from an older mod version, and no clean copy was found on this PC:" -f $missing.Count) -ForegroundColor Yellow
        foreach ($m in ($missing | Select-Object -First 8)) { Write-Host "            $m" -ForegroundColor Yellow }
        if ($missing.Count -gt 8) { Write-Host ("            ... and {0} more" -f ($missing.Count - 8)) -ForegroundColor Yellow }
        Write-Host "          Copy those files from your normal (vanilla) HarmonyRecomp folder over the ones in this folder," -ForegroundColor Yellow
        Write-Host "          or reinstall the mod into a fresh copy of it. The updater checks again on every launch." -ForegroundColor Yellow
    }
    return $restored
}

# ---- Handle -SetUrl configuration mode ----------------------------------------
$cfg = Load-Config
if ($SetUrl) {
    $cfg.feed_url = Normalize-FeedUrl $SetUrl
    Save-Config $cfg
    Write-Host "[OK] Saved update URL to updater_config.json:" -ForegroundColor Green
    Write-Host "     $($cfg.feed_url)" -ForegroundColor Cyan
    if (-not $Force) { exit 0 }
}

# ---- -ImportVanillaSave: copy the vanilla recomp save into this install -------------
if ($ImportVanillaSave) {
    if (Test-GameRunning) {
        Write-Host "[ERROR] Close the game first, then run this again." -ForegroundColor Red
        exit 1
    }
    $ok = Import-VanillaSave $false
    exit $(if ($ok) { 0 } else { 1 })
}

$isLocal = [bool]$LocalPackDir
$timeoutSec = [Math]::Max(3, [int]$cfg.timeout_seconds)
if ($isLocal) {
    $LocalPackDir = (Resolve-Path $LocalPackDir).Path
    $manifestText = [System.IO.File]::ReadAllText((Join-Path $LocalPackDir "manifest_sha256.json"))
    $remote = $manifestText | ConvertFrom-Json
    $baseFeedUrl = ""
} else {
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

    # ---- 1. Fetch remote manifest_sha256.json ----------------------------------------------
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
}

if (-not $remote -or -not $remote.files -or -not $remote.pack_hash_short) {
    Write-Host "[ERROR] manifest_sha256.json is invalid." -ForegroundColor Red
    exit $(if ($AutoLaunch) { 0 } else { 1 })
}

$remoteVer = [string]$remote.mod_version
$remoteHash = [string]$remote.pack_hash_short
$localVer = ""
$recordedPending = @()
$localMan = $null
if (Test-Path $InstalledManifestPath) {
    try {
        $localMan = Get-Content -Path $InstalledManifestPath -Raw -Encoding UTF8 | ConvertFrom-Json
        if ($localMan.mod_version) { $localVer = [string]$localMan.mod_version }
        if ($localMan.pending_dlc) { $recordedPending = @($localMan.pending_dlc | ForEach-Object { [string]$_ }) }
    } catch { $localMan = $null }
}

# ---- DLC packages the mod edits, and which of them the game hasn't unpacked ----------------
$dlcRels = @{}
foreach ($prop in $remote.files.PSObject.Properties) {
    $arc = [string]$prop.Name
    $pkg = Get-DlcPackage $arc
    if (-not $pkg -or -not (Test-SafeArc $arc)) { continue }
    if (-not $dlcRels.ContainsKey($pkg)) {
        $dlcRels[$pkg] = [System.Collections.Generic.HashSet[string]]::new([StringComparer]::OrdinalIgnoreCase)
    }
    [void]$dlcRels[$pkg].Add($arc.Substring(10 + $pkg.Length))
}
foreach ($pkg in $dlcRels.Keys) {
    if (-not (Test-DlcUnpacked $pkg)) { [void]$script:PendingDlc.Add($pkg) }
}

# Fast path during AutoLaunch: same release installed, exe present, no DLC changed state -> launch now.
if ($AutoLaunch -and -not $Force -and $localMan) {
    $samePending = (@($recordedPending | Sort-Object) -join ",") -eq (@($script:PendingDlc | Sort-Object) -join ",")
    $vanillaOk = (-not $remote.vanilla_files) -or ([string]$localMan.vanilla_checked -eq $remoteHash)
    if ($localMan.pack_hash_short -eq $remoteHash -and (Test-Path (Join-Path $GameDir "harmonyrecomp.exe")) -and $samePending -and $vanillaOk) {
        Write-Host "[Updater] Up to date! (v$remoteVer | Sync Hash: $remoteHash) - Launching game..." -ForegroundColor Green
        exit 0
    }
}

$gameRunning = Test-GameRunning
if ($isLocal -and $gameRunning) {
    Write-Host "[ERROR] harmonyrecomp.exe is running in this folder. Close the game first, then run the installer again." -ForegroundColor Red
    exit 1
}

# Repair DLC folders that older versions broke, so the game can unpack those packages.
if ($script:PendingDlc.Count -gt 0 -and -not $gameRunning) {
    foreach ($pkg in @($script:PendingDlc)) {
        try {
            if (Repair-BrokenDlcFolder $pkg $dlcRels[$pkg]) {
                Write-Host "  [DLC] Removed a broken folder for DLC package $pkg (it held only mod files, so the game never unpacked that DLC). The game unpacks it on its next start." -ForegroundColor Yellow
            }
        } catch {
            Write-Host "  [DLC] Could not repair the folder for $pkg ($($_.Exception.Message))." -ForegroundColor Yellow
        }
    }
}

if ($Install) {
    # Unpacked DLC already sitting in the vanilla user data saves unpacking it again.
    try {
        $n = Copy-VanillaDlc
        if ($n -gt 0) { Write-Host "  [DLC] Copied $n already-unpacked DLC package(s) from your vanilla HarmonyRecomp data." -ForegroundColor Green }
    } catch {
        Write-Host "  [DLC] Could not copy unpacked DLC from your vanilla data ($($_.Exception.Message)); the game unpacks it itself." -ForegroundColor Yellow
    }
    foreach ($pkg in @($script:PendingDlc)) {
        if (Test-DlcUnpacked $pkg) { [void]$script:PendingDlc.Remove($pkg) }
    }
    try {
        [void](Import-VanillaSave $true)
    } catch {
        Write-Host "  [Saves] Could not bring over your vanilla save ($($_.Exception.Message)). Run update_mod.bat --import-save later." -ForegroundColor Yellow
    }
}

# Pending packages the game can't unpack (no package file in its dlc folder): use an unpacked copy
# from the vanilla user data if there is one, else say what's missing.
$noSource = [System.Collections.Generic.HashSet[string]]::new([StringComparer]::OrdinalIgnoreCase)
foreach ($pkg in @($script:PendingDlc)) {
    if (-not (Get-DlcSourceFile $pkg)) { [void]$noSource.Add($pkg) }
}
if ($noSource.Count -gt 0 -and -not $gameRunning) {
    try {
        $n = Copy-VanillaDlc $noSource
        if ($n -gt 0) { Write-Host "  [DLC] Copied $n unpacked DLC package(s) from your vanilla HarmonyRecomp data." -ForegroundColor Green }
    } catch {
        Write-Host "  [DLC] Could not copy unpacked DLC from your vanilla data ($($_.Exception.Message))." -ForegroundColor Yellow
    }
    foreach ($pkg in @($noSource)) {
        if (Test-DlcUnpacked $pkg) {
            [void]$script:PendingDlc.Remove($pkg)
        } else {
            Write-Host "  [DLC] MISSING: DLC package $pkg isn't in your dlc folder, so the game can't unpack it." -ForegroundColor Yellow
            Write-Host "        Copy the file named $pkg from your normal HarmonyRecomp's dlc folder into" -ForegroundColor Yellow
            Write-Host "        $(Join-Path (Split-Path -Parent (Split-Path -Parent $BaseDst)) 'dlc'), then start the game once and run update_mod.bat." -ForegroundColor Yellow
        }
    }
}

# ---- Files this release no longer ships: back to vanilla (from this PC's own clean copies) ----
$script:VanillaChecked = $false
if ($remote.vanilla_files -and -not $gameRunning) {
    try {
        [void](Restore-VanillaFiles $remote.vanilla_files)
        $script:VanillaChecked = $true
    } catch {
        Write-Host "  [Vanilla] Could not check old mod files ($($_.Exception.Message)); trying again next launch." -ForegroundColor Yellow
    }
}

# ---- 2. Compute exact per-file delta against local install ---------------------
$changedData = New-Object System.Collections.Generic.List[object]
$changedExe = $null
$totalFiles = 0

foreach ($prop in $remote.files.PSObject.Properties) {
    $arc = [string]$prop.Name
    $expHash = ([string]$prop.Value).ToLowerInvariant()
    $dst = Resolve-EffectivePath $arc
    if (-not $dst) { continue }
    $totalFiles++
    $curHash = Get-FileSha256 $dst
    if ($curHash -ne $expHash) {
        $item = [PSCustomObject]@{ Arc = $arc; Dst = $dst; Sha = $expHash; Stage = $null }
        $pkg = Get-DlcPackage $arc
        if ($pkg -and -not $script:PendingDlc.Contains($pkg)) {
            # Package got unpacked since its files were staged: use the staged copy, no download
            $staged = Get-OverlayPath $arc
            if ((Get-FileSha256 $staged) -eq $expHash) { $item.Stage = $staged }
        }
        if ($arc -eq "game_bin/harmonyrecomp.exe") {
            $changedExe = $item
        } else {
            $changedData.Add($item)
        }
    }
}

$totalChanged = $changedData.Count + $(if ($changedExe) { 1 } else { 0 })
if ($totalChanged -eq 0) {
    Clear-AppliedOverlays $dlcRels.Keys
    Write-InstalledManifest $manifestText
    Write-Host "[Updater] All $totalFiles files verified up to date! (v$remoteVer | Sync Hash: $remoteHash)" -ForegroundColor Green
    exit 0
}

$verBanner = if ($localVer -and $localVer -ne $remoteVer) { "v$localVer -> v$remoteVer" } else { "v$remoteVer" }
Write-Host ""
Write-Host "============================================================================" -ForegroundColor Yellow
if ($isLocal) {
    Write-Host ("  INSTALLING  v{0}  (Sync Hash: {1})" -f $remoteVer, $remoteHash) -ForegroundColor Yellow
} else {
    Write-Host ("  UPDATE FOUND!  {0}  (Sync Hash: {1})" -f $verBanner, $remoteHash) -ForegroundColor Yellow
}
Write-Host ("  Updating {0} file(s): {1} data, {2} exe" -f $totalChanged, $changedData.Count, $(if ($changedExe) { 1 } else { 0 })) -ForegroundColor Cyan
Write-Host "============================================================================" -ForegroundColor Yellow

if ($changedExe -and $gameRunning) {
    Write-Host "[ERROR] harmonyrecomp.exe is currently running! Close the game first, then re-run update_mod.bat." -ForegroundColor Red
    exit 1
}

# ---- Back up saves + mod settings before touching anything (updates never write them) ----
try {
    $saveBk = Backup-UserSaves ("before_v" + $remoteVer)
    if ($saveBk) { Write-Host "  [Saves] Backed up your save + mod settings to $saveBk" -ForegroundColor DarkCyan }
} catch {
    Write-Host "[ERROR] Could not back up your save before updating ($($_.Exception.Message)). Nothing was changed." -ForegroundColor Red
    exit $(if ($AutoLaunch) { 0 } else { 1 })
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

    function Apply-FromLocalFile([string]$srcPath, $item) {
        $tmpFile = Join-Path $tmpRoot ("local_" + [Guid]::NewGuid().ToString("N") + ".tmp")
        Copy-Item -Force $srcPath $tmpFile
        Backup-PreModIfMissing $item.Arc $item.Dst
        Atomic-ReplaceFile $tmpFile $item.Dst $item.Sha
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
            # Self-update update_mod.ps1 / update_mod.bat if shipped inside the zip
            # (does not affect the currently executing script)
            foreach ($selfName in @("update_mod.ps1", "update_mod.bat")) {
                $updEntry = $zip.GetEntry($selfName)
                if ($updEntry) {
                    $selfDst = Join-Path $RootDir $selfName
                    $selfTmp = Join-Path $tmpRoot ($selfName + ".tmp")
                    [System.IO.Compression.ZipFileExtensions]::ExtractToFile($updEntry, $selfTmp, $true)
                    Move-Item -Force $selfTmp $selfDst
                }
            }
            return $applied
        } finally {
            $zip.Dispose()
        }
    }

    # ---- The new exe first, into the temp folder: by far the biggest download, and a release's data
    # files need it. Nothing is changed until it is here and its hash is right, so a lost connection
    # leaves the old version whole instead of new data with an old exe. ----
    $exeTmp = Join-Path $tmpRoot "harmonyrecomp.exe.tmp"
    $fullZip = Join-Path $tmpRoot "HoD_ModPack.zip"
    $fullUrl = if ($assetFullZip) { $assetFullZip } else { Join-Url $baseFeedUrl "HoD_ModPack.zip" }
    $exeReady = $false
    $fullReady = $false
    if ($changedExe -and -not $isLocal) {
        $exeUrl = if ($assetExe) { $assetExe } else { Join-Url $baseFeedUrl "harmonyrecomp.exe" }
        try {
            Write-Host "  Downloading updated harmonyrecomp.exe..." -ForegroundColor Cyan
            Http-DownloadFile $exeUrl $exeTmp $timeoutSec "harmonyrecomp.exe"
            if ((Get-FileSha256 $exeTmp) -ne $changedExe.Sha) { throw "the downloaded file is damaged" }
            $exeReady = $true
        } catch {
            Write-Host "  [Info] Standalone harmonyrecomp.exe unavailable ($($_.Exception.Message)); falling back to HoD_ModPack.zip..." -ForegroundColor DarkYellow
            Http-DownloadFile $fullUrl $fullZip $timeoutSec "HoD_ModPack.zip"
            $fullReady = $true
        }
    }

    # ---- Strategy 0: files already on this PC (staged DLC files, or the extracted pack) ----
    $fromStage = @($changedData | Where-Object { $_.Stage })
    foreach ($it in $fromStage) {
        Apply-FromLocalFile $it.Stage $it
        [void]$changedData.Remove($it)
    }
    if ($fromStage.Count -gt 0) {
        Write-Host ("  [DLC] Applied {0} staged mod file(s) to newly unpacked DLC." -f $fromStage.Count) -ForegroundColor Green
    }
    if ($isLocal) {
        foreach ($it in $changedData.ToArray()) {
            Apply-FromLocalFile (Join-Path $LocalPackDir ($it.Arc -replace "/", "\")) $it
        }
        $changedData.Clear()
        if ($changedExe) {
            Apply-FromLocalFile (Join-Path $LocalPackDir ($changedExe.Arc -replace "/", "\")) $changedExe
            $changedExe = $null
        }
        Write-Host "  Applied $totalChanged file(s) from the mod pack." -ForegroundColor Green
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

    # ---- Strategy 2: Split HoD_DataPatch.zip + standalone harmonyrecomp.exe ----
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

    if ($exeReady -and $dataDone) {
        Backup-PreModIfMissing $changedExe.Arc $changedExe.Dst
        Atomic-ReplaceFile $exeTmp $changedExe.Dst $changedExe.Sha
        Write-Host "  [Delta] Updated harmonyrecomp.exe." -ForegroundColor Green
        $exeDone = $true
    }

    # ---- Strategy 3: Fallback to HoD_ModPack.zip (extracting ONLY changed files) ----
    if (-not $dataDone -or -not $exeDone) {
        if (-not $fullReady) {
            Write-Host "  Downloading HoD_ModPack.zip..." -ForegroundColor Cyan
            Http-DownloadFile $fullUrl $fullZip $timeoutSec "HoD_ModPack.zip"
        }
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
        $dst = Resolve-EffectivePath $arc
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

    Clear-AppliedOverlays $dlcRels.Keys
    Write-InstalledManifest $manifestText

    # Hand off structured patch notes to the game so an unintrusive in-game popup shows once on launch!
    try {
        if (-not (Test-Path $UserRoot)) { New-Item -ItemType Directory -Force -Path $UserRoot | Out-Null }
        $pendingNotesPath = Join-Path $UserRoot "pending_update_notes.toml"
        function Escape-TomlStr([string]$s) {
            return ($s.Replace('\', '\\') -replace '"', '\"' -replace "`r", "" -replace "`n", " ")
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
    Write-Host ("  [{0}] {1}!  All {2} files verified ({3})" -f $(if ($isLocal) { "INSTALLED" } else { "UPDATED" }), $verBanner, $totalFiles, $remoteHash) -ForegroundColor Green
    if ($script:PendingDlc.Count -gt 0) {
        Write-Host ("  {0} DLC package(s) aren't unpacked yet; their mod files are staged and the game" -f $script:PendingDlc.Count) -ForegroundColor Cyan
        Write-Host "  applies them itself when it unpacks that DLC on start." -ForegroundColor Cyan
    }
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
