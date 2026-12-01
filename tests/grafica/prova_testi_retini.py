# /// script
# requires-python = ">=3.10"
# dependencies = ["numpy", "pillow"]
# ///
"""Testi e retini di CartesioCAD senza schermo (Windows, Direct3D 11).

    uv run tests/grafica/prova_testi_retini.py [CartesioCAD.exe] [--immagini cartella]

I disegni sono generati qui, quindi si sa dove deve stare ogni cosa; una cornice rossa dà la posizione nell'immagine.

Testi: una griglia di testi azzurri (a tratti e TrueType) fra molte linee verdi, disegnata in più fotogrammi cambiando
zoom. In ogni fotogramma ogni testo visibile deve stare nella sua casella e le strisce fra le caselle devono restare
vuote. I fotogrammi con lo stesso zoom devono essere uguali.

Retini: pieni, a motivo, con isole e con contorni attorno ai testi (anche fuori dal retino, dove non si deve riempire
niente), disegnati con la GPU e senza. Si controllano l'interno, i buchi e l'esterno.

Impostazioni di CartesioCAD: come in prova_grafica.py.

Con --immagini le immagini restano nella cartella indicata, per confrontarle con quelle di un'altra versione di Qt.
"""
import argparse
import math
import os
import pathlib
import re
import subprocess
import sys
import tempfile

import numpy as np
from PIL import Image

from prova_grafica import ROOT, read_settings, restore_settings, stop_if_running

COLUMNS, ROWS, CELL_W, CELL_H = 18, 16, 50.0, 30.0
WIDTH, HEIGHT = COLUMNS * CELL_W, ROWS * CELL_H
# Come nella prova che mostrava i testi spariti: il difetto compariva dal secondo fotogramma.
FACTORS = (1, 0.5, 0.3, 0.15, 3, 1.0001, 1, 1, 2, 1)
BAND = 100.0  # striscia vuota sotto i retini: lì ci sono le ultime righe dei comandi


class Dxf:
    def __init__(self):
        self.out = ["0", "SECTION", "2", "TABLES", "0", "TABLE", "2", "STYLE", "70", "2"]
        for name, font in (("TRATTI", "txt.shx"), ("TRUETYPE", "arial.ttf")):
            self.add(0, "STYLE", 2, name, 70, 0, 40, 0, 41, 1, 50, 0, 71, 0, 42, 2.5, 3, font, 4, "")
        self.add(0, "ENDTAB", 0, "ENDSEC", 0, "SECTION", 2, "ENTITIES")

    def add(self, *pairs):
        self.out.extend(str(x) for x in pairs)

    def line(self, x1, y1, x2, y2, color):
        self.add(0, "LINE", 8, 0, 62, color, 10, x1, 20, y1, 11, x2, 21, y2)

    def frame(self, w, h):
        for a in ((0, 0, w, 0), (w, 0, w, h), (w, h, 0, h), (0, h, 0, 0)):
            self.line(*a, 1)

    def hatch(self, loops, color, pattern=None):
        """`loops`: (flag, vertici). `pattern`: passo delle linee a 45 gradi, altrimenti pieno."""
        self.add(0, "HATCH", 8, 0, 62, color, 2, "ANSI31" if pattern else "SOLID", 70, 0 if pattern else 1, 91, len(loops))
        for flags, points in loops:
            self.add(92, flags, 72, 0, 73, 1, 93, len(points))
            for x, y in points:
                self.add(10, x, 20, y + BAND)
            self.add(97, 0)
        self.add(75, 0, 76, 1)
        if pattern:
            step = pattern * 0.70710678
            self.add(52, 0, 41, 1, 77, 0, 78, 1, 53, 45, 43, 0, 44, 0, 45, -step, 46, step, 79, 0)
        self.add(98, 0)

    def save(self, path):
        self.add(0, "ENDSEC", 0, "EOF", "")
        path.write_text("\n".join(self.out), encoding="ascii")


def box(x, y, w, h):
    return [(x, y), (x + w, y), (x + w, y + h), (x, y + h)]


