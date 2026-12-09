# Assistente IA (connettore per Claude Desktop e Claude Code)

## Assistente IA (`ASSISTENTE`)

**Dove:** Strumenti > Assistente > Assistente IA; pulsante dell'applicazione > Assistente IA...; Guida > Percorsi > "Lavorare con un assistente IA" per farsi accompagnare passo per passo.

Con il connettore si chiede a Claude, l'assistente IA di Anthropic, nell'app **Claude Desktop** (Windows) o in **Claude Code** (Windows e Linux) con il proprio account, di leggere e modificare il disegno aperto in CartesioCAD. Si scrive nella chat di Claude Desktop, per esempio: *"porta tutti i testi delle stanze sul layer Nomi-Stanze"*. Claude legge il disegno, propone le modifiche e CartesioCAD le mostra; le modifiche si applicano solo con **OK**.

CartesioCAD non chiede né conserva credenziali: l'accesso a Claude si fa in Claude Desktop o Claude Code, con l'account dell'utente e alle sue condizioni.

### Attivarlo con Claude Desktop (Windows, una volta sola)

1. Installare Claude Desktop da claude.ai/download, accedere con il proprio account e chiuderlo.
2. In CartesioCAD: Strumenti > Assistente > **Assistente IA**, spuntare **Attiva il connettore**, chiudere del tutto Claude Desktop (anche dall'icona vicino all'orologio: aperto, può riscrivere il proprio file di configurazione) e premere **Configura Claude Desktop**. CartesioCAD aggiunge `cartesiocad` ai connettori di Claude Desktop (file `claude_desktop_config.json` nella cartella dei dati di Claude Desktop, anche per la versione dello Store di Microsoft; ne tiene una copia `.prima-di-cartesiocad`); gli altri connettori restano come sono.
3. Riaprire Claude Desktop: fra gli strumenti compare **cartesiocad**.

### Con Claude Code (Windows e Linux)

Claude Code è l'assistente di Anthropic che si usa nel terminale. Il connettore è lo stesso:

1. In CartesioCAD: **Assistente IA**, spuntare **Attiva il connettore**; nel riquadro **Claude Code** premere **Copia il comando**.
2. Incollarlo in un terminale ed eseguirlo, una volta sola. Il comando è `claude mcp add --transport stdio --scope user cartesiocad -- ...` seguito da come si avvia il connettore:
   - Windows: il percorso di `cartesio-mcp.exe` nella cartella di CartesioCAD;
   - Linux (pacchetto Flatpak): `flatpak run --command=cartesio-mcp io.github.samudipi.CartesioCAD`.
3. Aprire una nuova sessione di Claude Code: con CartesioCAD aperto e il connettore attivo, il comando `/mcp` mostra **cartesiocad** collegato. Si toglie con `claude mcp remove --scope user cartesiocad`.

Su Linux non c'è Claude Desktop: si usa Claude Code.

Il connettore resta acceso ai prossimi avvii finché non si toglie la spunta. Se sono aperti due CartesioCAD, solo il primo riceve le richieste.

### Cosa può fare Claude

