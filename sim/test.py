#!/usr/bin/env python3
"""Tests gegen die echte Firmware im Simulator. Aufruf: python3 sim/test.py (MQTT-Teil braucht mosquitto)"""
import base64, calendar, json, os, re, shutil, signal, socket, subprocess, sys, tempfile, time, urllib.error, urllib.parse, urllib.request
HERE = os.path.dirname(os.path.abspath(__file__)); PORT = 8123; U = f"http://127.0.0.1:{PORT}"
fails = 0; proc = None; cwd = None
def ok(name, cond, info=""):
    global fails
    print(("  ok    " if cond else "  FEHLER ") + name + ("" if cond else f"   {info}"))
    if not cond: fails += 1
def start(fresh=True, **env):
    global proc, cwd
    stop()
    if fresh: cwd = tempfile.mkdtemp()
    e = dict(os.environ, SIM_PORT=str(PORT), ASAN_OPTIONS="detect_leaks=0", UBSAN_OPTIONS="print_stacktrace=1", **env)
    proc = subprocess.Popen([HERE + "/wordclock-sim"], cwd=cwd, env=e, stdout=open(cwd + "/log", "a"), stderr=subprocess.STDOUT)
    wait()
def wait(t=40):
    for _ in range(t * 20):
        try: return get("/api/state")
        except Exception: time.sleep(.05)
    raise SystemExit("Simulator antwortet nicht:\n" + open(cwd + "/log").read()[-3000:])
def stop():
    global proc
    if proc: proc.kill(); proc.wait(); proc = None
def req(p, data=None, headers={}, raw=False):
    r = urllib.request.Request(U + p, data=data, headers=headers)
    try:
        with urllib.request.urlopen(r, timeout=10) as f: b = f.read(); return (f.status, b if raw else b.decode())
    except urllib.error.HTTPError as e: return (e.code, e.read().decode())
def get(p): return req(p)
def js(p): return json.loads(req(p)[1])
def post(p, d, ct="text/plain", **h): return req(p, d.encode(), {"Content-Type": ct, **h})
def form(p, /, **kw): return post(p, urllib.parse.urlencode(kw), "application/x-www-form-urlencoded")
def settime(y, mo, d, h, mi, s=0): assert get(f"/api/settime?y={y}&mo={mo}&d={d}&h={h}&mi={mi}&s={s}")[0] == 200; time.sleep(.08)
LAY = None
def words():
    global LAY
    LAY = LAY or js("/api/config")["layout"]
    px = js("/api/state")["px"]; out = []
    for r in range(16):
        out.append("".join(LAY[r][c] if px[(r * 16 + c) * 6:][:6] != "000000" else " " for c in range(16)))
    return " ".join(" ".join(out).split())
def skip(ms): js(f"/sim/skip?ms={ms}"); time.sleep(.12)

def setup_done():
    get("/api/set?showIp=0"); 
    form("/wifi", s="SimNetz", p="geheim123"); time.sleep(2); wait(); time.sleep(.3); get("/api/stop")

print("Einrichtung")
start(SIM_VIA_AP="1")
ok("Einrichtungsseite über das Einrichtungs-WLAN", b"einrichten" in __import__("gzip").decompress(req("/", raw=True)[1]))
start(); setup_done()
ok("nach Einrichtung im Uhrbetrieb", js("/api/state")["mode"] == "Uhr", js("/api/state"))
r = urllib.request.urlopen(U + "/"); et = r.headers["ETag"]
ok("Oberfläche komprimiert", r.headers["Content-Encoding"] == "gzip"); ok("ETag spart erneutes Laden", req("/", headers={"If-None-Match": et})[0] == 304)

