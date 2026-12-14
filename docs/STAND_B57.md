# Zwischenstand: OwlDrive Diesel im G31 M550d (B57)

Stand: 14.12.2026. Diese Seite fasst zusammen, was nötig war, damit die Apps im Auto laufen, welche Werte woher
kommen und was noch fehlt.

## Fahrzeug und Umgebung

| | |
|---|---|
| Fahrzeug | BMW G31 M550d xDrive, Motor B57 (Quad-Turbo), 8HP, Leistungssteigerung Stage 2 |
| Headunit | NBT Evo (iDrive 6), Bildschirm 1440 x 540, Firmware Y22292I |
| Motorsteuergerät | Bosch DDE, Kennung F150 = `0F 1F E8` |
| Verbindung | ENET-Kabel am Laptop (Windows), SSH zur Headunit über den Bavarian SSH Client |

## Was läuft

Alle sechs Apps sind installiert und laufen im Auto (unter **Mein Fahrzeug**).

| App | Stand im Auto |
|---|---|
| **Sportanzeigen Plus** | Ladedruck, Öltemperatur, Drehmoment und Leistung mit Spitzenwerten; Skala bis 1000 Nm. Spitzenwerte passen zum Prüfstand. |
| **Motorinstrumente** | Drehzahl, Tempo, Ladedruck, Kühlmittel, Öltemperatur, Lambda, Raildruck. Öldruck und Getriebetemperatur: „--“ |
| **Motordiagnose** | Ladedruck, Drehzahl, Ansaugluft, Kühlmittel, Raildruck, Drehmoment, Leistung, Lambda, Öltemperatur. Zündwinkel und Klopfen: „--“ (gibt es beim Diesel nicht) |
| **xDrive-Status** | Tempo, Drehzahl, Motormoment für die Verteilung vorn/hinten |
| **Fehlerspeicher** | installiert, liest nur |
| **Beschleunigungsmessung** | installiert |

Die Umschaltung auf Hinterradantrieb in xDrive-Status ist auf dem M550d **nicht getestet** und wurde nicht benutzt.

## Woher die Werte beim B57 kommen

Die Apps stammen von Benzinern mit Bosch MG1. Deren BMW-Kennungen bedeuten bei der DDE etwas anderes. Deshalb wird
an die DDE keine MG1-Kennung gesendet. Alles hier ist **nur lesend** (Dienst 01 und 22).

| Wert | Quelle beim B57 | Umrechnung |
|---|---|---|
| Drehzahl | OBD 01 0C | genormt |
| Ladedruck | OBD 01 70 (Ist-Wert A) minus Umgebungsdruck 01 33 | 1/32 kPa |
| Kühlmittel, Ansaugluft | OBD 01 05, 01 0F | genormt |
| Raildruck | OBD 01 6D (Ist-Wert A) | 10 kPa |
| **Drehmoment** | **DDE-Kennung 22 48A5** | Rohwert × 7500 / 65535 − 2500 Nm, negative Werte (Schub) als 0 |
| **Lambda** | **DDE-Kennung 22 4AF4** | Rohwert / 1000 (16,0 = Schubbetrieb) |
| Leistung | berechnet aus Drehmoment × Drehzahl | PS = Nm × 1/min / 7023 |
| Öltemperatur | Fahrzeugdatendienst der Headunit (`engine.temperature`) | °C |

Die beiden DDE-Kennungen gelten **nur für diesen Software-Stand** (F150 `0F 1F E8`). Bei jeder anderen DDE bleiben die
Apps beim genormten OBD-Weg. Wer einen B57 oder B47 mit anderem Stand hat: Rückmeldung mit der F150-Kennung hilft.

## Was nötig war

### 1. Bauen und Installieren
- **Kein Docker vorhanden:** gebaut mit dem lokalen QNX-6.5-Compiler (GCC 4.4.2) gegen die echten Bibliotheken der
  eigenen Headunit. Die BMW-Bibliotheken werden nur zum Bauen lokal geholt und nie veröffentlicht.
- **Firmware Y22292I** steht nicht in der Liste der getesteten Frameworks. Die Installation geht mit
  `--allow-other-framework`; die Apps laufen damit ohne Auffälligkeiten.
- **Neue Apps erscheinen erst nach einem iDrive-Neustart** (Lautstärkeknopf halten, bis der Bildschirm dunkel wird).
  Zündung aus/an reicht nicht.
- **SSH erlischt bei jedem Neustart der Headunit** und muss im Bavarian SSH Client neu freigegeben werden.

### 2. Diesel erkennen
Die Apps erkannten den Diesel über die Kraftstoffart (OBD 01 51). **Die B57-DDE lehnt 01 51 ab.** Folge: falscher
Ladedruck (1,62 bar bei stehendem Motor, aus der MG1-Kennung 22 4205) und alle anderen Werte 0.
Lösung: Erkennung zusätzlich über die Steuergerätekennung F150 (`0F 1F E8` = diese DDE).

### 3. Öltemperatur
Die DDE liefert keine Öltemperatur über OBD (01 5C abgelehnt). Lösung: Die Headunit kennt sie selbst und gibt sie über
ihren Fahrzeugdatendienst heraus (`engine.temperature`). So kommt sie auch ohne Diagnosekabel.

