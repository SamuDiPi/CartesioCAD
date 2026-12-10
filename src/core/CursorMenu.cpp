#include "core/CursorMenu.h"

#include <algorithm>
#include <cctype>
#include <sstream>

namespace cartesio::cursormenu {

std::string typeKey(EntityType type)
{
    switch (type) {
    case EntityType::Line: return "linea";
    case EntityType::Circle: return "cerchio";
    case EntityType::Arc: return "arco";
    case EntityType::Point: return "punto";
    case EntityType::Polyline: return "polilinea";
    case EntityType::Ellipse: return "ellisse";
    case EntityType::Spline: return "spline";
    case EntityType::Text:
    case EntityType::MText: return "testo";
    case EntityType::Solid: return "solido";
    case EntityType::Hatch: return "tratteggio";
    case EntityType::Insert: return "blocco";
    case EntityType::Dimension: return "quota";
    case EntityType::AttDef: return "attributo";
    case EntityType::Viewport: return "finestra";
    case EntityType::Leader: return "direttrice";
    case EntityType::XLine: return "retta";
    case EntityType::Wipeout: return "copertura";
    case EntityType::Mline: return "multilinea";
    case EntityType::Table: return "tabella";
    case EntityType::Image: return "immagine";
    }
    return "misto";
}

std::string typeKey(const std::vector<EntityType>& types)
{
    if (types.empty())
        return {};
    const std::string first = typeKey(types.front());
    for (EntityType t : types)
        if (typeKey(t) != first)
            return "misto";
    return first;
}

// Azioni per tipo di oggetto, le più specifiche prima. Per aggiungere un comando nuovo basta una riga: se il
// comando non c'è nel programma la voce non si vede.
const std::vector<TableItem>& typeActions(const std::string& key)
{
    static const std::map<std::string, std::vector<TableItem>> table = {
        {"polilinea",
         {{"PEDIT", "Modifica polilinea"},
          {"JOIN", "Unisci"},
          {"OFFSET", "Offset"},
          {"FILLET", "Raccorda"},
          {"BREAK", "Spezza"},
          {"DIVIDE", "Dividi"},
          {"EXPLODE", "Esplodi"}}},
        {"linea",
         {{"OFFSET", "Offset"},
          {"TRIM", "Taglia"},
          {"EXTEND", "Estendi"},
          {"LENGTHEN", "Allunga"},
          {"FILLET", "Raccorda"},
          {"BREAK", "Spezza"},
          {"JOIN", "Unisci"}}},
        {"arco", {{"OFFSET", "Offset"}, {"LENGTHEN", "Allunga"}, {"BREAK", "Spezza"}, {"JOIN", "Unisci"}, {"CENTERMARK", "Segno del centro"}}},
        {"cerchio", {{"OFFSET", "Offset"}, {"BREAK", "Spezza"}, {"CENTERMARK", "Segno del centro"}, {"DIVIDE", "Dividi"}}},
        {"ellisse", {{"OFFSET", "Offset"}, {"BREAK", "Spezza"}}},
        {"spline", {{"OFFSET", "Offset"}, {"JOIN", "Unisci"}, {"BREAK", "Spezza"}, {"DIVIDE", "Dividi"}}},
        {"testo",
         {{"TEXTEDIT", "Modifica testo", "singolo"},
          {"NUMERATESTI", "Numera testi"},
          {"ALLINEATESTI", "Allinea testi"},
          {"UNISCITESTI", "Unisci testi"},
          {"ALTEZZATESTI", "Altezza dei testi"},
          {"GIUSTIFICATESTI", "Giustifica testi"},
          {"MATCHPROP", "Copia proprietà"},
          {"TEXTTOFRONT", "Testi e quote in primo piano"},
          {"EXPLODE", "Esplodi"}}},
        {"blocco",
         {{"EATTEDIT", "Modifica attributi...", "attributi"},
          {"BEDIT", "Editor blocchi", "bloccoNominato"},
          {"ATTSYNC", "Sincronizza attributi", "attributi"},
          {"CONTABLOCCHI", "Conta blocchi"},
          {"BLOCCOSUFILE", "Blocco su file", "bloccoNominato"},
          {"XCLIP", "Ritaglia blocco"},
          {"EXPLODE", "Esplodi"}}},
        {"tratteggio", {{"HATCHEDIT", "Modifica tratteggio"}, {"HATCHTOBACK", "Tratteggi dietro"}, {"EXPLODE", "Esplodi"}}},
        {"quota",
         {{"DIMEDIT", "Testo della quota...", "", {"N"}},
          {"DIMTEDIT", "Sposta testo della quota"},
          {"SPAZIAQUOTE", "Spazia quote"},
          {"INTERROMPIQUOTE", "Interrompi quote"},
          {"ZIGZAGQUOTA", "Linea spezzata nella quota"},
          {"DIMCONTINUE", "Quota continua"},
          {"DIMBASELINE", "Quota dalla linea di base"},
          {"TEXTTOFRONT", "Testi e quote in primo piano"}}},
        {"direttrice",
         {{"MLEADERADD", "Aggiungi direttrice"},
          {"MLEADERREMOVE", "Rimuovi direttrice"},
          {"MLEADERALIGN", "Allinea direttrici"},
          {"MLEADERCOLLECT", "Raccogli direttrici"}}},
        {"tabella", {{"TABLEDIT", "Modifica tabella"}}},
        {"finestra", {{"VPCLIP", "Ritaglia finestra"}, {"VPLAYER", "Layer della finestra"}}},
        {"multilinea", {{"EXPLODE", "Esplodi"}}},
        {"copertura", {{"DRAWORDER", "Ordine di visualizzazione..."}}},
        {"immagine", {{"DRAWORDER", "Ordine di visualizzazione..."}}},
    };
    static const std::vector<TableItem> none;
    const auto it = table.find(key);
    return it == table.end() ? none : it->second;
}

namespace {

// Comandi di modifica validi per ogni oggetto, dopo quelli del tipo.
const std::vector<TableItem>& editActions()
{
    static const std::vector<TableItem> items = {
        {"MOVE", "Sposta"},
        {"COPY", "Copia"},
        {"ROTATE", "Ruota"},
        {"SCALE", "Scala"},
        {"MIRROR", "Specchio"},
        {"ERASE", "Cancella"},
        {"PROPERTIES", "Proprietà"},
        {"MATCHPROP", "Copia proprietà"},
        {"COPIASULAYER", "Copia su un layer"},
        {"IMPOSTADALAYER", "Proprietà DaLayer"},
        {"SPOSTASPAZIO", "Sposta fra spazi"},
        {"SELECTSIMILAR", "Seleziona simili"},
        {"ADDSELECTED", "Aggiungi selezione", "singolo"},
        {"ISOLATEOBJECTS", "Isola oggetti"},
        {"HIDEOBJECTS", "Nascondi oggetti"},
        {"UNISOLATEOBJECTS", "Termina isolamento", "nascosti"},
        {"DRAWORDER", "Ordine di visualizzazione..."},
        {"GROUP", "Raggruppa"},
        {"UNGROUP", "Separa gruppo"},
    };
    return items;
}

// Oggetti che fanno parte di una serie (ARRAY): si cambia la serie intera.
const std::vector<TableItem>& arrayActions()
{
    static const std::vector<TableItem> items = {{"MODIFICASERIE", "Modifica serie", "serie"}};
    return items;
}

const std::vector<TableItem>& clipboardActions(bool selected)
{
    static const std::vector<TableItem> withSelection = {
        {"CUTCLIP", "Taglia"}, {"COPYCLIP", "Copia negli appunti"}, {"COPYBASE", "Copia con punto base"}, {"PASTECLIP", "Incolla"}};
    static const std::vector<TableItem> withoutSelection = {
        {"PASTECLIP", "Incolla"}, {"PASTEBLOCK", "Incolla come blocco"}, {"PASTEORIG", "Incolla sulle coordinate originali"}};
    return selected ? withSelection : withoutSelection;
}

const std::vector<TableItem>& viewActions()
{
    static const std::vector<TableItem> items = {
        {"UNDO", "Annulla"}, {"REDO", "Ripristina"}, {"PAN", "Pan"}, {"ZOOM", "Zoom estensioni", "", {"E"}}};
    return items;
}

const std::vector<TableItem>& searchActions()
{
    static const std::vector<TableItem> items = {
        {"QSELECT", "Selezione rapida..."},
        {"FIND", "Trova..."},
        {"SELECTALL", "Seleziona tutto"},
        {"UNISOLATEOBJECTS", "Termina isolamento", "nascosti"},
        {"OPTIONS", "Opzioni..."},
    };
    return items;
}

bool usable(const TableItem& item, const MenuContext& context, const std::function<bool(const std::string&)>& exists)
{
    return (!*item.needs || context.facts.count(item.needs)) && exists(item.command);
}

bool sameAction(const MenuItem& a, const MenuItem& b) { return a.command == b.command && a.answers == b.answers; }

// Aggiunge le voci usabili di una tabella, senza doppioni (lo stesso comando può stare in due tabelle).
void append(std::vector<MenuItem>& out, const std::vector<TableItem>& items, const std::string& section, const MenuContext& context,
            const std::function<bool(const std::string&)>& exists)
{
    for (const TableItem& t : items) {
        if (!usable(t, context, exists))
            continue;
        MenuItem item{t.command, t.answers, t.label, section};
        if (std::none_of(out.begin(), out.end(), [&](const MenuItem& m) { return sameAction(m, item); }))
            out.push_back(std::move(item));
    }
}

std::string upper(std::string s)
{
    for (char& c : s)
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return s;
}

} // namespace

// --- Conteggi d'uso ---

void UsageCounts::record(const std::string& type, const std::string& command)
{
    if (type.empty() || command.empty())
        return;
    if (!counts_.count(type) && counts_.size() >= static_cast<std::size_t>(kMaxTypes))
        return;
    auto& perType = counts_[type];
    int& n = perType[command];
    ++n;
    if (n >= kMaxCount)
        for (auto& [name, value] : perType)
            value = std::max(1, value / 2);
    // Troppi comandi: si toglie il meno usato (ma non quello appena scelto).
    while (perType.size() > static_cast<std::size_t>(kMaxCommands)) {
        auto lowest = perType.end();
        for (auto it = perType.begin(); it != perType.end(); ++it)
            if (it->first != command && (lowest == perType.end() || it->second < lowest->second))
                lowest = it;
        perType.erase(lowest);
    }
}

int UsageCounts::count(const std::string& type, const std::string& command) const
{
    const auto* perType = forType(type);
    if (!perType)
        return 0;
    const auto it = perType->find(command);
    return it == perType->end() ? 0 : it->second;
}

const std::map<std::string, int>* UsageCounts::forType(const std::string& type) const
{
    const auto it = counts_.find(type);
    return it == counts_.end() ? nullptr : &it->second;
}

std::string UsageCounts::serialize() const
{
    std::string out;
    for (const auto& [type, perType] : counts_)
        for (const auto& [command, n] : perType) {
            if (!out.empty())
                out += ';';
            out += type + ' ' + command + ' ' + std::to_string(n);
        }
    return out;
}

UsageCounts UsageCounts::parse(const std::string& text)
{
    UsageCounts usage;
    if (text.size() > 64 * 1024)   // impostazioni rovinate: meglio ripartire da zero
        return usage;
    std::istringstream parts(text);
    std::string part;
    while (std::getline(parts, part, ';')) {
        std::istringstream fields(part);
        std::string type, command, extra;
        long long n = 0;
        if (!(fields >> type >> command >> n) || (fields >> extra) || n <= 0 || type.size() > 32 || command.size() > 64)
            continue;
        if (!usage.counts_.count(type) && usage.counts_.size() >= static_cast<std::size_t>(kMaxTypes))
            continue;
        auto& perType = usage.counts_[type];
        if (perType.size() < static_cast<std::size_t>(kMaxCommands))
            perType[command] = static_cast<int>(std::min<long long>(n, kMaxCount - 1));
    }
    return usage;
}

// --- Composizione del menu ---

std::vector<std::string> recentCommands(const std::vector<std::string>& history, int max,
                                        const std::function<bool(const std::string&)>& exists)
{
    std::vector<std::string> out;
    for (const std::string& raw : history) {
        if (static_cast<int>(out.size()) >= max)
            break;
        const std::string word = upper(raw);
        if (word.empty() || word.front() == '-' || std::find(out.begin(), out.end(), word) != out.end() || !exists(word))
            continue;
        out.push_back(word);
    }
    return out;
}

std::vector<MenuItem> build(const MenuContext& context, const UsageCounts& usage, const std::function<bool(const std::string&)>& exists)
{
    std::vector<MenuItem> out;
    if (context.type.empty()) {
        // "Ripeti" solo nel vuoto: su un oggetto vengono prima le sue azioni (e Invio ripete comunque).
        const std::string last = upper(context.lastCommand);
        if (!last.empty() && exists(last))
            out.push_back({last, {}, "Ripeti " + last, "ripeti"});
        // Niente sotto il cursore e niente selezionato: comandi recenti, appunti, vista, ricerca.
        for (const std::string& word : recentCommands(context.history, kRecentCommands, exists))
            out.push_back({word, {}, word, "recenti"});
        append(out, clipboardActions(false), "appunti", context, exists);
        append(out, viewActions(), "vista", context, exists);
        append(out, searchActions(), "ricerca", context, exists);
        return out;
    }

    // Un oggetto o una selezione: prima le azioni del tipo (e della serie di cui fa parte), poi quelle comuni.
    std::vector<MenuItem> actions;
    append(actions, arrayActions(), "oggetto", context, exists);
    append(actions, typeActions(context.type), "oggetto", context, exists);
    append(actions, editActions(), "modifica", context, exists);

    // Le più usate per questo tipo salgono in cima (a parità, resta l'ordine delle tabelle).
    std::vector<std::size_t> ranked;
    for (std::size_t i = 0; i < actions.size(); ++i)
        if (usage.count(context.type, actions[i].command) >= kFavouriteMinCount)
            ranked.push_back(i);
    std::stable_sort(ranked.begin(), ranked.end(), [&](std::size_t a, std::size_t b) {
        return usage.count(context.type, actions[a].command) > usage.count(context.type, actions[b].command);
    });
    if (ranked.size() > static_cast<std::size_t>(kFavourites))
        ranked.resize(kFavourites);
    for (std::size_t i : ranked) {
        MenuItem favourite = actions[i];
        favourite.section = "preferiti";
        out.push_back(std::move(favourite));
    }
    for (std::size_t i = 0; i < actions.size(); ++i)
        if (std::find(ranked.begin(), ranked.end(), i) == ranked.end())
            out.push_back(actions[i]);

    append(out, clipboardActions(true), "appunti", context, exists);
    append(out, searchActions(), "ricerca", context, exists);
    return out;
}

} // namespace cartesio::cursormenu
