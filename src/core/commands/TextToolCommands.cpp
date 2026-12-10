// Strumenti per i testi: NUMERATESTI (numerazione progressiva di testi e attributi), ALLINEATESTI, UNISCITESTI,
// ALTEZZATESTI, GIUSTIFICATESTI; campi nei testi: INSERISCICAMPO e AGGIORNACAMPI.
// La logica è in core/TextTools e core/TextFields; qui solo le domande della riga di comando. Ogni comando cambia il
// disegno con un solo commit: un Annulla torna indietro di tutto.
#include "core/commands/CommandManager.h"

#include "core/TextFields.h"
#include "core/TextTools.h"

#include <algorithm>
#include <cmath>
#include <locale>
#include <sstream>

namespace cartesio {

namespace {

std::string numberText(double v)
{
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out.precision(10);
    out << v;
    return out.str();
}

bool isText(const Entity* e) { return e && (e->type() == EntityType::Text || e->type() == EntityType::MText); }

// Testi e testi multilinea della selezione, nell'ordine in cui sono stati scelti.
std::vector<EntityId> selectedTexts(const CommandContext& ctx)
{
    std::vector<EntityId> ids;
    for (EntityId id : ctx.selection)
        if (isText(ctx.document.find(id)))
            ids.push_back(id);
    return ids;
}

std::string upper(std::string s)
{
    for (char& c : s)
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return s;
}

std::string trimmedText(const std::string& s)
{
    const auto first = s.find_first_not_of(" \t");
    if (first == std::string::npos)
        return {};
    return s.substr(first, s.find_last_not_of(" \t") - first + 1);
}

// Altezza tipica dei testi (per la tolleranza dell'ordinamento): la mediana.
double typicalHeight(std::vector<double> heights)
{
    if (heights.empty())
        return 0.0;
    std::nth_element(heights.begin(), heights.begin() + static_cast<long>(heights.size() / 2), heights.end());
    return heights[heights.size() / 2];
}

// ------------------------------------------------------------------ NUMERATESTI

// Numerazione progressiva: sigle dei circuiti, morsetti, punti luce. Testi, testi multilinea e un attributo dei
// blocchi (l'etichetta si sceglie se ci sono blocchi). Le risposte restano proposte per la volta dopo.
class NumberTextsCommand final : public SelectingCommand {
public:
    bool wantsText() const override { return stage_ == Stage::Tag || stage_ == Stage::Prefix || stage_ == Stage::Suffix; }
    bool textIsLine() const override { return stage_ != Stage::Tag; }

    CommandStatus onText(CommandContext& ctx, const std::string& text) override
    {
        switch (stage_) {
        case Stage::Tag: {
            const std::string tag = upper(trimmedText(text));
            if (std::find(tags_.begin(), tags_.end(), tag) == tags_.end()) {
                ctx.message("Etichetta \"" + tag + "\" non presente nei blocchi scelti.");
                return CommandStatus::Continue;
            }
            tag_ = tag;
            stage_ = Stage::Start;
            return CommandStatus::Continue;
        }
        case Stage::Prefix:
            options().prefix = text;
            stage_ = Stage::Suffix;
            return CommandStatus::Continue;
        case Stage::Suffix:
            options().suffix = text;
            return apply(ctx);
        default:
            return Command::onText(ctx, text);
        }
    }

protected:
    CommandStatus onSelected(CommandContext& ctx) override
    {
        ids_.clear();
        tags_.clear();
        for (EntityId id : ctx.selection) {
            const Entity* e = ctx.document.find(id);
            if (isText(e)) {
                ids_.push_back(id);
            } else if (e && e->type() == EntityType::Insert) {
                const auto& attributes = static_cast<const InsertEntity*>(e)->attributes;
                if (attributes.empty())
                    continue;
                ids_.push_back(id);
                for (const Attribute& a : attributes)
                    if (std::find(tags_.begin(), tags_.end(), upper(a.tag)) == tags_.end())
                        tags_.push_back(upper(a.tag));
            }
        }
        if (ids_.empty()) {
            ctx.message("Nessun testo né blocco con attributi fra gli oggetti scelti.");
            ctx.selection.clear();
            return CommandStatus::Finished;
        }
        if (!tags_.empty()) {
            tag_ = std::find(tags_.begin(), tags_.end(), lastTag()) != tags_.end() ? lastTag() : tags_.front();
            stage_ = Stage::Tag;
        } else {
            stage_ = Stage::Start;
        }
        return CommandStatus::Continue;
    }

