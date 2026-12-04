# Signed PRIVATE Android release candidate (RC7 and later) from ONE committed source.
# Unlike RC6, the APK is built from `git archive` of the given commit, so no
# uncommitted working-tree edit can enter it. No install/uninstall/data clear.
#
#   .\tools\release\Build-PrivateRc.ps1 -Rc 8 -SourceCommit <sha>
#
# RC n gets versionCode 9999+n (RC6 = 10005) and versionName 1.0.0-rcN, and
# must be signed with the same certificate as the RC n-1 APK it upgrades.
[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)][ValidateRange(7, 99)][int]$Rc,
    [Parameter(Mandatory = $true)][ValidatePattern('^[0-9a-fA-F]{7,40}$')][string]$SourceCommit,
    [string]$KeyStorePath = (Join-Path $HOME 'WDGHUD-Secrets\android-release\wdghud-release.p12'),
    [string]$KeyAlias = 'wdghud-release',
    [string]$SdkPath = '',
    [string]$PriorApk = ''
)
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

$versionCode = 9999 + $Rc
$versionName = "1.0.0-rc$Rc"
$priorRc = $Rc - 1
$priorCode = $versionCode - 1
$label = "RC$Rc"
$releaseId = 'io.github.zomgwaffles.wdghud'
$repo = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
$androidSource = Join-Path $repo 'WDGHUD-Android'
$outDir = Join-Path $androidSource "app\build\outputs\rc$Rc-private"
$outApk = Join-Path $outDir "WDGHUD-RC$Rc-$versionCode-TEST-ONLY.apk"
$tmp = Join-Path $HOME ("wrc$Rc-" + [guid]::NewGuid().ToString('N').Substring(0,8))
$secretBstr = [IntPtr]::Zero
$password = $null
$securePassword = $null

function Assert-Exit([string]$step) {
    if ($LASTEXITCODE -ne 0) { throw "$step failed (exit $LASTEXITCODE)." }
}
function Get-SignerDigest([string]$apk, [string]$signTool) {
    $lines = @(& $signTool verify --verbose --print-certs $apk)
    Assert-Exit "Signature verification: $apk"
    $line = @($lines | Where-Object { $_ -match 'Signer #1 certificate SHA-256 digest:\s*([0-9a-fA-F]{64})' } | Select-Object -First 1)
    if ($line.Count -ne 1) { throw "Signing certificate digest missing: $apk" }
    return [regex]::Match($line[0], 'Signer #1 certificate SHA-256 digest:\s*([0-9a-fA-F]{64})').Groups[1].Value.ToLowerInvariant()
}
function Get-SdkTools([string]$sdk) {
    if (-not $sdk) { return $null }
    $btRoot = Join-Path $sdk 'build-tools'
    if (-not (Test-Path -LiteralPath $btRoot -PathType Container)) { return $null }
    $dirs = @(Get-ChildItem -LiteralPath $btRoot -Directory |
        Where-Object { $_.Name -match '^\d+\.\d+\.\d+$' } |
        Sort-Object { [version]$_.Name } -Descending)
    foreach ($d in $dirs) {
        $align = Join-Path $d.FullName 'zipalign.exe'
        $sign = Join-Path $d.FullName 'apksigner.bat'
        $aapt = Join-Path $d.FullName 'aapt.exe'
        if ((Test-Path $align) -and (Test-Path $sign) -and (Test-Path $aapt)) {
            return @{ sdk = $sdk; version = $d.Name; align = $align; sign = $sign; aapt = $aapt }
        }
    }
    return $null
}

