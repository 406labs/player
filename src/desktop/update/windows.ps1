$ErrorActionPreference = 'Stop'
# A PowerShell 7 parent can leave Windows PowerShell without its inbox
# cmdlets. Use only this interpreter's modules for the installer process.
$env:PSModulePath = [IO.Path]::Combine($PSHOME, 'Modules')
$Live = $env:PLAYER_LIVE
$Archive = $env:PLAYER_ARCHIVE
$Digest = $env:PLAYER_DIGEST
$Current = $env:PLAYER_CURRENT
$Next = $env:PLAYER_NEXT
$PlayerPid = [int]$env:PLAYER_PID
$Restart = $env:PLAYER_RESTART -eq '1'
$root = (Get-Location).Path
$stage = Join-Path $root 'Player'
$previous = Join-Path $root 'previous'
# Packages use Player\player.exe and Player.version. An installed copy may still have the
# preview names, PlayerQt.version and player-qt.exe, until this update replaces it.
function Get-Executable([string]$Folder) {
    foreach ($name in 'player.exe', 'player-qt.exe') {
        $path = Join-Path $Folder $name
        if (Test-Path -LiteralPath $path -PathType Leaf) { return $path }
    }
    throw 'Missing Player executable'
}
function Confirm-Player([string]$Folder, [string]$Version, [bool]$Package) {
    if ((Get-Item -LiteralPath $Folder).Attributes -band [IO.FileAttributes]::ReparsePoint) { throw 'Unexpected link' }
    $marker = Join-Path $Folder 'Player.version'
    if (!$Package -and !(Test-Path -LiteralPath $marker)) { $marker = Join-Path $Folder 'PlayerQt.version' }
    if ((Get-Content -LiteralPath $marker -Raw).Trim() -ne $Version) { throw 'Wrong Player version' }
    $executable = Get-Executable $Folder
    if ($Package -and (Split-Path -Leaf $executable) -ne 'player.exe') { throw 'Missing Player executable' }
}
Confirm-Player $Live $Current $false
if (!$Restart) {
    # Get-FileHash is a script function on Windows PowerShell and may be
    # unavailable even when the other utility cmdlets work.
    $sha = [Security.Cryptography.SHA256]::Create()
    try {
        $stream = [IO.File]::OpenRead($Archive)
        try { $hash = [BitConverter]::ToString($sha.ComputeHash($stream)).Replace('-', '') }
        finally { $stream.Dispose() }
    } finally { $sha.Dispose() }
    if ($hash -ne $Digest) { throw 'Checksum mismatch' }
    Expand-Archive -LiteralPath $Archive -DestinationPath $root
    Confirm-Player $stage $Next $true
    $old = Get-AuthenticodeSignature -LiteralPath (Get-Executable $Live)
    if ($old.Status -ne 'NotSigned') {
        $new = Get-AuthenticodeSignature -LiteralPath (Join-Path $stage 'player.exe')
        if ($old.Status -ne 'Valid' -or $new.Status -ne 'Valid' -or
            $old.SignerCertificate.Subject -ne $new.SignerCertificate.Subject) { throw 'Publisher mismatch' }
    }
    exit 0
}
Wait-Process -Id $PlayerPid -ErrorAction SilentlyContinue
Confirm-Player $Live $Current $false
Confirm-Player $stage $Next $true
try {
    Move-Item -LiteralPath $Live -Destination $previous
    Move-Item -LiteralPath $stage -Destination $Live
    Start-Process -FilePath (Join-Path $Live 'player.exe') -WorkingDirectory $Live
} catch {
    if (Test-Path -LiteralPath $previous) {
        if (Test-Path -LiteralPath $Live) { Move-Item -LiteralPath $Live -Destination $stage }
        Move-Item -LiteralPath $previous -Destination $Live
    }
    Start-Process -FilePath (Get-Executable $Live) -WorkingDirectory $Live
    throw
}
# Keep the previous portable folder, which may also contain user files.
Remove-Item -LiteralPath $Archive
