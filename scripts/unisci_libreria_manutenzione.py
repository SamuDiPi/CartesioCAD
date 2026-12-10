"""Unisce le parti della libreria interna del piano di manutenzione (data/manutenzione/parti/*.json) nel file
data/manutenzione/cartesiocad-impianti-elettrici.json compilato nel programma.

Ogni parte ha {"unita": [...], "schede": [...]}; qui si aggiungono i dati della libreria (nome, fonte, autore,
licenza) e si mettono le unità nell'ordine del piano. Uso: python scripts/unisci_libreria_manutenzione.py
"""
import json
import pathlib
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
PARTS = ROOT / "data" / "manutenzione" / "parti"
OUT = ROOT / "data" / "manutenzione" / "cartesiocad-impianti-elettrici.json"
# Lo stesso testo è in data/manutenzione/README.md: vanno cambiati insieme.
PERMISSION = ("Permesso aggiuntivo (sezione 7 della GNU GPL v3): i testi di questa libreria si possono copiare e "
              "modificare senza condizioni nei documenti prodotti, come piani di manutenzione, manuali, relazioni e "
              "fogli di calcolo, anche se quei documenti non sono distribuiti con la GPL. Il permesso non riguarda "
              "la libreria in sé: distribuita come libreria, anche modificata, resta sotto la GPL-3.0-or-later.")

# Ordine delle unità tecnologiche nel piano: strutture, chiusure e finiture dell'edificio, impianti meccanici, impianti
# elettrici (dalla consegna dell'energia agli impianti speciali), antincendio ed elevatori.
ORDER = [
    "strutture-fondazione", "strutture-elevazione", "solai-scale", "chiusure-verticali", "infissi-esterni", "coperture",
    "partizioni-interne", "pavimenti-rivestimenti", "finiture-protezioni", "sistemazioni-esterne",
    "idrico-sanitario", "scarico", "gas", "generazione-calore", "distribuzione-terminali", "climatizzazione-ventilazione",
    "solare-termico",
    "cabina-mt", "quadri-bt", "condutture", "utilizzatori", "illuminazione", "illuminazione-sicurezza", "sorgenti",
    "fotovoltaico", "ricarica-veicoli", "terra", "lps", "automazione", "rivelazione-incendi", "diffusione-sonora",
    "antintrusione", "controllo-accessi", "videosorveglianza", "fonia-dati", "citofonia", "tv-sat",
    "antincendio", "elevatori",
]


def main():
    units, cards = [], []
    for path in sorted(PARTS.glob("*.json")):
        data = json.loads(path.read_text(encoding="utf-8"))
        units += data.get("unita", [])
        cards += data.get("schede", [])
    ids = [u["id"] for u in units]
    missing = [i for i in ids if i not in ORDER]
    if missing or len(set(ids)) != len(ids):
        sys.exit(f"unità fuori dall'ordine o ripetute: {missing or ids}")
    units.sort(key=lambda u: ORDER.index(u["id"]))
    card_ids = [c["id"] for c in cards]
    if len(set(card_ids)) != len(card_ids):
        sys.exit("schede ripetute")
    unit_ids = set(ids)
    for c in cards:
        if c.get("unita") not in unit_ids:
            sys.exit(f"scheda {c['id']}: unità {c.get('unita')} mancante")
    # Schede nell'ordine delle unità, mantenendo l'ordine scritto dentro ogni unità.
    cards.sort(key=lambda c: ORDER.index(c["unita"]))
    library = {
        "formato": "cartesiocad-manutenzione",
        "versione": 2,
        "nome": "Edifici e impianti",
        "fonte": "CartesioCAD",
        "autore": "CartesioCAD",
        "licenza": "GPL-3.0-or-later",
        "note": "Schede scritte per CartesioCAD come punto di partenza: le frequenze sono proposte da confermare con "
                "le istruzioni dei costruttori dei materiali e degli apparecchi installati e con le regole applicabili all'opera. "
                + PERMISSION,
        "unita": units,
        "schede": cards,
    }
    OUT.write_text(json.dumps(library, ensure_ascii=False, indent=2) + "\n", encoding="utf-8", newline="\n")
    print(f"{OUT.name}: {len(units)} unità, {len(cards)} schede")


if __name__ == "__main__":
    main()
