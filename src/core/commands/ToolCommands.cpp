// Strumenti su blocchi, layer, file e spazi:
//  CONTABLOCCHI   conteggio dei blocchi (elenco, evidenzia gli inserimenti, tabella che si aggiorna)
//  AGGIORNACONTEGGI  aggiorna le tabelle del conteggio
//  SCORRILAYER    mostra un layer alla volta (senza toccare i layer né il disegno)
//  UNISCILAYER    sposta gli oggetti di più layer su uno ed elimina gli altri
//  ELIMINALAYER   elimina un layer con i suoi oggetti (dopo conferma)
//  COPIASULAYER   copie degli oggetti su un altro layer
//  IMPOSTADALAYER colore, tipo e spessore di linea DaLayer
//  BLOCCOSUFILE   un blocco o degli oggetti in un disegno a parte (DXF o DWG)
//  SPOSTASPAZIO   oggetti dal layout al modello attraverso la finestra, o dal modello al layout
#include "core/BlockCount.h"
#include "core/DrawingTools.h"
#include "core/LayerTools.h"
#include "core/commands/CommandManager.h"

#include <algorithm>
#include <cmath>
#include <set>
#include <sstream>

namespace cartesio {

namespace {

std::string trimmed(const std::string& s)
{
    const auto first = s.find_first_not_of(" \t");
    if (first == std::string::npos)
        return {};
    return s.substr(first, s.find_last_not_of(" \t") - first + 1);
}

std::string upper(std::string s)
{
    for (char& c : s)
        if (c >= 'a' && c <= 'z')
            c = static_cast<char>(c - 'a' + 'A');
    return s;
}

std::string fmt(double v)
{
    std::ostringstream out;
    out << std::round(v * 10000.0) / 10000.0;
    return out.str();
}

// Le parole arrivano in maiuscolo solo nelle lettere senza accento: "sì" diventa "Sì".
bool isYes(const std::string& w) { return w == "S" || w == "SI" || w == "SÌ" || w == "Sì" || w == "Y" || w == "YES"; }
bool isNo(const std::string& w) { return w == "N" || w == "NO"; }

std::string layerNames(const Document& doc, const std::vector<int>& layers, std::size_t max = 12)
{
    std::string names;
    for (std::size_t i = 0; i < layers.size() && i < max; ++i)
        names += (names.empty() ? "" : ", ") + doc.layers()[static_cast<std::size_t>(layers[i])].name;
    if (layers.size() > max)
        names += " e altri " + std::to_string(layers.size() - max);
    return names;
}

std::string join(const std::vector<std::string>& v)
{
    std::string s;
    for (const auto& x : v)
        s += (s.empty() ? "" : ", ") + x;
    return s;
}

// Selezione dentro un comando che ha anche altre fasi: clic, finestre e opzioni Tutto/Ultimo/Precedente.
class Picking {
public:
    void point(CommandContext& ctx, Vec2 p) { report(ctx, picker_.click(ctx, p)); }
    bool keyword(CommandContext& ctx, const std::string& w)
    {
        const int found = selectionKeyword(ctx, w, false);
        if (found < 0)
            return false;
        picker_.reset();
        report(ctx, found);
        return true;
    }
    bool lasso(CommandContext& ctx, const std::vector<Vec2>& polygon, bool crossing)
    {
        report(ctx, picker_.lasso(ctx, polygon, crossing));
        return true;
    }
    std::optional<Vec2> corner() const { return picker_.corner(); }
    void reset() { picker_.reset(); }

private:
    static void report(CommandContext& ctx, int found)
    {
        if (found == 0)
            ctx.message("Nessun oggetto trovato.");
        else if (found > 0)
            ctx.message(std::to_string(found) + (found == 1 ? " trovato" : " trovati") + ", "
                        + std::to_string(ctx.selection.size()) + " in totale.");
    }
    SelectionPicker picker_;
};

double textHeight(const CommandContext& ctx)
{
    try {
        const std::string v = ctx.variable("TEXTSIZE");
        if (!v.empty() && std::stod(v) > 0.0)
            return std::stod(v);
    } catch (...) {
    }
    return textSizeSetting() > 0.0 ? textSizeSetting() : 2.5;
}

// ---------------------------------------------------------------- CONTABLOCCHI

class BlockCountCommand final : public Command {
public:
    std::string prompt() const override
    {
        switch (stage_) {
        case Stage::Scope:
            return std::string("Blocchi da contare [Tutto/Finestra/Selezione/perLAyer/ANnidati/Nomi] <Tutto> (per layer: ")
                   + (options_.byLayer ? "sì" : "no") + ", annidati: " + (options_.nested ? "sì" : "no")
                   + (options_.filter.empty() ? "" : ", nomi: " + options_.filter) + "):";
        case Stage::Filter: return "Nomi dei blocchi da contare (separati da virgole, * e ? ammessi; Invio = tutti):";
        case Stage::Corner1: return "Primo angolo della finestra:";
        case Stage::Corner2: return "Secondo angolo:";
        case Stage::Select: return "Oggetti da contare o [Tutto/Ultimo/Precedente] (Invio per finire):";
        case Stage::Action: return "[Evidenzia/Tabella/Esci] <Esci>:";
        case Stage::Highlight: return "Nome del blocco da evidenziare:";
        case Stage::Place: return "Punto d'inserimento della tabella (in alto a sinistra):";
        }
        return {};
    }
    bool wantsText() const override { return stage_ == Stage::Filter || stage_ == Stage::Highlight; }
    bool wantsSelection() const override { return stage_ == Stage::Select; }
    std::optional<Vec2> selectionCorner() const override
    {
        if (stage_ == Stage::Corner2)
            return corner_;
        return stage_ == Stage::Select ? picking_.corner() : std::nullopt;
    }

