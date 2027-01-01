# Builds Player's Windows Installer package from a staged portable folder.
# Requires WiX Toolset v5 (dotnet tool install --global wix --version 5.0.2).
param(
    [Parameter(Mandatory)][string]$Build,    # CMake build directory with Registration.wxs and player.ico
    [Parameter(Mandatory)][string]$Payload,  # Staged Player folder
    [Parameter(Mandatory)][string]$Output,   # Package to create
    [Parameter(Mandatory)][ValidateSet('ARM64', 'X64')][string]$Arch,
    [string]$Version                         # Defaults to VERSION.txt; rehearsals build older packages
)
$ErrorActionPreference = 'Stop'
$here = Split-Path -Parent $PSScriptRoot
# .NET file APIs resolve relative paths against the process, not PowerShell's location.
$Build, $Payload, $Output = $Build, $Payload, $Output |
    ForEach-Object { $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($_) }
if (!$Version) { $Version = (Get-Content -LiteralPath (Join-Path $here 'VERSION.txt') -Raw).Trim() }
# Windows Installer compares x.y.z only. A preview and its final release share it.
if ($Version -notmatch '^(0|[1-9]\d{0,2})\.(0|[1-9]\d{0,2})\.(0|[1-9]\d{0,4})(-(beta|rc)\.[1-9]\d{0,7})?$' -or
    [int]$Matches[1] -gt 255 -or [int]$Matches[2] -gt 255 -or [int]$Matches[3] -gt 65535) { throw "Unsupported version $Version" }
$product = '{0}.{1}.{2}' -f $Matches[1], $Matches[2], $Matches[3]
if (Test-Path -LiteralPath $Output) { throw 'Output already exists' }
$registration = Join-Path $Build 'Registration.wxs'
$icon = Join-Path $Build 'player.ico'
foreach ($required in @($registration, $icon, (Join-Path $Payload 'player.exe'), (Join-Path $Payload 'player-audio-thumbnail.dll'),
                        (Join-Path $Payload 'player-whisper.exe'), (Join-Path $Payload 'whisper-LICENSE.txt'),
                        (Join-Path $Payload 'player-translate.exe'), (Join-Path $Payload 'translate-LICENSE.txt'),
                        (Join-Path $Payload 'language-LICENSE.txt'), (Join-Path $Payload 'libomp.dll'))) {
    if (!(Test-Path -LiteralPath $required -PathType Leaf)) { throw "Missing $required" }
}
# Helpers built with CPU variants load their CPU code from these folders and can't run without it.
# The baseline variant must be there, so a payload can't pass on a runner that has faster ones.
$variants = Join-Path $Build 'ggml-variants.txt'
if ((Test-Path -LiteralPath $variants) -and (Get-Content -LiteralPath $variants -Raw).Trim() -eq 'ON') {
    foreach ($engine in 'whisper-cpu', 'translate-cpu') {
        if (!(Test-Path -LiteralPath (Join-Path $Payload "$engine\ggml-cpu-x64.dll") -PathType Leaf)) {
            throw "Missing the baseline CPU variant in $engine"
        }
    }
}
& wix build (Join-Path $here 'windows\Player.wxs') $registration -arch $Arch.ToLowerInvariant() `
    -d "Version=$product" -d "Payload=$((Resolve-Path -LiteralPath $Payload).Path)" `
    -d "Marker=$(Join-Path $here 'windows\Player.installed')" -d "Icon=$icon" -o $Output
if ($LASTEXITCODE) { throw "wix build failed with exit code $LASTEXITCODE" }
Remove-Item -LiteralPath ([IO.Path]::ChangeExtension($Output, '.wixpdb')) -ErrorAction SilentlyContinue
if ($env:PLAYER_QT_WINDOWS_CERT_SHA1) {
    if ($env:PLAYER_QT_WINDOWS_CERT_SHA1 -notmatch '^[0-9A-Fa-f]{40}$') { throw 'Invalid signing certificate thumbprint' }
    if (!$env:PLAYER_QT_WINDOWS_TIMESTAMP_URL) { throw 'Provide the timestamp service for Authenticode' }
    & signtool.exe sign /sha1 $env:PLAYER_QT_WINDOWS_CERT_SHA1 /fd SHA256 /tr $env:PLAYER_QT_WINDOWS_TIMESTAMP_URL /td SHA256 /d Player $Output
    if ($LASTEXITCODE) { throw 'Signing failed' }
    & signtool.exe verify /pa $Output
    if ($LASTEXITCODE) { throw 'Signature verification failed' }
}
$sha = [Security.Cryptography.SHA256]::Create()
try {
    $stream = [IO.File]::OpenRead($Output)
    try { $hash = [BitConverter]::ToString($sha.ComputeHash($stream)).Replace('-', '').ToLowerInvariant() }
    finally { $stream.Dispose() }
} finally { $sha.Dispose() }
[IO.File]::WriteAllText("$Output.sha256", "$hash *$(Split-Path -Leaf $Output)`n")
Write-Output "Built $Output ($product)"
