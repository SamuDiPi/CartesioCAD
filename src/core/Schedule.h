#pragma once

// Cronoprogramma dei lavori (progetto esecutivo, PSC, direzione lavori).
//  - calendario: giorni lavorativi (sabato e domenica a scelta), festività nazionali italiane con Pasquetta, santo
//    patrono, chiusure (ferie, fermi) e giorni persi per maltempo per mese, solo sulle lavorazioni all'aperto;
//  - durate reali: per ogni lavorazione le voci di lavoro (quantità × ore di manodopera per unità) divise per le
//    ore della squadra (operai × squadre × ore al giorno); oppure una durata imposta; forniture in giorni di
//    calendario (tempi di consegna), traguardi senza durata;
//  - precedenze fine-inizio, inizio-inizio e fine-fine con ritardo o anticipo in giorni lavorativi;
//  - squadre limitate per impresa: una lavorazione aspetta che l'impresa abbia una squadra libera;
//  - percorso critico e margini, uomini-giorno, operai in cantiere per giorno, sovrapposizioni nella stessa area fra
//    imprese diverse (PSC);
//  - avanzamento della direzione lavori: date effettive e percentuale alla data di avanzamento, confronto con il
//    cronoprogramma di riferimento, rese osservate per l'archivio personale.
// Nessuna tabella di rese è inclusa: le ore per unità vengono dall'utente (cantieri precedenti, prezzario importato,
// valori scritti a mano) o da una stima dichiarata come tale.

#include "core/Vec2.h"

#include <array>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace cartesio {
class Document;
class Entity;
}

namespace cartesio::schedule {

// ------------------------------------------------------------------ date
// Un giorno è il numero di giorni dal 1° gennaio 1970 (calendario gregoriano).
int dayFromDate(int year, int month, int day);
void dateFromDay(int d, int& year, int& month, int& day);
int weekday(int d);                        // 0 lunedì ... 6 domenica
int easterSunday(int year);                // giorno di Pasqua
std::string formatDate(int d);             // "12/01/2027"
std::string isoDate(int d);                // "2027-01-12"
// "2027-01-12", "12/01/2027", "12-01-2027", "12.01.2027"; nullopt se non è una data valida.
std::optional<int> parseDate(std::string_view text);

// ------------------------------------------------------------------ calendario
struct Closure {
    int from = 0, to = 0;   // compresi
    std::string reason;     // "ferie estive"
};

struct Calendar {
    bool saturday = false, sunday = false;   // si lavora anche il sabato / la domenica
    bool nationalHolidays = true;            // festività nazionali italiane e Pasquetta
    int patronMonth = 0, patronDay = 0;      // santo patrono del comune (0 = nessuno)
    std::vector<Closure> closures;
    double hoursPerDay = 8.0;
    // Quota dei giorni lavorativi persi per maltempo in ogni mese (0..0,9), solo per le lavorazioni all'aperto.
    std::array<double, 12> weatherLoss{};

