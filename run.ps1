param(
    [string]$EmulatorPath = 'C:\flycast\flycast.exe',
    [switch]$NoBuild
)
$ErrorActionPreference = 'Stop'
if (-not (Test-Path -LiteralPath $EmulatorPath)) {
    throw "Flycast was not found: $EmulatorPath. Pass -EmulatorPath with its location."
}
if (-not $NoBuild) { & (Join-Path $PSScriptRoot 'build.ps1') -Target cdi }
$cdi = Join-Path $PSScriptRoot 'build\dc_splash.cdi'
if (-not (Test-Path -LiteralPath $cdi)) { throw 'Run build.ps1 -Target cdi first.' }
& $EmulatorPath $cdi
