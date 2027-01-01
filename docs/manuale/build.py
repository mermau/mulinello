#!/usr/bin/env python3
"""Genera il manuale d'uso di MULINELLO.

    python3 build.py   -> MULINELLO-Manuale-d-uso.pdf

Il PDF si stampa con Chrome senza interfaccia (variabile CHROME per indicarne uno).
"""
import os, shutil, subprocess, sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
SRC = HERE / "manuale.src.html"
OUT = HERE / "MULINELLO-Manuale-d-uso.pdf"

chrome = (os.environ.get("CHROME") or shutil.which("google-chrome") or shutil.which("chromium")
          or shutil.which("chromium-browser"))
mac = "/Applications/Google Chrome.app/Contents/MacOS/Google Chrome"
if chrome is None and os.path.exists(mac):
    chrome = mac
if chrome is None:
    sys.exit("serve Chrome o Chromium per stampare il PDF")
subprocess.run([chrome, "--headless=new", "--no-sandbox", "--disable-gpu", "--no-pdf-header-footer",
                "--virtual-time-budget=5000", f"--print-to-pdf={OUT}", SRC.as_uri()], check=True)
print(OUT)
