// Strumenti delle quote: SPAZIAQUOTE (linee di quota a passo costante), INTERROMPIQUOTE (vuoti dove altri oggetti
// attraversano la quota), QUOTAARCO (lunghezza di un arco), ZIGZAGQUOTA (linea di quota spezzata).
#include "core/commands/CommandManager.h"

#include "core/DimensionTools.h"

#include <cctype>
#include <locale>
#include <sstream>

namespace cartesio {

namespace {

std::string upper(const std::string& word)
{
    std::string w;
    for (char c : word)
        w += static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return w;
}

std::string number(double v)
{
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out.precision(6);
    out << v;
    return out.str();
}

const DimensionEntity* linearDimension(const Entity* e)
{
    if (!e || e->type() != EntityType::Dimension)
        return nullptr;
    const auto* d = static_cast<const DimensionEntity*>(e);
    return d->kind == DimensionEntity::Linear || d->kind == DimensionEntity::Aligned ? d : nullptr;
}

// Copia da modificare: la grafica si ricalcola (il blocco letto dal file non vale più).
std::unique_ptr<DimensionEntity> editable(const DimensionEntity& d)
{
    auto copy = std::make_unique<DimensionEntity>(d);
    copy->block.reset();
    copy->blockName.clear();
    return copy;
}

// ------------------------------------------------------------- SPAZIAQUOTE

// Una quota di base, poi le quote parallele: le loro linee di quota si mettono a distanza costante dalla base
// (distanza scritta, oppure Auto: due volte l'altezza del testo della base; 0 = tutte allineate alla base).
class SpaceDimensionsCommand final : public Command {
public:
    std::string prompt() const override
    {
        switch (stage_) {
        case Stage::Base: return "Quota di base (lineare o allineata):";
        case Stage::Others: return "Quote da distanziare (Invio per finire):";
        case Stage::Distance: return "Distanza fra le linee di quota o [Auto] <Auto>:";
        }
        return {};
    }
    bool wantsSelection() const override { return stage_ != Stage::Distance; }
    std::optional<Vec2> selectionCorner() const override { return stage_ == Stage::Others ? picker_.corner() : std::nullopt; }

    CommandStatus onPoint(CommandContext& ctx, Vec2 p) override
    {
        if (stage_ == Stage::Base) {
            const DimensionEntity* d = linearDimension(ctx.document.pick(p, ctx.pickTolerance));
            if (!d) {
                ctx.message("Scegli una quota lineare o allineata.");
                return CommandStatus::Continue;
            }
            base_ = d->id();
            ctx.selection.clear();
            stage_ = Stage::Others;
            return CommandStatus::Continue;
        }
        if (stage_ == Stage::Others) {
            const int found = picker_.click(ctx, p);
            if (found >= 0)
                ctx.message(std::to_string(found) + " trovati, " + std::to_string(ctx.selection.size()) + " in totale.");
            return CommandStatus::Continue;
        }
        return Command::onPoint(ctx, p);
    }

    bool lassoSelect(CommandContext& ctx, const std::vector<Vec2>& polygon, bool crossing) override
    {
        if (stage_ != Stage::Others)
            return false;
        picker_.lasso(ctx, polygon, crossing);
        return true;
    }

    CommandStatus onEnter(CommandContext& ctx) override
    {
        if (stage_ == Stage::Base)
            return CommandStatus::Finished;
        if (stage_ == Stage::Others) {
            others_ = ctx.selection;
            ctx.selection.clear();
            if (others_.empty())
                return CommandStatus::Finished;
            stage_ = Stage::Distance;
            return CommandStatus::Continue;
        }
        return apply(ctx, std::nullopt);
    }

    CommandStatus onValue(CommandContext& ctx, double v) override
    {
        if (stage_ != Stage::Distance)
            return Command::onValue(ctx, v);
        if (v < 0.0) {
            ctx.message("La distanza non può essere negativa.");
            return CommandStatus::Continue;
        }
        return apply(ctx, v);
    }

