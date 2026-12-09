#pragma once

// Piano di manutenzione dell'impianto elettrico (documento del progetto esecutivo, art. 27 dell'Allegato I.7 al
// D.Lgs. 36/2023): manuale d'uso, manuale di manutenzione e programma di manutenzione (sottoprogrammi delle
// prestazioni, dei controlli e degli interventi).
//  - struttura: corpo d'opera (01) > unità tecnologiche (01.03) > elementi manutenibili, cioè le schede (01.03.02),
//    con requisiti (R01), anomalie (A01), controlli (C01) e interventi (I01). I codici si danno nel documento;
//  - librerie aperte (formato in data/manutenzione/README.md): quella interna, scritta per CartesioCAD, e quelle
//    importate dall'utente in JSON o CSV, ognuna con fonte, autore e licenza;
//  - elementi dell'opera: dal disegno (quadri e apparecchi, vie cavi e cavi, blocchi, legenda dei punti) o scritti
//    dall'utente; ognuno rimanda a una scheda e compare come collocazione nel manuale d'uso;
//  - uscite: documento (Word .docx e HTML per il PDF, con copertine, indici e numeri di pagina per parte), CSV.
// Le frequenze delle schede interne sono proposte da confermare con le istruzioni dei costruttori e le regole
// applicabili all'opera.

#include "core/Json.h"

#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace cartesio::maintenance {

// Chi esegue un'attività: quelle dell'utente vanno nel manuale d'uso, le altre nel manuale di manutenzione.
enum class Who { User, Technician, Qualified, Verifier };
const char* whoName(Who w);                 // "utente", "manutentore", "impresa abilitata", "organismo di verifica"
bool whoFromName(std::string_view name, Who& out);

struct Frequency {
    enum class Unit { Day, Week, Month, Year, WhenNeeded, OnFailure };
    int value = 12;
    Unit unit = Unit::Month;

    static Frequency months(int m);         // 0 = quando occorre (piani della versione 1)
    bool periodic() const { return unit != Unit::WhenNeeded && unit != Unit::OnFailure; }
    int days() const;                       // per ordinare; le attività non periodiche vanno in fondo
    bool operator==(const Frequency& o) const { return value == o.value && unit == o.unit; }
};
// "ogni 6 mesi", "ogni anno", "ogni settimana", "quando occorre", "a guasto".
std::string frequencyText(const Frequency& f);
// "6 mesi", "ogni 6 mesi", "ogni anno", "2 settimane", "quando occorre", "a guasto"; anche un numero solo (mesi).
bool parseFrequency(std::string_view text, Frequency& out);

struct Requirement {
    std::string name;             // "Protezione contro i contatti indiretti"
    std::string reqClass;         // classe di requisiti: "Protezione elettrica"
    std::string needClass;        // classe di esigenza: "Sicurezza"
    std::string description;      // il requisito
    std::string performance;      // prestazioni: come si soddisfa
    std::string minimum;          // livello minimo della prestazione
};

struct Anomaly {
    std::string name, description;
};

struct Activity {
    std::string name;             // "Controllo generale"
    std::string description;
    std::string type;             // tipologia (solo controlli): "Ispezione a vista"
    Frequency frequency;
    Who who = Who::Technician;
    std::string trades;           // ditte specializzate: "Elettricista"
    std::vector<std::string> requirements, anomalies;   // collegati per nome (solo controlli)
    std::string title() const { return name.empty() ? description : name; }
};

// Unità tecnologica.
struct Unit {
    std::string id;               // "quadri-bt"
    std::string name;             // "Quadri e apparecchi di bassa tensione"
    std::string description;
    std::vector<Requirement> requirements;
    std::string origin;           // libreria di provenienza
};

// Elemento manutenibile (scheda).
struct Card {
    std::string id;               // "interruttore-diff"
    std::string name;             // "Interruttore differenziale"
    std::string unit;             // id dell'unità tecnologica
    std::string description;
    std::string use;              // modalità d'uso corretto
    std::vector<Requirement> requirements;
    std::vector<Anomaly> anomalies;
    std::vector<Activity> controls, interventions;
    std::string references;       // riferimenti scritti dal redattore
    std::string keywords;         // parole che riconoscono gli elementi, separate da ";" ("quadro; centralino")
    std::string origin;           // "CartesioCAD" (interna), nome della libreria, "piano" (scritta nel piano)
};

