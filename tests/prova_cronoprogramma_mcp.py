"""Prova degli strumenti cronoprogramma_* dal connettore, senza schermo.

CartesioCAD parte fuori schermo con un DXF e il connettore attivo in modo AUTO (proposte applicate senza finestra);
questo script fa la parte di Claude: avvia cartesio-mcp.exe della stessa cartella e chiama gli strumenti.
Impostazioni del programma (registro) e archivio delle rese salvati prima e rimessi dopo.

uso (Windows, Python di MSYS2): python tests/prova_cronoprogramma_mcp.py <cartella con CartesioCAD.exe e cartesio-mcp.exe> <cartella di lavoro>
La cartella di lavoro viene cancellata e ricreata.
"""
import json, os, shutil, subprocess, sys, time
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


# Impostazioni e archivio delle rese: copia prima della prova.
reg_backup = work / "impostazioni.reg"
subprocess.run(["reg", "export", r"HKCU\Software\CartesioCAD", str(reg_backup), "/y"], check=True, capture_output=True)
rates = Path(os.environ["APPDATA"]) / "CartesioCAD" / "CartesioCAD" / "rese-cronoprogramma.json"
rates_backup = work / "rese-prima.json"
had_rates = rates.exists()
if had_rates:
    shutil.copy2(rates, rates_backup)
    rates.unlink()

dxf = work / "pianta.dxf"
dxf.write_text("\n".join(["0", "SECTION", "2", "ENTITIES", "0", "LINE", "8", "Muri", "10", "0", "20", "0", "11", "10000",
                          "21", "0", "0", "ENDSEC", "0", "EOF"]) + "\n", encoding="utf-8")
prezzario = work / "prezzario.csv"
prezzario.write_bytes(("Codice;Descrizione;U.M.;Prezzo;Incidenza manodopera %\r\n"
                       "E.01.010;Tubo in PVC rigido a vista diametro 25 mm;m;12,00;35\r\n"
                       "E.03.001;Posa di quadro di distribuzione fino a 24 moduli;cad;180,00;80\r\n").encode("cp1252"))
script = work / "assistente.scr"
script.write_text(f'LOGFILEON "{work}/assistente.txt"\nOPEN "{dxf}"\n-IMPIANTONUOVO "{work}/impianto.cdb"\n'
                  '-IMPIANTOCIRCUITO C1|Luci|FG16OM16|3G2,5|energia|10\n-IMPIANTOCIRCUITO C2|Prese|FG16OM16|3G4|energia|16\n'
                  '-SELEZIONAULTIMI 1\n-TRATTA tubo|rigido|25|C1;C2\n-ASSISTENTEATTIVA AUTO\n', encoding="utf-8")
env = dict(os.environ, QT_QPA_PLATFORM="offscreen", QT_QUICK_BACKEND="software", CARTESIO_LANG="it",
           QT_QPA_PLATFORM_PLUGIN_PATH="C:/msys64/ucrt64/share/qt6/plugins/platforms")
app = subprocess.Popen([str(exe_dir / "CartesioCAD.exe"), str(script)], env=env, stdout=open(work / "app.log", "wb"),
                       stderr=subprocess.STDOUT)

