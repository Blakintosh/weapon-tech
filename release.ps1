<#
Builds and checks a weapon-tech release as gscode-installer's docs/release-contract.md describes.

  .\release.ps1                     build, check, pack dist\weapon-tech-X.Y.Z-win-x64.zip, build the setup; dry run
  .\release.ps1 -NoBuild            use the existing build\ binaries (they must be fresh)
  .\release.ps1 -NoSetup            skip dist\weapon-tech-setup.exe
  .\release.ps1 -Publish            also tag vX.Y.Z and upload both assets with gh (never without this switch)
  -SetupScript <path>               gscode-installer's scripts\build-setup.ps1 (default: ..\gscode-installer\...)
  -NotesFile <path>                 release body for -Publish (Markdown)

The version is WT_VERSION_STRING in src\wt_version.h. The installer parses <release>-X.Y.Z-win-x64.zip and the
contract tags vX.Y.Z (full releases only), so a pre-release suffix such as -alpha is left out of the asset and tag.
Steps: build (build.bat, build_sim.ps1 with its tests), gen_apex_manifest.py --check, a scan of every shipped file for
PDB references and local paths, tools\pack_bo3mt.py (pack + verify every file against the packed weapon-tech.json),
then the setup. Nothing here commits, tags or uploads unless -Publish is given.
#>
param(
    [switch]$NoBuild,
    [switch]$NoSetup,
    [switch]$Publish,
    [switch]$DryRun,  # the default; accepted so scripts can say it explicitly
    [string]$SetupScript = (Join-Path $PSScriptRoot '..\gscode-installer\scripts\build-setup.ps1'),
    [string]$NotesFile
)
$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot
$ReleaseRepo = 'Blakintosh/weapon-tech'
if ($Publish -and $DryRun) { throw '-Publish and -DryRun contradict each other' }

# --- version ---------------------------------------------------------------------------------------------------
$hdr = Get-Content (Join-Path $root 'src\wt_version.h') -Raw
if ($hdr -notmatch '#define\s+WT_VERSION_STRING\s+"([^"]+)"') { throw 'WT_VERSION_STRING not found in src\wt_version.h' }
$versionString = $Matches[1]
if ($versionString -notmatch '^(\d+)\.(\d+)\.(\d+)(-[0-9A-Za-z.-]+)?$') { throw "WT_VERSION_STRING '$versionString' isn't X.Y.Z[-suffix]" }
$version = "$($Matches[1]).$($Matches[2]).$($Matches[3])"
foreach ($part in @(@('MAJOR', $Matches[1]), @('MINOR', $Matches[2]), @('PATCH', $Matches[3]))) {
    if ($hdr -notmatch "#define\s+WT_VERSION_$($part[0])\s+(\d+)" -or $Matches[1] -ne $part[1]) {
        throw "WT_VERSION_$($part[0]) disagrees with WT_VERSION_STRING '$versionString'"
    }
}
if ($versionString -ne $version) {
    Write-Warning "WT_VERSION_STRING is '$versionString': the release is v$version (the contract's X.Y.Z, full release)"
}
Write-Host "weapon-tech $version$(if ($Publish) { ' (PUBLISH)' } else { ' (dry run)' })"