print("Uhrzeit: alle 1440 Minuten")
get("/api/set?quietNight=0&nightOn=0&hourDig=0&smooth=0&nyShow=0")
H = "ZWÖLF EINS ZWEI DREI VIER FÜNF SECHS SIEBEN ACHT NEUN ZEHN ELF".split()
def expect(h, m, tw=0, qu=0, ge=0):
    st, rest = m // 5, m % 5; n = H[(h + 1) % 12]; c = H[h % 12]
    core = {0: ("EIN" if h % 12 == 1 else c) + " UHR", 1: f"FÜNF NACH {c}", 2: f"ZEHN NACH {c}", 3: f"VIERTEL {n}" if qu else f"VIERTEL NACH {c}", 4: f"ZEHN VOR HALB {n}" if tw else f"ZWANZIG NACH {c}",
            5: f"FÜNF VOR HALB {n}", 6: f"HALB {n}", 7: f"FÜNF NACH HALB {n}", 8: f"ZEHN NACH HALB {n}" if tw else f"ZWANZIG VOR {n}", 9: f"VIERTEL VOR {n}", 10: f"ZEHN VOR {n}", 11: f"FÜNF VOR {n}"}[st]
    s = "ES IST " + ("GENAU " if ge and not rest else "") + core
    if rest: s += f" +{rest} MINUTE" + ("N" if rest > 1 else "") if rest == 1 else f" + {rest} MINUTEN"
    return s
