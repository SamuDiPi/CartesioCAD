// Documento del piano di manutenzione: parti, codici, indici, HTML (per il PDF), Word (.docx) e CSV.
#include "core/Maintenance.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <set>

namespace cartesio::maintenance {

namespace {

// ------------------------------------------------------------------ codici

struct CodedCard {
    const Card* card = nullptr;
    std::string code;                    // "01.03.02"
};
struct CodedUnit {
    Unit unit;                           // copia: l'unità di ripiego non è nel piano
    std::string code;                    // "01.03"
    std::vector<CodedCard> cards;
};

std::string two(int n)
{
    char buf[16];
    std::snprintf(buf, sizeof buf, "%02d", n);
    return buf;
}

bool usedByElements(const Plan& plan, const std::string& card)
{
    return std::any_of(plan.elements.begin(), plan.elements.end(), [&card](const Element& e) { return e.card == card; });
}

std::vector<CodedUnit> codes(const Plan& plan)
{
    std::vector<CodedUnit> out;
    std::vector<const Card*> cards;
    for (const Card& c : plan.cards)
        if (usedByElements(plan, c.id))
            cards.push_back(&c);
    for (const Unit& u : plan.units) {
        CodedUnit cu{u, {}, {}};
        for (const Card* c : cards)
            if (c->unit == u.id)
                cu.cards.push_back({c, {}});
        if (!cu.cards.empty())
            out.push_back(std::move(cu));
    }
    CodedUnit other{Unit{"altri", "Altri elementi", "", {}, {}}, {}, {}};
    for (const Card* c : cards)
        if (!plan.unit(c->unit))
            other.cards.push_back({c, {}});
    if (!other.cards.empty())
        out.push_back(std::move(other));
    for (std::size_t i = 0; i < out.size(); ++i) {
        out[i].code = "01." + two(static_cast<int>(i + 1));
        for (std::size_t j = 0; j < out[i].cards.size(); ++j)
            out[i].cards[j].code = out[i].code + "." + two(static_cast<int>(j + 1));
    }
    return out;
}

std::string numbered(const std::vector<std::string>& items)
{
    std::string out;
    for (std::size_t i = 0; i < items.size(); ++i)
        out += (i ? "; " : "") + std::to_string(i + 1) + ") " + items[i];
    return out + ".";
}

std::string number(double v)
{
    char buf[32];
    std::snprintf(buf, sizeof buf, "%.2f", v);
    std::string s = buf;
    while (!s.empty() && s.back() == '0')
        s.pop_back();
    if (!s.empty() && s.back() == '.')
        s.pop_back();
    std::replace(s.begin(), s.end(), '.', ',');
    return s;
}

// ------------------------------------------------------------------ costruzione delle parti

class Writer {
public:
    explicit Writer(const Plan& plan) : plan_(plan), units_(codes(plan)) {}

    std::vector<Part> build()
    {
        std::vector<Part> parts;
        parts.push_back(manual(true));
        parts.push_back(manual(false));
        parts.push_back(performances());
        parts.push_back(program(true));
        parts.push_back(program(false));
        return parts;
    }

private:
    Block& add(Block::Kind k, std::string text = {}, int size = 0)
    {
        Block b;
        b.kind = k;
        b.text = std::move(text);
        b.size = size;
        part_->blocks.push_back(std::move(b));
        return part_->blocks.back();
    }

    std::string anchor(std::string text, int level)
    {
        const std::string a = "m" + std::to_string(++anchors_);
        part_->index.push_back({std::move(text), a, level});
        return a;
    }

    void cover(const std::string& title, const std::string& subtitle)
    {
        add(Block::Kind::Spacer);
        if (!plan_.municipality.empty())
            add(Block::Kind::Cover, "Comune di " + plan_.municipality, 0);
        if (!plan_.province.empty())
            add(Block::Kind::Cover, "Provincia di " + plan_.province, 0);
        add(Block::Kind::Spacer);
        add(Block::Kind::Spacer);
        add(Block::Kind::Cover, "PIANO DI MANUTENZIONE", 1);
        add(Block::Kind::Cover, title, 2);
        if (!subtitle.empty())
            add(Block::Kind::Cover, subtitle, 1);
        add(Block::Kind::Cover, "(articolo 27 dell'Allegato I.7 al D.Lgs. 31 marzo 2023, n. 36)", 0);
        add(Block::Kind::Spacer);
        add(Block::Kind::Spacer);
        add(Block::Kind::Cover, "OGGETTO: " + plan_.work, 3);
        if (!plan_.client.empty())
            add(Block::Kind::Cover, "COMMITTENTE: " + plan_.client, 3);
        add(Block::Kind::Spacer);
        std::string when = plan_.municipality;
        if (!plan_.date.empty())
            when += (when.empty() ? "" : ", ") + plan_.date;
        if (!when.empty())
            add(Block::Kind::Cover, when, 3);
        add(Block::Kind::Spacer);
        add(Block::Kind::Cover, "IL TECNICO", 4);
        add(Block::Kind::Spacer);
        add(Block::Kind::Cover, "______________________________", 4);
        if (!plan_.author.empty())
            add(Block::Kind::Cover, "(" + plan_.author + ")", 4);
        if (!plan_.firm.empty()) {
            add(Block::Kind::Spacer);
            add(Block::Kind::Spacer);
            add(Block::Kind::Cover, plan_.firm, 0);
        }
        add(Block::Kind::PageBreak);
    }

    void generalPage(bool use)
    {
        add(Block::Kind::Title, "PIANO DI MANUTENZIONE");
        if (!plan_.municipality.empty())
            add(Block::Kind::Cover, "Comune di: " + plan_.municipality, 3);
        if (!plan_.province.empty())
            add(Block::Kind::Cover, "Provincia di: " + plan_.province, 3);
        add(Block::Kind::Cover, "OGGETTO: " + plan_.work, 3);
        add(Block::Kind::Spacer);
        if (use && !plan_.introduction.empty()) {
            add(Block::Kind::Caption, "PREMESSA");
            std::size_t start = 0;
            const std::string& t = plan_.introduction;
            for (std::size_t i = 0; i <= t.size(); ++i)
                if (i == t.size() || t[i] == '\n') {
                    const std::string line = t.substr(start, i - start);
                    if (line.find_first_not_of(" \t\r") != std::string::npos)
                        add(Block::Kind::Paragraph, line);
                    start = i + 1;
                }
            add(Block::Kind::Spacer);
        }
        if (use && !plan_.credits.empty()) {
            add(Block::Kind::Caption, "FONTI DELLE SCHEDE");
            for (const std::string& line : plan_.credits)
                add(Block::Kind::Bullet, line);
            add(Block::Kind::Spacer);
        }
        add(Block::Kind::Caption, "CORPI D'OPERA:");
        add(Block::Kind::Bullet, "01 " + plan_.bodyName());
        add(Block::Kind::PageBreak);
        add(Block::Kind::Label, "Corpo d'opera: 01");
        add(Block::Kind::Heading1, plan_.bodyName()).anchor = anchor("01 " + plan_.bodyName(), 0);
        add(Block::Kind::Caption, "UNITÀ TECNOLOGICHE:");
        for (const CodedUnit& u : units_)
            add(Block::Kind::Bullet, u.code + " " + u.unit.name);
    }

