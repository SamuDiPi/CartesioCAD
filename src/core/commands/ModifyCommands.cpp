#include <cctype>
#include <optional>
// Comandi di modifica: ERASE, MOVE, COPY, OFFSET, TRIM (anche dei tratteggi), RITAGLIACONTORNO.
#include "core/commands/CommandManager.h"

#include "core/DrawTools.h"
#include "core/Geometry.h"

#include <algorithm>

#include <locale>
#include <sstream>

namespace cartesio {

namespace {

std::string formatNumber(double v)
{
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out.precision(10);
    out << v;
    return out.str();
}

// ------------------------------------------------------------------ ERASE

class EraseCommand final : public SelectingCommand {
protected:
    CommandStatus onSelected(CommandContext& ctx) override
    {
        const auto count = ctx.selection.size();
        ctx.document.erase(ctx.selection);
        ctx.selection.clear();
        ctx.message(std::to_string(count) + (count == 1 ? " oggetto cancellato." : " oggetti cancellati."));
        return CommandStatus::Finished;
    }
};

// ----------------------------------------------------------- MOVE / COPY

// Sposta o copia la selezione da un punto base a un secondo punto.
// COPY continua a chiedere punti finché non si preme Invio (copie multiple).
class DisplaceCommand final : public SelectingCommand {
public:
    explicit DisplaceCommand(bool copy) : copy_(copy) {}

protected:
    CommandStatus onSelected(CommandContext& ctx) override
    {
        ids_ = ctx.selection;
        return CommandStatus::Continue;
    }

    std::string actionPrompt() const override
    {
        if (!base_)
            return "Punto base:";
        return copy_ ? "Secondo punto (Invio per finire):" : "Secondo punto:";
    }

    CommandStatus actionPoint(CommandContext& ctx, Vec2 p) override
    {
        if (!base_) {
            base_ = p;
            ctx.lastPoint = p;
            snapshot(ctx);
            return CommandStatus::Continue;
        }
        return displace(ctx, p);
    }

    // Distanza diretta nella direzione del cursore.
    CommandStatus actionValue(CommandContext& ctx, double v) override
    {
        if (!base_) {
            ctx.message("Indica un punto.");
            return CommandStatus::Continue;
        }
        const Vec2 dir = ctx.cursor - *base_;
        const double len = dir.length();
        if (len < 1e-12) {
            ctx.message("Muovi il cursore verso la direzione voluta.");
            return CommandStatus::Continue;
        }
        return displace(ctx, *base_ + dir * (v / len));
    }

    CommandStatus actionEnter(CommandContext& ctx) override
    {
        ctx.selection.clear();
        return CommandStatus::Finished;
    }

    std::vector<std::unique_ptr<Entity>> actionPreview(Vec2 cursor) const override
    {
        std::vector<std::unique_ptr<Entity>> result;
        if (!base_)
            return result;
        const Vec2 delta = cursor - *base_;
        for (const auto& e : originals_) {
            auto moved = e->clone();
            moved->translate(delta);
            result.push_back(std::move(moved));
        }
        result.push_back(std::make_unique<LineEntity>(*base_, cursor));
        return result;
    }

    std::optional<Vec2> actionBasePoint() const override { return base_; }

private:
    // Copia degli oggetti selezionati, usata per le anteprime.
    void snapshot(CommandContext& ctx)
    {
        originals_.clear();
        for (EntityId id : ids_)
            if (const Entity* e = ctx.document.find(id))
                originals_.push_back(e->clone());
    }

    CommandStatus displace(CommandContext& ctx, Vec2 target)
    {
        const Vec2 delta = target - *base_;
        std::vector<std::unique_ptr<Entity>> added;
        for (const auto& e : originals_) {
            auto moved = e->clone();
            moved->translate(delta);
            if (copy_)
                moved->setId(0);   // nuovo oggetto, stesso layer
            added.push_back(std::move(moved));
        }
        ctx.lastPoint = target;

        if (copy_) {
            ctx.document.commit(std::move(added));
            return CommandStatus::Continue;
        }
        ctx.document.commit(std::move(added), ids_);
        ctx.selection.clear();
        return CommandStatus::Finished;
    }

    bool copy_;
    std::vector<EntityId> ids_;
    std::vector<std::unique_ptr<Entity>> originals_;
    std::optional<Vec2> base_;
};

// ----------------------------------------------------------------- OFFSET

std::optional<double> gLastOffset;   // si ricorda l'ultima distanza usata

class OffsetCommand final : public Command {
public:
    std::string prompt() const override
    {
        switch (stage_) {
        case Stage::Distance:
            if (firstPoint_)
                return "Secondo punto:";
            return "Distanza della copia parallela"
                + (gLastOffset ? " <" + formatNumber(*gLastOffset) + ">" : std::string{}) + ":";
        case Stage::Object:
            return "Oggetto da copiare in parallelo (Invio per finire):";
        case Stage::Side:
            return "Lato verso cui fare la copia parallela:";
        }
        return {};
    }

