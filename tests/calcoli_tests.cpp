// Prove dei calcoli al posto dei numeri (core/Expression) e della loro lettura nella riga di comando
// (core/InputParser): operatori, funzioni in gradi, unità, limiti, errori in italiano, sintassi di prima
// invariata, comando CALCOLA e disegno di linee e cerchi con valori calcolati.
#include "core/Document.h"
#include "core/Entity.h"
#include "core/Expression.h"
#include "core/InputParser.h"
#include "core/commands/CommandManager.h"

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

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

bool approx(double a, double b, double eps = 1e-9) { return std::abs(a - b) <= eps; }
bool approx(Vec2 a, Vec2 b, double eps = 1e-9) { return approx(a.x, b.x, eps) && approx(a.y, b.y, eps); }

// Valore del calcolo, o NaN se non riesce (i casi d'errore sono provati a parte).
double calc(const char* text, double metersPerUnit = 0.0)
{
    ExpressionOptions o;
    o.metersPerUnit = metersPerUnit;
    const auto r = evaluateExpression(text, o);
    if (!r.value)
        std::printf("  (%s -> %s)\n", text, r.error.c_str());
    return r.value ? *r.value : std::nan("");
}

std::string errorOf(const char* text, double metersPerUnit = 0.0)
{
    ExpressionOptions o;
    o.metersPerUnit = metersPerUnit;
    const auto r = evaluateExpression(text, o);
    return r.value ? std::string() : r.error;
}

bool fails(const char* text, double metersPerUnit = 0.0) { return !errorOf(text, metersPerUnit).empty(); }

bool contains(const std::string& s, const char* part) { return s.find(part) != std::string::npos; }

void testOperators()
{
    CHECK(approx(calc("1+2*3"), 7));
    CHECK(approx(calc("(1+2)*3"), 9));
    CHECK(approx(calc("1200/3"), 400));
    CHECK(approx(calc("10-4-3"), 3));               // da sinistra
    CHECK(approx(calc("100/10/5"), 2));
    CHECK(approx(calc("2^3"), 8));
    CHECK(approx(calc("2^3^2"), 512));              // a destra
    CHECK(approx(calc("-2^2"), -4));                // la potenza prima del meno
    CHECK(approx(calc("(-2)^2"), 4));
    CHECK(approx(calc("2^-1"), 0.5));
    CHECK(approx(calc("-5"), -5));
    CHECK(approx(calc("--5"), 5));
    CHECK(approx(calc("+5"), 5));
    CHECK(approx(calc("3*-2"), -6));
    CHECK(approx(calc(" ( 1200 + 300 ) / 4 "), 375));
    CHECK(approx(calc("2.5"), 2.5));
    CHECK(approx(calc(".5"), 0.5));
    CHECK(approx(calc("5."), 5));
    CHECK(approx(calc("1e3"), 1000));
    CHECK(approx(calc("2.5E-2"), 0.025));
    CHECK(approx(calc("1e+2*2"), 200));
    CHECK(approx(calc("((((7))))"), 7));
}

void testFunctions()
{
    CHECK(approx(calc("sqrt(2)*100"), std::sqrt(2.0) * 100));
    CHECK(approx(calc("SQRT(16)"), 4));
    CHECK(approx(calc("Pi"), kPi));
    CHECK(approx(calc("2*pi*10"), 2 * kPi * 10));
    CHECK(calc("sin(180)") == 0.0);                 // esatti sui multipli di 90°
    CHECK(calc("cos(90)") == 0.0);
    CHECK(calc("sin(-90)") == -1.0);
    CHECK(calc("cos(720)") == 1.0);
    CHECK(approx(calc("sin(30)"), 0.5, 1e-12));
    CHECK(approx(calc("cos(60)"), 0.5, 1e-12));
    CHECK(approx(calc("tan(45)"), 1, 1e-12));
    CHECK(calc("tan(180)") == 0.0);
    CHECK(approx(calc("asin(0.5)"), 30, 1e-12));
    CHECK(approx(calc("acos(0)"), 90, 1e-12));
    CHECK(approx(calc("atan(1)"), 45, 1e-12));
    CHECK(approx(calc("atan(1,-1)"), 135, 1e-12));  // atan(y,x) con il quadrante giusto
    CHECK(approx(calc("abs(-3.5)"), 3.5));
    CHECK(approx(calc("round(2.5)"), 3));
    CHECK(approx(calc("round(-2.4)"), -2));
    CHECK(approx(calc("round(3.14159,2)"), 3.14));
    CHECK(approx(calc("min(4,2,8)"), 2));
    CHECK(approx(calc("max(4,2,8)"), 8));
    CHECK(approx(calc("max(1)"), 1));
    CHECK(approx(calc("max(1,2)*min(3,4)"), 6));
    CHECK(approx(calc("sqrt(3^2+4^2)"), 5));
}