    CommandStatus start(CommandContext& ctx) override
    {
        options_.space = ctx.document.activeSpace();
        if (!ctx.selection.empty()) {   // oggetti già scelti: si contano quelli
            options_.only = ctx.selection;
            fromSelection_ = true;
            ctx.selection.clear();
            return count(ctx);
        }
        return CommandStatus::Continue;
    }

    CommandStatus onKeyword(CommandContext& ctx, const std::string& w) override
    {
        if (stage_ == Stage::Scope) {
            if (w == "T" || w == "TUTTO")
                return count(ctx);
            if (w == "F" || w == "FINESTRA") {
                stage_ = Stage::Corner1;
                return CommandStatus::Continue;
            }
            if (w == "S" || w == "SELEZIONE") {
                ctx.selection.clear();
                stage_ = Stage::Select;
                return CommandStatus::Continue;
            }
            if (w == "LA" || w == "PERLAYER" || w == "LAYER") {
                options_.byLayer = !options_.byLayer;
                return CommandStatus::Continue;
            }
            if (w == "AN" || w == "ANNIDATI") {
                options_.nested = !options_.nested;
                return CommandStatus::Continue;
            }
            if (w == "N" || w == "NOMI") {
                stage_ = Stage::Filter;
                return CommandStatus::Continue;
            }
        } else if (stage_ == Stage::Select) {
            if (picking_.keyword(ctx, w))
                return CommandStatus::Continue;
        } else if (stage_ == Stage::Action) {
            if (w == "E" || w == "EVIDENZIA") {
                stage_ = Stage::Highlight;
                return CommandStatus::Continue;
            }
            if (w == "T" || w == "TABELLA") {
                stage_ = Stage::Place;
                return CommandStatus::Continue;
            }
            if (w == "X" || w == "ESCI")
                return CommandStatus::Finished;
        }
        return Command::onKeyword(ctx, w);
    }

    CommandStatus onText(CommandContext& ctx, const std::string& text) override
    {
        if (stage_ == Stage::Filter) {
            options_.filter = trimmed(text);
            stage_ = Stage::Scope;
            return CommandStatus::Continue;
        }
        // Evidenzia: gli inserimenti del blocco restano selezionati.
        const std::string name = trimmed(text);
        std::vector<EntityId> ids = blockReferences(ctx.document, options_, name);
        if (ids.empty()) {
            ctx.message("Nessun inserimento del blocco \"" + name + "\" fra quelli contati.");
            return CommandStatus::Continue;
        }
        ctx.selection = std::move(ids);
        ctx.message(std::to_string(ctx.selection.size()) + " inserimenti di " + name + " selezionati.");
        return CommandStatus::Finished;
    }

