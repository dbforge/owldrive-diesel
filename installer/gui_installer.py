#!/usr/bin/env python3
"""OwlDrive Diesel - Windows installer with a window (2026-12-23).

A thin front end for car_install.py: the same checks (head unit, framework, screen), backups, upload and read-back,
just without a command line. The finished apps travel inside the program (folder "package"), so a tester needs
neither Docker nor Python nor BMW libraries. Built into one .exe with PyInstaller: tools/build_installer.sh.

Runs car_install.main() in a worker thread with the arguments the buttons stand for; its output goes into the log
field. One run at a time (the buttons are locked meanwhile).
"""
import io
import os
import queue
import re
import sys
import threading
import time
import tkinter as tk
from tkinter import filedialog, messagebox, scrolledtext, ttk

import car_install

TITLE = "OwlDrive Diesel - Installer"
STAND = "Stand 23.12.2026"
APPS = (("SportOwl", "Sportanzeigen Plus"), ("TrackOwl", "Motorinstrumente"), ("TuningOwl", "Motordiagnose"),
        ("XDriveOwl", "xDrive-Status"), ("HealthOwl", "Fehlerspeicher"), ("LaunchOwl", "Beschleunigungsmessung"))


def bundle_dir():
    """Where the apps and data files are: inside the .exe (PyInstaller) or next to this file."""
    return getattr(sys, "_MEIPASS", os.path.dirname(os.path.abspath(__file__)))


def package_dir():
    for d in (os.path.join(bundle_dir(), "package"),
              os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "build", "package")):
        if os.path.isdir(d):
            return os.path.abspath(d)
    return os.path.join(bundle_dir(), "package")


def backup_root():
    d = os.path.join(os.path.expanduser("~"), "Documents", "OwlDrive-Backups")
    os.makedirs(d, exist_ok=True)
    return d


# English messages of car_install.py -> what to do, in German (shown in a box after a failed run)
HINTS = (
    (r"could not reach|could not open SSH",
     "Keine Verbindung zur Headunit.\n\n- ENET-Kabel in der OBD-Buchse und im PC?\n- Zündung an, iDrive wach?\n"
     "- SSH seit dem letzten iDrive-Neustart mit dem Bavarian SSH Client freigeschaltet?\n\n"
     "Hat der PC mehrere Netzwerkadapter, unter \"Erweitert\" die eigene 169.254-Adresse eintragen."),
    (r"different framework version",
     "Diese iDrive-Softwareversion ist bekannt, aber mit diesen Apps noch nicht getestet.\n\n"
     "Wer es trotzdem probieren will: Häkchen \"Andere bekannte iDrive-Version erlauben\" setzen. "
     "Es wird vorher alles gesichert; die Apps lassen sich jederzeit wieder entfernen."),
    (r"not a known NBT Evo version|not report 'QNX",
     "Diese Headunit ist kein bekanntes NBT Evo. Es wurde nichts verändert. Bitte nicht weiter versuchen und das "
     "Protokoll melden."),
    (r"screen\. The apps are laid out",
     "Diese Headunit hat einen schmalen Bildschirm. Die Apps gibt es nur für den breiten Bildschirm. Es wurde nichts "
     "verändert."),
    (r"menu slot conflict",
     "Eine andere App auf der Headunit belegt denselben Menüplatz. Details im Protokoll. Es wurde nichts verändert."),
    (r"verify FAILED|upload .* failed",
     "Beim Kopieren ist ein Fehler aufgetreten. Bitte noch einmal installieren; das Protokoll speichern und melden, "
     "wenn es wieder passiert."),
)


class Writer(io.TextIOBase):
    """stdout / stderr of the worker -> queue -> log field."""

    def __init__(self, q):
        self.q = q

    def write(self, s):
        if s:
            self.q.put(("text", s))
        return len(s)

    def flush(self):
        pass


