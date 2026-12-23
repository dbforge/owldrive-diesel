#!/bin/bash
# Builds installer/dist/OwlDrive-Installer.exe (one Windows program: window + the finished apps from build/package).
# Run from WSL on the Windows PC, after `bash tools/owl_deploy.sh package`. Works in a Windows temp folder (PyInstaller
# does not like \\wsl.localhost paths), in its own Python 3.11 venv there (pyinstaller, paramiko, cryptography, six);
# nothing is installed into the normal Python. Needs internet once for pip.
set -e
A="$(cd "$(dirname "$0")/.." && pwd)"
[ -d "$A/build/package/SportOwl" ] || { echo "build/package missing: run  bash tools/owl_deploy.sh package  first"; exit 1; }
WT="$(cd /mnt/c && powershell.exe -NoProfile -Command '[IO.Path]::GetTempPath()' | tr -d '\r')owldrive-installer-build"
W="$(wslpath -u "$WT")"
rm -rf "$W/src" "$W/dist" "$W/build"; mkdir -p "$W/src"
cp "$A/installer/car_install.py" "$A/installer/gui_installer.py" "$A/installer/versions.json" \
   "$A/installer/framework_profiles.json" "$W/src/"
cp -r "$A/build/package" "$W/src/package"
{
  echo '@echo off'
  echo "cd /d \"$WT\""
  echo 'if not exist venv\Scripts\python.exe py -3.11 -m venv venv'
  echo 'venv\Scripts\python.exe -m pip install -q --disable-pip-version-check pyinstaller==6.11.1 paramiko==2.8.1 cryptography==41.0.2 six || exit /b 1'
  echo "venv\\Scripts\\pyinstaller.exe --noconfirm --onefile --windowed --name OwlDrive-Installer --distpath dist --workpath build --specpath build --add-data \"$WT\\src\\versions.json;.\" --add-data \"$WT\\src\\framework_profiles.json;.\" --add-data \"$WT\\src\\package;package\" --hidden-import car_install --paths \"$WT\\src\" \"$WT\\src\\gui_installer.py\" > pyinstaller.log 2>&1 || exit /b 1"
} | sed 's/$/\r/' > "$W/build.cmd"
( cd /mnt/c && cmd.exe /c "$WT\\build.cmd" ) || { tail -20 "$W/pyinstaller.log" 2>/dev/null; exit 1; }
tail -1 "$W/pyinstaller.log"
mkdir -p "$A/installer/dist"
cp "$W/dist/OwlDrive-Installer.exe" "$A/installer/dist/"
ls -la "$A/installer/dist/OwlDrive-Installer.exe"