    CommandStatus onPoint(CommandContext& ctx, Vec2 p) override
    {
        switch (stage_) {
        case Stage::Corner1:
            corner_ = p;
            stage_ = Stage::Corner2;
            return CommandStatus::Continue;
        case Stage::Corner2: {
            BBox box;
            box.expand(*corner_);
            box.expand(p);
            options_.window = box;
            return count(ctx);
        }
        case Stage::Select:
            picking_.point(ctx, p);
            return CommandStatus::Continue;
        case Stage::Place: {
            auto table = makeBlockCountTable(ctx.document, options_, p, textHeight(ctx), !fromSelection_);
            ctx.document.add(std::move(table));
            ctx.message(fromSelection_ ? "Tabella inserita (conteggio di una selezione: non si aggiorna da sola)."
                                       : "Tabella inserita: si aggiorna all'apertura, al salvataggio, alla stampa e "
                                         "con AGGIORNACONTEGGI.");
            return CommandStatus::Finished;
        }
        default: return Command::onPoint(ctx, p);
        }
    }

    CommandStatus onEnter(CommandContext& ctx) override
    {
        switch (stage_) {
        case Stage::Scope: return count(ctx);
        case Stage::Filter:
            options_.filter.clear();
            stage_ = Stage::Scope;
            return CommandStatus::Continue;
        case Stage::Select:
            picking_.reset();
            if (ctx.selection.empty()) {
                ctx.message("Nessun oggetto selezionato.");
                return CommandStatus::Finished;
            }
            options_.only = ctx.selection;
            fromSelection_ = true;
            ctx.selection.clear();
            return count(ctx);
        case Stage::Highlight:
        case Stage::Action: return CommandStatus::Finished;
        default: return CommandStatus::Continue;
        }
    }

    bool lassoSelect(CommandContext& ctx, const std::vector<Vec2>& polygon, bool crossing) override
    {
        return stage_ == Stage::Select && picking_.lasso(ctx, polygon, crossing);
    }

    void cancel(CommandContext& ctx) override
    {
        if (stage_ == Stage::Select)
            ctx.selection.clear();
    }

    std::vector<std::unique_ptr<Entity>> preview(Vec2 cursor) const override
    {
        std::vector<std::unique_ptr<Entity>> result;
        if (stage_ == Stage::Place && preview_) {
            auto t = std::make_unique<TableEntity>(*preview_);
            t->position = cursor;
            result.push_back(std::move(t));
        }
        return result;
    }

private:
    enum class Stage { Scope, Filter, Corner1, Corner2, Select, Action, Highlight, Place };

    CommandStatus count(CommandContext& ctx)
    {
        const auto rows = countBlocks(ctx.document, options_);
        if (rows.empty()) {
            ctx.message("Nessun blocco da contare.");
            return CommandStatus::Finished;
        }
        constexpr std::size_t kMaxLines = 300;
        for (std::size_t i = 0; i < rows.size() && i < kMaxLines; ++i)
            ctx.message("  " + rows[i].name + (options_.byLayer ? "  [" + rows[i].layer + "]" : std::string()) + ": "
                        + std::to_string(rows[i].count));
        if (rows.size() > kMaxLines)
            ctx.message("  ... e altre " + std::to_string(rows.size() - kMaxLines) + " righe (tutte nella tabella).");
        ctx.message("Totale: " + std::to_string(totalCount(rows)) + " inserimenti, " + std::to_string(rows.size())
                    + (rows.size() == 1 ? " voce." : " voci."));
        preview_ = makeBlockCountTable(ctx.document, options_, {}, textHeight(ctx), false);
        stage_ = Stage::Action;
        return CommandStatus::Continue;
    }

    Stage stage_ = Stage::Scope;
    BlockCountOptions options_;
    bool fromSelection_ = false;
    std::optional<Vec2> corner_;
    Picking picking_;
    std::unique_ptr<TableEntity> preview_;
};

// AGGIORNACONTEGGI: le tabelle del conteggio dei blocchi riprendono i valori di adesso (un passo da annullare).
class RefreshCountsCommand final : public Command {
public:
    std::string prompt() const override { return {}; }
    CommandStatus start(CommandContext& ctx) override
    {
        const int n = refreshBlockCountTables(ctx.document, true);
        ctx.message(n == 0 ? "Tabelle del conteggio già aggiornate."
                           : std::to_string(n) + (n == 1 ? " tabella del conteggio aggiornata." : " tabelle del conteggio aggiornate."));
        return CommandStatus::Finished;
    }
};

// ---------------------------------------------------------------- SCORRILAYER

class LayerWalkCommand final : public Command {
public:
    std::string prompt() const override
    {
        if (askNames_)
            return "Layer da mostrare (nomi separati da virgole, * e ? ammessi):";
        return "Layer mostrat" + std::string(shown_.size() == 1 ? "o" : "i") + ": " + shownText_
               + " [Successivo/Precedente/Nomi/Esci] <Successivo>:";
    }
    bool wantsText() const override { return askNames_; }