    CommandStatus onKeyword(CommandContext& ctx, const std::string& word) override
    {
        const std::string w = upper(word);
        if (stage_ == Stage::Distance && (w == "A" || w == "AUTO"))
            return apply(ctx, std::nullopt);
        if (stage_ == Stage::Others && selectionKeyword(ctx, word, false) >= 0)
            return CommandStatus::Continue;
        return Command::onKeyword(ctx, word);
    }

    void cancel(CommandContext& ctx) override
    {
        picker_.reset();
        ctx.selection.clear();
    }

private:
    enum class Stage { Base, Others, Distance };

    CommandStatus apply(CommandContext& ctx, std::optional<double> distance)
    {
        const DimensionEntity* base = linearDimension(ctx.document.find(base_));
        if (!base)
            return CommandStatus::Finished;
        const double s = base->style.scale > 0.0 ? base->style.scale : 1.0;
        const double step = distance ? *distance : 2.0 * base->style.textHeight * s;
        std::vector<std::unique_ptr<DimensionEntity>> copies;
        std::vector<DimensionEntity*> dims;
        for (EntityId id : others_) {
            const Entity* e = ctx.document.find(id);
            if (id == base_ || !e || e->type() != EntityType::Dimension)
                continue;
            copies.push_back(editable(static_cast<const DimensionEntity&>(*e)));
            dims.push_back(copies.back().get());
        }
        const auto moved = quote::spaceDimensions(*base, dims, step);
        std::vector<std::unique_ptr<Entity>> added;
        std::vector<EntityId> removed;
        for (std::size_t i = 0; i < copies.size(); ++i)
            if (moved[i]) {
                removed.push_back(copies[i]->id());
                added.push_back(std::move(copies[i]));
            }
        const std::size_t skipped = copies.size() - removed.size();
        ctx.message(std::to_string(removed.size()) + " quote distanziate di " + number(step) + "."
                    + (skipped ? " " + std::to_string(skipped) + " non parallele alla base o non lineari: lasciate come sono." : ""));
        if (!removed.empty())
            ctx.document.commit(std::move(added), removed);
        ctx.selection.clear();
        return CommandStatus::Finished;
    }

    Stage stage_ = Stage::Base;
    EntityId base_ = 0;
    std::vector<EntityId> others_;
    SelectionPicker picker_;
};

// --------------------------------------------------------- INTERROMPIQUOTE

// Quote selezionate: linee di estensione e di quota interrotte dove altri oggetti le attraversano (ampiezza scritta
// o, con Invio, una volta e mezza l'altezza del testo dello stile), oppure Rimuovi. I tagli restano aggiornati
// quando la quota o gli oggetti vicini cambiano.
class BreakDimensionsCommand final : public SelectingCommand {
protected:
    CommandStatus onSelected(CommandContext& ctx) override
    {
        dims_.clear();
        for (EntityId id : ctx.selection)
            if (const Entity* e = ctx.document.find(id); e && e->type() == EntityType::Dimension)
                dims_.push_back(id);
        ctx.selection.clear();
        if (dims_.empty()) {
            ctx.message("Nessuna quota fra gli oggetti scelti.");
            return CommandStatus::Finished;
        }
        const auto& first = static_cast<const DimensionEntity&>(*ctx.document.find(dims_.front()));
        proposed_ = quote::defaultBreakSize(first.style.textHeight);
        return CommandStatus::Continue;
    }

    std::string actionPrompt() const override
    {
        return "Ampiezza delle interruzioni o [Rimuovi] <" + number(proposed_) + ">:";
    }

    CommandStatus actionValue(CommandContext& ctx, double v) override
    {
        if (!(v > 0.0)) {
            ctx.message("L'ampiezza deve essere maggiore di zero (Rimuovi per togliere le interruzioni).");
            return CommandStatus::Continue;
        }
        return apply(ctx, v);
    }