    CommandStatus onValue(CommandContext& ctx, double v) override
    {
        if (stage_ != Stage::Distance)
            return Command::onValue(ctx, v);
        return setDistance(ctx, v);
    }

    CommandStatus onPoint(CommandContext& ctx, Vec2 p) override
    {
        switch (stage_) {
        case Stage::Distance:
            // La distanza si può dare anche indicando due punti.
            if (!firstPoint_) {
                firstPoint_ = p;
                ctx.lastPoint = p;
                return CommandStatus::Continue;
            }
            return setDistance(ctx, distance(*firstPoint_, p));

        case Stage::Object: {
            const Entity* e = ctx.document.pick(p, ctx.pickTolerance);
            if (!e) {
                ctx.message("Nessun oggetto trovato.");
                return CommandStatus::Continue;
            }
            target_ = e->clone();
            ctx.selection = {e->id()};
            stage_ = Stage::Side;
            return CommandStatus::Continue;
        }

        case Stage::Side: {
            auto result = offsetEntity(*target_, distance_, p);
            if (!result)
                ctx.message("Impossibile eseguire l'offset da questo lato a questa distanza.");
            else
                ctx.document.add(std::move(result));
            ctx.selection.clear();
            stage_ = Stage::Object;
            return CommandStatus::Continue;
        }
        }
        return CommandStatus::Continue;
    }

    CommandStatus onEnter(CommandContext& ctx) override
    {
        switch (stage_) {
        case Stage::Distance:
            if (gLastOffset && !firstPoint_)
                return setDistance(ctx, *gLastOffset);
            return CommandStatus::Finished;
        case Stage::Side:
            ctx.selection.clear();
            stage_ = Stage::Object;
            return CommandStatus::Continue;
        case Stage::Object:
            break;
        }
        return CommandStatus::Finished;
    }

    void cancel(CommandContext& ctx) override { ctx.selection.clear(); }

    std::vector<std::unique_ptr<Entity>> preview(Vec2 cursor) const override
    {
        std::vector<std::unique_ptr<Entity>> result;
        if (stage_ == Stage::Side) {
            if (auto e = offsetEntity(*target_, distance_, cursor))
                result.push_back(std::move(e));
        } else if (stage_ == Stage::Distance && firstPoint_) {
            result.push_back(std::make_unique<LineEntity>(*firstPoint_, cursor));
        }
        return result;
    }

    std::optional<Vec2> basePoint() const override
    {
        return stage_ == Stage::Distance ? firstPoint_ : std::nullopt;
    }

    bool wantsSelection() const override { return stage_ == Stage::Object; }

private:
    enum class Stage { Distance, Object, Side };

    CommandStatus setDistance(CommandContext& ctx, double d)
    {
        if (d <= 0.0) {
            ctx.message("La distanza deve essere maggiore di zero.");
            firstPoint_.reset();
            return CommandStatus::Continue;
        }
        distance_ = d;
        gLastOffset = d;
        stage_ = Stage::Object;
        return CommandStatus::Continue;
    }

    Stage stage_ = Stage::Distance;
    std::optional<Vec2> firstPoint_;
    double distance_ = 0.0;
    std::unique_ptr<Entity> target_;
};

// ------------------------------------------------------------------- TRIM

// Taglio rapido: tutti gli oggetti fanno da bordo di taglio. Si clicca il tratto da eliminare;
// se l'oggetto non interseca nulla viene cancellato per intero.
class TrimCommand final : public Command {
public:
    std::string prompt() const override
    {
        return "Oggetto da tagliare (Invio per finire):";
    }

    CommandStatus onPoint(CommandContext& ctx, Vec2 p) override
    {
        const Entity* target = ctx.document.pick(p, ctx.pickTolerance);
        if (!target) {
            ctx.message("Nessun oggetto trovato.");
            return CommandStatus::Continue;
        }
        if (target->type() == EntityType::Hatch)
            return trimHatch(ctx, static_cast<const HatchEntity&>(*target), p);

        std::vector<Vec2> cuts;
        for (const auto& other : ctx.document.entities()) {
            if (other->id() == target->id() || other->space() != target->space()
                || !ctx.document.isShown(*other))
                continue;
            const auto points = intersections(*target, *other);
            cuts.insert(cuts.end(), points.begin(), points.end());
        }

        auto pieces = trimEntity(*target, cuts, p);
        if (!pieces) {
            ctx.message("Impossibile tagliare questo oggetto qui: serve un oggetto (linea, arco, cerchio o polilinea) con almeno due intersezioni.");
            return CommandStatus::Continue;
        }
        const EntityId id = target->id();
        ctx.document.commit(std::move(*pieces), {id});
        return CommandStatus::Continue;
    }

