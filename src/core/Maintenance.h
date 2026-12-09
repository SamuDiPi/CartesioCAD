#pragma once

// Piano di manutenzione dell'impianto elettrico (documento del progetto esecutivo): manuale d'uso, manuale di
// manutenzione e programma di manutenzione (prestazioni, controlli, interventi) degli elementi dell'impianto.
//  - elementi: dal disegno (quadri e apparecchi dello schema dell'Impianto, vie cavi e cavi della distinta, blocchi
//    del modello, legenda dei punti) o scritti dall'utente; ognuno rimanda a una scheda;
//  - schede: descrizione, uso corretto, prestazioni, anomalie, controlli e interventi con frequenza ed esecutore.
//    Quelle interne sono scritte per CartesioCAD e sono solo un punto di partenza: frequenze ed esecutori vanno
//    confermati dal redattore con le istruzioni dei costruttori e le regole applicabili. Nessuna banca dati di terzi.
//  - uscite: documento (Word .docx e HTML per il PDF) e CSV del programma.

#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace cartesio::maintenance {

// Chi esegue un'attività.
enum class Who { User, Technician, Qualified, Verifier };
const char* whoName(Who w);                 // "utente", "manutentore", "impresa abilitata", "organismo di verifica"
bool whoFromName(std::string_view name, Who& out);

struct Activity {
    std::string description;
    int months = 12;              // frequenza in mesi; 0 = quando serve (a guasto, dopo un evento)
    Who who = Who::Technician;
};
// "ogni mese", "ogni 6 mesi", "ogni anno", "ogni 2 anni", "quando serve".
std::string frequencyText(int months);

struct Card {
    std::string id;               // "quadro-bt"
    std::string name;             // "Quadro elettrico di bassa tensione"
    std::string family;           // "Quadri e protezioni"
    std::string description;
    std::string use;              // modalità d'uso corretto
    std::vector<std::string> performance;   // prestazioni attese
    std::vector<std::string> anomalies;     // anomalie riscontrabili
    std::vector<Activity> controls, interventions;
    std::string references;       // riferimenti scritti dal redattore
    std::string keywords;         // parole che riconoscono gli elementi, separate da ";" ("quadro; centralino")
    std::string origin;           // "CartesioCAD" (interna), "personale", "piano"
};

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
    std::string work;             // opera
    std::string client;           // committente
    std::string place;            // luogo
    std::string author;           // redattore
    std::string date;             // "09/12/2026"
    std::string introduction;     // premessa
    std::vector<Element> elements;
    std::vector<Card> cards;      // schede del piano (copie modificabili)

    const Card* card(const std::string& id) const;
    Card* card(const std::string& id);
};

// Schede interne, scritte per CartesioCAD (impianti elettrici in bassa tensione).
const std::vector<Card>& builtinCards();
// Scheda più adatta alla descrizione (parole chiave delle schede, senza maiuscole e accenti); "" se nessuna.
std::string matchCard(std::string_view text, const std::vector<Card>& cards);
// Parole minuscole senza accenti (solo lettere e cifre).
std::vector<std::string> words(std::string_view text);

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

// Problemi del piano (elementi senza scheda, schede senza attività...): vuoto se è a posto.
std::vector<std::string> checkPlan(const Plan& plan);

// ------------------------------------------------------------------ testi della finestra
// Righe "descrizione; mesi; esecutore" (mesi 0 = quando serve). nullopt-like: false con l'errore.
std::string formatActivities(const std::vector<Activity>& list);
bool parseActivities(std::string_view text, std::vector<Activity>& out, std::string* error);
std::string formatLines(const std::vector<std::string>& lines);
std::vector<std::string> parseLines(std::string_view text);

// ------------------------------------------------------------------ documento
struct Block {
    enum class Kind { Title, Heading1, Heading2, Heading3, Paragraph, Bullet, Table, PageBreak };
    Kind kind = Kind::Paragraph;
    std::string text;
    std::vector<std::vector<std::string>> rows;   // tabella: la prima riga è l'intestazione
    std::vector<int> widths;                      // tabella: larghezze relative delle colonne
};
// Il piano completo: dati generali, elenco degli elementi, manuale d'uso, manuale di manutenzione, programma di
// manutenzione (prestazioni, controlli, interventi).
std::vector<Block> buildDocument(const Plan& plan);
// HTML per la stampa in PDF.
std::string documentHtml(const std::vector<Block>& blocks, const std::string& title);
// Parti del file Word (.docx) da mettere in un archivio zip: nome e contenuto.
std::vector<std::pair<std::string, std::string>> documentDocx(const std::vector<Block>& blocks, const std::string& title,
                                                              const std::string& author);
// Programma di manutenzione per il foglio di calcolo (separatore ";").
std::string programCsv(const Plan& plan);

} // namespace cartesio::maintenance