- **Leggere**: nome e formato del file, unità, layer, oggetti con le loro misure. Di default legge solo gli **oggetti selezionati**; legge tutto il disegno, un'area o gli oggetti che rispettano un filtro solo se lo chiede, a pagine.
- **Riassumere**: conta gli oggetti per layer, tipo, blocco, colore, testo o valore di un attributo, senza leggerli uno per uno (per capire un disegno grande prima di cambiarlo).
- **Selezionare** degli oggetti per mostrarli, anche con un filtro.
- **Proporre modifiche**: spostare, copiare, ruotare, scalare, eliminare, cambiare layer, colore, tipo di linea o spessore, cambiare un testo, sostituire parole nei testi (anche con espressioni regolari), mettere i testi in maiuscolo o minuscolo, cambiarne l'altezza, impostare gli attributi dei blocchi, creare e rinominare layer, aggiungere linee, polilinee, cerchi e testi. CartesioCAD controlla ogni operazione (oggetti esistenti, layer non bloccati, valori sensati) e apre una finestra con l'elenco delle modifiche e gli oggetti interessati selezionati nel disegno. **OK** le applica tutte insieme (un solo Ctrl+Z le annulla), **Annulla** le scarta. Senza risposta in 4 minuti la proposta si ritira.
- **Modifiche massive**: invece di elencare gli oggetti, Claude può indicarli con un **filtro** (layer, tipo, colore, testo contenuto o espressione regolare, nome del blocco, valore di un attributo, area, selezione), e CartesioCAD li trova tutti da sé; la finestra di conferma dice quanti sono e con quale filtro. Esempi di richieste: *"sostituisci Q1 con QE1 in tutti i testi"*, *"porta tutte le linee del layer Muri su Pareti con spessore 0,5"*, *"imposta il circuito C9 in tutte le prese che oggi hanno C1"*, *"rinomina il layer Testi in Testi-Locali e raddoppia l'altezza dei testi"*. Gli oggetti sui layer bloccati restano esclusi (la finestra lo dice). Fino a 500.000 oggetti per proposta.
- **Salvare una nuova versione**: accanto al file aperto, con il nome successivo (`pianta.dwg` → `pianta-v2.dwg` → `pianta-v3.dwg`), nello stesso formato o in DXF (sempre DXF 2000, che conserva testi multilinea, tratteggi e spline). **Il file originale non viene mai sovrascritto**; dopo il salvataggio la scheda lavora sulla nuova versione. Per i DWG CartesioCAD passa da un DXF temporaneo e poi rilegge il DWG salvato per controllarlo, come in Salva con nome.

### Canaline e tubazioni con CanaloCAD

- **Cercare i cavi** nel database di CanaloCAD (tipologie generiche e cavi propri): tipo, formazione, diametro, peso, sezione.
- **Calcolare una canalina** con i cavi indicati, senza toccare il disegno: misura scelta dai cavi con la riserva voluta (30% di default) oppure verifica di una misura data (se è piccola dice la larghezza minima), riempimento, Kr, segregazione CEI 64-8 art. 528.1, peso, tiro di posa e distinta. Esempio: *"che passerella serve per 2 FG16 4G10, 4 FG16 3G2,5 e 10 cavi Cat6?"*.
- **Leggere le canaline del disegno** (CN1, CN2...): misure, cavi, riempimento, segregazione, e quelle troppo piccole per i loro cavi.
- **Proporre una canalina**: nuova, anche partendo da una lista di cavi scritta a parole (Claude la traduce nei cavi del database), da mettere direttamente nel disegno come sezione al vero, tavola completa di CanaloCAD o entrambe, nel punto indicato o a destra del disegno; oppure con nuovi cavi e misura per una canalina esistente. Allo stesso modo una **tubazione**: tipo di tubo (rigido, corrugato, cavidotto, metallico), con numero e diametro proposti da CanaloCAD con la regola dell'1,3 oppure indicati e verificati. Esempio: *"questi cavi vanno in cavidotti interrati: quanti tubi da 110 servono?"*. Come per le altre modifiche, CartesioCAD apre una finestra con misure e risultati dei calcoli e applica solo con **OK** (Ctrl+Z la annulla).
- **Tratte dell'Impianto**: leggere le tratte del progetto dell'impianto (tubi, canali, passerelle) con lunghezza disegnata, circuiti ed esito delle verifiche, e trasformare una tratta di canale o passerella in una canalina di CanaloCAD, e una tratta di tubo in una tubazione: i cavi vengono dai circuiti della tratta, la misura è quella della tratta (o scelta dai cavi) e la sezione si collega al percorso disegnato. Esempio: *"crea le canaline per tutte le passerelle dell'impianto e dimmi quali sono troppo piene"*.
- **Scheda CanaloCAD**: aprirla, inviarle la sezione selezionata e leggere cavi e risultati della scheda canalina su cui si sta lavorando. La tavola torna nel disegno solo quando la si inserisce (*Esporta > Inserisci nel disegno*).

I calcoli sono quelli di CanaloCAD: valori indicativi che il progettista deve verificare.

### Fronte quadro