class App:
    def __init__(self, root):
        self.root = root
        self.q = queue.Queue()
        self.busy = False
        self.log_all = []
        root.title(TITLE)
        k = max(1.0, root.winfo_fpixels("1i") / 96.0)          # window size follows the Windows scaling
        root.geometry("%dx%d" % (880 * k, 640 * k))
        root.minsize(int(760 * k), int(560 * k))

        top = ttk.Frame(root, padding=12)
        top.pack(fill="both", expand=True)
        ttk.Label(top, text=TITLE, font=("Segoe UI", 16, "bold")).pack(anchor="w")
        ttk.Label(top, text=STAND + " - für BMW mit NBT Evo (iDrive 5/6), getestet im G31 M550d").pack(anchor="w")

        steps = ttk.LabelFrame(top, text="Vorbereitung", padding=8)
        steps.pack(fill="x", pady=(10, 6))
        for t in ("1. Auto parken, Zündung an, iDrive wach. ENET-Kabel in die OBD-Buchse und in den PC.",
                  "2. SSH mit dem Bavarian SSH Client freischalten (gilt bis zum nächsten iDrive-Neustart).",
                  "3. \"Verbinden und prüfen\" drücken. Dabei wird nichts verändert."):
            ttk.Label(steps, text=t).pack(anchor="w")

        mid = ttk.Frame(top)
        mid.pack(fill="x", pady=6)
        apps = ttk.LabelFrame(mid, text="Apps", padding=8)
        apps.pack(side="left", fill="y")
        self.sel = {}
        for folder, name in APPS:
            v = tk.BooleanVar(value=True)
            ttk.Checkbutton(apps, text=name, variable=v).pack(anchor="w")
            self.sel[folder] = v

        opts = ttk.LabelFrame(mid, text="Optionen", padding=8)
        opts.pack(side="left", fill="both", expand=True, padx=(10, 0))
        self.allow_other = tk.BooleanVar(value=False)
        ttk.Checkbutton(opts, text="Andere bekannte iDrive-Version erlauben (Testphase)",
                        variable=self.allow_other).pack(anchor="w")
        ttk.Label(opts, text="Nur setzen, wenn die Prüfung es verlangt. Getestet ist Y22292I.",
                  foreground="#666").pack(anchor="w", padx=(22, 0))
        adv = ttk.Frame(opts)
        adv.pack(anchor="w", pady=(10, 0))
        ttk.Label(adv, text="Erweitert - Headunit:").grid(row=0, column=0, sticky="w")
        self.head = tk.StringVar(value=car_install.DEF["head"])
        ttk.Entry(adv, textvariable=self.head, width=16).grid(row=0, column=1, padx=4)
        ttk.Label(adv, text="eigene 169.254-Adresse:").grid(row=1, column=0, sticky="w")
        self.bind = tk.StringVar(value="auto")
        ttk.Entry(adv, textvariable=self.bind, width=16).grid(row=1, column=1, padx=4)

        btns = ttk.Frame(top)
        btns.pack(fill="x", pady=6)
        self.buttons = []
        for text, cmd in (("Verbinden und prüfen", self.check), ("Installieren", self.install),
                          ("Ausgewählte entfernen", self.remove), ("Sicherung zurückspielen...", self.restore),
                          ("Protokoll speichern...", self.save_log)):
            b = ttk.Button(btns, text=text, command=cmd)
            b.pack(side="left", padx=(0, 6))
            self.buttons.append(b)

        self.status = tk.StringVar(value="Bereit. Sicherungen landen in Dokumente\\OwlDrive-Backups.")
        ttk.Label(top, textvariable=self.status).pack(anchor="w")
        self.log = scrolledtext.ScrolledText(top, height=12, font=("Consolas", 9), state="disabled")
        self.log.pack(fill="both", expand=True, pady=(4, 0))
        root.after(100, self.pump)
        if not os.path.isdir(package_dir()):
            self.append("FEHLER: Die Apps fehlen im Installer (%s).\n" % package_dir())

    # ---- running car_install ----
    def chosen(self):
        return [f for f, _ in APPS if self.sel[f].get()]

    def base_args(self):
        a = ["--head", self.head.get().strip() or car_install.DEF["head"], "--bind", self.bind.get().strip() or "auto",
             "--source", package_dir(), "--backup-dir", backup_root()]
        if self.allow_other.get():
            a.append("--allow-other-framework")
        return a

    def run(self, argv, title, done_msg):
        if self.busy:
            return
        self.busy = True
        for b in self.buttons:
            b.state(["disabled"])
        self.status.set(title + " ...")
        self.append("\n===== %s  %s =====\n" % (title, time.strftime("%H:%M:%S")))
        start = len(self.log_all)

        def work():
            old = sys.argv, sys.stdout, sys.stderr
            w = Writer(self.q)
            ok = True
            try:
                sys.argv = ["car_install.py"] + argv
                sys.stdout = sys.stderr = w
                car_install.main()
            except SystemExit as e:
                ok = not e.code
            except Exception as e:                     # never let a crash close the window silently
                w.write("\nFEHLER: %r\n" % (e,))
                ok = False
            finally:
                sys.argv, sys.stdout, sys.stderr = old
            self.q.put(("done", (ok, title, done_msg, start)))

        threading.Thread(target=work, daemon=True).start()

    def pump(self):
        try:
            while True:
                kind, val = self.q.get_nowait()
                if kind == "text":
                    self.append(val)
                else:
                    self.finished(*val)
        except queue.Empty:
            pass
        self.root.after(100, self.pump)

    def finished(self, ok, title, done_msg, start):
        self.busy = False
        for b in self.buttons:
            b.state(["!disabled"])
        text = "".join(self.log_all[start:])
        if ok:
            self.status.set(title + ": fertig.")
            if done_msg:
                messagebox.showinfo(TITLE, done_msg)
            return
        self.status.set(title + ": abgebrochen, siehe Protokoll.")
        hint = next((h for pat, h in HINTS if re.search(pat, text)), None)
        messagebox.showerror(TITLE, hint or "Abgebrochen. Details stehen im Protokoll (Protokoll speichern und melden).")

    def append(self, s):
        self.log_all.append(s)
        self.log.configure(state="normal")
        self.log.insert("end", s)
        self.log.see("end")
        self.log.configure(state="disabled")

    # ---- buttons ----
    def check(self):
        apps = self.chosen() or [f for f, _ in APPS]
        self.run(self.base_args() + ["--apps", ",".join(apps), "--dry-run"], "Verbinden und prüfen",
                 "Verbindung und Prüfung in Ordnung. Es wurde nichts verändert.\n\nJetzt kann installiert werden.")

    def install(self):
        apps = self.chosen()
        if not apps:
            messagebox.showwarning(TITLE, "Bitte mindestens eine App auswählen.")
            return
        names = ", ".join(n for f, n in APPS if f in apps)
        if not messagebox.askokcancel(TITLE, "Diese Apps installieren?\n\n%s\n\nApps, die ersetzt werden, werden vorher "
                                             "gesichert." % names):
            return
        self.run(self.base_args() + ["--apps", ",".join(apps)], "Installieren",
                 "Fertig: installiert und geprüft.\n\nJetzt iDrive neu starten: Lautstärkeknopf gedrückt halten, bis "
                 "der Bildschirm dunkel wird. Danach stehen die Apps unter \"Mein Fahrzeug\". Das Kabel kann ab.")

    def remove(self):
        apps = self.chosen()
        if not apps:
            messagebox.showwarning(TITLE, "Bitte die Apps auswählen, die entfernt werden sollen.")
            return
        names = ", ".join(n for f, n in APPS if f in apps)
        if not messagebox.askokcancel(TITLE, "Diese Apps von der Headunit entfernen?\n\n%s\n\nVorher wird eine Sicherung "
                                             "auf diesem PC angelegt." % names):
            return
        self.run(["--head", self.head.get().strip(), "--bind", self.bind.get().strip() or "auto",
                  "--source", package_dir(), "--backup-dir", backup_root(), "--remove", ",".join(apps)],
                 "Entfernen", "Entfernt. Jetzt iDrive neu starten (Lautstärkeknopf halten).")

    def restore(self):
        d = filedialog.askdirectory(title="Gesicherten App-Ordner wählen (z. B. ...\\OwlDrive-Backups\\<Datum>\\SportOwl)",
                                    initialdir=backup_root())
        if not d:
            return
        if not messagebox.askokcancel(TITLE, "Diese Sicherung auf die Headunit zurückspielen?\n\n" + d):
            return
        self.run(self.base_args() + ["--restore", os.path.normpath(d)], "Zurückspielen",
                 "Zurückgespielt. Jetzt iDrive neu starten (Lautstärkeknopf halten).")

    def save_log(self):
        p = filedialog.asksaveasfilename(title="Protokoll speichern", defaultextension=".txt",
                                         initialfile="OwlDrive-Protokoll-%s.txt" % time.strftime("%Y%m%d-%H%M%S"),
                                         initialdir=os.path.join(os.path.expanduser("~"), "Documents"))
        if p:
            with open(p, "w", encoding="utf-8") as f:
                f.write("".join(self.log_all))
            self.status.set("Protokoll gespeichert: " + p)


