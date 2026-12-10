# Modificare

I comandi di modifica sono in **Disegno > Modifica**. Quasi tutti funzionano in due modi: si selezionano prima gli oggetti e poi si avvia il comando, oppure si avvia il comando e poi si selezionano (Invio per finire la selezione).

## Cancella (`ERASE`, `E`, `CANCELLA`)

**Dove:** Disegno > Modifica > Cancella; tasto Canc.

Cancella gli oggetti selezionati.

## Sposta (`MOVE`, `M`, `SPOSTA`)

**Dove:** Disegno > Modifica > Sposta.

1. Selezionare gli oggetti, Invio.
2. Punto base (un punto di riferimento, meglio con lo snap).
3. Secondo punto (dove va il punto base); oppure una distanza nella direzione del cursore.

## Copia (`COPY`, `CO`, `CP`, `COPIA`)

**Dove:** Disegno > Modifica > Copia.

Come Sposta, ma lascia l'originale; dopo il primo secondo punto continua a fare copie dallo stesso punto base finché non si preme Invio.

## Ruota (`ROTATE`, `RO`, `RUOTA`)

**Dove:** Disegno > Modifica > Ruota.

Oggetti, punto base (centro di rotazione), angolo (numero in gradi, antiorario, o un punto). I testi restano leggibili.

## Scala (`SCALE`, `SC`, `SCALA`)

**Dove:** Disegno > Modifica > Scala.

Oggetti, punto base (resta fermo), fattore di scala (2 = doppio, 0,5 = metà).

## Specchio (`MIRROR`, `MI`, `SPECCHIO`)

**Dove:** Disegno > Modifica > Specchio.

Oggetti, due punti della linea di specchiatura, poi `Cancellare gli oggetti di origine? [Sì/No]`. I testi restano leggibili (non si scrivono al contrario).

## Offset (`OFFSET`, `O`)

**Dove:** Disegno > Modifica > Offset.

Copia parallela a una distanza: si dà la distanza, si sceglie l'oggetto (linea, arco, cerchio, polilinea) e si clicca dalla parte in cui fare la copia; si continua con altri oggetti, Invio per finire.

## Serie (`ARRAY`, `AR`, `SERIE`)

**Dove:** Disegno > Modifica > Serie.

Copie disposte in modo regolare: `[Rettangolare/Polare]`. Rettangolare: righe, colonne e distanze. Polare: centro, numero di elementi e angolo da coprire.

Il risultato è una **serie modificabile**: originali e copie formano un gruppo (cliccandone uno si seleziona tutta la serie; `UNGROUP` la scioglie e le copie diventano oggetti normali) che ricorda i parametri, anche nel file DXF. Per cambiarla si usa `MODIFICASERIE`.

## Serie lungo un percorso (`SERIEPERCORSO`, `SERIEP`, `SPERCORSO`)

**Dove:** Disegno > Modifica > menu di Serie.

