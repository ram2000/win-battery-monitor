# Win Battery Monitor

Wann hat das Notebook geladen, welche CPU-Grenze galt dabei und wie lange hielt der Akku danach durch? Win Battery Monitor bringt den zeitlichen Verlauf, die Energieeinstellungen und den Zustand des Akkus in einer lokalen Windows-Anwendung zusammen.

[Windows x64 herunterladen](https://github.com/ram2000/win-battery-monitor/releases/latest) · [Datenformat](https://github.com/ram2000/win-battery-monitor/blob/main/docs/FORMAT.md) · [Selbst bauen](https://github.com/ram2000/win-battery-monitor/blob/main/docs/BUILD.md)

![Bergansicht mit interaktiver Ladekurve, zwei Ladephasen und einer Messpause](https://raw.githubusercontent.com/ram2000/win-battery-monitor/main/docs/verlauf.png)

*Beispiel mit synthetischen Daten. Das Programm zeigt ausschließlich lokale Beobachtungen.*

## Installation

Für Windows 11 x64 mit der Microsoft Edge WebView2 Runtime und einem Notebook-Akku. Die EXE ist nicht digital signiert. Vor dem Start kannst du den SHA-256-Wert des ZIP mit dem Wert im Release vergleichen.

1. Lade das ZIP aus den [Releases](https://github.com/ram2000/win-battery-monitor/releases/latest) herunter und entpacke es vollständig.
2. Starte `Install.cmd` aus diesem Ordner. Bestätige die Windows-Abfrage für PowerShell. Der Dienst läuft unter dem eingeschränkten Konto LocalService.
3. Öffne **Win Battery Monitor** über das Bergsymbol neben der Uhr oder über das Startmenü. Windows kann das Symbol unter dem Pfeil für ausgeblendete Symbole ablegen.
4. Bewahre den entpackten Ordner für `Uninstall.cmd` auf. Die Deinstallation erhält die Messdaten.

Der Dienst startet mit Windows. Das Symbol startet bei der Anmeldung des installierenden Benutzers. Ein Rechtsklick bietet eine Sofortmessung und die Möglichkeit, nur das Symbol zu schließen. Eine erneute Installation aktualisiert die Programmdatei. Vorher bitte offene Auswertungen beenden.

Falls keine Administratorrechte verfügbar sind, lässt sich die Aufzeichnung für das eigene Konto ab Anmeldung einrichten.

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\Install.ps1 -UserOnly
```

In diesem Modus beendet das Schließen des Symbols auch die Aufzeichnung. Bei einer späteren erstmaligen Dienstinstallation wird eine vorhandene, geschlossene Benutzerdatenbank übernommen, sofern noch keine Dienstdatenbank existiert. Prüfe vor dem Entfernen der ursprünglichen Kopie den Verlauf und sichere wichtige Daten.

## Im Alltag

- **Verlauf** zeigt eine Zeitachse mit orangefarbenen Ladeabschnitten und hellen übrigen Messungen. Ziehe über die Kurve oder nutze die Pfeiltasten. Unter **Messwerte** stehen Profil, CPU-Minimum und -Maximum, getrennte Netz- und Akkugrenzen, Boost, Frequenzlimit, Energiepräferenz, Bildschirm- und Standby-Zeit. Ein Klick auf eine Ereigniszeile öffnet den beobachteten Zeitpunkt.
- **Laufzeit** schätzt, wie lange die aktuelle Ladung bei der bisherigen Nutzung in den einzelnen Energieplänen reicht. Der Vergleich lässt sich nach Windows-Leistungsmodus und CPU-Grenze aufschlüsseln.
- **Akku** vergleicht die gemeldete volle Kapazität mit der Auslegung und zeigt ihre Entwicklung. Ein Ladeziel beeinflusst die verfügbare Energie bei Ladestopp. Die Gesundheit wird aus voller und ursprünglicher Kapazität berechnet. Ein fehlender oder mit null gemeldeter Zyklenzähler erscheint als nicht verfügbar.
- **Diagnose** zeigt beobachtete Ladephasen und fasst Entladung und Netzzeit zusammen. Bei ausreichend langen Messreihen lässt sich die mittlere Entladeleistung je Profil und CPU-Grenze vergleichen. Auf Wunsch lassen sich Windows-Energieschätzungen abrufen oder 15, 30 bzw. 60 Sekunden CPU-Zeit messen.
- **Daten** bietet einen lokalen JSONL-Export, die Vorschau zum Verdichten und Löschen sowie die Rückgabe freien SQLite-Speichers an das Laufwerk. Das Zeitraster kann von 1 bis 1.440 Minuten frei gewählt werden.

## Persönliche Laufzeitprognose

Die Bergansicht zeigt die verbleibende Zeit groß an. Am Netz beantwortet sie die Frage, wie lange die aktuelle Ladung bei einer Trennung voraussichtlich reicht. Grundlage ist die bisherige Entladung im aktiven Energieplan. Fehlen passende Messungen, ist die Schätzung über alle Pläne gekennzeichnet. Die Zeit bis zum Ladeziel bleibt eine getrennte Angabe. Bei Akkubetrieb hat die aktuelle Last Vorrang.

Unter **Laufzeit** stehen die Prognosen der Energiepläne nebeneinander. Die Auswahl wechselt zwischen aktueller Ladung, einem bekannten Ladeziel und voller Kapazität. **Leistungsmodus & CPU** trennt eigene Messungen nach Windows-Leistungsmodus, Energieplan, CPU-Obergrenze und Stromsparstatus. Die Auswahl verändert keine Einstellung.

![Vergleich nach Energieplan mit synthetischen Testdaten](https://raw.githubusercontent.com/ram2000/win-battery-monitor/main/docs/laufzeit.png)

Für die Vergleichswerte teilt der Monitor die Summe der entnommenen Energie durch die gesamte auswertbare Zeit. Er betrachtet je Abschnitt mindestens fünf zusammenhängende Minuten im Akkubetrieb und bis zu 30 Tage Verlauf. Standby, Lücken, Übergänge und verdichtete Daten werden ausgeschlossen. Ändert sich eine Einstellung, beginnt ein neuer Abschnitt. Weniger als drei Abschnitte sind ausdrücklich als erste Schätzung markiert. Ab vier Abschnitten kann zusätzlich eine typische Spanne erscheinen. Sie basiert auf sortierten mittleren Leistungen pro Abschnitt, von deren Rändern jeweils ein abgerundetes Fünftel entfällt.

Beim ersten Einrichten dieser Version wertet der Installer einmalig den Windows-Akkubericht für bis zu 14 Tage aus. Vor der ersten eigenen Messung können so bereits Nutzungsphasen vorliegen. Windows-Protokolle zu Planwechseln erlauben eine rückblickende Zuordnung. Enthält eine Phase einen Wechsel, zählen nur Teilstücke mit eigenen Kapazitätsgrenzen und nachvollziehbarem Plan. Die ursprünglichen CPU-Einstellungen und der effektive Leistungsmodus bleiben unbekannt. Die XML-Datei liegt kurzzeitig im eigenen Anwendungsordner und wird anschließend entfernt. Wenn der Bericht fehlt, lernt der Monitor aus seinen eigenen Messungen.

Ein Rechenbeispiel mit 32,64 Wh und 8,82 W ergibt etwa 3 Stunden und 42 Minuten. Unterschiedliche Aufgaben, Bildschirmhelligkeit, Hintergrundaktivität und die Windows-Abschaltreserve beeinflussen das Ergebnis. Der Vergleich liefert keine Aussage über die kausale Einsparung durch einen Plan.

## Was die Messungen bedeuten

**Netz und Laden.** Ein angeschlossenes Netzteil bedeutet nicht automatisch, dass der Akku lädt. Beim ersten Start werden bis zu 2.000 verfügbare Netzwechsel der letzten 60 Tage aus dem Windows-Systemprotokoll übernommen. Diese Quelle kennt keine damaligen CPU-Grenzen. Sie liefert keine genaue Ladezeit. Beim Start bereits laufende Ladevorgänge und Lücken nach Standby bleiben als solche erkennbar.

**Ladeziel bei Acer.** Die Automatik verwendet wiederholte Beobachtungen auf Acer-Geräten. Dazu zählen Netztrennungen nahe 80 % und ein ruhender Akkustand nahe 80 % nach einer gemessenen Ladephase. Drei getrennte Beobachtungen deuten auf ein Ziel hin. Ein Stand über 82 % verwirft die Vermutung. Das Ergebnis wird als vermutet ausgewiesen. Es gibt keinen direkten Zugriff auf einen Acer-Schalter. Ein unter **Akku** bestätigtes Ziel gilt ab der nächsten Messung und hat Vorrang. Der Monitor ändert weder Firmware noch Energieprofile.

**Kurze Netzwechsel.** Ab vier Quellenwechseln innerhalb von zwei Minuten zeigt die Diagnose die beobachtete Gruppe mit Sekunden und CPU-Limits. Die Ursache bleibt offen. Direkt nach einem Wechsel verwirft die Prognose mögliche Übergangswerte und misst nach ungefähr 20 Sekunden erneut.

**Stabil am Ziel.** Manche Treiber melden weiterhin Laden, obwohl sich die gespeicherte Energie kaum verändert. Hat der Ladestand gerundet das Ziel erreicht, entfällt der Countdown. Bei höchstens 0,3 W gemeldeter Ladeleistung und über mindestens zwei Minuten stabiler Energie weist die Anzeige auf einen gehaltenen Stand hin. Die ursprüngliche Meldung des Treibers bleibt unter **Messwerte** und im Export verfügbar.

**Prognosen.** Beim Entladen zählt die aktuell gespeicherte Energie, beim Laden die Differenz bis zum Ziel. Die Berechnung verwendet die aktuelle Leistung und bis zu acht passende Messpunkte der letzten zehn Minuten. Kennt der Monitor die Grenze nicht, bezieht sich eine Ladeprognose auf 100 %. Lastwechsel und die Leistungsabnahme am Ladeende können die Prognose verändern. Bei fehlenden Leistungswerten kann Windows eine Restlaufzeit liefern. Die CPU-Grenzen sind Einstellungen des Plans und keine gemessenen Taktraten.

**Energiebedarf.** Der native Dienst hört auf Windows-Ereignisse. Beim Laden und Entladen prüft er zusätzlich ungefähr alle zwei Minuten, bei ruhigem Netzbetrieb ungefähr alle zehn Minuten. Er setzt keinen Aufwecktimer. Der Monitor fordert für seine Hintergrundprozesse [EcoQoS](https://learn.microsoft.com/en-us/windows/win32/api/processthreadsapi/nf-processthreadsapi-setprocessinformation) an. Das Symbol benötigt keinen laufenden Browser. Erst beim Öffnen startet ein eigener WebView2-Prozessverbund mit eingebetteter Oberfläche. Beim Minimieren bittet das Programm WebView2, die Ansicht anzuhalten. Beim Schließen wird der Prozessverbund wieder freigegeben. Ein lokaler Webserver ist nicht erforderlich.

## Daten und Privatsphäre

Messungen verbleiben in SQLite. Die Anwendung hat keinen Upload, kein Tracking und keine automatische Altersgrenze. Benutzername, Seriennummer und Programmlisten gehören nicht zur normalen Aufzeichnung. Ein selbst benanntes Energieprofil kann lokal seinen Namen tragen. Im Export erscheinen dafür nur allgemeine Profilklassen.

| Speicherort | Inhalt |
| --- | --- |
| `%ProgramData%\WinBatteryMonitor\data\history.sqlite` | Verlauf im Dienstbetrieb |
| `%LocalAppData%\WinBatteryMonitor\data\history.sqlite` | Verlauf im Benutzermodus |
| `%LocalAppData%\WinBatteryMonitor\WebView` | Lokales WebView2-Profil |
| `%ProgramFiles%\Win Battery Monitor` | Dienst und Desktop-Programm |

Die Dienstdaten gehören zum Notebook. Die Aufzeichnung läuft auch am Anmeldebildschirm. Nur das installierende Benutzerkonto, Dienstkonto, Administratoren und SYSTEM erhalten regulär Zugriff auf den Datenordner. Die SQLite-Datei wird durch Windows-Dateirechte geschützt und ist nicht separat verschlüsselt. Bei einer Dateisicherung den Dienst und das Fenster beenden oder das SQLite-Backup-Verfahren verwenden. Eine einzelne Datei bei laufendem WAL-Betrieb kann unvollständig sein.

**Programmanalyse.** Erst der ausdrückliche Abruf fordert die Windows-Freigabe für `powercfg /srumutil` an. Windows erzeugt dazu einen temporären Bericht für das System. Der Helfer filtert auf dasselbe Konto, Akkubetrieb und den Zeitraum, entfernt Pfade und löscht die temporäre Datei beim regulären Beenden. Je nach Windows-Build, Konto und vorhandenen Daten kann die Zuordnung fehlen. Dann steht die Windows-Akkunutzung zur Verfügung. Die kurze CPU-Messung vergleicht zwei Prozesslisten der eigenen Sitzung. Sie kann sehr kurz laufende Programme übersehen. Ein CPU-Anteil ist keine Energieangabe.

**Aufräumen.** Alle Aktionen bis zu einer ausgewählten Minute schließen diese Minute ein. Verdichten erhält Ereignisse und Phasenwechsel mit Zeitstempel. Eine Zusammenfassung enthält Anfang, Ende, Tiefst- und Höchstwert sowie Messanzahl. Grenzübergreifende Zusammenfassungen bleiben bei Änderungen unberührt. Nach dem Löschen lässt sich ein abgeschnittener Ladebeginn nicht mehr rekonstruieren. Freie Seiten können zunächst innerhalb von SQLite weiterverwendet werden. Die angezeigte Dateigröße kann deshalb gleich bleiben. Bereits exportierte oder gesicherte Kopien bleiben unabhängig.

## Grenzen

Die aktuelle Version ist auf ein Notebook mit einer einzelnen internen Batterie ausgelegt. Verfügbarkeit und Genauigkeit der Messdaten hängen von Treiber und Firmware ab. Beim Akkutausch kann sich die Kapazitätskurve sprunghaft ändern. Der Verlauf ist eine Diagnosehilfe und keine kalibrierte Leistungsmessung.

Die Windows-Schnittstellen sind bei Microsoft dokumentiert, unter anderem [Batteriestatus](https://learn.microsoft.com/en-us/windows/win32/power/battery-status-str), [Kapazität und Ladezyklen](https://learn.microsoft.com/en-us/windows/win32/power/battery-information-str) und [Windows-Energieberichte](https://learn.microsoft.com/en-us/windows-hardware/design/device-experiences/powercfg-command-line-options#srumutil).
