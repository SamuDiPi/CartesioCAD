"""Prova degli strumenti manutenzione_* dal connettore, senza schermo.

CartesioCAD parte fuori schermo con un DXF (legenda dei punti, blocchi) e un progetto dell'Impianto, con il connettore
attivo in modo AUTO (proposte applicate senza finestra); questo script fa la parte di Claude: avvia cartesio-mcp.exe
della stessa cartella e chiama gli strumenti. Impostazioni del programma (registro) e libreria personale delle schede
salvate prima e rimesse dopo.

uso (Windows, Python di MSYS2): python tests/prova_manutenzione_mcp.py <cartella con CartesioCAD.exe e cartesio-mcp.exe> <cartella di lavoro>
La cartella di lavoro viene cancellata e ricreata.
"""
import json, os, shutil, subprocess, sys, time, zipfile
from pathlib import Path

exe_dir = Path(sys.argv[1]).resolve()
work = Path(sys.argv[2]).resolve()
if work.exists():
    shutil.rmtree(work)
work.mkdir(parents=True)
failures = []


def check(cond, label):
    print(("OK   " if cond else "ERR  ") + label, flush=True)
    if not cond:
        failures.append(label)


class Bridge:
    def __init__(self):
        self.p = subprocess.Popen([str(exe_dir / "cartesio-mcp.exe")], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                  stderr=subprocess.PIPE)
        self.n = 0
        self.rpc("initialize", {"protocolVersion": "2025-06-18", "capabilities": {}, "clientInfo": {"name": "prova", "version": "1"}})

    def rpc(self, method, params):
        self.n += 1
        self.p.stdin.write((json.dumps({"jsonrpc": "2.0", "id": self.n, "method": method, "params": params}) + "\n").encode())
        self.p.stdin.flush()
        return json.loads(self.p.stdout.readline())

    def tool(self, name, arguments=None):
        r = self.rpc("tools/call", {"name": name, "arguments": arguments or {}})["result"]
        return r.get("isError", False), r["content"][0]["text"]

    def close(self):
        self.p.stdin.close()
        self.p.wait(10)


reg_backup = work / "impostazioni.reg"
subprocess.run(["reg", "export", r"HKCU\Software\CartesioCAD", str(reg_backup), "/y"], check=True, capture_output=True)
library = Path(os.environ["APPDATA"]) / "CartesioCAD" / "CartesioCAD" / "schede-manutenzione.json"
library_backup = work / "schede-prima.json"
had_library = library.exists()
if had_library:
    shutil.copy2(library, library_backup)
    library.unlink()
library.parent.mkdir(parents=True, exist_ok=True)
# Libreria personale: una scheda dell'utente per gli apparecchi che le schede interne non conoscono.
library.write_text(json.dumps({"versione": 1, "schede": [{
    "id": "lama-aria", "nome": "Lama d'aria", "famiglia": "Utilizzatori", "descrizione": "Barriera d'aria sopra l'ingresso.",
    "uso": "Si accende dal comando a parete.", "prestazioni": ["Portata d'aria di progetto"], "anomalie": ["Rumore"],
    "controlli": [{"descrizione": "Pulizia dei filtri", "mesi": 6, "esecutore": "manutentore"}], "interventi": [],
    "parole_chiave": "lama d'aria; lama"}]}), encoding="utf-8")


def text_entity(x, y, s):
    return ["0", "TEXT", "8", "Legenda", "10", str(x), "20", str(y), "40", "100", "1", s]


def insert(name, x, y):
    return ["0", "INSERT", "8", "Punti", "2", name, "10", str(x), "20", str(y)]


ents = text_entity(0, 5000, 'Tipo "A": punto luce a soffitto') + text_entity(0, 4800, 'Tipo "B": alimentazione lama d\'aria')
ents += text_entity(0, 4600, 'Tipo "C": oggetto sconosciuto')
for i in range(4):
    ents += text_entity(1000 + i * 500, 1000, "A")
ents += text_entity(3000, 2000, "B")
for i in range(3):
    ents += insert("EMERGENZA_SE", 2000 + i * 300, 3000)
