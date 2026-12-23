#!/usr/bin/env python3
"""Installation guide as PDF (German), for the test phase with OwlDrive-Installer.exe (2026-12-23).

  python install_guide_pdf.py <folder with fonts and pictures> <output.pdf>

The folder holds DejaVuSans.ttf, DejaVuSans-Bold.ttf, DejaVuSansMono.ttf (free fonts), gui.png (the installer
window) and, optional, mi.jpg / md.jpg (photos of Motorinstrumente / Motordiagnose in the car). Needs reportlab.
"""
import os
import sys

from reportlab.lib import colors
from reportlab.lib.enums import TA_LEFT
from reportlab.lib.pagesizes import A4
from reportlab.lib.styles import ParagraphStyle
from reportlab.lib.units import mm
from reportlab.pdfbase import pdfmetrics
from reportlab.pdfbase.ttfonts import TTFont
from reportlab.platypus import (Image, KeepTogether, ListFlowable, ListItem, PageBreak, Paragraph, SimpleDocTemplate,
                                Spacer, Table, TableStyle)

SRC, OUT = sys.argv[1], sys.argv[2]
pdfmetrics.registerFont(TTFont("Sans", os.path.join(SRC, "DejaVuSans.ttf")))
pdfmetrics.registerFont(TTFont("Sans-Bold", os.path.join(SRC, "DejaVuSans-Bold.ttf")))
pdfmetrics.registerFont(TTFont("Mono", os.path.join(SRC, "DejaVuSansMono.ttf")))
from reportlab.pdfbase.pdfmetrics import registerFontFamily
registerFontFamily("Sans", normal="Sans", bold="Sans-Bold", italic="Sans", boldItalic="Sans-Bold")

INK = colors.HexColor("#1d2327")
GREY = colors.HexColor("#5f6b73")
ACCENT = colors.HexColor("#1c69d4")          # BMW-like blue for headings only
LIGHT = colors.HexColor("#eef2f5")
WARN = colors.HexColor("#fff4e5")
WARN_LINE = colors.HexColor("#e8a33d")

body = ParagraphStyle("body", fontName="Sans", fontSize=10, leading=14.5, textColor=INK, spaceAfter=6, alignment=TA_LEFT)
small = ParagraphStyle("small", parent=body, fontSize=8.5, leading=12, textColor=GREY)
h1 = ParagraphStyle("h1", parent=body, fontName="Sans-Bold", fontSize=22, leading=27, spaceAfter=4)
sub = ParagraphStyle("sub", parent=body, fontSize=11.5, leading=16, textColor=GREY, spaceAfter=14)
h2 = ParagraphStyle("h2", parent=body, fontName="Sans-Bold", fontSize=14, leading=18, textColor=ACCENT, spaceBefore=10,
                    spaceAfter=6)
h3 = ParagraphStyle("h3", parent=body, fontName="Sans-Bold", fontSize=11, leading=15, spaceBefore=6, spaceAfter=3)
cell = ParagraphStyle("cell", parent=body, fontSize=9, leading=12.5, spaceAfter=0)
cellb = ParagraphStyle("cellb", parent=cell, fontName="Sans-Bold")
caption = ParagraphStyle("cap", parent=small, spaceBefore=2, spaceAfter=10)
code = ParagraphStyle("code", parent=body, fontName="Mono", fontSize=8.5, leading=12)

W = A4[0] - 40 * mm


def P(t, s=body):
    return Paragraph(t, s)


def steps(items):
    return ListFlowable([ListItem(P(t), leftIndent=14, value=i + 1) for i, t in enumerate(items)],
                        bulletType="1", bulletFontName="Sans-Bold", bulletFontSize=10, leftIndent=16)


def bullets(items):
    return ListFlowable([ListItem(P(t), leftIndent=12) for t in items], bulletType="bullet", start="•",
                        bulletFontSize=10, leftIndent=14)


