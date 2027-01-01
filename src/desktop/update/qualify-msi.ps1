# Qualifies Player's Windows Installer package on a disposable Windows machine:
# per-user install of an older package, upgrade through the in-app updater's script,
# uninstall, then a per-machine install and uninstall. Needs an elevated session.
param(
    [Parameter(Mandatory)][string]$Build,    # CMake build directory with Registration.wxs
    [Parameter(Mandatory)][string]$Preview,  # Qualified folder with Player\ and Player-local.msi
    [Parameter(Mandatory)][ValidateSet('ARM64', 'X64')][string]$Arch
)
$ErrorActionPreference = 'Stop'
$here = Split-Path -Parent $PSScriptRoot
$next = (Get-Content -LiteralPath (Join-Path $here 'VERSION.txt') -Raw).Trim()
$product = $next -replace '-.*$', ''
$package = (Resolve-Path -LiteralPath (Join-Path $Preview 'Player-local.msi')).Path
$msiexec = Join-Path ([Environment]::SystemDirectory) 'msiexec.exe'
[xml]$fragment = Get-Content -LiteralPath (Join-Path $Build 'Registration.wxs') -Raw
$values = @($fragment.Wix.Fragment.ComponentGroup.Component | ForEach-Object { $_.RegistryValue } | Where-Object { $_ })
$work = Join-Path ([IO.Path]::GetTempPath()) ('player-msi-' + [guid]::NewGuid())
New-Item -ItemType Directory -Path $work | Out-Null

function Assert($Condition, [string]$Message) { if (!$Condition) { throw $Message } }