bad = []
for opt in ({}, dict(tw=1, qu=1, ge=1)):
    if opt: get("/api/set?twenty=1&quarter=1&genau=1")
    for m in range(0, 1440, 1 if not opt else 5):
        get(f"/api/settime?y=2026&mo=6&d=10&h={m//60}&mi={m%60}&s=1"); time.sleep(.003)
        w = words()
        if w.replace(" ", "") != expect(m // 60, m % 60, **opt).replace(" ", ""): bad.append((m, w, expect(m // 60, m % 60, **opt)))
ok("jede Minute richtig, beide Wortarten", not bad, bad[:3])
get("/api/set?twenty=0&quarter=0&genau=0")

print("Zeitpläne und Kalender")
def L(k, t): return post("/api/list?k=" + k, t)[0] == 200
ok("Listen speichern", L("wr", "2|1|2|0|1080|480\n16|5|0|31|0|0") and L("bd", "Leo|229|2000\nAnna|314|1990") and L("vac", "20261220|20270105"))
settime(2026, 11, 24, 23, 30); ok("Müll Di 23:30 an", "RAUS" in words() and "BRINGEN" in words(), words())
settime(2026, 11, 25, 7, 58); ok("Müll Mi 07:58 an", "BRINGEN" in words()); settime(2026, 11, 25, 8, 0); ok("Müll Mi 08:00 aus", "BRINGEN" not in words())
settime(2027, 2, 28, 12, 0); ok("Geburtstag 29.02. am 28.02. (kein Schaltjahr)", "GEBURTSTAG" in words(), words()); ok("monatlich am 31. -> Monatsletzter", "TERMIN" in words())
settime(2028, 2, 28, 12, 0); ok("Schaltjahr: 28.02. noch nicht", "GEBURTSTAG" not in words()); settime(2028, 2, 29, 12, 0); ok("Schaltjahr: 29.02.", "GEBURTSTAG" in words())
settime(2027, 1, 5, 12, 0); ok("letzter Urlaubstag", "URLAUB" in words()); settime(2027, 1, 6, 12, 0); ok("danach aus", "URLAUB" not in words())
get("/api/set?holRegion=12"); settime(2027, 3, 26, 12, 0); ok("Karfreitag 2027", "FEIERTAG" in words())

print("Einstellungen")
get("/api/set?colTime=%23FF0000"); ok("Farbe als #Hex", js("/api/config")["cfg"]["colTime"] == 0xFF0000); get("/api/set?colTime=0x00FF00"); ok("Farbe als 0x", js("/api/config")["cfg"]["colTime"] == 0xFF00); get("/api/set?colTime=51455"); ok("Farbe dezimal", js("/api/config")["cfg"]["colTime"] == 51455)
ok("unbekannter Schlüssel gemeldet", get("/api/set?quatsch=1")[0] == 400)
ok("Wort in Kleinbuchstaben mit Umlaut", get("/api/extra?on=1&n=" + urllib.parse.quote("müll raus"))[0] == 200 and "BRINGEN" in words()); get("/api/extra?i=2&on=0")
time.sleep(2.3); w0 = js("/sim/stat")["writes"]
for i in range(30): get(f"/api/bri?v={50+i}")
w1 = js("/sim/stat")["writes"]; time.sleep(2.4); w2 = js("/sim/stat")["writes"]; ok("30 Reglerschritte = 1 Schreibvorgang", w1 == w0 and w2 == w0 + 1, (w0, w1, w2))
big = "\n".join(f"0|0|16777215|3|0|2026{1+i%12:02d}{1+i%28:02d}|480|1200|60|1|Ein ziemlich langer Laufschrift-Text Nummer {i}" for i in range(80))
ok("vier große Listen passen", all(L(k, big if k == "sh" else "\n".join([x] * (7000 // (len(x) + 1)))) for k, x in (("sh", ""), ("wr", "2|1|2|0|1080|480"), ("bd", "Maximilian|314|1990"), ("vac", "20261220|20261221"))), len(big))
ok("zu lange Liste wird abgelehnt", post("/api/list?k=wr", "x" * 9000)[0] == 413)
cf = js("/api/config"); get("/api/bri?v=77"); get("/api/restart"); time.sleep(1.2); wait(); c2 = js("/api/config")
ok("Listen und letzte Änderung überstehen Neustart", c2["lists"] == cf["lists"] and c2["cfg"]["briDay"] == 77); ok("Startgrund sichtbar", "gewollt" in js("/api/state")["boot"])
# Übernahme aus 2.x
stop(); shutil.rmtree(cwd + "/simdata/fs"); open(cwd + "/simdata/nvs_Lbd", "w").write("Oma|1224|1950"); start(False, SIM_NET="1"); ok("Listen aus Version 2.x übernommen", js("/api/config")["lists"]["bd"] == "Oma|1224|1950", (os.listdir(cwd + "/simdata"), js("/api/config")["lists"]["bd"][:60]))

print("Sicherheit")
ok("fremde Webseite abgelehnt", req("/api/power?on=0", headers={"Origin": "http://boese.example"})[0] == 403 and req("/api/power?on=0", headers={"Referer": "http://boese.example/x"})[0] == 403)
ok("eigene Oberfläche erlaubt", req("/api/power?on=1", headers={"Origin": U})[0] == 200)
ok("Zurücksetzen nicht per Link", get("/api/factory")[0] in (302, 404))
form("/api/auth", u="admin", p="Pass1"); A = {"Authorization": "Basic " + base64.b64encode(b"admin:Pass1").decode()}
ok("ohne Anmeldung gesperrt", all(get(p)[0] == 401 for p in ("/", "/api/state", "/api/set?briDay=5"))); ok("mit Anmeldung offen", req("/api/state", headers=A)[0] == 200)
ok("Arduino-OTA nutzt dann das Admin-Passwort", js("/sim/stat")["otaPw"] == "Pass1")
post("/api/auth", "u=admin&p=", "application/x-www-form-urlencoded", **A); ok("Schutz wieder aus", get("/api/state")[0] == 200)

print("Update")
def upload(data, cutoff=None):
    b = b"--B\r\nContent-Disposition: form-data; name=\"fw\"; filename=\"a.bin\"\r\n\r\n" + data + b"\r\n--B--\r\n"
    s = socket.create_connection(("127.0.0.1", PORT)); s.sendall(f"POST /update HTTP/1.1\r\nHost: 127.0.0.1:{PORT}\r\nContent-Type: multipart/form-data; boundary=B\r\nContent-Length: {len(b)}\r\n\r\n".encode() + (b if cutoff is None else b[:cutoff]))
    if cutoff is not None: s.close(); time.sleep(.3); return None
    r = s.recv(500).decode(); s.close(); return int(r.split()[1])
ok("falsche Datei abgelehnt", upload(b"HALLO" * 2000) == 500 and js("/api/state")["mode"] == "Uhr")
upload(b"\xe9" * 90000, 40000); ok("abgebrochenes Update: Uhr läuft weiter", js("/api/state")["mode"] == "Uhr", js("/api/state")["mode"])
ok("gültige Datei angenommen", upload(b"\xe9" * 50000) == 200); time.sleep(1.2); wait()

print("Timer, Silvester, Animationen")
get("/api/stop"); get("/api/timer?min=5&text=Pizza"); ok("Timer läuft", "05:00" in js("/api/state")["what"] or "04:59" in js("/api/state")["what"], js("/api/state")["what"])
skip(299200); time.sleep(1); ok("Timer blinkt am Ende", "abgelaufen" in js("/api/state")["what"], js("/api/state")["what"]); skip(12000); ok("danach der Text", "Pizza" in js("/api/state")["what"]); get("/api/stop"); ok("Stopp beendet alles", js("/api/state")["busy"] == 0)
get("/api/set?nyShow=1&nightOn=1&quietNight=1"); settime(2026, 12, 31, 23, 58, 58); time.sleep(2.8); st = js("/api/state"); ok("Silvester-Countdown trotz Nachtruhe", "Timer 00:5" in st["what"] or "Timer 01:00" in st["what"], st["what"])
skip(59500); time.sleep(.8); st = js("/api/state"); ok("Feuerwerk um Mitternacht", "Feuerwerk" in st["what"], st["what"]); ok("in Taghelligkeit", max(js("/sim/stat")["leds"]) > 0x200000)
skip(61000); ok("Neujahrsgruß 2027", "2027" in js("/api/state")["what"], js("/api/state")["what"]); get("/api/stop")
an = js("/api/config")["anims"]
for i, n in enumerate(an):
    get(f"/api/anim?now=1&id={i}&sec=20"); lit = 0
    for _ in range(14): time.sleep(.1); lit = max(lit, 256 - re.findall("......", js("/api/state")["px"]).count("000000"))
    ok(f"Animation {n}", lit > 3, lit)
get("/api/stop"); get("/api/anim?now=1&id=3&sec=5"); get("/api/bri?v=255"); time.sleep(.3); led = js("/sim/stat")["leds"]; ma = sum((x >> 16) + (x >> 8 & 255) + (x & 255) for x in led) * 20 / 255 + 256
ok("Stromgrenze 2,5 A eingehalten", ma <= 2520, ma); get("/api/stop")

print("WLAN-Ausfall")
settime(2026, 6, 10, 12, 0); get("/api/set?nightOn=0"); js("/sim/wifi?on=0"); time.sleep(.2); skip(100000); s = js("/sim/stat"); ok("kurzer Ausfall: kein offenes WLAN", s["ap"] == 0)
skip(100000); s = js("/sim/stat"); ok("nach 3 min Einrichtungs-WLAN zusätzlich", s["ap"] == 1); ok("Uhr zeigt weiter die Zeit", words().startswith("ES IST"), words())
b0 = js("/sim/wifi?on=0&stations=1")["begins"]; skip(65000); ok("kein Neuverbinden, solange jemand einrichtet", js("/sim/stat")["begins"] == b0)
js("/sim/wifi?on=0"); up = js("/api/state")["up"]
for _ in range(8): skip(600000)
ok("80 min ohne WLAN: kein Neustart, Zeit läuft", js("/api/state")["up"] > up + 4700 and words().startswith("ES IST"), words())
js("/sim/wifi?on=1"); skip(31000); time.sleep(.2); s = js("/sim/stat"); st = js("/api/state"); ok("wieder verbunden, Einrichtungs-WLAN zu", s["ap"] == 0 and st["ssid"] == "SimNetz" and st["drops"] == 1, (s["ap"], st["ssid"], st["drops"]))
get("/api/set?showIp=0"); time.sleep(2.2); print("  (Router startet langsamer als die Uhr, dauert 25 s)"); start(False, SIM_NET="0"); ok("Uhr startet ohne Router", js("/api/state")["mode"] == "Uhr"); js("/sim/wifi?on=1"); skip(31000); skip(100); time.sleep(.3); ok("verbindet sich nachträglich und holt die Zeit", words().startswith("ES IST") or js("/api/state")["ntpAgo"] >= 0, words())

if shutil.which("mosquitto"):
    print("MQTT (echter Broker)")
    # ohne Konfigurationsdatei: nur lokal erreichbar, ohne Anmeldung (Ubuntu sperrt per AppArmor Dateien in /tmp)
    br = subprocess.Popen(["mosquitto", "-p", "18830"], cwd="/", stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    for _ in range(50):
        try: socket.create_connection(("127.0.0.1", 18830), 1).close(); break
        except OSError: time.sleep(.1)
    else: br.kill(); stop(); raise SystemExit("mosquitto startet nicht:\n" + br.stdout.read())
    def sub(t, n=1): return subprocess.run(["mosquitto_sub", "-h", "127.0.0.1", "-p", "18830", "-t", t, "-C", str(n), "-W", "4", "-v"], capture_output=True, text=True).stdout.strip().split("\n")
    def pub(t, m): subprocess.run(["mosquitto_pub", "-h", "127.0.0.1", "-p", "18830", "-t", t, "-m", m]); time.sleep(.3)
    get("/api/stop"); form("/api/set", mqTopic="uhr/flur", mqPort=18830, mqHost="127.0.0.1"); time.sleep(1.5); ok("verbunden", js("/api/state")["mqtt"] == "verbunden", js("/api/state")["mqtt"])
    d = sub("homeassistant/#", 200); cfgs = []
    for l in d:
        try: cfgs.append(json.loads(l.split(" ", 1)[1]))
        except Exception as e: ok("Discovery ist gültiges JSON", False, l)
    ok(f"Home Assistant findet {len(cfgs)} Elemente, Kennungen eindeutig", len(cfgs) == 17 + len(an) + 9 and len({c['uniq_id'] for c in cfgs}) == len(cfgs), len(cfgs)); ok("Status online", sub("uhr/flur/status")[0].endswith("online"))
    pub("uhr/flur/light/set", '{"state":"ON","brightness":99,"color":{"r":10,"g":20,"b":30}}'); c = js("/api/config")["cfg"]; ok("Licht: Farbe und Helligkeit", c["briDay"] == 99 and c["colTime"] == 0x0A141E, (c["briDay"], c["colTime"])); time.sleep(1); ok("Rückmeldung", '"brightness":99' in sub("uhr/flur/light")[0])
    pub("uhr/flur/extra/9/set", "ON"); ok("Wort GELBER SACK", "GELBER" in words()); time.sleep(1.1); ok("Wort-Zustand", sub("uhr/flur/extra/9")[0].endswith("ON")); pub("uhr/flur/extra/9/set", "OFF")
    pub("uhr/flur/text/set", "Hallo ♥"); ok("Laufschrift", "Hallo" in js("/api/state")["what"]); pub("uhr/flur/stop/set", "1"); ok("Stopp", js("/api/state")["busy"] == 0)
    pub("uhr/flur/anim/set", "Kaminfeuer"); ok("Animation nach Name", "Kaminfeuer" in js("/api/state")["what"]); pub("uhr/flur/stop/set", "1"); pub("uhr/flur/timer/set", "3"); ok("Timer", "Timer 0" in js("/api/state")["what"]); pub("uhr/flur/timer/set", "0")
    br.terminate(); br.wait(); time.sleep(.5); settime(2026, 6, 10, 12, 0); ok("Broker weg: Uhr läuft weiter", words().startswith("ES IST")); proc.kill()
log = open(cwd + "/log").read(); ok("keine Speicherfehler (ASan/UBSan)", "runtime error" not in log and "AddressSanitizer" not in log, log[-1500:])
stop(); print("\nFEHLER: %d" % fails if fails else "\nAlle Tests bestanden"); sys.exit(bool(fails))