def write_texts(path):
    d = Dxf()
    d.frame(WIDTH, HEIGHT)
    for row in range(ROWS):
        for col in range(COLUMNS):
            x, y = col * CELL_W, row * CELL_H
            # Il testo sta nella metà bassa della casella, le linee in quella alta: in mezzo e ai lati non c'è niente.
            d.add(0, "TEXT", 8, 0, 62, 4, 7, "TRUETYPE" if (row + col) % 2 else "TRATTI",
                  10, x + 12, 20, y + 4, 40, 6, 1, f"N{row % 10}{col % 10}")
            for k in range(150):
                d.line(x + 12 + k * 0.16, y + 20, x + 12.1 + k * 0.16, y + 25, 3)
    d.save(path)


def write_hatches(path):
    """Restituisce le zone da controllare: nome, rettangolo, tipo ("pieno", "motivo" o "vuoto")."""
    d = Dxf()
    d.frame(600, 400 + BAND)
    outer, text = 3, 11  # contorno esterno e contorno attorno a un testo
    # 1: pieno con un testo dentro (buco) e uno fuori, che non deve riempire nulla.
    d.hatch([(outer, box(20, 220, 160, 160)), (text, box(80, 280, 40, 40)), (text, box(200, 340, 30, 30))], 4)
    # 2: lo stesso a motivo.
    d.hatch([(outer, box(250, 220, 160, 160)), (text, box(310, 280, 40, 40)), (text, box(430, 340, 30, 30))], 4, 6)
    # 3: pieno con un'isola vera e un'altra isola piena dentro.
    d.hatch([(outer, box(20, 20, 160, 160)), (2, box(60, 60, 80, 80)), (2, box(85, 85, 30, 30))], 4)
    # 4: a motivo, di forma non convessa (a L).
    d.hatch([(outer, [(250, 20), (410, 20), (410, 80), (310, 80), (310, 180), (250, 180)])], 4, 6)
    # 5: tanti retini piccoli, per avere molti gruppi nella scena.
    for row in range(20):
        for col in range(5):
            d.hatch([(outer, box(490 + col * 20, 5 + row * 19, 12, 12))], 4, 5 if (row + col) % 2 else None)
    d.save(path)
    zones = [
        ("1 interno", (30, 230, 40, 140), "pieno"), ("1 buco del testo", (82, 282, 36, 36), "vuoto"),
        ("1 testo fuori dal retino", (190, 330, 50, 50), "vuoto"),
        ("2 interno", (260, 230, 40, 140), "motivo"), ("2 buco del testo", (312, 282, 36, 36), "vuoto"),
        ("2 testo fuori dal retino", (420, 330, 50, 50), "vuoto"),
        ("3 bordo", (25, 25, 30, 150), "pieno"), ("3 isola", (64, 64, 18, 72), "vuoto"), ("3 centro", (88, 88, 24, 24), "pieno"),
        ("4 lato verticale", (255, 90, 50, 85), "motivo"), ("4 base", (320, 25, 85, 50), "motivo"),
        ("4 fuori dalla L", (314, 84, 96, 94), "vuoto"),
        ("fra i retini 1 e 3", (5, 185, 235, 30), "vuoto"), ("fra i retini 2 e 4", (245, 185, 235, 30), "vuoto"),
        ("fra le colonne sinistre", (184, 5, 60, 320), "vuoto"),
    ]
    for row in range(20):
        for col in range(5):
            x, y = 490 + col * 20, 5 + row * 19
            zones.append((f"5 retino {row},{col}", (x + 1, y + 1, 10, 10), "motivo" if (row + col) % 2 else "pieno"))
            zones.append((f"5 spazio {row},{col}", (x + 13.5, y, 5, 12), "vuoto"))
    return [(name, (x, y + BAND, w, h), kind) for name, (x, y, w, h), kind in zones]


def colors(path):
    a = np.asarray(Image.open(path).convert("RGB")).astype(int)
    r, g, b = a[..., 0], a[..., 1], a[..., 2]
    return a, (r > 90) & (r > 2 * g) & (r > 2 * b), (g > 60) & (b > 60) & (g > 1.5 * r) & (abs(g - b) < 60)