def selftest(path):
    """OwlDrive-Installer.exe --selftest <file>: what travels inside the program (no car, no window)."""
    with open(path, "w", encoding="utf-8") as f:
        pk = package_dir()
        f.write("package %s\n" % pk)
        for a, _ in APPS:
            d = os.path.join(pk, a)
            f.write("  %-10s %s\n" % (a, ", ".join(sorted(os.listdir(d))) if os.path.isdir(d) else "MISSING"))
        f.write("versions %s\n" % car_install.load_versions())
        f.write("profiles %d\n" % len(car_install.load_profiles()))
        f.write("tested %s\n" % sorted(car_install.FW_TESTED.values()))
        import paramiko
        f.write("paramiko %s\n" % paramiko.__version__)


def sharp_on_windows():
    """Draw at the real screen resolution. Without this, Windows paints the window small and stretches it at 125/150 %
    scaling, which makes all text blurry."""
    if sys.platform != "win32":
        return
    import ctypes
    try:
        ctypes.windll.shcore.SetProcessDpiAwareness(1)
    except Exception:
        try:
            ctypes.windll.user32.SetProcessDPIAware()
        except Exception:
            pass


def main():
    if len(sys.argv) == 3 and sys.argv[1] == "--selftest":
        selftest(sys.argv[2])
        return
    sharp_on_windows()
    root = tk.Tk()
    App(root)
    root.mainloop()


if __name__ == "__main__":
    main()