def table(rows, widths, head=True):
    data = [[P(c, cellb if (head and r == 0) else cell) for c in row] for r, row in enumerate(rows)]
    t = Table(data, colWidths=widths, repeatRows=1 if head else 0)
    st = [("VALIGN", (0, 0), (-1, -1), "TOP"), ("LINEBELOW", (0, 0), (-1, -1), 0.4, colors.HexColor("#d5dbe0")),
          ("TOPPADDING", (0, 0), (-1, -1), 4), ("BOTTOMPADDING", (0, 0), (-1, -1), 4),
          ("LEFTPADDING", (0, 0), (-1, -1), 5), ("RIGHTPADDING", (0, 0), (-1, -1), 5)]
    if head:
        st += [("BACKGROUND", (0, 0), (-1, 0), LIGHT)]
    t.setStyle(TableStyle(st))
    return t


def note(t, warn=False):
    tb = Table([[P(t, cell)]], colWidths=[W])
    tb.setStyle(TableStyle([("BACKGROUND", (0, 0), (-1, -1), WARN if warn else LIGHT),
                            ("LINEBEFORE", (0, 0), (0, -1), 3, WARN_LINE if warn else ACCENT),
                            ("LEFTPADDING", (0, 0), (-1, -1), 9), ("RIGHTPADDING", (0, 0), (-1, -1), 9),
                            ("TOPPADDING", (0, 0), (-1, -1), 6), ("BOTTOMPADDING", (0, 0), (-1, -1), 6)]))
    return KeepTogether([tb, Spacer(1, 8)])


def picture(name, width, text):
    p = os.path.join(SRC, name)
    if not os.path.exists(p):
        return []
    from PIL import Image as PI
    w, h = PI.open(p).size
    return [KeepTogether([Image(p, width=width, height=width * h / w), P(text, caption)])]


def footer(c, doc):
    c.saveState()
    c.setFont("Sans", 8)
    c.setFillColor(GREY)
    c.drawString(20 * mm, 12 * mm, "OwlDrive Diesel - Installationsanleitung, Stand 23.12.2026 (Testphase)")
    c.drawRightString(A4[0] - 20 * mm, 12 * mm, "Seite %d" % doc.page)
    c.restoreState()


s = []
# ---------------------------------------------------------------- 1. title, overview
s += [P("OwlDrive Diesel", h1),
      P("Installationsanleitung für die Testphase: zusätzliche Anzeigen unter „Mein Fahrzeug“ für BMW mit NBT Evo "
        "(iDrive 5/6), angepasst an Dieselmotoren", sub)]
s += [P("Worum es geht", h2),
      P("OwlDrive Diesel bringt sechs Seiten in das Menü <b>Mein Fahrzeug</b> deines iDrive: Live-Werte des Motors, "
        "xDrive-Verteilung, Fehlerspeicher und eine Beschleunigungsmessung, auf Deutsch, mit deutschen Einheiten und im "
        "normalen iDrive-Aussehen. Die Apps laufen in der Headunit selbst und lesen das Auto ohne Kabel. Das "
        "ENET-Kabel brauchst du nur zum Installieren."),
      table([["App im Menü", "Was sie zeigt"],
             ["Sportanzeigen Plus", "Ladedruck, Öltemperatur, Drehmoment, Leistung, g-Kreis (längs und quer), Gang"],
             ["Motorinstrumente", "Drehzahl und sechs frei wählbare Werte, z. B. Öldruck, Getriebeöl, Raildruck"],
             ["Motordiagnose", "Tabelle mit Ist, Min, Max (und Soll beim Ladedruck); Steuergeräte-Abfrage im "
                               "Optionen-Menü"],
             ["xDrive-Status", "Momentverteilung vorn/hinten live; Hinterradantrieb auf Knopfdruck (nur im Stand)"],
             ["Fehlerspeicher", "Fehler aller Steuergeräte lesen (Schnelltest oder Volltest), löscht nichts"],
             ["Beschleunigungsmessung", "0-100 km/h und 100-200 km/h mit Bestzeiten"]],
            [46 * mm, W - 46 * mm]),
      Spacer(1, 8),
      note("<b>Was die Apps tun dürfen:</b> Sie lesen nur. Die einzige Ausnahme ist der Knopf „Hinterradantrieb“ in "
           "xDrive-Status: Er wirkt nur im Stand in P, nach Bestätigung, und nur bis zum nächsten Zündungswechsel (auf dem M550d noch ungetestet). "
           "Es wird nichts codiert oder geflasht. Der Installer sichert jede App, die er ersetzt, und alles lässt sich "
           "wieder entfernen.")]