    CommandStatus start(CommandContext& ctx) override
    {
        const Document& doc = ctx.document;
        for (int i = 0; i < static_cast<int>(doc.layers().size()); ++i)
            order_.push_back(i);
        std::sort(order_.begin(), order_.end(), [&doc](int a, int b) {
            return upper(doc.layers()[static_cast<std::size_t>(a)].name) < upper(doc.layers()[static_cast<std::size_t>(b)].name);
        });
        const auto it = std::find(order_.begin(), order_.end(), doc.currentLayer());
        position_ = it == order_.end() ? 0 : static_cast<std::size_t>(it - order_.begin());
        ctx.message("SCORRILAYER: si vede un layer alla volta; alla fine (Esci o Esc) i layer tornano come prima.");
        show(ctx, {order_[position_]});
        return CommandStatus::Continue;
    }

    CommandStatus onKeyword(CommandContext& ctx, const std::string& w) override
    {
        if (w == "S" || w == "SUCCESSIVO")
            return step(ctx, 1);
        if (w == "P" || w == "PRECEDENTE")
            return step(ctx, -1);
        if (w == "N" || w == "NOMI") {
            askNames_ = true;
            return CommandStatus::Continue;
        }
        if (w == "E" || w == "ESCI" || w == "X")
            return finish(ctx);
        // Un nome di layer scritto direttamente.
        if (const auto layers = layersMatching(ctx.document, w); !layers.empty()) {
            show(ctx, layers);
            return CommandStatus::Continue;
        }
        return Command::onKeyword(ctx, w);
    }

    CommandStatus onText(CommandContext& ctx, const std::string& text) override
    {
        askNames_ = false;
        const auto layers = layersMatching(ctx.document, text);
        if (layers.empty())
            ctx.message("Nessun layer con questi nomi.");
        else
            show(ctx, layers);
        return CommandStatus::Continue;
    }

    CommandStatus onEnter(CommandContext& ctx) override
    {
        if (askNames_) {
            askNames_ = false;
            return CommandStatus::Continue;
        }
        return step(ctx, 1);
    }

    void cancel(CommandContext& ctx) override
    {
        ctx.document.clearLayerWalk();
        ctx.message("Layer di nuovo come prima.");
    }

private:
    CommandStatus step(CommandContext& ctx, int delta)
    {
        if (order_.empty())
            return finish(ctx);
        const auto n = static_cast<long long>(order_.size());
        position_ = static_cast<std::size_t>(((static_cast<long long>(position_) + delta) % n + n) % n);
        show(ctx, {order_[position_]});
        return CommandStatus::Continue;
    }

    CommandStatus finish(CommandContext& ctx)
    {
        ctx.document.clearLayerWalk();
        ctx.message("Layer di nuovo come prima.");
        return CommandStatus::Finished;
    }

    void show(CommandContext& ctx, std::vector<int> layers)
    {
        Document& doc = ctx.document;
        shown_ = layers;
        if (layers.size() == 1)
            if (const auto it = std::find(order_.begin(), order_.end(), layers.front()); it != order_.end())
                position_ = static_cast<std::size_t>(it - order_.begin());
        doc.setLayerWalk(std::move(layers));
        const LayerUsage usage = layerUsage(doc, shown_);
        shownText_ = layerNames(doc, shown_, 6);
        ctx.message(shownText_ + ": " + std::to_string(usage.objects) + (usage.objects == 1 ? " oggetto" : " oggetti")
                    + (usage.inBlocks > 0 ? " (e " + std::to_string(usage.inBlocks) + " dentro i blocchi)" : "") + ".");
    }

    std::vector<int> order_;   // layer in ordine di nome
    std::size_t position_ = 0;
    std::vector<int> shown_;
    std::string shownText_;
    bool askNames_ = false;
};

// ------------------------------------------------------- UNISCILAYER, ELIMINALAYER

class LayerMergeDeleteCommand final : public Command {
public:
    explicit LayerMergeDeleteCommand(bool merge) : merge_(merge) {}

    std::string prompt() const override
    {
        switch (stage_) {
        case Stage::Sources:
            return merge_ ? "Layer da unire (nomi separati da virgole, * e ? ammessi):"
                          : "Layer da eliminare con i loro oggetti (nomi separati da virgole, * e ? ammessi):";
        case Stage::Target: return "Layer di destinazione:";
        case Stage::Blocks: return "Anche gli oggetti dentro i blocchi? [Sì/No] <Sì>:";
        case Stage::Confirm: return confirmText_ + " Confermi? [Sì/No] <No>:";
        }
        return {};
    }
    bool wantsText() const override { return stage_ == Stage::Sources || stage_ == Stage::Target; }