plan = {
    "titolo": "Impianto elettrico - prova",
    "redatto_da": "Progettista",
    "ruolo": "progettista",
    "inizio": "2027-01-11",
    "calendario": {"patrono": "07/12", "chiusure": [{"dal": "2027-08-09", "al": "2027-08-20", "motivo": "ferie"}],
                   "maltempo_percento": [30, 25, 15, 10, 5, 5, 0, 0, 5, 10, 20, 30]},
    "imprese": [{"nome": "Elettrica Rossi", "squadre": 1}, {"nome": "Edile Bianchi", "squadre": 1}],
    "lavorazioni": [
        {"id": "M0", "nome": "Consegna dei lavori", "tipo": "traguardo"},
        {"id": "A0", "nome": "Allestimento del cantiere", "impresa": "Edile Bianchi", "giorni": 2, "origine_giorni": "manuale",
         "dopo": ["M0"], "area": "Cortile"},
        {"id": "A3", "nome": "Scavi e cavidotti", "impresa": "Edile Bianchi", "all_aperto": True, "area": "Cortile",
         "voci": [{"descrizione": "Scavo e cavidotto Ø125", "quantita": 60, "unita": "m", "ore_unita": 0.8, "origine": "stima"}],
         "dopo": ["A0"]},
        {"id": "A1", "nome": "Posa tubazioni", "impresa": "Elettrica Rossi", "area": "Piano terra",
         "voci": [{"descrizione": "Tubo rigido Ø25", "quantita": 400, "unita": "m", "ore_unita": 0.14, "origine": "prezzario",
                   "riferimento": "E.01.010"}], "dopo": ["A0"]},
        {"id": "F1", "nome": "Fornitura quadro generale", "tipo": "fornitura", "giorni": 30, "dopo": ["M0"]},
        {"id": "A4", "nome": "Infilaggio cavi", "impresa": "Elettrica Rossi", "area": "Piano terra",
         "voci": [{"descrizione": "Cavo FG16OM16 3G2,5", "quantita": 1200, "unita": "m", "ore_unita": 0.05, "origine": "manuale"}],
         "dopo": [{"id": "A1", "tipo": "SS", "ritardo": 3}, "A3"]},
        {"id": "A5", "nome": "Posa e collegamento quadro", "impresa": "Elettrica Rossi", "area": "Piano terra",
         "voci": [{"descrizione": "Posa quadro", "quantita": 1, "unita": "cad", "ore_unita": 4.8, "origine": "prezzario",
                   "riferimento": "E.03.001"}], "dopo": ["F1", "A4"]},
        {"id": "A6", "nome": "Prove e collaudo", "impresa": "Elettrica Rossi", "giorni": 2, "origine_giorni": "manuale",
         "dopo": ["A5"]},
        {"id": "M1", "nome": "Fine lavori", "tipo": "traguardo", "dopo": ["A6"]},
    ],
}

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
    check(all(n in names for n in ["cronoprogramma_dati", "cronoprogramma_rese", "cronoprogramma_prezzario",
                                   "cronoprogramma_calcola", "cronoprogramma_proponi"]), "i 5 strumenti nell'elenco")
    print("      strumenti:", len(names))

    err, text = b.tool("cronoprogramma_dati")
    data = json.loads(text) if not err else {}
    props = {t["id"]: t for t in data.get("lavorazioni_proposte", [])}
    print("      lavorazioni proposte:", json.dumps(data.get("lavorazioni_proposte"), ensure_ascii=False)[:400])
    check(not err and data.get("impianto") != "nessuno" and data.get("cronoprogramma_salvato") is None, "dati con l'impianto, senza piano")
    check("A1" in props and any(v["descrizione"].startswith("Tubo rigido") and v["unita"] == "m" and v["quantita"] == 10
                                for v in props["A1"]["voci"]),
          "lavorazione delle tubazioni dalla distinta")
    check("A4" in props and props["A4"].get("dopo") == ["A1"] and len(props["A4"]["voci"]) == 2, "posa dei due cavi dopo le tubazioni")
    check(all("ore_unita" not in v for t in props.values() for v in t["voci"]), "senza archivio nessuna resa inventata")

    err, text = b.tool("cronoprogramma_prezzario", {"file": str(prezzario), "costo_orario": 30, "cerca": "tubo rigido 25"})
    pz = json.loads(text) if not err else {}
    check(not err and pz.get("voci") == 2 and abs(pz["trovate"][0]["ore_unita"] - 0.14) < 1e-9, "prezzario cp1252: voci e ore " + text[:160])
    err, text = b.tool("cronoprogramma_prezzario", {"cerca": "quadro"})
    check(not err and json.loads(text)["trovate"][0]["codice"] == "E.03.001", "prezzario ricordato, ricerca con accenti")

    err, text = b.tool("cronoprogramma_calcola", {"piano": plan})
    res = json.loads(text) if not err else {}
    check(not err, "calcola: " + text[:200])
    if res:
        t = {x["id"]: x for x in res["lavorazioni"]}
        # A0: 2 giorni lunedì 11 e martedì 12; A1: 56 h / 16 = 3,5 giorni da mercoledì 13 -> lunedì 18.
        check(t["A0"]["inizio"] == "2027-01-11" and t["A0"]["fine"] == "2027-01-12", "allestimento 11-12/01")
        check(t["A1"]["inizio"] == "2027-01-13" and t["A1"]["fine"] == "2027-01-18", "tubazioni 13-18/01 " + t["A1"]["fine"])
        # Fornitura: 30 giorni naturali dall'11/01 -> 09/02.
        check(t["F1"]["fine"] == "2027-02-09", "fornitura del quadro fino al 09/02")
        # A3 all'aperto a gennaio (30% persi): 48 h / 16 = 3 giorni -> 5 lavorativi (0,7 al giorno) dal 13: 13..19.
        check(t["A3"]["fine"] == "2027-01-19", "cavidotti con il maltempo fino al 19/01 " + t["A3"]["fine"])
        check(res["uomini_giorno"] > 0 and res["picco_operai"] >= 4, "uomini-giorno e picco")
        check("M1" in res["percorso_critico"], "fine lavori sul percorso critico")
        check(any("2 imprese" in w for w in res["avvisi"]), "avviso PSC per due imprese")
        check(any("stimata" in w for w in res["avvisi"]), "avviso sulle durate stimate")
        check(len(res["sovrapposizioni_stessa_area"]) == 0, "nessuna sovrapposizione (aree diverse)")
        print("      fine:", res["fine"], res["giorni_lavorativi"], "gg", res["uomini_giorno"], "u-g")

    bad = json.loads(json.dumps(plan))
    bad["lavorazioni"][1]["dopo"] = ["M1"]
    err, text = b.tool("cronoprogramma_calcola", {"piano": bad})
    check(err and "circolari" in text, "precedenze circolari rifiutate")
    err, text = b.tool("cronoprogramma_calcola", {"piano": {"inizio": "31/02/2027", "lavorazioni": [{"id": "A"}]}})
    check(err and "data" in text, "data sbagliata rifiutata")

    err, text = b.tool("cronoprogramma_proponi", {"descrizione": "prova", "piano": plan, "disegno": "aperto", "riferimento": True})
    check(not err and "applicato" in text, "proponi nel disegno aperto: " + text[:200])
    csv = work / "pianta - cronoprogramma.csv"
    pdf = work / "pianta - cronoprogramma.pdf"
    check(csv.exists() and "Posa tubazioni" in csv.read_text(encoding="utf-8-sig"), "CSV scritto")
    check(pdf.exists() and pdf.stat().st_size > 5000, "PDF scritto")
    check(rates.exists() and "fg16om16" in rates.read_text(encoding="utf-8").lower(), "resa manuale nell'archivio")

    err, text = b.tool("cronoprogramma_dati")
    saved = json.loads(text).get("cronoprogramma_salvato") if not err else None
    check(saved and saved.get("riferimento", {}).get("date", {}).get("A1") == ["2027-01-13", "2027-01-18"], "piano salvato con il riferimento")

    # Direzione lavori: tubazioni iniziate il 13 e finite il 20 (2 giorni di ritardo), cavi al 50%.
    prog = {"data": "2027-01-22", "lavorazioni": [{"id": "M0", "inizio_effettivo": "2027-01-11"},
                                                   {"id": "A0", "inizio_effettivo": "2027-01-11", "fine_effettiva": "2027-01-12"},
                                                   {"id": "A1", "inizio_effettivo": "2027-01-13", "fine_effettiva": "2027-01-20"},
                                                   {"id": "A4", "inizio_effettivo": "2027-01-18", "avanzamento_percento": 50}]}
    err, text = b.tool("cronoprogramma_calcola", {"avanzamento": prog})
    res2 = json.loads(text) if not err else {}
    check(not err, "calcola con l'avanzamento sul piano salvato: " + text[:200])
    if res2:
        t = {x["id"]: x for x in res2["lavorazioni"]}
        check(t["A1"]["stato"] == "finita" and t["A1"]["scostamento_giorni"] == 2, "tubazioni finite con 2 giorni di ritardo")
        check(t["A4"]["stato"] == "in corso", "cavi in corso")
    err, text = b.tool("cronoprogramma_proponi", {"descrizione": "avanzamento", "avanzamento": prog, "disegno": "aperto"})
    check(not err and "rese salvate" in text, "proponi l'avanzamento: " + text[:240])
    err, text = b.tool("cronoprogramma_rese", {"cerca": "tubo"})
    rr = json.loads(text) if not err else {}
    tube = [r for r in rr.get("rese", []) if "Tubo" in r["descrizione"]]
    # 6 giorni reali × 2 operai × 8 h = 96 h su 400 m = 0,24 h/m.
    check(tube and abs(tube[0]["ore_unita"] - 0.24) < 1e-6 and tube[0]["origine"] == "cantiere", "resa osservata delle tubazioni 0,24 h/m")

    err, text = b.tool("salva_nuova_versione", {})
    check(not err, "salvataggio della nuova versione: " + text[:120])
    v2 = work / "pianta-v2.dxf"
    content = v2.read_text(encoding="utf-8", errors="replace") if v2.exists() else ""
    check("CARTESIO_CRONOPROGRAMMA" in content and "CRONO-CRITICO" in content, "piano e diagramma nel DXF salvato")
    b.close()
    shutil.copy2(pdf, work / "gantt.pdf")
finally:
    app.kill()
    app.wait(20)
    subprocess.run(["reg", "delete", r"HKCU\Software\CartesioCAD", "/f"], capture_output=True)
    subprocess.run(["reg", "import", str(reg_backup)], check=True, capture_output=True)
    if rates.exists():
        rates.unlink()
    if had_rates:
        shutil.copy2(rates_backup, rates)
    print("impostazioni e archivio delle rese rimessi")

print("FALLITE: " + ", ".join(failures) if failures else "TUTTE LE PROVE SUPERATE")
sys.exit(1 if failures else 0)
