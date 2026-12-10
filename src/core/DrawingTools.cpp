#include "core/DrawingTools.h"

#include <algorithm>
#include <deque>
#include <set>

namespace cartesio {

namespace {

std::string lower(std::string s)
{
    for (char& c : s)
        if (c >= 'A' && c <= 'Z')
            c = static_cast<char>(c - 'A' + 'a');
    return s;
}

// Copia degli oggetti in un disegno nuovo, con le tabelle che servono (layer, tipi di linea, stili, blocchi).
class Extractor {
public:
    Extractor(const Document& src, Document& out) : src_(src), out_(out), layers_(src.layers().size(), -1) {}

    // Copia per il disegno nuovo: layer del disegno nuovo, spazio modello, id da assegnare.
    std::unique_ptr<Entity> copy(const Entity& e)
    {
        auto c = e.clone();
        c->setId(0);
        c->setSpace(0);
        c->setLayer(layer(e.layer()));
        note(*c);
        if (c->type() == EntityType::Insert)
            for (Attribute& a : static_cast<InsertEntity&>(*c).attributes) {
                if (a.text.layer() >= 0)
                    a.text.setLayer(layer(a.text.layer()));
                textStyles_.insert(a.text.style);
            }
        return c;
    }

    // Blocchi usati (anche annidati) e stili: da chiamare dopo aver copiato gli oggetti.
    void finish()
    {
        std::set<std::string> done;
        while (!pendingBlocks_.empty()) {
            const std::string name = pendingBlocks_.front();
            pendingBlocks_.pop_front();
            if (!done.insert(lower(name)).second)
                continue;
            const auto b = src_.findBlock(name);
            if (!b)
                continue;
            auto copyDef = std::make_shared<BlockDef>();
            copyDef->name = b->name;
            copyDef->base = b->base;
            copyDef->dynamicName = b->dynamicName;
            copyDef->xrefPath = b->xrefPath;
            copyDef->xrefOverlay = b->xrefOverlay;
            if (!b->isXref())   // del riferimento esterno si salva solo il percorso
                for (const auto& e : b->entities) {
                    auto c = copy(*e);
                    c->setSpace(e->space());
                    copyDef->entities.push_back(std::move(c));
                }
            out_.addBlock(std::move(copyDef));
        }
        for (const std::string& name : linetypes_)
            if (const Linetype* lt = src_.findLinetype(name); lt && !out_.findLinetype(name))
                out_.addLinetype(*lt);
        for (const std::string& name : textStyles_)
            if (const TextStyle* s = src_.findTextStyle(name); s && !out_.findTextStyle(name))
                out_.setTextStyle(*s);
        for (const DimStyle& d : dimStyles_)
            if (!out_.findDimStyle(d.name))
                out_.setDimStyle(src_.findDimStyle(d.name) ? *src_.findDimStyle(d.name) : d);
        for (const std::string& name : leaderStyles_)
            if (const auto* s = src_.findMLeaderStyle(name); s && !out_.findMLeaderStyle(name))
                out_.setMLeaderStyle(*s);
        out_.setInsUnits(src_.insUnits());
        out_.setLtscale(src_.ltscale());
        out_.setAnnoScales(src_.annoScales());
        out_.setFilePath(src_.filePath());   // per i percorsi relativi di immagini e riferimenti esterni
        out_.linkBlocks();
    }

private:
    int layer(int index)
    {
        if (index < 0 || index >= static_cast<int>(layers_.size()))
            index = 0;
        int& mapped = layers_[static_cast<std::size_t>(index)];
        if (mapped < 0) {
            const Layer& l = src_.layers()[static_cast<std::size_t>(index)];
            if (l.name == "0") {
                out_.layer(0) = l;
                mapped = 0;
            } else {
                mapped = out_.addLayer(l);
            }
            linetypes_.insert(l.linetype);
        }
        return mapped;
    }