    CommandStatus onText(CommandContext& ctx, const std::string& text) override
    {
        const Document& doc = ctx.document;
        if (stage_ == Stage::Sources) {
            layers_ = layersMatching(doc, text);
            if (layers_.empty()) {
                ctx.message("Nessun layer con questi nomi.");
                return CommandStatus::Continue;
            }
            ctx.message("Layer scelti: " + layerNames(doc, layers_) + ".");
            stage_ = merge_ ? Stage::Target : Stage::Blocks;
            return CommandStatus::Continue;
        }
        target_ = doc.findLayer(trimmed(text));
        if (target_ < 0) {
            ctx.message("Il layer \"" + trimmed(text) + "\" non esiste (crearlo prima con LAYER).");
            return CommandStatus::Continue;
        }
        std::erase(layers_, target_);
        if (layers_.empty()) {
            ctx.message("Il layer di destinazione è l'unico scelto: niente da unire.");
            return CommandStatus::Finished;
        }
        stage_ = Stage::Blocks;
        return CommandStatus::Continue;
    }

    CommandStatus onKeyword(CommandContext& ctx, const std::string& w) override
    {
        if (stage_ == Stage::Blocks && (isYes(w) || isNo(w))) {
            insideBlocks_ = isYes(w);
            return afterBlocks(ctx);
        }
        if (stage_ == Stage::Confirm && (isYes(w) || isNo(w))) {
            if (isNo(w)) {
                ctx.message("Nessun layer eliminato.");
                return CommandStatus::Finished;
            }
            return run(ctx);
        }
        return Command::onKeyword(ctx, w);
    }

    CommandStatus onEnter(CommandContext& ctx) override
    {
        if (stage_ == Stage::Blocks)
            return afterBlocks(ctx);
        if (stage_ == Stage::Confirm) {
            ctx.message("Nessun layer eliminato.");
            return CommandStatus::Finished;
        }
        return CommandStatus::Finished;
    }

private:
    enum class Stage { Sources, Target, Blocks, Confirm };

    CommandStatus afterBlocks(CommandContext& ctx)
    {
        if (merge_)
            return run(ctx);
        // Eliminazione: prima si dice quanti oggetti se ne vanno.
        std::vector<int> deletable;
        for (int l : layers_)
            if (l != 0)
                deletable.push_back(l);
        if (deletable.empty()) {
            ctx.message("Il layer 0 non si può eliminare.");
            return CommandStatus::Finished;
        }
        layers_ = deletable;
        const LayerUsage usage = layerUsage(ctx.document, layers_);
        confirmText_ = "Layer " + layerNames(ctx.document, layers_) + ": si eliminano " + std::to_string(usage.objects)
                       + (usage.objects == 1 ? " oggetto" : " oggetti") + " del disegno";
        if (insideBlocks_)
            confirmText_ += " e " + std::to_string(usage.inBlocks) + " dentro i blocchi.";
        else
            confirmText_ += (usage.inBlocks > 0 ? " (i layer usati dentro i blocchi restano)." : ".");
        stage_ = Stage::Confirm;
        return CommandStatus::Continue;
    }

    CommandStatus run(CommandContext& ctx)
    {
        Document& doc = ctx.document;
        const std::string targetName = merge_ ? doc.layers()[static_cast<std::size_t>(target_)].name : std::string();
        const LayerToolResult r = merge_ ? mergeLayers(doc, layers_, target_, insideBlocks_)
                                         : deleteLayers(doc, layers_, insideBlocks_);
        if (!r.ok) {
            ctx.message(r.error);
            return CommandStatus::Finished;
        }
        ctx.selection.clear();
        const std::string objects = std::to_string(r.objects) + (r.objects == 1 ? " oggetto " : " oggetti ");
        std::string text = merge_ ? objects + (r.objects == 1 ? "spostato su " : "spostati su ") + targetName
                                  : objects + (r.objects == 1 ? "eliminato" : "eliminati");
        if (r.blockObjects > 0)
            text += " (e " + std::to_string(r.blockObjects) + " dentro i blocchi)";
        text += ".";
        if (!r.removedLayers.empty())
            text += " Layer eliminati: " + join(r.removedLayers) + ".";
        if (!r.keptLayers.empty())
            text += " Restano perché usati dentro i blocchi: " + join(r.keptLayers) + ".";
        ctx.message(text);
        return CommandStatus::Finished;
    }