class View:
    """Dalle coordinate del disegno ai pixel, con la cornice rossa di un'immagine a zoom 1."""

    def __init__(self, red, width, height):
        # Le righe e le colonne della cornice sono rosse quasi per intero: altro rosso (assi, bordi) non conta.
        ys = np.flatnonzero(red.sum(axis=1) > red.shape[1] * 0.3)
        xs = np.flatnonzero(red.sum(axis=0) > red.shape[0] * 0.3)
        if xs.size < 2 or ys.size < 2:
            raise ValueError("cornice rossa non trovata")
        self.shape = red.shape
        self.left, self.bottom = float(xs[0]), float(ys[-1])
        self.scale = (xs[-1] - xs[0]) / width
        if abs((ys[-1] - ys[0]) / height / self.scale - 1) > 0.01:
            raise ValueError("cornice rossa deformata")

    def rect(self, x, y, w, h, factor=1.0):
        """Rettangolo in pixel (x0, y0, x1, y1), con lo zoom attorno al centro della vista."""
        cx, cy = self.shape[1] / 2, self.shape[0] / 2
        x0, x1 = (cx + (self.left + v * self.scale - cx) * factor for v in (x, x + w))
        y0, y1 = (cy + (self.bottom - v * self.scale - cy) * factor for v in (y + h, y))
        return x0, y0, x1, y1

    def cut(self, mask, rect):
        """Parte dell'immagine nel rettangolo. None se il rettangolo non è tutto visibile."""
        # Un pixel in meno per lato: al bordo contano arrotondamenti e sfumature.
        x0, y0 = math.ceil(rect[0]) + 1, math.ceil(rect[1]) + 1
        x1, y1 = math.floor(rect[2]) - 1, math.floor(rect[3]) - 1
        if x0 < 0 or y0 < 0 or x1 > self.shape[1] or y1 > self.shape[0]:
            return None
        return mask[y0:y1, x0:x1] if x1 > x0 and y1 > y0 else None


def check_texts(images):
    problems, checked = [], []
    first, red, _ = colors(images[0])
    view = View(red, WIDTH, HEIGHT)
    for number, (factor, path) in enumerate(zip(FACTORS, images)):
        pixels, _, text = colors(path)
        if factor == 1 and np.any(pixels != first):
            problems.append(f"fotogramma {number}: {int(np.any(pixels != first, axis=2).sum())} pixel diversi dal primo")
        if view.scale * factor < 0.6:
            continue  # caselle troppo piccole: i testi diventano segni
        missing = misplaced = seen = 0
        for row in range(ROWS):
            for col in range(COLUMNS):
                x, y = col * CELL_W, row * CELL_H
                inside = view.cut(text, view.rect(x + 10, y + 2, 34, 10, factor))
                # Strisce vuote: a sinistra del testo e fra il testo e le linee.
                strips = [view.cut(text, view.rect(*r, factor)) for r in ((x + 2, y + 2, 8, 26), (x + 2, y + 12.5, 46, 6))]
                if inside is None or any(s is None for s in strips):
                    continue
                seen += 1
                missing += inside.mean() < 0.04
                misplaced += any(s.any() for s in strips)
        checked.append((number, seen))
        if missing:
            problems.append(f"fotogramma {number} (zoom {factor}): {missing} testi mancanti su {seen}")
        if misplaced:
            problems.append(f"fotogramma {number} (zoom {factor}): testi fuori posto attorno a {misplaced} caselle su {seen}")
    if sum(seen > 50 for _, seen in checked) < 5:
        problems.append(f"troppi pochi testi controllati {checked}: la prova non vale")
    return problems, f"{sum(seen for _, seen in checked)} testi controllati in {len(checked)} fotogrammi"


def check_hatches(path, zones):
    problems = []
    _, red, fill = colors(path)
    view = View(red, 600, 400 + BAND)
    for name, rect, kind in zones:
        part = view.cut(fill, view.rect(*rect))
        share = float(part.mean()) if part is not None and part.size else -1.0
        if share < 0:
            problems.append(f"{name}: zona non visibile, la prova non vale")
        elif kind == "pieno" and share < 0.98:
            problems.append(f"{name}: pieno solo al {share:.0%}")
        elif kind == "motivo" and not 0.03 < share < 0.85:
            problems.append(f"{name}: motivo al {share:.0%}")
        elif kind == "vuoto" and share > 0:
            problems.append(f"{name}: non è vuoto ({int(part.sum())} pixel)")
    return problems, f"{len(zones)} zone controllate"