# --- build -----------------------------------------------------------------------------------------------------
if (-not $NoBuild) {
    & cmd.exe /c "`"$root\build.bat`""
    if ($LASTEXITCODE -ne 0) { throw "build failed ($LASTEXITCODE)" }
    & (Join-Path $root 'build_sim.ps1')  # throws when a test fails: a simulator that disagrees with the headers isn't shipped
}
$binaries = @('build\weapon_tech.dll', 'build\sim\weapon_tech_sim.dll', 'build\wt_cfgdump.exe') | ForEach-Object { Join-Path $root $_ }
foreach ($b in $binaries) { if (-not (Test-Path $b)) { throw "$b not found (run without -NoBuild)" } }
if ($NoBuild) {
    # Stale binaries would ship the wrong key table: every one must be newer than every source it is built from.
    $newestSrc = Get-ChildItem (Join-Path $root 'src'), (Join-Path $root 'include') -Recurse -File -Include *.h, *.hpp, *.cpp, *.rc |
        Sort-Object LastWriteTimeUtc | Select-Object -Last 1
    foreach ($b in $binaries) {
        if ((Get-Item $b).LastWriteTimeUtc -lt $newestSrc.LastWriteTimeUtc) {
            throw "$b is older than $($newestSrc.FullName.Substring($root.Length + 1)): rebuild (drop -NoBuild)"
        }
    }
}

# --- manifest check --------------------------------------------------------------------------------------------
$python = Get-Command python, py -ErrorAction SilentlyContinue | Select-Object -First 1
if (-not $python) { throw 'Python 3 not found (tools\gen_apex_manifest.py, tools\pack_bo3mt.py)' }
& $python.Source (Join-Path $root 'tools\gen_apex_manifest.py') --check
if ($LASTEXITCODE -ne 0) { throw 'kit\apex\extension.json is stale or disagrees with the key table: run python tools\gen_apex_manifest.py' }

# --- hygiene: no PDB reference, no local path ------------------------------------------------------------------
# 'RSDS' is the CodeView record a linked PDB leaves in the debug directory; build.ps1 links without /DEBUG, so there
# is none. Paths are searched path-shaped (drive + folder) in ANSI and UTF-16, as scripts\build-setup.ps1 does.
function Test-Leaks([string]$file, [bool]$binary) {
    $bytes = [IO.File]::ReadAllBytes($file)
    $views = @([Text.Encoding]::Latin1.GetString($bytes), [Text.Encoding]::Unicode.GetString($bytes, 0, $bytes.Length -band -2))
    if ($bytes.Length -gt 1) { $views += [Text.Encoding]::Unicode.GetString($bytes, 1, ($bytes.Length - 1) -band -2) }
    $words = @(':\Users\', ':\Github\', ':\SteamLibrary\', ':\Bo3Tools\', ':\packprep\', "\$env:USERNAME\")
    if ($binary) { $words += @('.pdb', 'RSDS') }
    $words | Where-Object { $w = $_; $views | Where-Object { $_.IndexOf($w, [StringComparison]::OrdinalIgnoreCase) -ge 0 } }
}
$kitFiles = @(Get-ChildItem (Join-Path $root 'kit\share') -Recurse -File | ForEach-Object FullName)
$scan = @($binaries) + @((Join-Path $root 'kit\weapon_tech.cfg'), (Join-Path $root 'kit\apex\extension.json')) + $kitFiles
$leaks = foreach ($f in $scan) {
    $bad = Test-Leaks $f ($f -match '\.(dll|exe)$')
    if ($bad) { "$($f.Substring($root.Length + 1)): $($bad -join ', ')" }
}
if ($leaks) { throw "shipped files name a PDB or a local path:`n  $($leaks -join "`n  ")" }
Write-Host "hygiene: $($scan.Count) shipped files, no PDB reference or local path"

# --- pack + verify ---------------------------------------------------------------------------------------------
$dist = Join-Path $root 'dist'
$bundle = Join-Path $dist "weapon-tech-$version-win-x64.zip"
& $python.Source (Join-Path $root 'tools\pack_bo3mt.py') $version
if ($LASTEXITCODE -ne 0) { throw 'packing failed' }
if (-not (Test-Path $bundle)) { throw "$bundle wasn't written" }
if (Get-ChildItem $dist -Filter '*.pdb') { throw "a .pdb sits in dist\ beside the release" }
$digest = (Get-FileHash $bundle -Algorithm SHA256).Hash.ToLowerInvariant()
Write-Host "bundle: $bundle"
Write-Host "        sha256:$digest ($((Get-Item $bundle).Length) bytes)"

# --- setup -----------------------------------------------------------------------------------------------------
$setup = Join-Path $dist 'weapon-tech-setup.exe'
if (-not $NoSetup) {
    if (-not (Test-Path $SetupScript)) { throw "$SetupScript not found (pass -SetupScript, or -NoSetup)" }
    if (Test-Path $setup) { Remove-Item $setup -Force }
    $built = & $SetupScript -Bundle $bundle -OutDir $dist  # it throws on failure, and checks the setup's own hygiene
    if (-not (Test-Path $setup)) { throw "build-setup.ps1 didn't write $setup (it returned: $built)" }
    Write-Host "setup:  $setup"
}

# --- publish ---------------------------------------------------------------------------------------------------
if (-not $Publish) {
    Write-Host "dry run: nothing tagged or uploaded (-Publish creates v$version on $ReleaseRepo)"
    return
}
if (-not (Test-Path $setup)) { throw "-Publish needs both assets: build $setup (drop -NoSetup)" }
if (-not (Get-Command gh -ErrorAction SilentlyContinue)) { throw 'gh not found' }
$notes = if ($NotesFile) { @('--notes-file', $NotesFile) } else { @('--notes', "weapon-tech $version") }
& gh release create "v$version" $bundle $setup --repo $ReleaseRepo --title "weapon-tech $version" @notes
if ($LASTEXITCODE -ne 0) { throw "gh release create failed ($LASTEXITCODE)" }
Write-Host "published v$version to $ReleaseRepo"