void testUnits()
{
    // Disegno in millimetri (0.001 m per unità), in metri, in centimetri.
    CHECK(approx(calc("1.5m", 0.001), 1500));
    CHECK(approx(calc("20cm", 0.001), 200));
    CHECK(approx(calc("1m+20cm", 0.001), 1200));
    CHECK(approx(calc("1M + 5MM", 0.001), 1005));
    CHECK(approx(calc("(2+3)cm", 0.001), 50));
    CHECK(approx(calc("1200mm", 1.0), 1.2));
    CHECK(approx(calc("15cm", 0.01), 15));
    CHECK(approx(calc("2*1e3mm", 1.0), 2));
    CHECK(approx(metersPerInsUnit(4), 0.001));
    CHECK(approx(metersPerInsUnit(6), 1.0));
    CHECK(metersPerInsUnit(0) == 0.0);
    // Senza unità note il suffisso non si può convertire: errore chiaro, non un valore sbagliato.
    CHECK(contains(errorOf("1.5m"), "unità"));
    CHECK(fails("5km", 0.001));                     // solo mm, cm, m
    CHECK(fails("2pi", 0.001));                     // niente moltiplicazione sottintesa
}

void testErrors()
{
    CHECK(contains(errorOf("1/0"), "zero"));
    CHECK(contains(errorOf("1/(2-2)"), "zero"));
    CHECK(contains(errorOf("sqrt(-1)"), "negativo"));
    CHECK(contains(errorOf("asin(2)"), "-1 e 1"));
    CHECK(contains(errorOf("tan(90)"), "90"));
    CHECK(contains(errorOf("tan(-270)"), "90"));
    CHECK(contains(errorOf("(-8)^(1/3)"), "negativa"));
    CHECK(contains(errorOf("0^-1"), "zero"));
    CHECK(contains(errorOf("10^400"), "troppo grande"));       // infinito rifiutato
    CHECK(contains(errorOf("1e999"), "troppo grande"));
    CHECK(contains(errorOf("1e308*10"), "troppo grande"));
    CHECK(contains(errorOf("atan(0,0)"), "definito"));
    CHECK(contains(errorOf("(1+2"), "parentesi"));
    CHECK(contains(errorOf("max(1,2"), "parentesi"));
    CHECK(contains(errorOf("1+"), "incompleto"));
    CHECK(contains(errorOf("1+2)"), ")"));
    CHECK(contains(errorOf("pippo(2)"), "sconosciuta"));
    CHECK(contains(errorOf("x+1"), "sconosciuto"));
    CHECK(contains(errorOf("sqrt(1,2)"), "un valore"));
    CHECK(contains(errorOf("round(1,1.5)"), "decimali"));
    CHECK(contains(errorOf("min()"), "almeno"));
    CHECK(fails(""));
    CHECK(fails("   "));
    CHECK(fails("."));
    CHECK(fails("1..2"));
    CHECK(fails("1,5"));                            // la virgola non è un decimale né un operatore
    CHECK(fails("2em"));
    CHECK(fails("nan"));
    CHECK(fails("inf"));
    CHECK(fails("1 2"));
    CHECK(fails("é"));
    CHECK(fails("\xff\xfe"));

    // Limiti: annidamento e lunghezza.
    std::string deep(kMaxExpressionDepth + 5, '(');
    deep += "1" + std::string(kMaxExpressionDepth + 5, ')');
    CHECK(contains(errorOf(deep.c_str()), "annidato"));
    std::string ok(20, '(');
    ok += "1" + std::string(20, ')');
    CHECK(approx(calc(ok.c_str()), 1));
    CHECK(contains(errorOf(std::string(200, '-').append("1").c_str()), "annidato"));
    CHECK(contains(errorOf(std::string(5000, '(').c_str()), "lungo"));
    std::string longSum = "1";
    while (longSum.size() < kMaxExpressionLength - 2)
        longSum += "+1";
    CHECK(!fails(longSum.c_str()));
    CHECK(contains(errorOf((longSum + "+1+1").c_str()), "lungo"));
    std::string manyArgs = "max(1";
    for (int i = 0; i < 40; ++i)
        manyArgs += ",1";
    manyArgs += ")";
    CHECK(contains(errorOf(manyArgs.c_str()), "Troppi"));
}