    std::string requirementCode(const std::string& owner, std::size_t i) { return owner + ".R" + two(static_cast<int>(i + 1)); }

    void requirements(const std::vector<Requirement>& list, const std::string& owner, const char* title)
    {
        if (list.empty())
            return;
        add(Block::Kind::Caption, title);
        for (std::size_t i = 0; i < list.size(); ++i) {
            const Requirement& r = list[i];
            add(Block::Kind::Item, requirementCode(owner, i) + " " + r.name).keepWithNext = true;
            if (!r.reqClass.empty())
                add(Block::Kind::Detail, "Classe di requisiti: " + r.reqClass);
            if (!r.needClass.empty())
                add(Block::Kind::Detail, "Classe di esigenza: " + r.needClass);
            if (!r.description.empty())
                add(Block::Kind::Paragraph, r.description);
            if (!r.performance.empty())
                add(Block::Kind::Detail, "Prestazioni: " + r.performance);
            if (!r.minimum.empty())
                add(Block::Kind::Detail, "Livello minimo della prestazione: " + r.minimum);
        }
    }

    void anomalies(const CodedCard& cc)
    {
        if (cc.card->anomalies.empty())
            return;
        add(Block::Kind::Caption, "ANOMALIE RISCONTRABILI");
        for (std::size_t i = 0; i < cc.card->anomalies.size(); ++i) {
            const Anomaly& a = cc.card->anomalies[i];
            add(Block::Kind::Item, cc.code + ".A" + two(static_cast<int>(i + 1)) + " " + a.name).keepWithNext = !a.description.empty();
            if (!a.description.empty())
                add(Block::Kind::Paragraph, a.description);
        }
    }

    void activities(const CodedCard& cc, bool controls, bool user, const char* title)
    {
        const std::vector<Activity>& list = controls ? cc.card->controls : cc.card->interventions;
        bool any = false;
        for (std::size_t i = 0; i < list.size(); ++i) {
            const Activity& a = list[i];
            if ((a.who == Who::User) != user)
                continue;
            if (!any)
                add(Block::Kind::Caption, title);
            any = true;
            add(Block::Kind::Item, cc.code + (controls ? ".C" : ".I") + two(static_cast<int>(i + 1)) + " " + a.title()).keepWithNext = true;
            add(Block::Kind::Detail, "Cadenza: " + frequencyText(a.frequency));
            if (controls && !a.type.empty())
                add(Block::Kind::Detail, "Tipologia: " + a.type);
            if (!a.name.empty() && !a.description.empty())
                add(Block::Kind::Paragraph, a.description);
            if (!a.requirements.empty())
                add(Block::Kind::Detail, "\xE2\x80\xA2 Requisiti da verificare: " + numbered(a.requirements));
            if (!a.anomalies.empty())
                add(Block::Kind::Detail, "\xE2\x80\xA2 Anomalie riscontrabili: " + numbered(a.anomalies));
            if (!user) {
                std::string who = std::string("\xE2\x80\xA2 Esecutore: ") + whoName(a.who);
                if (!a.trades.empty())
                    who += "; ditte specializzate: " + a.trades;
                add(Block::Kind::Detail, who + ".");
            }
        }
    }

    Part manual(bool use)
    {
        Part part;
        part.name = use ? "Manuale d'uso" : "Manuale di manutenzione";
        part_ = &part;
        cover(use ? "MANUALE D'USO" : "MANUALE DI MANUTENZIONE", "");
        generalPage(use);
        for (const CodedUnit& u : units_) {
            add(Block::Kind::PageBreak);
            add(Block::Kind::Label, "Unità tecnologica: " + u.code);
            add(Block::Kind::Heading1, u.unit.name).anchor = anchor(u.code + " - " + u.unit.name, 1);
            if (!u.unit.description.empty())
                add(Block::Kind::Paragraph, u.unit.description);
            if (!use)
                requirements(u.unit.requirements, u.code, "REQUISITI E PRESTAZIONI (UNITÀ TECNOLOGICA)");
            add(Block::Kind::Caption, "ELEMENTI MANUTENIBILI DELL'UNITÀ TECNOLOGICA:");
            for (const CodedCard& cc : u.cards)
                add(Block::Kind::Bullet, cc.code + " " + cc.card->name);
            for (const CodedCard& cc : u.cards) {
                const Card& c = *cc.card;
                add(Block::Kind::Spacer);
                add(Block::Kind::Label, "Elemento manutenibile: " + cc.code).keepWithNext = true;
                add(Block::Kind::Heading1, c.name).anchor = anchor(cc.code + " - " + c.name, 2);
                add(Block::Kind::Label, "Unità tecnologica: " + u.code + "\n" + u.unit.name);
                if (!c.description.empty())
                    add(Block::Kind::Paragraph, c.description);
                if (use) {
                    if (!c.use.empty()) {
                        add(Block::Kind::Caption, "MODALITÀ D'USO CORRETTO:");
                        add(Block::Kind::Paragraph, c.use);
                    }
                    anomalies(cc);
                    activities(cc, true, true, "CONTROLLI ESEGUIBILI DALL'UTENTE");
                    activities(cc, false, true, "MANUTENZIONI ESEGUIBILI DALL'UTENTE");
                    std::vector<std::string> where;
                    for (const Element& e : plan_.elements)
                        if (e.card == c.id) {
                            std::string line = e.id + " " + e.name;
                            std::string extra = e.location;
                            if (e.quantity > 0.0)
                                extra += (extra.empty() ? "" : ", ") + number(e.quantity) + " " + e.unit;
                            if (!extra.empty())
                                line += " (" + extra + ")";
                            where.push_back(line);
                        }
                    if (!where.empty()) {
                        add(Block::Kind::Caption, "COLLOCAZIONE NELL'OPERA");
                        for (const std::string& w : where)
                            add(Block::Kind::Bullet, w);
                    }
                } else {
                    requirements(c.requirements, cc.code, "REQUISITI E PRESTAZIONI (ELEMENTO MANUTENIBILE)");
                    anomalies(cc);
                    activities(cc, true, false, "CONTROLLI ESEGUIBILI DA PERSONALE SPECIALIZZATO");
                    activities(cc, false, false, "MANUTENZIONI ESEGUIBILI DA PERSONALE SPECIALIZZATO");
                    if (!c.references.empty()) {
                        add(Block::Kind::Caption, "RIFERIMENTI");
                        add(Block::Kind::Paragraph, c.references);
                    }
                }
            }
        }
        part_ = nullptr;
        return part;
    }

    void unitLabel(const CodedUnit& u, std::string* anchorOut = nullptr, int level = 0)
    {
        Block& b = add(Block::Kind::Label, "01 - " + plan_.bodyName() + "\n" + u.code + " - " + u.unit.name);
        b.keepWithNext = true;
        if (anchorOut)
            b.anchor = *anchorOut = anchor(u.code + " - " + u.unit.name, level);
    }

