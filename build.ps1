[CmdletBinding()]
param(
    [ValidateSet('all', 'cdi', 'clean')]
    [string]$Target = 'all',
    [string]$DreamSdk = 'C:\DreamSDK'
)

$ErrorActionPreference = 'Stop'
$bash = Join-Path $DreamSdk 'usr\bin\bash.exe'
if (-not (Test-Path -LiteralPath $bash)) {
    throw "DreamSDK bash was not found: $bash"
}

# Pass paths as arguments, never as interpolated shell source.
$script = (Join-Path $PSScriptRoot 'scripts\build-dreamsdk.sh').Replace('\', '/')
& $bash --noprofile --norc $script $Target
if ($LASTEXITCODE -ne 0) {
    throw "DreamSDK build failed (exit code $LASTEXITCODE)."
}

