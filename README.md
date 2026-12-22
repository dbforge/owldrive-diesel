# OwlDrive Diesel

Zusätzliche Seiten unter **Mein Fahrzeug** für BMW mit NBT-Evo-Headunit (iDrive 5/6), angepasst an Dieselmotoren
(getestet: B57 im M550d; andere B57 und B47 ungetestet, Benziner mit MG1 wie im Original): Live-Werte des Motors, xDrive-Verteilung, Fehlerspeicher und Beschleunigungsmessung. Alles auf Deutsch, mit
deutschen Einheiten (bar, PS, °C, 1/min, Dezimalkomma) und im normalen iDrive-Look.

> **Stand (14.12.2026):** Alle sechs Apps laufen im Entwicklungsfahrzeug, einem BMW G31 M550d (B57, NBT Evo,
> Firmware Y22292I). Was nötig war und woher die Werte kommen: [docs/STAND_B57.md](docs/STAND_B57.md).
> Nutzung auf eigenes Risiko.

## Die Apps

| Name im iDrive | Ordner | Was sie zeigt |
|---|---|---|
| **Sportanzeigen Plus** | SportOwl | Ladedruck, Öltemperatur, Drehmoment und Leistung als Balken mit Spitzenwert, dazu ein g-Meter |
| **Motorinstrumente** | TrackOwl | Drehzahlband und sieben frei wählbare Wertebänder (Ladedruck, Temperaturen, Öldruck, Raildruck …); blau bei kalt, rot bei zu hoch |
| **xDrive-Status** | XDriveOwl | Momentverteilung auf Vorder- und Hinterachse in Nm und %, Tempo, Gang, Übersetzung |
| **Fehlerspeicher** | HealthOwl | Liest die Fehlerspeicher der Steuergeräte, als Schnelltest (die wichtigsten) oder Volltest (alle) |
| **Beschleunigungsmessung** | LaunchOwl | Misst 0–100 und 100–200 km/h und merkt sich die Bestzeit |
| **Motordiagnose** | TuningOwl | Optional, nur für die einmalige **Steuergeräte-Abfrage**: zeigt, welche Werte das Motorsteuergerät liefert |

Nur eine Funktion sendet einen Befehl ans Auto, und nur nach Tastendruck und Bestätigung: der Hinterradantrieb in
xDrive-Status (nur im Stand in P, bis zum nächsten Zündungswechsel). Alles andere liest nur; Fehlerspeicher löscht
keine Fehler.

### Wie die Werte beim Diesel gelesen werden

Das Original liest die Bosch-MG1-Steuergeräte der Benziner über BMW-eigene Kennungen. Ein Diesel-Steuergerät (DDE)
verwendet dieselben Kennungen für andere Werte, deshalb werden sie an einen Diesel gar nicht erst gesendet. Stattdessen
kommen die Werte über die genormten OBD-Abfragen (SAE J1979): Drehzahl, Ladedruck, Temperaturen, Raildruck, Drehmoment
und daraus berechnete Leistung. Ob ein Diesel verbaut ist, meldet das Steuergerät selbst (Kraftstoffart, OBD 01 51)
oder es wird an seiner Kennung erkannt (B57-DDE `0F 1F E8`, die 01 51 ablehnt).
Was davon dein DDE wirklich liefert, zeigt die Steuergeräte-Abfrage in Motordiagnose.

Die B57-DDE des M550d lehnt Drehmoment, Lambda und Öltemperatur über OBD ab. Dort kommen Drehmoment, Lambda, Öldruck
und Ladedruck-Soll aus herstellereigenen Kennungen der DDE (22 48A5, 22 4AF4, 22 42B9, 22 42C8), Getriebeöltemperatur
und Gang aus dem Getriebe (22 DA12, 22 DA2E), alle per Messung im Auto gefunden. Die Öltemperatur und die
Beschleunigung für den g-Kreis kommen aus dem Fahrzeugdatendienst der Headunit. Details: [docs/STAND_B57.md](docs/STAND_B57.md).

**Erkennung des Motors** (der Benziner-Weg bleibt wie im Original):
1. Bekannte DDE-Kennung (F150 `0F 1F E8`, B57 im M550d) → Diesel mit allen B57-Werten.
2. Bekanntes MG1-Steuergerät → Benziner wie im Original.
3. Sonst die Kraftstoffart (OBD 01 51): Diesel → Standard-OBD, sonst Benziner-Weg wie im Original.
4. Lehnt ein unbekanntes Steuergerät auch 01 51 ab, bekommt es nur Standard-OBD, nie die MG1-Kennungen (die ein
   Diesel als andere Werte liest).

Bei einem anderen Diesel prüfen die Apps bei laufendem Motor, ob die B57-Kennungen plausible Werte liefern
(Drehmoment, Lambda, Öldruck, Ladedruck-Soll im üblichen Bereich, dreimal hintereinander). Nur dann werden sie genutzt,
sonst bleibt es bei Standard-OBD. Wie ein Auto erkannt wurde, zeigt die Steuergeräte-Abfrage in Motordiagnose
(„Erkannt als: …“).

Im Quelltext liegen außerdem die Vollbild-Varianten, Engine Owl (nur MG1) und Exhaust Owl (Abgasklappe, auf dem Diesel
gesperrt). Sie werden für den Diesel nicht gebaut und nicht installiert.

## Welche Autos