    std::string actionPrompt() const override
    {
        const NumberingOptions& o = options();
        switch (stage_) {
        case Stage::Tag: {
            std::string list;
            for (const std::string& t : tags_)
                list += (list.empty() ? "" : "/") + t;
            return "Attributo da numerare [" + list + "] <" + tag_ + ">:";
        }
        case Stage::Start: return "Primo numero <" + std::to_string(o.start) + ">:";
        case Stage::Step: return "Passo <" + std::to_string(o.step) + ">:";
        case Stage::Digits: return "Cifre minime, con gli zeri davanti (0 = nessuno) <" + std::to_string(o.digits) + ">:";
        case Stage::Order: {
            const char* current = o.order == NumberingOptions::Order::ByX ? "X"
                                  : o.order == NumberingOptions::Order::ByY ? "Y" : "Selezione";
            return std::string("Ordine [X (da sinistra)/Y (dall'alto)/Selezione] <") + current + ">:";
        }
        case Stage::Mode: {
            const char* current = o.mode == NumberingOptions::Mode::Replace ? "Sostituisci"
                                  : o.mode == NumberingOptions::Mode::Before ? "Prima"
                                  : o.mode == NumberingOptions::Mode::After ? "Dopo" : "Numero";
            return std::string("Modo [Sostituisci il testo/Prima del testo/Dopo il testo/Numero nel testo] <") + current + ">:";
        }
        case Stage::Prefix: return "Testo prima del numero (Invio = nessuno):";
        case Stage::Suffix: return "Testo dopo il numero (Invio = nessuno):";
        default: return {};
        }
    }

    CommandStatus actionValue(CommandContext& ctx, double v) override
    {
        NumberingOptions& o = options();
        const auto whole = [](double x) { return static_cast<long long>(std::llround(std::clamp(x, -1e15, 1e15))); };
        switch (stage_) {
        case Stage::Start:
            o.start = whole(v);
            stage_ = Stage::Step;
            return CommandStatus::Continue;
        case Stage::Step:
            if (whole(v) == 0) {
                ctx.message("Il passo non può essere zero.");
                return CommandStatus::Continue;
            }
            o.step = whole(v);
            stage_ = Stage::Digits;
            return CommandStatus::Continue;
        case Stage::Digits:
            if (v < 0 || v > 12) {
                ctx.message("Da 0 a 12 cifre.");
                return CommandStatus::Continue;
            }
            o.digits = static_cast<int>(whole(v));
            stage_ = Stage::Order;
            return CommandStatus::Continue;
        default:
            return Command::onValue(ctx, v);
        }
    }

    CommandStatus actionKeyword(CommandContext& ctx, const std::string& word) override
    {
        NumberingOptions& o = options();
        if (stage_ == Stage::Order) {
            if (word == "X")
                o.order = NumberingOptions::Order::ByX;
            else if (word == "Y")
                o.order = NumberingOptions::Order::ByY;
            else if (word == "S" || word == "SELEZIONE")
                o.order = NumberingOptions::Order::Selection;
            else
                return Command::onKeyword(ctx, word);
            stage_ = Stage::Mode;
            return CommandStatus::Continue;
        }
        if (stage_ == Stage::Mode) {
            if (word == "S" || word == "SOSTITUISCI")
                o.mode = NumberingOptions::Mode::Replace;
            else if (word == "P" || word == "PRIMA")
                o.mode = NumberingOptions::Mode::Before;
            else if (word == "D" || word == "DOPO")
                o.mode = NumberingOptions::Mode::After;
            else if (word == "N" || word == "NUMERO")
                o.mode = NumberingOptions::Mode::Inner;
            else
                return Command::onKeyword(ctx, word);
            return afterMode(ctx);
        }
        return Command::onKeyword(ctx, word);
    }