    bool merge_;
    Stage stage_ = Stage::Sources;
    std::vector<int> layers_;
    int target_ = -1;
    bool insideBlocks_ = true;
    std::string confirmText_;
};

// ---------------------------------------------------------------- COPIASULAYER

class CopyToLayerCommand final : public SelectingCommand {
public:
    bool wantsText() const override { return selected_; }

protected:
    CommandStatus onSelected(CommandContext& ctx) override
    {
        ids_ = ctx.selection;
        selected_ = true;
        return CommandStatus::Continue;
    }
    std::string actionPrompt() const override { return "Layer di destinazione (nome, o clic su un oggetto del layer):"; }

    CommandStatus actionPoint(CommandContext& ctx, Vec2 p) override
    {
        const Entity* e = ctx.document.pick(p, ctx.pickTolerance);
        if (!e) {
            ctx.message("Nessun oggetto trovato.");
            return CommandStatus::Continue;
        }
        return copy(ctx, e->layer() < 0 ? 0 : e->layer());
    }

    CommandStatus actionEnter(CommandContext& ctx) override
    {
        ctx.selection.clear();
        return CommandStatus::Finished;
    }

public:
    CommandStatus onText(CommandContext& ctx, const std::string& text) override
    {
        const std::string name = trimmed(text);
        if (name.empty())
            return actionEnter(ctx);
        int layer = ctx.document.findLayer(name);
        if (layer < 0) {   // layer nuovo con le proprietà di quello corrente (un solo Annulla con le copie)
            Layer l = ctx.document.layers()[static_cast<std::size_t>(ctx.document.currentLayer())];
            l.name = name;
            l.visible = true;
            l.frozen = false;
            l.locked = false;
            layer = ctx.document.addLayer(l);
            ctx.message("Creato il layer " + name + ".");
        }
        return copy(ctx, layer);
    }

private:
    CommandStatus copy(CommandContext& ctx, int layer)
    {
        const auto copies = copyToLayer(ctx.document, ids_, layer);
        ctx.selection.clear();
        ctx.message(std::to_string(copies.size()) + (copies.size() == 1 ? " oggetto copiato" : " oggetti copiati")
                    + " sul layer " + ctx.document.layers()[static_cast<std::size_t>(layer)].name + ".");
        return CommandStatus::Finished;
    }

    std::vector<EntityId> ids_;
    bool selected_ = false;
};

// -------------------------------------------------------------- IMPOSTADALAYER

class ByLayerCommand final : public SelectingCommand {
protected:
    CommandStatus onSelected(CommandContext& ctx) override
    {
        ids_ = ctx.selection;
        return CommandStatus::Continue;
    }
    std::string actionPrompt() const override { return "Anche gli oggetti dentro i blocchi? [Sì/No] <No>:"; }
    CommandStatus actionKeyword(CommandContext& ctx, const std::string& w) override
    {
        if (isYes(w))
            return run(ctx, true);
        if (isNo(w))
            return run(ctx, false);
        return Command::onKeyword(ctx, w);
    }
    CommandStatus actionEnter(CommandContext& ctx) override { return run(ctx, false); }

private:
    CommandStatus run(CommandContext& ctx, bool blocks)
    {
        const ByLayerResult r = setByLayer(ctx.document, ids_, blocks);
        ctx.selection.clear();
        std::string text = "Colore, tipo e spessore di linea DaLayer: " + std::to_string(r.objects)
                           + (r.objects == 1 ? " oggetto cambiato" : " oggetti cambiati");
        if (blocks)
            text += ", " + std::to_string(r.blockObjects) + " dentro " + std::to_string(r.blocks)
                    + (r.blocks == 1 ? " blocco" : " blocchi");
        ctx.message(text + ".");
        return CommandStatus::Finished;
    }

