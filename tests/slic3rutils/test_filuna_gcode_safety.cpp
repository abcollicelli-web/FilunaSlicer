// Filuna U1: conferência da geometria do G-code mede arcos G2/G3 de verdade (I/J, R e "arco" de raio zero),
// e só fica sem medir o arco que não diz onde fica o centro (o próprio firmware recusa esse).
#include <catch2/catch_test_macros.hpp>

#include "slic3r/Utils/FilunaGCodeSafety.hpp"

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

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

// ---------------------------------------------------------------------------------------------------------------
// 2.5.120 E0.4 (FILUNA/MOTOR-ORCA-SEGUNDO-PLANO.md): fotografia da trava antes da etapa "Trava". Nada aqui muda a regra
// (Utils/FilunaGCodeSafety.hpp). Quando um caso não dá o que o plano esperava, o teste fotografa o que a regra faz HOJE
// e o nome do caso começa com "ACHADO" — a etapa "Trava" troca a expectativa junto com a regra.
// Linhas: base() tem 33 linhas; a primeira linha acrescentada é a 34.

TEST_CASE("S1 ACHADO: deslocamento baixo que atravessa a peca fora de trecho critico nao e conferido", "[FilunaGCodeSafety]")
{
    // Plano: Block com a colisão na linha 35 (segundo G1). Hoje a regra só confere deslocamentos no fim da peça, perto
    // da purga final ou até 20 linhas depois de uma troca de ferramenta; este fica fora e passa.
    const Report r = inspect(base() + "G1 X110 Y90 Z0.5 F6000\nG1 X110 Y130\n");
    CHECK(r.decision == Report::Decision::Pass);
    CHECK(r.checked_travels == 0);
    CHECK(r.collisions.empty());
}

TEST_CASE("S2 troca de ferramenta seguida de deslocamento baixo bloqueia", "[FilunaGCodeSafety]")
{
    const Report r = inspect(base() + "T1\nG1 X110 Y90 Z0.5\nG1 X110 Y130\n");
    CHECK(r.decision == Report::Decision::Block);
    REQUIRE_FALSE(r.collisions.empty());
    CHECK(r.collisions.front().line == 36); // o segundo G1
}

TEST_CASE("S3 purga final baixa depois da ultima peca bloqueia", "[FilunaGCodeSafety]")
{
    const Report r = inspect(base() + "; stop printing object\nG1 X110 Y90 Z0.5\nG1 X110 Y130 F12000\n");
    CHECK(r.decision == Report::Decision::Block);
    REQUIRE_FALSE(r.collisions.empty());
    CHECK(r.collisions.front().line == 36);
}

TEST_CASE("S4 deslocamento acima da peca passa", "[FilunaGCodeSafety]")
{
    CHECK(inspect(base() + "G1 Z2\nG1 X110 Y130\n").decision == Report::Decision::Pass);
    // o mesmo dentro de um trecho crítico (depois de troca de ferramenta): conferido e liberado
    const Report r = inspect(base() + "T1\nG1 Z2\nG1 X110 Y130\n");
    CHECK(r.decision == Report::Decision::Pass);
    CHECK(r.checked_travels >= 1);
}

TEST_CASE("S5 arquivo grande demais nao e liberado", "[FilunaGCodeSafety]")
{
    const Report r = inspect(std::string(50u * 1024u * 1024u + 1u, ';'));
    CHECK(r.decision != Report::Decision::Pass);
    CHECK(r.explanation == "GCODE_EMPTY_OR_TOO_LARGE");
}

namespace {
// Pasta dos G-codes oficiais da U1 (FILUNA_CASOS_U1=/srv/filuna-homolog/res/paridade-snapmaker/casos). Vazio = pular.
std::string casos_u1()
{
    const char* p = std::getenv("FILUNA_CASOS_U1");
    return p != nullptr ? std::string(p) : std::string();
}

std::vector<std::string> ler_linhas(const std::string& caminho)
{
    std::vector<std::string> v;
    std::ifstream in(caminho, std::ios::binary);
    std::string l;
    while (std::getline(in, l))
        v.push_back(l);
    return v;
}

std::string juntar(const std::vector<std::string>& v)
{
    std::string s;
    for (const std::string& l : v)
        s += l + "\n";
    return s;
}
} // namespace