    CommandStatus actionEnter(CommandContext& ctx) override
    {
        switch (stage_) {
        case Stage::Tag: stage_ = Stage::Start; break;
        case Stage::Start: stage_ = Stage::Step; break;
        case Stage::Step: stage_ = Stage::Digits; break;
        case Stage::Digits: stage_ = Stage::Order; break;
        case Stage::Order: stage_ = Stage::Mode; break;
        case Stage::Mode: return afterMode(ctx);
        case Stage::Prefix:
            options().prefix.clear();
            stage_ = Stage::Suffix;
            break;
        case Stage::Suffix:
            options().suffix.clear();
            return apply(ctx);
        default: return CommandStatus::Finished;
        }
        return CommandStatus::Continue;
    }

private:
    enum class Stage { None, Tag, Start, Step, Digits, Order, Mode, Prefix, Suffix };

    static NumberingOptions& options()
    {
        static NumberingOptions last;
        return last;
    }
    static std::string& lastTag()
    {
        static std::string tag;
        return tag;
    }

    CommandStatus afterMode(CommandContext& ctx)
    {
        if (options().mode == NumberingOptions::Mode::Inner) {
            options().prefix.clear();
            options().suffix.clear();
            return apply(ctx);
        }
        stage_ = Stage::Prefix;
        return CommandStatus::Continue;
    }

    // Un testo da numerare: l'oggetto e, per i blocchi, quale attributo.
    struct Item {
        EntityId id;
        int attribute = -1;
        Vec2 position;
        double height = 0.0;
    };

    CommandStatus apply(CommandContext& ctx)
    {
        Document& doc = ctx.document;
        const NumberingOptions& o = options();
        lastTag() = tag_;
        std::vector<Item> items;
        for (EntityId id : ids_) {
            const Entity* e = doc.find(id);
            if (!e)
                continue;
            if (e->type() == EntityType::Text) {
                const auto& t = static_cast<const TextEntity&>(*e);
                items.push_back({id, -1, t.origin(), t.height});
            } else if (e->type() == EntityType::MText) {
                const auto& m = static_cast<const MTextEntity&>(*e);
                items.push_back({id, -1, m.position, m.height});
            } else if (e->type() == EntityType::Insert) {
                const auto& attributes = static_cast<const InsertEntity&>(*e).attributes;
                for (std::size_t i = 0; i < attributes.size(); ++i)
                    if (upper(attributes[i].tag) == tag_) {
                        items.push_back({id, static_cast<int>(i), attributes[i].text.origin(), attributes[i].text.height});
                        break;
                    }
            }
        }
        std::vector<Vec2> positions;
        std::vector<double> heights;
        for (const Item& it : items) {
            positions.push_back(it.position);
            heights.push_back(it.height);
        }
        // Testi sulla stessa riga (o colonna) entro mezza altezza: contano come allineati.
        const auto order = numberingOrder(positions, o.order, typicalHeight(heights) * 0.5);
        const auto numbers = numberSequence(order.size(), o.start, o.step);

        std::vector<std::unique_ptr<Entity>> changed;
        std::vector<EntityId> removed;
        for (std::size_t k = 0; k < order.size(); ++k) {
            const Item& it = items[order[k]];
            auto copy = doc.find(it.id)->clone();
            if (copy->type() == EntityType::Text) {
                auto& t = static_cast<TextEntity&>(*copy);
                t.text = applyNumber(t.text, numbers[k], o, false);
            } else if (copy->type() == EntityType::MText) {
                auto& m = static_cast<MTextEntity&>(*copy);
                m.text = applyNumber(m.text, numbers[k], o, true);
            } else {
                auto& a = static_cast<InsertEntity&>(*copy).attributes[static_cast<std::size_t>(it.attribute)];
                a.text.text = applyNumber(a.text.text, numbers[k], o, false);
            }
            removed.push_back(it.id);
            changed.push_back(std::move(copy));
        }
        ctx.selection.clear();
        if (changed.empty()) {
            ctx.message("Nessun testo da numerare (l'attributo " + tag_ + " non c'è nei blocchi scelti).");
            return CommandStatus::Finished;
        }
        doc.commit(std::move(changed), removed);
        ctx.message(std::to_string(numbers.size()) + (numbers.size() == 1 ? " testo numerato" : " testi numerati")
                    + " da " + std::to_string(numbers.front()) + " a " + std::to_string(numbers.back()) + ".");
        return CommandStatus::Finished;
    }

