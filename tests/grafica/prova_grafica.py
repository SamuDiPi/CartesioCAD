# /// script
# requires-python = ">=3.10"
# dependencies = ["numpy", "pillow"]
# ///
"""Prove grafiche di CartesioCAD senza schermo (Windows, Direct3D 11).

    uv run tests/grafica/prova_grafica.py [CartesioCAD.exe]

Sdoppiamento: in un disegno generato qui c'è una linea rossa isolata accanto a molti segmenti verdi (il ridisegno
lento attiva lo spostamento rapido della vista). Dopo la rotellina il mouse va sulla linea, subito o a vista ferma, con
lo schermo al 100, 125, 150 e 200%. In ogni riga dell'immagine il rosso deve formare una sola banda: due bande sono
il disegno e l'evidenziazione in due posti diversi. Le impostazioni di CartesioCAD (documenti recenti,
finestra, pannelli) sono rimesse com'erano; con il programma aperto le prove non partono.
"""
import os
import pathlib
import random
import re
import subprocess
import sys
import tempfile
import winreg

import numpy as np
from PIL import Image

ROOT = pathlib.Path(__file__).resolve().parents[2]
SEGMENTS = 400000
LINE_X = 350
SCALES = (1.0, 1.25, 1.5, 2.0)
CASES = (("ferma, senza zoom", 0, 0), ("ferma, dopo la rotellina", 3, 600), ("in movimento", 3, 0))
KEY = r"Software\CartesioCAD\CartesioCAD"


def read_settings(path=KEY):
    """Tutte le impostazioni di CartesioCAD (valori e sottochiavi). None se non ce ne sono."""
    try:
        with winreg.OpenKey(winreg.HKEY_CURRENT_USER, path) as k:
            keys, values, _ = winreg.QueryInfoKey(k)
            return ({n: (data, kind) for n, data, kind in (winreg.EnumValue(k, i) for i in range(values))},
                    {n: read_settings(rf"{path}\{n}") for n in [winreg.EnumKey(k, i) for i in range(keys)]})
    except FileNotFoundError:
        return None


def restore_settings(saved, path=KEY):
    """Rimette le impostazioni com'erano e toglie quelle aggiunte dalle prove."""
    now = read_settings(path)
    values, keys = saved or ({}, {})
    for name in (now or ({}, {}))[1]:
        if name not in keys:
            restore_settings(None, rf"{path}\{name}")
    if saved is None:
        if now is not None:
            winreg.DeleteKey(winreg.HKEY_CURRENT_USER, path)
        return
    with winreg.CreateKeyEx(winreg.HKEY_CURRENT_USER, path, 0, winreg.KEY_SET_VALUE) as k:
        for name in (now or ({}, {}))[0]:
            if name not in values:
                winreg.DeleteValue(k, name)
        for name, (data, kind) in values.items():
            winreg.SetValueEx(k, name, 0, kind, data)
    for name, tree in keys.items():
        restore_settings(tree, rf"{path}\{name}")


def stop_if_running():
    """Con il programma aperto il ripristino annullerebbe le modifiche fatte intanto dall'utente."""
    out = subprocess.run(["tasklist", "/FI", "IMAGENAME eq CartesioCAD.exe", "/NH"], capture_output=True, check=True).stdout
    if b"cartesiocad.exe" in out.lower():
        raise SystemExit("CartesioCAD è aperto: chiudilo e rilancia le prove.")


def write_drawing(path):
    rnd = random.Random(1)
    out = ["0", "SECTION", "2", "ENTITIES"]

    def line(x1, y1, x2, y2, color):
        out.extend(["0", "LINE", "8", "0", "62", str(color), "10", f"{x1:.3f}", "20", f"{y1:.3f}",
                    "11", f"{x2:.3f}", "21", f"{y2:.3f}"])

    line(0, 0, 0, 1000, 3)   # estremi del disegno
    line(LINE_X, 0, LINE_X, 1000, 1)
    for _ in range(SEGMENTS):
        x, y = rnd.uniform(600, 990), rnd.uniform(0, 990)
        line(x, y, x + rnd.uniform(1, 10), y + rnd.uniform(1, 10), 3)
    out.extend(["0", "ENDSEC", "0", "EOF", ""])
    path.write_text("\n".join(out), encoding="ascii")