struct Library {
    std::string name, source, author, license, notes;
    std::vector<Unit> units;
    std::vector<Card> cards;
    const Unit* unit(const std::string& id) const;
    const Card* card(const std::string& id) const;
};

// Elemento dell'opera: un oggetto (o un gruppo) del disegno con la sua scheda.
struct Element {
    std::string id;               // "E1"
    std::string name;             // "Quadro QGBT"
    std::string card;             // id della scheda
    std::string location;         // "QGBT", "piano terra"
    double quantity = 1.0;
    std::string unit = "cad";
    std::string origin;           // "impianto", "quadri", "blocchi", "legenda", "proposta", "manuale"
    std::string notes;
};

struct Plan {
    std::string work;             // oggetto dell'opera
    std::string client;           // committente
    std::string municipality;     // comune
    std::string province;         // provincia
    std::string author;           // tecnico che redige
    std::string firm;             // studio, con l'indirizzo
    std::string date;             // "09/12/2026"
    std::string body;             // corpo d'opera ("" = "Impianti elettrici e speciali")
    std::string introduction;     // premessa (facoltativa)
    std::vector<Element> elements;
    std::vector<Unit> units;      // unità del piano (copie modificabili)
    std::vector<Card> cards;      // schede del piano (copie modificabili)
    // Fonti delle schede usate, una riga per libreria, nel manuale d'uso dopo la premessa. Non si salvano: le
    // calcola il programma dalle librerie a ogni stampa (creditLines).
    std::vector<std::string> credits;

    const Card* card(const std::string& id) const;
    Card* card(const std::string& id);
    const Unit* unit(const std::string& id) const;
    Unit* unit(const std::string& id);
    std::string bodyName() const { return body.empty() ? std::string("Impianti elettrici e speciali") : body; }
};

// ------------------------------------------------------------------ librerie
// Libreria interna, scritta per CartesioCAD (data/manutenzione/cartesiocad-impianti-elettrici.json).
const Library& builtinLibrary();
const std::vector<Card>& builtinCards();

// Libreria da JSON (formato versione 2, o elenco di schede della versione 1). Limiti di dimensione; false con l'errore.
bool libraryFromJson(std::string_view text, Library& out, std::string* error);
std::string libraryToJson(const Library& lib);
// Libreria da CSV (una riga per voce, colonna "tipo"; separatore ";" o ","); fonte e licenza vanno indicate a parte.
bool libraryFromCsv(std::string_view text, Library& out, std::string* error);
std::string libraryToCsv(const Library& lib);
// Cella CSV (separatore ";") sicura da aprire nei fogli di calcolo: tra virgolette se serve, e con un apostrofo davanti
// se comincia con = + - @ tabulazione o a capo, che il foglio leggerebbe come formula (CWE-1236). L'importazione lo toglie.
std::string csvCell(std::string s);
// Righe per la citazione delle fonti: una per libreria da cui vengono le schede usate negli elementi del piano,
// anche se modificate nel piano (la libreria si riconosce dall'id della scheda). `libraries` nell'ordine di
// precedenza (l'ultima vince, come in mergeLibraries); `personal` è la libreria personale, che non si cita.
std::vector<std::string> creditLines(const Plan& plan, const std::vector<const Library*>& libraries,
                                     const Library* personal = nullptr);
// "" se la licenza dichiarata permette l'uso; altrimenti il motivo (licenza mancante, riservata o non riconosciuta).
std::string licenseProblem(std::string_view license);
// Problemi della libreria (codici ripetuti, unità mancanti, collegamenti a voci che non ci sono...); `known` sono le
// unità di altre librerie a cui le schede possono rimandare.
std::vector<std::string> checkLibrary(const Library& lib, const std::vector<Unit>& known = {});
// Unisce le librerie nell'ordine: una voce con lo stesso id sostituisce quella di prima (al suo posto).
Library mergeLibraries(const std::vector<const Library*>& libs);

// Codice di una voce: minuscole senza accenti, cifre, "-" e "_" (al massimo 40 caratteri).
std::string makeId(std::string_view text);
// Scheda più adatta alla descrizione (parole chiave delle schede, senza maiuscole e accenti); "" se nessuna.
std::string matchCard(std::string_view text, const std::vector<Card>& cards);
// Parole minuscole senza accenti (solo lettere e cifre).
std::vector<std::string> words(std::string_view text);

