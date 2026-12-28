# Entwickeln und prüfen

## Voraussetzungen

- Windows 11 x64, Windows PowerShell 5.1 und Visual Studio 2022 oder dessen Build Tools mit der C++-Desktop-Workload.
- Windows SDK mit WinSQLite, Power Management, SetupAPI und Windows Event Log. Die Entwicklung verwendet SDK 10.0.26100.
- Microsoft Edge WebView2 Evergreen Runtime für das Fenster. Der Dienst und das Taskleistensymbol initialisieren WebView2 nicht.
- Beim ersten Build benötigt das Skript Zugriff auf NuGet für das feste SDK-Paket `Microsoft.Web.WebView2`. Version und SHA-256 stehen in `build.ps1`. Das Paket liegt danach im ignorierten Verzeichnis `.deps`.

## Build

Im Stammverzeichnis des Repositorys ausführen.

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\build.ps1 -Tests -Package
```

Der Build erzeugt die verschiedenen Symbolgrößen, bettet HTML, CSS und JavaScript als Ressource ein und kompiliert den nativen x64-Code mit statischer C++-Laufzeit und WebView2-Loader. SQLite kommt von Windows. Das Ergebnis liegt unter `build\WinBatteryMonitor.exe`, das ZIP mit Einrichtungsskripten und Hinweisen unter `dist`.

Die nativen Tests arbeiten ausschließlich mit synthetischen Messungen in einem eigenen, neu angelegten Testordner. Sie benötigen weder einen installierten Dienst noch eine Änderung der Energieeinstellungen.

Für die optionale Prüfung der Darstellung muss Node.js das Modul Playwright finden können. Ein installiertes Edge lässt sich über die Umgebungsvariable `WBM_EDGE` angeben. Ohne diese Variable verwendet Playwright seine Chromium-Installation.

```powershell
$env:WBM_EDGE = "${env:ProgramFiles(x86)}\Microsoft\Edge\Application\msedge.exe"
node tests/ui.cjs
```

Der Test setzt ein künstliches Datenmodell ausschließlich im Testbrowser vor dem Seitenaufbau ein. Er prüft die Navigation, den Zeitregler, Messpausen, eine lückenhafte Historie, die Programmanalyse und den Exportdialog. Screenshots werden in `build` erzeugt. Die ausgelieferte Oberfläche enthält keine Testdaten.

## Lokale Prüfung

Für die folgenden Befehle reicht eine normale Windows PowerShell. Ein Pipeline-Ziel lässt die Shell auf die grafische EXE warten.

```powershell
$monitor = Join-Path $env:ProgramFiles 'Win Battery Monitor\WinBatteryMonitor.exe'
Get-Service WinBatteryMonitor
& $monitor --status | Out-String
& $monitor --tray-status | Out-String
& $monitor --selftest-ui | Out-String
```

Im Benutzermodus liegen die Dateien unter `%LocalAppData%\Programs\Win Battery Monitor`. Verwende dort `--session-status` und `--session-selftest-ui`. Der Status enthält lokale Messwerte. Vor der Weitergabe persönliche Profilnamen entfernen.

## Aufbau

| Teil | Aufgabe |
| --- | --- |
| `src/power.cpp` | Batterie-Treiber, Windows-Fallback, Energieplan und selektiver Import älterer Netzwechsel |
| `src/service.cpp` | Ereignisse, adaptive Wartezeit und Steuerung über den Service Control Manager |
| `src/collector.cpp` | Zeitprognose, Unterbrechungen, Profilwechsel, Ladeziel und Ereigniserkennung |
| `src/forecast.cpp`, `ui/runtime.js` | Persönliche Laufzeit nach Plan, Leistungsmodus und CPU-Grenze. `--forecast` gibt die lokale Berechnungsbasis aus |
| `src/history.cpp` | Einmaliger Import aktiver Akkuphasen über den Windows-Akkubericht und Energieplanereignisse. XmlLite mit gesperrten DTDs |
| `src/store.cpp` | SQLite, Transaktionen, Vorschau, Verdichtung und JSONL |
| `src/tray.cpp` | Benachrichtigungssymbol mit Explorer-Neustartunterstützung |
| `src/window.cpp`, `src/bridge.cpp` | WebView2 mit eingebettetem Dokument, lokale Befehle und Hintergrundabfragen |
| `src/usage.cpp` | Zeitlich begrenzte Prozessmessung und optionaler Windows-Energiebericht |
| `ui` | Deutsche Oberfläche, deterministische Berglandschaft und Diagramme |
| `setup` | Installation und Deinstallation |

## Verifikation am Gerät

Bei einem neuen Gerät die Werte aus `--probe` mit dem aktiven Energieprofil und einem Batteriebericht abgleichen. Im Dienstbetrieb zusätzlich `--status` prüfen. Bei laufendem Windows die CPU-Zeit, den privaten Speicher und die Schreibzugriffe des Dienstes und des Symbols über mehrere Intervalle beobachten. Danach das Fenster öffnen und wieder schließen. Das WebView2-Profil der App darf im reinen Hintergrundbetrieb keine aktiven Browserprozesse benötigen.

Die Aufzeichnung ist für einen eingebauten Notebook-Akku ausgelegt. Für eine belastbare Aussage zum Mehrverbrauch sind wiederholte, vergleichbare Entladeläufe mit kontrollierter Helligkeit und Last erforderlich. Kurze CPU- und Speichermessungen allein liefern keine Wattangabe.