# ---------------------------------------------------------------- 2. which cars
s += [P("Für welche Autos", h2),
      table([["Stand", "Fahrzeuge"],
             ["Getestet", "G31 M550d (B57 mit vier Turbos), iDrive-Software Y22292I"],
             ["Wahrscheinlich gleich", "andere B57 mit vier Turbos bis etwa 2020: X5/X6/X7 M50d, 750d (wenn das "
                                       "Motorsteuergerät dieselbe Kennung hat)"],
             ["Ungetestet", "andere B57 (530d, 540d, X5 30d/40d, Mildhybrid ab 2020) und B47: Standardwerte sicher, die "
                            "Zusatzwerte (Drehmoment, Öldruck, Gang …) nur, wenn die Apps sie bei laufendem Motor als "
                            "plausibel erkennen. Benziner mit MG1-Steuergerät (B48, B58): wie im Original"],
             ["Passt nicht", "iDrive 7, schmale Bildschirme (8,8 Zoll mit 800×480 oder 960×480), Benziner mit älterem "
                             "MEVD17-Steuergerät"]],
            [38 * mm, W - 38 * mm]),
      Spacer(1, 4),
      P("Der Installer prüft die Headunit selbst und bricht ab, bevor er etwas schreibt, wenn sie nicht passt.", small)]

# ---------------------------------------------------------------- 3. what you need
s += [KeepTogether([P("Was du brauchst", h2),
      bullets(["Einen <b>Windows-PC</b> (Windows 10 oder 11) mit Netzwerkanschluss oder USB-Netzwerkadapter.",
               "Ein <b>ENET-Kabel</b> (OBD-Stecker auf Netzwerkstecker), wie es auch E-Sys oder BimmerCode nutzen.",
               "Den <b>Bavarian SSH Client</b>, um SSH auf der Headunit freizuschalten.",
               "Die Datei <b>OwlDrive-Installer.exe</b> (Link im Forumsbeitrag). Python, Docker oder andere Programme "
               "brauchst du nicht.",
               "Etwa <b>15 Minuten</b>. Bei längerem Arbeiten mit Zündung an ein Batterieladegerät anschließen."]),
      ])]

# ---------------------------------------------------------------- 4. install
s += [P("Schritt 1: Auto und PC vorbereiten", h2),
      steps(["Auto abstellen, Parkbremse, Wählhebel auf P.",
             "Zündung einschalten (Start-Knopf ohne Bremse drücken) und das iDrive aufwecken, bis das Menü zu sehen ist.",
             "ENET-Kabel in die OBD-Buchse (Fahrerfußraum links) und in den PC stecken.",
             "Am PC muss der Netzwerkadapter die Adresse automatisch beziehen (Standard). Nach etwa einer Minute hat er "
             "eine Adresse 169.254.x.x."])]
s += [P("Schritt 2: SSH freischalten", h2),
      steps(["Den Bavarian SSH Client starten und SSH für die Headunit freischalten (Anleitung auf der Seite des "
             "Programms).",
             "Die Freigabe gilt nur bis zum nächsten Neustart des iDrive. Wird es neu gestartet, vor dem nächsten "
             "Installieren wieder freischalten."]),
      note("Bleibt der Bavarian SSH Client bei „Opening the debug gate“ hängen: Programm schließen und mit Rechtsklick "
           "„Als Administrator ausführen“.")]
