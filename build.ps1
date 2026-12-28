param([switch]$Tests,[switch]$Package)
$ErrorActionPreference = 'Stop'
Set-Location -LiteralPath $PSScriptRoot
$ver = '1.0.4258.31'
$sha = '56F7F4B8BF9AEE4B8EFEFBBDD4F67D5F74EBD1B100ED0806DA71BF76AF481AA9'
$null = New-Item -ItemType Directory -Force -Path .deps,build
$zip = Join-Path $PWD '.deps\webview2.zip'
if (!(Test-Path -LiteralPath $zip)) {
    $sdkUrl = "https://api.nuget.org/v3-flatcontainer/microsoft.web.webview2/$ver/microsoft.web.webview2.$ver.nupkg"
    Invoke-WebRequest -UseBasicParsing -Uri $sdkUrl -OutFile $zip
}
if ((Get-FileHash -LiteralPath $zip -Algorithm SHA256).Hash -ne $sha) {
    throw 'WebView2 SDK digest does not match the pinned package.'
}
if (!(Test-Path .deps\webview2\build\native\include\WebView2.h)) {
    Expand-Archive -LiteralPath $zip -DestinationPath .deps\webview2 -Force
}
& .\tools\icon.ps1
$read = {param($Path) [IO.File]::ReadAllText((Join-Path $PWD $Path),[Text.Encoding]::UTF8)}
$html = (& $read 'ui\index.html').Replace('/*STYLE*/',(& $read 'ui\style.css')).Replace('/*ART*/',(& $read 'ui\landscape.js')).Replace('/*RUNTIME*/',(& $read 'ui\runtime.js')).Replace('/*APP*/',(& $read 'ui\app.js'))
[IO.File]::WriteAllText((Join-Path $PWD 'build\ui.html'),$html,[Text.UTF8Encoding]::new($false))
& .\tools\compile.cmd
if ($LASTEXITCODE) {throw "Compilation failed ($LASTEXITCODE)"}
if ($Tests -or $Package) {
    $check = Start-Process -FilePath "$PWD\build\WinBatteryMonitor.exe" -WindowStyle Hidden -ArgumentList '--test' -PassThru -Wait -RedirectStandardOutput "$PWD\build\tests.txt"
    Get-Content -LiteralPath .\build\tests.txt -Encoding UTF8
    if ($check.ExitCode) {throw 'Native checks failed.'}
}
if ($Package) {
    $dir = 'dist\Win-Battery-Monitor-1.1.0-x64'
    $null = New-Item -ItemType Directory -Path $dir -Force
    Copy-Item -Path build\WinBatteryMonitor.exe,setup\Install.ps1,setup\Uninstall.ps1,setup\Install.cmd,setup\Uninstall.cmd,README.md -Destination $dir
    Copy-Item .deps\webview2\LICENSE.txt "$dir\WebView2-LICENSE.txt"
    Copy-Item .deps\webview2\NOTICE.txt "$dir\WebView2-NOTICE.txt"
    $files = Get-ChildItem -LiteralPath $dir -Force
    if ($files.Count -ne 8) {throw 'Unexpected distribution content.'}
    Compress-Archive -LiteralPath $dir -DestinationPath "$dir.zip" -Force
    Get-FileHash -LiteralPath "$dir.zip" -Algorithm SHA256
}