    Stage stage_ = Stage::None;
    std::vector<EntityId> ids_;
    std::vector<std::string> tags_;
    std::string tag_;
};

// ------------------------------------------------------------------ ALLINEATESTI

// Punto di inserimento di un testo o testo multilinea, e spostamento che lo porta in `p`.
Vec2 insertionOf(const Entity& e)
{
    return e.type() == EntityType::Text ? textInsertionPoint(static_cast<const TextEntity&>(e))
                                        : static_cast<const MTextEntity&>(e).position;
}

void moveInsertion(Entity& e, Vec2 p)
{
    if (e.type() == EntityType::Text)
        moveTextInsertion(static_cast<TextEntity&>(e), p);
    else
        static_cast<MTextEntity&>(e).position = p;
}

// Allinea i testi: stessa X o stessa Y di un testo (o di un punto), sulla retta per due punti (o una linea scelta),
// oppure in fila a distanze uguali fra due punti.
class AlignTextsCommand final : public SelectingCommand {
protected:
    CommandStatus onSelected(CommandContext& ctx) override
    {
        ids_ = selectedTexts(ctx);
        if (ids_.empty()) {
            ctx.message("Nessun testo fra gli oggetti scelti.");
            ctx.selection.clear();
            return CommandStatus::Finished;
        }
        stage_ = Stage::Mode;
        return CommandStatus::Continue;
    }

    std::string actionPrompt() const override
    {
        switch (stage_) {
        case Stage::Mode: return "Allinea [X uguale/Y uguale/Linea/Distribuisci] <X>:";
        case Stage::Reference: return "Testo di riferimento o punto:";
        case Stage::First:
            return mode_ == TextAlignMode::OnLine ? "Linea, o primo punto della retta:" : "Primo punto:";
        case Stage::Second: return "Secondo punto:";
        default: return {};
        }
    }

    CommandStatus actionKeyword(CommandContext& ctx, const std::string& word) override
    {
        if (stage_ != Stage::Mode)
            return Command::onKeyword(ctx, word);
        if (word == "X")
            mode_ = TextAlignMode::SameX;
        else if (word == "Y")
            mode_ = TextAlignMode::SameY;
        else if (word == "L" || word == "LINEA")
            mode_ = TextAlignMode::OnLine;
        else if (word == "D" || word == "DISTRIBUISCI")
            mode_ = TextAlignMode::Distribute;
        else
            return Command::onKeyword(ctx, word);
        stage_ = mode_ == TextAlignMode::SameX || mode_ == TextAlignMode::SameY ? Stage::Reference : Stage::First;
        return CommandStatus::Continue;
    }

    CommandStatus actionEnter(CommandContext& ctx) override
    {
        if (stage_ == Stage::Mode)
            return actionKeyword(ctx, "X");
        ctx.selection.clear();
        return CommandStatus::Finished;
    }

    CommandStatus actionPoint(CommandContext& ctx, Vec2 p) override
    {
        const Document& doc = ctx.document;
        switch (stage_) {
        case Stage::Reference: {
            // Un testo sotto il punto (non fra quelli da spostare) dà il riferimento; altrimenti vale il punto.
            for (const Entity* e : doc.pickAll(p, ctx.pickTolerance))
                if (isText(e) && std::find(ids_.begin(), ids_.end(), e->id()) == ids_.end()) {
                    p = insertionOf(*e);
                    break;
                }
            return apply(ctx, p, p);
        }
        case Stage::First:
            if (mode_ == TextAlignMode::OnLine)
                if (const Entity* e = doc.pick(p, ctx.pickTolerance); e && e->type() == EntityType::Line) {
                    const auto& l = static_cast<const LineEntity&>(*e);
                    return apply(ctx, l.start, l.end);
                }
            first_ = p;
            ctx.lastPoint = p;
            stage_ = Stage::Second;
            return CommandStatus::Continue;
        case Stage::Second:
            if (distance(first_, p) < 1e-9) {
                ctx.message("I due punti coincidono.");
                return CommandStatus::Continue;
            }
            return apply(ctx, first_, p);
        default:
            return Command::onPoint(ctx, p);
        }
    }

private:
    enum class Stage { None, Mode, Reference, First, Second };

