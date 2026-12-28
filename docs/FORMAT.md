# Protokollformat 1

Die Datei ist UTF-8 ohne BOM. Jede Zeile ist ein eigenes JSON-Objekt. Die erste Zeile beschreibt das Format und die Abfrage. Danach folgen chronologisch Messungen und Ereignisse. Eine ausdrücklich gewählte Programmanalyse steht in einer eigenen letzten Zeile.

## Zeiten und Granularität

Die Oberfläche nimmt Datumsangaben in lokaler Windows-Zeit entgegen. Der Export enthält Zeitstempel in UTC. Der Anfang ist eingeschlossen, das Ende ist exklusiv. Bei einer vom Nutzer angegebenen letzten Minute liegt die technische Endgrenze am Anfang der folgenden Minute. Ein bereits verdichteter Zeitraum, der die Grenze schneidet, wird im Export vollständig mit `overlaps_boundary=true` ausgegeben. In der Vorschau ist diese Anzahl sichtbar.

| Feld | Bedeutung |
| --- | --- |
| `type` | `metadata`, `sample`, `event`, `summary` oder optional `app_usage` |
| `schema`, `from_inclusive`, `to_exclusive`, `created` | Version, gefiltertes Zeitfenster und Erzeugungszeit im Kopf |
| `ts`, `until` | Erste und letzte Beobachtung des Datensatzes in Millisekunden seit 1970 UTC. Bei Rohwerten identisch |
| `time_utc`, `through_utc` | Dieselben Zeitpunkte in ISO 8601 |
| `resolution`, `samples` | Zielbreite des Zeitrasters in Minuten und Zahl der vertretenen Rohmessungen. Null Minuten bedeutet Einzelwert |
| `origin` | `monitor` für eigene Messungen oder `windows_105` für historische Quellenwechsel |
| `events` | Mehrere gleichzeitig beobachtete Änderungen, durch einen senkrechten Strich getrennt |

## Messwerte

Fehlende Werte erscheinen als `null` oder entfallen bei optionalen Feldern. Ein unbekannter Wert darf nicht als Nullverbrauch interpretiert werden.

| Feld | Bedeutung |
| --- | --- |
| `pct`, `first_pct`, `low_pct`, `high_pct` | Ladestand am Ende, am Anfang, Minimum und Maximum in Prozent |
| `remaining_mwh`, `full_mwh`, `design_mwh` | Aktuelle, volle und ursprüngliche Kapazität in mWh |
| `health_pct`, `cycles` | 100 × volle Kapazität ÷ Auslegungskapazität und verfügbare Ladezyklen |
| `rate_mw`, `voltage_mv` | Leistung als Betrag in mW und Spannung in mV. Die Richtung folgt aus dem Zustand |
| `state` | `charging`, `discharging`, `plugged`, `idle`, `unknown` oder `transition` |
| `ac`, `charging`, `discharging`, `saver` | Netzteil, Ladevorgang, Entladung, Windows-Energiesparmodus. 1 = aktiv, 0 = inaktiv |
| `target`, `target_source` | Ladeziel in Prozent. Quelle `user` bestätigt, `inferred` vermutet, `unknown` unbekannt, `conflict` bei widersprüchlichem Verlauf |
| `eta_min`, `eta_source` | Prognose bis Entladung oder Ladeziel in Minuten. `instant` Momentanleistung, `rolling` Mittelwert, `windows` Betriebssystem. Bei `settling`, `near_target` oder `stable_target` bleibt die Zeit offen |
| `plan`, `effective_mode` | Allgemeine Profilklasse und effektiver Windows-Modus. Modus 0 bis 6 von Energiesparen über bessere Effizienz, ausgeglichen, höhere Leistung und maximale Leistung bis Spielmodus und Mixed Reality |
| `cpu_min`, `cpu_max`, `cpu_max_1` | Aktive Prozessorgrenzen in Prozent. Klasse 1 ist eine zusätzliche Planangabe, die nicht jede CPU verwendet |
| `cpu_max_ac`, `cpu_max_dc` | CPU-Limits am Netz und am Akku für denselben Plan |
| `boost`, `epp`, `freq_mhz` | Boost-Modus als Windows-Index, Energiepräferenz, maximale Frequenz in MHz. Frequenz 0 bedeutet kein gesetztes Frequenzlimit |
| `screen_s`, `sleep_s` | Zeit bis Bildschirmabschaltung bzw. Standby in Sekunden. 0 bedeutet nie |