blocks = ["0", "SECTION", "2", "BLOCKS", "0", "BLOCK", "8", "0", "2", "EMERGENZA_SE", "70", "0", "10", "0", "20", "0", "3",
          "EMERGENZA_SE", "0", "CIRCLE", "8", "0", "10", "0", "20", "0", "40", "50", "0", "ENDBLK", "8", "0", "0", "ENDSEC"]
dxf = work / "pianta.dxf"
dxf.write_text("\n".join(blocks + ["0", "SECTION", "2", "ENTITIES", "0", "LINE", "8", "Muri", "10", "0", "20", "0", "11",
                                   "10000", "21", "0"] + ents + ["0", "ENDSEC", "0", "EOF"]) + "\n", encoding="utf-8")
script = work / "assistente.scr"
script.write_text(f'LOGFILEON "{work}/assistente.txt"\nOPEN "{dxf}"\n-IMPIANTONUOVO "{work}/impianto.cdb"\n'
                  '-IMPIANTOCIRCUITO QG_C-1|Luci|FG16OM16|3G2,5|energia|10\n-IMPIANTOCIRCUITO QG_C-2|Prese|FG16OM16|3G4|energia|16\n'
                  '-SELEZIONAULTIMI 1\n-ASSISTENTEATTIVA AUTO\n', encoding="utf-8")
env = dict(os.environ, QT_QPA_PLATFORM="offscreen", QT_QUICK_BACKEND="software", CARTESIO_LANG="it",
           QT_QPA_PLATFORM_PLUGIN_PATH="C:/msys64/ucrt64/share/qt6/plugins/platforms")
app = subprocess.Popen([str(exe_dir / "CartesioCAD.exe"), str(script)], env=env, stdout=open(work / "app.log", "wb"),
                       stderr=subprocess.STDOUT)