    CommandStatus apply(CommandContext& ctx, Vec2 a, Vec2 b)
    {
        Document& doc = ctx.document;
        std::vector<Vec2> points;
        for (EntityId id : ids_)
            points.push_back(insertionOf(*doc.find(id)));
        const auto target = alignedPositions(points, mode_, a, b);
        std::vector<std::unique_ptr<Entity>> changed;
        for (std::size_t i = 0; i < ids_.size(); ++i) {
            auto copy = doc.find(ids_[i])->clone();
            moveInsertion(*copy, target[i]);
            changed.push_back(std::move(copy));
        }
        doc.commit(std::move(changed), ids_);
        ctx.selection.clear();
        ctx.message(std::to_string(ids_.size()) + (ids_.size() == 1 ? " testo allineato." : " testi allineati."));
        return CommandStatus::Finished;
    }

    Stage stage_ = Stage::None;
    TextAlignMode mode_ = TextAlignMode::SameX;
    std::vector<EntityId> ids_;
    Vec2 first_;
};

// ------------------------------------------------------------------ UNISCITESTI

// Più testi su una riga diventano un testo multilinea (dall'alto in basso, stile e altezza del primo).
class MergeTextsCommand final : public SelectingCommand {
protected:
    CommandStatus onSelected(CommandContext& ctx) override
    {
        std::vector<const TextEntity*> texts;
        std::vector<EntityId> ids;
        for (EntityId id : ctx.selection)
            if (const Entity* e = ctx.document.find(id); e && e->type() == EntityType::Text) {
                texts.push_back(static_cast<const TextEntity*>(e));
                ids.push_back(id);
            }
        ctx.selection.clear();
        if (texts.size() < 2) {
            ctx.message("Servono almeno due testi su una riga.");
            return CommandStatus::Finished;
        }
        auto merged = mergeTexts(texts);
        std::vector<std::unique_ptr<Entity>> added;
        added.push_back(std::move(merged));
        ctx.document.commit(std::move(added), ids);
        ctx.message(std::to_string(ids.size()) + " testi uniti in un testo multilinea.");
        return CommandStatus::Finished;
    }
};

// ------------------------------------------------------------------ ALTEZZATESTI

// Altezza di molti testi in una volta: valore assoluto o fattore; ogni testo resta sul suo punto di inserimento.
class TextHeightCommand final : public SelectingCommand {
protected:
    CommandStatus onSelected(CommandContext& ctx) override
    {
        ids_ = selectedTexts(ctx);
        if (ids_.empty()) {
            ctx.message("Nessun testo fra gli oggetti scelti.");
            ctx.selection.clear();
            return CommandStatus::Finished;
        }
        const Entity* first = ctx.document.find(ids_.front());
        current_ = first->type() == EntityType::Text ? static_cast<const TextEntity*>(first)->height
                                                     : static_cast<const MTextEntity*>(first)->height;
        return CommandStatus::Continue;
    }

    std::string actionPrompt() const override
    {
        return factor_ ? "Fattore di scala dell'altezza:" : "Altezza nuova o [Fattore] <" + numberText(current_) + ">:";
    }

    CommandStatus actionKeyword(CommandContext& ctx, const std::string& word) override
    {
        if (!factor_ && (word == "F" || word == "FATTORE")) {
            factor_ = true;
            return CommandStatus::Continue;
        }
        return Command::onKeyword(ctx, word);
    }

    CommandStatus actionEnter(CommandContext& ctx) override
    {
        if (factor_) {
            ctx.selection.clear();
            return CommandStatus::Finished;
        }
        return actionValue(ctx, current_);
    }

