"""Clic, trascinamenti, maniglie e snap nella vista vera, senza schermo.
uso: python prova_puntatore.py <cartella del programma> <cartella di lavoro>

Usa i comandi di diagnosi degli script (-CLICK, -DRAG, -HOVER, -SNAPTAB, -PIXEL): eventi del mouse veri mandati alla
vista. Salva le impostazioni del programma prima di cominciare e le rimette alla fine."""
import os, re, shutil, subprocess, sys
from pathlib import Path

exe_dir, work = Path(sys.argv[1]).resolve(), Path(sys.argv[2]).resolve()
if work.exists():
    shutil.rmtree(work)
work.mkdir(parents=True)

failures = 0


def check(cond, label):
    global failures
    print(("OK   " if cond else "NO   ") + label)
    if not cond:
        failures += 1


def dxf_text(short, gap=20.0):
    e = []

    def line(x1, y1, x2, y2):
        e.extend(["0", "LINE", "8", "0", "10", str(x1), "20", str(y1), "11", str(x2), "21", str(y2)])

    line(0, 0, 1000, 0)          # 1: A
    line(0, 300, 1000, 300)      # 2: B, sotto il testo
    e.extend(["0", "TEXT", "8", "0", "10", "300", "20", "290", "40", "40", "1", "ETICHETTA LUNGA"])   # 3
    e.extend(["0", "CIRCLE", "8", "0", "10", "500", "20", "150", "40", "20"])                         # 4
    line(1000, 0, 1000, short)   # 5: corta, con il punto medio vicino alla fine comune con A
    line(0, -200, 1000, -200)    # cornice sotto e sopra: tiene ferma l'estensione
    line(0, 500, 1000, 500)
    e.extend(["0", "LWPOLYLINE", "8", "0", "90", "3", "70", "0", "10", "100", "20", "380", "10", "250", "20", "380",
              "10", "250", "20", "450"])                                                              # 8: polilinea
    e.extend(["0", "LINE", "8", "0", "370", "200", "10", "600", "20", "400", "11", "900", "21", "400"])   # 9: grossa (2 mm)
    line(600, 400 + gap, 900, 400 + gap)                                                                  # 10: sottile accanto
    return "\n".join(["0", "SECTION", "2", "ENTITIES"] + e + ["0", "ENDSEC", "0", "EOF"]) + "\n"


def run(name, short, commands, gap=20.0):
    dxf = work / f"{name}.dxf"
    dxf.write_text(dxf_text(short, gap), encoding="utf-8")
    log = work / f"{name}.txt"
    script = work / f"{name}.scr"
    script.write_text(f'LOGFILEON "{log}"\nOPEN "{dxf}"\nZOOM E\n' + "\n".join(commands) + "\nQUIT\nN\n", encoding="utf-8")
    env = dict(os.environ, QT_QPA_PLATFORM="offscreen", QT_QUICK_BACKEND="software", CARTESIO_LANG="it",
               QT_QPA_PLATFORM_PLUGIN_PATH="C:/msys64/ucrt64/share/qt6/plugins/platforms")
    p = subprocess.Popen([str(exe_dir / "CartesioCAD.exe"), str(script)], env=env, stdout=open(work / f"{name}.log", "wb"),
                         stderr=subprocess.STDOUT)
    try:
        p.wait(60)
    except subprocess.TimeoutExpired:
        p.kill()
        p.wait(20)
    return log.read_text(encoding="utf-8", errors="replace") if log.exists() else ""


