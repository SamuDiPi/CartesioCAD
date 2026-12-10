# L'interfaccia

## La finestra

- **Barra multifunzione** in alto: le schede *Disegno, Testi e quote, Inserimenti, Stampa e PDF, Impianto, Strumenti, Schermo* (più *Tavola* quando si lavora in un layout) raccolgono i comandi per argomento. Alcune schede compaiono solo quando servono (*Editor di testo* mentre si scrive un testo, *Confronto* durante il confronto di due disegni). I comandi stanno su due righe, i principali con il loro nome. Se la finestra è stretta, i pannelli meno importanti mostrano solo le icone (il nome compare passandoci sopra) o si chiudono in un pulsante con il loro nome: cliccandolo si apre il menu con i comandi. La freccetta accanto alla Guida **chiude la barra**: restano le schede, e cliccandone una i comandi si aprono sopra il disegno. Durante un percorso guidato la barra resta aperta.
- **Cerca un comando** (Ctrl+K o `CERCACOMANDO`), a destra in alto: si scrive una parola, per esempio *taglia* o *quota*, e si sceglie con le frecce e Invio. Ogni risultato dice dove sta il comando nella barra; la stella lo aggiunge ai preferiti.
- **Preferiti**: la scheda con i comandi scelti. Si aggiungono con il tasto destro su un pulsante della barra o dalla ricerca.
- **Pulsante dell'applicazione** (il logo color corallo in alto a sinistra): Nuovo, Apri, Salva, Salva con nome, Utilità disegno (Controlla, Recupera, Archivia per l'invio), Documenti recenti, Opzioni, Guida, Informazioni, Chiudi, Esci.
- **Barra di accesso rapido** accanto al logo: Nuovo, Apri, Salva, Salva con nome, Stampa, Annulla, Ripristina. I pulsanti si possono cambiare (vedi *Personalizzare*).
- **Schede dei disegni**: un disegno aperto per scheda; la scheda *Inizia* è la pagina iniziale. Si possono trascinare file DWG, DXF o script sulla finestra per aprirli.
- **Area di disegno** al centro, con i pulsanti di navigazione (Pan, Zoom estensioni, Zoom avanti, Zoom indietro) e l'icona degli assi.
- **Riga di comando** sopra la barra di stato: qui si scrivono comandi, coordinate e opzioni e si leggono i messaggi.
- **Schede Modello e Layout** in basso a sinistra.
- **Barra di stato** in basso: coordinate del cursore, MODELLO/CARTA, scala di annotazione, aiuti al disegno.
- **Pannelli** ai lati: Proprietà, Proprietà layer, Circuiti, Impianto, Blocchi, Guida. Si aprono dalla scheda *Schermo > Pannelli* o con i loro comandi; si chiudono con la ×; il bordo si trascina per allargarle.

## La pagina Inizia

- A sinistra, **Nuovo disegno** e il **modello** da cui parte (file .dwt, .dwg o .dxf della cartella dei modelli indicata nelle Opzioni): il disegno nuovo è una copia senza nome. Sotto ci sono i comandi per aprire i file e i collegamenti al progetto.
- **Documenti**: i file recenti con l'anteprima, raggruppati per data. Si **filtrano** per nome o cartella e si vedono come schede, righe o elenco. La **stella** tiene un documento in cima, fra i preferiti; il tasto destro apre la cartella o lo toglie dall'elenco.
- **Primi passi** elenca i comandi principali da provare.
- La pagina si può non mostrare all'avvio (Opzioni > Apri e salva).

## Personalizzare (`PERSONALIZZA`)

**Dove:** Strumenti > Personalizzazione > *Personalizza*; pulsante dell'applicazione > Personalizza; tasto destro su un comando della barra.

