#include "core/BlockCount.h"

#include "core/QuickSelect.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <map>
#include <set>
#include <unordered_set>

namespace cartesio {

namespace {

constexpr int kMaxDepth = 32;   // blocchi annidati: oltre è un disegno rovinato (o un ciclo)

std::string upper(std::string s)
{
    for (char& c : s)
        if (c >= 'a' && c <= 'z')
            c = static_cast<char>(c - 'a' + 'A');
    return s;
}

std::string trimmed(const std::string& s)
{
    const auto first = s.find_first_not_of(" \t");
    if (first == std::string::npos)
        return {};
    return s.substr(first, s.find_last_not_of(" \t") - first + 1);
}

std::string layerName(const Document& doc, int layer)
{
    const auto& layers = doc.layers();
    return layer >= 0 && layer < static_cast<int>(layers.size()) ? layers[static_cast<std::size_t>(layer)].name
                                                                   : std::string("0");
}

bool nameMatches(const std::string& filter, const std::string& name)
{
    if (trimmed(filter).empty())
        return true;
    std::size_t start = 0;
    while (start <= filter.size()) {
        std::size_t comma = filter.find(',', start);
        if (comma == std::string::npos)
            comma = filter.size();
        const std::string pattern = trimmed(filter.substr(start, comma - start));
        if (!pattern.empty() && wildcardMatches(pattern, name))
            return true;
        start = comma + 1;
    }
    return false;
}

// Blocchi da contare: niente anonimi (tabelle, quote, tratteggi: "*...") né riferimenti esterni.
bool countable(const InsertEntity& in)
{
    const std::string name = in.effectiveName();
    return !name.empty() && name[0] != '*' && !(in.block && in.block->isXref());
}

// Conteggi per chiave (nome in maiuscolo e layer): la riga tiene il nome come scritto la prima volta.
using Tally = std::map<std::pair<std::string, std::string>, BlockCountRow>;

void add(Tally& tally, const std::string& name, const std::string& layer, long long n)
{
    auto& row = tally[{upper(name), upper(layer)}];
    if (row.name.empty()) {
        row.name = name;
        row.layer = layer;
    }
    row.count += n;
}

class Counter {
public:
    Counter(const Document& doc, const BlockCountOptions& options) : doc_(doc), options_(options) {}

