# Changelog

Full-screen apps carry one version number (v2.xx, shown at the top right of every page). The menu-page apps carry
their own (v1.xx). Newest first.

**Tested on the car** means the development car (BMW G30, NBT Evo iDrive 6, MG1CS201) ran that build.
Everything marked **not yet tested on the car** passed the host tests only, or the host tests and the HMI emulator.

## Unreleased — B57 im Auto · tested on the car (G31 M550d, NBT Evo, Y22292I)

- **B57-DDE erkannt** an ihrer Kennung F150 `0F 1F E8` (sie lehnt OBD 01 51 ab); vorher falscher Ladedruck 1,62 bar.
- **Drehmoment** aus 22 48A5 (Rohwert × 7500 / 65535 − 2500 Nm; bis 14.12. 4FBC, zu niedrig: ohne Overboost-Spitze), **Lambda** aus 22 4AF4, **Raildruck** aus 01 6D, gefunden per
  Probefahrt-Aufzeichnung und Abgleich mit der Prüfstandskurve. Gilt nur für diese DDE; andere bleiben bei OBD.
- **Öltemperatur** aus dem Fahrzeugdatendienst der Headunit (Sportanzeigen Plus, Motorinstrumente, Motordiagnose).
- **Motordiagnose** mit eigenem Diesel-Modus statt der MG1-Kennungen; xDrive-Status bekommt das Motormoment.
- **Umlaute:** Latin-1 bestätigt; keine Nicht-ASCII-Zeichen mehr in printf-Formatvorlagen (snprintf der Headunit bricht
  dort ab). Neuer Test `tests/test_printf_latin1_host.sh`.
- Sportanzeigen Plus: Drehmomentskala bis 1000 Nm, „Drehmom.“, „Max. löschen“, „Öltemperatur“ ausgeschrieben.

## Unreleased — OEM-Namen, Diesel-Auswahl · not yet tested on the car

- Sichtbare Namen im BMW-Stil: Sportanzeigen Plus (Sport Owl), Motorinstrumente (Track Owl), xDrive-Status, Fehlerspeicher
  (Health Owl), Beschleunigungsmessung (Launch Owl), Motordiagnose (Tuning Owl). Ordner, Dateien und Plugin-Kennungen
  bleiben, damit Einstellungen und Menüplätze erhalten bleiben.
- `tools/owl_deploy.sh` baut und installiert nur noch die Menü-Seiten, die auf dem Diesel funktionieren; Motordiagnose
  wird mitgebaut und nur auf Wunsch installiert. Vollbild, Engine und Exhaust Owl bleiben im Quelltext.

## Unreleased — Deutsch · not yet tested on the car

- **Alle Apps auf Deutsch**, Menü-Seiten und Vollbild: Texte, Menüs, Bestätigungsdialoge und Bilder mit Text.
- **Deutsche Einheiten:** Ladedruck in bar (relativ), Leistung in PS, °C, Zündwinkel in °KW, Drehzahl in 1/min,
  Lambda statt AFR, Dezimalkomma. Die Datenschichten rechnen intern unverändert; umgerechnet wird in der Anzeige
  (`src/units_de.h`). Neue Skalen: Sport-Balken 2,0 / 2,5 / 3,0 bar (Vollbild 2,5 / 3,0 / 4,0) und bis 1400 PS.
  Track Owl: Rotbereich und Schaltpunkt ab 4500 1/min, Raildruck bis 2500 bar.
- **Vollbild-Schrift mit Umlauten** (`tools/fs_font_umlauts.py`).
- **DDS-Logo entfernt** (Bild 59990 und `fs_img_logo.c`); der App-Name steht am linken Rand.
- Launch Owl: km/h-Messungen zuerst und als Standard.

## Unreleased — diesel (B57, M550d) · not yet tested on the car