s += [P("Schritt 3: Installer starten und prüfen", h2),
      steps(["<b>OwlDrive-Installer.exe</b> doppelklicken. Das Programm ist nicht signiert, deshalb warnt Windows "
             "eventuell („Der Computer wurde durch Windows geschützt“): auf <b>Weitere Informationen</b>, dann "
             "<b>Trotzdem ausführen</b>. Der erste Start kann bis zu einer Minute dauern.",
             "<b>Verbinden und prüfen</b> drücken. Der Installer meldet sich an der Headunit an, prüft iDrive-Software, "
             "Bildschirm und die vorhandenen Apps und zeigt alles im Protokollfeld. <b>Dabei wird nichts verändert.</b>",
             "Erscheint „Verbindung und Prüfung in Ordnung“, weiter mit Schritt 4."])]
s += picture("gui.png", W * 0.86, "Das Installer-Fenster. Oben die Vorbereitung, links die Apps, darunter die Knöpfe "
                                  "und das Protokoll.")
s += [note("<b>Meldung „andere iDrive-Softwareversion“:</b> Deine Headunit hat eine bekannte NBT-Evo-Version, mit der "
           "die Apps aber noch nicht getestet sind. Wer es ausprobieren möchte, setzt das Häkchen <b>Andere bekannte "
           "iDrive-Version erlauben</b> und prüft noch einmal. Bitte dann im Forum melden, ob es läuft.", warn=True)]
s += [P("Schritt 4: Installieren", h2),
      steps(["Bei <b>Apps</b> die gewünschten Seiten anhaken (Standard: alle sechs).",
             "<b>Installieren</b> drücken und bestätigen. Der Installer kopiert jede Datei und liest sie zur Kontrolle "
             "zurück. Das dauert etwa eine Minute.",
             "Bei „Fertig: installiert und geprüft“ das <b>iDrive neu starten</b>: den Lautstärkeknopf gedrückt "
             "halten, bis der Bildschirm dunkel wird (etwa 10 Sekunden). Er startet von selbst neu.",
             "Die Apps stehen jetzt unter <b>Mein Fahrzeug</b>. Das Kabel kann ab."]),
      PageBreak()]

# ---------------------------------------------------------------- 5. first steps
s += [P("Erste Schritte", h2),
      bullets(["<b>Motorinstrumente:</b> Über die Zeilen unten lassen sich die sechs Werte durchschalten. Die Auswahl "
               "bleibt gespeichert.",
               "<b>Motordiagnose:</b> Ist, Min und Max seit dem Öffnen; „Min/Max löschen“ setzt zurück. Über die "
               "<b>Optionstaste</b> am Controller gibt es „Steuergeräte-Abfrage“ und „Zeilen anpassen“.",
               "<b>Sportanzeigen Plus:</b> Der Punkt im g-Kreis wandert dahin, wohin es dich drückt: beim Beschleunigen "
               "nach unten, in der Linkskurve nach rechts. Die Werte kommen direkt aus den Sensoren des Autos.",
               "Werte mit „--“ liefert dein Auto (noch) nicht oder nicht in diesem Moment, z. B. bei ausgeschaltetem "
               "Motor."]),
      note("Bitte die Apps nicht während der Fahrt bedienen. Beschleunigungsmessungen nur dort, wo es erlaubt und "
           "sicher ist.", warn=True)]
s += picture("mi.jpg", W, "Motorinstrumente im G31 M550d (Leerlauf, warm; Foto vom 22.12., inzwischen reicht die Skala beim M550d bis 6000).")
s += picture("md.jpg", W, "Motordiagnose: Ist, Min, Max je Wert.")