- **Aspetto**: tema scuro, chiaro o come il sistema, cinque colori principali e testo normale o grande (valgono al prossimo avvio). La barra può mostrare nomi e icone, solo icone o restare chiusa. Lo sfondo del disegno si sceglie a parte, in Opzioni > Visualizza.
- **Comandi**: i pulsanti della scheda *Preferiti* e dell'accesso rapido, con il loro ordine.
- **Scorciatoie**: doppio clic su un comando e si premono i tasti. Servono Ctrl o Alt con un altro tasto, oppure un tasto funzione; Ctrl+Alt non si può usare perché è AltGr. Se i tasti sono già usati, il programma chiede a quale comando assegnarli.
- **Alias**: abbreviazioni per i comandi scritti, per esempio `LL` per `LINE`. Non valgono negli script né nelle risposte a un comando in corso.
- **Barra di stato**: i pulsanti da mostrare. Nasconderne uno non spegne la funzione.
- **Spazi di lavoro** (anche da Schermo > Interfaccia): aprono insieme i pannelli e la scheda adatti al lavoro. *Disegno*, *Impianti* e *Stampa* ci sono già; con *Salva quello attuale* se ne aggiungono altri.
- **Esporta** e **Importa** (nella scheda *Aspetto*) portano queste scelte su un altro PC. Il file non contiene percorsi, file recenti, stampanti o dati dei disegni, ma contiene i **nomi dei tuoi spazi di lavoro**: se lo passi ad altri, non usare nomi di clienti. Le impostazioni della finestra *Opzioni* non sono comprese. Quando si importa, le voci non riconosciute o non valide si ignorano.

Nelle finestre con i campi da compilare, **Tab** passa da un elemento all'altro e una cornice mostra quello scelto; **Spazio** preme i pulsanti e cambia le spunte, le **frecce** scorrono gli elenchi. Alcune finestre, come *Stampa*, si usano ancora soprattutto con il mouse.

## La riga di comando (`TEXTSCR`)

