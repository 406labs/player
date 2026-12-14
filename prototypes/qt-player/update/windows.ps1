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
$stage = Join-Path $root 'PlayerQt'
$previous = Join-Path $root 'previous'
function Confirm-Player([string]$Folder, [string]$Version) {
    if ((Get-Item -LiteralPath $Folder).Attributes -band [IO.FileAttributes]::ReparsePoint) { throw 'Unexpected link' }
    if ((Get-Content -LiteralPath (Join-Path $Folder 'PlayerQt.version') -Raw).Trim() -ne $Version) { throw 'Wrong Player version' }
    if (!(Test-Path -LiteralPath (Join-Path $Folder 'player-qt.exe') -PathType Leaf)) { throw 'Missing Player executable' }
}
Confirm-Player $Live $Current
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
    Confirm-Player $stage $Next
    $old = Get-AuthenticodeSignature -LiteralPath (Join-Path $Live 'player-qt.exe')
    if ($old.Status -ne 'NotSigned') {
        $new = Get-AuthenticodeSignature -LiteralPath (Join-Path $stage 'player-qt.exe')
        if ($old.Status -ne 'Valid' -or $new.Status -ne 'Valid' -or
            $old.SignerCertificate.Subject -ne $new.SignerCertificate.Subject) { throw 'Publisher mismatch' }
    }
    exit 0
}
Wait-Process -Id $PlayerPid -ErrorAction SilentlyContinue
Confirm-Player $Live $Current
Confirm-Player $stage $Next
try {
    Move-Item -LiteralPath $Live -Destination $previous
    Move-Item -LiteralPath $stage -Destination $Live
    Start-Process -FilePath (Join-Path $Live 'player-qt.exe') -WorkingDirectory $Live
} catch {
    if (Test-Path -LiteralPath $previous) {
        if (Test-Path -LiteralPath $Live) { Move-Item -LiteralPath $Live -Destination $stage }
        Move-Item -LiteralPath $previous -Destination $Live
    }
    Start-Process -FilePath (Join-Path $Live 'player-qt.exe') -WorkingDirectory $Live
    throw
}
# Keep the previous portable folder, which may also contain user files.
Remove-Item -LiteralPath $Archive
