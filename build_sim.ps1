<#
Builds weapon_tech_sim.dll (Apex's preview simulator for weapon-tech's IW8 recoil, docs\APEX_SIM.md) and its test
program with MSVC (x64), found the way build.ps1 finds it (vswhere, then vcvars64.bat), and runs the tests:
    cl /nologo /O2 /MT /EHsc /std:c++17 /LD src\sim\apex_sim.cpp /Fe:weapon_tech_sim.dll /link kernel32.lib

  .\build_sim.ps1                       -> build\sim\weapon_tech_sim.dll, weapon_tech_sim_test.exe, tests, timeline CSVs
  .\build_sim.ps1 -Src J:\x\weapon-tech\src   the maths headers (bo3_wop.h, bo3_iw8kick.h, wt_cfgv2.h, wt_version.h)
                                        from another checkout, e.g. one with header edits not committed yet
  .\build_sim.ps1 -NoTest               build only
  .\build_sim.ps1 -Out C:\x             output folder
Set VCVARS to the full path of a vcvars64.bat to skip the search. Nothing here touches weapon_tech.dll or the game.
#>
param([string]$Out = (Join-Path $PSScriptRoot 'build\sim'), [string]$Src = (Join-Path $PSScriptRoot 'src'), [switch]$NoTest)
$ErrorActionPreference = 'Stop'

function Find-VcVars {
    if ($env:VCVARS -and (Test-Path $env:VCVARS)) { return $env:VCVARS }
    $installer = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer'
    $vswhere = Join-Path $installer 'vswhere.exe'
    if (Test-Path $vswhere) {
        $root = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
        if ($root) {
            $p = Join-Path $root 'VC\Auxiliary\Build\vcvars64.bat'
            if (Test-Path $p) { return $p }
        }
    }
    foreach ($pf in @($env:ProgramFiles, ${env:ProgramFiles(x86)})) {
        $hit = Get-ChildItem (Join-Path $pf 'Microsoft Visual Studio') -Filter vcvars64.bat -Recurse -ErrorAction SilentlyContinue | Select-Object -First 1
        if ($hit) { return $hit.FullName }
    }
    throw 'vcvars64.bat not found: install Visual Studio with the "Desktop development with C++" workload, or set VCVARS.'
}

$vcvars = Find-VcVars
# vcvars64.bat calls vswhere, which lives in the Installer folder
$env:PATH += ';' + (Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer')
Write-Host "vcvars: $vcvars"
$Src = (Resolve-Path $Src).Path
foreach ($h in 'bo3_wop.h', 'bo3_iw8kick.h', 'wt_cfgv2.h', 'wt_version.h') {
    if (-not (Test-Path (Join-Path $Src $h))) { throw "$h not found in $Src" }
}
Write-Host "headers: $Src"
New-Item -ItemType Directory -Force $Out | Out-Null
$Out = (Resolve-Path $Out).Path
$obj = Join-Path $Out 'obj'
New-Item -ItemType Directory -Force $obj | Out-Null
$sim = Join-Path $PSScriptRoot 'src\sim'
$inc = Join-Path $PSScriptRoot 'include'
$objFwd = $obj.Replace([string][char]92, '/') + '/'  # cl wants a trailing slash; a backslash would escape the closing quote
$flags = "/nologo /O2 /MT /EHsc /std:c++17 /W3 /I`"$Src`" /I`"$inc`""

$cmd = "`"$vcvars`" >nul && cd /d `"$sim`" && " +
       "cl $flags /LD apex_sim.cpp /Fo`"$objFwd`" /Fe:`"$Out\weapon_tech_sim.dll`" /link kernel32.lib && " +
       "cl $flags sim_test.cpp /Fo`"$objFwd`" /Fe:`"$Out\weapon_tech_sim_test.exe`" /link kernel32.lib && " +
       "dumpbin /nologo /dependents `"$Out\weapon_tech_sim.dll`" > `"$obj\deps.txt`" && " +
       "dumpbin /nologo /exports `"$Out\weapon_tech_sim.dll`" > `"$obj\exports.txt`""
cmd.exe /c $cmd
if ($LASTEXITCODE -ne 0) { throw "build failed ($LASTEXITCODE)" }
Remove-Item (Join-Path $Out 'weapon_tech_sim.lib'), (Join-Path $Out 'weapon_tech_sim.exp') -ErrorAction SilentlyContinue

# /MT: the DLL may need nothing but system DLLs (no VC++ redistributable, nothing of BO3).
$deps = Get-Content (Join-Path $obj 'deps.txt') | Where-Object { $_ -match '^\s+\S+\.dll\s*$' } | ForEach-Object { $_.Trim() }
Write-Host "imports: $($deps -join ', ')"
$bad = $deps | Where-Object { $_ -notmatch '^(KERNEL32|USER32|ADVAPI32)\.dll$' }
if ($bad) { throw "weapon_tech_sim.dll imports $($bad -join ', '): it must load without the CRT redistributable" }
$exports = Get-Content (Join-Path $obj 'exports.txt') | Where-Object { $_ -match '\s(apex_sim_\w+|weapon_tech_sim_\w+)\s*$' } | ForEach-Object { $Matches[1] }
Write-Host "exports: $($exports -join ', ')"
Write-Host "built $Out\weapon_tech_sim.dll and $Out\weapon_tech_sim_test.exe"

if (-not $NoTest) {
    & (Join-Path $Out 'weapon_tech_sim_test.exe') (Join-Path $Out 'weapon_tech_sim.dll') --out $Out
    if ($LASTEXITCODE -ne 0) { throw "tests failed ($LASTEXITCODE)" }
}
