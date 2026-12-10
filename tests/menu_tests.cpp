// Prove del menu del tasto destro (core/CursorMenu): voci senza oggetti, voci per tipo, comandi che non esistono,
// requisiti, voci più usate in cima, conteggi d'uso (limiti, testo delle impostazioni) e comandi recenti.
#include "core/CursorMenu.h"

#include <algorithm>
#include <cstdio>
#include <set>
#include <string>

using namespace cartesio;
using namespace cartesio::cursormenu;

namespace {

int failures = 0;

#define CHECK(cond)                                                                 \
    do {                                                                            \
        if (!(cond)) {                                                              \
            std::printf("FALLITO %s:%d: %s\n", __FILE__, __LINE__, #cond);          \
            ++failures;                                                             \
        }                                                                           \
    } while (0)

// Comandi "esistenti" per le prove: tutti tranne quelli nell'elenco.
std::function<bool(const std::string&)> allExcept(std::set<std::string> missing)
{
    return [missing](const std::string& c) { return !missing.count(c); };
}

int indexOf(const std::vector<MenuItem>& items, const std::string& command, const std::string& section = {})
{
    for (std::size_t i = 0; i < items.size(); ++i)
        if (items[i].command == command && (section.empty() || items[i].section == section))
            return static_cast<int>(i);
    return -1;
}

void testTypeKeys()
{
    CHECK(typeKey(EntityType::Polyline) == "polilinea");
    CHECK(typeKey(EntityType::Text) == "testo");
    CHECK(typeKey(EntityType::MText) == "testo");
    CHECK(typeKey(EntityType::Insert) == "blocco");
    CHECK(typeKey(std::vector<EntityType>{}).empty());
    CHECK(typeKey(std::vector<EntityType>{EntityType::Text, EntityType::MText}) == "testo");
    CHECK(typeKey(std::vector<EntityType>{EntityType::Line, EntityType::Circle}) == "misto");
    CHECK(typeActions("misto").empty());
    CHECK(!typeActions("polilinea").empty());
}

void testIdleMenu()
{
    MenuContext c;
    c.lastCommand = "line";
    c.history = {"LINE", "CIRCLE", "LINE", "-LAYER", "INESISTENTE", "MOVE", "COPY", "ARC", "TRIM", "OFFSET"};
    const auto items = build(c, {}, allExcept({"INESISTENTE"}));
    CHECK(!items.empty() && items[0].section == "ripeti" && items[0].command == "LINE" && items[0].label == "Ripeti LINE");
    std::vector<std::string> recent;
    for (const auto& i : items)
        if (i.section == "recenti")
            recent.push_back(i.command);
    CHECK((recent == std::vector<std::string>{"LINE", "CIRCLE", "MOVE", "COPY", "ARC"}));
    CHECK(indexOf(items, "UNDO", "vista") > indexOf(items, "PASTECLIP", "appunti"));
    CHECK(indexOf(items, "REDO") >= 0 && indexOf(items, "PAN") >= 0);
    const int zoom = indexOf(items, "ZOOM");
    CHECK(zoom >= 0 && items[zoom].answers == std::vector<std::string>{"E"});
    CHECK(indexOf(items, "QSELECT") >= 0 && indexOf(items, "FIND") >= 0);
    CHECK(indexOf(items, "MOVE", "modifica") < 0);        // niente comandi di modifica senza oggetti
    CHECK(indexOf(items, "UNISOLATEOBJECTS") < 0);        // nessun oggetto nascosto
    c.facts.insert("nascosti");
    CHECK(indexOf(build(c, {}, allExcept({})), "UNISOLATEOBJECTS") >= 0);
    // Senza ultimo comando niente "Ripeti"; un comando che non c'è più non si ripete.
    c.lastCommand.clear();
    CHECK(indexOf(build(c, {}, allExcept({})), "LINE", "ripeti") < 0);
    c.lastCommand = "INESISTENTE";
    CHECK(build(c, {}, allExcept({"INESISTENTE"}))[0].section != "ripeti");
}

void testTypeMenus()
{
    MenuContext c;
    c.type = "polilinea";
    c.lastCommand = "LINE";   // su un oggetto niente "Ripeti": prima le sue azioni
    auto items = build(c, {}, allExcept({}));
    CHECK(items[0].command == "PEDIT" && items[0].section == "oggetto");
    CHECK(indexOf(items, "LINE") < 0);
    CHECK(indexOf(items, "JOIN") < indexOf(items, "MOVE"));
    CHECK(indexOf(items, "MOVE", "modifica") >= 0 && indexOf(items, "ERASE") >= 0 && indexOf(items, "PROPERTIES") >= 0);
    CHECK(indexOf(items, "SELECTSIMILAR") >= 0 && indexOf(items, "ISOLATEOBJECTS") >= 0 && indexOf(items, "HIDEOBJECTS") >= 0);
    CHECK(indexOf(items, "COPYCLIP", "appunti") >= 0);
    CHECK(indexOf(items, "UNDO") < 0);
    CHECK(indexOf(items, "ADDSELECTED") < 0);   // solo con un oggetto
    // Un comando che manca (es. aggiunto da un altro ramo) non compare.
    items = build(c, {}, allExcept({"PEDIT"}));
    CHECK(indexOf(items, "PEDIT") < 0 && items[0].command == "JOIN");

    // Testo: la modifica solo per un oggetto; MATCHPROP una volta sola (è anche fra le comuni).
    c.type = "testo";
    items = build(c, {}, allExcept({}));
    CHECK(indexOf(items, "TEXTEDIT") < 0);
    c.facts = {"singolo"};
    items = build(c, {}, allExcept({}));
    CHECK(items[0].command == "TEXTEDIT");
    CHECK(std::count_if(items.begin(), items.end(), [](const MenuItem& m) { return m.command == "MATCHPROP"; }) == 1);
    CHECK(indexOf(items, "ADDSELECTED") >= 0);

    // Blocco: attributi solo se ne ha, editor solo per un blocco con nome.
    c.type = "blocco";
    c.facts = {"singolo"};
    items = build(c, {}, allExcept({}));
    CHECK(indexOf(items, "EATTEDIT") < 0 && indexOf(items, "BEDIT") < 0 && indexOf(items, "XCLIP") >= 0);
    c.facts = {"singolo", "attributi", "bloccoNominato"};
    items = build(c, {}, allExcept({}));
    CHECK(items[0].command == "EATTEDIT" && items[1].command == "BEDIT");

    // Quota: testo sostitutivo con DIMEDIT e la risposta "N".
    c.type = "quota";
    c.facts.clear();
    items = build(c, {}, allExcept({}));
    CHECK(items[0].command == "DIMEDIT" && items[0].answers == std::vector<std::string>{"N"});
    CHECK(indexOf(items, "SPAZIAQUOTE", "oggetto") > 0 && indexOf(items, "ZIGZAGQUOTA", "oggetto") < indexOf(items, "MOVE"));

    // Strumenti dei testi e dei blocchi; Modifica serie solo per gli oggetti di una serie, e per primo.
    c.type = "testo";
    c.facts = {"singolo"};
    items = build(c, {}, allExcept({}));
    CHECK(indexOf(items, "NUMERATESTI", "oggetto") > 0 && indexOf(items, "GIUSTIFICATESTI", "oggetto") < indexOf(items, "MOVE"));
    CHECK(indexOf(items, "MODIFICASERIE") < 0);
    CHECK(indexOf(items, "COPIASULAYER", "modifica") >= 0 && indexOf(items, "SPOSTASPAZIO", "modifica") >= 0);
    c.facts = {"singolo", "serie"};
    CHECK(build(c, {}, allExcept({}))[0].command == "MODIFICASERIE");
    c.type = "blocco";
    c.facts = {"singolo"};
    items = build(c, {}, allExcept({"COPIASULAYER"}));
    CHECK(indexOf(items, "CONTABLOCCHI") >= 0 && indexOf(items, "BLOCCOSUFILE") < 0 && indexOf(items, "COPIASULAYER") < 0);
    c.facts = {"singolo", "bloccoNominato"};
    CHECK(indexOf(build(c, {}, allExcept({})), "BLOCCOSUFILE") >= 0);
    c.facts.clear();

    c.type = "tratteggio";
    CHECK(build(c, {}, allExcept({}))[0].command == "HATCHEDIT");

    // Più tipi insieme: solo le comuni.
    c.type = "misto";
    items = build(c, {}, allExcept({}));
    CHECK(!items.empty() && items[0].command == "MOVE");
}

void testFavourites()
{
    MenuContext c;
    c.type = "polilinea";
    UsageCounts usage;
    usage.record("polilinea", "ERASE");   // una volta sola: non basta
    auto items = build(c, usage, allExcept({}));
    CHECK(items[0].command == "PEDIT");
    usage.record("polilinea", "ERASE");
    for (int i = 0; i < 5; ++i)
        usage.record("polilinea", "ROTATE");
    for (int i = 0; i < 3; ++i)
        usage.record("polilinea", "JOIN");
    for (int i = 0; i < 9; ++i)
        usage.record("polilinea", "INESISTENTE");   // non esiste: non entra nei preferiti
    for (int i = 0; i < 9; ++i)
        usage.record("testo", "MOVE");              // vale solo per i testi
    usage.record("polilinea", "SCALE");
    usage.record("polilinea", "SCALE");
    items = build(c, usage, allExcept({"INESISTENTE"}));
    CHECK(items[0].command == "ROTATE" && items[0].section == "preferiti");
    CHECK(items[1].command == "JOIN" && items[1].section == "preferiti");
    // A parità (ERASE e SCALE a 2) resta l'ordine della tabella: SCALE viene prima di ERASE.
    CHECK(items[2].command == "SCALE" && items[2].section == "preferiti");
    CHECK(items[3].section == "oggetto" && items[3].command == "PEDIT");
    // Nessun doppione: le voci salite non restano anche al loro posto.
    CHECK(std::count_if(items.begin(), items.end(), [](const MenuItem& m) { return m.command == "ROTATE"; }) == 1);
    CHECK(indexOf(items, "ERASE", "modifica") >= 0);
    CHECK(indexOf(items, "MOVE") > indexOf(items, "PEDIT"));
}

void testUsageCounts()
{
    UsageCounts u;
    u.record("", "MOVE");
    u.record("linea", "");
    CHECK(u.empty());
    u.record("linea", "MOVE");
    u.record("linea", "MOVE");
    u.record("testo", "TEXTEDIT");
    CHECK(u.count("linea", "MOVE") == 2 && u.count("linea", "COPY") == 0 && u.count("cerchio", "MOVE") == 0);
    const std::string text = u.serialize();
    CHECK(text == "linea MOVE 2;testo TEXTEDIT 1");
    const UsageCounts back = UsageCounts::parse(text);
    CHECK(back.serialize() == text);
    // Parti rovinate ignorate, valori enormi limitati.
    const UsageCounts bad = UsageCounts::parse("linea MOVE x;;testo;quota DIMEDIT -3;blocco BEDIT 99999999999;a b 1 2");
    CHECK(bad.serialize() == "blocco BEDIT 999");
    CHECK(UsageCounts::parse(std::string(70000, 'a')).empty());
    // Al tetto i conteggi del tipo si dimezzano, l'ordine resta.
    UsageCounts big;
    big.record("linea", "COPY");
    big.record("linea", "COPY");
    for (int i = 0; i < UsageCounts::kMaxCount; ++i)
        big.record("linea", "MOVE");
    CHECK(big.count("linea", "MOVE") == UsageCounts::kMaxCount / 2);
    CHECK(big.count("linea", "COPY") == 1);
    // Troppi comandi per tipo: si dimentica il meno usato, mai quello appena scelto.
    UsageCounts many;
    for (int i = 0; i < UsageCounts::kMaxCommands; ++i) {
        many.record("linea", "C" + std::to_string(i));
        many.record("linea", "C" + std::to_string(i));
    }
    many.record("linea", "NUOVO");
    CHECK(many.forType("linea")->size() == static_cast<std::size_t>(UsageCounts::kMaxCommands));
    CHECK(many.count("linea", "NUOVO") == 1);
    // Troppi tipi: i nuovi non si registrano.
    UsageCounts types;
    for (int i = 0; i < UsageCounts::kMaxTypes + 5; ++i)
        types.record("t" + std::to_string(i), "MOVE");
    CHECK(types.count("t0", "MOVE") == 1 && types.count("t" + std::to_string(UsageCounts::kMaxTypes), "MOVE") == 0);
    types.clear();
    CHECK(types.empty());
}

void testRecent()
{
    const auto exists = allExcept({"XYZ"});
    CHECK((recentCommands({"line", "LINE", "-plot", "XYZ", "", "circle"}, 5, exists) == std::vector<std::string>{"LINE", "CIRCLE"}));
    CHECK((recentCommands({"A", "B", "C"}, 2, exists) == std::vector<std::string>{"A", "B"}));
    CHECK(recentCommands({}, 5, exists).empty());
}

} // namespace

int main()
{
    testTypeKeys();
    testIdleMenu();
    testTypeMenus();
    testFavourites();
    testUsageCounts();
    testRecent();
    if (failures)
        std::printf("%d prove fallite\n", failures);
    else
        std::printf("Tutte le prove del menu sono passate\n");
    return failures ? 1 : 0;
}