    bool wantsSelection() const override { return true; }

private:
    // Tratteggio: si toglie la parte dal lato cliccato del bordo di taglio. Il bordo è il più vicino al punto fra le
    // linee (e linee di costruzione) che attraversano il tratteggio e i contorni chiusi che lo toccano o ci stanno
    // dentro; quelli che non lo dividono (es. il suo stesso contorno) si saltano.
    CommandStatus trimHatch(CommandContext& ctx, const HatchEntity& hatch, Vec2 p)
    {
        const auto region = hatch.tessellatedLoops();
        const BBox hb = hatch.bounds();
        struct Candidate {
            const Entity* entity;
            double distance;
            Loop outline;   // vuoto = linea
        };
        std::vector<Candidate> candidates;
        bool otherEdges = false;
        for (const auto& other : ctx.document.entities()) {
            if (other->id() == hatch.id() || other->space() != hatch.space() || !ctx.document.isShown(*other)
                || other->type() == EntityType::Hatch)
                continue;
            const BBox ob = other->bounds();
            if (!ob.isValid() || ob.max.x < hb.min.x || ob.min.x > hb.max.x || ob.max.y < hb.min.y || ob.min.y > hb.max.y)
                continue;
            const bool crosses = !intersections(hatch, *other).empty();
            const bool line = other->type() == EntityType::Line || other->type() == EntityType::XLine;
            Loop outline = line ? Loop{} : outlinePolygon(*other);
            if (line ? crosses : (!outline.empty() && (crosses || insideLoops(region, outline.front()))))
                candidates.push_back({other.get(), other->distanceTo(p), std::move(outline)});
            else if (crosses)
                otherEdges = true;
        }
        std::sort(candidates.begin(), candidates.end(),
                  [](const Candidate& a, const Candidate& b) { return a.distance < b.distance; });
        if (candidates.size() > 12)
            candidates.resize(12);

        for (const Candidate& c : candidates) {
            HatchClip clip;
            if (c.outline.empty()) {
                Vec2 a, b;
                if (c.entity->type() == EntityType::Line) {
                    a = static_cast<const LineEntity&>(*c.entity).start;
                    b = static_cast<const LineEntity&>(*c.entity).end;
                } else {
                    const auto& x = static_cast<const XLineEntity&>(*c.entity);
                    a = x.base;
                    b = x.base + x.direction;
                }
                const Vec2 d = b - a;
                const bool pickLeft = cross(d, p - a) > 0.0;
                clip = clipHatch(hatch, [a, d, pickLeft](Vec2 x) { return (cross(d, x - a) > 0.0) != pickLeft; },
                                 {lineAcross(a, b, hb)});
            } else {
                const std::vector<Loop> area{c.outline};
                const bool pickInside = insideLoops(area, p);
                clip = clipHatch(hatch, [area, pickInside](Vec2 x) { return insideLoops(area, x) != pickInside; },
                                 loopEdges(c.outline));
            }
            if (!clip.error.empty()) {
                ctx.message("Impossibile tagliare il tratteggio: " + clip.error + ".");
                return CommandStatus::Continue;
            }
            if (!clip.hatch)
                continue;   // questo bordo non lo divide: si prova il successivo
            const EntityId id = hatch.id();
            std::vector<std::unique_ptr<Entity>> added;
            added.push_back(std::move(clip.hatch));
            ctx.document.commit(std::move(added), {id});
            if (clip.approximated)
                ctx.message("Tratteggio tagliato: i suoi contorni curvi ora sono spezzate.");
            return CommandStatus::Continue;
        }
        ctx.message(otherEdges && candidates.empty()
                        ? "Il tratteggio si taglia solo con una linea dritta o con un contorno chiuso (polilinea chiusa, "
                          "cerchio, ellisse, spline chiusa): archi e polilinee aperte non bastano."
                        : "Nessun bordo di taglio divide il tratteggio in questo punto.");
        return CommandStatus::Continue;
    }
};

// ------------------------------------------------------- RITAGLIACONTORNO

// Ritaglia tutto con un contorno chiuso: dalla parte scelta (dentro o fuori) linee, archi, cerchi e polilinee che lo
// attraversano si tagliano, i tratteggi si ritagliano e gli oggetti che ci stanno per intero si cancellano. Vale
// per gli oggetti visibili e non bloccati dello spazio del contorno; un solo Annulla.
class BoundaryTrimCommand final : public Command {
public:
    std::string prompt() const override
    {
        if (!boundary_)
            return "Contorno chiuso (polilinea chiusa, cerchio, ellisse o spline chiusa):";
        return "Parte da togliere [Dentro/Fuori] o un punto in quella parte <Fuori>:";
    }

