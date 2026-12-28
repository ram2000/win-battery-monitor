@echo off
setlocal
set "FINDER=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
for /f "usebackq tokens=*" %%I in (`"%FINDER%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSROOT=%%I"
if not defined VSROOT exit /b 2
call "%VSROOT%\VC\Auxiliary\Build\vcvars64.bat" >nul
if errorlevel 1 exit /b 3
set "SDK=.deps\webview2\build\native"
rc /nologo /fo build\app.res src\app.rc
if errorlevel 1 exit /b 4
cl /nologo /utf-8 /std:c++20 /EHsc /O2 /MT /W4 /permissive- /guard:cf /Zc:__cplusplus /DUNICODE /D_UNICODE /D_WIN32_WINNT=0x0A00 /DNTDDI_VERSION=0x0A00000C /I"%SDK%\include" /Fo:build\ /Fe:build\WinBatteryMonitor.exe /MP3 src\*.cpp build\app.res /link /SUBSYSTEM:WINDOWS /DYNAMICBASE /NXCOMPAT /CETCOMPAT /GUARD:CF /OPT:REF /OPT:ICF /INCREMENTAL:NO /MANIFEST:EMBED /MANIFESTINPUT:src\app.manifest "%SDK%\x64\WebView2LoaderStatic.lib" winsqlite3.lib xmllite.lib Setupapi.lib PowrProf.lib wevtapi.lib Advapi32.lib Shell32.lib User32.lib Comdlg32.lib Gdi32.lib Ole32.lib OleAut32.lib uuid.lib shlwapi.lib version.lib userenv.lib dwmapi.lib
exit /b %errorlevel%
