# Friend install kit: one zip with the signed private RC APK, ready-to-flash
# firmware for the watch and the CYD, the install guide, and checksums.
#
#   .\tools\release\Build-FriendKit.ps1 -Rc 35
#
# - Reads the RC's source commit from rcN-private\RCn_TEST_REPORT.txt and
#   builds the firmware from `git archive` of that same commit in a temporary
#   folder, so the firmware in the kit matches the app whatever is checked out.
#   The install guide comes from the current docs\FRIEND_INSTALL.md, which must
#   be committed.
# - Builds the watch, CYD (ILI9341) and CYD (ST7789) firmware with PlatformIO
#   and merges each into one "full" image to flash at 0x0 (first install), plus
#   the app-only image to flash at 0x10000 (update that keeps saved data).
# - Never signs, installs, uploads or publishes anything, and needs no
#   passwords. Output: WDGHUD-Android\app\build\outputs\friendkit-rcN\ (ignored
#   by Git) and WDGHUD-FriendKit-RCN.zip next to it.
[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)][ValidateRange(7, 99)][int]$Rc,
    [string]$Pio = (Join-Path $HOME '.platformio\penv\Scripts\pio.exe'),
    [string]$Esptool = (Join-Path $HOME '.platformio\packages\tool-esptool\esptool.exe'),
    [string]$BootApp0 = (Join-Path $HOME '.platformio\packages\framework-arduinoespressif32\tools\partitions\boot_app0.bin')
)
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

function Assert-Exit([string]$step) {
    if ($LASTEXITCODE -ne 0) { throw "$step failed (exit $LASTEXITCODE)." }
}
# Runs a native tool and judges it by its exit code only. Windows PowerShell
# turns a tool's stderr lines (PlatformIO and esptool print progress there)
# into errors when output is redirected, which would stop the script mid-build.
function Invoke-Tool([string]$step, [string]$exe, [string[]]$arguments) {
    $saved = $ErrorActionPreference
    $ErrorActionPreference = 'Continue'
    try { & $exe @arguments 2>&1 | ForEach-Object { "$_" } | Out-Host }
    finally { $ErrorActionPreference = $saved }
    Assert-Exit $step
}

$repo = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
$outputs = Join-Path $repo 'WDGHUD-Android\app\build\outputs'
$rcDir = Join-Path $outputs "rc$Rc-private"
$report = Join-Path $rcDir "RC$($Rc)_TEST_REPORT.txt"
$tmp = Join-Path $HOME ("wkit$Rc-" + [guid]::NewGuid().ToString('N').Substring(0,8))
$firmwareDir = Join-Path $tmp 'WDGHeadsUp'
$kit = Join-Path $outputs "friendkit-rc$Rc"
$zip = Join-Path $outputs "WDGHUD-FriendKit-RC$Rc.zip"

foreach ($tool in @($Pio, $Esptool, $BootApp0)) {
    if (-not (Test-Path -LiteralPath $tool -PathType Leaf)) { throw "Missing: $tool" }
}
if (-not (Test-Path -LiteralPath $report -PathType Leaf)) {
    throw "No RC$Rc build found ($report). Build it first with Build-PrivateRc.ps1."
}
$apk = @(Get-ChildItem -LiteralPath $rcDir -Filter "WDGHUD-RC$Rc-*.apk")
if ($apk.Count -ne 1) { throw "Expected exactly one RC$Rc APK in $rcDir." }
$apk = $apk[0]

# The APK must still match its own report (no swapped or damaged file).
$reportText = Get-Content -LiteralPath $report -Raw
$apkHash = (Get-FileHash -LiteralPath $apk.FullName -Algorithm SHA256).Hash.ToLowerInvariant()
if ($reportText -notmatch "APK SHA-256:\s*$apkHash") { throw "APK SHA-256 does not match $report." }
if ($reportText -notmatch 'Source commit:\s*([0-9a-f]{40})') { throw "No source commit in $report." }
$sourceCommit = $Matches[1]
if ($reportText -notmatch 'versionName:\s*(\S+)') { throw "No versionName in $report." }
$versionName = $Matches[1]

Push-Location $repo
try {
    & git cat-file -e "$sourceCommit^{commit}" 2>$null
    if ($LASTEXITCODE -ne 0) { throw "Source commit $sourceCommit is not in this repository." }
    $guideDirty = @(& git status --porcelain -- docs/FRIEND_INSTALL.md); Assert-Exit 'git status'
} finally { Pop-Location }
if ($guideDirty.Count -gt 0) { throw "docs\FRIEND_INSTALL.md has uncommitted changes; commit them first." }

if (Test-Path -LiteralPath $kit) { throw "$kit already exists; remove it or pick another RC." }
if (Test-Path -LiteralPath $zip) { throw "$zip already exists; remove it or pick another RC." }

# Board, chip, bootloader offset and flash settings as PlatformIO uploads them.
$boards = @(
    @{ env = 'esp32-s3-devkitc-1'; name = 'watch';      chip = 'esp32s3'; boot = '0x0';    freq = '80m'; size = '32MB' },
    @{ env = 'cyd';                name = 'cyd-ili9341'; chip = 'esp32';   boot = '0x1000'; freq = '40m'; size = '4MB' },
    @{ env = 'cyd-st7789';         name = 'cyd-st7789';  chip = 'esp32';   boot = '0x1000'; freq = '40m'; size = '4MB' }
)

