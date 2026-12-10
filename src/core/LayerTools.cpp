#include "core/LayerTools.h"

#include "core/QuickSelect.h"

#include <algorithm>
#include <functional>
#include <set>
#include <unordered_map>
#include <unordered_set>

namespace cartesio {

// ------------------------------------------------- Document: scorrimento dei layer e passo con le tabelle

void Document::setLayerWalk(std::vector<int> shown)
{
    layerWalk_.emplace(shown.begin(), shown.end());
    ++layerWalkRevision_;
    ++visibilityRevision_;
}

void Document::clearLayerWalk()
{
    if (!layerWalk_)
        return;
    layerWalk_.reset();
    ++layerWalkRevision_;
    ++visibilityRevision_;
}

void Document::commitWithTables(std::vector<std::unique_ptr<Entity>> changed, const std::vector<EntityId>& removed,
                                std::vector<Layer> layers, int currentLayer, std::vector<std::shared_ptr<BlockDef>> blocks)
{
    checkpoint();   // modifiche alle tabelle non ancora registrate: restano un passo a sé
    Step step;
    step.tablesBefore = std::make_shared<const TableState>(currentTables());
    TableState after = currentTables();
    after.layers = std::move(layers);
    if (after.layers.empty())
        after.layers.push_back(Layer{"0"});
    after.currentLayer = std::clamp(currentLayer, 0, static_cast<int>(after.layers.size()) - 1);
    after.blocks = std::move(blocks);
    step.tablesAfter = std::make_shared<const TableState>(std::move(after));

    // Oggetti tolti e oggetti cambiati (tolti e rimessi con lo stesso id, al loro posto).
    std::vector<EntityId> ids = removed;
    for (const auto& c : changed)
        if (c)
            ids.push_back(c->id());
    std::unordered_map<EntityId, std::size_t> at;
    for (std::size_t i = 0; i < entities_.size(); ++i)
        at.emplace(entities_[i]->id(), i);
    std::unordered_set<EntityId> seen;
    for (EntityId id : ids)
        if (const auto it = at.find(id); it != at.end() && seen.insert(id).second) {
            step.removed.push_back(entities_[it->second]->clone());
            step.removedAt.push_back(it->second);
        }
    for (auto& c : changed)
        if (c && at.count(c->id()))
            step.added.push_back(std::move(c));

    apply(step, true);
    undo_.push_back(std::move(step));
    redo_.clear();
    resetCheckpoint();
}

// ------------------------------------------------------------------- strumenti

namespace {

int layerOf(const Entity& e) { return e.layer() < 0 ? 0 : e.layer(); }

std::string trimmed(const std::string& s)
{
    const auto first = s.find_first_not_of(" \t");
    if (first == std::string::npos)
        return {};
    return s.substr(first, s.find_last_not_of(" \t") - first + 1);
}

std::shared_ptr<BlockDef> blockWith(const BlockDef& b, std::vector<std::unique_ptr<Entity>> entities)
{
    auto copy = std::make_shared<BlockDef>();
    copy->name = b.name;
    copy->base = b.base;
    copy->dynamicName = b.dynamicName;
    copy->xrefPath = b.xrefPath;
    copy->xrefOverlay = b.xrefOverlay;
    copy->xrefLoaded = b.xrefLoaded;
    copy->xrefFound = b.xrefFound;
    copy->entities = std::move(entities);
    return copy;
}

// Piano di un'operazione sui layer: per ogni vecchio layer di un oggetto (nel disegno o in un blocco) il nuovo
// indice, oppure -1 = oggetto da eliminare.
using Where = std::function<int(int oldLayer, bool inBlock)>;

// Copia dell'oggetto con i layer del piano (anche attributi e layer congelati delle finestre); nullptr se non
// cambia. `erase`: l'oggetto va eliminato.
std::unique_ptr<Entity> remapped(const Entity& e, const Where& where, const std::vector<int>& newIndex, bool inBlock,
                                 bool* erase)
{
    *erase = false;
    const int layer = where(layerOf(e), inBlock);
    if (layer < 0) {
        *erase = true;
        return nullptr;
    }
    std::unique_ptr<Entity> copy;
    const auto edit = [&]() -> Entity& {
        if (!copy)
            copy = e.clone();
        return *copy;
    };
    if (layer != e.layer())
        edit().setLayer(layer);
    if (e.type() == EntityType::Insert) {
        const auto& in = static_cast<const InsertEntity&>(e);
        bool changed = false;
        std::vector<Attribute> attributes;
        for (const Attribute& a : in.attributes) {
            if (a.text.layer() < 0) {
                attributes.push_back(a);
                continue;
            }
            const int al = where(a.text.layer(), inBlock);
            if (al < 0) {   // attributo su un layer eliminato: se ne va con il layer
                changed = true;
                continue;
            }
            Attribute b = a;
            if (al != a.text.layer()) {
                b.text.setLayer(al);
                changed = true;
            }
            attributes.push_back(std::move(b));
        }
        if (changed)
            static_cast<InsertEntity&>(edit()).attributes = std::move(attributes);
    } else if (e.type() == EntityType::Viewport) {
        const auto& vp = static_cast<const ViewportEntity&>(e);
        std::vector<int> frozen;
        for (int l : vp.frozenLayers)
            if (l >= 0 && l < static_cast<int>(newIndex.size()) && newIndex[static_cast<std::size_t>(l)] >= 0)
                frozen.push_back(newIndex[static_cast<std::size_t>(l)]);
        if (frozen != vp.frozenLayers)
            static_cast<ViewportEntity&>(edit()).frozenLayers = std::move(frozen);
    }
    return copy;
}

// Esegue il piano in un passo solo: oggetti del disegno, definizioni dei blocchi, layer nuovi e layer corrente.
void applyPlan(Document& doc, std::vector<Layer> layers, const std::vector<int>& newIndex, const Where& where,
               int current, LayerToolResult& result)
{
    const auto kept = [&](int old) {
        return old >= 0 && old < static_cast<int>(newIndex.size()) ? newIndex[static_cast<std::size_t>(old)] : 0;
    };
    std::vector<std::unique_ptr<Entity>> changed;
    std::vector<EntityId> removed;
    for (const auto& e : doc.entities()) {
        bool erase = false;
        auto copy = remapped(*e, where, newIndex, false, &erase);
        if (erase || where(layerOf(*e), false) != kept(layerOf(*e)))
            ++result.objects;
        if (erase)
            removed.push_back(e->id());
        else if (copy)
            changed.push_back(std::move(copy));
    }
    std::vector<std::shared_ptr<BlockDef>> blocks;
    for (const auto& b : doc.blocks()) {
        std::vector<std::unique_ptr<Entity>> entities;
        bool modified = false;
        for (const auto& e : b->entities) {
            bool erase = false;
            auto copy = remapped(*e, where, newIndex, true, &erase);
            if (erase || where(layerOf(*e), true) != kept(layerOf(*e)))
                ++result.blockObjects;
            if (erase) {
                modified = true;
                continue;
            }
            modified = modified || copy != nullptr;
            entities.push_back(copy ? std::move(copy) : e->clone());
        }
        blocks.push_back(modified ? blockWith(*b, std::move(entities)) : b);
    }
    doc.commitWithTables(std::move(changed), removed, std::move(layers), current, std::move(blocks));
    result.ok = true;
}

// Layer usati dagli oggetti dei blocchi (anche dagli attributi costanti degli inserimenti annidati).
std::unordered_set<int> layersInBlocks(const Document& doc)
{
    std::unordered_set<int> used;
    for (const auto& b : doc.blocks())
        for (const auto& e : b->entities) {
            used.insert(layerOf(*e));
            if (e->type() == EntityType::Insert)
                for (const Attribute& a : static_cast<const InsertEntity&>(*e).attributes)
                    if (a.text.layer() >= 0)
                        used.insert(a.text.layer());
        }
    return used;
}

// Layer nuovi senza quelli in `drop`, e la tabella vecchio indice -> nuovo (-1 = tolto).
std::vector<Layer> without(const Document& doc, const std::unordered_set<int>& drop, std::vector<int>& newIndex)
{
    std::vector<Layer> layers;
    newIndex.assign(doc.layers().size(), -1);
    for (std::size_t i = 0; i < doc.layers().size(); ++i)
        if (!drop.count(static_cast<int>(i))) {
            newIndex[i] = static_cast<int>(layers.size());
            layers.push_back(doc.layers()[i]);
        }
    return layers;
}

bool sameText(const std::string& a, const char* b)
{
    std::string x = a, y = b;
    std::transform(x.begin(), x.end(), x.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    std::transform(y.begin(), y.end(), y.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return x == y;
}

// Colore, tipo e spessore di linea DaLayer; true se qualcosa è cambiato.
bool makeByLayer(Entity& e)
{
    bool changed = false;
    if (e.color() != kColorByLayer || e.trueColor() != -1) {
        e.setColor(kColorByLayer);
        e.setTrueColor(-1);
        changed = true;
    }
    if (!sameText(e.linetype(), "ByLayer")) {
        e.setLinetype("ByLayer");
        changed = true;
    }
    if (e.lineweight() != kLineweightByLayer) {
        e.setLineweight(kLineweightByLayer);
        changed = true;
    }
    if (e.type() == EntityType::Insert)
        for (Attribute& a : static_cast<InsertEntity&>(e).attributes)
            changed = makeByLayer(a.text) || changed;
    return changed;
}

} // namespace

std::vector<int> layersMatching(const Document& doc, const std::string& names)
{
    std::set<int> found;
    std::size_t start = 0;
    while (start <= names.size()) {
        std::size_t comma = names.find(',', start);
        if (comma == std::string::npos)
            comma = names.size();
        const std::string pattern = trimmed(names.substr(start, comma - start));
        if (!pattern.empty())
            for (std::size_t i = 0; i < doc.layers().size(); ++i)
                if (wildcardMatches(pattern, doc.layers()[i].name))
                    found.insert(static_cast<int>(i));
        start = comma + 1;
    }
    return {found.begin(), found.end()};
}

LayerUsage layerUsage(const Document& doc, const std::vector<int>& layers)
{
    const std::unordered_set<int> set(layers.begin(), layers.end());
    LayerUsage usage;
    for (const auto& e : doc.entities())
        if (set.count(layerOf(*e)))
            ++usage.objects;
    for (const auto& b : doc.blocks())
        for (const auto& e : b->entities)
            if (set.count(layerOf(*e)))
                ++usage.inBlocks;
    return usage;
}

LayerToolResult mergeLayers(Document& doc, const std::vector<int>& sources, int target, bool insideBlocks)
{
    LayerToolResult result;
    const int count = static_cast<int>(doc.layers().size());
    if (target < 0 || target >= count) {
        result.error = "Layer di destinazione inesistente.";
        return result;
    }
    std::unordered_set<int> from;
    for (int s : sources)
        if (s >= 0 && s < count && s != target)
            from.insert(s);
    if (from.empty()) {
        result.error = "Nessun layer da unire (diverso da quello di destinazione).";
        return result;
    }
    const std::unordered_set<int> inBlocks = insideBlocks ? std::unordered_set<int>{} : layersInBlocks(doc);
    std::unordered_set<int> drop;
    for (int s : from) {
        if (s == 0)
            continue;   // il layer 0 resta sempre (i suoi oggetti si spostano)
        if (inBlocks.count(s))
            result.keptLayers.push_back(doc.layers()[static_cast<std::size_t>(s)].name);
        else
            drop.insert(s);
    }
    std::vector<int> newIndex;
    std::vector<Layer> layers = without(doc, drop, newIndex);
    const int to = newIndex[static_cast<std::size_t>(target)];
    const Where where = [&](int old, bool inBlock) {
        if (from.count(old) && (!inBlock || insideBlocks))
            return to;
        return old >= 0 && old < count ? std::max(0, newIndex[static_cast<std::size_t>(old)]) : 0;
    };
    const int current = from.count(doc.currentLayer()) ? to : newIndex[static_cast<std::size_t>(doc.currentLayer())];
    for (int s : drop)
        result.removedLayers.push_back(doc.layers()[static_cast<std::size_t>(s)].name);
    applyPlan(doc, std::move(layers), newIndex, where, current, result);
    return result;
}

LayerToolResult deleteLayers(Document& doc, const std::vector<int>& layersToDelete, bool insideBlocks)
{
    LayerToolResult result;
    const int count = static_cast<int>(doc.layers().size());
    std::unordered_set<int> gone;
    for (int l : layersToDelete)
        if (l > 0 && l < count)
            gone.insert(l);
    if (gone.empty()) {
        result.error = "Nessun layer da eliminare (il layer 0 non si può eliminare).";
        return result;
    }
    const std::unordered_set<int> inBlocks = insideBlocks ? std::unordered_set<int>{} : layersInBlocks(doc);
    std::unordered_set<int> drop;
    for (int l : gone) {
        if (inBlocks.count(l))
            result.keptLayers.push_back(doc.layers()[static_cast<std::size_t>(l)].name);
        else
            drop.insert(l);
    }
    std::vector<int> newIndex;
    std::vector<Layer> layers = without(doc, drop, newIndex);
    const Where where = [&](int old, bool inBlock) {
        if (gone.count(old) && (!inBlock || insideBlocks))
            return -1;
        return old >= 0 && old < count ? std::max(0, newIndex[static_cast<std::size_t>(old)]) : 0;
    };
    const int current = std::max(0, newIndex[static_cast<std::size_t>(doc.currentLayer())]);
    for (int l : drop)
        result.removedLayers.push_back(doc.layers()[static_cast<std::size_t>(l)].name);
    applyPlan(doc, std::move(layers), newIndex, where, current, result);
    return result;
}

std::vector<EntityId> copyToLayer(Document& doc, const std::vector<EntityId>& ids, int target)
{
    if (target < 0 || target >= static_cast<int>(doc.layers().size()))
        return {};
    std::vector<std::unique_ptr<Entity>> copies;
    std::vector<const Entity*> made;
    for (EntityId id : ids) {
        const Entity* e = doc.find(id);
        if (!e || e->type() == EntityType::Viewport)   // le finestre dei layout non si duplicano
            continue;
        auto copy = e->clone();
        copy->setId(0);
        copy->setLayer(target);
        made.push_back(copy.get());
        copies.push_back(std::move(copy));
    }
    // Le copie ricevono l'id nel passo: gli oggetti restano quelli della cronologia, l'id si legge da lì.
    doc.commit(std::move(copies));
    std::vector<EntityId> result;
    for (const Entity* e : made)
        result.push_back(e->id());
    return result;
}

ByLayerResult setByLayer(Document& doc, const std::vector<EntityId>& ids, bool blockContents)
{
    ByLayerResult result;
    std::vector<std::unique_ptr<Entity>> changed;
    std::vector<std::string> pending;
    for (EntityId id : ids) {
        const Entity* e = doc.find(id);
        if (!e)
            continue;
        auto copy = e->clone();
        if (makeByLayer(*copy)) {
            changed.push_back(std::move(copy));
            ++result.objects;
        }
        if (e->type() == EntityType::Insert)
            pending.push_back(static_cast<const InsertEntity&>(*e).blockName);
    }
    if (!blockContents) {
        std::vector<EntityId> modified;
        for (const auto& c : changed)
            modified.push_back(c->id());
        doc.commit(std::move(changed), modified);
        return result;
    }
    // Blocchi usati dagli inserimenti scelti e da quelli annidati dentro.
    std::set<std::string> names;
    while (!pending.empty()) {
        const std::string name = pending.back();
        pending.pop_back();
        const auto b = doc.findBlock(name);
        if (!b || b->isXref() || !names.insert(name).second)
            continue;
        for (const auto& e : b->entities)
            if (e->type() == EntityType::Insert)
                pending.push_back(static_cast<const InsertEntity&>(*e).blockName);
    }
    std::vector<std::shared_ptr<BlockDef>> blocks;
    for (const auto& b : doc.blocks()) {
        if (!names.count(b->name)) {
            blocks.push_back(b);
            continue;
        }
        std::vector<std::unique_ptr<Entity>> entities;
        int touched = 0;
        for (const auto& e : b->entities) {
            auto copy = e->clone();
            if (makeByLayer(*copy))
                ++touched;
            entities.push_back(std::move(copy));
        }
        if (touched == 0) {
            blocks.push_back(b);
            continue;
        }
        result.blockObjects += touched;
        ++result.blocks;
        blocks.push_back(blockWith(*b, std::move(entities)));
    }
    if (changed.empty() && result.blocks == 0)
        return result;
    doc.commitWithTables(std::move(changed), {}, doc.layers(), doc.currentLayer(), std::move(blocks));
    return result;
}

} // namespace cartesio