TEST_CASE("M1 ACHADO: deslocamento baixo inserido no meio dos G-codes oficiais da U1", "[FilunaGCodeSafety][U1Oficial]")
{
    const std::string pasta = casos_u1();
    if (pasta.empty())
        SKIP("FILUNA_CASOS_U1 não definida");
    for (const char* caso : {"073", "075", "076"}) {
        INFO("caso " << caso);
        std::vector<std::string> v = ler_linhas(pasta + "/" + caso + "/cubo-oficial-A/plate_1.gcode");
        REQUIRE_FALSE(v.empty());
        // 10ª linha ;LAYER_CHANGE e o X/Y do último G1 com E positivo (e com X e Y) antes dela
        size_t dez = 0, vistas = 0;
        for (size_t i = 0; i < v.size() && dez == 0; ++i)
            if (v[i].rfind(";LAYER_CHANGE", 0) == 0 && ++vistas == 10)
                dez = i;
        REQUIRE(dez > 0);
        double x = 0, y = 0;
        bool achou = false;
        for (size_t i = dez; i-- > 0 && !achou;) {
            const std::string code = v[i].substr(0, v[i].find(';'));
            if (code.rfind("G1 ", 0) != 0)
                continue;
            const auto w = words(code);
            if (w.count('E') && w.at('E') > 0 && w.count('X') && w.count('Y')) {
                x = w.at('X'), y = w.at('Y');
                achou = true;
            }
        }
        REQUIRE(achou);
        std::ostringstream a, b;
        a << "G1 X" << x << " Y" << y << " Z0.3 F6000";
        b << "G1 X" << x + 5 << " Y" << y;
        v.insert(v.begin() + dez + 1, {a.str(), b.str()});
        const size_t inserida = dez + 3; // número (1..n) da segunda linha inserida
        const Report r = inspect(juntar(v));
        INFO("decisao " << int(r.decision) << " " << r.explanation << " colisoes " << r.collisions.size()
                        << (r.collisions.empty() ? std::string() : " linha " + std::to_string(r.collisions.front().line))
                        << " inserida " << inserida);
        // Plano: Block com a colisão na linha inserida (±1). Hoje: a camada 10 não é trecho crítico (fim da peça,
        // purga final ou troca de ferramenta), então o deslocamento inserido não é conferido e nenhuma colisão aponta
        // para ele. Fotografado assim até a etapa "Trava".
        bool aponta = false;
        for (const Risk& c : r.collisions)
            if (c.line + 1 >= inserida && c.line <= inserida + 1)
                aponta = true;
        CHECK_FALSE(aponta);
    }
}

TEST_CASE("R1 relatorio dos 18 G-codes oficiais da U1", "[.][U1Relatorio]")
{
    const std::string pasta = casos_u1();
    if (pasta.empty())
        SKIP("FILUNA_CASOS_U1 não definida");
    static const char* const nomes[] = {"Pass", "Warn", "Block", "Review"};
    for (const char* caso : {"073", "075", "076"})
        for (const char* tipo : {"cubo", "cores"})
            for (const char* origem : {"oficial-A", "oficial-B", "compilado"}) {
                const std::string arq = pasta + "/" + caso + "/" + tipo + "-" + origem + "/plate_1.gcode";
                const std::vector<std::string> v = ler_linhas(arq);
                const Report r = inspect_file(arq);
                std::cout << "=== " << caso << "/" << tipo << "-" << origem << ": " << nomes[int(r.decision)] << " " << r.explanation
                          << " | extrusoes peca " << r.object_extrusions << " torre " << r.tower_extrusions << " deslocamentos conferidos "
                          << r.checked_travels << " colisoes " << r.collisions.size() << " avisos " << r.warnings.size() << "\n";
                auto mostrar = [&](const char* rot, const Risk& k) {
                    std::cout << "  " << rot << " linha " << k.line << " camada " << k.layer << " X" << k.xyz[0] << " Y" << k.xyz[1] << " Z"
                              << k.xyz[2] << " topo " << k.printed_z << " motivo " << k.reason << "\n";
                    const size_t de = k.line > 4 ? k.line - 4 : 0, ate = std::min(v.size(), size_t(k.line + 3));
                    for (size_t i = de; i < ate; ++i)
                        std::cout << (i + 1 == k.line ? "    > " : "      ") << (i + 1) << ": " << v[i] << "\n";
                };
                for (const Risk& k : r.collisions)
                    mostrar("COLISAO", k);
                for (const Risk& k : r.warnings)
                    mostrar("AVISO", k);
            }
    SUCCEED();
}