    CommandStatus actionEnter(CommandContext& ctx) override { return apply(ctx, std::nullopt); }

    CommandStatus actionKeyword(CommandContext& ctx, const std::string& word) override
    {
        const std::string w = upper(word);
        if (w == "R" || w == "RIMUOVI")
            return apply(ctx, 0.0);
        return Command::onKeyword(ctx, word);
    }

private:
    // size: nullopt = quella dello stile di ogni quota, 0 = togli le interruzioni.
    CommandStatus apply(CommandContext& ctx, std::optional<double> size)
    {
        std::vector<std::unique_ptr<Entity>> added;
        for (EntityId id : dims_) {
            const Entity* e = ctx.document.find(id);
            if (!e)
                continue;
            auto copy = editable(static_cast<const DimensionEntity&>(*e));
            copy->breakSize = size ? *size : quote::defaultBreakSize(copy->style.textHeight);
            copy->breakPoints.clear();   // Document::commit li trova sugli oggetti del disegno
            added.push_back(std::move(copy));
        }
        ctx.document.commit(std::move(added), dims_);
        std::size_t cuts = 0;
        for (EntityId id : dims_)
            if (const Entity* e = ctx.document.find(id))
                cuts += static_cast<const DimensionEntity&>(*e).breakPoints.size();
        if (size && *size == 0.0)
            ctx.message("Interruzioni tolte da " + std::to_string(dims_.size()) + " quote.");
        else
            ctx.message(std::to_string(dims_.size()) + " quote, " + std::to_string(cuts) + " interruzioni.");
        return CommandStatus::Finished;
    }

    std::vector<EntityId> dims_;
    double proposed_ = 3.75;
};

// --------------------------------------------------------------- QUOTAARCO

// Lunghezza di un arco (o del tratto curvo di una polilinea): arco di quota concentrico dove si indica, linee di
// estensione radiali, testo con il simbolo dell'arco.
class ArcLengthDimCommand final : public Command {
public:
    CommandStatus start(CommandContext& ctx) override
    {
        style_ = ctx.document.dimStyleForNew();
        return CommandStatus::Continue;
    }

    std::string prompt() const override
    {
        return arc_ ? "Posizione dell'arco di quota:" : "Arco o tratto curvo di polilinea:";
    }
    bool wantsSelection() const override { return !arc_; }

    CommandStatus onPoint(CommandContext& ctx, Vec2 p) override
    {
        if (!arc_) {
            const Entity* e = ctx.document.pick(p, ctx.pickTolerance);
            if (e && (e->type() == EntityType::Arc || e->type() == EntityType::Polyline))
                arc_ = quote::nearestArc(e->prims(), p, 2.0 * ctx.pickTolerance + 1e-9);
            if (!arc_)
                ctx.message(e && e->type() == EntityType::Polyline ? "Il tratto indicato è diritto: scegli un tratto curvo."
                                                                   : "Scegli un arco o un tratto curvo di polilinea.");
            return CommandStatus::Continue;
        }
        if (distance(p, arc_->center) <= 0.0)
            return CommandStatus::Continue;
        auto dim = make(p);
        ctx.message("Testo di quota = " + dim->displayText());
        ctx.document.prepareAnnotation(*dim);
        ctx.document.add(std::move(dim));
        return CommandStatus::Finished;
    }

    std::vector<std::unique_ptr<Entity>> preview(Vec2 cursor) const override
    {
        std::vector<std::unique_ptr<Entity>> out;
        if (arc_ && distance(cursor, arc_->center) > 0.0)
            out.push_back(make(cursor));
        return out;
    }

private:
    std::unique_ptr<DimensionEntity> make(Vec2 location) const
    {
        auto dim = std::make_unique<DimensionEntity>();
        dim->style = style_;
        dim->kind = DimensionEntity::ArcLength;
        dim->curvePoint = arc_->center;
        dim->p1 = arc_->startPoint();
        dim->p2 = arc_->endPoint();
        dim->dimLine = location;
        dim->textPos = location;
        return dim;
    }