- Scrivendo, compare l'**autocompletamento** dei comandi: frecce e Invio per scegliere.
- **F2** (o `TEXTSCR`) apre la cronologia completa dei messaggi.
- Il messaggio indica cosa serve (un punto, un numero, un'opzione); le opzioni tra `[ ]` si cliccano.
- La riga si sposta trascinandola; si nasconde e si mostra da *Schermo > Pannelli > Riga di comando* (Ctrl+9).

## Coordinate e valori

- **Assolute**: `10,20` (X,Y nel sistema del disegno).
- **Relative** all'ultimo punto: `@5,0`.
- **Polari** relative: `@50<30` (distanza 50 con angolo 30°, antiorario dall'asse X).
- **Distanza diretta**: un numero da solo vale come distanza nella direzione in cui punta il cursore (comodo con l'orto o il puntamento polare).
- Gli angoli sono in gradi, positivi in senso antiorario.

### Calcoli al posto dei numeri

Dove si scrive un numero (distanza, raggio, angolo, valore, e ciascun numero di una coordinata) si può scrivere un
calcolo: `1200/3`, `@1000/4,2*50`, `100+50,200`, `@2*500<45`, `sqrt(2)*100`.

- Operatori `+ - * / ^` e parentesi; il meno davanti vale come in matematica (`-2^2` fa -4).
- Il separatore decimale è il **punto**: la virgola separa le coordinate (dentro le parentesi separa i valori di una
  funzione, quindi `max(1,2),3` è il punto 2,3).
- Funzioni: `sqrt`, `abs`, `round(x)` o con i decimali `round(x,2)`, `min(a,b,...)`, `max(a,b,...)`;
  `sin`, `cos`, `tan` con l'angolo in gradi; `asin`, `acos`, `atan(y)` o `atan(y,x)` con il risultato in gradi;
  la costante `pi`.
- Unità: `mm`, `cm`, `m` dopo un numero o una parentesi (`1.5m`, `(2+3)cm`) sono convertite nelle unità del
  disegno; servono unità impostate (INSUNITS o le unità dell'impianto).
- Una parola di sole lettere resta un'opzione: per il numero π scrivere `(pi)` o `2*pi`.
- Gli spazi nella riga di comando valgono come Invio: i calcoli si scrivono senza spazi (o con `CALCOLA`).
- Un calcolo sbagliato (divisione per zero, radice di un negativo...) non viene usato e il messaggio spiega perché.

`CALCOLA` (alias `CALC`) è una calcolatrice: chiede un calcolo, anche con gli spazi, e ne scrive il risultato
nella riga di comando. Se il calcolo è sbagliato lo si corregge; Invio a vuoto o Esc per uscire.

## Tasti funzione e scorciatoie

| Tasto | Funzione |
|---|---|
| F1 | Guida (manuale e percorsi guidati); durante un comando apre il manuale su quel comando |
| F2 | Cronologia della riga di comando |
| F3 | Snap ad oggetto acceso/spento |
| F7 | Griglia |
| F8 | Orto (solo orizzontale e verticale) |
| F9 | Snap alla griglia |
| F10 | Puntamento polare |
| F11 | Puntamento snap a oggetto (OTRACK) |
| F12 | Input dinamico accanto al cursore |
| Ctrl+1 | Tavolozza Proprietà |
| Ctrl+N, Ctrl+O, Ctrl+S | Nuovo, Apri, Salva |
| Ctrl+Maiusc+S | Salva con nome |
| Ctrl+F4, Ctrl+Q | Chiudi il disegno, esci da CartesioCAD |
| Ctrl+9 | Mostra o nasconde la riga di comando |
| Ctrl+P | Stampa |
| Ctrl+Z, Ctrl+Y | Annulla, Ripristina |
| Ctrl+C, Ctrl+V | Copia e incolla negli appunti |
| Ctrl+Maiusc+C, Ctrl+Maiusc+V | Copia con punto base, incolla come blocco |
| Ctrl+A | Seleziona tutto |
| Ctrl+Tab | Disegno successivo |
| Canc | Cancella gli oggetti selezionati |
| Esc | Annulla il comando o toglie la selezione |
| Invio, Spazio | Conferma; a vuoto ripete l'ultimo comando |
| Maiusc+Spazio | Oggetto successivo fra quelli sovrapposti sotto il cursore |

## Il tasto destro

Con il tasto destro nell'area di disegno si apre un menu che cambia con la situazione: senza comando e senza selezione propone di ripetere l'ultimo comando e le operazioni più comuni; con oggetti selezionati le modifiche (Sposta, Copia, Ruota, Cancella, Ordine di visualizzazione, Proprietà...); durante un comando Invio, Annulla e le opzioni del comando. Nelle Opzioni (Preferenze utente) si può far valere il tasto destro come Invio.

## La barra di stato

Da sinistra: coordinate del cursore; **MODELLO/CARTA** (in un layout, passa fra spazio carta e modello attraverso la finestra); **scala di annotazione** (vedi *Scale annotative*); griglia, snap, orto, polare (con il menu degli incrementi d'angolo), snap ad oggetto (con il menu dei tipi di snap), puntamento snap a oggetto, input dinamico, spessori di linea; il pulsante della riga di comando.

## I pulsanti di navigazione

In alto a destra sul disegno: Pan (manina), Zoom estensioni, Zoom avanti, Zoom indietro. Nell'angolo in basso a sinistra c'è l'icona degli assi X e Y. Si possono nascondere da *Schermo > Elementi* (Icona degli assi, Pulsanti di navigazione).

## Annullare e ripristinare (`UNDO`, `U`, `ANNULLA`; `REDO`, `RIPETI`)

**Dove:** barra di accesso rapido, frecce Annulla e Ripristina; Ctrl+Z e Ctrl+Y.

Annulla l'ultimo passo, anche più volte. Oltre agli oggetti si annullano le modifiche a layer (proprietà, layer nuovi, layer corrente), agli stili di testo, di quota e delle direttrici, alla scala di annotazione e alle definizioni dei blocchi. Un comando che crea un layer e ci disegna sopra si annulla in un solo passo. Non si annulla l'eliminazione dei layer con `PURGE`.

## Recupero dopo una chiusura anomala

Il salvataggio automatico (Opzioni > Apri e salva, ogni quanti minuti) scrive una copia dei disegni modificati. Se CartesioCAD si chiude male, al riavvio propone di riaprire le copie come disegni da salvare. Le copie si cancellano salvando e chiudendo normalmente.
