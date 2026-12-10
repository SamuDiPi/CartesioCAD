#pragma once

// Menu del tasto destro (senza comando attivo) che dipende da ciò che c'è sotto il cursore e dalla selezione, e
// che impara: i comandi scelti più spesso per un tipo di oggetto salgono in cima. Qui solo la scelta e l'ordine
// delle voci; l'interfaccia le mostra e verifica che i comandi esistano.

#include "core/Entity.h"

#include <functional>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace cartesio::cursormenu {

// Una voce: la parola del comando (verificata con exists), le eventuali risposte da mandare dopo e il testo.
struct MenuItem {
    std::string command;
    std::vector<std::string> answers;   // es. ZOOM poi "E" (estensioni)
    std::string label;
    std::string section;                // "ripeti", "recenti", "preferiti", "oggetto", "modifica", "appunti", ...
    bool operator==(const MenuItem&) const = default;
};

// Voce di una tabella: comando, risposte, testo e un requisito facoltativo (un "fatto" del contesto, es.
// "attributi" per un blocco con attributi). Le tabelle si allungano aggiungendo righe: le voci di comandi che non
// esistono (ancora) non si vedono.
struct TableItem {
    const char* command;
    const char* label;
    const char* needs = "";
    std::vector<std::string> answers = {};
};

// Chiave del tipo di oggetto per le tabelle e per i conteggi ("polilinea", "testo", "blocco"...). Testo e testo
// multilinea hanno la stessa chiave.
std::string typeKey(EntityType type);
// Chiave di più oggetti: quella comune se sono dello stesso tipo, altrimenti "misto"; "" se non ce ne sono.
std::string typeKey(const std::vector<EntityType>& types);

// Azioni proprie di un tipo (vuote per "misto" e per i tipi senza azioni particolari).
const std::vector<TableItem>& typeActions(const std::string& key);

// Quante volte l'utente ha scelto un comando dal menu per ogni tipo di oggetto.
class UsageCounts {
public:
    static constexpr int kMaxCount = 1000;      // raggiunto, i conteggi di quel tipo si dimezzano (si dimentica piano)
    static constexpr int kMaxCommands = 24;     // comandi ricordati per tipo: si tengono i più usati
    static constexpr int kMaxTypes = 40;

    void record(const std::string& type, const std::string& command);
    int count(const std::string& type, const std::string& command) const;
    const std::map<std::string, int>* forType(const std::string& type) const;
    bool empty() const { return counts_.empty(); }
    void clear() { counts_.clear(); }

    // Testo per le impostazioni: "polilinea PEDIT 3;testo TEXTEDIT 5". parse ignora le parti non valide.
    std::string serialize() const;
    static UsageCounts parse(const std::string& text);

private:
    std::map<std::string, std::map<std::string, int>> counts_;
};

// Ciò che serve per comporre il menu.
struct MenuContext {
    std::string type;                     // typeKey dell'oggetto sotto il cursore o della selezione; "" = niente
    std::set<std::string> facts;          // "attributi", "nascosti", "singolo", "bloccoNominato", "serie"
    std::string lastCommand;              // per "Ripeti"
    std::vector<std::string> history;     // comandi usati, dal più recente (anche ripetuti)
};

constexpr int kRecentCommands = 5;
constexpr int kFavourites = 3;            // voci più usate portate in cima
constexpr int kFavouriteMinCount = 2;     // una scelta sola non basta per spostare una voce

// Comandi recenti: i primi max diversi della cronologia (dal più recente), solo se esistono, senza quelli che
// iniziano con "-" (versioni da script).
std::vector<std::string> recentCommands(const std::vector<std::string>& history, int max,
                                        const std::function<bool(const std::string&)>& exists);

// Le voci del menu, nell'ordine in cui si mostrano; exists dice se un comando c'è nel programma.
std::vector<MenuItem> build(const MenuContext& context, const UsageCounts& usage,
                            const std::function<bool(const std::string&)>& exists);

} // namespace cartesio::cursormenu
