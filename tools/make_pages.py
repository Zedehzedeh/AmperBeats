#!/usr/bin/env python3
"""Die Projektseite (GitHub Pages) bauen: make_pages.py VERSION OUT_DIR
Startseiten (en, de), die Sample-Werkstatt (en, de), die Anleitungen und MIDI-Tabellen als A4-PDF, die Bilder und die
Woerter fuer den Bildschirmleser. Braucht node mit playwright (tools/make_pdf.js)."""
import shutil, subprocess, sys
from pathlib import Path
root = Path(__file__).resolve().parent.parent
ver, out = sys.argv[1], Path(sys.argv[2]).resolve()
if out.exists():
    shutil.rmtree(out)
(out / "manual").mkdir(parents=True)
(out / "werkstatt").mkdir()
for f in ("index.html", "de.html"):
    (out / f).write_text((root / "site" / f).read_text(encoding="utf-8").replace("{{VERSION}}", ver), encoding="utf-8")
shutil.copy(root / "site" / "style.css", out / "style.css")
shutil.copytree(root / "app" / "docs" / "img", out / "img")
man = root / "app" / "docs" / "manual"
for src, pdf in (("manual.en.html", "AmperBeats-Manual-EN.pdf"), ("manual.de.html", "AmperBeats-Anleitung-DE.pdf"),
                 ("midi.en.html", "AmperBeats-MIDI-EN.pdf"), ("midi.de.html", "AmperBeats-MIDI-DE.pdf")):
    subprocess.run(["node", str(root / "tools" / "make_pdf.js"), str(man / src), str(out / "manual" / pdf)], check=True)
for lang, name in (("en", "index.html"), ("de", "de.html")):
    subprocess.run([sys.executable, str(root / "tools" / "make_werkstatt.py"), str(root / "base"),
                    str(root / "werkstatt" / f"werkstatt.{lang}.html"), str(out / "werkstatt" / name)], check=True)
words = root / "app" / "web" / "words"
if words.exists():
    shutil.copytree(words, out / "words")
(out / ".nojekyll").write_text("")
print(out)