function Invoke-Installer([string[]]$Arguments, [string]$Name) {
    $log = Join-Path $work "$Name.log"
    $process = Start-Process -FilePath $msiexec -ArgumentList ($Arguments + @('/qn', '/norestart', '/l*v', "`"$log`"")) -Wait -PassThru
    if ($process.ExitCode -ne 0) {
        if (Test-Path -LiteralPath $log) { Get-Content -LiteralPath $log -Tail 80 | Write-Host }
        throw "msiexec $($Arguments -join ' ') failed with exit code $($process.ExitCode)"
    }
}

function Get-PlayerVersion([string]$Folder) {
    $out = Join-Path $work 'version.txt'
    $process = Start-Process -FilePath (Join-Path $Folder 'player.exe') -ArgumentList '--headless', '--version' `
        -RedirectStandardOutput $out -Wait -PassThru -WindowStyle Hidden
    Assert ($process.ExitCode -eq 0) 'player.exe --version failed'
    (Get-Content -LiteralPath $out -Raw).Trim()
}

function Get-Scope([bool]$Machine) {
    if ($Machine) {
        return @{ Root = 'HKLM:'; Folder = Join-Path $env:ProgramFiles 'Player'; Machine = $true
                  Menu = [Environment]::GetFolderPath('CommonPrograms', 'DoNotVerify'); Arguments = @('ALLUSERS=1') }
    }
    @{ Root = 'HKCU:'; Folder = Join-Path ([Environment]::GetFolderPath('LocalApplicationData', 'DoNotVerify')) 'Programs\Player'; Machine = $false
       Menu = [Environment]::GetFolderPath('Programs', 'DoNotVerify'); Arguments = @() }
}

function Get-RegistryData([string]$Key, [string]$Name) {
    $item = Get-Item -LiteralPath $Key -ErrorAction SilentlyContinue
    if (!$item) { return $null }
    $item.GetValue($Name, $null, 'DoNotExpandEnvironmentNames')
}

# Settings > Apps lists Windows Installer's products, including per-user ones that never
# appear under HKCU's Uninstall key. Find them by the package's UpgradeCode, for this user
# and the machine. AssignmentType is 0 for a per-user product and 1 for a per-machine one.
Add-Type -TypeDefinition @"
using System.Runtime.InteropServices;
using System.Text;
public static class PlayerMsi {
    [DllImport("msi.dll", CharSet = CharSet.Unicode)]
    public static extern uint MsiEnumRelatedProductsW(string upgradeCode, uint reserved, uint index, StringBuilder product);
    [DllImport("msi.dll", CharSet = CharSet.Unicode)]
    public static extern uint MsiGetProductInfoW(string product, string property, StringBuilder value, ref uint size);
    public static string Info(string product, string property) {
        uint size = 256;
        var value = new StringBuilder((int)size);
        return MsiGetProductInfoW(product, property, value, ref size) == 0 ? value.ToString() : null;
    }
}
"@
[xml]$wxs = Get-Content -LiteralPath (Join-Path $here 'windows\Player.wxs') -Raw
$upgradeCode = '{' + $wxs.Wix.Package.GetAttribute('UpgradeCode') + '}'
function Get-Entries([bool]$Machine) {
    @(for ($index = 0; ; $index++) {
        $code = New-Object Text.StringBuilder 39
        if ([PlayerMsi]::MsiEnumRelatedProductsW($upgradeCode, 0, $index, $code) -ne 0) { break }
        $product = $code.ToString()
        if ([PlayerMsi]::Info($product, 'AssignmentType') -eq $(if ($Machine) { '1' } else { '0' })) {
            [pscustomobject]@{ Code = $product; Name = [PlayerMsi]::Info($product, 'ProductName')
                               DisplayVersion = [PlayerMsi]::Info($product, 'VersionString') }
        }
    })
}

function Assert-Installed($Scope, [string]$Version) {
    $folder = $Scope.Folder
    foreach ($name in 'player.exe', 'player-whisper.exe', 'whisper-LICENSE.txt', 'player-translate.exe', 'translate-LICENSE.txt', 'language-LICENSE.txt', 'player-audio-thumbnail.dll', 'libomp.dll', 'Player.installed', 'qt.conf', 'ffmpeg.exe') {
        Assert (Test-Path -LiteralPath (Join-Path $folder $name) -PathType Leaf) "Missing $name in $folder"
    }
    foreach ($name in 'player-whisper.exe', 'player-translate.exe') {
        $helper = Join-Path $folder $name
        $printed = New-TemporaryFile
        $probe = Start-Process -FilePath $helper -ArgumentList '--version' -Wait -PassThru -WindowStyle Hidden -RedirectStandardOutput $printed
        $reported = Get-Content -LiteralPath $printed -Raw
        Remove-Item -LiteralPath $printed
        Assert ($probe.ExitCode -eq 0) "The installed $name did not start"
        Assert ("$reported" -cmatch '\(CPU: .*OPENMP') "The installed $name has no OpenMP: $reported"
    }
    Assert ((Get-Content -LiteralPath (Join-Path $folder 'Player.version') -Raw).Trim() -eq $Version) 'Wrong installed version'
    # The package registers exactly what WindowsIntegration::registryValues() lists.
    foreach ($value in $values) {
        $key = $value.GetAttribute('Key'); $name = $value.GetAttribute('Name')
        $expected = $value.GetAttribute('Value').Replace('[INSTALLFOLDER]', $folder + '\')
        $actual = Get-RegistryData "$($Scope.Root)\$key" $name
        Assert ($null -ne $actual -and "$actual" -eq $expected) "Registry $key\$name is '$actual', expected '$expected'"
    }
    $shortcut = Join-Path $Scope.Menu 'Player.lnk'
    Assert (Test-Path -LiteralPath $shortcut -PathType Leaf) "Missing $shortcut"
    $shell = New-Object -ComObject Shell.Application
    $id = $shell.NameSpace($Scope.Menu).ParseName('Player.lnk').ExtendedProperty('System.AppUserModel.ID')
    Assert ($id -eq '406labs.Player') "Shortcut AppUserModelID is '$id'"
    $entries = @(Get-Entries $Scope.Machine)
    Assert ($entries.Count -eq 1 -and $entries[0].Name -eq 'Player') "Expected one Player entry in Settings > Apps, found $($entries.Count)"
    Assert ($entries[0].DisplayVersion -eq ($Version -replace '-.*$', '')) "Apps entry shows $($entries[0].DisplayVersion)"
}

function Assert-Removed($Scope) {
    Assert (!(Test-Path -LiteralPath $Scope.Folder)) "Uninstall left $($Scope.Folder)"
    foreach ($value in $values) {
        $key = $value.GetAttribute('Key'); $name = $value.GetAttribute('Name')
        Assert ($null -eq (Get-RegistryData "$($Scope.Root)\$key" $name)) "Uninstall left $key\$name"
    }
    # Keys only Player created must go. Windows itself may already own .mkv for its media apps.
    foreach ($key in $playerKeys) {
        $path = "$($Scope.Root)\$key"
        if ($preexisting -notcontains $path) { Assert (!(Test-Path -LiteralPath $path)) "Uninstall left $key" }
    }
    Assert (!(Test-Path -LiteralPath (Join-Path $Scope.Menu 'Player.lnk'))) 'Uninstall left the Start menu shortcut'
    Assert (@(Get-Entries $Scope.Machine).Count -eq 0) 'Uninstall left the Settings > Apps entry'
}

$user = Get-Scope $false
$machine = Get-Scope $true
$playerKeys = 'Software\Classes\Applications\player.exe', 'Software\Classes\406labs.Player.Media',
              'Software\Classes\406labs.Player.Audio', 'Software\Classes\406labs.Player.Video', 'Software\Classes\.mkv'
$preexisting = @(foreach ($root in 'HKCU:', 'HKLM:') {
    foreach ($key in $playerKeys) { if (Test-Path -LiteralPath "$root\$key") { "$root\$key" } }
})
try {
    foreach ($scope in $user, $machine) {
        Assert (!(Test-Path -LiteralPath $scope.Folder) -and @(Get-Entries $scope.Machine).Count -eq 0) "Player is already installed in $($scope.Folder)"
    }

    # An older per-user package, as a user would have installed it.
    $old = '0.0.1'
    $oldPayload = Join-Path $work 'old\Player'
    Copy-Item -LiteralPath (Join-Path $Preview 'Player') -Destination $oldPayload -Recurse
    [IO.File]::WriteAllText((Join-Path $oldPayload 'Player.version'), "$old`n")
    $oldPackage = Join-Path $work 'old.msi'
    & (Join-Path $PSScriptRoot 'prepare-msi.ps1') -Build $Build -Payload $oldPayload -Output $oldPackage -Arch $Arch -Version $old
    Invoke-Installer @('/i', "`"$oldPackage`"") 'user-old'
    Assert-Installed $user $old
    Write-Output "Installed $old for this user in $($user.Folder)"

    # The in-app updater's own script: reject a bad download, then install and relaunch.
    $stage = Join-Path $work 'stage'
    New-Item -ItemType Directory -Path $stage | Out-Null
    $download = Join-Path $stage "Player-$next-Windows.msi"
    Copy-Item -LiteralPath $package -Destination $download
    $digest = (Get-Content -LiteralPath "$package.sha256" -Raw).Split(' ')[0]
    $script = Get-Content -LiteralPath (Join-Path $PSScriptRoot 'windows-msi.ps1') -Raw
    $env:PLAYER_LIVE = $user.Folder
    $env:PLAYER_ARCHIVE = $download
    $env:PLAYER_NEXT = $next
    $env:PLAYER_PID = '0'
    $env:PLAYER_RESTART = '0'
    $env:PLAYER_DIGEST = '0' * 64
    # Windows PowerShell turns a native command's stderr into errors; this one is expected.
    $ErrorActionPreference = 'Continue'
    $rejected = & powershell.exe -NoProfile -NonInteractive -Command $script 2>&1
    $ErrorActionPreference = 'Stop'
    Assert ($LASTEXITCODE -ne 0 -and "$rejected" -match 'Checksum mismatch') "Expected a checksum rejection: $rejected"
    $env:PLAYER_DIGEST = $digest
    & powershell.exe -NoProfile -NonInteractive -Command $script
    Assert ($LASTEXITCODE -eq 0) 'The updater rejected the release package'
    # Record the relaunch instead of opening a window.
    $launch = "function Start-Process(`$FilePath, `$WorkingDirectory) { [Console]::WriteLine(`$FilePath) }`n"
    $env:PLAYER_RESTART = '1'
    $launched = & powershell.exe -NoProfile -NonInteractive -Command ($launch + $script)
    Assert ($LASTEXITCODE -eq 0) "The updater failed to install the package: $launched"
    Assert ("$launched".Trim() -eq (Join-Path $user.Folder 'player.exe')) "Unexpected relaunch: $launched"
    Assert (!(Test-Path -LiteralPath $download)) 'The updater kept the installed package'
    Assert-Installed $user $next
    Assert ((Get-PlayerVersion $user.Folder) -eq "PlayerQt $next") 'The upgraded Player reports the wrong version'
    Write-Output "Upgraded this user's Player to $next through the in-app updater script"

    Invoke-Installer @('/x', "`"$package`"") 'user-remove'
    Assert-Removed $user
    Write-Output 'Uninstalled the per-user Player cleanly'

    Invoke-Installer (@('/i', "`"$package`"") + $machine.Arguments) 'machine'
    Assert-Installed $machine $next
    Assert ((Get-PlayerVersion $machine.Folder) -eq "PlayerQt $next") 'The per-machine Player reports the wrong version'
    Assert (!(Test-Path -LiteralPath $user.Folder)) 'A per-machine install wrote to the user folder'
    Write-Output "Installed $next for all users in $($machine.Folder)"
    Invoke-Installer (@('/x', "`"$package`"") + $machine.Arguments) 'machine-remove'
    Assert-Removed $machine
    Write-Output 'Uninstalled the per-machine Player cleanly'
} finally {
    # Leave the machine as it was, even after a failure.
    foreach ($candidate in @($package, (Join-Path $work 'old.msi'))) {
        if (Test-Path -LiteralPath $candidate) {
            Start-Process -FilePath $msiexec -ArgumentList '/x', "`"$candidate`"", '/qn', '/norestart' -Wait | Out-Null
            Start-Process -FilePath $msiexec -ArgumentList '/x', "`"$candidate`"", 'ALLUSERS=1', '/qn', '/norestart' -Wait | Out-Null
        }
    }
    Remove-Item -LiteralPath $work -Recurse -Force -ErrorAction SilentlyContinue
}
