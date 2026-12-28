#requires -Version 5.1
param([switch]$MachinePart)
$ErrorActionPreference = 'Stop'
if (![Environment]::Is64BitProcess) {throw 'Bitte 64-Bit Windows PowerShell verwenden.'}
$title = 'Win Battery Monitor'
$name = 'WinBatteryMonitor'
$exe = 'WinBatteryMonitor.exe'
$systemDir = Join-Path ([Environment]::GetFolderPath('ProgramFiles')) $title
$userDir = Join-Path ([Environment]::GetFolderPath('LocalApplicationData')) 'Programs\Win Battery Monitor'
$systemExe = Join-Path $systemDir $exe
$userExe = Join-Path $userDir $exe
$service = Get-Service -Name $name -ErrorAction SilentlyContinue
function Remove-BatteryProgram([string]$Folder) {
    if ($Folder -notin @($systemDir,$userDir)) {throw 'Unerwarteter Installationsort.'}
    if (!(Test-Path -LiteralPath $Folder)) {return}
    if ((Get-Item -LiteralPath $Folder).Attributes -band [IO.FileAttributes]::ReparsePoint) {throw 'Verknuepfter Installationsort.'}
    $installed = Join-Path $Folder $exe
    if ((Test-Path -LiteralPath $installed) -and (Get-Item -LiteralPath $installed).VersionInfo.ProductName -ne $title) {throw 'Fremde Datei im Ziel.'}
    foreach ($item in @($exe,'WebView2-LICENSE.txt','WebView2-NOTICE.txt')) {
        $path = Join-Path $Folder $item
        if (Test-Path -LiteralPath $path -PathType Leaf) {Remove-Item -LiteralPath $path -Force}
    }
    if (!(Get-ChildItem -LiteralPath $Folder -Force | Select-Object -First 1)) {[IO.Directory]::Delete($Folder,$false)}
}
if ($MachinePart) {
    if ($service) {
        $cfg = Get-ItemProperty -LiteralPath "HKLM:\SYSTEM\CurrentControlSet\Services\$name"
        if ($cfg.ImagePath -ne ('"'+$systemExe+'" --service') -or $cfg.ObjectName -ne 'NT AUTHORITY\LocalService') {
            throw 'Dieser Dienst gehoert nicht zu Win Battery Monitor.'
        }
        Stop-Service -Name $name
        $service.WaitForStatus('Stopped',[TimeSpan]::FromSeconds(25))
        $service.Dispose()
        $sc = Join-Path ([Environment]::SystemDirectory) 'sc.exe'
        $child = Start-Process -FilePath $sc -ArgumentList 'delete WinBatteryMonitor' -WindowStyle Hidden -PassThru -Wait
        if ($child.ExitCode) {throw 'Der Dienst konnte nicht entfernt werden.'}
    }
    Remove-BatteryProgram $systemDir
    exit 0
}
$source = Join-Path $PSScriptRoot $exe
if (!(Test-Path -LiteralPath $source)) {throw 'Uninstall.cmd aus dem vollstaendig entpackten Paket starten.'}
Start-Process -FilePath $source -ArgumentList '--close' -WindowStyle Hidden -Wait
Start-Sleep -Seconds 1
if ($service -or (Test-Path -LiteralPath $systemExe)) {
    $ps = Join-Path ([Environment]::SystemDirectory) 'WindowsPowerShell\v1.0\powershell.exe'
    $arg = '-NoLogo -NoProfile -ExecutionPolicy Bypass -File "' + $PSCommandPath + '" -MachinePart'
    $child = Start-Process -FilePath $ps -ArgumentList $arg -Verb RunAs -WindowStyle Hidden -PassThru -Wait
    if ($child.ExitCode -ne 0) {throw 'Deinstallation nicht abgeschlossen.'}
}
$runPath = 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Run'
$registered = (Get-ItemProperty -LiteralPath $runPath -Name $name -ErrorAction SilentlyContinue).WinBatteryMonitor
if ($registered -in @(('"'+$systemExe+'" --tray'),('"'+$userExe+'" --session'))) {
    Remove-ItemProperty -LiteralPath $runPath -Name $name
}
$link = Join-Path ([Environment]::GetFolderPath('Programs')) 'Win Battery Monitor.lnk'
if (Test-Path -LiteralPath $link) {
    $shortcut = (New-Object -ComObject WScript.Shell).CreateShortcut($link)
    if ($shortcut.TargetPath -in @($systemExe,$userExe)) {Remove-Item -LiteralPath $link -Force}
}
Remove-BatteryProgram $userDir
Write-Output 'Win Battery Monitor wurde entfernt. Die SQLite-Daten bleiben erhalten.'