    CommandStatus actionValue(CommandContext& ctx, double v) override
    {
        if (!(v > 0.0) || !std::isfinite(v)) {
            ctx.message(factor_ ? "Il fattore deve essere maggiore di zero." : "L'altezza deve essere maggiore di zero.");
            return CommandStatus::Continue;
        }
        Document& doc = ctx.document;
        std::vector<std::unique_ptr<Entity>> changed;
        for (EntityId id : ids_) {
            auto copy = doc.find(id)->clone();
            const double h = copy->type() == EntityType::Text ? static_cast<TextEntity&>(*copy).height
                                                              : static_cast<MTextEntity&>(*copy).height;
            setTextHeight(*copy, factor_ ? h * v : v);
            changed.push_back(std::move(copy));
        }
        doc.commit(std::move(changed), ids_);
        ctx.selection.clear();
        ctx.message("Altezza cambiata a " + std::to_string(ids_.size()) + (ids_.size() == 1 ? " testo." : " testi."));
        return CommandStatus::Finished;
    }

private:
    std::vector<EntityId> ids_;
    double current_ = 2.5;
    bool factor_ = false;
};

// ------------------------------------------------------------------ GIUSTIFICATESTI

// Giustificazione di molti testi: ognuno resta dove si vede, si sposta solo il punto di inserimento.
class JustifyTextsCommand final : public SelectingCommand {
protected:
    CommandStatus onSelected(CommandContext& ctx) override
    {
        ids_ = selectedTexts(ctx);
        if (ids_.empty()) {
            ctx.message("Nessun testo fra gli oggetti scelti.");
            ctx.selection.clear();
            return CommandStatus::Finished;
        }
        return CommandStatus::Continue;
    }

    std::string actionPrompt() const override
    {
        return "Giustificazione [S/C/D/M/AS/AC/AD/MS/MC/MD/BS/BC/BD] (Alto, Mezzo, Basso + Sinistra, Centro, Destra):";
    }

    CommandStatus actionEnter(CommandContext& ctx) override
    {
        ctx.selection.clear();
        return CommandStatus::Finished;
    }

    CommandStatus actionKeyword(CommandContext& ctx, const std::string& word) override
    {
        int h = 0, v = 0, attachment = 1;
        if (!parseJustification(word, h, v, attachment))
            return Command::onKeyword(ctx, word);
        Document& doc = ctx.document;
        std::vector<std::unique_ptr<Entity>> changed;
        std::vector<EntityId> ids;
        for (EntityId id : ids_) {
            auto copy = doc.find(id)->clone();
            bool ok = false;
            if (copy->type() == EntityType::Text) {
                ok = setTextJustification(static_cast<TextEntity&>(*copy), h, v);
            } else {
                auto& m = static_cast<MTextEntity&>(*copy);
                int a = attachment;
                // S, C, D, M senza riga: il testo multilinea tiene la sua riga di attacco.
                if (word.size() == 1 && word != "M")
                    a = (m.attachment - 1) / 3 * 3 + (attachment - 1) % 3 + 1;
                ok = setMTextAttachment(m, a);
            }
            if (ok) {
                ids.push_back(id);
                changed.push_back(std::move(copy));
            }
        }
        doc.commit(std::move(changed), ids);
        ctx.selection.clear();
        ctx.message("Giustificazione cambiata a " + std::to_string(ids.size()) + (ids.size() == 1 ? " testo." : " testi."));
        return CommandStatus::Finished;
    }

private:
    std::vector<EntityId> ids_;
};

// ------------------------------------------------------------------ INSERISCICAMPO

// Aggiunge un campo a un testo esistente o crea un testo nuovo con il campo.
class InsertFieldCommand final : public Command {
public:
    std::string prompt() const override
    {
        switch (stage_) {
        case Stage::Kind:
            return "Campo [Data/NomeFile/Percorso/Foglio/NUmerofogli/Scala/Area/Lunghezza] <Data>:";
        case Stage::DateFormat: return "Formato (d giorno, M mese, yyyy anno, H ore, mm minuti...) <dd/MM/yyyy>:";
        case Stage::Extension: return "Con l'estensione [Si/No] <Si>:";
        case Stage::Viewport: return "Finestra del layout (Invio = quella sotto il testo):";
        case Stage::Object: return kind_ == "AREA" ? "Oggetto di cui mostrare l'area:" : "Oggetto di cui mostrare la lunghezza:";
        case Stage::Factor: return "Fattore di conversione (es. 0,000001 da mm² a m²) <1>:";
        case Stage::Decimals: return "Decimali <2>:";
        case Stage::Target: return "Testo a cui aggiungere il campo, o punto per un testo nuovo:";
        }
        return {};
    }

