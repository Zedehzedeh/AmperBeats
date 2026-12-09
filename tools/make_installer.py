#!/usr/bin/env python3
"""One self-contained installer HTML (fm1-base web/installer.html) with the package and m-bootloader inlined as data
URLs, so it opens straight from disk in Chrome.  make_installer.py BASE APP PKG VERSION OUT.html"""
import base64, hashlib, json, re, sys
from pathlib import Path
base, app, pkg, version, out = Path(sys.argv[1]), Path(sys.argv[2]), Path(sys.argv[3]), sys.argv[4], Path(sys.argv[5])
sys.path.insert(0, str(base / "tools"))
import make_site as ms
conf = ms.read_conf(app / "fm1.toml")
raw = pkg.read_bytes()
product = ms.product_of(raw)
assert re.fullmatch(re.escape(conf["id_prefix"]) + r"\d{6}", product), product
assert b"FELUCCA-LOADER-1" in raw
boot = base / "web" / "m-bootloader" / f"fm1-uboot-{ms.MBOOT_VERSION}.fwsc"
durl = lambda b: "data:application/octet-stream;base64," + base64.b64encode(b).decode()
html = (base / "web" / "installer.html").read_text(encoding="utf-8")
lib = "\n".join(ms.strip_module((base / "web" / f).read_text(encoding="utf-8")) for f in ("fm1ports.js", "fm1pkg.js", "fm1ota.js"))
meta = json.dumps({"version": version, "product": product, "pkg": durl(raw), "backup": False, "res": None,
                   "boot": {"pkg": durl(boot.read_bytes()), "version": ms.MBOOT_VERSION,
                            "sha256": hashlib.sha256(boot.read_bytes()).hexdigest()}})
repo = conf.get("repo", ""); credits = conf.get("credits", "")
for key, val in (("RES", "{{NAME}}'s data"), ("RES_JA", "{{NAME}} のデータ"), ("NAME", conf["name"]), ("REPO", repo),
                 ("REPO_SHORT", re.sub(r"^https?://", "", repo)), ("LICENSE", conf.get("licence", "MPL-2.0")),
                 ("CREDITS", " " + credits if credits else "")):
    html = html.replace("{{" + key + "}}", val)
out.write_text(html.replace("/*LIB*/", lib).replace("/*META*/", meta).replace("/*APP*/", "null"), encoding="utf-8")
print(out, out.stat().st_size, product)