    void tableRow(Block& t, std::vector<std::string> cells, int style)
    {
        t.rows.push_back(std::move(cells));
        t.rowStyle.push_back(style);
    }

    // Controlli che verificano il requisito: della scheda (o di tutte le schede dell'unità per un requisito di unità).
    void linkedControls(Block& t, const CodedUnit& u, const CodedCard* only, const std::string& requirement)
    {
        for (const CodedCard& cc : u.cards) {
            if (only && cc.card != only->card)
                continue;
            for (std::size_t i = 0; i < cc.card->controls.size(); ++i) {
                const Activity& a = cc.card->controls[i];
                if (std::any_of(a.requirements.begin(), a.requirements.end(), [&requirement](const std::string& r) { return r == requirement; }))
                    tableRow(t, {cc.code + ".C" + two(static_cast<int>(i + 1)), "Controllo: " + a.title(), a.type, frequencyText(a.frequency)}, 0);
            }
        }
    }

    Part performances()
    {
        Part part;
        part.name = "Sottoprogramma delle prestazioni";
        part_ = &part;
        cover("PROGRAMMA DI MANUTENZIONE", "SOTTOPROGRAMMA DELLE PRESTAZIONI");
        const std::string other = "Altri requisiti";
        std::vector<std::string> classes;
        const auto note = [&classes, &other](const std::vector<Requirement>& list) {
            for (const Requirement& r : list) {
                const std::string c = r.reqClass.empty() ? other : r.reqClass;
                if (std::find(classes.begin(), classes.end(), c) == classes.end())
                    classes.push_back(c);
            }
        };
        for (const CodedUnit& u : units_) {
            note(u.unit.requirements);
            for (const CodedCard& cc : u.cards)
                note(cc.card->requirements);
        }
        // "Altri requisiti" (senza classe) in fondo.
        std::stable_partition(classes.begin(), classes.end(), [&other](const std::string& c) { return c != other; });
        if (classes.empty())
            add(Block::Kind::Paragraph, "Le schede del piano non hanno requisiti.");
        bool first = true;
        for (const std::string& cls : classes) {
            if (!first)
                add(Block::Kind::PageBreak);
            first = false;
            add(Block::Kind::Label, "Classe di requisiti:").keepWithNext = true;
            add(Block::Kind::Heading1, cls).anchor = anchor(cls, 0);
            const auto inClass = [&cls, &other](const Requirement& r) { return (r.reqClass.empty() ? other : r.reqClass) == cls; };
            for (const CodedUnit& u : units_) {
                const bool unitHas = std::any_of(u.unit.requirements.begin(), u.unit.requirements.end(), inClass);
                const bool cardHas = std::any_of(u.cards.begin(), u.cards.end(), [&inClass](const CodedCard& cc) {
                    return std::any_of(cc.card->requirements.begin(), cc.card->requirements.end(), inClass);
                });
                if (!unitHas && !cardHas)
                    continue;
                unitLabel(u);
                Block t;
                t.kind = Block::Kind::Table;
                t.rows = {{"Codice", "Elementi manutenibili / Requisiti e prestazioni / Controlli", "Tipologia", "Frequenza"}};
                t.widths = {15, 55, 16, 14};
                const auto requirementRows = [&](const std::vector<Requirement>& list, const std::string& owner, const CodedCard* only) {
                    for (std::size_t i = 0; i < list.size(); ++i) {
                        if (!inClass(list[i]))
                            continue;
                        tableRow(t, {requirementCode(owner, i), "Requisito: " + list[i].name, "", ""}, 0);
                        if (!list[i].description.empty())
                            tableRow(t, {"", list[i].description, "", ""}, 2);
                        linkedControls(t, u, only, list[i].name);
                    }
                };
                if (unitHas) {
                    tableRow(t, {u.code, u.unit.name, "", ""}, 1);
                    requirementRows(u.unit.requirements, u.code, nullptr);
                }
                for (const CodedCard& cc : u.cards)
                    if (std::any_of(cc.card->requirements.begin(), cc.card->requirements.end(), inClass)) {
                        tableRow(t, {cc.code, cc.card->name, "", ""}, 1);
                        requirementRows(cc.card->requirements, cc.code, &cc);
                    }
                part_->blocks.push_back(std::move(t));
            }
        }
        part_ = nullptr;
        return part;
    }

    Part program(bool controls)
    {
        Part part;
        part.name = controls ? "Sottoprogramma dei controlli" : "Sottoprogramma degli interventi";
        part_ = &part;
        cover("PROGRAMMA DI MANUTENZIONE", controls ? "SOTTOPROGRAMMA DEI CONTROLLI" : "SOTTOPROGRAMMA DEGLI INTERVENTI");
        bool any = false;
        for (const CodedUnit& u : units_) {
            const bool has = std::any_of(u.cards.begin(), u.cards.end(), [controls](const CodedCard& cc) {
                return !(controls ? cc.card->controls : cc.card->interventions).empty();
            });
            if (!has)
                continue;
            any = true;
            std::string a;
            unitLabel(u, &a, 0);
            Block t;
            t.kind = Block::Kind::Table;
            if (controls) {
                t.rows = {{"Codice", "Elementi manutenibili / Controlli", "Tipologia", "Frequenza"}};
                t.widths = {15, 55, 16, 14};
            } else {
                t.rows = {{"Codice", "Elementi manutenibili / Interventi", "Frequenza"}};
                t.widths = {15, 70, 15};
            }
            for (const CodedCard& cc : u.cards) {
                const std::vector<Activity>& list = controls ? cc.card->controls : cc.card->interventions;
                if (list.empty())
                    continue;
                tableRow(t, controls ? std::vector<std::string>{cc.code, cc.card->name, "", ""}
                                     : std::vector<std::string>{cc.code, cc.card->name, ""},
                         1);
                // Prima le frequenze più fitte; "quando occorre" e "a guasto" in fondo.
                std::vector<std::size_t> order(list.size());
                for (std::size_t i = 0; i < order.size(); ++i)
                    order[i] = i;
                std::stable_sort(order.begin(), order.end(),
                                 [&list](std::size_t x, std::size_t y) { return list[x].frequency.days() < list[y].frequency.days(); });
                for (std::size_t i : order) {
                    const Activity& act = list[i];
                    const std::string code = cc.code + (controls ? ".C" : ".I") + two(static_cast<int>(i + 1));
                    const std::string what = (controls ? "Controllo: " : "Intervento: ") + act.title();
                    if (controls)
                        tableRow(t, {code, what, act.type, frequencyText(act.frequency)}, 0);
                    else
                        tableRow(t, {code, what, frequencyText(act.frequency)}, 0);
                    if (!act.name.empty() && !act.description.empty())
                        tableRow(t, controls ? std::vector<std::string>{"", act.description, "", ""}
                                             : std::vector<std::string>{"", act.description, ""},
                                 2);
                }
            }
            part_->blocks.push_back(std::move(t));
        }
        if (!any)
            add(Block::Kind::Paragraph, controls ? "Nessun controllo nelle schede del piano." : "Nessun intervento nelle schede del piano.");
        part_ = nullptr;
        return part;
    }