    bool wantsText() const override { return stage_ == Stage::DateFormat; }

    CommandStatus onText(CommandContext&, const std::string& text) override
    {
        const std::string format = trimmedText(text);
        code_ = "%<DATA " + (format.empty() ? std::string("dd/MM/yyyy") : format) + ">%";
        stage_ = Stage::Target;
        return CommandStatus::Continue;
    }

    CommandStatus onKeyword(CommandContext& ctx, const std::string& word) override
    {
        if (stage_ == Stage::Kind)
            return chooseKind(ctx, word);
        if (stage_ == Stage::Extension) {
            if (word == "S" || word == "SI")
                code_ = "%<NOMEFILE>%";
            else if (word == "N" || word == "NO")
                code_ = "%<NOMEFILE S>%";
            else
                return Command::onKeyword(ctx, word);
            stage_ = Stage::Target;
            return CommandStatus::Continue;
        }
        return Command::onKeyword(ctx, word);
    }

    CommandStatus onEnter(CommandContext& ctx) override
    {
        switch (stage_) {
        case Stage::Kind: return chooseKind(ctx, "DATA");
        case Stage::DateFormat: return onText(ctx, {});
        case Stage::Extension: return onKeyword(ctx, "SI");
        case Stage::Viewport:
            code_ = "%<SCALA>%";
            stage_ = Stage::Target;
            return CommandStatus::Continue;
        case Stage::Factor: return onValue(ctx, 1.0);
        case Stage::Decimals: return onValue(ctx, 2.0);
        default: return CommandStatus::Finished;
        }
    }

    CommandStatus onValue(CommandContext& ctx, double v) override
    {
        if (stage_ == Stage::Factor) {
            if (!(v > 0.0) || !std::isfinite(v)) {
                ctx.message("Il fattore deve essere maggiore di zero.");
                return CommandStatus::Continue;
            }
            factor_ = v;
            stage_ = Stage::Decimals;
            return CommandStatus::Continue;
        }
        if (stage_ == Stage::Decimals) {
            if (v < 0 || v > 8) {
                ctx.message("Da 0 a 8 decimali.");
                return CommandStatus::Continue;
            }
            code_ = "%<" + kind_ + " " + std::to_string(object_) + " " + numberText(factor_) + " "
                    + std::to_string(static_cast<int>(std::lround(v))) + ">%";
            stage_ = Stage::Target;
            return CommandStatus::Continue;
        }
        return Command::onValue(ctx, v);
    }

    CommandStatus onPoint(CommandContext& ctx, Vec2 p) override
    {
        Document& doc = ctx.document;
        if (stage_ == Stage::Viewport) {
            for (const Entity* e : doc.pickAll(p, ctx.pickTolerance))
                if (e->type() == EntityType::Viewport) {
                    code_ = "%<SCALA " + std::to_string(e->id()) + ">%";
                    stage_ = Stage::Target;
                    return CommandStatus::Continue;
                }
            ctx.message("Nessuna finestra in quel punto.");
            return CommandStatus::Continue;
        }
        if (stage_ == Stage::Object) {
            const Entity* e = doc.pick(p, ctx.pickTolerance);
            double value = 0.0;
            const bool ok = e && (kind_ == "AREA" ? entityArea(*e, value) : entityLength(*e, value));
            if (!ok) {
                ctx.message(kind_ == "AREA" ? "Serve un oggetto chiuso (polilinea chiusa, cerchio, ellisse, tratteggio)."
                                            : "Serve una linea, un arco, un cerchio, una polilinea, un'ellisse o una spline.");
                return CommandStatus::Continue;
            }
            object_ = e->id();
            stage_ = Stage::Factor;
            return CommandStatus::Continue;
        }
        if (stage_ != Stage::Target)
            return Command::onPoint(ctx, p);

        const FieldContext fields = currentFieldContext(doc);
        for (const Entity* e : doc.pickAll(p, ctx.pickTolerance)) {
            if (!isText(e))
                continue;
            auto copy = e->clone();
            appendField(*copy, code_, doc, fields);
            const EntityId id = e->id();
            std::vector<std::unique_ptr<Entity>> changed;
            changed.push_back(std::move(copy));
            doc.commit(std::move(changed), {id});
            ctx.message("Campo aggiunto al testo.");
            return CommandStatus::Finished;
        }
        auto text = std::make_unique<TextEntity>(p, textSizeSetting(), std::string());
        text->style = doc.currentTextStyle();
        text->setSpace(doc.activeSpace());
        appendField(*text, code_, doc, fields);
        ctx.message("Testo con il campo: " + text->text);
        doc.add(std::move(text));
        return CommandStatus::Finished;
    }

private:
    enum class Stage { Kind, DateFormat, Extension, Viewport, Object, Factor, Decimals, Target };