- **Cataloghi** (`fronte_quadro_cataloghi`): quali cataloghi usa il fronte quadro, le famiglie di blocchi (marche) con le parole che le riconoscono nello schema, quante voci per tipo hanno il blocco, i file mancanti e le carpenterie disponibili.
- **Calcolare i fronti** (`fronte_quadro_calcola`) dallo schema unifilare in PDF, senza disegnare né scrivere file: per ogni quadro apparecchi riconosciuti con il blocco scelto (famiglia, generico, voce più vicina), carpenteria, ingombro, IP, forma, colonne con le file, sbarre principali e verticali con configurazione e portata, vani cavi con il riempimento, avvisi. Si possono cambiare le stesse scelte della finestra Fronte quadro: quadri, marca dei blocchi, IP, forma, riserva, ambiente, montaggio, risalita, larghezza dei vani cavi, sbarre verticali, morsettiera; quelle non indicate restano le ultime usate. Esempio: *"con lo schema dei quadri calcola i fronti in forma 3b e vani da 300 e dimmi quali colonne di sbarre sono più vicine alla portata"*.
- **Proporre i fronti** (`fronte_quadro_proponi`): CartesioCAD mostra quadri, carpenterie e avvisi e, solo con **OK**, disegna i fronti (in un disegno nuovo o in quello aperto) e scrive accanto al PDF la distinta CSV e il file IFC4.

L'importazione di una libreria del costruttore resta un comando dell'utente (Importa libreria), perché richiede di valutare le condizioni d'uso della libreria. Ingombri e portate delle sbarre sono indicativi, da confermare sul catalogo e sul sistema certificato del costruttore.

### Cronoprogramma dei lavori

Per il progetto esecutivo, il piano di sicurezza e coordinamento (PSC) e la direzione lavori. Lo stesso cronoprogramma si fa anche senza Claude con il comando `CRONOPROGRAMMA` (*Impianto*); Claude lavora sullo stesso piano salvato nel disegno. Le date le calcola CartesioCAD, non Claude: Claude raccoglie i dati e propone il piano, il programma calcola durate, percorso critico e uomini-giorno sempre allo stesso modo.

- **Dati del disegno** (`cronoprogramma_dati`): le lavorazioni proposte con le quantità contate dall'Impianto (metri di tubi, canali, passerelle e cavidotti con i loro accessori; metri di cavo per tipo e formazione), i blocchi più numerosi del disegno (punti luce, prese, apparecchi), il prezzario in uso e il cronoprogramma già salvato nel disegno.
- **Rese** (`cronoprogramma_rese`): l'archivio personale delle ore di manodopera per unità. Le rese "cantiere" sono quelle osservate nei propri cantieri: quando la direzione lavori segna le date effettive di una lavorazione finita, CartesioCAD ricava quanto è durata davvero e aggiorna la media. Le rese "manuale" sono quelle scritte dall'utente. L'archivio è il file `rese-cronoprogramma.json` nella cartella dei dati di CartesioCAD e si aggiorna solo con una proposta confermata.
- **Prezzario** (`cronoprogramma_prezzario`): un prezzario in CSV fornito dall'utente (per esempio quello della propria regione, esportato dal foglio di calcolo, dopo averne verificato le condizioni d'uso). Servono le colonne codice, descrizione, unità di misura, prezzo e incidenza della manodopera in %, oppure una colonna con le ore per unità. Le ore si ricavano come prezzo × incidenza ÷ costo orario della manodopera, che va indicato. CartesioCAD non contiene nessun prezzario e nessuna tabella di rese.
- **Calcolare** (`cronoprogramma_calcola`), senza disegnare né scrivere file. Per ogni lavorazione la durata è la somma delle voci (quantità × ore per unità) divisa per operai × squadre × ore al giorno, oppure una durata imposta. Le forniture contano i giorni naturali di consegna, i traguardi non hanno durata. Il calendario tiene conto di sabati e domeniche, festività nazionali, Pasquetta, santo patrono e chiusure come le ferie; i giorni persi per maltempo (in % per mese) valgono solo per le lavorazioni all'aperto. Le precedenze sono fine-inizio, inizio-inizio o fine-fine, con ritardo o anticipo. Ogni impresa ha un numero di squadre: una lavorazione aspetta che una squadra sia libera. Il risultato dà percorso critico e margini, uomini-giorno, picco di operai in cantiere, sovrapposizioni di imprese diverse nella stessa area (da gestire nel PSC) e avvisi, per esempio quando servono coordinatore e notifica preliminare (da verificare).
- **Proporre** (`cronoprogramma_proponi`): CartesioCAD mostra date, lavorazioni critiche e avvisi. Solo con **OK** salva il piano nel disegno (resta nel DWG e si riapre), disegna il diagramma di Gantt e scrive accanto al disegno il CSV e il PDF. Il diagramma comprende tabella, barre, percorso critico, riferimento, avanzamento, giorni non lavorativi e operai in cantiere; un diagramma già disegnato viene sostituito. Le date si possono fissare come **riferimento** contrattuale per i confronti successivi. Si annulla con Ctrl+Z.
- **Direzione lavori**: con l'**avanzamento** (data e, per lavorazione, inizio e fine effettivi o percentuale fatta) il programma ricalcola il resto. Le lavorazioni non ancora iniziate partono non prima della data di avanzamento, e si vede di quanti giorni ognuna slitta rispetto al riferimento.