try {
    if (-not (Test-Path -LiteralPath (Join-Path $androidSource 'app\build.gradle.kts') -PathType Leaf)) {
        throw 'Run this script from the WDG-HUD repository.'
    }
    $fullCommit = (& git -C $repo rev-parse --verify "$SourceCommit^{commit}").Trim()
    Assert-Exit 'Source commit lookup'
    if (Test-Path -LiteralPath $outApk) { throw "Refusing to overwrite existing ${label}: $outApk" }

    # Java for Gradle and apksigner: keep an existing JAVA_HOME, else Android Studio's JBR.
    if (-not $env:JAVA_HOME) {
        $jbr = 'C:\Program Files\android-studio\jbr'
        if (Test-Path -LiteralPath (Join-Path $jbr 'bin\java.exe')) { $env:JAVA_HOME = $jbr }
        else { throw 'JAVA_HOME is not set and Android Studio JBR was not found.' }
    }
    Write-Host "Java: $env:JAVA_HOME"

    $key = [IO.Path]::GetFullPath($KeyStorePath)
    if (-not (Test-Path -LiteralPath $key -PathType Leaf)) { throw "Missing signing key: $key" }
    $repoPrefix = $repo.TrimEnd('\','/') + [IO.Path]::DirectorySeparatorChar
    if ($key.StartsWith($repoPrefix, [StringComparison]::OrdinalIgnoreCase)) {
        throw 'Signing key must be stored outside the repository.'
    }
    if ($KeyAlias -notmatch '^[A-Za-z0-9_.-]{1,50}$') { throw 'Invalid signing alias.' }

    # The APK it upgrades must exist before spending time on a build.
    $comparisonApk = $PriorApk
    if (-not $comparisonApk) {
        $comparisonApk = Join-Path $androidSource "app\build\outputs\rc$priorRc-private\WDGHUD-RC$priorRc-$priorCode-TEST-ONLY.apk"
    }
    $prior = [IO.Path]::GetFullPath($comparisonApk)
    if (-not (Test-Path -LiteralPath $prior -PathType Leaf)) {
        throw "Prior signed RC$priorRc APK missing: $prior. Pass -PriorApk for a verified previous release."
    }

    $sdks = @()
    if ($SdkPath) { $sdks += $SdkPath }
    if ($env:ANDROID_HOME) { $sdks += $env:ANDROID_HOME }
    if ($env:ANDROID_SDK_ROOT) { $sdks += $env:ANDROID_SDK_ROOT }
    if ($env:LOCALAPPDATA) { $sdks += (Join-Path $env:LOCALAPPDATA 'Android\Sdk') }
    $bt = $null
    foreach ($sdk in $sdks) { $bt = Get-SdkTools $sdk; if ($bt) { break } }
    if (-not $bt) { throw 'Android build-tools not found (aapt, zipalign, apksigner). Pass -SdkPath.' }

    Write-Host "${label}: exporting committed source $fullCommit (no working-tree edits)."
    Write-Host "Version: $versionCode / $versionName; upgrades RC$priorRc ($priorCode)"
    Write-Host "Android build tools: $($bt.version)"
    New-Item -ItemType Directory -Path $tmp -ErrorAction Stop | Out-Null
    $zip = Join-Path $tmp 'source.zip'
    & git -C $repo archive --format=zip -o $zip $fullCommit WDGHUD-Android
    Assert-Exit 'git archive'
    Expand-Archive -LiteralPath $zip -DestinationPath $tmp
    $stagedAndroid = Join-Path $tmp 'WDGHUD-Android'

    # Identity must be the expected checked-in placeholder before the RC version is applied.
    $stagedGradle = Join-Path $stagedAndroid 'app\build.gradle.kts'
    $gradleText = [IO.File]::ReadAllText($stagedGradle)
    $checks = @(
        'applicationId = "com.example.wdghud"',
        "variant.applicationId.set(`"$releaseId`")",
        'output.versionCode.set(10000)',
        'output.versionName.set("1.0.0")'
    )
    foreach ($c in $checks) { if (-not $gradleText.Contains($c)) { throw "Gradle identity check failed: $c" } }
    foreach ($c in @('output.versionCode.set(10000)', 'output.versionName.set("1.0.0")')) {
        if ($gradleText.Split(@($c),[StringSplitOptions]::None).Count -ne 2) {
            throw "Expected exactly one occurrence of $c"
        }
    }
    # Version is changed ONLY in the temporary copy; the repository stays at 10000.
    $rcText = $gradleText.Replace('output.versionCode.set(10000)', "output.versionCode.set($versionCode)").Replace(
        'output.versionName.set("1.0.0")', "output.versionName.set(`"$versionName`")")
    [IO.File]::WriteAllText($stagedGradle, $rcText)
    $sdkForward = $bt.sdk.Replace('\', '/')
    [IO.File]::WriteAllText((Join-Path $stagedAndroid 'local.properties'), "sdk.dir=$sdkForward`n")

    Push-Location $stagedAndroid
    try {
        & .\gradlew.bat :app:testDebugUnitTest :app:assembleRelease --console=plain | Out-Host
        Assert-Exit "$label Gradle tests and release build"
    } finally { Pop-Location }
    $unsigned = Join-Path $stagedAndroid 'app\build\outputs\apk\release\app-release-unsigned.apk'
    if (-not (Test-Path -LiteralPath $unsigned -PathType Leaf)) { throw "Unsigned $label build not found." }
    $badging = @(& $bt.aapt dump badging $unsigned)
    Assert-Exit 'APK package metadata read'
    $package = @($badging | Where-Object { $_ -match '^package:\s+name=' })
    $pattern = "^package:\s+name='io\.github\.zomgwaffles\.wdghud'\s+versionCode='$versionCode'\s+versionName='$([regex]::Escape($versionName))'"
    if ($package.Count -ne 1 -or $package[0] -notmatch $pattern) {
        throw "$label package identity/version mismatch: $($package -join ' ')"
    }
    if ($badging -match 'application-debuggable') { throw "Refusing to sign debuggable $label." }

    $aligned = Join-Path $tmp "rc$Rc-aligned-unsigned.apk"
    $signed = Join-Path $tmp "rc$Rc-signed.apk"
    & $bt.align -f 4 $unsigned $aligned | Out-Host
    Assert-Exit 'APK zipalign'
    & $bt.align -c -v 4 $aligned | Out-Null
    Assert-Exit 'APK zipalign verification'
    $securePassword = Read-Host 'Existing release keystore password (hidden)' -AsSecureString
    $secretBstr = [Runtime.InteropServices.Marshal]::SecureStringToBSTR($securePassword)
    $password = [Runtime.InteropServices.Marshal]::PtrToStringBSTR($secretBstr)
    $password | & $bt.sign sign --ks $key --ks-key-alias $KeyAlias --ks-pass stdin --out $signed $aligned | Out-Host
    Assert-Exit "$label signing"
    $cert = Get-SignerDigest $signed $bt.sign

    # RC n is an in-place update of the installed RC n-1: the certificate must match.
    $oldCert = Get-SignerDigest $prior $bt.sign
    if ($cert -ne $oldCert) { throw "STOP: $label signing certificate does not match RC$priorRc; no upgrade permitted." }
    Write-Host "RC$priorRc/$label signing certificate comparison: PASS"

    $sha256 = (Get-FileHash -Algorithm SHA256 -LiteralPath $signed).Hash.ToLowerInvariant()
    New-Item -ItemType Directory -Path $outDir -Force | Out-Null
    if (Test-Path -LiteralPath $outApk) { throw "$label output appeared unexpectedly; refusing overwrite." }
    Move-Item -LiteralPath $signed -Destination $outApk -ErrorAction Stop
    [IO.File]::WriteAllText((Join-Path $outDir 'SHA256SUMS.txt'), "$sha256  $(Split-Path -Leaf $outApk)`n")
    $report = @(
        "$label -- PRIVATE TEST ONLY",
        "Source commit: $fullCommit (git archive; no uncommitted edits)",
        "Application ID: $releaseId",
        "versionCode: $versionCode",
        "versionName: $versionName",
        "Signing cert SHA-256: $cert",
        "APK SHA-256: $sha256",
        "Prior certificate comparison: PASS ($prior)",
        'Tests/build/signature: PASS; install/upgrade/data-retention: NOT YET TESTED'
    )
    [IO.File]::WriteAllText((Join-Path $outDir "${label}_TEST_REPORT.txt"), ($report -join "`n") + "`n")
    Write-Host "$label tests, package identity, alignment, signature: PASS"
    Write-Host "Signed APK: $outApk"
    Write-Host "Signer SHA-256: $cert"
    Write-Host "APK SHA-256: $sha256"
    Write-Host 'NO install was performed.'
} finally {
    $password = $null
    $securePassword = $null
    if ($secretBstr -ne [IntPtr]::Zero) {
        [Runtime.InteropServices.Marshal]::ZeroFreeBSTR($secretBstr)
    }
    if (Test-Path -LiteralPath $tmp -PathType Container) {
        Remove-Item -LiteralPath $tmp -Recurse -Force -ErrorAction SilentlyContinue
    }
}
