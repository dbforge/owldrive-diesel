# Installation

Die Apps werden auf dem eigenen Rechner gebaut und per SSH über das ENET-Kabel auf die Headunit kopiert. Das Kabel
braucht man nur zum Installieren; danach lesen die Apps das Auto ohne Kabel.

Inhalt: [Was du brauchst](#was-du-brauchst) · [Einmalig einrichten](#einmalig-einrichten) ·
[Bauen und installieren](#bauen-und-installieren) · [Nach der Installation](#nach-der-installation) ·
[Weitere Befehle](#weitere-befehle) · [Wenn etwas nicht klappt](#wenn-etwas-nicht-klappt)

## Was du brauchst

- Einen BMW mit NBT-Evo-Headunit (iDrive 5 oder 6) und breitem Bildschirm, siehe [Welche Autos](README.md#welche-autos).
- Ein **ENET-Kabel** (OBD auf Netzwerkstecker) und einen Rechner mit Netzwerkanschluss oder Adapter.
- **SSH auf der Headunit freigeschaltet**, z. B. mit dem [Bavarian SSH Client](https://ssh.bavarian-aa.uk/). Die
  Freigabe verfällt bei jedem Neustart der Headunit, also direkt vor dem Installieren freischalten.
- **Docker** und **Python 3** (getestet mit 3.11) auf dem Rechner. macOS und Linux gehen direkt; unter Windows in WSL.

Vor dem Start: Auto parken, iDrive aufwecken, Kabel in die OBD-Buchse und in den Rechner stecken.

## Einmalig einrichten

Den QNX-Compiler als Docker-Image bauen (ca. 30 Minuten):

```sh
git clone https://github.com/luka-dev/qnx65-armv7-toolchain
cd qnx65-armv7-toolchain && ./host-scripts/qnx-run.sh build 4.9
```

Dann im Projektordner die Python-Umgebung für den Installer anlegen:

```sh
bash tools/owl_deploy.sh setup
```

## Bauen und installieren

```sh
bash tools/owl_deploy.sh fetch-libs   # BMWs Framework-Bibliotheken von der Headunit lesen (ändert nichts)
bash tools/owl_deploy.sh build        # Apps kompilieren
bash tools/owl_deploy.sh package      # App-Ordner unter build/package zusammenstellen
bash tools/owl_deploy.sh check        # Sicherheitsprüfung und Vorschau, schreibt nichts
bash tools/owl_deploy.sh install      # installieren
```

**fetch-libs** kopiert `libAppFramework.A.so`, `libCoreFramework.A.so` und, wenn auffindbar, `libscreen.so.1` nach
`work/hu_libs/`. Gegen diese Bibliotheken wird gebaut, damit die Apps genau zu deiner Headunit passen. Sie gehören BMW,
dürfen nicht weitergegeben werden und sind von Git ausgeschlossen. `fetch-libs` meldet auch, ob die Firmware in der
Liste bekannter NBT-Evo-Versionen steht.

**package** verweigert, solange die Bibliotheken fehlen oder die Apps älter sind als sie. So landet kein Build mit
Platzhalter-Bibliotheken im Auto.

**check** und **install** verbinden sich einmal per SSH und

1. prüfen die Headunit: QNX 6.5, Firmware, Framework-Bibliotheken und Bildschirm. Bei einer unbekannten Headunit wird
   abgebrochen, ohne etwas zu ändern;
2. zeigen, was auf der Headunit liegt, auch Apps anderer Herkunft, und welche Menüplätze belegt sind;
3. sichern Apps, die ersetzt oder entfernt werden, nach `work/hu_backups/`;
4. kopieren jede Datei und lesen sie zur Kontrolle zurück.

`check` macht nur Schritt 1 und 2 und schreibt nichts.

Installiert werden die Menü-Seiten Sportanzeigen Plus, Motorinstrumente, xDrive-Status, Fehlerspeicher und
Beschleunigungsmessung (Ordner SportOwl, TrackOwl, XDriveOwl, HealthOwl, LaunchOwl).

## Nach der Installation

1. iDrive neu starten: Lautstärkeknopf halten, bis der Bildschirm dunkel wird.
2. Die Apps stehen unter **Mein Fahrzeug**.
3. Kabel abziehen. Die Apps lesen ohne Kabel.

Beim ersten Mal lohnt sich die **Steuergeräte-Abfrage**: `bash tools/owl_deploy.sh install --apps TuningOwl`
installiert Motordiagnose. Dort **Steuergeräte-Abfrage** öffnen und **Abfragen** drücken; die Seiten zeigen, ob dein
Motorsteuergerät als Diesel erkannt wird und welche Werte es liefert. Danach kann Motordiagnose wieder weg (siehe
unten).

## Weitere Befehle

| Was | Befehl |
|---|---|
| Nur bestimmte Apps | `bash tools/owl_deploy.sh install --apps SportOwl,TrackOwl` |
| Eine App entfernen | `installer/.venv/bin/python installer/car_install.py --remove TuningOwl` |
| Gesicherte App zurückspielen | `installer/.venv/bin/python installer/car_install.py --restore work/hu_backups/<Datum>/<App>` |
| Andere Headunit-Adresse | `--head 169.254.x.x` an `fetch-libs`, `check` oder `install` anhängen |
| Mehrere 169.254-Adapter am Rechner | `--bind <eigene 169.254-Adresse>` |
| Menüplatz ändern | `--slot SportOwl=140` |
| Test der kabellosen Verbindung (nur lesen) | `installer/.venv/bin/python installer/car_install.py --probe` |
| Protokoll der Verbindung holen | `installer/.venv/bin/python installer/car_install.py --bridge-log` |
| Alles in einem Rutsch | `bash tools/owl_deploy.sh all` (fetch-libs, build, package, install) |

## Wenn etwas nicht klappt

| Was du siehst | Was zu tun ist |
|---|---|
| „could not reach 169.254.199.99:22“ | Kabel drin, iDrive wach, SSH seit dem letzten Neustart der Headunit freigeschaltet? Andere Adresse mit `--head`. Mehrere Netzwerkadapter: `--bind`. |
| Der Bavarian SSH Client bleibt bei „Opening the debug gate“ hängen | Programm schließen und als Administrator neu starten. |
| „Docker image … missing“ | Das Compiler-Image einmalig bauen, siehe [Einmalig einrichten](#einmalig-einrichten). |
| „No framework libraries in work/hu_libs“ | Zuerst `fetch-libs`, dann `build`. |
| Die Headunit wird von der Prüfung abgelehnt | Sie passt nicht zu den Bibliotheken, für die die Apps geprüft wurden. Nichts wurde geändert. Bei einer anderen bekannten NBT-Evo-Version geht es bewusst mit `--allow-other-framework`. |
| Eine App erscheint nicht unter Mein Fahrzeug | iDrive noch einmal neu starten. Belegen zwei Apps denselben Menüplatz, lädt nur eine; `check` zeigt die Plätze. |
| pip-Fehler bei `setup` | Python ist vermutlich zu neu für die festgelegten Bibliotheken. Python 3.11 verwenden. |

Der Installer spricht nur mit deinem Rechner und der Headunit; nichts geht ins Internet.