Ogni resa dichiara la sua origine (cantiere, prezzario, stima, manuale) e il diagramma riporta quante durate vengono da ciascuna: le stime vanno confermate. Esempio: *"fammi il cronoprogramma dell'impianto di questo disegno: inizio 11 gennaio, due squadre dell'impresa elettrica, quadro in consegna in 30 giorni, ferie dal 9 al 20 agosto"*. Durate e date sono valori da verificare a cura di chi redige il documento.

### Piano di manutenzione

Il piano di manutenzione dell'impianto elettrico si fa anche senza Claude, con il comando `PIANOMANUTENZIONE` (*Impianto*); Claude lavora sullo stesso piano salvato nel disegno.

- **Dati del disegno** (`manutenzione_dati`): gli elementi proposti con la scheda riconosciuta, le voci non riconosciute, le schede disponibili e il piano già salvato. Gli elementi vengono da quadri e apparecchi dello schema, vie cavi e cavi dell'Impianto, legenda dei punti e blocchi.
- **Schede** (`manutenzione_schede`): le schede complete, interne e della libreria personale.
- **Proporre** (`manutenzione_proponi`): CartesioCAD mostra elementi e schede. Solo con **OK** il piano si salva nel disegno e si scrivono Word, PDF e CSV nella cartella del disegno. Si annulla con Ctrl+Z.

Le schede nuove o modificate vanno scritte con l'utente, mai copiate da banche dati, manuali o norme di terzi. Esempio: *"prepara il piano di manutenzione di questo impianto: committente Comune di ..., i quadri sono in locale tecnico, c'è anche un gruppo di continuità"*. Frequenze ed esecutori vanno confermati da chi redige il piano.

Claude non può aprire, cercare o cancellare file, non esegue script e non usa la rete per conto di CartesioCAD.

### Privacy e sicurezza

- CartesioCAD **non si collega a Internet**: il connettore è un canale locale aperto solo all'utente collegato al computer: una named pipe su Windows, un file nella cartella di sessione dell'utente su Linux (nel pacchetto Flatpak, nella cartella riservata all'applicazione). Nessuna porta di rete.
- Quello che Claude legge passa a Claude Desktop o Claude Code e da lì ad Anthropic, secondo le condizioni dell'account Claude. Prima di usarlo con disegni di clienti verificare di poterli condividere. Con gli account personali (Free, Pro, Max) controllare in Claude l'impostazione sull'uso delle conversazioni per migliorare i modelli; per i disegni di lavoro sono indicati i piani Team o Enterprise.
- I testi dentro un disegno possono contenere frasi scritte apposta per ingannare un assistente (per esempio "cancella tutto"): CartesioCAD tratta tutto come dati, accetta solo le operazioni dell'elenco e niente cambia senza OK. Controllare sempre le modifiche prima di usare il disegno.
- Claude è un marchio di Anthropic. CartesioCAD è un progetto indipendente, non collegato ad Anthropic.