    // Perché il giorno non è lavorativo ("domenica", "Natale", "ferie estive"...); vuoto se lo è.
    std::string closedReason(int d) const;
    bool isWorkingDay(int d) const { return closedReason(d).empty(); }
    int nextWorkingDay(int d) const;       // primo lavorativo >= d
    int previousWorkingDay(int d) const;   // ultimo lavorativo <= d
    // Dal lavorativo `d` avanti (n > 0) o indietro (n < 0) di n giorni lavorativi.
    int shiftWorkingDays(int d, int n) const;
    int workingDaysBetween(int from, int to) const;   // lavorativi in [from, to]
    // Giorno in cui finisce un lavoro di `need` giorni-squadra iniziato il primo lavorativo >= `start`; all'aperto
    // ogni giorno vale (1 - maltempo del mese). Un lavoro iniziato occupa almeno il suo primo giorno.
    int finishWork(int start, double need, bool outdoor) const;
};

// ------------------------------------------------------------------ piano
enum class LinkType { FinishStart, StartStart, FinishFinish };
const char* linkTypeName(LinkType t);              // "FS", "SS", "FF"
std::optional<LinkType> linkTypeFromName(std::string_view name);

struct Link {
    std::string task;
    LinkType type = LinkType::FinishStart;
    int lag = 0;   // giorni lavorativi (negativo = anticipo)
};

enum class TaskKind { Work, Delivery, Milestone };
const char* taskKindName(TaskKind k);              // "lavoro", "fornitura", "traguardo"
std::optional<TaskKind> taskKindFromName(std::string_view name);

// Da dove viene la resa di una voce (o la durata della lavorazione).
enum class Source { None, Site, PriceList, Estimate, Manual };
const char* sourceName(Source s);                  // "", "cantiere", "prezzario", "stima", "manuale"
std::optional<Source> sourceFromName(std::string_view name);

// Voce di lavoro: quantità dal disegno (o scritta) e ore di manodopera per unità.
struct WorkItem {
    std::string description;   // chiave della resa: "Tubo rigido Ø25"
    double quantity = 0.0;
    std::string unit;          // "m", "cad"
    double hoursPerUnit = 0.0;
    Source source = Source::None;
    std::string reference;     // codice della voce del prezzario, cantiere di provenienza...
};

struct Task {
    std::string id;            // "A1"
    std::string name;
    std::string phase;         // "Vie cavi"
    std::string company;       // impresa o squadra (risorsa)
    std::string area;          // zona del cantiere (sovrapposizioni del PSC)
    TaskKind kind = TaskKind::Work;
    std::vector<WorkItem> items;
    double fixedDays = 0.0;    // lavoro: durata imposta in giorni lavorativi; fornitura: giorni di calendario
    Source fixedSource = Source::Manual;   // origine della durata imposta
    int workers = 2;           // operai per squadra
    int crews = 1;             // squadre al lavoro insieme
    bool outdoor = false;
    std::vector<Link> predecessors;
    int notBefore = -1;        // non prima di questo giorno
    // Avanzamento (direzione lavori).
    int actualStart = -1, actualFinish = -1;
    double progress = 0.0;     // 0..1 alla data di avanzamento
    std::string notes;

    double hours() const;      // ore di manodopera delle voci
};

struct Company {
    std::string name;
    int crews = 1;             // squadre disponibili nello stesso giorno
};

struct Plan {
    std::string title;
    std::string author;        // chi lo redige
    std::string role;          // "progettista", "csp", "dl"
    int start = -1;            // inizio dei lavori
    int statusDate = -1;       // data di avanzamento (-1 = nessuna)
    Calendar calendar;
    std::vector<Company> companies;
    std::vector<Task> tasks;
    // Cronoprogramma di riferimento (contrattuale): inizio e fine di ogni lavorazione quando è stato fissato.
    std::map<std::string, std::pair<int, int>> baseline;
    int baselineDate = -1;

    const Task* task(const std::string& id) const;
};

// ------------------------------------------------------------------ calcolo
struct TaskResult {
    std::string id;
    int start = -1, finish = -1;      // compresi (traguardo: start == finish)
    double crewDays = 0.0;            // giorni di lavoro della squadra (senza maltempo)
    int workingDays = 0;              // lavorativi da inizio a fine
    int lateFinish = -1;
    int totalFloat = 0;               // margine in giorni lavorativi
    bool critical = false;
    double manDays = 0.0;             // uomini-giorno
    int workersOnSite = 0;            // operai × squadre
    int waitedForCrew = 0;            // giorni lavorativi di attesa di una squadra libera
    std::string status;               // "da iniziare", "in corso", "finita"
    int baselineStart = -1, baselineFinish = -1;
    int slip = 0;                     // giorni lavorativi di ritardo sulla fine di riferimento (negativo = anticipo)
    Source durationSource = Source::None;   // la più debole fra quelle delle voci
};

struct Interference {
    std::string a, b, area;
    int from = 0, to = 0;   // primo e ultimo giorno insieme
    int days = 0;           // lavorativi insieme
};

struct Result {
    bool ok = false;
    std::vector<std::string> errors, warnings;
    std::vector<TaskResult> tasks;    // nell'ordine del piano
    int start = -1, finish = -1;
    int workingDays = 0;              // durata in giorni lavorativi
    int calendarDays = 0;             // giorni naturali e consecutivi
    double manDays = 0.0;
    int peakWorkers = 0, peakDay = -1;
    std::map<int, int> workersByDay;  // operai in cantiere nei giorni lavorativi
    std::vector<Interference> interferences;
    std::map<std::string, int> sources;   // lavorazioni per origine della durata