// La sintassi di prima della riga di comando deve dare gli stessi risultati (copia delle prove di core_tests
// più i casi limite letti nel codice precedente).
void testOldSyntaxUnchanged()
{
    auto p = parseInput("10,20", std::nullopt);
    CHECK(p && p->kind == ParsedInput::Kind::Point && approx(p->point, {10, 20}));
    p = parseInput("@5,-3", Vec2{10, 20});
    CHECK(p && p->kind == ParsedInput::Kind::Point && approx(p->point, {15, 17}));
    p = parseInput("@10<90", Vec2{1, 1});
    CHECK(p && p->kind == ParsedInput::Kind::Point && approx(p->point, {1, 11}));
    p = parseInput("  2.5 ", std::nullopt);
    CHECK(p && p->kind == ParsedInput::Kind::Value && approx(p->value, 2.5));
    p = parseInput("_line", std::nullopt);
    CHECK(p && p->kind == ParsedInput::Kind::Word && p->word == "LINE");
    p = parseInput("", std::nullopt);
    CHECK(p && p->kind == ParsedInput::Kind::Empty);
    CHECK(!parseInput("1,2,3", std::nullopt));
    CHECK(!parseInput("10,abc", std::nullopt));

    p = parseInput("@", Vec2{3, 4});
    CHECK(p && p->kind == ParsedInput::Kind::Point && approx(p->point, {3, 4}));
    p = parseInput("@ 5 , 6", std::nullopt);              // senza ultimo punto: dall'origine
    CHECK(p && p->kind == ParsedInput::Kind::Point && approx(p->point, {5, 6}));
    p = parseInput("50<30", std::nullopt);
    CHECK(p && approx(p->point, {50 * std::cos(degToRad(30)), 50 * std::sin(degToRad(30))}));
    p = parseInput("-5,-3", std::nullopt);
    CHECK(p && approx(p->point, {-5, -3}));
    p = parseInput("+7", std::nullopt);
    CHECK(p && p->kind == ParsedInput::Kind::Value && approx(p->value, 7));
    p = parseInput("1e3", std::nullopt);
    CHECK(p && p->kind == ParsedInput::Kind::Value && approx(p->value, 1000));
    p = parseInput("-LAYER", std::nullopt);
    CHECK(p && p->kind == ParsedInput::Kind::Word && p->word == "-LAYER");
    p = parseInput("c", std::nullopt);
    CHECK(p && p->kind == ParsedInput::Kind::Word && p->word == "C");
    p = parseInput("-", std::nullopt);
    CHECK(p && p->kind == ParsedInput::Kind::Word && p->word == "-");
    p = parseInput("A1", std::nullopt);                    // parola con cifre che non è un calcolo
    CHECK(p && p->kind == ParsedInput::Kind::Word && p->word == "A1");
    p = parseInput("M2P", std::nullopt);
    CHECK(p && p->kind == ParsedInput::Kind::Word && p->word == "M2P");
    p = parseInput("PI", std::nullopt);                    // parola: potrebbe essere un'opzione
    CHECK(p && p->kind == ParsedInput::Kind::Word && p->word == "PI");
    p = parseInput("inf", std::nullopt);
    CHECK(p && p->kind == ParsedInput::Kind::Word);
    p = parseInput("10mm", std::nullopt);                  // senza unità note: resta la parola di prima
    CHECK(p && p->kind == ParsedInput::Kind::Word && p->word == "10MM");
    CHECK(!parseInput("_", std::nullopt));
    CHECK(!parseInput("@abc", std::nullopt));
    CHECK(!parseInput("1;2", std::nullopt));
}