try:
    deadline = time.time() + 90
    b = None
    while time.time() < deadline:
        try:
            b = Bridge()
            err, text = b.tool("disegno_info")
            if not err and "pianta" in text:
                break
            b.close()
            b = None
        except Exception:
            b = None
        time.sleep(2)
    check(b is not None, "connettore collegato a CartesioCAD")
    names = [t["name"] for t in b.rpc("tools/list", {})["result"]["tools"]]
    check(all(n in names for n in ["manutenzione_dati", "manutenzione_schede", "manutenzione_proponi"]), "i 3 strumenti nell'elenco")
    print("      strumenti:", len(names))

    err, text = b.tool("manutenzione_dati")
    data = json.loads(text) if not err else {}
    els = data.get("elementi_proposti", [])
    print("      elementi:", json.dumps(els, ensure_ascii=False)[:600])
    print("      non riconosciuti:", data.get("non_riconosciuti"))
    by_card = {}
    for e in els:
        by_card.setdefault(e["scheda"], []).append(e)
    check(not err and data.get("piano_salvato") is None, "dati senza piano salvato")
    check("quadro-bt" in by_card and by_card["quadro-bt"][0]["nome"] == "Quadro QG", "quadro QG dalle sigle dei circuiti")
    check("illuminazione" in by_card and "tipo A" in by_card["illuminazione"][0]["nome"], "punti luce dalla legenda")
    check("lama-aria" in by_card, "voce della legenda riconosciuta con la scheda personale")
    check("illuminazione-sicurezza" in by_card and by_card["illuminazione-sicurezza"][0]["quantita"] == 3, "blocchi di emergenza")
    check("terra" in by_card, "impianto di terra proposto")
    check(any("sconosciuto" in u for u in data.get("non_riconosciuti", [])), "voce della legenda non riconosciuta segnalata")
    check(any(c["id"] == "lama-aria" and c["origine"] == "personale" for c in data.get("schede_disponibili", [])), "scheda personale fra le disponibili")

    err, text = b.tool("manutenzione_schede", {"id": "interruttore-diff"})
    cards = json.loads(text).get("schede", []) if not err else []
    check(len(cards) == 1 and any(c["esecutore"] == "utente" for c in cards[0]["controlli"]), "scheda completa del differenziale")
    err, text = b.tool("manutenzione_schede", {"cerca": "quadro"})
    check(not err and any(c["id"] == "quadro-bt" for c in json.loads(text)["schede"]), "ricerca delle schede")

    plan = {"opera": "Scuola - ampliamento", "committente": "Comune di Prova", "redattore": "Ing. Progettista",
            "elementi": els + [{"id": "E99", "nome": "Gruppo di continuità sala server", "scheda": "ups", "quantita": 1, "unita": "cad",
                                "ubicazione": "sala server"}],
            "schede": [{"id": "quadro-bt", "nome": "Quadro elettrico di bassa tensione", "famiglia": "Quadri e protezioni",
                        "descrizione": "Quadro scritto con l'utente.", "uso": "Chiuso a chiave.", "prestazioni": ["IP 55"],
                        "anomalie": ["Condensa"], "controlli": [{"descrizione": "Termografia", "mesi": 12, "esecutore": "manutentore"}],
                        "interventi": []}]}
    bad = json.loads(json.dumps(plan))
    bad["elementi"][0]["scheda"] = "inesistente"
    err, text = b.tool("manutenzione_proponi", {"descrizione": "prova", "piano": bad})
    check(err and "inesistente" in text, "scheda inesistente rifiutata: " + text[:120])
    bad = json.loads(json.dumps(plan))
    bad["schede"][0]["controlli"][0]["esecutore"] = "idraulico"
    err, text = b.tool("manutenzione_proponi", {"descrizione": "prova", "piano": bad})
    check(err and "idraulico" in text, "esecutore sconosciuto rifiutato")

    err, text = b.tool("manutenzione_proponi", {"descrizione": "prova", "piano": plan})
    check(not err and "applicato" in text, "proponi: " + text[:240])
    base = work / "pianta - piano di manutenzione"
    docx, pdf, csv = base.with_suffix(".docx"), base.with_suffix(".pdf"), base.with_suffix(".csv")
    check(docx.exists(), "Word scritto")
    if docx.exists():
        with zipfile.ZipFile(docx) as z:
            names_in = z.namelist()
            body = z.read("word/document.xml").decode("utf-8")
        check("word/styles.xml" in names_in and "Manuale di manutenzione" in body and "Comune di Prova" in body, "Word con le tre parti")
        check("Quadro scritto con l" in body and "Gruppo di continuit" in body, "scheda modificata e UPS nel Word")
        check("Pulizia dei filtri" in body, "scheda personale nel Word")
    check(pdf.exists() and pdf.stat().st_size > 5000 and pdf.read_bytes()[:5] == b"%PDF-", "PDF scritto")
    check(csv.exists() and "Termografia" in csv.read_text(encoding="utf-8-sig"), "CSV scritto")

    err, text = b.tool("manutenzione_dati")
    saved = json.loads(text).get("piano_salvato") if not err else None
    check(saved and saved.get("committente") == "Comune di Prova" and len(saved["elementi"]) == len(els) + 1, "piano salvato nel disegno")
    if saved:
        origins = {c["id"]: c.get("origine") for c in saved["schede"]}
        check(origins.get("quadro-bt") == "piano" and origins.get("ups") == "CartesioCAD" and origins.get("lama-aria") == "personale",
              "origine delle schede: " + json.dumps(origins))

    err, text = b.tool("salva_nuova_versione", {})
    check(not err, "salvataggio della nuova versione: " + text[:120])
    v2 = work / "pianta-v2.dxf"
    content = v2.read_text(encoding="utf-8", errors="replace") if v2.exists() else ""
    check("CARTESIO_MANUTENZIONE" in content and "Comune di Prova" in content, "piano nel DXF salvato")
    b.close()
finally:
    app.kill()
    app.wait(20)
    subprocess.run(["reg", "delete", r"HKCU\Software\CartesioCAD", "/f"], capture_output=True)
    subprocess.run(["reg", "import", str(reg_backup)], check=True, capture_output=True)
    if library.exists():
        library.unlink()
    if had_library:
        shutil.copy2(library_backup, library)
    print("impostazioni e libreria delle schede rimesse")

print("FALLITE: " + ", ".join(failures) if failures else "TUTTE LE PROVE SUPERATE")
sys.exit(1 if failures else 0)