def bands(image, scale):
    """Bande rosse per riga (le interruzioni di un pixel non contano), nella parte centrale del disegno."""
    a = np.asarray(Image.open(image).convert("RGB")).astype(int)
    rows = a[int(a.shape[0] * 0.40):int(a.shape[0] * 0.75)]
    red = (rows[..., 0] > 110) & (rows[..., 0] > rows[..., 1] * 2) & (rows[..., 0] > rows[..., 2] * 2)
    counts, widths = [], []
    for row in red:
        xs = np.flatnonzero(row)
        if xs.size == 0:
            counts.append(0)
            continue
        groups = np.split(xs, np.flatnonzero(np.diff(xs) > 2) + 1)
        counts.append(len(groups))
        widths.append(max(int(g[-1] - g[0] + 1) for g in groups))
    return counts, (float(np.median(widths)) if widths else 0.0)


def main():
    exe = pathlib.Path(sys.argv[1] if len(sys.argv) > 1 else ROOT / "build" / "CartesioCAD.exe").resolve()
    env = dict(os.environ, QT_QPA_PLATFORM="offscreen", QT_QUICK_BACKEND="rhi", CARTESIO_UI="qml")
    env.pop("QT_SCALE_FACTOR", None)
    # Il plugin "offscreen" sta solo in MSYS2 (accanto al programma c'è quello di Windows): senza, Qt si ferma con
    # un riquadro di errore. Le DLL accanto al programma hanno comunque la precedenza su quelle del PATH.
    msys = pathlib.Path(os.environ.get("MSYS2_ROOT") or "C:/msys64") / "ucrt64"
    plugins = msys / "share" / "qt6" / "plugins"
    if not (plugins / "platforms" / "qoffscreen.dll").exists():
        print(f"Manca il plugin offscreen di Qt in {plugins}")
        return 2
    env["QT_PLUGIN_PATH"] = str(plugins)
    env["PATH"] = f"{msys / 'bin'};" + env["PATH"]
    failures = 0
    stop_if_running()
    saved = read_settings()
    folder = pathlib.Path(tempfile.mkdtemp(prefix="cartesio-grafica-"))
    try:
        drawing = folder / "prova.dxf"
        write_drawing(drawing)
        for scale in SCALES:
            for number, (name, wheels, wait) in enumerate(CASES):
                png = folder / f"{int(scale * 100)}-{number}.png"
                log = png.with_suffix(".log")
                script = png.with_suffix(".scr")
                script.write_text(f'LOGFILEON "{log}"\nOPEN "{drawing}"\nZOOM\nE\n'
                                  f'-MOUSEGPUPNG "{png}" {scale} {wheels} {wait} {LINE_X}\nQUIT N\n', encoding="utf-8")
                try:
                    subprocess.run([str(exe), str(script)], env=env, timeout=120, check=False)
                except subprocess.TimeoutExpired:
                    print(f"Il programma non risponde ({script}): prove interrotte.", flush=True)
                    return 2
                text = log.read_text(encoding="utf-8", errors="replace") if log.exists() else ""
                m = re.search(r"-MOUSEGPUPNG: evidenziato (\d+), spostamenti rapidi (\d+), vista (\w+), (\d+)x(\d+)", text)
                problems = []
                width = 0.0
                if not m or not png.exists():
                    problems.append("nessuna immagine")
                else:
                    counts, width = bands(png, scale)
                    if m.group(3) != "stabile" or int(m.group(4)) < 1000 * scale:
                        problems.append("la vista ha cambiato dimensione o è troppo piccola: la prova non vale")
                    if m.group(1) == "0":
                        problems.append("nessun oggetto evidenziato: la prova non vale")
                    if name == "in movimento" and m.group(2) == "0":
                        problems.append("lo spostamento rapido non è partito: la prova non vale")
                    doubled = sum(c > 1 for c in counts)
                    missing = sum(c == 0 for c in counts)
                    if doubled > len(counts) * 0.05:
                        problems.append(f"SDOPPIATO in {doubled} righe su {len(counts)}")
                    if missing > len(counts) * 0.05:
                        problems.append(f"linea assente in {missing} righe su {len(counts)}")
                    if not 1.5 * scale <= width <= 5.0 * scale + 1:
                        problems.append(f"banda larga {width:.0f} pixel")
                failures += bool(problems)
                print(f"{'ERRORE' if problems else 'ok':6} {int(scale * 100)}% {name}: "
                      + ("; ".join(problems) if problems else f"banda di {width:.0f} pixel, spostamenti rapidi {m.group(2)}"), flush=True)
    finally:
        restore_settings(saved)
    print(f"Immagini e registri: {folder}")
    print("Prove grafiche superate." if not failures else f"Prove grafiche con errori: {failures}")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