    bool wantsSelection() const override { return !boundary_; }

    CommandStatus onPoint(CommandContext& ctx, Vec2 p) override
    {
        if (!boundary_) {
            const Entity* e = ctx.document.pick(p, ctx.pickTolerance);
            if (!e) {
                ctx.message("Nessun oggetto trovato.");
                return CommandStatus::Continue;
            }
            if (outlinePolygon(*e).empty()) {
                ctx.message("Serve un contorno chiuso: polilinea chiusa, cerchio, ellisse intera o spline chiusa.");
                return CommandStatus::Continue;
            }
            boundary_ = e->id();
            ctx.selection = {e->id()};
            return CommandStatus::Continue;
        }
        const Entity* b = ctx.document.find(*boundary_);
        if (!b)
            return CommandStatus::Finished;
        return apply(ctx, insideLoops({outlinePolygon(*b)}, p));
    }

    CommandStatus onKeyword(CommandContext& ctx, const std::string& w) override
    {
        if (boundary_ && (w == "D" || w == "DENTRO" || w == "I" || w == "INSIDE"))
            return apply(ctx, true);
        if (boundary_ && (w == "F" || w == "FUORI" || w == "O" || w == "OUTSIDE"))
            return apply(ctx, false);
        return Command::onKeyword(ctx, w);
    }

    CommandStatus onEnter(CommandContext& ctx) override
    {
        if (boundary_)
            return apply(ctx, false);
        return CommandStatus::Finished;
    }

    void cancel(CommandContext& ctx) override { ctx.selection.clear(); }

private:
    CommandStatus apply(CommandContext& ctx, bool inside)
    {
        ctx.selection.clear();
        Document& doc = ctx.document;
        const Entity* boundary = doc.find(*boundary_);
        if (!boundary)
            return CommandStatus::Finished;
        const int space = doc.resolveSpace(boundary->space());
        std::vector<const Entity*> targets;
        for (const auto& e : doc.entities())
            if (e->id() != *boundary_ && doc.resolveSpace(e->space()) == space && doc.isSelectable(*e)
                && e->type() != EntityType::Viewport)
                targets.push_back(e.get());
        BoundaryCut cut = cutWithBoundary(targets, *boundary, inside);
        if (cut.removed.empty() && cut.added.empty()) {
            ctx.message(std::string("Nessun oggetto ") + (inside ? "dentro" : "fuori dal") + " contorno da togliere.");
            return CommandStatus::Finished;
        }
        doc.commit(std::move(cut.added), cut.removed);
        std::string text = std::to_string(cut.trimmed) + (cut.trimmed == 1 ? " oggetto tagliato, " : " oggetti tagliati, ")
                           + std::to_string(cut.erased) + (cut.erased == 1 ? " cancellato." : " cancellati.");
        if (cut.untouched > 0)
            text += " " + std::to_string(cut.untouched)
                    + (cut.untouched == 1 ? " oggetto attraversa il contorno ma non si può tagliare (testo, blocco, quota...): è rimasto."
                                          : " oggetti attraversano il contorno ma non si possono tagliare (testi, blocchi, quote...): sono rimasti.");
        if (cut.approximated)
            text += " I contorni curvi dei tratteggi tagliati ora sono spezzate.";
        ctx.message(text);
        return CommandStatus::Finished;
    }

    std::optional<EntityId> boundary_;
};

// ----------------------------------------------------------- DRAWORDER

// Ordine di visualizzazione degli oggetti selezionati: in primo piano, dietro, sopra o sotto un oggetto di
// riferimento. L'ordine si salva nel file.
class DrawOrderCommand final : public SelectingCommand {
protected:
    CommandStatus onSelected(CommandContext& ctx) override
    {
        ids_ = ctx.selection;
        return CommandStatus::Continue;
    }

    std::string actionPrompt() const override
    {
        if (reference_)
            return "Oggetto di riferimento:";
        return "Ordine di visualizzazione [Sopra oggetti/sOtto oggetti/Primo piano/Dietro] <Dietro>:";
    }