void testInputWithCalculations()
{
    const Vec2 last{100, 50};
    auto p = parseInput("@1200/3,0", last);
    CHECK(p && p->kind == ParsedInput::Kind::Point && approx(p->point, {500, 50}));
    p = parseInput("100+50,200", std::nullopt);
    CHECK(p && p->kind == ParsedInput::Kind::Point && approx(p->point, {150, 200}));
    p = parseInput("@2*500<45", Vec2{0, 0});
    CHECK(p && approx(p->point, {1000 * std::cos(degToRad(45)), 1000 * std::sin(degToRad(45))}));
    p = parseInput("@1000/4,2*50", Vec2{0, 0});
    CHECK(p && approx(p->point, {250, 100}));
    p = parseInput("100<90+90", std::nullopt);              // il calcolo anche nell'angolo
    CHECK(p && approx(p->point, {-100, 0}, 1e-9));
    p = parseInput("max(1,2),3", std::nullopt);             // la virgola della funzione non separa
    CHECK(p && p->kind == ParsedInput::Kind::Point && approx(p->point, {2, 3}));
    p = parseInput("max(1,2)", std::nullopt);
    CHECK(p && p->kind == ParsedInput::Kind::Value && approx(p->value, 2));
    p = parseInput("min(10,20)<max(0,90)", std::nullopt);
    CHECK(p && p->kind == ParsedInput::Kind::Point && approx(p->point, {0, 10}, 1e-9));
    p = parseInput("sqrt(2)*100", std::nullopt);
    CHECK(p && p->kind == ParsedInput::Kind::Value && approx(p->value, std::sqrt(2.0) * 100));
    p = parseInput("2-1", std::nullopt);                    // prima era la parola "2-1"
    CHECK(p && p->kind == ParsedInput::Kind::Value && approx(p->value, 1));
    p = parseInput("(pi)", std::nullopt);
    CHECK(p && p->kind == ParsedInput::Kind::Value && approx(p->value, kPi));
    p = parseInput("-(3+2)", std::nullopt);
    CHECK(p && p->kind == ParsedInput::Kind::Value && approx(p->value, -5));
    p = parseInput("_2*3", std::nullopt);                   // "_" davanti a un calcolo: non è una parola
    CHECK(!p);

    ExpressionOptions mm;
    mm.metersPerUnit = 0.001;
    p = parseInput("10mm", std::nullopt, mm);
    CHECK(p && p->kind == ParsedInput::Kind::Value && approx(p->value, 10));
    p = parseInput("@1.2m,30cm", Vec2{0, 0}, mm);
    CHECK(p && approx(p->point, {1200, 300}));

    // Messaggi d'errore in italiano, con la parte sbagliata.
    std::string why;
    CHECK(!parseInput("1/0", std::nullopt, {}, &why) && contains(why, "zero"));
    CHECK(!parseInput("@10,sqrt(-1)", std::nullopt, {}, &why) && contains(why, "la Y") && contains(why, "negativo"));
    CHECK(!parseInput("10/0<30", std::nullopt, {}, &why) && contains(why, "la distanza"));
    CHECK(!parseInput("1,", std::nullopt, {}, &why) && contains(why, "Manca la Y"));
    CHECK(!parseInput("@5", std::nullopt, {}, &why) && contains(why, "relative"));
    CHECK(!parseInput("1.5m", std::nullopt, {}, &why) && contains(why, "unità"));
    p = parseInput("LINE", std::nullopt, {}, &why);
    CHECK(p && why.empty());
}