1. Selezionare gli oggetti, Invio.
2. Cliccare il percorso: linea, polilinea, arco, cerchio, spline o ellisse (il verso è quello dell'oggetto).
3. Punto base degli oggetti (Invio = centro degli oggetti): è il punto che va sul percorso.
4. `[Numero/Distanza]`: un numero di elementi distribuiti su tutto il percorso, oppure una distanza fissa fra gli elementi a partire dall'inizio.
5. Allineare gli elementi alla direzione del percorso? `[Sì/No]`: con Sì ogni elemento gira come il percorso in quel punto (il primo resta com'è).

Gli originali vanno sul primo elemento, all'inizio del percorso. Anche questa è una serie modificabile.

## Modifica serie (`MODIFICASERIE`, `MODSERIE`, `MSERIE`)

**Dove:** Disegno > Modifica > menu di Serie.

Si clicca un oggetto di una serie fatta con `ARRAY` o `SERIEPERCORSO` e si cambiano i valori proposti (Invio tiene quello tra `< >`): righe, colonne e distanze per la rettangolare; numero di elementi e angolo per la polare; numero o distanza e allineamento per quella lungo un percorso. Le copie si rifanno dagli originali: se gli originali sono stati modificati, le copie nuove li seguono; se la serie è stata spostata, il centro e il percorso la seguono (le rotazioni della serie intera invece no). Un solo Annulla torna alla serie di prima.

## Taglia (`TRIM`, `TR`, `TAGLIA`)

**Dove:** Disegno > Modifica > Taglia.

Taglio rapido: si clicca la parte di oggetto da togliere, che viene tagliata alle intersezioni con gli altri oggetti (anche polilinee). Invio per finire.

**Tratteggi:** cliccando dentro un tratteggio si toglie la parte che sta dal lato cliccato del bordo di taglio più vicino: una linea dritta (o linea di costruzione) che lo attraversa, oppure un contorno chiuso (polilinea chiusa, cerchio, ellisse, spline chiusa) che lo attraversa o ci sta dentro (così si fa anche un buco). Il contorno del tratteggio diventa quello della parte che resta. Archi e polilinee aperte non bastano come bordo per un tratteggio: il programma lo dice e il tratteggio resta com'è. Se il tratteggio aveva contorni curvi, dopo il taglio sono spezzate di segmenti.

## Ritaglia con un contorno (`RITAGLIACONTORNO`, `RITCONT`, `TAGLIACONTORNO`)

**Dove:** Disegno > Modifica > menu di Taglia > Ritaglia con contorno.

1. Cliccare un contorno chiuso: polilinea chiusa, cerchio, ellisse intera o spline chiusa.
2. Scegliere la parte da togliere: `D` (dentro), `F` (fuori, anche con Invio) oppure cliccare un punto in quella parte.

Tutti gli oggetti visibili e non bloccati dello stesso spazio vengono ripuliti in un colpo: linee, archi, cerchi e polilinee che attraversano il contorno si tagliano sul contorno, i tratteggi si ritagliano, e gli oggetti che stanno per intero dalla parte da togliere si cancellano. Testi, blocchi e quote che stanno a cavallo del contorno restano (il messaggio dice quanti). Il contorno resta. Un solo Annulla rimette tutto com'era.

## Estendi (`EXTEND`, `EX`, `ESTENDI`)

**Dove:** Disegno > Modifica > menu di Taglia > Estendi.

Si clicca vicino all'estremo da allungare di una linea o di un arco: si estende fino al primo oggetto che incontra.

## Allunga (`LENGTHEN`, `LEN`, `ALLUNGA`)

**Dove:** Disegno > Modifica > menu di Taglia > Allunga.

Allunga o accorcia linee e archi: `[DElta/Percentuale/Totale]` (di quanto, in percentuale, o a una lunghezza totale), poi si cliccano gli oggetti dalla parte da modificare. Senza opzione, selezionando un oggetto ne mostra la lunghezza.

## Raccordo (`FILLET`, `F`, `RACCORDO`)

**Dove:** Disegno > Modifica > Raccordo.

Raccorda due linee con un arco. `R` (Raggio) imposta il raggio; con raggio 0 le linee si incontrano a spigolo vivo (utile per chiudere un angolo).

## Cima (`CHAMFER`, `CHA`, `CIMA`, `SMUSSO`)

**Dove:** Disegno > Modifica > menu di Raccordo > Cima.

Smusso fra due linee. `D` (Distanza) imposta le due distanze dallo spigolo; con 0 le linee si incontrano a spigolo vivo.

## Stira (`STRETCH`, `S`, `STIRA`)

**Dove:** Disegno > Modifica > Stira.

Si seleziona con una **finestra di intersezione** (da destra a sinistra) la parte da spostare: i punti dentro la finestra si spostano, quelli fuori restano fermi, gli oggetti interamente dentro si muovono. Poi punto base e secondo punto.

## Interrompi (`BREAK`, `BR`, `INTERROMPI`, `SPEZZA`) e Spezza in un punto (`BREAKATPOINT`, `SPEZZAINPUNTO`)

**Dove:** Disegno > Modifica > Interrompi (Spezza in un punto nel suo menu).

Toglie il pezzo fra due punti di una linea, un arco, un cerchio o una polilinea. Con `@` come secondo punto (o con Spezza in un punto) l'oggetto si divide in due senza togliere niente.

## Unisci (`JOIN`, `J`, `UNISCI`)

**Dove:** Disegno > Modifica > Unisci.

Unisce linee allineate, archi dello stesso cerchio e tratti che si toccano agli estremi in un solo oggetto (polilinea).

## Modifica polilinea (`PEDIT`, `PE`, `EDITPL`, `MODPL`)

**Dove:** Disegno > Modifica > menu di Unisci > Modifica polilinea.

Si sceglie una polilinea (una linea o un arco si convertono). Opzioni: `Chiudi`/`Apri`, `Unisci` (aggiunge tratti che si toccano), `Larghezza` (larghezza uguale per tutti i tratti), `Inverti` (direzione), `Spline` (curva morbida), `Rettifica` (toglie la curvatura), `Annulla`.

## Allinea (`ALIGN`, `AL`, `ALLINEA`)

**Dove:** Disegno > Modifica > menu di Ruota > Allinea.

Sposta e ruota gli oggetti facendo coincidere una o due coppie di punti (origine → destinazione); con due coppie chiede se scalare gli oggetti alla distanza delle destinazioni. Invio dopo la prima coppia = solo spostamento.

## Esplodi (`EXPLODE`, `X`, `ESPLODI`)

**Dove:** Disegno > Modifica > Esplodi.

Scompone polilinee (in linee e archi), blocchi (negli oggetti che li compongono), quote e testi multilinea.

## Copia proprietà (`MATCHPROP`, `MA`, `CORRISPROP`)

**Dove:** Disegno > Proprietà > Copia proprietà.

Si sceglie l'oggetto di origine, poi gli oggetti da modificare: prendono layer e colore dell'origine.

## Copia e incolla (`COPYCLIP`, `CUTCLIP`, `PASTECLIP`, `COPYBASE`, `PASTEORIG`, `PASTEBLOCK`)

**Dove:** Disegno > Copia e incolla; menu del tasto destro > Appunti; Ctrl+C, Ctrl+V.

- `COPYCLIP` (Ctrl+C) copia gli oggetti selezionati, `CUTCLIP` (`TAGLIA`) li taglia.
- `PASTECLIP` (Ctrl+V) incolla chiedendo il punto di inserimento; `PASTEORIG` (`INCOLLAORIG`) incolla alle stesse coordinate dell'originale (comodo fra due disegni allineati).
- `COPYBASE` (`COPIABASE`, Ctrl+Maiusc+C) copia con un punto base scelto: incollando, il cursore tiene quel punto.
- `PASTEBLOCK` (`INCOLLABLOCCO`, Ctrl+Maiusc+V) incolla gli oggetti come un blocco unico.
- Funziona anche fra disegni diversi, con blocchi e layer.