- **BMW mit NBT Evo (iDrive 5 oder 6) und breitem Bildschirm (1440×540)**, z. B. G30/G31, G11/G12, G01/G02.
- **Getestet:** G31 M550d, B57 mit vier Turbos (B57S), DDE `0F 1F E8`, Firmware Y22292I.
- **Wahrscheinlich gleich:** andere B57S bis etwa 2020 (X5/X6/X7 M50d, 750d), wenn ihre DDE dieselbe Kennung hat.
- **Ungetestet, Rückmeldung erwünscht:** andere B57 (530d, 540d, X5 30d/40d, Mildhybrid ab 2020) und B47: Standard-OBD
  sicher, die B57-Werte nur, wenn die Plausibilitätsprüfung sie annimmt. Benziner mit MG1 (B48, B58): wie im Original,
  mit der neuen Oberfläche, aber an keinem Benziner im Auto geprüft. Ältere Benziner mit MEVD17 werden nicht unterstützt.
- **Bitte melden:** Modell, Motor, Baujahr und die Zeilen „Motorsteuergerät …“ und „Erkannt als: …“ aus
  Motordiagnose → Optionen → Steuergeräte-Abfrage → Abfragen.
- xDrive-Status braucht xDrive und die 8-Gang-Automatik.
- Nicht passend: Fahrzeuge mit iDrive 7, schmale Bildschirme (800×480, 960×480).

Der Installer prüft Firmware, Framework-Bibliotheken und Bildschirm, bevor er etwas schreibt, und bricht bei einer
unbekannten Headunit ab.

## Bauen und installieren

Voraussetzungen: Docker, Python 3, ein ENET-Kabel und SSH auf der Headunit (z. B. mit dem
[Bavarian SSH Client](https://ssh.bavarian-aa.uk/); die Freigabe verfällt bei jedem Neustart der Headunit).

Einmalig den QNX-Compiler als Docker-Image bauen (ca. 30 Minuten):

```sh
git clone https://github.com/luka-dev/qnx65-armv7-toolchain
cd qnx65-armv7-toolchain && ./host-scripts/qnx-run.sh build 4.9
```

Dann im Projektordner, mit angeschlossenem Auto:

```sh
bash tools/owl_deploy.sh setup        # einmalig: Python-Umgebung für den SSH-Installer
bash tools/owl_deploy.sh fetch-libs   # BMWs Framework-Bibliotheken von der eigenen Headunit lesen (ändert nichts)
bash tools/owl_deploy.sh build        # Apps kompilieren
bash tools/owl_deploy.sh package      # App-Ordner unter build/package zusammenstellen
bash tools/owl_deploy.sh check        # Sicherheitsprüfung und Vorschau, schreibt nichts
bash tools/owl_deploy.sh install      # installieren
```

Danach iDrive neu starten: Lautstärkeknopf halten, bis der Bildschirm dunkel wird. Die Apps stehen unter
**Mein Fahrzeug**; das Kabel kann ab, die Apps lesen ohne es.

- Motordiagnose dazu: `bash tools/owl_deploy.sh install --apps TuningOwl`
- Eine App entfernen: `installer/.venv/bin/python installer/car_install.py --remove SportOwl`
- Andere Headunit-Adresse: `--head 169.254.x.x`; mehrere 169.254-Adapter am Rechner: `--bind <eigene 169.254-Adresse>`

Die BMW-Bibliotheken aus `fetch-libs` landen in `work/hu_libs/` und dürfen nicht weitergegeben werden; der Ordner ist
von Git ausgeschlossen. Mehr Details und Fehlerbehebung: [INSTALL.md](INSTALL.md).

## Fehlertexte

Fehlerspeicher zeigt die Fehlercodes. Die Beschreibungstexte gehören BMW und sind nicht Teil des Projekts. Wer BMWs
Werkstattsoftware hat, erzeugt sie mit `tools/gen_dtc_text.py` aus der eigenen Installation; die Sprache der Texte
richtet sich nach dieser Installation.

## Für Entwickler

- `src/`: Apps, Diagnose-Verbindung (HSFZ/UDS) und Datenschichten; `src/units_de.h` rechnet für die Anzeige in
  deutsche Einheiten um. `src/fullscreen/`: Vollbild-Renderer.
- `apps/<App>/`: Seitenlayout (XML), Manifest und Bilder. Bilder mit Text erzeugen die Skripte `tools/de_images_*.py`
  (brauchen Pillow und die Schrift Noto Sans, `--fonts DIR`).
- `tools/build_docker.sh`: ARM-Build im Docker-Image; `tools/owl_deploy.sh`: Bauen, Packen, Installieren.
- Tests: `bash tests/run_all.sh` prüft die Datenschichten gegen simulierte Steuergeräte, auch die Diesel-Erkennung
  (`tests/test_diesel_host.sh`). Kein Auto nötig.

## Lizenz und Herkunft

MIT, siehe `LICENSE`. Dieses Projekt ist eine angepasste Fassung von
[mygse/dds-owldrive-mg1](https://github.com/mygse/dds-owldrive-mg1); dessen Copyright-Hinweis steht, wie die
MIT-Lizenz es verlangt, unverändert in `LICENSE`. Übernommene Teile anderer Projekte behalten ihre Hinweise, siehe
`THIRD-PARTY-NOTICES.md` (u. a. die Diagnose-Verbindung aus dem MIT-lizenzierten
[ID6 Apps](https://github.com/inotbarnacle/ID6_apps_prerelease) von inotbarnacle). Der Compiler stammt aus
[luka-dev/qnx65-armv7-toolchain](https://github.com/luka-dev/qnx65-armv7-toolchain).

Kein Produkt der BMW AG und nicht von ihr unterstützt. Nutzung auf eigenes Risiko.