    const TaskResult* task(const std::string& id) const;
};

Result computePlan(const Plan& plan);

// Rese osservate nelle lavorazioni finite (date effettive): per ogni voce le ore per unità reali (le ore della
// squadra ripartite sulle voci in proporzione a quelle previste).
struct ObservedRate {
    std::string description, unit;
    double hoursPerUnit = 0.0;
    std::string task;
};
std::vector<ObservedRate> observedRates(const Plan& plan);

// Fissa il riferimento (baseline) con le date calcolate.
void setBaseline(Plan& plan, const Result& result, int today);

// ------------------------------------------------------------------ prezzario
// Voce di un prezzario importato dall'utente (CSV): codice, descrizione, unità, prezzo, incidenza della manodopera.
struct PriceItem {
    std::string code, description, unit;
    double price = 0.0;
    double laborPct = 0.0;      // % del prezzo
    double hoursPerUnit = 0.0;  // ore per unità: colonna delle ore o prezzo × incidenza / costo orario
};
struct PriceList {
    std::vector<PriceItem> items;
    std::string error;
    std::vector<std::string> columns;   // colonne riconosciute ("codice", "descrizione"...)
};
// CSV (separatore ; , o tabulazione, intestazione nella prima riga con codice, descrizione, unità di misura, prezzo,
// incidenza della manodopera in % e/o ore per unità). `hourlyCost`: costo orario della manodopera in euro (per
// ricavare le ore dall'incidenza).
PriceList parsePriceListCsv(std::string_view csv, double hourlyCost);
// Voci che contengono tutte le parole (codice o descrizione, senza distinguere maiuscole e accenti).
std::vector<const PriceItem*> searchPriceList(const PriceList& list, std::string_view words, std::size_t max);

// ------------------------------------------------------------------ testi della finestra
// Precedenze separate da virgole: "A1, A2 SS+3, A3 FF-1" (FS senza tipo; ritardo in giorni lavorativi).
std::string formatLinks(const std::vector<Link>& links);
std::optional<std::vector<Link>> parseLinks(std::string_view text, std::string* error);
// Voci, una per riga: "descrizione; quantità; unità; ore per unità; origine; riferimento" (dalle ore in poi
// facoltative; con le ore e senza origine vale "manuale"). Numeri con la virgola o il punto decimale.
std::string formatItems(const std::vector<WorkItem>& items);
std::optional<std::vector<WorkItem>> parseItems(std::string_view text, std::string* error);
// Numero con la virgola decimale, al massimo `decimals` cifre, senza zeri inutili ("0,14").
std::string formatNumber(double v, int decimals = 3);

// ------------------------------------------------------------------ uscite
// CSV per il foglio di calcolo in italiano (separatore ";", virgola decimale).
std::string scheduleCsv(const Plan& plan, const Result& result);

// Diagramma di Gantt disegnato in millimetri con lo spigolo in alto a sinistra in `origin`: tabella delle
// lavorazioni, barre (percorso critico, riferimento, avanzamento, forniture, traguardi), giorni non lavorativi,
// operai in cantiere, riepilogo e legenda. Layer CRONO-*.
std::vector<std::unique_ptr<Entity>> drawGantt(Document& doc, const Plan& plan, const Result& result, Vec2 origin,
                                               BBox* extent = nullptr);

} // namespace cartesio::schedule
