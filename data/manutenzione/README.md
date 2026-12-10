# Librerie del piano di manutenzione

Le schede del piano di manutenzione (comando PIANOMANUTENZIONE) vengono da librerie in un formato aperto:
file JSON in UTF-8 che chiunque può scrivere, scambiare e importare. CartesioCAD ne ha una interna
(`cartesiocad-impianti-elettrici.json`, compilata nel programma, unita dai file di `parti/`): strutture, chiusure,
coperture, partizioni, finiture e sistemazioni esterne, impianti idrico-sanitari, di scarico, gas, riscaldamento e
climatizzazione, impianti elettrici e speciali, antincendio ed elevatori; le altre si importano dalla finestra del piano
(pulsante **Librerie**) o con l'assistente IA, e finiscono nella cartella delle librerie dell'utente
(`%APPDATA%/CartesioCAD/CartesioCAD/librerie-manutenzione`).

Ogni libreria dichiara **fonte**, **autore** e **licenza**: senza licenza il programma non la importa. Si importano
solo dati che si ha il diritto di usare: schede scritte da sé o dal proprio studio, dati pubblicati con una
licenza aperta, o dati di cui si ha il permesso scritto. Il contenuto delle banche dati di altri programmi non si
copia, nemmeno riscritto voce per voce.

## Licenza della libreria interna

La libreria interna è distribuita con la GNU GPL versione 3 o successiva (`GPL-3.0-or-later`), con questo
permesso aggiuntivo secondo la sezione 7 della licenza:

> I testi di questa libreria si possono copiare e modificare senza condizioni nei documenti prodotti, come piani
> di manutenzione, manuali, relazioni e fogli di calcolo, anche se quei documenti non sono distribuiti con la GPL.
> Il permesso non riguarda la libreria in sé: distribuita come libreria, anche modificata, resta sotto la
> GPL-3.0-or-later.

Chi distribuisce una versione modificata della libreria può togliere questo permesso dalla propria versione
(sezione 7 della GPL).

## Citazione delle fonti nel documento

Il manuale d'uso elenca, dopo la premessa, le librerie da cui vengono le schede usate nel piano: nome, autore,
fonte e licenza. Contano anche le schede modificate nel piano, se vengono da una libreria. Così il documento
rispetta le licenze che chiedono di citare la fonte (per esempio CC BY e CC BY-SA). Le licenze "condividi allo
stesso modo" (come CC BY-SA) possono chiedere che il documento sia distribuito con la stessa licenza: è bene
saperlo prima di importare una libreria così.

## Struttura del piano

Il piano segue l'articolo 27 dell'Allegato I.7 al D.Lgs. 36/2023:

- **corpo d'opera** (codice `01`): l'impianto, uno per piano;
- **unità tecnologiche** (`01.03`): parti omogenee dell'impianto, con i loro requisiti;
- **elementi manutenibili** (`01.03.02`): le schede, ognuna con requisiti (`R01`), anomalie (`A01`),
  controlli (`C01`) e interventi (`I01`).

I codici si assegnano quando si scrive il documento, nell'ordine delle unità e delle schede usate: nella libreria
le voci si riconoscono dal codice testuale (`id`) e dal nome.

## Formato (versione 2)

```json
{
  "formato": "cartesiocad-manutenzione",
  "versione": 2,
  "nome": "Impianti elettrici e speciali",
  "fonte": "CartesioCAD",
  "autore": "Chi l'ha scritta",
  "licenza": "GPL-3.0-or-later",
  "note": "Testo libero",
  "unita": [
    {
      "id": "quadri-bt",
      "nome": "Quadri e apparecchi di bassa tensione",
      "descrizione": "Che cosa comprende l'unità.",
      "requisiti": [ { "nome": "...", "classe_requisiti": "...", "classe_esigenza": "...",
                       "descrizione": "...", "prestazioni": "...", "livello_minimo": "..." } ]
    }
  ],
  "schede": [
    {
      "id": "interruttore-diff",
      "nome": "Interruttore differenziale",
      "unita": "quadri-bt",
      "descrizione": "Che cos'è e che cosa fa.",
      "uso": "Modalità d'uso corretto.",
      "requisiti": [ "... come sopra ..." ],
      "anomalie": [ { "nome": "Mancato intervento", "descrizione": "..." } ],
      "controlli": [
        { "nome": "Prova di intervento", "descrizione": "...", "tipologia": "Prova",
          "frequenza": "6 mesi", "esecutore": "utente", "ditte": "",
          "requisiti": ["Protezione contro i contatti indiretti"], "anomalie": ["Mancato intervento"] }
      ],
      "interventi": [
        { "nome": "Sostituzione", "descrizione": "...", "frequenza": "a guasto",
          "esecutore": "impresa abilitata", "ditte": "Elettricista" }
      ],
      "riferimenti": "Istruzioni del costruttore.",
      "parole": "differenzial; salvavita; rcd"
    }
  ]
}
```