    const Plan& plan_;
    std::vector<CodedUnit> units_;
    Part* part_ = nullptr;
    int anchors_ = 0;
};

// ------------------------------------------------------------------ HTML

std::string escapeXml(std::string_view s)
{
    std::string out;
    out.reserve(s.size() + 16);
    for (char ch : s) {
        const auto c = static_cast<unsigned char>(ch);
        switch (ch) {
        case '&': out += "&amp;"; break;
        case '<': out += "&lt;"; break;
        case '>': out += "&gt;"; break;
        case '"': out += "&quot;"; break;
        default:
            if (c >= 0x20 || ch == '\t' || ch == '\n')
                out += ch;   // gli altri caratteri di controllo non sono ammessi nell'XML
        }
    }
    return out;
}

std::string htmlLines(std::string_view s)
{
    std::string out;
    std::size_t start = 0;
    for (std::size_t i = 0; i <= s.size(); ++i)
        if (i == s.size() || s[i] == '\n') {
            out += (start ? "<br>" : "") + escapeXml(s.substr(start, i - start));
            start = i + 1;
        }
    return out;
}

} // namespace

std::vector<Part> buildDocument(const Plan& plan) { return Writer(plan).build(); }

std::string partHtml(const Part& part, const std::map<std::string, int>* pages)
{
    // QTextDocument (stampa in PDF) legge solo una parte dei CSS: bordi e sfondi delle tabelle vanno come attributi.
    std::string h = "<!DOCTYPE html><html><head><meta charset=\"utf-8\"><title>" + escapeXml(part.name) +
                    "</title><style>"
                    "body{font-family:'Segoe UI',Arial,sans-serif;font-size:9.5pt;color:#000}"
                    "p{margin:2pt 0}"
                    "p.title{font-size:17pt;font-weight:bold;text-align:center;margin:0 0 14pt 0}"
                    "p.c0{text-align:center;font-size:11pt;margin:3pt 0}"
                    "p.c1{text-align:center;font-size:16pt;font-weight:bold;margin:6pt 0}"
                    "p.c2{text-align:center;font-size:22pt;font-weight:bold;color:#1f3a73;margin:8pt 0}"
                    "p.c3{font-size:11pt;margin:4pt 0}"
                    "p.c4{text-align:right;font-size:11pt;margin:2pt 40pt 2pt 0}"
                    "p.label{text-align:right;font-weight:bold;font-size:9.5pt;margin:6pt 0 2pt 0}"
                    "p.caption{font-weight:bold;font-size:9.5pt;color:#7a1414;margin:9pt 0 3pt 0}"
                    "p.item{font-weight:bold;margin:5pt 0 1pt 0}"
                    "p.detail{margin:1pt 0 1pt 14pt;font-size:9pt}"
                    "p.spacer{margin:0;font-size:12pt}"
                    "p.bullet{margin:1pt 0 1pt 14pt}"
                    "p.index0{font-weight:bold;margin:4pt 0 1pt 0}"
                    "td{vertical-align:top}"
                    "</style></head><body>";
    bool breakNext = false;
    for (const Block& b : part.blocks) {
        if (b.kind == Block::Kind::PageBreak) {
            breakNext = true;
            continue;
        }
        const std::string brk = breakNext ? " style=\"page-break-before:always\"" : "";
        breakNext = false;
        const std::string a = b.anchor.empty() ? std::string() : "<a name=\"" + b.anchor + "\"></a>";
        switch (b.kind) {
        case Block::Kind::Title: h += "<p class=\"title\"" + brk + ">" + a + htmlLines(b.text) + "</p>"; break;
        case Block::Kind::Cover:
            h += "<p class=\"c" + std::to_string(std::clamp(b.size, 0, 4)) + "\"" + brk + ">" + a + htmlLines(b.text) + "</p>";
            break;
        case Block::Kind::Heading1:
            h += std::string("<table width=\"100%\" border=\"1\" cellspacing=\"0\" cellpadding=\"4\" bgcolor=\"#e8ecf4\" "
                             "style=\"border-collapse:collapse;border-style:solid;border-color:#8090b0;margin:2pt 0 4pt 0;") +
                 (brk.empty() ? "" : "page-break-before:always;") +
                 "\"><tr><td><span style=\"font-size:14pt;font-weight:bold;color:#1f3a73\">" + a + htmlLines(b.text) +
                 "</span></td></tr></table>";
            break;
        case Block::Kind::Label: h += "<p class=\"label\"" + brk + ">" + a + htmlLines(b.text) + "</p>"; break;
        case Block::Kind::Caption: h += "<p class=\"caption\"" + brk + ">" + a + htmlLines(b.text) + "</p>"; break;
        case Block::Kind::Item: h += "<p class=\"item\"" + brk + ">" + a + htmlLines(b.text) + "</p>"; break;
        case Block::Kind::Detail: h += "<p class=\"detail\"" + brk + ">" + a + htmlLines(b.text) + "</p>"; break;
        case Block::Kind::Paragraph: h += "<p" + brk + ">" + a + htmlLines(b.text) + "</p>"; break;
        case Block::Kind::Bullet: h += "<p class=\"bullet\"" + brk + ">" + a + "\xC2\xB0 " + htmlLines(b.text) + "</p>"; break;
        case Block::Kind::Spacer: h += "<p class=\"spacer\"" + brk + ">&nbsp;</p>"; break;
        case Block::Kind::PageBreak: break;
        case Block::Kind::Table: {
            int total = 0;
            for (int w : b.widths)
                total += w;
            h += std::string("<table width=\"100%\" border=\"0.5\" cellspacing=\"0\" cellpadding=\"3\" style=\"border-collapse:collapse;"
                             "border-style:solid;border-color:#909090;margin:2pt 0 8pt 0;") +
                 (brk.empty() ? "" : "page-break-before:always;") + "\">";
            for (std::size_t r = 0; r < b.rows.size(); ++r) {
                const int style = r == 0 ? -1 : (r - 1 < b.rowStyle.size() ? b.rowStyle[r - 1] : 0);
                h += style == -1 ? "<tr bgcolor=\"#d9dde6\">" : style == 1 ? "<tr bgcolor=\"#f1f2f5\">" : "<tr>";
                for (std::size_t c = 0; c < b.rows[r].size(); ++c) {
                    std::string width;
                    if (r == 0 && c < b.widths.size() && total > 0)
                        width = " width=\"" + std::to_string(b.widths[c] * 100 / total) + "%\"";
                    const char* tag = r == 0 ? "th" : "td";
                    const std::string text = htmlLines(b.rows[r][c]);
                    std::string cell = text;
                    if (style == -1 || style == 1)
                        cell = "<b>" + text + "</b>";
                    else if (style == 2)
                        cell = "<i><span style=\"font-size:8.5pt\">" + text + "</span></i>";
                    h += std::string("<") + tag + width + (style == 2 ? " style=\"border-top:none\"" : "") + ">" + cell + "</" + tag + ">";
                }
                h += "</tr>";
            }
            h += "</table>";
            break;
        }
        }
    }
    if (!part.index.empty()) {
        h += "<p class=\"caption\" style=\"page-break-before:always\">INDICE</p>"
             "<table width=\"100%\" border=\"0\" cellspacing=\"0\" cellpadding=\"1\">";
        for (const IndexEntry& e : part.index) {
            std::string page = "...";
            if (pages)
                if (auto it = pages->find(e.anchor); it != pages->end())
                    page = std::to_string(it->second);
            const std::string indent = std::to_string(e.level * 14);
            const bool bold = e.level == 0;
            h += "<tr><td style=\"padding-left:" + indent + "pt\">" + (bold ? "<b>" : "") + escapeXml(e.text) + (bold ? "</b>" : "") +
                 "</td><td width=\"10%\" align=\"right\">pag. " + page + "</td></tr>";
        }
        h += "</table>";
    }
    return h + "</body></html>";
}

// ------------------------------------------------------------------ Word (.docx)

namespace {

constexpr int kTextWidth = 9638;   // A4 con margini di 2 cm, in ventesimi di punto

std::string run(std::string_view text, std::string_view props = {})
{
    std::string out;
    bool first = true;
    std::size_t start = 0;
    for (std::size_t i = 0; i <= text.size(); ++i) {
        if (i < text.size() && text[i] != '\n')
            continue;
        const std::string_view l = text.substr(start, i - start);
        start = i + 1;
        if (!first)
            out += "<w:r><w:br/></w:r>";
        first = false;
        out += "<w:r>";
        if (!props.empty())
            out += "<w:rPr>" + std::string(props) + "</w:rPr>";
        out += "<w:t xml:space=\"preserve\">" + escapeXml(l) + "</w:t></w:r>";
    }
    return out;
}

std::string paragraph(std::string_view style, std::string_view text, bool pageBreak, bool keepNext = false,
                      const std::string& bookmark = {}, int bookmarkId = 0)
{
    std::string p = "<w:p><w:pPr>";
    if (!style.empty())
        p += "<w:pStyle w:val=\"" + std::string(style) + "\"/>";
    if (keepNext)
        p += "<w:keepNext/>";
    if (pageBreak)
        p += "<w:pageBreakBefore/>";
    p += "</w:pPr>";
    if (!bookmark.empty())
        p += "<w:bookmarkStart w:id=\"" + std::to_string(bookmarkId) + "\" w:name=\"" + bookmark + "\"/>";
    p += run(text);
    if (!bookmark.empty())
        p += "<w:bookmarkEnd w:id=\"" + std::to_string(bookmarkId) + "\"/>";
    return p + "</w:p>";
}

std::string table(const Block& b)
{
    int total = 0;
    for (int w : b.widths)
        total += w;
    const std::size_t cols = b.rows.empty() ? 0 : b.rows[0].size();
    std::vector<int> widths;
    for (std::size_t c = 0; c < cols; ++c)
        widths.push_back(total > 0 && c < b.widths.size() ? b.widths[c] * kTextWidth / total : kTextWidth / static_cast<int>(cols));
    std::string t = "<w:tbl><w:tblPr><w:tblStyle w:val=\"Tabella\"/><w:tblW w:w=\"" + std::to_string(kTextWidth) +
                    "\" w:type=\"dxa\"/><w:tblLayout w:type=\"fixed\"/></w:tblPr><w:tblGrid>";
    for (int w : widths)
        t += "<w:gridCol w:w=\"" + std::to_string(w) + "\"/>";
    t += "</w:tblGrid>";
    for (std::size_t r = 0; r < b.rows.size(); ++r) {
        const int style = r == 0 ? -1 : (r - 1 < b.rowStyle.size() ? b.rowStyle[r - 1] : 0);
        t += "<w:tr><w:trPr><w:cantSplit/>" + std::string(r == 0 ? "<w:tblHeader/>" : "") + "</w:trPr>";
        // La descrizione resta attaccata alla riga sopra.
        const bool nextIsDescription = r + 1 < b.rows.size() && r < b.rowStyle.size() && b.rowStyle[r] == 2;
        for (std::size_t c = 0; c < cols; ++c) {
            t += "<w:tc><w:tcPr><w:tcW w:w=\"" + std::to_string(widths[c]) + "\" w:type=\"dxa\"/>";
            if (style == -1)
                t += "<w:shd w:val=\"clear\" w:color=\"auto\" w:fill=\"D9DDE6\"/>";
            else if (style == 1)
                t += "<w:shd w:val=\"clear\" w:color=\"auto\" w:fill=\"F1F2F5\"/>";
            if (style == 2)
                t += "<w:tcBorders><w:top w:val=\"nil\"/></w:tcBorders>";
            else if (nextIsDescription)
                t += "<w:tcBorders><w:bottom w:val=\"nil\"/></w:tcBorders>";
            const std::string props = style == -1 || style == 1 ? "<w:b/>" : style == 2 ? "<w:i/><w:sz w:val=\"16\"/><w:szCs w:val=\"16\"/>" : "";
            t += "</w:tcPr><w:p><w:pPr><w:pStyle w:val=\"Cella\"/>" + std::string(nextIsDescription || style == 1 ? "<w:keepNext/>" : "") +
                 "</w:pPr>" + run(c < b.rows[r].size() ? b.rows[r][c] : std::string(), props) + "</w:p></w:tc>";
        }
        t += "</w:tr>";
    }
    return t + "</w:tbl><w:p><w:pPr><w:pStyle w:val=\"Spazio\"/></w:pPr></w:p>";
}

const char* kStyles =
    "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>"
    "<w:styles xmlns:w=\"http://schemas.openxmlformats.org/wordprocessingml/2006/main\">"
    "<w:docDefaults><w:rPrDefault><w:rPr><w:rFonts w:ascii=\"Calibri\" w:hAnsi=\"Calibri\" w:cs=\"Calibri\" w:eastAsia=\"Calibri\"/>"
    "<w:sz w:val=\"19\"/><w:szCs w:val=\"19\"/><w:lang w:val=\"it-IT\"/></w:rPr></w:rPrDefault>"
    "<w:pPrDefault><w:pPr><w:spacing w:after=\"40\" w:line=\"252\" w:lineRule=\"auto\"/></w:pPr></w:pPrDefault></w:docDefaults>"
    "<w:style w:type=\"paragraph\" w:default=\"1\" w:styleId=\"Normal\"><w:name w:val=\"Normal\"/><w:qFormat/>"
    "<w:pPr><w:jc w:val=\"both\"/></w:pPr></w:style>"
    "<w:style w:type=\"paragraph\" w:styleId=\"Title\"><w:name w:val=\"Title\"/><w:basedOn w:val=\"Normal\"/><w:next w:val=\"Normal\"/><w:qFormat/>"
    "<w:pPr><w:jc w:val=\"center\"/><w:spacing w:after=\"280\"/></w:pPr><w:rPr><w:b/><w:sz w:val=\"34\"/><w:szCs w:val=\"34\"/></w:rPr></w:style>"
    "<w:style w:type=\"paragraph\" w:styleId=\"Heading1\"><w:name w:val=\"heading 1\"/><w:basedOn w:val=\"Normal\"/><w:next w:val=\"Normal\"/><w:qFormat/>"
    "<w:pPr><w:keepNext/><w:pBdr><w:top w:val=\"single\" w:sz=\"4\" w:space=\"3\" w:color=\"8090B0\"/>"
    "<w:left w:val=\"single\" w:sz=\"4\" w:space=\"4\" w:color=\"8090B0\"/><w:bottom w:val=\"single\" w:sz=\"4\" w:space=\"3\" w:color=\"8090B0\"/>"
    "<w:right w:val=\"single\" w:sz=\"4\" w:space=\"4\" w:color=\"8090B0\"/></w:pBdr><w:shd w:val=\"clear\" w:color=\"auto\" w:fill=\"E8ECF4\"/>"
    "<w:jc w:val=\"left\"/><w:spacing w:before=\"60\" w:after=\"100\"/><w:outlineLvl w:val=\"0\"/></w:pPr>"
    "<w:rPr><w:b/><w:color w:val=\"1F3A73\"/><w:sz w:val=\"28\"/><w:szCs w:val=\"28\"/></w:rPr></w:style>"
    "<w:style w:type=\"paragraph\" w:customStyle=\"1\" w:styleId=\"Etichetta\"><w:name w:val=\"Etichetta\"/><w:basedOn w:val=\"Normal\"/>"
    "<w:pPr><w:keepNext/><w:jc w:val=\"right\"/><w:spacing w:before=\"120\" w:after=\"20\"/></w:pPr><w:rPr><w:b/></w:rPr></w:style>"
    "<w:style w:type=\"paragraph\" w:customStyle=\"1\" w:styleId=\"Sezione\"><w:name w:val=\"Titolo di sezione\"/><w:basedOn w:val=\"Normal\"/>"
    "<w:pPr><w:keepNext/><w:jc w:val=\"left\"/><w:spacing w:before=\"180\" w:after=\"60\"/></w:pPr><w:rPr><w:b/><w:color w:val=\"7A1414\"/></w:rPr></w:style>"
    "<w:style w:type=\"paragraph\" w:customStyle=\"1\" w:styleId=\"Voce\"><w:name w:val=\"Voce\"/><w:basedOn w:val=\"Normal\"/>"
    "<w:pPr><w:keepNext/><w:jc w:val=\"left\"/><w:spacing w:before=\"100\" w:after=\"20\"/></w:pPr><w:rPr><w:b/></w:rPr></w:style>"
    "<w:style w:type=\"paragraph\" w:customStyle=\"1\" w:styleId=\"Dettaglio\"><w:name w:val=\"Dettaglio\"/><w:basedOn w:val=\"Normal\"/>"
    "<w:pPr><w:ind w:left=\"284\"/><w:jc w:val=\"left\"/><w:spacing w:after=\"20\"/></w:pPr><w:rPr><w:sz w:val=\"18\"/><w:szCs w:val=\"18\"/></w:rPr></w:style>"
    "<w:style w:type=\"paragraph\" w:customStyle=\"1\" w:styleId=\"Elenco\"><w:name w:val=\"Elenco puntato\"/><w:basedOn w:val=\"Normal\"/>"
    "<w:pPr><w:ind w:left=\"284\"/><w:jc w:val=\"left\"/><w:spacing w:after=\"20\"/></w:pPr></w:style>"
    "<w:style w:type=\"paragraph\" w:customStyle=\"1\" w:styleId=\"Copertina0\"><w:name w:val=\"Copertina\"/><w:basedOn w:val=\"Normal\"/>"
    "<w:pPr><w:jc w:val=\"center\"/><w:spacing w:after=\"60\"/></w:pPr><w:rPr><w:sz w:val=\"22\"/><w:szCs w:val=\"22\"/></w:rPr></w:style>"
    "<w:style w:type=\"paragraph\" w:customStyle=\"1\" w:styleId=\"Copertina1\"><w:name w:val=\"Copertina grande\"/><w:basedOn w:val=\"Normal\"/>"
    "<w:pPr><w:jc w:val=\"center\"/><w:spacing w:before=\"120\" w:after=\"120\"/></w:pPr><w:rPr><w:b/><w:sz w:val=\"32\"/><w:szCs w:val=\"32\"/></w:rPr></w:style>"
    "<w:style w:type=\"paragraph\" w:customStyle=\"1\" w:styleId=\"Copertina2\"><w:name w:val=\"Copertina titolo\"/><w:basedOn w:val=\"Normal\"/>"
    "<w:pPr><w:jc w:val=\"center\"/><w:spacing w:before=\"160\" w:after=\"160\"/></w:pPr><w:rPr><w:b/><w:color w:val=\"1F3A73\"/><w:sz w:val=\"44\"/><w:szCs w:val=\"44\"/></w:rPr></w:style>"
    "<w:style w:type=\"paragraph\" w:customStyle=\"1\" w:styleId=\"Copertina3\"><w:name w:val=\"Copertina dati\"/><w:basedOn w:val=\"Normal\"/>"
    "<w:pPr><w:jc w:val=\"left\"/><w:spacing w:after=\"80\"/></w:pPr><w:rPr><w:sz w:val=\"22\"/><w:szCs w:val=\"22\"/></w:rPr></w:style>"
    "<w:style w:type=\"paragraph\" w:customStyle=\"1\" w:styleId=\"Copertina4\"><w:name w:val=\"Copertina firma\"/><w:basedOn w:val=\"Normal\"/>"
    "<w:pPr><w:ind w:left=\"5103\"/><w:jc w:val=\"center\"/><w:spacing w:after=\"40\"/></w:pPr><w:rPr><w:sz w:val=\"22\"/><w:szCs w:val=\"22\"/></w:rPr></w:style>"
    "<w:style w:type=\"paragraph\" w:customStyle=\"1\" w:styleId=\"Vuoto\"><w:name w:val=\"Spazio\"/><w:basedOn w:val=\"Normal\"/>"
    "<w:pPr><w:spacing w:after=\"0\"/></w:pPr><w:rPr><w:sz w:val=\"24\"/></w:rPr></w:style>"
    "<w:style w:type=\"paragraph\" w:customStyle=\"1\" w:styleId=\"Indice0\"><w:name w:val=\"Indice 0\"/><w:basedOn w:val=\"Normal\"/>"
    "<w:pPr><w:tabs><w:tab w:val=\"right\" w:leader=\"dot\" w:pos=\"9638\"/></w:tabs><w:jc w:val=\"left\"/><w:spacing w:before=\"80\" w:after=\"20\"/></w:pPr><w:rPr><w:b/></w:rPr></w:style>"
    "<w:style w:type=\"paragraph\" w:customStyle=\"1\" w:styleId=\"Indice1\"><w:name w:val=\"Indice 1\"/><w:basedOn w:val=\"Normal\"/>"
    "<w:pPr><w:tabs><w:tab w:val=\"right\" w:leader=\"dot\" w:pos=\"9638\"/></w:tabs><w:ind w:left=\"284\"/><w:jc w:val=\"left\"/><w:spacing w:after=\"20\"/></w:pPr></w:style>"
    "<w:style w:type=\"paragraph\" w:customStyle=\"1\" w:styleId=\"Indice2\"><w:name w:val=\"Indice 2\"/><w:basedOn w:val=\"Normal\"/>"
    "<w:pPr><w:tabs><w:tab w:val=\"right\" w:leader=\"dot\" w:pos=\"9638\"/></w:tabs><w:ind w:left=\"567\"/><w:jc w:val=\"left\"/><w:spacing w:after=\"0\"/></w:pPr>"
    "<w:rPr><w:sz w:val=\"18\"/><w:szCs w:val=\"18\"/></w:rPr></w:style>"
    "<w:style w:type=\"paragraph\" w:customStyle=\"1\" w:styleId=\"Cella\"><w:name w:val=\"Testo della tabella\"/><w:basedOn w:val=\"Normal\"/>"
    "<w:pPr><w:jc w:val=\"left\"/><w:spacing w:after=\"0\" w:line=\"240\" w:lineRule=\"auto\"/></w:pPr><w:rPr><w:sz w:val=\"17\"/><w:szCs w:val=\"17\"/></w:rPr></w:style>"
    "<w:style w:type=\"paragraph\" w:customStyle=\"1\" w:styleId=\"Spazio\"><w:name w:val=\"Spazio dopo la tabella\"/><w:basedOn w:val=\"Normal\"/>"
    "<w:pPr><w:spacing w:after=\"0\" w:line=\"120\" w:lineRule=\"exact\"/></w:pPr></w:style>"
    "<w:style w:type=\"paragraph\" w:styleId=\"Footer\"><w:name w:val=\"footer\"/><w:basedOn w:val=\"Normal\"/>"
    "<w:pPr><w:pBdr><w:top w:val=\"single\" w:sz=\"4\" w:space=\"2\" w:color=\"808080\"/></w:pBdr>"
    "<w:tabs><w:tab w:val=\"right\" w:pos=\"9638\"/></w:tabs><w:jc w:val=\"left\"/></w:pPr><w:rPr><w:i/><w:sz w:val=\"16\"/><w:szCs w:val=\"16\"/></w:rPr></w:style>"
    "<w:style w:type=\"table\" w:default=\"1\" w:styleId=\"TableNormal\"><w:name w:val=\"Normal Table\"/>"
    "<w:tblPr><w:tblInd w:w=\"0\" w:type=\"dxa\"/><w:tblCellMar><w:top w:w=\"0\" w:type=\"dxa\"/><w:left w:w=\"108\" w:type=\"dxa\"/>"
    "<w:bottom w:w=\"0\" w:type=\"dxa\"/><w:right w:w=\"108\" w:type=\"dxa\"/></w:tblCellMar></w:tblPr></w:style>"
    "<w:style w:type=\"table\" w:customStyle=\"1\" w:styleId=\"Tabella\"><w:name w:val=\"Tabella del piano\"/><w:basedOn w:val=\"TableNormal\"/>"
    "<w:tblPr><w:tblBorders><w:top w:val=\"single\" w:sz=\"4\" w:space=\"0\" w:color=\"909090\"/><w:left w:val=\"single\" w:sz=\"4\" w:space=\"0\" w:color=\"909090\"/>"
    "<w:bottom w:val=\"single\" w:sz=\"4\" w:space=\"0\" w:color=\"909090\"/><w:right w:val=\"single\" w:sz=\"4\" w:space=\"0\" w:color=\"909090\"/>"
    "<w:insideH w:val=\"single\" w:sz=\"4\" w:space=\"0\" w:color=\"909090\"/><w:insideV w:val=\"single\" w:sz=\"4\" w:space=\"0\" w:color=\"909090\"/></w:tblBorders>"
    "<w:tblCellMar><w:top w:w=\"30\" w:type=\"dxa\"/><w:left w:w=\"70\" w:type=\"dxa\"/><w:bottom w:w=\"30\" w:type=\"dxa\"/><w:right w:w=\"70\" w:type=\"dxa\"/></w:tblCellMar>"
    "</w:tblPr></w:style>"
    "</w:styles>";

std::string field(const std::string& instruction, const std::string& cached)
{
    return "<w:r><w:fldChar w:fldCharType=\"begin\"/></w:r><w:r><w:instrText xml:space=\"preserve\"> " + instruction +
           " </w:instrText></w:r><w:r><w:fldChar w:fldCharType=\"separate\"/></w:r><w:r><w:t>" + cached +
           "</w:t></w:r><w:r><w:fldChar w:fldCharType=\"end\"/></w:r>";
}

} // namespace

std::vector<std::pair<std::string, std::string>> documentDocx(const std::vector<Part>& parts, const std::string& title,
                                                              const std::string& author)
{
    const char* ns = "xmlns:w=\"http://schemas.openxmlformats.org/wordprocessingml/2006/main\" "
                     "xmlns:r=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships\"";
    const auto sectPr = [](std::size_t i) {
        // Copertina senza piè di pagina (titlePg) e numerazione da 0: la prima pagina dopo la copertina è la 1.
        return "<w:sectPr><w:footerReference w:type=\"default\" r:id=\"rIdF" + std::to_string(i + 1) +
               "\"/><w:type w:val=\"nextPage\"/><w:pgSz w:w=\"11906\" w:h=\"16838\"/>"
               "<w:pgMar w:top=\"1134\" w:right=\"1134\" w:bottom=\"1134\" w:left=\"1134\" w:header=\"567\" w:footer=\"567\" w:gutter=\"0\"/>"
               "<w:pgNumType w:start=\"0\"/><w:titlePg/></w:sectPr>";
    };
    std::string body;
    int bookmarkId = 0;
    for (std::size_t pi = 0; pi < parts.size(); ++pi) {
        const Part& part = parts[pi];
        bool breakNext = false;
        for (const Block& b : part.blocks) {
            if (b.kind == Block::Kind::PageBreak) {
                breakNext = true;
                continue;
            }
            const bool brk = breakNext;
            breakNext = false;
            const int id = b.anchor.empty() ? 0 : ++bookmarkId;
            switch (b.kind) {
            case Block::Kind::Title: body += paragraph("Title", b.text, brk, false, b.anchor, id); break;
            case Block::Kind::Cover:
                body += paragraph("Copertina" + std::to_string(std::clamp(b.size, 0, 4)), b.text, brk, false, b.anchor, id);
                break;
            case Block::Kind::Heading1: body += paragraph("Heading1", b.text, brk, true, b.anchor, id); break;
            case Block::Kind::Label: body += paragraph("Etichetta", b.text, brk, true, b.anchor, id); break;
            case Block::Kind::Caption: body += paragraph("Sezione", b.text, brk, true, b.anchor, id); break;
            case Block::Kind::Item: body += paragraph("Voce", b.text, brk, b.keepWithNext, b.anchor, id); break;
            case Block::Kind::Detail: body += paragraph("Dettaglio", b.text, brk, b.keepWithNext, b.anchor, id); break;
            case Block::Kind::Paragraph: body += paragraph("", b.text, brk, b.keepWithNext, b.anchor, id); break;
            case Block::Kind::Bullet: body += paragraph("Elenco", "\xC2\xB0 " + b.text, brk, false, b.anchor, id); break;   // °
            case Block::Kind::Spacer: body += paragraph("Vuoto", "", brk); break;
            case Block::Kind::PageBreak: break;
            case Block::Kind::Table:
                if (brk)
                    body += "<w:p><w:pPr><w:pageBreakBefore/></w:pPr></w:p>";
                body += table(b);
                break;
            }
        }
        if (!part.index.empty()) {
            body += paragraph("Sezione", "INDICE", true);
            for (const IndexEntry& e : part.index)
                body += "<w:p><w:pPr><w:pStyle w:val=\"Indice" + std::to_string(std::clamp(e.level, 0, 2)) + "\"/></w:pPr>" +
                        run(e.text) + "<w:r><w:tab/></w:r>" + run("pag. ") + field("PAGEREF " + e.anchor + " \\h", "-") + "</w:p>";
        }
        if (pi + 1 < parts.size())
            body += "<w:p><w:pPr>" + sectPr(pi) + "</w:pPr></w:p>";
        else
            body += sectPr(pi);
    }
    std::vector<std::pair<std::string, std::string>> files;
    std::string types = "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>"
                        "<Types xmlns=\"http://schemas.openxmlformats.org/package/2006/content-types\">"
                        "<Default Extension=\"rels\" ContentType=\"application/vnd.openxmlformats-package.relationships+xml\"/>"
                        "<Default Extension=\"xml\" ContentType=\"application/xml\"/>"
                        "<Override PartName=\"/word/document.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.wordprocessingml.document.main+xml\"/>"
                        "<Override PartName=\"/word/styles.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.wordprocessingml.styles+xml\"/>"
                        "<Override PartName=\"/word/settings.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.wordprocessingml.settings+xml\"/>"
                        "<Override PartName=\"/docProps/core.xml\" ContentType=\"application/vnd.openxmlformats-package.core-properties+xml\"/>";
    std::string rels = "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>"
                       "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">"
                       "<Relationship Id=\"rId1\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/styles\" Target=\"styles.xml\"/>"
                       "<Relationship Id=\"rId2\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/settings\" Target=\"settings.xml\"/>";
    for (std::size_t i = 0; i < parts.size(); ++i) {
        const std::string name = "footer" + std::to_string(i + 1) + ".xml";
        types += "<Override PartName=\"/word/" + name + "\" ContentType=\"application/vnd.openxmlformats-officedocument.wordprocessingml.footer+xml\"/>";
        rels += "<Relationship Id=\"rIdF" + std::to_string(i + 1) +
                "\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/footer\" Target=\"" + name + "\"/>";
        files.push_back({"word/" + name, std::string("<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?><w:ftr ") + ns +
                                             "><w:p><w:pPr><w:pStyle w:val=\"Footer\"/></w:pPr>" + run(parts[i].name) +
                                             "<w:r><w:tab/></w:r>" + run("Pag. ") + field("PAGE", "1") + "</w:p></w:ftr>"});
    }
    types += "</Types>";
    rels += "</Relationships>";
    files.push_back({"[Content_Types].xml", types});
    files.push_back({"_rels/.rels",
                     "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>"
                     "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">"
                     "<Relationship Id=\"rId1\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/officeDocument\" Target=\"word/document.xml\"/>"
                     "<Relationship Id=\"rId2\" Type=\"http://schemas.openxmlformats.org/package/2006/relationships/metadata/core-properties\" Target=\"docProps/core.xml\"/>"
                     "</Relationships>"});
    files.push_back({"docProps/core.xml",
                     "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>"
                     "<cp:coreProperties xmlns:cp=\"http://schemas.openxmlformats.org/package/2006/metadata/core-properties\" "
                     "xmlns:dc=\"http://purl.org/dc/elements/1.1/\"><dc:title>" +
                         escapeXml(title) + "</dc:title><dc:creator>" + escapeXml(author) +
                         "</dc:creator><dc:language>it-IT</dc:language></cp:coreProperties>"});
    files.push_back({"word/_rels/document.xml.rels", rels});
    // I numeri di pagina dell'indice (campi PAGEREF) si aggiornano all'apertura.
    files.push_back({"word/settings.xml", "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>"
                                          "<w:settings xmlns:w=\"http://schemas.openxmlformats.org/wordprocessingml/2006/main\">"
                                          "<w:updateFields w:val=\"true\"/><w:defaultTabStop w:val=\"709\"/></w:settings>"});
    files.push_back({"word/document.xml", std::string("<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?><w:document ") + ns +
                                              "><w:body>" + body + "</w:body></w:document>"});
    files.push_back({"word/styles.xml", kStyles});
    return files;
}

// ------------------------------------------------------------------ CSV

std::string programCsv(const Plan& plan)
{
    const auto cell = [](std::string s) {
        std::replace(s.begin(), s.end(), '\n', ' ');
        std::replace(s.begin(), s.end(), '\r', ' ');
        return csvCell(std::move(s));
    };
    std::string out = "\xEF\xBB\xBF" "Codice;Unità tecnologica;Elemento manutenibile;Tipo;Attività;Descrizione;Tipologia;Frequenza;"
                      "Esecutore;Ditte;Elementi dell'opera\r\n";
    for (const CodedUnit& u : codes(plan))
        for (const CodedCard& cc : u.cards) {
            std::string where;
            for (const Element& e : plan.elements)
                if (e.card == cc.card->id)
                    where += (where.empty() ? "" : ", ") + e.id;
            for (int pass = 0; pass < 2; ++pass) {
                const auto& list = pass == 0 ? cc.card->controls : cc.card->interventions;
                for (std::size_t i = 0; i < list.size(); ++i) {
                    const Activity& a = list[i];
                    out += cell(cc.code + (pass == 0 ? ".C" : ".I") + two(static_cast<int>(i + 1))) + ";" + cell(u.unit.name) + ";" +
                           cell(cc.card->name) + ";" + (pass == 0 ? "controllo" : "intervento") + ";" + cell(a.title()) + ";" +
                           cell(a.name.empty() ? std::string() : a.description) + ";" + cell(a.type) + ";" +
                           frequencyText(a.frequency) + ";" + whoName(a.who) + ";" + cell(a.trades) + ";" + cell(where) + "\r\n";
                }
            }
        }
    return out;
}

} // namespace cartesio::maintenance