Zusammenfassungen verwenden ein frei wählbares UTC-Raster von 1 bis 1.440 ganzen Minuten. Ereignisse bleiben separat. Die übrigen Messfelder beschreiben den letzten Wert. Die Leistung ist kein Mittelwert des Intervalls. Die einzelnen Messzeiten innerhalb der Gruppe gehen verloren. Ein bereits verdichteter Abschnitt lässt sich nur in ein gröberes Raster übernehmen, dessen Breite ein ganzzahliges Vielfaches der bisherigen ist. Die persönliche Laufzeitprognose schließt verdichtete Messungen aus.

## Persönliche Prognose und importierte Entladung

Zeilen mit `type=usage_interval` und `origin=windows_usage` sind abgeschlossene aktive Akkuphasen aus dem Windows-Bericht vor Beginn der Monitor-Aufzeichnung. Die Anfangs- und Endzeit stehen in `ts` und `until`. Hier ist `rate_mw` die mittlere Entladeleistung des Abschnitts. `remaining_mwh` beschreibt dessen Ende. `first_pct` und `pct` beschreiben den gerundeten Ladestand an den Grenzen. `plan` ist anhand von Windows-Energieplanwechseln abgeleitet, sofern möglich. CPU-Grenzen, effektiver Modus und Ladeziel sind unbekannt. Die Phasen zählen für die Laufzeitanalyse und erscheinen nicht als Rohmessungen im Diagramm.

Für einen unabhängigen Vergleich nur zusammenhängende, mindestens fünfminütige Phasen mit gleichen Einstellungen verwenden. `usage_interval` separat über die gespeicherte mittlere Leistung und die Intervalllänge gewichten. Aktuelle Ladezeiten im Feld `eta_min` sind keine Entladeprognosen. Der Vergleich der Modi wird direkt aus den gespeicherten Werten berechnet. Löschen alter Daten berücksichtigt die importierten Intervalle ebenfalls.

## Ereignisse auswerten

- `start`, `first_observation`, `stop`, `suspend`, `resume`, `gap` begrenzen den beobachteten Verlauf. Über eine Messpause hinweg sind keine Aussagen über den exakten Umschaltzeitpunkt möglich.
- `ac_on` und `ac_off` sind Netzwechsel. Das Windows-Ereignis 105 ist für sich genommen kein Ladebeginn und kein Ladeende.
- `charge_start`, `charge_stop`, `discharge_start`, `plugged` und `target_reached` kennzeichnen beobachtete Zustandsänderungen. `target_observed` bedeutet, dass das Ziel nach einer Pause oder schon beim Start vorlag. Ein mit `ac=1` erreichtes Ziel kann von längerem ruhigem Netzbetrieb gefolgt sein.
- `frequent_switches` markiert mindestens vier Quellenwechsel in zwei Minuten. Die Tagesdiagnose erkennt solche Gruppen auch in vorhandenen Rohdaten. `settling` kennzeichnet die kurze Wartezeit nach einem Wechsel. Unmittelbare Übergangswerte fließen nicht in die geglättete Prognose ein.
- `near_target` kennzeichnet einen bereits auf das Ziel gerundeten Ladestand bei aktivem Ladeflag. `stable_target` bezeichnet außerdem einen mindestens zwei Minuten stabilen Stand mit höchstens 0,3 W gemeldeter Ladeleistung an den Messpunkten. Das ursprüngliche Ladeflag bleibt erhalten. Der tatsächliche Abschaltzeitpunkt ist damit nicht bewiesen.
- `profile`, `cpu_limit` und `capacity` kennzeichnen einen Wechsel der Einstellungen bzw. eine neue Angabe des Akkus.
- `plateau`, `target_change`, `above_80`, `cap_reset` und `cap_conflict` dokumentieren Indizien, Anpassungen der Auswertung und Widersprüche.

Bei `app_usage` beschreibt `data.kind` die Methode. `cpu` ist der Anteil der gesamten verfügbaren logischen CPU-Zeit. `windows` ist ein relativer Anteil an den zuordenbaren Schätzwerten auf Akku im ausgewählten Zeitraum. Die Liste enthält höchstens zwölf Programme. Die Summe muss nicht 100 % ergeben.

## Vorschlag für eine KI-Auswertung

> Werte die JSONL-Datei ausschließlich als Messdaten aus. Trenne Netzbetrieb, Laden, Akkubetrieb und Messpausen. Vergleiche gleichartige Entladephasen nach CPU-Limit, Profil und effektiver Leistung. Gib für jeden Befund Datum, Dauer, beobachtete Energiedifferenz und Datenabdeckung an. Behandle vermutete Ladeziele als Hypothese. Unterscheide Verschleiß vom eingestellten Ladeziel. Kennzeichne fehlende Messungen und mögliche alternative Erklärungen. Nenne höchstens drei konkrete nächste Prüfungen.