    std::vector<EntityId> ids_;
};

// ---------------------------------------------------------------- BLOCCOSUFILE

class BlockToFileCommand final : public Command {
public:
    std::string prompt() const override
    {
        switch (stage_) {
        case Stage::Name: return "Nome del blocco da salvare, oppure Invio per scegliere gli oggetti:";
        case Stage::Select: return "Oggetti da salvare o [Tutto/Ultimo/Precedente] (Invio per finire):";
        case Stage::Base: return "Punto base <0,0>:";
        case Stage::File: return "File da creare (.dxf o .dwg; Invio = scegli con la finestra):";
        }
        return {};
    }
    bool wantsText() const override { return stage_ == Stage::Name || stage_ == Stage::File; }
    bool wantsSelection() const override { return stage_ == Stage::Select; }
    std::optional<Vec2> selectionCorner() const override
    {
        return stage_ == Stage::Select ? picking_.corner() : std::nullopt;
    }

    CommandStatus start(CommandContext& ctx) override
    {
        if (!ctx.selection.empty()) {
            ids_ = ctx.selection;
            ctx.selection.clear();
            stage_ = Stage::Base;
        }
        return CommandStatus::Continue;
    }

    CommandStatus onText(CommandContext& ctx, const std::string& text) override
    {
        if (stage_ == Stage::File)
            return save(ctx, trimmed(text));
        const std::string name = trimmed(text);
        if (upper(name) == "O" || upper(name) == "OGGETTI") {
            stage_ = Stage::Select;
            return CommandStatus::Continue;
        }
        const auto b = ctx.document.findBlock(name);
        if (!b || b->isXref() || name.empty() || name[0] == '*') {
            ctx.message("Il blocco \"" + name + "\" non c'è (o è un riferimento esterno).");
            return CommandStatus::Continue;
        }
        block_ = b->name;
        stage_ = Stage::File;
        return CommandStatus::Continue;
    }

    CommandStatus onKeyword(CommandContext& ctx, const std::string& w) override
    {
        if (stage_ == Stage::Select && picking_.keyword(ctx, w))
            return CommandStatus::Continue;
        return Command::onKeyword(ctx, w);
    }

    CommandStatus onPoint(CommandContext& ctx, Vec2 p) override
    {
        if (stage_ == Stage::Select) {
            picking_.point(ctx, p);
            return CommandStatus::Continue;
        }
        if (stage_ == Stage::Base) {
            base_ = p;
            stage_ = Stage::File;
            return CommandStatus::Continue;
        }
        return Command::onPoint(ctx, p);
    }

    bool lassoSelect(CommandContext& ctx, const std::vector<Vec2>& polygon, bool crossing) override
    {
        return stage_ == Stage::Select && picking_.lasso(ctx, polygon, crossing);
    }

    CommandStatus onEnter(CommandContext& ctx) override
    {
        switch (stage_) {
        case Stage::Name:
            stage_ = Stage::Select;
            return CommandStatus::Continue;
        case Stage::Select:
            picking_.reset();
            if (ctx.selection.empty()) {
                ctx.message("Nessun oggetto selezionato.");
                return CommandStatus::Finished;
            }
            ids_ = ctx.selection;
            ctx.selection.clear();
            stage_ = Stage::Base;
            return CommandStatus::Continue;
        case Stage::Base:
            stage_ = Stage::File;
            return CommandStatus::Continue;
        case Stage::File: return save(ctx, {});
        }
        return CommandStatus::Finished;
    }

    void cancel(CommandContext& ctx) override
    {
        if (stage_ == Stage::Select)
            ctx.selection.clear();
    }

private:
    enum class Stage { Name, Select, Base, File };

    CommandStatus save(CommandContext& ctx, const std::string& path)
    {
        Document out;
        std::string error;
        if (!block_.empty()) {
            if (!extractBlock(ctx.document, block_, out, &error)) {
                ctx.message(error);
                return CommandStatus::Finished;
            }
        } else if (extractObjects(ctx.document, ids_, base_, out) == 0) {
            ctx.message("Nessun oggetto da salvare.");
            return CommandStatus::Finished;
        }
        if (!ctx.saveDocument) {
            ctx.message("Salvataggio su file non disponibile qui.");
            return CommandStatus::Finished;
        }
        ctx.message(ctx.saveDocument(out, path));
        return CommandStatus::Finished;
    }