### Campi

| Campo | Dove | Significato |
|---|---|---|
| `formato`, `versione` | radice | sempre `"cartesiocad-manutenzione"` e `2` |
| `nome`, `fonte`, `autore`, `licenza`, `note` | radice | descrizione della libreria; `licenza` obbligatoria |
| `id` | unità, schede | minuscole, cifre e `-`; unico nella libreria. Una scheda con lo stesso `id` di una scheda interna la sostituisce |
| `unita` | scheda | `id` dell'unità tecnologica; deve esistere nella libreria o in quella interna |
| `requisiti` | unità, schede | requisito e prestazione: `nome`, `classe_requisiti`, `classe_esigenza`, `descrizione` (il requisito), `prestazioni` (come si soddisfa), `livello_minimo` |
| `anomalie` | scheda | `nome` e `descrizione` |
| `controlli` | scheda | `nome`, `descrizione`, `tipologia`, `frequenza`, `esecutore`, `ditte`, `requisiti` e `anomalie` collegati (per nome) |
| `interventi` | scheda | `nome`, `descrizione`, `frequenza`, `esecutore`, `ditte` |
| `parole` | scheda | parole che riconoscono gli elementi del disegno, separate da `;`; si confrontano senza maiuscole e accenti con l'inizio delle parole (le sigle di 3 lettere o meno devono essere uguali) |

**Frequenza**: `"N giorni"`, `"N settimane"`, `"N mesi"`, `"N anni"` (anche al singolare e con `ogni`
davanti: `"ogni anno"`, `"ogni 6 mesi"`), `"quando occorre"` o `"a guasto"`.

**Esecutore**: `utente` (chi usa l'opera, senza attrezzi né apertura di involucri), `manutentore` (personale
esperto o avvertito con la strumentazione adatta), `impresa abilitata` (abilitata all'installazione degli
impianti, D.M. 37/2008), `organismo di verifica` (verifiche periodiche previste dalla legge). I controlli e gli
interventi dell'utente vanno nel manuale d'uso; gli altri nel manuale di manutenzione.

**Tipologia** dei controlli (testo libero; quelle proposte dal programma): Ispezione a vista, Controllo a vista,
Controllo, Verifica, Ispezione strumentale, Misura, Prova, Prova strumentale.

**Classi di requisiti** proposte: Funzionalità d'uso, Sicurezza d'uso, Protezione elettrica, Protezione
antincendio, Facilità d'intervento, Sicurezza d'intervento, Di stabilità, Durabilità tecnologica,
Controllabilità tecnologica, Di funzionamento, Acustici, Di salvaguardia dell'ambiente, Utilizzo razionale delle
risorse. **Classi di esigenza**: Sicurezza, Funzionalità, Fruibilità, Benessere, Aspetto, Gestione, Controllabilità,
Durabilità, Salvaguardia dell'ambiente.

## Foglio di calcolo (CSV)

Le librerie si esportano e si importano anche come CSV (separatore `;`, UTF-8), comodo per lavorare in un foglio
di calcolo o per portare i dati da un altro database. Una riga per voce; la colonna `tipo` dice che cos'è:

```
tipo;unita;scheda;nome;descrizione;tipologia;frequenza;esecutore;ditte;classe_requisiti;classe_esigenza;prestazioni;livello_minimo;collegati;uso;riferimenti;parole
unita;quadri-bt;;Quadri e apparecchi di bassa tensione;Che cosa comprende...;;;;;;;;;;;;
scheda;quadri-bt;interruttore-diff;Interruttore differenziale;Che cos'è...;;;;;;;;;;Modalità d'uso...;Istruzioni del costruttore.;"differenzial; salvavita"
requisito;quadri-bt;interruttore-diff;Protezione contro i contatti indiretti;...;;;;;Protezione elettrica;Sicurezza;...;...;;;;
anomalia;quadri-bt;interruttore-diff;Mancato intervento;...;;;;;;;;;;;;
controllo;quadri-bt;interruttore-diff;Prova di intervento;...;Prova;6 mesi;utente;;;;;;requisiti: ... | anomalie: Mancato intervento;;;
intervento;quadri-bt;interruttore-diff;Sostituzione;...;;a guasto;impresa abilitata;Elettricista;;;;;;;;
```

I campi che contengono `;`, virgolette o a capo vanno tra virgolette (`"..."`, con `""` per una virgoletta),
come fanno i fogli di calcolo. Un requisito con la colonna `scheda` vuota è dell'unità. Nella colonna `collegati` di un controllo:
`requisiti: nome1; nome2 | anomalie: nome1; nome2`. Fonte, autore e licenza di un CSV si indicano nella finestra
di importazione.