- **Sport Owl and Track Owl on a diesel.** When the engine unit reports diesel fuel (OBD 01 51), both apps read
  standard OBD instead of the MG1 identifiers, which a diesel unit (Bosch DDE) does not know: engine speed 01 0C,
  torque 01 62 against the reference torque 01 63, engine oil temperature 01 5C, rail pressure 01 23, and boost
  from 01 70 (else 01 87, else 01 0B) against the ambient pressure 01 33. Track Owl stops asking for ignition
  timing and fuel trims, which a diesel does not have. The lateral g of Sport Owl stays empty on a diesel; the
  longitudinal g comes from the speed change.
- **No MG1 identifiers are sent to a diesel unit.** A DDE uses some of them for other values, so they could show
  a plausible wrong number. Track Owl no longer asks the engine unit for oil pressure or gearbox temperature on a
  diesel; xDrive Owl takes the engine torque from OBD (01 62 x 01 63) and the gear from the gearbox only.
- **Exhaust Owl sends its flap command (2F 60 FD) only to an MG1 unit in the list.** On a diesel, or on any engine
  unit that is not in the list, it sends nothing: another unit could move a different part with that command.
- **DID probe (Tuning Owl)** also lists these OBD values, so one press of Probe shows what a diesel unit answers.
- Engine Owl and Tuning Owl read MG1 identifiers only: do not install them on a diesel.
- Petrol (MG1) cars read exactly as before.

## v2.34 — 2026-12-13 · not yet tested on the car

- **Track Owl (menu page) has a new look: instrument tapes.** One engine speed tape runs across the top and
  seven value tapes stand below it. The scale moves behind a fixed window that shows the number, like the
  tapes of an aircraft display. You still choose what each of the seven shows (Configure gauges) from the same
  17 values. The eight tiles are gone.
- **Cold and hot at a glance.** A window turns blue while a temperature is below its working range and red
  above it: engine oil 70 to 125 °C, coolant 70 to 115 °C, gearbox oil 60 to 110 °C. The engine speed window
  turns red above 6500 rpm.
- **Six frame colours:** Amber, Green, Cyan, Magenta, Purple, White. Red, orange and blue are no longer
  offered because they now carry a meaning. The colour is now remembered (before, it went back to the first
  colour at every start). The gauge choice starts fresh with this version.
- The moving numbers use a head-unit function this project has not used before. It works in the HMI
  emulator; on a real head unit it is unproven. If the numbers on the tapes stay still or the page feels
  slow, please open an issue with your software version.
- The full-screen Track Owl and the other apps are unchanged and only carry the new version number.
- Installer: the link test uses a randomly named temporary file on the head unit (hardening of the v2.33 test).

## v2.33 — 2026-12-12 · installer only

