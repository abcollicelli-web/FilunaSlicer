// Filuna U1: conferência da geometria do G-code mede arcos G2/G3 de verdade (I/J, R e "arco" de raio zero),
// e só fica sem medir o arco que não diz onde fica o centro (o próprio firmware recusa esse).
#include <catch2/catch_test_macros.hpp>

#include "slic3r/Utils/FilunaGCodeSafety.hpp"

#include <string>

using namespace Slic3r::Filuna::Safety;

namespace {
// 5 camadas de um quadrado de 20 mm em X100..120 Y100..120
std::string base()
{
    std::string g = "G90\nM83\nG1 X100 Y100 Z0.2 F3000\n";
    for (int l = 0; l < 5; ++l)
        g += ";LAYER_CHANGE\nG1 Z" + std::to_string(0.2 + 0.2 * l) +
             "\nG1 X120 Y100 E1\nG1 X120 Y120 E1\nG1 X100 Y120 E1\nG1 X100 Y100 E1\n";
    return g;
}
} // namespace

TEST_CASE("Um arco com I e J e medido", "[FilunaGCodeSafety][Regression]")
{
    const Report r = inspect(base() + "G2 X120 Y100 I10 J0 E0.5\n");
    CHECK(r.decision == Report::Decision::Pass);
}

TEST_CASE("Um arco com R e medido e nao deixa a conferencia sem resposta", "[FilunaGCodeSafety][Regression]")
{
    CHECK(inspect(base() + "G3 X120 Y100 R10 E0.5\n").decision == Report::Decision::Pass);
    CHECK(inspect(base() + "G2 X140 Y100 R-20\n").decision == Report::Decision::Pass);
}

TEST_CASE("Uma subida em espiral de raio zero anda como linha reta", "[FilunaGCodeSafety][Regression]")
{
    CHECK(inspect(base() + "G17\nG3 Z1.6 I0 J0 P1 F600\n").decision == Report::Decision::Pass);
    CHECK(inspect(base() + "G17\nG3 Z1.6 I0.86 J0.5 P1 F600\n").decision == Report::Decision::Pass);
}

TEST_CASE("O centro do arco com R fica do lado que o sentido manda", "[FilunaGCodeSafety][Regression]")
{
    const std::string h = "G90\nM83\nG1 X0 Y5 Z0.2\nG1 X1 Y5 E1\nG1 X0 Y5\n";
    // G2 de (0,5) a (20,5) com R10 passa por cima (Y15): dentro da mesa
    CHECK(inspect(h + "G2 X20 Y5 R10\n").warnings.empty());
    // G3 com o mesmo R passa por baixo (Y-5): sai da mesa e avisa
    const Report fora = inspect(h + "G3 X20 Y5 R10\n");
    REQUIRE_FALSE(fora.warnings.empty());
    CHECK(fora.warnings.front().xyz[1] < 0);
}

TEST_CASE("Um arco sem centro continua sem medida", "[FilunaGCodeSafety][Regression]")
{
    const Report r = inspect(base() + "G2 X130 Y100\n");
    CHECK(r.decision == Report::Decision::Review);
    CHECK(r.explanation == "UNRESOLVED_GCODE_ARC");
}
