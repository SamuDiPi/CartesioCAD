# Testi

## Testo multilinea (`MTEXT`, `T`, `MT`, `TESTOM`)

**Dove:** Disegno > Annotazioni > Testo; Testi e quote > Testo > Testo multilinea.

Testo con a capo automatico dentro un riquadro.
1. Indicare il primo angolo e l'angolo opposto del riquadro (la larghezza decide dove si va a capo).
2. Scrivere direttamente nel disegno: **Invio** va a capo, **Ctrl+Invio** o un clic fuori confermano, **Esc** annulla.

Mentre si scrive compare la scheda **Editor di testo** (vedi sotto). Sopra il testo c'è il **righello** con la maniglia della larghezza. Un testo lasciato vuoto non resta nel disegno.

## Testo su una riga (`TEXT`, `DT`, `DTEXT`, `TESTO`)

**Dove:** Disegno > Annotazioni > menu di Testo > Testo riga singola; Testi e quote > Testo.

1. Punto iniziale del testo.
2. Altezza (proposta l'ultima usata, variabile `TEXTSIZE`).
3. Angolo di rotazione.
4. Scrivere direttamente nel disegno; Invio conferma (non serve un secondo Invio a vuoto). Esc tiene quello che si è scritto.

Negli script il testo si scrive nella riga di comando, fino a fine riga.

## Modificare un testo (`TEXTEDIT`, `DDEDIT`, `ED`, `MODTESTO`)

**Doppio clic su un testo** (anche il testo di una direttrice, di una quota, di un attributo o di una cella di tabella), oppure `TEXTEDIT` con l'oggetto selezionato: si modifica direttamente nel disegno con il suo carattere e la sua altezza.
- Cursore e selezione sulle lettere, con i tasti di un editor normale (frecce, Home, Fine, Ctrl+frecce per le parole, Maiusc per selezionare, Ctrl+A per tutto, Ctrl+C/X/V).
- Nei testi multilinea Invio va a capo; Ctrl+Invio o un clic fuori confermano; Esc annulla le modifiche.
- Nelle tabelle Tab passa alla cella successiva.

## La scheda Editor di testo

Compare mentre si scrive o si modifica un testo multilinea. Le modifiche valgono per la parte selezionata (o per quello che si scrive dopo).
- **Stile**: stile di testo, altezza, *Annotativo* (vedi *Scale annotative*), *Maschera* (riempimento dietro il testo con il colore dello sfondo, per leggerlo sopra le linee).
- **Formattazione**: grassetto, corsivo, sottolineato, sopralineato, barrato, MAIUSCOLE/minuscole, carattere, colore, *Cancella formattazione*.
- **Paragrafo**: *Giustificazione* (il punto di attacco del riquadro: in alto/al centro/in basso, a sinistra/al centro/a destra), *Elenchi puntati e numerati* (puntato, numerato, lettere), *Spaziatura linea* (1, 1,5, 2, 2,5 o un valore), allineamento del paragrafo (a sinistra, centrato, a destra, giustificato, distribuito).
- **Inserisci**: *Simbolo* (gradi °, più/meno ±, diametro Ø, circa ≈, angolo ∠, delta Δ, diverso ≠, ohm Ω, quadrato ², cubo ³, ≤, ≥, micro µ, linea d'asse, spazio non divisibile); *Campo dati* (data di oggi, ora, nome e percorso del file); *Colonne* (nessuna, due, tre, quattro: le righe si dividono in colonne della larghezza del riquadro).
- **Ortografia**: *Controllo ortografia* acceso o spento (vedi sotto).
- **Strumenti**: *Trova e sostituisci* nel testo.
- **Opzioni**: *Righello* acceso o spento.
- **Chiudi**: *Chiudi editor di testo* conferma.

## Controllo ortografico

Usa il correttore di Windows (italiano se è installata la lingua). Le parole sconosciute sono sottolineate con un'onda rossa. **Tasto destro sulla parola**: i suggerimenti (clic per sostituire), *Aggiungi al dizionario* (vale anche per gli altri programmi che usano il correttore di Windows), *Ignora* (fino alla chiusura). Si spegne dal pannello *Ortografia*.

## Stili di testo (`STYLE`, `ST`, `STILE`; `TEXTSTYLE`)

**Dove:** Testi e quote > Testo > Stili di testo; Disegno > Annotazioni > menu di Tabella.

Gestione degli stili: nuovo, modifica (font SHX o TrueType, altezza, fattore di larghezza, obliquità, grassetto, corsivo, *Annotativo*), rinomina, elimina, imposta corrente. Le modifiche aggiornano i testi che usano lo stile e si annullano con Ctrl+Z. `TEXTSTYLE` imposta lo stile corrente dalla riga di comando; `TEXTSIZE` l'altezza proposta per i testi nuovi.

**Font:** i font SHX (romans, simplex, isocp...) si cercano nelle cartelle indicate nelle Opzioni (Apri e salva) e nella cartella `fonts` accanto al programma, e si disegnano a tratti; un SHX mancante diventa simplex o, se non c'è, il font a tratti incorporato in CartesioCAD (caratteri Hershey): larghezze e forma delle lettere possono differire un poco dall'originale. CartesioCAD non distribuisce font SHX. Quelli installati da altri programmi si usano solo spuntando *Usa anche i font SHX degli altri programmi installati* nelle Opzioni: appartengono a chi li ha prodotti, e va controllato che la loro licenza lo permetta. I TrueType si cercano per famiglia o per file.

## Trova e sostituisci (`FIND`, `TROVA`)

**Dove:** Testi e quote > Testo > Trova testo.

Cerca (e sostituisce) in testi, testi multilinea, attributi, quote e direttrici: maiuscole/minuscole, parole intere, dove cercare. Zoom sul risultato; le sostituzioni si annullano con Ctrl+Z.

## Perché un testo non si vede (`TESTINASCOSTI`, `HIDDENTEXT`)

Per i testi nella vista corrente dice perché non si vedono: troppo piccoli, layer spento o congelato, colore uguale allo sfondo, font non trovato... Sullo schermo un colore uguale allo sfondo si mostra come il colore 7 (bianco o nero); in stampa resta il colore vero.

## Numerare i testi (`NUMERATESTI`, `NUMTESTI`)

Numerazione progressiva di sigle di circuiti, morsetti, punti luce. Si scelgono testi, testi multilinea o blocchi con attributi; se ci sono blocchi si indica l'etichetta dell'attributo da numerare. Poi:
1. Primo numero e passo (anche negativo).
2. Cifre minime: 2 dà 01, 02... (0 = nessuno zero davanti).
3. Ordine: **X** (da sinistra a destra), **Y** (dall'alto in basso), **Selezione** (nell'ordine in cui si sono scelti). Testi distanti meno di mezza altezza contano come allineati.
4. Modo: **Sostituisci** (il testo diventa il numero), **Prima** o **Dopo** il testo che c'è, **Numero** (cambia solo l'ultimo numero già presente: "QE C-3" diventa "QE C-1", "QE C-2"...; "C-03" tiene le due cifre). Con Sostituisci, Prima e Dopo si possono aggiungere un testo prima e uno dopo il numero.

Le risposte restano proposte per la volta dopo. Un solo Annulla torna indietro di tutta la numerazione.

## Allineare i testi (`ALLINEATESTI`, `ALLTESTI`)

Sposta i testi scelti (il loro punto di inserimento): **X** uguale o **Y** uguale a un testo di riferimento (clic sul testo) o a un punto; **Linea**: sulla retta di una linea scelta o di due punti; **Distribuisci**: in fila fra due punti, a distanze uguali, nell'ordine in cui stanno.

## Unire i testi (`UNISCITESTI`, `UNISCITESTO`)

Più testi su una riga diventano un testo multilinea, una riga per testo, dall'alto in basso (a pari altezza da sinistra a destra). Stile, altezza, layer e colore sono quelli del primo testo in alto; il riquadro parte dal suo angolo in alto a sinistra.

## Altezza di più testi (`ALTEZZATESTI`, `ALTTESTI`)

Nuova altezza per tutti i testi scelti, oppure **Fattore** (2 = il doppio dell'altezza di ognuno). Ogni testo resta sul suo punto di inserimento.

## Giustificazione di più testi (`GIUSTIFICATESTI`, `GIUSTTESTI`)

Cambia la giustificazione senza spostare i testi: si sposta solo il punto di inserimento. Sigle: S, C, D (sinistra, centro, destra sulla linea di base), M (mezzo), e AS, AC, AD, MS, MC, MD, BS, BC, BD (Alto, Mezzo, Basso + Sinistra, Centro, Destra). Nei testi multilinea S, C e D cambiano solo la colonna del punto di attacco.

## Campi nei testi (`INSERISCICAMPO`, `CAMPO`; `AGGIORNACAMPI`, `AGGCAMPI`)

Un campo è un pezzo di testo che si aggiorna da solo. `INSERISCICAMPO` chiede il tipo:
- **Data**: data (e ora) di oggi con un formato: d o dd giorno, dddd nome del giorno, M o MM mese, MMMM nome del mese, yy o yyyy anno, HH ore, mm minuti; il testo fra apici resta com'è (es. `'Data:' dd/MM/yyyy`).
- **NomeFile** (con o senza estensione), **Percorso** (cartella del disegno).
- **Foglio** (nome del layout in cui sta il testo), **NUmerofogli** (quanti layout ha il disegno).
- **Scala**: scala di una finestra del layout scelta con un clic; con Invio quella sotto il testo (o la più grande del layout).
- **Area** e **Lunghezza** di un oggetto scelto (polilinea chiusa, cerchio, ellisse, tratteggio; linea, arco, polilinea, spline), con un fattore di conversione (es. 0,000001 da mm² a m²) e i decimali. Se l'oggetto viene cancellato il campo mostra ####.

Poi un clic su un testo esistente aggiunge il campo in fondo; un clic altrove crea un testo nuovo con il campo.

I campi si aggiornano all'apertura, al salvataggio, alla stampa e con `AGGIORNACAMPI` (che si annulla con un passo). Se un testo con campi si cambia a mano, i campi si tolgono e resta il testo scritto.

**Nel file:** il testo contiene sempre il valore calcolato, così qualunque programma lo mostra giusto; i codici dei campi sono nei dati di CartesioCAD dell'oggetto. I campi creati da altri programmi si vedono con il valore che avevano; il loro codice si conserva ma non si aggiorna. Il pulsante *Campo dati* dell'editor di testo scrive il valore del momento, non un campo che si aggiorna.
