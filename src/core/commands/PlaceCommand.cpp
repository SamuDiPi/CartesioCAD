#include "core/commands/PlaceCommand.h"

#include <cstdio>

namespace cartesio {

namespace {

std::string shortNumber(double v)
{
    char buffer[64];
    std::snprintf(buffer, sizeof buffer, "%.4f", v);
    return buffer;
}

class PlaceImportedCommand final : public Command {
public:
    PlaceImportedCommand(std::vector<EntityId> ids, Vec2 base, bool calibrate, bool place)
        : ids_(std::move(ids)), base_(base), place_(place), step_(calibrate ? Step::First : Step::Insert)
    {
    }

    CommandStatus start(CommandContext& ctx) override
    {
        for (EntityId id : ids_)
            if (const Entity* e = ctx.document.find(id))
                box_.expand(e->bounds());
        if (ids_.empty() || !box_.isValid() || (step_ == Step::Insert && !place_))
            return CommandStatus::Finished;
        return CommandStatus::Continue;
    }

    std::string prompt() const override
    {
        switch (step_) {
        case Step::First: return "Calibra: primo punto di una distanza nota (Invio = salta):";
        case Step::Second: return "Secondo punto:";
        case Step::Distance: return "Distanza vera fra i due punti <" + shortNumber(measured()) + ">:";
        case Step::Insert: return "Punto di inserimento dell'angolo in basso a sinistra (Invio = lascia qui):";
        }
        return {};
    }

    CommandStatus onPoint(CommandContext& ctx, Vec2 p) override
    {
        ctx.lastPoint = p;
        switch (step_) {
        case Step::First:
            first_ = p;
            step_ = Step::Second;
            return CommandStatus::Continue;
        case Step::Second:
            if (distance(first_, p) <= 0.0) {
                ctx.message("I due punti coincidono: indicane un altro.");
                return CommandStatus::Continue;
            }
            second_ = p;
            step_ = Step::Distance;
            return CommandStatus::Continue;
        case Step::Distance:
            ctx.message("Scrivi la distanza vera (un numero).");
            return CommandStatus::Continue;
        case Step::Insert:
            apply(ctx, Affine::translation(p - base_));
            return CommandStatus::Finished;
        }
        return CommandStatus::Continue;
    }

    CommandStatus onValue(CommandContext& ctx, double v) override
    {
        if (step_ != Step::Distance)
            return Command::onValue(ctx, v);
        if (!(v > 0.0)) {
            ctx.message("La distanza deve essere maggiore di zero.");
            return CommandStatus::Continue;
        }
        const double factor = v / measured();
        apply(ctx, Affine::scaling(first_, factor));
        ctx.message("Scala corretta: fattore " + shortNumber(factor) + ".");
        return next();
    }

    CommandStatus onEnter(CommandContext&) override
    {
        if (step_ == Step::First || step_ == Step::Distance)
            return next();
        return CommandStatus::Finished;
    }

    std::vector<std::unique_ptr<Entity>> preview(Vec2 cursor) const override
    {
        std::vector<std::unique_ptr<Entity>> out;
        if (step_ == Step::Second) {
            out.push_back(std::make_unique<LineEntity>(first_, cursor));
        } else if (step_ == Step::Insert) {
            // Il riquadro degli oggetti, non gli oggetti: una pianta può averne centinaia di migliaia.
            const Vec2 d = cursor - base_;
            std::vector<PolyVertex> v = {{box_.min + d}, {Vec2{box_.max.x, box_.min.y} + d}, {box_.max + d},
                                         {Vec2{box_.min.x, box_.max.y} + d}};
            out.push_back(std::make_unique<PolylineEntity>(std::move(v), true));
            out.push_back(std::make_unique<LineEntity>(base_, cursor));
        }
        return out;
    }

    std::optional<Vec2> basePoint() const override
    {
        if (step_ == Step::Second)
            return first_;
        if (step_ == Step::Insert)
            return base_;
        return std::nullopt;
    }

private:
    enum class Step { First, Second, Distance, Insert };

    double measured() const { return distance(first_, second_); }

    CommandStatus next()
    {
        if (!place_)
            return CommandStatus::Finished;
        step_ = Step::Insert;
        return CommandStatus::Continue;
    }

    void apply(CommandContext& ctx, const Affine& t)
    {
        std::vector<std::unique_ptr<Entity>> changed;
        std::vector<EntityId> ids;
        changed.reserve(ids_.size());
        for (EntityId id : ids_)
            if (const Entity* e = ctx.document.find(id)) {
                auto copy = e->clone();
                copy->transform(t);
                changed.push_back(std::move(copy));
                ids.push_back(id);
            }
        ctx.document.commit(std::move(changed), ids);
        base_ = t.apply(base_);
        BBox box;
        box.expand(t.apply(box_.min));
        box.expand(t.apply(box_.max));
        box_ = box;
    }

    std::vector<EntityId> ids_;
    Vec2 base_;
    bool place_;
    Step step_;
    Vec2 first_, second_;
    BBox box_;
};

} // namespace

std::unique_ptr<Command> makePlaceImportedCommand(std::vector<EntityId> ids, Vec2 base, bool calibrate, bool place)
{
    return std::make_unique<PlaceImportedCommand>(std::move(ids), base, calibrate, place);
}

} // namespace cartesio