    DimStyle style_;
    std::optional<quote::ArcSpan> arc_;
};

// ------------------------------------------------------------- ZIGZAGQUOTA

// Linea di quota spezzata: il simbolo a zig-zag dice che la distanza è disegnata accorciata. Si indica dove metterlo
// sulla linea di quota, oppure Rimuovi.
class JogDimensionCommand final : public Command {
public:
    std::string prompt() const override
    {
        return dim_ ? "Posizione del simbolo sulla linea di quota o [Rimuovi]:" : "Quota lineare o allineata:";
    }
    bool wantsSelection() const override { return dim_ == 0; }

    CommandStatus start(CommandContext& ctx) override
    {
        if (ctx.selection.size() == 1)
            if (const DimensionEntity* d = linearDimension(ctx.document.find(ctx.selection.front())))
                choose(*d);
        return CommandStatus::Continue;
    }

    CommandStatus onPoint(CommandContext& ctx, Vec2 p) override
    {
        if (!dim_) {
            const DimensionEntity* d = linearDimension(ctx.document.pick(p, ctx.pickTolerance));
            if (!d) {
                ctx.message("Scegli una quota lineare o allineata.");
                return CommandStatus::Continue;
            }
            choose(*d);
            ctx.selection = {dim_};
            return CommandStatus::Continue;
        }
        return change(ctx, p);
    }

    CommandStatus onKeyword(CommandContext& ctx, const std::string& word) override
    {
        const std::string w = upper(word);
        if (dim_ && (w == "R" || w == "RIMUOVI"))
            return change(ctx, std::nullopt);
        return Command::onKeyword(ctx, word);
    }

    std::vector<std::unique_ptr<Entity>> preview(Vec2 cursor) const override
    {
        std::vector<std::unique_ptr<Entity>> out;
        if (current_)
            out.push_back(jogged(*current_, cursor));
        return out;
    }

    void cancel(CommandContext& ctx) override { ctx.selection.clear(); }

private:
    static std::unique_ptr<DimensionEntity> jogged(const DimensionEntity& d, Vec2 at)
    {
        auto copy = editable(d);
        const auto [q1, q2] = copy->dimensionLineEnds();
        copy->jogAt = quote::fractionAlong(q1, q2, at);
        return copy;
    }

    CommandStatus change(CommandContext& ctx, std::optional<Vec2> at)
    {
        const DimensionEntity* d = linearDimension(ctx.document.find(dim_));
        if (!d)
            return CommandStatus::Finished;
        std::unique_ptr<DimensionEntity> copy = at ? jogged(*d, *at) : editable(*d);
        if (!at)
            copy->jogAt.reset();
        std::vector<std::unique_ptr<Entity>> added;
        added.push_back(std::move(copy));
        ctx.document.commit(std::move(added), {dim_});
        ctx.selection.clear();
        return CommandStatus::Finished;
    }

    // La quota scelta (l'anteprima la disegna con il simbolo sotto il cursore).
    void choose(const DimensionEntity& d)
    {
        dim_ = d.id();
        current_ = std::make_unique<DimensionEntity>(d);
    }

    EntityId dim_ = 0;
    std::unique_ptr<DimensionEntity> current_;
};

} // namespace

void registerQuoteCommands(CommandManager& manager)
{
    manager.add("SPAZIAQUOTE", {"SPAZIAQ"}, [] { return std::make_unique<SpaceDimensionsCommand>(); });
    manager.add("INTERROMPIQUOTE", {"INTERQ"}, [] { return std::make_unique<BreakDimensionsCommand>(); });
    manager.add("QUOTAARCO", {"QARCO"}, [] { return std::make_unique<ArcLengthDimCommand>(); });
    manager.add("ZIGZAGQUOTA", {"ZIGQ"}, [] { return std::make_unique<JogDimensionCommand>(); });
}

} // namespace cartesio