    CommandStatus actionKeyword(CommandContext& ctx, const std::string& word) override
    {
        std::string w;
        for (char c : word)
            w += static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        if (w == "S" || w == "SOPRA" || w == "A" || w == "ABOVE") {
            reference_ = Document::DrawOrder::Above;
            return CommandStatus::Continue;
        }
        if (w == "O" || w == "SOTTO" || w == "U" || w == "UNDER") {
            reference_ = Document::DrawOrder::Under;
            return CommandStatus::Continue;
        }
        if (w == "P" || w == "PRIMO" || w == "F" || w == "FRONT")
            return apply(ctx, Document::DrawOrder::Front, 0);
        if (w == "D" || w == "DIETRO" || w == "B" || w == "BACK")
            return apply(ctx, Document::DrawOrder::Back, 0);
        return SelectingCommand::actionKeyword(ctx, word);
    }

    CommandStatus actionPoint(CommandContext& ctx, Vec2 p) override
    {
        if (!reference_)
            return SelectingCommand::actionPoint(ctx, p);
        const Entity* e = ctx.document.pick(p, ctx.pickTolerance);
        if (!e) {
            ctx.message("Nessun oggetto qui.");
            return CommandStatus::Continue;
        }
        return apply(ctx, *reference_, e->id());
    }

    CommandStatus actionEnter(CommandContext& ctx) override
    {
        if (reference_)
            return CommandStatus::Finished;
        return apply(ctx, Document::DrawOrder::Back, 0);
    }

private:
    CommandStatus apply(CommandContext& ctx, Document::DrawOrder where, EntityId reference)
    {
        ctx.document.reorder(ids_, where, reference);
        ctx.message(std::to_string(ids_.size()) + (ids_.size() == 1 ? " oggetto riordinato." : " oggetti riordinati."));
        return CommandStatus::Finished;
    }

    std::vector<EntityId> ids_;
    std::optional<Document::DrawOrder> reference_;
};

// TEXTTOFRONT: testi, quote e direttrici in primo piano; HATCHTOBACK: tratteggi dietro (tutto lo spazio corrente).
class OrderByTypeCommand final : public Command {
public:
    explicit OrderByTypeCommand(bool texts) : texts_(texts) {}
    std::string prompt() const override { return ""; }
    CommandStatus start(CommandContext& ctx) override
    {
        std::vector<EntityId> ids;
        const int space = ctx.document.activeSpace();
        for (const auto& e : ctx.document.entities()) {
            if ((e->space() < 0 ? 0 : e->space()) != space)
                continue;
            const EntityType t = e->type();
            const bool match = texts_ ? (t == EntityType::Text || t == EntityType::MText || t == EntityType::Dimension
                                         || t == EntityType::Leader)
                                      : t == EntityType::Hatch;
            if (match)
                ids.push_back(e->id());
        }
        ctx.document.reorder(ids, texts_ ? Document::DrawOrder::Front : Document::DrawOrder::Back);
        ctx.message(std::to_string(ids.size()) + (texts_ ? " testi, quote e direttrici portati in primo piano."
                                                           : " tratteggi portati dietro."));
        return CommandStatus::Finished;
    }

private:
    bool texts_;
};

} // namespace

void registerModifyCommands(CommandManager& manager)
{
    manager.add("DRAWORDER", {"DR", "ORDINE"}, [] { return std::make_unique<DrawOrderCommand>(); });
    manager.add("TEXTTOFRONT", {"TESTIDAVANTI"}, [] { return std::make_unique<OrderByTypeCommand>(true); });
    manager.add("HATCHTOBACK", {"TRATTEGGIDIETRO"}, [] { return std::make_unique<OrderByTypeCommand>(false); });
    manager.add("ERASE",  {"E", "CANCELLA"},        [] { return std::make_unique<EraseCommand>(); });
    manager.add("MOVE",   {"M", "SPOSTA"},          [] { return std::make_unique<DisplaceCommand>(false); });
    manager.add("COPY",   {"CO", "CP", "COPIA"},    [] { return std::make_unique<DisplaceCommand>(true); });
    manager.add("OFFSET", {"O"},                    [] { return std::make_unique<OffsetCommand>(); });
    manager.add("TRIM",   {"TR", "TAGLIA"},         [] { return std::make_unique<TrimCommand>(); });
    manager.add("RITAGLIACONTORNO", {"RITCONT", "TAGLIACONTORNO"}, [] { return std::make_unique<BoundaryTrimCommand>(); });
}

} // namespace cartesio