// Riga di comando simulata come in DrawingWidget::submit: testo -> punto, valore, parola o Invio.
struct Session {
    Document doc;
    std::vector<EntityId> selection;
    CommandContext ctx{doc, selection};
    CommandManager commands;
    std::vector<std::string> printed;

    Session()
    {
        registerBuiltinCommands(commands);
        ctx.print = [this](const std::string& s) { printed.push_back(s); };
    }

    void type(const std::string& text)
    {
        if (commands.isActive() && commands.active()->wantsText()) {
            if (text.empty())
                commands.enter(ctx);
            else
                commands.text(ctx, text);
            return;
        }
        const auto p = parseInput(text, ctx.lastPoint);
        CHECK(p.has_value());
        if (!p)
            return;
        switch (p->kind) {
        case ParsedInput::Kind::Empty: commands.enter(ctx); break;
        case ParsedInput::Kind::Word:
            if (commands.isActive())
                commands.keyword(ctx, p->word);
            else
                CHECK(commands.execute(p->word, ctx));
            break;
        case ParsedInput::Kind::Point: commands.point(ctx, p->point); break;
        case ParsedInput::Kind::Value: commands.value(ctx, p->value); break;
        }
    }
};

void testDrawingWithCalculations()
{
    Session s;
    for (const char* t : {"LINE", "0,0", "@1000/4,2*50", ""})
        s.type(t);
    CHECK(!s.commands.isActive());
    CHECK(s.doc.entities().size() == 1);
    if (s.doc.entities().size() == 1) {
        const auto* line = dynamic_cast<const LineEntity*>(s.doc.entities()[0].get());
        CHECK(line && approx(line->start, {0, 0}) && approx(line->end, {250, 100}));
    }

    for (const char* t : {"CIRCLE", "10,10", "sqrt(2)*100"})
        s.type(t);
    CHECK(s.doc.entities().size() == 2);
    if (s.doc.entities().size() == 2) {
        const auto* circle = dynamic_cast<const CircleEntity*>(s.doc.entities()[1].get());
        CHECK(circle && approx(circle->center, {10, 10}) && approx(circle->radius, std::sqrt(2.0) * 100));
    }
}

void testCalculatorCommand()
{
    Session s;
    CHECK(s.commands.execute("CALC", s.ctx));
    CHECK(s.commands.activeName() == "CALCOLA");
    CHECK(s.commands.active()->wantsText());
    s.type("(1200 + 300) / 4");
    CHECK(!s.commands.isActive());
    CHECK(!s.printed.empty() && s.printed.back() == "(1200 + 300) / 4 = 375");

    s.type("CALCOLA");
    s.type("sqrt(2)*100");
    CHECK(s.printed.back() == "sqrt(2)*100 = 141.421356237");

    // Un errore lascia il comando aperto per correggere; Invio a vuoto lo chiude.
    s.type("CALCOLA");
    s.type("1/0");
    CHECK(s.commands.isActive() && contains(s.printed.back(), "zero"));
    s.type("-0*5");
    CHECK(!s.commands.isActive() && s.printed.back() == "-0*5 = 0");
    s.type("CALCOLA");
    s.type("");
    CHECK(!s.commands.isActive());

    // Unità dal disegno: in un disegno in millimetri 1.5m vale 1500.
    s.ctx.metersPerUnit = 0.001;
    s.type("CALCOLA");
    s.type("1.5m + 20cm");
    CHECK(s.printed.back() == "1.5m + 20cm = 1700");
}

} // namespace

int main()
{
    testOperators();
    testFunctions();
    testUnits();
    testErrors();
    testOldSyntaxUnchanged();
    testInputWithCalculations();
    testDrawingWithCalculations();
    testCalculatorCommand();
    if (failures == 0)
        std::printf("calcoli_tests: tutte le prove superate\n");
    else
        std::printf("calcoli_tests: %d prove fallite\n", failures);
    return failures == 0 ? 0 : 1;
}