def environment():
    env = dict(os.environ, QT_QPA_PLATFORM="offscreen", QT_QPA_FONTDIR=r"C:\Windows\Fonts",
               CARTESIO_UI="widgets")
    for name in ("QT_SCALE_FACTOR", "CARTESIO_RENDER", "CARTESIO_TEXT", "CARTESIO_SAFEBATCH"):
        env.pop(name, None)
    # Come in prova_grafica.py: il plugin "offscreen" sta solo in MSYS2.
    msys = pathlib.Path(os.environ.get("MSYS2_ROOT") or "C:/msys64") / "ucrt64"
    plugins = msys / "share" / "qt6" / "plugins"
    if not (plugins / "platforms" / "qoffscreen.dll").exists():
        raise SystemExit(f"Manca il plugin offscreen di Qt in {plugins}")
    env["QT_PLUGIN_PATH"] = str(plugins)
    env["PATH"] = f"{msys / 'bin'};" + env["PATH"]
    return env


def run(exe, folder, name, commands, extra):
    """Esegue uno script e restituisce il registro."""
    log, script = folder / f"{name}.log", folder / f"{name}.scr"
    log.unlink(missing_ok=True)  # il programma aggiunge in fondo: conta solo questa prova
    script.write_text(f'LOGFILEON "{log}"\n{commands}\nQUIT N\n', encoding="utf-8")
    try:
        subprocess.run([str(exe), str(script)], env=environment() | extra, timeout=180, check=False)
    except subprocess.TimeoutExpired:
        raise SystemExit(f"Il programma non risponde ({script}): prove interrotte.") from None
    return log.read_text(encoding="utf-8", errors="replace") if log.exists() else ""


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("exe", nargs="?", default=str(ROOT / "build" / "CartesioCAD.exe"))
    parser.add_argument("--immagini")
    args = parser.parse_args()
    exe = pathlib.Path(args.exe).resolve()
    folder = pathlib.Path(args.immagini).resolve() if args.immagini else pathlib.Path(tempfile.mkdtemp(prefix="cartesio-testi-"))
    folder.mkdir(parents=True, exist_ok=True)
    for old in folder.glob("*.png"):
        old.unlink()  # un'immagine vecchia farebbe passare una prova che non ha disegnato niente
    failures = 0

    def report(name, check, *values):
        nonlocal failures
        try:
            problems, text = check(*values)
        except (OSError, ValueError) as error:
            problems, text = [f"{error}: la prova non vale"], ""
        failures += bool(problems)
        more = f"; e altri {len(problems) - 8}" if len(problems) > 8 else ""
        print(f"{'ERRORE' if problems else 'ok':6} {name}: " + ("; ".join(problems[:8]) + more if problems else text), flush=True)

    stop_if_running()
    saved = read_settings()
    try:
        texts, hatches = folder / "testi.dxf", folder / "retini.dxf"
        write_texts(texts)
        zones = write_hatches(hatches)
        rhi = {"QT_QUICK_BACKEND": "rhi"}
        for mode in ("curve", "df", "native"):
            prefix = folder / f"testi-{mode}-"
            steps = " ".join(str(f) for f in FACTORS)
            log = run(exe, folder, f"testi-{mode}", f'OPEN "{texts}"\nDELAY 800\nZOOM\nE\n-GPUZOOMSEQ "{prefix}" {len(FACTORS)} {steps}',
                      rhi | {"CARTESIO_TEXT": mode})
            if not re.search(rf"-GPUZOOMSEQ: {len(FACTORS)} immagini", log):
                failures += 1
                print(f"ERRORE testi ({mode}): la GPU non ha disegnato, la prova non vale")
                continue
            report(f"testi ({mode})", check_texts, [f"{prefix}{k}.png" for k in range(len(FACTORS))])
        for name, command, extra in (("GPU", "-GPUPNG", rhi),
                                     ("senza GPU", "-VIEWPNG", {"CARTESIO_RENDER": "software", "QT_QUICK_BACKEND": "software"})):
            png = folder / f"retini-{command[1:-3].lower()}.png"
            log = run(exe, folder, png.stem, f'OPEN "{hatches}"\nDELAY 800\nZOOM\nE\n{command} "{png}"', extra)
            if command == "-GPUPNG" and not re.search(r"-GPUPNG: D3D11", log):
                failures += 1
                print(f"ERRORE retini ({name}): la GPU non ha disegnato, la prova non vale")
                continue
            report(f"retini ({name})", check_hatches, png, zones)
    finally:
        restore_settings(saved)
    print(f"Immagini e registri: {folder}")
    print("Prove di testi e retini superate." if not failures else f"Prove di testi e retini con errori: {failures}")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