New-Item -ItemType Directory -Path $tmp | Out-Null
try {
# Firmware source = exactly the RC's commit, never the working tree.
Push-Location $repo
try {
    $archive = Join-Path $tmp 'src.tar'
    & git archive --format=tar -o $archive $sourceCommit WDGHeadsUp; Assert-Exit 'git archive'
} finally { Pop-Location }
& tar -xf $archive -C $tmp; Assert-Exit 'tar -x'

New-Item -ItemType Directory -Path (Join-Path $kit 'firmware') | Out-Null
foreach ($b in $boards) {
    Write-Host "Building $($b.env)..."
    Invoke-Tool "pio run -e $($b.env)" $Pio @('run', '-d', $firmwareDir, '-e', $b.env)
    $build = Join-Path $firmwareDir ".pio\build\$($b.env)"
    $full = Join-Path $kit "firmware\wdghud-$($b.name)-FULL-flash-at-0x0.bin"
    Invoke-Tool "esptool merge-bin ($($b.env))" $Esptool @(
        '--chip', $b.chip, 'merge-bin', '-o', $full,
        '--flash-mode', 'dio', '--flash-freq', $b.freq, '--flash-size', $b.size,
        $b.boot, (Join-Path $build 'bootloader.bin'),
        '0x8000', (Join-Path $build 'partitions.bin'),
        '0xe000', $BootApp0,
        '0x10000', (Join-Path $build 'firmware.bin'))
    Copy-Item -LiteralPath (Join-Path $build 'firmware.bin') `
        -Destination (Join-Path $kit "firmware\wdghud-$($b.name)-UPDATE-flash-at-0x10000.bin")
}
} finally {
    if (Test-Path -LiteralPath $tmp) { Remove-Item -LiteralPath $tmp -Recurse -Force }
}

Copy-Item -LiteralPath $apk.FullName -Destination (Join-Path $kit "WDGHUD-$versionName.apk")
Copy-Item -LiteralPath (Join-Path $repo 'docs\FRIEND_INSTALL.md') -Destination (Join-Path $kit 'INSTALL.md')
Copy-Item -LiteralPath (Join-Path $repo 'LICENSE') -Destination (Join-Path $kit 'LICENSE.txt')
Copy-Item -LiteralPath (Join-Path $repo 'THIRD_PARTY_NOTICES.md') -Destination (Join-Path $kit 'THIRD_PARTY_NOTICES.md')
@(
    "WDG // HUD friend install kit -- private test build, not a public release",
    "App: $versionName ($($apk.Name))",
    "Source commit: $sourceCommit",
    "Source code (GPL-3.0-only): https://github.com/zomgwaffles/WDG-HUD/tree/$sourceCommit",
    "Signing cert SHA-256 and APK SHA-256: see the RC report lines below.",
    ""
) + @(Get-Content -LiteralPath $report) | Set-Content -LiteralPath (Join-Path $kit 'BUILD_INFO.txt') -Encoding utf8

# Checksums for every file in the kit, relative paths, sha256sum format.
Push-Location $kit
try {
    $sums = Get-ChildItem -Recurse -File | Sort-Object FullName | ForEach-Object {
        $rel = (Resolve-Path -LiteralPath $_.FullName -Relative).TrimStart('.', '\').Replace('\', '/')
        "$((Get-FileHash -LiteralPath $_.FullName -Algorithm SHA256).Hash.ToLowerInvariant())  $rel"
    }
    # LF line endings so `sha256sum -c` works on Linux/macOS/Git Bash too.
    [IO.File]::WriteAllText((Join-Path $kit 'SHA256SUMS.txt'), (($sums -join "`n") + "`n"))
} finally { Pop-Location }

# Entry names with forward slashes: Windows PowerShell's Compress-Archive and
# ZipFile.CreateFromDirectory write backslashes, which phones and macOS show
# as part of the file name instead of a folder.
Add-Type -AssemblyName System.IO.Compression
Add-Type -AssemblyName System.IO.Compression.FileSystem
$archive = [IO.Compression.ZipFile]::Open($zip, [IO.Compression.ZipArchiveMode]::Create)
try {
    foreach ($file in Get-ChildItem -LiteralPath $kit -Recurse -File | Sort-Object FullName) {
        $entry = $file.FullName.Substring($kit.Length).TrimStart([char]92).Replace([char]92, [char]47)
        [IO.Compression.ZipFileExtensions]::CreateEntryFromFile(
            $archive, $file.FullName, $entry, [IO.Compression.CompressionLevel]::Optimal) | Out-Null
    }
} finally { $archive.Dispose() }
Write-Host ""
Write-Host "Kit folder: $kit"
Write-Host "Kit zip:    $zip"
Write-Host "Zip SHA-256: $((Get-FileHash -LiteralPath $zip -Algorithm SHA256).Hash.ToLowerInvariant())"
Write-Host "Nothing was installed, flashed, uploaded or published."