    void note(const Entity& e)
    {
        linetypes_.insert(e.linetype());
        switch (e.type()) {
        case EntityType::Insert: pendingBlocks_.push_back(static_cast<const InsertEntity&>(e).blockName); break;
        case EntityType::Text: textStyles_.insert(static_cast<const TextEntity&>(e).style); break;
        case EntityType::MText: textStyles_.insert(static_cast<const MTextEntity&>(e).style); break;
        case EntityType::AttDef: textStyles_.insert(static_cast<const AttDefEntity&>(e).text.style); break;
        case EntityType::Leader: {
            const auto& l = static_cast<const LeaderEntity&>(e);
            textStyles_.insert(l.textStyle);
            if (!l.style.empty())
                leaderStyles_.insert(l.style);
            break;
        }
        case EntityType::Dimension: {
            const auto& d = static_cast<const DimensionEntity&>(e);
            if (std::none_of(dimStyles_.begin(), dimStyles_.end(), [&](const DimStyle& s) { return s.name == d.style.name; }))
                dimStyles_.push_back(d.style);
            break;
        }
        default: break;
        }
    }

    const Document& src_;
    Document& out_;
    std::vector<int> layers_;   // indice nel disegno di partenza -> indice nel disegno nuovo (-1 = non ancora)
    std::set<std::string> linetypes_;
    std::set<std::string> textStyles_;
    std::set<std::string> leaderStyles_;
    std::vector<DimStyle> dimStyles_;
    std::deque<std::string> pendingBlocks_;
};

int moveSpace(Document& doc, const std::vector<EntityId>& ids, const Affine& t, int space, double ltFactor)
{
    std::vector<std::unique_ptr<Entity>> moved;
    std::vector<EntityId> movedIds;
    for (EntityId id : ids) {
        const Entity* e = doc.find(id);
        if (!e || e->type() == EntityType::Viewport)
            continue;
        auto c = e->clone();
        c->transform(t);
        c->setSpace(space);
        c->setLinetypeScale(c->linetypeScale() * ltFactor);
        movedIds.push_back(id);
        moved.push_back(std::move(c));
    }
    const int count = static_cast<int>(moved.size());
    doc.commit(std::move(moved), movedIds);
    return count;
}

} // namespace

int extractObjects(const Document& src, const std::vector<EntityId>& ids, Vec2 base, Document& out)
{
    Extractor x(src, out);
    std::vector<std::unique_ptr<Entity>> copies;
    for (EntityId id : ids) {
        const Entity* e = src.find(id);
        if (!e || e->type() == EntityType::Viewport)
            continue;
        auto c = x.copy(*e);
        c->translate(Vec2{-base.x, -base.y});
        copies.push_back(std::move(c));
    }
    x.finish();
    const int count = static_cast<int>(copies.size());
    for (auto& c : copies)
        out.insertLoaded(std::move(c));
    out.linkBlocks();
    return count;
}

bool extractBlock(const Document& src, const std::string& name, Document& out, std::string* error)
{
    const auto b = src.findBlock(name);
    if (!b) {
        if (error)
            *error = "Il blocco \"" + name + "\" non esiste.";
        return false;
    }
    if (b->isXref()) {
        if (error)
            *error = "\"" + name + "\" è un riferimento esterno: il suo disegno è già un file a parte.";
        return false;
    }
    Extractor x(src, out);
    std::vector<std::unique_ptr<Entity>> copies;
    for (const auto& e : b->entities) {
        auto c = x.copy(*e);
        c->translate(Vec2{-b->base.x, -b->base.y});
        copies.push_back(std::move(c));
    }
    x.finish();
    for (auto& c : copies)
        out.insertLoaded(std::move(c));
    out.linkBlocks();
    return true;
}

Affine paperToModel(const ViewportEntity& vp)
{
    const double k = vp.scale() > 0.0 ? vp.scale() : 1.0;
    Affine a;
    a.m11 = 1.0 / k;
    a.m22 = 1.0 / k;
    a.dx = vp.viewCenter.x - vp.center.x / k;
    a.dy = vp.viewCenter.y - vp.center.y / k;
    return a;
}

int moveToModel(Document& doc, const std::vector<EntityId>& ids, const ViewportEntity& vp)
{
    const double k = vp.scale() > 0.0 ? vp.scale() : 1.0;
    return moveSpace(doc, ids, paperToModel(vp), 0, 1.0 / k);
}

int moveToLayout(Document& doc, const std::vector<EntityId>& ids, const ViewportEntity& vp)
{
    const double k = vp.scale() > 0.0 ? vp.scale() : 1.0;
    return moveSpace(doc, ids, vp.modelToPaper(), vp.space(), k);
}

} // namespace cartesio
