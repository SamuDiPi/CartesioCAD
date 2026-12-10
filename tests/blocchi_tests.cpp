// Prove degli strumenti su blocchi, layer, file e spazi (core/BlockCount, core/LayerTools, core/DrawingTools):
// conteggio dei blocchi e tabella collegata, scorrimento dei layer, unione ed eliminazione di layer con annulla,
// copia su un altro layer, DaLayer, blocco o oggetti in un disegno a parte, passaggio fra layout e modello.
#include "core/BlockCount.h"
#include "core/Document.h"
#include "core/DrawingTools.h"
#include "core/LayerTools.h"
#include "core/io/Dxf.h"

#include <cmath>
#include <cstdio>
#include <filesystem>
#include <string>

using namespace cartesio;

namespace {

int failures = 0;

#define CHECK(cond)                                                                 \
    do {                                                                            \
        if (!(cond)) {                                                              \
            std::printf("FALLITO %s:%d: %s\n", __FILE__, __LINE__, #cond);          \
            ++failures;                                                             \
        }                                                                           \
    } while (0)

bool near(double a, double b) { return std::abs(a - b) < 1e-9; }

EntityId addLine(Document& doc, int layer, Vec2 a = {0, 0}, Vec2 b = {10, 0}, int space = 0)
{
    auto l = std::make_unique<LineEntity>(a, b);
    l->setLayer(layer);
    l->setSpace(space);
    return doc.add(std::move(l));
}

EntityId addInsert(Document& doc, const std::string& name, Vec2 p, int layer = 0, int space = 0)
{
    auto in = std::make_unique<InsertEntity>(name, p);
    in->setLayer(layer);
    in->setSpace(space);
    return doc.add(std::move(in));
}

void addBlock(Document& doc, const std::string& name, std::vector<std::unique_ptr<Entity>> entities, Vec2 base = {})
{
    auto b = std::make_shared<BlockDef>();
    b->name = name;
    b->base = base;
    b->entities = std::move(entities);
    doc.addBlock(std::move(b));
}

std::unique_ptr<Entity> lineOn(int layer)
{
    auto l = std::make_unique<LineEntity>(Vec2{0, 0}, Vec2{1, 1});
    l->setLayer(layer);
    l->setColor(kColorByLayer);
    return l;
}

std::unique_ptr<Entity> insertOf(const std::string& name, Vec2 p, int layer = 0)
{
    auto in = std::make_unique<InsertEntity>(name, p);
    in->setLayer(layer);
    in->setColor(kColorByLayer);
    return in;
}

const BlockCountRow* row(const std::vector<BlockCountRow>& rows, const std::string& name, const std::string& layer = {})
{
    for (const auto& r : rows)
        if (r.name == name && r.layer == layer)
            return &r;
    return nullptr;
}

// ---------------------------------------------------------------- conteggio

void testBlockCount()
{
    Document doc;
    const int el = doc.addLayer(Layer{"EL"});
    const int lu = doc.addLayer(Layer{"LUCI"});
    addBlock(doc, "PRESA", {});
    addBlock(doc, "LAMPADA", {});
    std::vector<std::unique_ptr<Entity>> group;
    group.push_back(insertOf("PRESA", {0, 0}, 0));      // sul layer 0: prende quello dell'inserimento
    group.push_back(insertOf("PRESA", {5, 0}, lu));
    addBlock(doc, "GRUPPO", std::move(group));
    addBlock(doc, "*U5", {});
    doc.resetCheckpoint();

    addInsert(doc, "PRESA", {0, 0}, el);
    addInsert(doc, "PRESA", {10, 0}, el);
    const EntityId p3 = addInsert(doc, "presa", {100, 100}, lu);   // il nome non conta maiuscole e minuscole
    addInsert(doc, "LAMPADA", {20, 0}, lu);
    addInsert(doc, "GRUPPO", {50, 50}, el);
    addInsert(doc, "*U5", {0, 0});                     // anonimo: non conta
    const int layout = doc.layouts().front().id;
    addInsert(doc, "PRESA", {0, 0}, 0, layout);         // nel layout

    BlockCountOptions o;
    auto rows = countBlocks(doc, o);
    CHECK(rows.size() == 3);
    CHECK(row(rows, "PRESA") && row(rows, "PRESA")->count == 3);
    CHECK(row(rows, "LAMPADA") && row(rows, "LAMPADA")->count == 1);
    CHECK(row(rows, "GRUPPO") && row(rows, "GRUPPO")->count == 1);
    CHECK(totalCount(rows) == 5);

    o.nested = true;
    rows = countBlocks(doc, o);
    CHECK(row(rows, "PRESA")->count == 5);   // + le due dentro GRUPPO

    o.byLayer = true;
    rows = countBlocks(doc, o);
    CHECK(row(rows, "PRESA", "EL") && row(rows, "PRESA", "EL")->count == 3);     // 2 + quella sul layer 0 del gruppo
    CHECK(row(rows, "PRESA", "LUCI") && row(rows, "PRESA", "LUCI")->count == 2);
    o.nested = false;
    o.byLayer = false;

    o.space = -1;
    CHECK(row(countBlocks(doc, o), "PRESA")->count == 4);
    o.space = layout;
    CHECK(countBlocks(doc, o).size() == 1);
    o.space = 0;

    BBox w;
    w.expand({-1, -1});
    w.expand({30, 30});
    o.window = w;
    rows = countBlocks(doc, o);
    CHECK(row(rows, "PRESA")->count == 2 && row(rows, "LAMPADA") && !row(rows, "GRUPPO"));
    o.window.reset();

    o.filter = "pre*, lamp?da";
    rows = countBlocks(doc, o);
    CHECK(rows.size() == 2 && row(rows, "LAMPADA"));
    o.filter.clear();

    o.only = {p3};
    rows = countBlocks(doc, o);
    CHECK(rows.size() == 1 && rows[0].count == 1);
    o.only.clear();

    CHECK(blockReferences(doc, o, "Presa").size() == 3);

    // Collegamento della tabella: andata e ritorno, anche con la finestra e il filtro.
    BlockCountOptions l;
    l.space = 2;
    l.byLayer = true;
    l.nested = true;
    l.window = w;
    l.filter = "A;B,*C";
    BlockCountOptions back;
    CHECK(parseBlockCountLink(blockCountLink(l), back));
    CHECK(back.space == 2 && back.byLayer && back.nested && back.window && near(back.window->max.x, 30.0)
          && back.filter == "A;B,*C");
    CHECK(!parseBlockCountLink("qualcosa", back));
    CHECK(!parseBlockCountLink("v=1;w=1,2,x,4", back));

    // Tabella: intestazione, righe, totale; si aggiorna con un passo da annullare.
    auto table = makeBlockCountTable(doc, o, {0, -50}, 2.5, true);
    CHECK(table->rows == 5 && table->columns == 2);
    CHECK(table->cell(0, 0) == "Blocco" && table->cell(0, 1) == "Quantità");
    CHECK(table->cell(4, 0) == "Totale" && table->cell(4, 1) == "5");
    CHECK(!table->countLink.empty());
    const EntityId tableId = doc.add(std::move(table));
    CHECK(refreshBlockCountTables(doc, true) == 0);   // già giusta
    addInsert(doc, "LAMPADA", {30, 0}, lu);
    CHECK(refreshBlockCountTables(doc, true) == 1);
    const auto* t = static_cast<const TableEntity*>(doc.find(tableId));
    CHECK(t->cell(4, 1) == "6");
    doc.undo();
    CHECK(static_cast<const TableEntity*>(doc.find(tableId))->cell(4, 1) == "5");

    // Senza cronologia (apertura del file): nessun passo in più.
    doc.redo();
    addInsert(doc, "LAMPADA", {40, 0}, lu);
    const bool couldUndo = doc.canUndo();
    CHECK(refreshBlockCountTables(doc, false) == 1);
    CHECK(couldUndo && static_cast<const TableEntity*>(doc.find(tableId))->cell(4, 1) == "7");

    // Una tabella fissa (dalla selezione) non si aggiorna.
    auto fixed = makeBlockCountTable(doc, o, {0, -100}, 2.5, false);
    CHECK(fixed->countLink.empty());

    // Il collegamento resta nel file e la tabella si riaggiorna alla riapertura.
    const auto path = std::filesystem::temp_directory_path() / "cartesio_contabl_rt.dxf";
    CHECK(writeDxf(doc, path, nullptr, nullptr, DxfVersion::R2000));
    Document reopened;
    CHECK(readDxf(path, reopened).ok);
    std::filesystem::remove(path);
    const TableEntity* rt = nullptr;
    for (const auto& e : reopened.entities())
        if (e->type() == EntityType::Table)
            rt = static_cast<const TableEntity*>(e.get());
    const std::string link = static_cast<const TableEntity*>(doc.find(tableId))->countLink;
    CHECK(rt && !link.empty() && rt->countLink == link);
    CHECK(rt && rt->cell(rt->rows - 1, 1) == "7");
    if (rt) {
        CHECK(rt->cell(0, 1) == "Quantità");                  // le lettere accentate tornano uguali
        CHECK(refreshBlockCountTables(reopened, false) == 0);   // riaperta: niente da aggiornare
        addInsert(reopened, "PRESA", {1, 1}, el);
        CHECK(refreshBlockCountTables(reopened, false) == 1);
    }
}

// ---------------------------------------------------------- scorrimento dei layer

void testLayerWalk()
{
    Document doc;
    const int a = doc.addLayer(Layer{"A"});
    Layer off{"B"};
    off.visible = false;
    const int b = doc.addLayer(off);
    addLine(doc, a);
    doc.resetCheckpoint();
    const auto revision = doc.revision();
    const bool undoBefore = doc.canUndo();

    doc.setLayerWalk({b});
    CHECK(doc.layerWalkActive());
    CHECK(doc.isLayerVisible(b) && !doc.isLayerVisible(a) && !doc.isLayerVisible(0));   // anche se spento
    doc.checkpoint();
    CHECK(doc.revision() == revision && doc.canUndo() == undoBefore);   // non modifica, niente da annullare
    CHECK(doc.extents().isValid() == false);   // l'unico oggetto è su un layer nascosto
    doc.setLayerWalk({a});
    CHECK(doc.extents().isValid());
    doc.clearLayerWalk();
    CHECK(!doc.layerWalkActive() && doc.isLayerVisible(a) && !doc.isLayerVisible(b));
    doc.checkpoint();
    CHECK(doc.revision() == revision && !doc.layers()[static_cast<std::size_t>(b)].visible);

    CHECK(layersMatching(doc, "a, x*") == std::vector<int>{a});
    CHECK(layersMatching(doc, "*").size() == 3);
}

// ------------------------------------------------------------ unione di layer

void testMergeLayers()
{
    Document doc;
    const int a = doc.addLayer(Layer{"A"});
    const int b = doc.addLayer(Layer{"B"});
    const int c = doc.addLayer(Layer{"C"});
    const int d = doc.addLayer(Layer{"D"});
    std::vector<std::unique_ptr<Entity>> inside;
    inside.push_back(lineOn(b));
    inside.push_back(lineOn(d));
    addBlock(doc, "BL", std::move(inside));
    doc.setCurrentLayer(a);
    doc.resetCheckpoint();
    const EntityId onD = addLine(doc, d);   // passo precedente: deve ritrovare il suo layer dopo gli annulla
    const EntityId onA = addLine(doc, a);
    const EntityId onB = addLine(doc, b);
    auto vp = std::make_unique<ViewportEntity>(Vec2{100, 100}, 50, 50);
    vp->frozenLayers = {d, b};
    vp->setLayer(0);
    vp->setSpace(doc.layouts().front().id);
    const EntityId vpId = doc.add(std::move(vp));
    auto in = std::make_unique<InsertEntity>("BL", Vec2{0, 0});
    in->setLayer(d);
    Attribute att{"X", TextEntity({0, 0}, 1, "v"), 0};
    att.text.setLayer(a);
    in->attributes.push_back(att);
    const EntityId inId = doc.add(std::move(in));

    // Senza i blocchi: B è usato in BL e resta.
    LayerToolResult r = mergeLayers(doc, {a, b}, c, false);
    CHECK(r.ok && r.objects == 2 && r.blockObjects == 0);
    CHECK(r.removedLayers == std::vector<std::string>{"A"} && r.keptLayers == std::vector<std::string>{"B"});
    CHECK(doc.findLayer("A") < 0 && doc.findLayer("B") >= 0);
    const int c2 = doc.findLayer("C");
    const int d2 = doc.findLayer("D");
    CHECK(doc.find(onA)->layer() == c2 && doc.find(onB)->layer() == c2 && doc.find(onD)->layer() == d2);
    CHECK(doc.currentLayer() == c2);   // il layer corrente era A
    CHECK(static_cast<const InsertEntity*>(doc.find(inId))->attributes[0].text.layer() == c2);
    CHECK(static_cast<const ViewportEntity*>(doc.find(vpId))->frozenLayers == (std::vector<int>{d2, doc.findLayer("B")}));
    CHECK(doc.findBlock("BL")->entities[1]->layer() == d2);   // indice riportato anche dentro il blocco

    // Un solo Annulla rimette tutto: layer, indici, layer corrente.
    CHECK(doc.undo());
    CHECK(doc.findLayer("A") == a && doc.find(onA)->layer() == a && doc.find(onB)->layer() == b);
    CHECK(doc.find(onD)->layer() == d && doc.currentLayer() == a);
    CHECK(doc.findBlock("BL")->entities[1]->layer() == d);
    CHECK(static_cast<const ViewportEntity*>(doc.find(vpId))->frozenLayers == (std::vector<int>{d, b}));
    CHECK(doc.redo());
    CHECK(doc.findLayer("A") < 0 && doc.find(onA)->layer() == doc.findLayer("C"));
    CHECK(doc.undo());

    // Con i blocchi: anche B se ne va.
    r = mergeLayers(doc, {a, b}, c, true);
    CHECK(r.ok && r.blockObjects == 1 && r.removedLayers.size() == 2);
    CHECK(doc.layers().size() == 3 && doc.findBlock("BL")->entities[0]->layer() == doc.findLayer("C"));
    CHECK(static_cast<const InsertEntity*>(doc.find(inId))->block == doc.findBlock("BL"));
    // Gli annulla più indietro ritrovano gli indici del loro momento.
    while (doc.canUndo())
        doc.undo();
    CHECK(doc.find(onD) == nullptr && doc.layers().size() == 5);

    CHECK(!mergeLayers(doc, {c}, c, true).ok);
    CHECK(!mergeLayers(doc, {a}, 99, true).ok);
}

// ---------------------------------------------------------- eliminazione di layer

void testDeleteLayers()
{
    Document doc;
    const int a = doc.addLayer(Layer{"A"});
    const int b = doc.addLayer(Layer{"B"});
    std::vector<std::unique_ptr<Entity>> inside;
    inside.push_back(lineOn(a));
    inside.push_back(lineOn(b));
    addBlock(doc, "BL", std::move(inside));
    doc.setCurrentLayer(a);
    doc.resetCheckpoint();
    addLine(doc, a);
    addLine(doc, a);
    const EntityId keep = addLine(doc, b);

    const LayerUsage usage = layerUsage(doc, {a});
    CHECK(usage.objects == 2 && usage.inBlocks == 1);

    LayerToolResult r = deleteLayers(doc, {a}, true);
    CHECK(r.ok && r.objects == 2 && r.blockObjects == 1 && r.removedLayers == std::vector<std::string>{"A"});
    CHECK(doc.entities().size() == 1 && doc.find(keep)->layer() == doc.findLayer("B") && doc.findLayer("B") == 1);
    CHECK(doc.findBlock("BL")->entities.size() == 1 && doc.currentLayer() == 0);
    CHECK(doc.undo());
    CHECK(doc.entities().size() == 3 && doc.findLayer("A") == a && doc.findBlock("BL")->entities.size() == 2);
    CHECK(doc.find(keep)->layer() == b && doc.currentLayer() == a);

    // Senza i blocchi il layer usato in un blocco resta (i suoi oggetti del disegno se ne vanno comunque).
    r = deleteLayers(doc, {a}, false);
    CHECK(r.ok && r.objects == 2 && r.keptLayers == std::vector<std::string>{"A"} && doc.findLayer("A") == a);
    CHECK(doc.undo());

    CHECK(!deleteLayers(doc, {0}, true).ok);   // il layer 0 resta
}

// ------------------------------------------------------- copia su layer, DaLayer

void testCopyAndByLayer()
{
    Document doc;
    const int a = doc.addLayer(Layer{"A"});
    const int b = doc.addLayer(Layer{"B"});
    doc.loadStandardLinetype("DASHED");
    doc.resetCheckpoint();
    auto line = std::make_unique<LineEntity>(Vec2{0, 0}, Vec2{5, 5});
    line->setLayer(a);
    line->setColor(1);
    line->setLinetype("DASHED");
    line->setLineweight(50);
    const EntityId id = doc.add(std::move(line));

    const auto copies = copyToLayer(doc, {id}, b);
    CHECK(copies.size() == 1 && copies[0] != id);
    CHECK(doc.find(copies[0]) && doc.find(copies[0])->layer() == b && doc.find(id)->layer() == a);
    CHECK(doc.find(copies[0])->color() == 1);
    doc.undo();
    CHECK(doc.entities().size() == 1);

    // Blocco con un oggetto rosso, inserito con un attributo verde.
    auto red = lineOn(a);
    red->setColor(1);
    std::vector<std::unique_ptr<Entity>> inside;
    inside.push_back(std::move(red));
    addBlock(doc, "R", std::move(inside));
    doc.resetCheckpoint();
    auto in = std::make_unique<InsertEntity>("R", Vec2{0, 0});
    in->setLayer(a);
    in->setColor(3);
    Attribute att{"X", TextEntity({0, 0}, 1, "x"), 0};
    att.text.setColor(3);
    in->attributes.push_back(att);
    const EntityId inId = doc.add(std::move(in));

    ByLayerResult r = setByLayer(doc, {id, inId}, false);
    CHECK(r.objects == 2 && r.blocks == 0);
    const Entity* e = doc.find(id);
    CHECK(e->color() == kColorByLayer && e->linetype() == "ByLayer" && e->lineweight() == kLineweightByLayer);
    CHECK(static_cast<const InsertEntity*>(doc.find(inId))->attributes[0].text.color() == kColorByLayer);
    CHECK(doc.findBlock("R")->entities[0]->color() == 1);
    doc.undo();
    CHECK(doc.find(id)->color() == 1);

    r = setByLayer(doc, {inId}, true);
    CHECK(r.objects == 1 && r.blocks == 1 && r.blockObjects == 1);
    CHECK(doc.findBlock("R")->entities[0]->color() == kColorByLayer);
    CHECK(doc.undo());
    CHECK(doc.findBlock("R")->entities[0]->color() == 1 && doc.find(inId)->color() == 3);
}

// ------------------------------------------------- blocco o oggetti in un disegno a parte

void testExtract()
{
    Document src;
    const int el = src.addLayer(Layer{"EL", 1});
    const int unused = src.addLayer(Layer{"NON_USATO"});
    (void)unused;
    src.loadStandardLinetype("DASHED");
    src.loadStandardLinetype("CENTER");
    Layer dashedLayer{"TRATT"};
    dashedLayer.linetype = "CENTER";
    const int tr = src.addLayer(dashedLayer);
    TextStyle s;
    s.name = "Tecnico";
    s.font = "romans.shx";
    src.setTextStyle(s);

    std::vector<std::unique_ptr<Entity>> inner;
    inner.push_back(lineOn(tr));
    addBlock(src, "INTERNO", std::move(inner));
    std::vector<std::unique_ptr<Entity>> outer;
    outer.push_back(insertOf("INTERNO", {1, 1}, el));
    auto text = std::make_unique<TextEntity>(Vec2{0, 0}, 2.5, "Q1");
    text->setLayer(el);
    text->style = "Tecnico";
    outer.push_back(std::move(text));
    addBlock(src, "ESTERNO", std::move(outer), {10, 10});

    const EntityId lineId = addLine(src, el, {100, 100}, {110, 100});
    src.find(lineId);
    {
        auto copy = src.find(lineId)->clone();
        copy->setLinetype("DASHED");
        src.commit([&] {
            std::vector<std::unique_ptr<Entity>> v;
            v.push_back(std::move(copy));
            return v;
        }(), {lineId});
    }
    const EntityId insId = addInsert(src, "ESTERNO", {200, 0}, 0);

    Document out;
    CHECK(extractObjects(src, {lineId, insId}, {100, 100}, out) == 2);
    CHECK(out.findLayer("EL") >= 0 && out.findLayer("TRATT") >= 0 && out.findLayer("NON_USATO") < 0);
    CHECK(out.layers()[static_cast<std::size_t>(out.findLayer("EL"))].color == 1);
    CHECK(out.findBlock("ESTERNO") && out.findBlock("INTERNO"));   // anche il blocco annidato
    CHECK(out.findLinetype("DASHED") && out.findLinetype("CENTER"));
    CHECK(out.findTextStyle("Tecnico"));
    bool movedLine = false;
    for (const auto& e : out.entities())
        if (e->type() == EntityType::Line) {
            const auto& l = static_cast<const LineEntity&>(*e);
            movedLine = near(l.start.x, 0.0) && near(l.start.y, 0.0) && near(l.end.x, 10.0)
                        && l.layer() == out.findLayer("EL") && e->space() == 0;
        }
    CHECK(movedLine);

    Document blockFile;
    std::string error;
    CHECK(extractBlock(src, "ESTERNO", blockFile, &error));
    CHECK(blockFile.entities().size() == 2 && blockFile.findBlock("INTERNO") && !blockFile.findBlock("ESTERNO"));
    for (const auto& e : blockFile.entities())
        if (e->type() == EntityType::Insert)
            CHECK(near(static_cast<const InsertEntity&>(*e).position.x, -9.0));   // base del blocco nell'origine
    CHECK(!extractBlock(src, "MANCA", blockFile, &error) && !error.empty());

    // Il disegno nuovo si salva e si rilegge.
    const auto path = std::filesystem::temp_directory_path() / "cartesio_bloccosufile.dxf";
    CHECK(writeDxf(out, path, nullptr, nullptr, DxfVersion::R2000));
    Document back;
    CHECK(readDxf(path, back).ok);
    CHECK(back.findBlock("INTERNO") && back.findLayer("TRATT") >= 0);
    std::filesystem::remove(path);
}

// ---------------------------------------------------------- fra layout e modello

void testChangeSpace()
{
    Document doc;
    const int layout = doc.layouts().front().id;
    ViewportEntity vp({200, 150}, 100, 80);
    vp.viewCenter = {5000, 3000};
    vp.setScale(0.01);   // 1:100
    vp.setSpace(layout);
    doc.resetCheckpoint();
    const EntityId id = addLine(doc, 0, {200, 150}, {210, 150}, layout);
    auto text = std::make_unique<TextEntity>(Vec2{190, 140}, 2.5, "Nota");
    text->setSpace(layout);
    const EntityId textId = doc.add(std::move(text));

    CHECK(moveToModel(doc, {id, textId}, vp) == 2);
    const auto* l = static_cast<const LineEntity*>(doc.find(id));
    CHECK(l->space() == 0 && near(l->start.x, 5000) && near(l->start.y, 3000) && near(l->end.x, 6000));
    CHECK(near(l->linetypeScale(), 100.0));
    const auto* t = static_cast<const TextEntity*>(doc.find(textId));
    CHECK(near(t->height, 250.0) && near(t->position.x, 4000.0) && near(t->position.y, 2000.0));
    // Sul foglio appare dove era.
    CHECK(near(vp.modelToPaper().apply(l->end).x, 210.0));

    CHECK(moveToLayout(doc, {id, textId}, vp) == 2);
    l = static_cast<const LineEntity*>(doc.find(id));
    CHECK(l->space() == layout && near(l->start.x, 200) && near(l->end.x, 210) && near(l->linetypeScale(), 1.0));
    CHECK(near(static_cast<const TextEntity*>(doc.find(textId))->height, 2.5));
    doc.undo();
    CHECK(doc.find(id)->space() == 0);
}

} // namespace

int main()
{
    testBlockCount();
    testLayerWalk();
    testMergeLayers();
    testDeleteLayers();
    testCopyAndByLayer();
    testExtract();
    testChangeSpace();
    if (failures == 0)
        std::printf("Blocchi, layer, file e spazi: tutte le prove superate\n");
    return failures == 0 ? 0 : 1;
}
