#!/usr/bin/env python3
"""Die Sample-Werkstatt als eine Datei: werkstatt.html mit fm1ports.js und companion.js eingebettet.
make_werkstatt.py BASE SRC.html OUT.html"""
import sys
from pathlib import Path
base, src, out = Path(sys.argv[1]), Path(sys.argv[2]), Path(sys.argv[3])
sys.path.insert(0, str(base / "tools"))
import make_site as ms
lib = "\n".join(ms.strip_module((base / "web" / f).read_text(encoding="utf-8")) for f in ("fm1ports.js", "companion/companion.js"))
html = src.read_text(encoding="utf-8")
assert html.count("/*LIB*/") == 1
out.write_text(html.replace("/*LIB*/", lib), encoding="utf-8")
print(out, out.stat().st_size)
