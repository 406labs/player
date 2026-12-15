$ErrorActionPreference = 'Stop'
# Updates a per-user copy installed from Player's Windows Installer package by installing
# the next package. Player passes every value through the environment, never as code.
# A PowerShell 7 parent can leave Windows PowerShell without its inbox
# cmdlets. Use only this interpreter's modules for the installer process.
$env:PSModulePath = [IO.Path]::Combine($PSHOME, 'Modules')
$Live = $env:PLAYER_LIVE
$Package = $env:PLAYER_ARCHIVE
$Digest = $env:PLAYER_DIGEST
$Next = $env:PLAYER_NEXT
$PlayerPid = [int]$env:PLAYER_PID
$Restart = $env:PLAYER_RESTART -eq '1'
$executable = Join-Path $Live 'player-qt.exe'
if (!(Test-Path -LiteralPath (Join-Path $Live 'PlayerQt.installed') -PathType Leaf)) { throw 'Not an installed Player' }
if (!(Test-Path -LiteralPath $executable -PathType Leaf)) { throw 'Missing Player executable' }
if (!$Restart) {
    # Get-FileHash is a script function on Windows PowerShell and may be
    # unavailable even when the other utility cmdlets work.
    $sha = [Security.Cryptography.SHA256]::Create()
    try {
        $stream = [IO.File]::OpenRead($Package)
        try { $hash = [BitConverter]::ToString($sha.ComputeHash($stream)).Replace('-', '') }
        finally { $stream.Dispose() }
    } finally { $sha.Dispose() }
    if ($hash -ne $Digest) { throw 'Checksum mismatch' }
    $old = Get-AuthenticodeSignature -LiteralPath $executable
    if ($old.Status -ne 'NotSigned') {
        $new = Get-AuthenticodeSignature -LiteralPath $Package
        if ($old.Status -ne 'Valid' -or $new.Status -ne 'Valid' -or
            $old.SignerCertificate.Subject -ne $new.SignerCertificate.Subject) { throw 'Publisher mismatch' }
    }
    exit 0
}
Wait-Process -Id $PlayerPid -ErrorAction SilentlyContinue
# Install in the copy's own per-user context. Windows Installer rolls back a failed upgrade,
# so the previous Player is still in place to reopen.
$log = Join-Path (Split-Path -LiteralPath $Package) 'install.log'
$start = New-Object Diagnostics.ProcessStartInfo
$start.FileName = Join-Path ([Environment]::SystemDirectory) 'msiexec.exe'
# Player passes this script as one -Command argument, which can drop double quotes.
# Keep the script free of them, as windows.ps1 does.
$quote = [string][char]34
$start.Arguments = '/i ' + $quote + $Package + $quote + ' /qn /norestart /l*v ' + $quote + $log + $quote
$start.UseShellExecute = $false
$installer = [Diagnostics.Process]::Start($start)
$installer.WaitForExit()
$code = $installer.ExitCode
$installed = (Get-Content -LiteralPath (Join-Path $Live 'PlayerQt.version') -Raw).Trim()
Start-Process -FilePath $executable -WorkingDirectory $Live
if ($code -ne 0 -and $code -ne 3010) { throw ('Windows Installer failed with exit code ' + $code) }
if ($installed -ne $Next) { throw 'Wrong Player version' }
Remove-Item -LiteralPath $Package