// ------------------------------------------------------------------ JSON di schede, unità e piano
json::Value cardToJson(const Card& c);
bool cardFromJson(const json::Value& v, Card& out, std::string* error);
json::Value unitToJson(const Unit& u);
bool unitFromJson(const json::Value& v, Unit& out, std::string* error);
std::string planToJson(const Plan& p);
// Anche i piani della versione 1 (schede con "famiglia", attività con "mesi", prestazioni come righe).
bool planFromJson(std::string_view text, Plan& out, std::string* error);
bool planFromJsonValue(const json::Value& v, Plan& out, std::string* error);

// ------------------------------------------------------------------ elementi dal disegno
struct BoardFacts {
    std::string name;                                    // "QGBT"
    std::map<std::string, int> devices;                  // tipo ("magnetotermico", "differenziale"...) -> quantità
};
struct DrawingFacts {
    std::vector<BoardFacts> boards;                      // quadri dello schema
    struct Quantity { std::string description, unit; double qty = 0.0; };
    std::vector<Quantity> routes;                        // vie cavi e cavi (distinta dell'Impianto)
    std::vector<std::pair<std::string, int>> blocks;     // blocchi del modello e quantità
    struct Legend { std::string letter, description; int points = 0; };
    std::vector<Legend> legend;                          // legenda dei punti
};
// Elementi proposti: uno per quadro, uno per tipo di apparecchio di ogni quadro, vie cavi e cavi per scheda,
// blocchi e voci della legenda riconosciuti, più l'impianto di terra. `unmatched`: blocchi e voci non riconosciuti.
std::vector<Element> proposeElements(const DrawingFacts& facts, const std::vector<Card>& cards,
                                     std::vector<std::string>* unmatched = nullptr);
// Prossimo codice libero ("E1", "E2"...).
std::string nextElementId(const Plan& plan);
// Copia nel piano le schede usate dagli elementi e le loro unità prendendole dalla libreria, nell'ordine della
// libreria; con `prune` toglie quelle non usate.
void completePlan(Plan& plan, const Library& library, bool prune);

// Problemi del piano (elementi senza scheda, schede senza attività...): vuoto se è a posto.
std::vector<std::string> checkPlan(const Plan& plan);

// ------------------------------------------------------------------ documento
struct Block {
    enum class Kind {
        Title,       // titolo della pagina iniziale
        Cover,       // riga centrata della copertina (size: 0 normale, 1 grande, 2 titolo della parte)
        Heading1,    // titolo in riquadro: unità tecnologica o elemento manutenibile
        Label,       // didascalia a destra: "Elemento manutenibile: 01.03.02"
        Caption,     // titolo di sezione: "ANOMALIE RISCONTRABILI"
        Item,        // voce in grassetto: "01.03.02.A01 Surriscaldamento"
        Detail,      // testo rientrato: "Cadenza: ogni 6 mesi"
        Paragraph, Bullet, Table, PageBreak, Spacer
    };
    Kind kind = Kind::Paragraph;
    std::string text;
    std::vector<std::vector<std::string>> rows;   // tabella: la prima riga è l'intestazione
    std::vector<int> widths;                      // tabella: larghezze relative delle colonne
    std::vector<int> rowStyle;                    // tabella, per riga dopo l'intestazione: 0 voce, 1 gruppo, 2 descrizione
    std::string anchor;                           // segnalibro per l'indice
    int size = 0;
    bool keepWithNext = false;
};
struct IndexEntry {
    std::string text, anchor;
    int level = 0;
};
struct Part {
    std::string name;                 // "Manuale d'uso": piè di pagina e nome del file della sezione
    std::vector<Block> blocks;        // la prima pagina è la copertina
    std::vector<IndexEntry> index;    // indice in fondo alla parte
};
// Il piano completo: manuale d'uso, manuale di manutenzione, sottoprogrammi delle prestazioni, dei controlli e
// degli interventi.
std::vector<Part> buildDocument(const Plan& plan);
// HTML di una parte per la stampa in PDF; `pages`: pagina di ogni segnalibro per l'indice (nullptr = da contare).
std::string partHtml(const Part& part, const std::map<std::string, int>* pages);
// Parti del file Word (.docx) da mettere in un archivio zip: nome e contenuto. Una sezione per parte, con la
// numerazione delle pagine che riparte e l'indice con i riferimenti alle pagine (Word li aggiorna all'apertura).
std::vector<std::pair<std::string, std::string>> documentDocx(const std::vector<Part>& parts, const std::string& title,
                                                              const std::string& author);
// Programma di manutenzione per il foglio di calcolo (separatore ";").
std::string programCsv(const Plan& plan);

} // namespace cartesio::maintenance