    // Un inserimento (con quelli annidati, se richiesto). `layer`: il suo layer effettivo.
    void insert(Tally& tally, const InsertEntity& in, const std::string& layer, long long times, int depth)
    {
        if (countable(in) && nameMatches(options_.filter, in.effectiveName()))
            add(tally, in.effectiveName(), options_.byLayer ? layer : std::string(), times);
        if (!options_.nested || !in.block || in.block->isXref() || depth >= kMaxDepth)
            return;
        // Contenuto del blocco calcolato una volta per blocco e layer ereditato (i figli sul layer 0 prendono quello
        // dell'inserimento): i blocchi ripetuti migliaia di volte non si riesplorano.
        const auto key = std::make_pair(in.block.get(), options_.byLayer ? layer : std::string());
        auto it = memo_.find(key);
        if (it == memo_.end()) {
            if (!visiting_.insert(key).second)
                return;   // ciclo: un blocco che contiene se stesso
            Tally inside;
            for (const auto& child : in.block->entities)
                if (child->type() == EntityType::Insert) {
                    const int cl = child->layer() < 0 ? 0 : child->layer();
                    insert(inside, static_cast<const InsertEntity&>(*child), cl == 0 ? layer : layerName(doc_, cl), 1,
                           depth + 1);
                }
            visiting_.erase(key);
            it = memo_.emplace(key, std::move(inside)).first;
        }
        for (const auto& [k, row] : it->second)
            add(tally, row.name, row.layer, row.count * times);
    }

private:
    const Document& doc_;
    const BlockCountOptions& options_;
    std::map<std::pair<const BlockDef*, std::string>, Tally> memo_;
    std::set<std::pair<const BlockDef*, std::string>> visiting_;
};

// Inserimenti del disegno dentro il campo del conteggio (spazio, finestra, selezione).
template <typename Fn>
void forEachInScope(const Document& doc, const BlockCountOptions& options, Fn&& fn)
{
    const std::unordered_set<EntityId> only(options.only.begin(), options.only.end());
    for (const auto& e : doc.entities()) {
        if (e->type() != EntityType::Insert)
            continue;
        if (options.space >= 0 && e->space() != options.space)
            continue;
        if (!only.empty() && !only.count(e->id()))
            continue;
        const auto& in = static_cast<const InsertEntity&>(*e);
        if (const auto& w = options.window;
            w && (in.position.x < w->min.x || in.position.x > w->max.x || in.position.y < w->min.y || in.position.y > w->max.y))
            continue;
        fn(in);
    }
}

std::string number(double v)
{
    char buffer[64];
    const auto [end, ec] = std::to_chars(buffer, buffer + sizeof buffer, v);
    return ec == std::errc() ? std::string(buffer, end) : std::string("0");
}

bool parseNumber(const std::string& s, double& v)
{
    const auto [end, ec] = std::from_chars(s.data(), s.data() + s.size(), v);
    return ec == std::errc() && end == s.data() + s.size();
}

// Larghezza stimata di un testo (caratteri UTF-8) per le colonne della tabella.
double textWidth(const std::string& s, double height)
{
    std::size_t chars = 0;
    for (unsigned char c : s)
        if ((c & 0xC0) != 0x80)
            ++chars;
    return static_cast<double>(chars) * height * 0.8;
}

// Misure uguali a meno degli arrotondamenti del file (riaprendo il disegno la tabella non risulta cambiata).
bool sameSizes(const std::vector<double>& a, const std::vector<double>& b)
{
    if (a.size() != b.size())
        return false;
    for (std::size_t i = 0; i < a.size(); ++i)
        if (std::abs(a[i] - b[i]) > 1e-6 * std::max(1.0, std::abs(a[i])))
            return false;
    return true;
}

} // namespace

std::vector<BlockCountRow> countBlocks(const Document& doc, const BlockCountOptions& options)
{
    Tally tally;
    Counter counter(doc, options);
    forEachInScope(doc, options, [&](const InsertEntity& in) {
        counter.insert(tally, in, layerName(doc, in.layer() < 0 ? 0 : in.layer()), 1, 0);
    });
    std::vector<BlockCountRow> rows;
    rows.reserve(tally.size());
    for (auto& [key, row] : tally) {
        // Il nome come nella definizione del blocco (un inserimento può averlo scritto con altre maiuscole).
        if (!doc.findBlock(row.name))
            for (const auto& b : doc.blocks())
                if (upper(b->name) == key.first) {
                    row.name = b->name;
                    break;
                }
        rows.push_back(std::move(row));
    }
    return rows;
}

long long totalCount(const std::vector<BlockCountRow>& rows)
{
    long long total = 0;
    for (const auto& r : rows)
        total += r.count;
    return total;
}

std::vector<EntityId> blockReferences(const Document& doc, const BlockCountOptions& options, const std::string& name)
{
    std::vector<EntityId> ids;
    const std::string wanted = upper(trimmed(name));
    forEachInScope(doc, options, [&](const InsertEntity& in) {
        if (upper(in.effectiveName()) == wanted)
            ids.push_back(in.id());
    });
    return ids;
}

std::string blockCountLink(const BlockCountOptions& options)
{
    std::string link = "v=1;s=" + std::to_string(options.space) + ";l=" + (options.byLayer ? "1" : "0")
                       + ";n=" + (options.nested ? "1" : "0");
    if (options.window)
        link += ";w=" + number(options.window->min.x) + "," + number(options.window->min.y) + ","
                + number(options.window->max.x) + "," + number(options.window->max.y);
    if (!options.filter.empty())
        link += ";f=" + options.filter;   // per ultimo: il filtro può contenere qualsiasi carattere
    return link;
}

bool parseBlockCountLink(const std::string& link, BlockCountOptions& options)
{
    BlockCountOptions o;
    bool version = false;
    std::size_t start = 0;
    while (start < link.size()) {
        if (link.compare(start, 2, "f=") == 0) {
            o.filter = link.substr(start + 2);
            break;
        }
        std::size_t end = link.find(';', start);
        if (end == std::string::npos)
            end = link.size();
        const std::string part = link.substr(start, end - start);
        start = end + 1;
        if (part.size() < 2 || part[1] != '=')
            return false;
        const std::string value = part.substr(2);
        double v = 0.0;
        switch (part[0]) {
        case 'v':
            version = value == "1";
            break;
        case 's':
            if (!parseNumber(value, v))
                return false;
            o.space = static_cast<int>(v);
            break;
        case 'l': o.byLayer = value == "1"; break;
        case 'n': o.nested = value == "1"; break;
        case 'w': {
            double c[4];
            std::size_t p = 0;
            for (int i = 0; i < 4; ++i) {
                std::size_t q = value.find(',', p);
                if (q == std::string::npos)
                    q = value.size();
                if (!parseNumber(value.substr(p, q - p), c[i]))
                    return false;
                p = q + 1;
            }
            BBox box;
            box.expand({c[0], c[1]});
            box.expand({c[2], c[3]});
            o.window = box;
            break;
        }
        default: break;   // voci di versioni future: ignorate
        }
    }
    if (!version)
        return false;
    options = std::move(o);
    return true;
}

void fillBlockCountTable(TableEntity& table, const std::vector<BlockCountRow>& rows, bool byLayer)
{
    const int columns = byLayer ? 3 : 2;
    std::vector<std::vector<std::string>> grid;
    grid.push_back(byLayer ? std::vector<std::string>{"Blocco", "Layer", "Quantità"}
                           : std::vector<std::string>{"Blocco", "Quantità"});
    for (const auto& r : rows) {
        if (byLayer)
            grid.push_back({r.name, r.layer, std::to_string(r.count)});
        else
            grid.push_back({r.name, std::to_string(r.count)});
    }
    if (byLayer)
        grid.push_back({"Totale", "", std::to_string(totalCount(rows))});
    else
        grid.push_back({"Totale", std::to_string(totalCount(rows))});

    const double h = table.textHeight > 0.0 ? table.textHeight : 2.5;
    std::vector<double> widths(static_cast<std::size_t>(columns), h * 6.0);
    for (const auto& line : grid)
        for (std::size_t c = 0; c < line.size(); ++c)
            widths[c] = std::max(widths[c], textWidth(line[c], h) + h * 2.0);
    if (table.columns == columns && table.columnWidths.size() == widths.size())
        for (std::size_t c = 0; c < widths.size(); ++c)
            widths[c] = std::max(widths[c], table.columnWidths[c]);
    const double rowHeight = !table.rowHeights.empty() && table.rowHeights.front() > 0.0 ? table.rowHeights.front() : h * 2.0;

    table.rows = static_cast<int>(grid.size());
    table.columns = columns;
    table.columnWidths = std::move(widths);
    table.rowHeights.assign(grid.size(), rowHeight);
    table.cells.clear();
    for (const auto& line : grid)
        table.cells.insert(table.cells.end(), line.begin(), line.end());
}

std::unique_ptr<TableEntity> makeBlockCountTable(const Document& doc, const BlockCountOptions& options, Vec2 position,
                                                 double textHeight, bool link)
{
    auto table = std::make_unique<TableEntity>();
    table->position = position;
    table->textHeight = textHeight > 0.0 ? textHeight : 2.5;
    fillBlockCountTable(*table, countBlocks(doc, options), options.byLayer);
    if (link) {
        BlockCountOptions saved = options;
        saved.only.clear();
        table->countLink = blockCountLink(saved);
    }
    return table;
}

int refreshBlockCountTables(Document& doc, bool undoable)
{
    std::vector<std::unique_ptr<Entity>> changed;
    for (const auto& e : doc.entities()) {
        if (e->type() != EntityType::Table)
            continue;
        const auto& table = static_cast<const TableEntity&>(*e);
        BlockCountOptions options;
        if (table.countLink.empty() || !parseBlockCountLink(table.countLink, options))
            continue;
        auto copy = std::make_unique<TableEntity>(table);
        copy->setId(table.id());
        fillBlockCountTable(*copy, countBlocks(doc, options), options.byLayer);
        if (copy->cells != table.cells || copy->rows != table.rows || copy->columns != table.columns
            || !sameSizes(copy->columnWidths, table.columnWidths) || !sameSizes(copy->rowHeights, table.rowHeights))
            changed.push_back(std::move(copy));
    }
    const int count = static_cast<int>(changed.size());
    if (count == 0)
        return 0;
    if (undoable) {
        std::vector<EntityId> ids;
        for (const auto& c : changed)
            ids.push_back(c->id());
        doc.commit(std::move(changed), ids);
    } else {
        for (auto& c : changed)
            doc.replaceWithoutUndo(std::move(c));
    }
    return count;
}

} // namespace cartesio