reg_backup = work / "impostazioni.reg"
subprocess.run(["reg", "export", r"HKCU\Software\CartesioCAD", str(reg_backup), "/y"], check=True, capture_output=True)
try:
    # Primo giro: quanto vale un pixel con questo disegno e questa finestra.
    out = run("misura", 16, ["-PIXEL"])
    m = re.search(r"-PIXEL: (\S+) mirino (\d+) apertura (\d+) maniglia (\d+)", out)
    check(m is not None, "misura del pixel")
    if not m:
        print(out[-2000:])
        raise SystemExit(1)
    u, pick, aperture, grip = float(m.group(1).replace(",", ".")), int(m.group(2)), int(m.group(3)), int(m.group(4))
    print(f"     1 pixel = {u:.4f} unità; mirino {pick}, apertura {aperture}, maniglia {grip}")

    def pt(x, y, dx=0.0, dy=0.0):   # punto del disegno spostato di (dx, dy) pixel
        return f"{x + dx * u:.6f},{y + dy * u:.6f}"

    short = 12 * u   # linea corta di 12 pixel: il punto medio è a 6 pixel dalla fine comune
    steps = [
        # 1. clic su una linea
        ("clic", f"-CLICK {pt(500, 0)}"), ("", "-ESC"),
        # 2. clic mosso di 8 pixel nel vuoto: resta un clic (finestra aperta in attesa del secondo angolo)
        ("mosso", f"-DRAG {pt(200, 150)} {pt(200, 150, 8, 0)} -"), ("", "-ESC"),
        # 3. clic mosso di 10 pixel partendo da una linea: seleziona la linea e basta
        ("mosso-su-linea", f"-DRAG {pt(700, 0)} {pt(700, 0, 7, 7)} -"), ("", "-ESC"),
        # 4. tratto di 15 pixel fatto in fretta: ancora un clic; tenendo premuto 300 ms: finestra chiusa al rilascio
        ("corto-veloce", f"-DRAG {pt(200, 150)} {pt(200, 150, 15, 0)} -"), ("", "-ESC"),
        ("corto-tenuto", f"-DRAG 300ms {pt(200, 150)} {pt(200, 150, 15, 0)} -"), ("", "-ESC"),
        # 5. trascinamento diritto ma tremolante intorno al cerchio: finestra rettangolare
        ("finestra", f"-DRAG {pt(450, 100)} {pt(500, 155, 0, 8)} {pt(560, 200)} -"), ("", "-ESC"),
        # 6. trascinamento orizzontale tremolante da destra a sinistra attraverso il cerchio: finestra (intersezione)
        ("orizzontale", f"-DRAG {pt(600, 150)} {pt(500, 150, 0, 6)} {pt(400, 150, 0, -3)} -"), ("", "-ESC"),
        # 7. anello intorno al cerchio: lazo
        ("lazo", f"-DRAG {pt(440, 100)} {pt(570, 100)} {pt(570, 210)} {pt(440, 210)} {pt(445, 110)} -"), ("", "-ESC"),
        # 8. testo sopra una linea: sulla linea vince la linea, nel riquadro (5 pixel più su) il testo
        ("testo-linea", f"-CLICK {pt(400, 300)}"), ("", "-ESC"),
        ("testo-riquadro", f"-CLICK {pt(400, 300, 0, 5)}"), ("", "-ESC"),
        # 9. maniglia: a 6 pixel dal quadratino si prende, a 10 no
        ("", f"-CLICK {pt(500, 0)}"),
        ("maniglia-vicina", f"-HOVER {pt(0, 0, 6, 5)}"),
        ("maniglia-lontana", f"-HOVER {pt(0, 0, 10, 0)}"),
        ("", "-ESC"),
        # 9b. finestra aperta con un clic nel vuoto: muovendo il mouse si evidenzia quello che prenderebbe
        ("", f"-CLICK {pt(440, 100)}"),
        ("anteprima-finestra", f"-HOVER {pt(570, 210)}"),
        ("anteprima-intersezione", f"-HOVER {pt(200, -50)}"),   # da destra a sinistra: tocca la linea A e basta
        ("", "-ESC"),
        # 9c. doppio clic su una polilinea: parte la modifica della polilinea con l'oggetto già scelto
        ("doppio-clic-polilinea", f"-DBLCLICK {pt(180, 380)}"),
        ("", "-ESC"), ("", "-ESC"),   # il primo chiude il comando, il secondo toglie la selezione
        # 9d. linea grossa (2 mm = 8 pixel con gli spessori a schermo) e sottile a 5 pixel: a 3 pixel dall'asse della
        # grossa (2 dalla sottile) senza spessori vince la sottile, con gli spessori la grossa (si è sull'inchiostro)
        ("", "LWDISPLAY"), ("", "0"),
        ("inchiostro-spento", f"-CLICK {pt(750, 400, 0, 3)}"), ("", "-ESC"),
        ("", "LWDISPLAY"), ("", "1"),
        ("inchiostro-acceso", f"-CLICK {pt(750, 400, 0, 3)}"), ("", "-ESC"),
        ("", "LWDISPLAY"), ("", "0"),
        # 10. snap durante LINEA: priorità, tenuta e Tab
        ("", "OSMODE"), ("", "3"), ("", "ORTHOMODE"), ("", "0"), ("", "SNAPMODE"), ("", "0"),
        ("", "LINE"), ("", f"{pt(800, 150)}"),
        ("snap-pari", f"-HOVER {pt(1000, 0, 2, 3.5)}"),        # fine a 4,0 px e medio a 3,2 px: quasi pari, vince Fine
        ("snap-medio", f"-HOVER {pt(1000, short / 2, 1, 0)}"),  # sul punto medio
        ("snap-tenuto", f"-HOVER {pt(1000, 0, 1, 2)}"),         # più vicino alla fine di meno di 5 px: resta Medio
        ("snap-fine", f"-HOVER {pt(1000, 0, 0, -3)}"),          # fine nettamente più vicina
        ("snap-tab", "-SNAPTAB"),
        ("snap-lontano", f"-HOVER {pt(1000, 0, 0, -(aperture - 2))}"),
        ("", "-ESC"),
        # 11. zoom (per ultimo: cambia la scala): rotellina, touchpad (angoli piccoli, soli pixel) e pizzico
        ("zoom-scatto", "-WHEEL 1"),
        ("zoom-angolo", "-WHEEL ANGOLO 30"),
        ("zoom-pixel", "-WHEEL PIXEL -40"),
        ("zoom-pizzico", "-WHEEL PIZZICO 0.1"),
    ]
    marks = []
    commands = []
    for name, command in steps:
        if name:
            commands.append("-PIXEL")   # segnalibro nel registro prima di ogni passo con un nome
            marks.append(name)
        commands.append(command)
    out = run("prova", short, commands, 5 * u)
    parts = re.split(r"-PIXEL: [^\n]*\n", out)
    result = {name: parts[i + 1] if i + 1 < len(parts) else "" for i, name in enumerate(marks)}

    def has(name, *words, absent=()):
        text = result.get(name, "")
        ok = all(w in text for w in words) and not any(w in text for w in absent)
        if not ok:
            print("     [" + name + "] " + text.strip().replace("\n", " | ")[:300])
        return ok

    check(has("clic", "1 selezionati", absent=["finestra"]), "clic su una linea: selezionata")
    check(has("mosso", "finestra aperta"), "clic mosso di 8 pixel nel vuoto: resta un clic")
    check(has("mosso-su-linea", "selezione 1", absent=["finestra"]), "clic mosso partendo da una linea: seleziona la linea")
    check(has("corto-veloce", "finestra aperta"), "15 pixel fatti in fretta: ancora un clic")
    check(has("corto-tenuto", absent=["finestra aperta"]), "15 pixel tenendo premuto: trascinamento")
    check(has("finestra", "selezione 4", absent=["finestra aperta"]), "trascinamento diritto e tremolante: finestra sul cerchio")
    check(has("orizzontale", "selezione 4", absent=["finestra aperta"]), "trascinamento orizzontale: finestra, non lazo")
    check(has("lazo", "selezione 4", absent=["finestra aperta"]), "anello: lazo sul cerchio")
    check(has("testo-linea", "selezione: 2;"), "testo sopra una linea: sulla linea vince la linea")
    check(has("testo-riquadro", "selezione: 3;"), "testo sopra una linea: nel riquadro vince il testo")
    check(has("maniglia-vicina", "maniglia sotto il mouse"), "maniglia presa a 6 pixel")
    check(has("maniglia-lontana", absent=["maniglia sotto il mouse"]), "maniglia non presa a 10 pixel")
    check(has("anteprima-finestra", "anteprima della finestra: 1 oggetti"), "anteprima della finestra: il cerchio")
    check(has("anteprima-intersezione", "anteprima della finestra: 1 oggetti"), "anteprima dell'intersezione: la linea toccata")
    check(has("doppio-clic-polilinea", "comando attivo: Opzione [Chiudi"), "doppio clic su una polilinea: modifica polilinea")
    check(has("inchiostro-spento", "selezione: 10;"), "linea grossa senza spessori a schermo: vince la sottile più vicina")
    check(has("inchiostro-acceso", "selezione: 9;"), "linea grossa con gli spessori a schermo: si prende sull'inchiostro")

    def pixel_after(name):
        m = re.search(r"-WHEEL [^:]*: pixel (\S+)", result.get(name, ""))
        return float(m.group(1).replace(",", ".")) if m else 0.0

    z1, z2, z3, z4 = (pixel_after(n) for n in ("zoom-scatto", "zoom-angolo", "zoom-pixel", "zoom-pizzico"))
    near = lambda a, b: b > 0 and abs(a / b - 1.0) < 1e-6
    check(near(u / z1, 1.2), "rotellina: uno scatto ingrandisce di 1,2")
    check(near(z1 / z2, 1.2 ** 0.25), "touchpad con angoli piccoli: un quarto di scatto")
    check(near(z3 / z2, 1.2 ** 0.5), "touchpad con i soli pixel: 40 pixel indietro = mezzo scatto")
    check(near(z3 / z4, 1.1), "pizzico: 10% più grande")
    check(has("snap-pari", "snap: Punto finale"), "snap quasi alla stessa distanza: vince Fine")
    check(has("snap-medio", "snap: Punto medio"), "snap sul punto medio")
    check(has("snap-tenuto", "snap: Punto medio"), "snap tenuto: resta Medio finché Fine non è nettamente più vicino")
    check(has("snap-fine", "snap: Punto finale"), "snap: passa a Fine quando è più vicino di 5 pixel")
    check(has("snap-tab", "usato", "snap: Punto medio"), "Tab: passa allo snap successivo")
    check(has("snap-lontano", "snap: Punto finale"), f"snap agganciato a {aperture - 2} pixel (apertura {aperture})")
finally:
    subprocess.run(["reg", "delete", r"HKCU\Software\CartesioCAD", "/f"], capture_output=True)
    subprocess.run(["reg", "import", str(reg_backup)], check=True, capture_output=True)
    print("impostazioni rimesse")

print("TUTTE LE PROVE SUPERATE" if failures == 0 else f"{failures} PROVE FALLITE")
sys.exit(1 if failures else 0)