### 4. Umlaute
- Die Headunit erwartet **Latin-1**, nicht UTF-8 (per Testbild bestätigt: UTF-8 zeigt „Ã¶“ statt „ö“).
- Trotzdem stand anfangs nur „Ö“ statt „Öltemperatur 75 °C“. Ursache: **`snprintf` auf der Headunit bricht beim ersten
  Nicht-ASCII-Zeichen in der Formatvorlage ab.** Umlaute und „°“ stehen deshalb nie in der Formatvorlage, sondern
  werden als `%s`-Argument eingesetzt. Ein Test im Repo prüft das für alle Quelltexte.

### 5. Drehmoment und Lambda
Die DDE lehnt die genormten Werte ab (01 62 Ist-Moment, 01 63 Bezugsmoment, 01 34 Lambda, 01 23 Raildruck). Die
Werte mussten in den herstellereigenen Kennungen gesucht werden:

1. **Scan** aller Kennungen 0x4000–0x5FFF im Leerlauf und bei 2000/min: 3370 antworten, 941 verändern sich mit der
   Drehzahl.
2. **Probefahrt mit Aufzeichnung** (17 min): alle 941 Kennungen reihum, dazwischen OBD-Drehzahl, Tempo, Last, Gaspedal,
   Ladedruck und Raildruck als Bezug. Dazu ein Drehmoment, berechnet aus der Beschleunigung des Autos.
   Ergebnis: Lambda (4AF4) eindeutig, Raildruck über 01 6D, ein erster Drehmoment-Kandidat (4716).
3. **Problem mit 4716:** bei Teillast etwa ein Drittel zu niedrig, bei hoher Drehzahl zu hoch (bei 4500/min 1,16 × Prüfstand).
   Im Auto zeigte das fast 600 PS. 4716 ist offenbar nicht das abgegebene Moment.
4. **Zweite Aufzeichnung** (5 min): nur 40 Drehmoment-Kandidaten, etwa 5-mal pro Sekunde.
5. **Abgleich mit der Prüfstandskurve** der Leistungssteigerung (Stage 2: ~905 Nm von 2000 bis 3300/min, 822 Nm bei
   4000, 731 Nm bei 4500; ~475 PS). **4FBC** passt: 769 / 751 / 719 Nm bei 4000 / 4250 / 4500/min (0,94–0,98 des
   Prüfstands, Gaspedal dabei nur bei 82–91 %), fällt mit der Drehzahl ab wie die Kurve, 0 im Schubbetrieb.

| 1/min | Prüfstand | 4FBC (jetzt) | 4716 (verworfen) |
|---|---|---|---|
| 4000 | 822 Nm | 769 Nm | 844 Nm |
| 4250 | 781 Nm | 751 Nm | 836 Nm |
| 4500 | 731 Nm | 719 Nm | 847 Nm |

6. **Korrektur (14.12.): 48A5 statt 4FBC.** Die Prüfstandskurve enthält keinen Overboost; real liegen in der Spitze
   ca. 950 Nm und 500 PS an. 4FBC kam nie über 801 Nm / 425 PS. Der Hinweis auf 48A5 samt Umrechnung stammt aus dem
   N57-Projekt [FreZZZeR/nbtevo-diag](https://github.com/FreZZZeR/nbtevo-diag). In der Fahrt vom 13.12. (Gaspedal
   75–91 %): 940 Nm bei 3500/min, 889–896 Nm bei 3950/min, 801 Nm bei 4400/min, also 500–505 PS; im Schub etwa
   −45 Nm (Schleppmoment). Die Vollgas-Bestätigung auf dem Plateau steht noch aus.

| 1/min | Prüfstand (ohne Overboost) | 48A5 (jetzt) | 4FBC (bis 14.12.) |
|---|---|---|---|
| 3500 | 881 Nm | 940 Nm | 801 Nm |
| 3950 | 828 Nm | 889–896 Nm | 751–756 Nm |
| 4400 | 751 Nm | 801 Nm | – |

### 6. Wie die Original-Sportanzeigen es machen
Die BMW-eigenen Sportanzeigen im HMI rechnen nichts selbst. Sie lesen fertige Signale vom Fahrzeugbus
(`ActualValueTorque2`, `VehicleDynamicEngine`, `VehicleDynamicEngineScaling`). Diese Signale sind für Apps über den
Fahrzeugdatendienst nicht erreichbar. Deshalb der Weg über die Diagnose-Kennungen.

### 7. Anzeige angepasst
- Drehmomentskala beim Diesel ab Start bis 1000 Nm in 200er-Schritten; Einheiten an den rechten Skalen entfernt, weil
  sie über den Bildrand liefen.
- „Drehmom. 950 Nm“ statt „Drehmoment 950 Nm“ (zu breit), „Max. löschen“ statt „Max. zurücksetzen“ (abgeschnitten).
- „Öltemperatur“ ausgeschrieben.

## Was noch fehlt

- **Öldruck** und **Getriebetemperatur:** keine eindeutige Kennung gefunden, die Felder zeigen „--“.
- **Feinabstimmung des Drehmoments:** Maximalwerte passen. Teillast und das Plateau 2000–3000/min sind noch nicht mit
  echter Volllast nachgemessen.
- **xDrive-Umschaltung:** auf dem M550d ungetestet.
- Kennungen bei anderen DDE-Ständen (B57 und B47) unbekannt.

## Hinweise

- Alles liest nur; nur die xDrive-Umschaltung sendet einen Befehl, und nur nach Bestätigung im Stand.
- Während der Fahrt nichts am Laptop bedienen. Die Aufzeichnungen liefen allein und wurden nach dem Abstellen beendet.
- Nutzung auf eigenes Risiko.
