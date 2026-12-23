# Erzeugt firmware/WordClock16x16_WebUI/web_ui.h aus web/index.html und web/setup.html (gzip).
# Aufruf im Projektordner: python3 tools/gen_web.py
import gzip, hashlib, pathlib
root = pathlib.Path(__file__).resolve().parent.parent
out = ["// Automatisch erzeugt aus web/*.html - nicht von Hand ändern (tools/gen_web.py)"]
digest = hashlib.sha256()
for fn, name in (("index.html", "INDEX_GZ"), ("setup.html", "SETUP_GZ")):
    raw = (root / "web" / fn).read_bytes()
    digest.update(raw)
    z = gzip.compress(raw, 9, mtime=0)
    out.append("const uint8_t %s[%d] PROGMEM = {" % (name, len(z)))
    out += ["  " + ",".join(str(b) for b in z[i:i + 32]) + "," for i in range(0, len(z), 32)]
    out.append("};")
    print(fn, len(raw), "->", len(z), "Bytes")
out.append('#define WEB_ETAG "\\"%s\\""' % digest.hexdigest()[:16])
(root / "firmware/WordClock16x16_WebUI/web_ui.h").write_text("\n".join(out) + "\n", encoding="utf-8")