- **The installer's cable-free link test reported "Permission denied" and "tunnel did not come up" on cars where
  every app read fine** (issues #1 and #2). It tried to start a file that has no right to be run on the head unit.
  The test now first reads the link's own log: if an app has opened the link, that record is the answer. Only
  when there is no log does it start a temporary copy of the test program, and if even that cannot be started it
  says "not tested" instead of claiming the link is down.
- The apps are unchanged and still show v2.32.

## v2.32 — 2026-12-12 · not yet tested on the car

- **Track Owl (menu page): the Change buttons on the Configure gauges page did nothing** (reported in issue #1).
  Their internal action numbers were the same as the numbers of the eight value texts, so the head unit never
  called them. Reproduced and checked in the HMI emulator. The full-screen Track Owl was not affected.
- No change in the other apps; the full-screen apps only carry the new version number.

## v2.31 — 2026-12-10 · not yet tested on the car

- **One boost reading in every app.** Track Owl and Engine Owl showed the intake manifold pressure (a vacuum
  value at idle) against a fixed outside pressure, while Sport Owl and Tuning Owl showed the charge pressure
  before the throttle against the measured outside pressure. All four now use the second: about zero at idle,
  rising with boost, and the same number in every app.

## v2.30 — 2026-12-10 · not yet tested on the car

- **A live page could lose every value for a few seconds and then get them back one by one** (seen on the
  development car in Track Owl a few minutes after a cold start; the same rule was in Tuning, Sport, Engine and
  Launch Owl). Cause: when no read had succeeded for 4 seconds the app dropped the link and connected again, and
  the page showed nothing meanwhile, although the cable-free link itself was still answering. The apps now keep
  the link as long as it answers and reconnect only when nothing at all arrives for 4 seconds, or when no read
  has succeeded for 20 seconds.

## v2.29 — 2026-12-09 · not yet tested on the car

- **xDrive Owl: the rear-wheel drive switch no longer needs the ENET cable.** The cable-free link now lets exactly
  one write through: the drive-mode command to the stability control unit. Every other write to a unit other than
  the engine unit is still refused. Same rules as before: it asks first and works only when the car stands in Park.
- xDrive Owl (full screen): pressing Confirm while the car moves now says at once that the switch only works when
  stationary and in Park. On the car with v2.28 the page could drop back to BMW's own page there and the controller
  stopped responding; stopping the live reader no longer waits for a whole round of reads, which is the suspected
  cause.
- Health Owl: the unit at address 0x2C is named PDC (parking sensors) and the unit at 0x61 ATM (telematics); they
  were labelled PMA and TEL. The faults of the selected unit are listed while a scan is still running.

## v2.28 — 2026-12-09 · tested on the car

- **Health Owl could miss the faults of every unit except the engine unit** (v2.20 to v2.27, seen on the development
  car). Cause: the cable-free link gave the late answer of an unanswered request to the next request. A unit the car
  does not have, asked early in the scan, could therefore knock out or mix up the units after it. The link now drops
  such late answers, and fault-memory reads wait longer for a unit before moving on.
- Health Owl asks the units every car has first and the V8-only second engine unit last. A unit is only remembered as
  "not fitted" after two silent scans, and a unit that answers with a refusal is kept.
- The same link fault may be behind values going blank now and then in the live apps.

## v2.27 — 2026-12-08 · tested on the car (Sport Owl; xDrive Owl after a switch not yet)

- A value that normally answers is no longer left blank for 30 seconds after two failed reads in a row; it is asked
  again after 1.5 seconds. This should stop Sport Owl losing torque and power now and then, and xDrive Owl's values
  staying blank right after a switch. Both were seen on the car with v2.25.

## v2.26 — 2026-12-08 · tested on the car

- Track Owl: engine oil temperature can be chosen for a gauge ("OIL TEMP"), in both versions.

## v2.25 — 2026-12-08 · tested on the car

- xDrive Owl: the rear-wheel drive switch works on the car. The request is repeated when the stability-control unit
  answers "busy".
- Sport Owl: the bars start at 40 psi, 700 Nm and 600 hp, and still grow when the car shows more.

## v2.24 — 2026-12-08 · tested on the car

- xDrive Owl: the Park check now matches what the development car's gearbox unit reports. Before, the switch always
  answered "Needs the car stationary and in Park". The engine unit has to confirm Park as well.

## v2.23 — 2026-12-07 · tested on the car 2026-12-08

- Installer: a Windows program that needs no Python (see the release page), and an [installation guide](INSTALL.md).
- Touch in the full-screen apps: the keys at the bottom can be tapped. The key row is now centred and every key keeps
  its place and width on all pages of an app. The controller works as before.

## v2.22 — 2026-12-07 · tested on the car 2026-12-08

- One Tuning Owl for three, four, six and eight cylinders. The knock page shows the cylinders in two columns, half
  in each, and leaves out cylinders the engine does not have.
- V8 engines (S63, N63) are recognised by the engine unit's identification. They have two engine units, one per
  bank; Tuning Owl reads the knock values of cylinders 5-8 from the second one. This comes from BMW's files only: no
  V8 car has run it yet. If you own an F90 M5, M550i or 750i with iDrive 6, a photo of the probe page would help.
- Menu-page Tuning Owl v1.12.

## v2.21 — 2026-12-07 · tested on the car 2026-12-08

- Sport Owl, Engine Owl and Track Owl ask for several values in one request from the second round on. A round needs
  2-3 requests instead of 6-9, so the values refresh faster. The first round, and every round after a refusal by the
  engine unit, uses single requests as before.
- Engine Owl no longer sends a request the engine unit refuses.
- Tuning Owl probe page: four more lines that show whether the engine unit accepts grouped requests, with the time
  each one took.
- Health Owl menu page: the status line names the two scans.
- Menu-page apps: Health, Tuning, Sport and Track Owl v1.11.

## v2.20 — 2026-12-07 · tested on the car 2026-12-08

- Health Owl: **Primary scan** (the twelve main control units: engine, second engine unit, gearbox, stability
  control, body, airbag, steering, transfer case, instrument cluster, gateway, gear selector, high-voltage battery)
  and **Full scan** (all 76 addresses BMW lists for these cars). The units a full scan finds are remembered.

## v2.19 — 2026-12-07 · tested on the car 2026-12-08

- A request that fails twice in a row is skipped for 30 seconds, so one unanswered request cannot slow down the
  shared cable-free link round after round.

## v2.18 — 2026-12-06 · tested on the car 2026-12-08

- The cable-free link is opened once, about 12 seconds after iDrive starts, and stays open. An app only attaches to
  it, which shortens the wait for the first values.
- Probe page shows the time of every request.
- Sport Owl: peak marks are dimmed while a value is not live.

## v2.17 — 2026-12-06 · tested on the car 2026-12-08

- Every app tries the cable-free link first. The cable port is used only if the link fails. (The xDrive switch still
  needs the cable.)
- Menu-page apps no longer read in the background from iDrive start. An app reads only while its page is open and
  stops when you leave, so apps do not hold each other up.
- Tuning Owl: SPEED key with four refresh modes and the measured refresh rate on the live page.

## v2.16 — 2026-12-06 · tested on the car 2026-12-08

- Other MG1 engine units are recognised by their identification (B38, B48, B58, first and second generation). The
  cylinder count follows the engine. Units checked only in BMW's files show a notice.
- Sport Owl: boost bar ends at 25 psi and grows to 35 and 50 psi when needed. The menu-page scales grow the same way.
- Engine Owl: the rev ring grows from 7000 to 8000 and 9000 rpm.
- Full-screen apps take the screen size from the installer instead of assuming 1440 x 540.

## v2.10 to v2.15 — 2026-12-04 and 2026-12-05 · v2.10 tested on the car

- Oil temperature and oil pressure are read as plain values. The dashes seen on the first test are gone (confirmed
  on the car).
- Gearbox temperature ignores empty answers (the -40 C of the first test).
- Sport Owl g-meter reads acceleration from the engine unit instead of deriving it from road speed.
- xDrive Owl: zero torque on overrun, AWD / RWD keys with a confirm step (needs the ENET cable).
- Engine Owl: boost in psi or bar, power in hp.
- Full-screen apps open when the page is entered, not on the menu preview.
- Installer: step-by-step browser installer, backup before every change, demo mode.

## v2.07 to v2.09 — 2026-12-04 · tested on the car

- First test on the car. Six full-screen apps and the menu-page apps read without a cable.
- DDS Performance wordmark on every page.

## v2.00 to v2.06 — 2026-12-02 and 2026-12-03

- First full-screen versions of Tuning, Health, xDrive, Sport, Track and Engine Owl beside the menu-page apps.
- Tuning Owl: Knock page, Customise page, probe page. Health Owl: Vehicle info page. Track and Engine Owl: Configure
  page and colour key. xDrive Owl: driveline picture with live torque per axle.

## v1.00 — 2026-12-02

- Menu-page apps as the starting point: Health, Tuning, xDrive, Sport, Track, Exhaust and Launch Owl, with the
  cable-free link.
