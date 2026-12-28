#requires -Version 5.1
[CmdletBinding()]
param(
    [ValidateRange(-1,100)][int]$ChargeLimit = -1,
    [switch]$UserOnly,
    [switch]$MachinePart,
    [string]$OwnerSid,
    [string]$Token,
    [string]$Digest
)
$ErrorActionPreference = 'Stop'
if (![Environment]::Is64BitProcess -or $PSVersionTable.PSEdition -ne 'Desktop') {
    throw 'Bitte Install.cmd oder die 64-Bit Windows PowerShell 5.1 verwenden.'
}
if ($ChargeLimit -ne -1 -and $ChargeLimit -ne 0 -and $ChargeLimit -lt 50) {throw 'Ungueltige Ladegrenze.'}
$me = [Security.Principal.WindowsIdentity]::GetCurrent()
$elevated = [Security.Principal.WindowsPrincipal]::new($me).IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)
$title = 'Win Battery Monitor'
$name = 'WinBatteryMonitor'
$binary = 'WinBatteryMonitor.exe'
$program = Join-Path ([Environment]::GetFolderPath('ProgramFiles')) $title
$local = [Environment]::GetFolderPath('LocalApplicationData')
$perUser = Join-Path $local 'Programs\Win Battery Monitor'
$root = Join-Path ([Environment]::GetFolderPath('CommonApplicationData')) $name
$data = Join-Path $root 'data'
$userData = Join-Path $local 'WinBatteryMonitor\data'
$source = Join-Path $PSScriptRoot $binary
if (!(Test-Path -LiteralPath $source -PathType Leaf)) {throw 'Bitte das gesamte ZIP entpacken.'}
$ps = Join-Path ([Environment]::SystemDirectory) 'WindowsPowerShell\v1.0\powershell.exe'
$sc = Join-Path ([Environment]::SystemDirectory) 'sc.exe'
$target = Join-Path $program $binary
$serviceCommand = '"' + $target + '" --service'
function Test-LinkFree([string]$Path) {
    if ((Test-Path -LiteralPath $Path) -and ((Get-Item -LiteralPath $Path -Force).Attributes -band [IO.FileAttributes]::ReparsePoint)) {
        throw "Verknuepfung im Installationspfad abgelehnt: $Path"
    }
}
function Invoke-BatteryProcess([string]$File,[string]$Arguments) {
    $child = Start-Process -FilePath $File -ArgumentList $Arguments -WindowStyle Hidden -PassThru -Wait
    if ($child.ExitCode -ne 0) {throw "$File meldet Fehler $($child.ExitCode)."}
}
function Set-DataDirectory([string]$Path,[string]$UserRights) {
    Test-LinkFree $Path
    $sec = New-Object Security.AccessControl.DirectorySecurity
    $sec.SetAccessRuleProtection($true,$false)
    $admin = [Security.Principal.SecurityIdentifier]::new('S-1-5-32-544')
    $sec.SetOwner($admin)
    foreach ($pair in @(
        @{Sid='S-1-5-18';Rights='FullControl'},
        @{Sid='S-1-5-32-544';Rights='FullControl'},
        @{Sid='S-1-5-19';Rights=$UserRights},
        @{Sid=$OwnerSid;Rights=$UserRights}
    )) {
        $sid = [Security.Principal.SecurityIdentifier]::new($pair.Sid)
        $rule = [Security.AccessControl.FileSystemAccessRule]::new($sid,$pair.Rights,'ContainerInherit,ObjectInherit','None','Allow')
        $sec.AddAccessRule($rule)
    }
    if (Test-Path -LiteralPath $Path) {
        $existing = Get-Acl -LiteralPath $Path
        if ($existing.GetOwner([Security.Principal.SecurityIdentifier]).Value -notin @('S-1-5-32-544','S-1-5-18')) {
            throw "Dieser Ordner hat einen unerwarteten Besitzer: $Path"
        }
        if (!$existing.AreAccessRulesProtected) {throw "Bitte die vorhandenen Ordnerrechte pruefen: $Path"}
        if (!($existing.GetAccessRules($true,$false,[Security.Principal.SecurityIdentifier]) | Where-Object { $_.IdentityReference.Value -eq $OwnerSid })) {
            throw 'Die Installation gehoert zu einem anderen Windows-Konto.'
        }
    } else {
        $null = [IO.Directory]::CreateDirectory($Path,$sec)
    }
}
function Copy-BatteryFiles([string]$Destination,[string]$Expected) {
    Test-LinkFree $Destination
    $null = [IO.Directory]::CreateDirectory($Destination)
    $file = Join-Path $Destination $binary
    Test-LinkFree $file
    if ($file -ne $source) {
        $staged = Join-Path $Destination ([Guid]::NewGuid().ToString('N')+'.new')
        [IO.File]::Copy($source,$staged,$false)
        if ((Get-FileHash -LiteralPath $staged -Algorithm SHA256).Hash -ne $Expected) {
            throw 'Programmdatei wurde waehrend der Installation veraendert.'
        }
        if (Test-Path -LiteralPath $file) {
            if ((Get-Item -LiteralPath $file).VersionInfo.ProductName -ne $title) {throw 'Fremde Datei im Ziel.'}
            $backup = Join-Path $Destination ([Guid]::NewGuid().ToString('N')+'.old')
            [IO.File]::Replace($staged,$file,$backup)
            [IO.File]::Delete($backup)
        } else {
            [IO.File]::Move($staged,$file)
        }
    }
    foreach ($item in @('WebView2-LICENSE.txt','WebView2-NOTICE.txt')) {
        $dest = Join-Path $Destination $item
        Test-LinkFree $dest
        if (Test-Path -LiteralPath (Join-Path $PSScriptRoot $item)) {
            Copy-Item -LiteralPath (Join-Path $PSScriptRoot $item) -Destination $dest -Force
        }
    }
}
function Install-SystemComponent {
    if (!$elevated -or $OwnerSid -notmatch '^S-1-5-21-(\d+-){3}\d+$|^S-1-12-1-(\d+-){3}\d+$' -or
        $Token -notmatch '^[0-9a-f]{32}$' -or $Digest -notmatch '^[0-9A-F]{64}$') {throw 'Installationsparameter ungueltig.'}
    $ready = [Threading.EventWaitHandle]::OpenExisting("Local\WBM.Ready.$Token")
    $init = [Threading.EventWaitHandle]::OpenExisting("Local\WBM.Init.$Token")
    $closed = [Threading.EventWaitHandle]::OpenExisting("Local\WBM.Closed.$Token")
    if (!$closed.WaitOne(30000)) {throw 'Fenster konnten nicht rechtzeitig geschlossen werden.'}
    $svc = Get-Service -Name $name -ErrorAction SilentlyContinue
    if ($svc) {
        $cfg = Get-ItemProperty -LiteralPath "HKLM:\SYSTEM\CurrentControlSet\Services\$name"
        if ($cfg.ImagePath -ne $serviceCommand -or $cfg.ObjectName -ne 'NT AUTHORITY\LocalService') {
            throw 'Ein anderer Dienst verwendet diesen Namen.'
        }
    }
    Set-DataDirectory $root 'ReadAndExecute'
    Set-DataDirectory $data 'Modify'
    if ($svc) {
        Stop-Service -Name $name -ErrorAction Stop
        $svc.WaitForStatus('Stopped',[TimeSpan]::FromSeconds(20))
    }
    Copy-BatteryFiles $program $Digest
    # The desktop process opens SQLite as the installing user, never as administrator.
    $null = $ready.Set()
    if (!$init.WaitOne(90000)) {throw 'Datenbank wurde nicht rechtzeitig initialisiert.'}
    if (!$svc) {
        $line='create WinBatteryMonitor binPath= "\"'+$target+'\" --service" start= auto obj= "NT AUTHORITY\LocalService" DisplayName= "Win Battery Monitor"'
        Invoke-BatteryProcess $sc $line
    } else {
        Invoke-BatteryProcess $sc 'config WinBatteryMonitor start= auto'
    }
    Invoke-BatteryProcess $sc 'description WinBatteryMonitor "Zeichnet Akku, Ladezeiten und Energieeinstellungen lokal auf."'
    Invoke-BatteryProcess $sc 'failure WinBatteryMonitor reset= 86400 actions= restart/60000/restart/300000'
    Start-Service -Name $name
    (Get-Service -Name $name).WaitForStatus('Running',[TimeSpan]::FromSeconds(25))
}
if ($MachinePart) {
    try { Install-SystemComponent; exit 0 }
    catch {
        $err = $_.Exception.Message
        Write-Error -Message $err -ErrorAction Continue
        if ($Token -match '^[0-9a-f]{32}$' -and (Test-Path -LiteralPath $program)) {
            try {
                $errPath = Join-Path $program "setup-$Token.txt"
                $stream = [IO.File]::Open($errPath,'CreateNew','Write','None')
                $writer = [IO.StreamWriter]::new($stream)
                $writer.WriteLine($err)
                $writer.Dispose()
            } catch {}
        }
        exit 1
    }
}
$hash = (Get-FileHash -LiteralPath $source -Algorithm SHA256).Hash
if ((Get-Item -LiteralPath $source).VersionInfo.ProductName -ne $title) {throw 'Falsche Programmdatei.'}
if ($UserOnly -and (Get-Service -Name $name -ErrorAction SilentlyContinue)) {
    throw 'Bereits als Dienst eingerichtet.'
}
function Close-BatteryWindows {
    Invoke-BatteryProcess $source '--close'
    for ($i=0;$i -lt 50;$i++) {
        $current = @(Get-Process -Name $name -ErrorAction SilentlyContinue | Where-Object {
            $_.SessionId -eq (Get-Process -Id $PID).SessionId -and $_.Path -in @($target,(Join-Path $perUser $binary))
        })
        if (!$current.Length) {return}
        Start-Sleep -Milliseconds 200
    }
    throw 'Bitte das Fenster und eine laufende Auswertung beenden.'
}
function Initialize-BatteryData {
    $database = Join-Path $data 'history.sqlite'
    $old = Join-Path $userData 'history.sqlite'
    if (!(Test-Path -LiteralPath $database) -and (Test-Path -LiteralPath $old)) {
        foreach ($suffix in @('-wal','-journal')) {
            $aux = $old+$suffix
            if ((Test-Path -LiteralPath $aux) -and (Get-Item -LiteralPath $aux).Length -gt 0) {
                throw 'Vorhandene Aufzeichnung noch nicht beendet. Bitte das Symbol schliessen.'
            }
        }
        [IO.File]::Copy($old,$database,$false)
        if ((Get-FileHash -LiteralPath $database).Hash -ne (Get-FileHash -LiteralPath $old).Hash) {throw 'Datenbankkopie konnte nicht geprueft werden.'}
    }
    Invoke-BatteryProcess $target "--init $ChargeLimit"
}
function Install-BatteryService {
    $token = [Guid]::NewGuid().ToString('N')
    $security = New-Object Security.AccessControl.EventWaitHandleSecurity
    foreach ($sid in @($me.User,[Security.Principal.SecurityIdentifier]::new('S-1-5-32-544'))) {
        $security.AddAccessRule([Security.AccessControl.EventWaitHandleAccessRule]::new($sid,'FullControl','Allow'))
    }
    $created=$false
    $ready = [Threading.EventWaitHandle]::new($false,'ManualReset',"Local\WBM.Ready.$token",[ref]$created,$security)
    $init = [Threading.EventWaitHandle]::new($false,'ManualReset',"Local\WBM.Init.$token",[ref]$created,$security)
    $closed = [Threading.EventWaitHandle]::new($false,'ManualReset',"Local\WBM.Closed.$token",[ref]$created,$security)
    $line = '-NoLogo -NoProfile -ExecutionPolicy Bypass -File "' + $PSCommandPath + '" -MachinePart -OwnerSid ' + $me.User.Value + ' -Token ' + $token + ' -Digest ' + $hash
    try {
        # A cancelled UAC prompt leaves the existing tray and recording untouched.
        $child = Start-Process -FilePath $ps -ArgumentList $line -Verb RunAs -WindowStyle Hidden -PassThru
        if (Test-Path -LiteralPath $target) {Close-BatteryWindows}
        $null = $closed.Set()
        $prepared = $false
        for($i=0;$i -lt 300;$i++) {
            if ($ready.WaitOne(250)) {$prepared=$true;break}
            if ($child.HasExited) {break}
        }
        if ($prepared) {
            Close-BatteryWindows
            Initialize-BatteryData
            $null=$init.Set()
        }
        if (!$child.WaitForExit(60000)) {throw 'Der Dienststart dauert zu lange.'}
        if ($child.ExitCode -ne 0 -or !$prepared) {
            $errPath = Join-Path $program "setup-$token.txt"
            if (Test-Path -LiteralPath $errPath) {throw (Get-Content -LiteralPath $errPath -Raw)}
            throw 'Windows konnte den Dienst nicht einrichten. Bitte die Berechtigung und das Systemprotokoll pruefen.'
        }
    } finally { $ready.Dispose();$init.Dispose();$closed.Dispose() }
}
if ($UserOnly) {
    Close-BatteryWindows
    Copy-BatteryFiles $perUser $hash
    $target = Join-Path $perUser $binary
    Invoke-BatteryProcess $target "--session-init $ChargeLimit"
    $tray = '--session'
    $open = '--session-show'
} else {
    Install-BatteryService
    $tray = '--tray'
    $open = '--show'
}
$runPath = 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Run'
if (!(Test-Path -LiteralPath $runPath)) {$null = New-Item -Path $runPath}
$null = New-ItemProperty -LiteralPath $runPath -Name $name -PropertyType String -Value ('"'+$target+'" '+$tray) -Force
$shortcut = (New-Object -ComObject WScript.Shell).CreateShortcut((Join-Path ([Environment]::GetFolderPath('Programs')) 'Win Battery Monitor.lnk'))
$shortcut.TargetPath = $target
$shortcut.WorkingDirectory = Split-Path -Parent $target
$shortcut.Arguments = $open
$shortcut.IconLocation = "$target,0"
$shortcut.Save()
$trayProcess = Start-Process -FilePath $target -ArgumentList $tray -WindowStyle Hidden -PassThru
Start-Sleep -Milliseconds 1100
if ($trayProcess.HasExited) {throw 'Das Taskleistensymbol ist nicht gestartet.'}
Write-Output "Win Battery Monitor ist eingerichtet. Startmenue und Taskleistensymbol sind bereit."