# ---------------------------------------------------------------- 6. report
s += [KeepTogether([P("Rückmeldung für die Testphase", h2),
      P("Damit dein Auto in die Liste kommt, brauche ich zwei Zeilen aus der Steuergeräte-Abfrage:"),
      steps(["Motor starten.",
             "<b>Motordiagnose</b> öffnen, <b>Optionstaste</b> am Controller drücken, <b>Steuergeräte-Abfrage</b> "
             "wählen, dann <b>Abfragen</b>.",
             "Die Zeilen <b>„Motorsteuergerät …“</b> und <b>„Erkannt als: …“</b> abfotografieren."]),
      P("Dazu bitte: Modell, Motor, Baujahr, iDrive-Software (steht im Installer-Protokoll unter „firmware“) und kurz, "
        "was funktioniert und was nicht. Fotos der Seiten helfen sehr. Wenn etwas schiefging: im Installer "
        "<b>Protokoll speichern</b> und die Datei mitschicken.")])]

# ---------------------------------------------------------------- 7. remove / restore / update
s += [P("Entfernen, Zurückspielen, Aktualisieren", h2),
      table([["Was", "So geht's"],
             ["Apps entfernen", "Schritt 1 bis 3, dann die Apps anhaken und <b>Ausgewählte entfernen</b>. Danach iDrive "
                                "neu starten."],
             ["Sicherung zurückspielen", "Ersetzt der Installer eine andere App gleichen Namens, sichert er sie vorher "
                                         "unter <b>Dokumente\\OwlDrive-Backups\\&lt;Datum&gt;</b>. Mit <b>Sicherung "
                                         "zurückspielen…</b> den Ordner der App wählen."],
             ["Neue Version", "Einfach mit dem neuen Installer noch einmal installieren."]],
            [42 * mm, W - 42 * mm]),
      Spacer(1, 6)]

# ---------------------------------------------------------------- 8. trouble
s += [P("Wenn etwas nicht klappt", h2),
      table([["Was du siehst", "Was zu tun ist"],
             ["„Keine Verbindung zur Headunit“", "Kabel drin, Zündung an, iDrive wach? SSH seit dem letzten "
                                                  "iDrive-Neustart freigeschaltet? Eine Minute nach dem Einstecken "
                                                  "warten."],
             ["Verbindung klappt nur manchmal", "Der PC hat mehrere Netzwerkadapter (WLAN, VPN, virtuelle Adapter). "
                                                "Unter <b>Erweitert</b> die eigene 169.254-Adresse des ENET-Adapters "
                                                "eintragen (Windows: Einstellungen, Netzwerk, Ethernet, IPv4-Adresse)."],
             ["„andere iDrive-Softwareversion“", "Siehe Schritt 3: Häkchen setzen, wenn du testen möchtest."],
             ["„kein bekanntes NBT Evo“ oder „schmaler Bildschirm“", "Die Headunit passt nicht. Es wurde nichts "
                                                                       "verändert."],
             ["„Menüplatz belegt“", "Eine andere App nutzt denselben Platz im Menü. Sie entfernen oder unsere App "
                                     "weglassen; Details im Protokoll."],
             ["App erscheint nicht unter Mein Fahrzeug", "iDrive noch einmal neu starten (Lautstärkeknopf halten)."],
             ["Werte bleiben „--“", "Motor laufen lassen. Bleibt es dabei: Steuergeräte-Abfrage melden (siehe oben)."]],
            [55 * mm, W - 55 * mm])]
s1 = [KeepTogether([P("Hinweise", h3),
      P("Die Nutzung erfolgt auf eigene Verantwortung. OwlDrive Diesel ist ein privates Projekt, nicht von BMW und "
        "nicht mit BMW verbunden. Quelltext unter MIT-Lizenz; Grundlage ist das Projekt dds-owldrive-mg1. Der Installer "
        "spricht nur mit deinem PC und der Headunit, nichts geht ins Internet.", small)])]

s += s1

doc = SimpleDocTemplate(OUT, pagesize=A4, leftMargin=20 * mm, rightMargin=20 * mm, topMargin=18 * mm,
                        bottomMargin=20 * mm, title="OwlDrive Diesel - Installationsanleitung", author="OwlDrive Diesel",
                        subject="Installation mit OwlDrive-Installer.exe (Testphase)")
doc.build(s, onFirstPage=footer, onLaterPages=footer)
print("wrote", OUT)