    Stage stage_ = Stage::Name;
    std::string block_;
    std::vector<EntityId> ids_;
    Vec2 base_{0.0, 0.0};
    Picking picking_;
};

// ---------------------------------------------------------------- SPOSTASPAZIO

class ChangeSpaceCommand final : public SelectingCommand {
protected:
    CommandStatus onSelected(CommandContext& ctx) override
    {
        Document& doc = ctx.document;
        ids_ = ctx.selection;
        if (doc.activeSpace() == 0) {
            // Modello attraverso una finestra del layout: gli oggetti vanno sul foglio.
            const EntityId vpId = ctx.activeViewport ? ctx.activeViewport() : 0;
            const Entity* vp = vpId ? doc.find(vpId) : nullptr;
            if (!vp || vp->type() != EntityType::Viewport) {
                ctx.selection.clear();
                ctx.message("Per portare oggetti dal modello al layout lavorare dentro la finestra del layout "
                            "(doppio clic nella finestra), poi SPOSTASPAZIO.");
                return CommandStatus::Finished;
            }
            return toLayout(ctx, static_cast<const ViewportEntity&>(*vp));
        }
        // Dal foglio al modello: la finestra, se il layout ne ha una sola, altrimenti si sceglie.
        const ViewportEntity* only = nullptr;
        int count = 0;
        for (const auto& e : doc.entities())
            if (e->type() == EntityType::Viewport && e->space() == doc.activeSpace()) {
                only = static_cast<const ViewportEntity*>(e.get());
                ++count;
            }
        if (count == 0) {
            ctx.selection.clear();
            ctx.message("Il layout non ha finestre sul modello (MVIEW per crearne una).");
            return CommandStatus::Finished;
        }
        if (count == 1)
            return toModel(ctx, *only);
        return CommandStatus::Continue;
    }
    std::string actionPrompt() const override { return "Clic nella finestra attraverso cui passare al modello:"; }

    CommandStatus actionPoint(CommandContext& ctx, Vec2 p) override
    {
        for (const auto& e : ctx.document.entities())
            if (e->type() == EntityType::Viewport && e->space() == ctx.document.activeSpace()
                && static_cast<const ViewportEntity&>(*e).containsPaperPoint(p))
                return toModel(ctx, static_cast<const ViewportEntity&>(*e));
        ctx.message("Nessuna finestra qui.");
        return CommandStatus::Continue;
    }

private:
    CommandStatus toModel(CommandContext& ctx, const ViewportEntity& vp)
    {
        const ViewportEntity copy = vp;   // la finestra resta, ma il documento cambia sotto
        const int n = moveToModel(ctx.document, ids_, copy);
        ctx.selection.clear();
        ctx.message(std::to_string(n) + (n == 1 ? " oggetto spostato" : " oggetti spostati")
                    + " nel modello (scala della finestra " + fmt(copy.scale()) + ").");
        return CommandStatus::Finished;
    }

    CommandStatus toLayout(CommandContext& ctx, const ViewportEntity& vp)
    {
        const ViewportEntity copy = vp;
        const int n = moveToLayout(ctx.document, ids_, copy);
        ctx.selection.clear();
        ctx.message(std::to_string(n) + (n == 1 ? " oggetto spostato" : " oggetti spostati")
                    + " sul foglio (scala della finestra " + fmt(copy.scale()) + ").");
        return CommandStatus::Finished;
    }

    std::vector<EntityId> ids_;
};

} // namespace

void registerToolCommands(CommandManager& manager)
{
    manager.add("CONTABLOCCHI", {"CONTEGGIOBLOCCHI", "CONTAB"}, [] { return std::make_unique<BlockCountCommand>(); });
    manager.add("AGGIORNACONTEGGI", {"AGGCONTEGGI"}, [] { return std::make_unique<RefreshCountsCommand>(); });
    manager.add("SCORRILAYER", {"SCORRILA", "GIROLAYER"}, [] { return std::make_unique<LayerWalkCommand>(); });
    manager.add("UNISCILAYER", {"UNISCILA", "FONDILAYER"}, [] { return std::make_unique<LayerMergeDeleteCommand>(true); });
    manager.add("ELIMINALAYER", {"ELIMINALA", "CANCELLALAYER"}, [] { return std::make_unique<LayerMergeDeleteCommand>(false); });
    manager.add("COPIASULAYER", {"COPIALA", "COPIALAYER"}, [] { return std::make_unique<CopyToLayerCommand>(); });
    manager.add("IMPOSTADALAYER", {"PROPDALAYER", "TUTTODALAYER"}, [] { return std::make_unique<ByLayerCommand>(); });
    manager.add("BLOCCOSUFILE", {"ESPORTABLOCCO", "BSUFILE"}, [] { return std::make_unique<BlockToFileCommand>(); });
    manager.add("SPOSTASPAZIO", {"CAMBIASPAZIO", "SPAZIOOGG"}, [] { return std::make_unique<ChangeSpaceCommand>(); });
}

} // namespace cartesio