    CommandStatus chooseKind(CommandContext& ctx, const std::string& word)
    {
        if (word == "D" || word == "DATA") {
            stage_ = Stage::DateFormat;
        } else if (word == "N" || word == "NOMEFILE") {
            stage_ = Stage::Extension;
        } else if (word == "P" || word == "PERCORSO") {
            code_ = "%<PERCORSO>%";
            stage_ = Stage::Target;
        } else if (word == "F" || word == "FOGLIO") {
            code_ = "%<FOGLIO>%";
            stage_ = Stage::Target;
        } else if (word == "NU" || word == "NUMEROFOGLI" || word == "NUMFOGLI") {
            code_ = "%<NUMFOGLI>%";
            stage_ = Stage::Target;
        } else if (word == "S" || word == "SCALA") {
            stage_ = Stage::Viewport;
        } else if (word == "A" || word == "AREA") {
            kind_ = "AREA";
            stage_ = Stage::Object;
        } else if (word == "L" || word == "LUNGHEZZA") {
            kind_ = "LUNGHEZZA";
            stage_ = Stage::Object;
        } else {
            return Command::onKeyword(ctx, word);
        }
        return CommandStatus::Continue;
    }

    Stage stage_ = Stage::Kind;
    std::string code_;
    std::string kind_;
    EntityId object_ = 0;
    double factor_ = 1.0;
};

// ------------------------------------------------------------------ AGGIORNACAMPI

class UpdateFieldsCommand final : public Command {
public:
    std::string prompt() const override { return {}; }
    CommandStatus start(CommandContext& ctx) override
    {
        const FieldUpdate r = updateFields(ctx.document, currentFieldContext(ctx.document), true);
        if (r.texts == 0)
            ctx.message("Nessun testo con campi nel disegno.");
        else
            ctx.message("Campi aggiornati: " + std::to_string(r.changed) + " testi cambiati su " + std::to_string(r.texts)
                        + (r.detached > 0 ? "; " + std::to_string(r.detached)
                                                + " testi modificati a mano non hanno più i campi." : std::string(".")));
        return CommandStatus::Finished;
    }
};

} // namespace

void registerTextToolCommands(CommandManager& manager)
{
    manager.add("NUMERATESTI", {"NUMTESTI"}, [] { return std::make_unique<NumberTextsCommand>(); });
    manager.add("ALLINEATESTI", {"ALLTESTI"}, [] { return std::make_unique<AlignTextsCommand>(); });
    manager.add("UNISCITESTI", {"UNISCITESTO"}, [] { return std::make_unique<MergeTextsCommand>(); });
    manager.add("ALTEZZATESTI", {"ALTTESTI"}, [] { return std::make_unique<TextHeightCommand>(); });
    manager.add("GIUSTIFICATESTI", {"GIUSTTESTI"}, [] { return std::make_unique<JustifyTextsCommand>(); });
    manager.add("INSERISCICAMPO", {"CAMPO"}, [] { return std::make_unique<InsertFieldCommand>(); });
    manager.add("AGGIORNACAMPI", {"AGGCAMPI"}, [] { return std::make_unique<UpdateFieldsCommand>(); });
}

} // namespace cartesio
