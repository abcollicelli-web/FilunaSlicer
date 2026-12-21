// Filuna U1: conferência da geometria do G-code mede arcos G2/G3 de verdade (I/J, R e "arco" de raio zero),
// e só fica sem medir o arco que não diz onde fica o centro (o próprio firmware recusa esse).
// 2.5.120: regra nova A-D (chave filuna_u1_regra), conferência única do Imprimir e da Farm (seção 14 do
// FILUNA/MOTOR-ORCA-SEGUNDO-PLANO.md).
#include <catch2/catch_test_macros.hpp>

#include "slic3r/Utils/FilunaGCodeSafety.hpp"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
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
// 2.5.120 etapa "Trava" (FILUNA/MOTOR-ORCA-SEGUNDO-PLANO.md secao 14; casos da tabela 5.3 de FILUNA/MARCAS/klipper-snapmaker.md).
// inspect() sem Policy usa a regra NOVA (A-D). A regra de hoje (Antiga, chave filuna_u1_regra = 0) continua fotografada
// com regra_antiga(). Linhas: base() tem 33 linhas; a primeira linha acrescentada e a 34.

namespace {
Policy regra_antiga()
{
    Policy p;
    p.regra = Regra::Antiga;
    return p;
}

size_t linha_da_colisao(const Report& r) { return r.collisions.empty() ? 0 : r.collisions.front().line; }

const std::string S1 = "G1 X110 Y90 Z0.5 F6000\nG1 X110 Y130\n";
const std::string S2 = "T1\nG1 X110 Y90 Z0.5\nG1 X110 Y130\n";
const std::string S3 = "; stop printing object\nG1 X110 Y90 Z0.5\nG1 X110 Y130 F12000\n";
const std::string S4 = "G1 Z2\nG1 X110 Y130\n";
const std::string S6 = "T1\nG1 X110 Y100 Z0.5\n";
const std::string S7 = "G1 Z2\nG1 X110 Y100\nG1 Z0.5\n";
const std::string F1 = "T1\nG1 Z1.0\nG1 X110 Y90\nG1 X110 Y130\n";
const std::string F2 = "T1\nG1 Z1.2\nG1 X110 Y90\nG1 X110 Y130\n";
const std::string F3 = "; stop printing object\nG1 E-.8\n;WIPE_START\nG1 X105 Y100\n;WIPE_END\n";
} // namespace

TEST_CASE("S1 deslocamento baixo que atravessa a peca bloqueia (regra nova)", "[FilunaGCodeSafety]")
{
    const Report r = inspect(base() + S1);
    CHECK(r.decision == Report::Decision::Block);
    CHECK(linha_da_colisao(r) == 35); // o segundo G1
    // Regra antiga: fora de trecho critico nao confere (o achado da secao 12.3)
    const Report a = inspect(base() + S1, regra_antiga());
    CHECK(a.decision == Report::Decision::Pass);
    CHECK(a.checked_travels == 0);
}

TEST_CASE("S2 troca de ferramenta seguida de deslocamento baixo bloqueia", "[FilunaGCodeSafety]")
{
    const Report r = inspect(base() + S2);
    CHECK(r.decision == Report::Decision::Block);
    CHECK(linha_da_colisao(r) == 36);
    const Report a = inspect(base() + S2, regra_antiga());
    CHECK(a.decision == Report::Decision::Block);
    CHECK(linha_da_colisao(a) == 36);
}

TEST_CASE("S3 purga final baixa depois da ultima peca bloqueia", "[FilunaGCodeSafety]")
{
    const Report r = inspect(base() + S3);
    CHECK(r.decision == Report::Decision::Block);
    CHECK(linha_da_colisao(r) == 36);
    const Report a = inspect(base() + S3, regra_antiga());
    CHECK(a.decision == Report::Decision::Block);
    CHECK(linha_da_colisao(a) == 36);
}

TEST_CASE("S4 deslocamento acima da peca passa", "[FilunaGCodeSafety]")
{
    const Report r = inspect(base() + S4);
    CHECK(r.decision == Report::Decision::Pass);
    CHECK(r.checked_travels >= 1); // a regra nova confere e libera
    CHECK(inspect(base() + S4, regra_antiga()).decision == Report::Decision::Pass);
    const Report t = inspect(base() + "T1\n" + S4, regra_antiga());
    CHECK(t.decision == Report::Decision::Pass);
    CHECK(t.checked_travels >= 1);
}

TEST_CASE("S5 arquivo grande demais vai para revisao", "[FilunaGCodeSafety]")
{
    for (const Policy& p : {Policy(), regra_antiga()}) {
        const Report r = inspect(std::string(50u * 1024u * 1024u + 1u, ';'), p);
        CHECK(r.decision == Report::Decision::Review);
        CHECK(r.explanation == "GCODE_EMPTY_OR_TOO_LARGE");
    }
}

TEST_CASE("S6 troca de ferramenta e chegada direto dentro da peca bloqueia", "[FilunaGCodeSafety]")
{
    const Report r = inspect(base() + S6);
    CHECK(r.decision == Report::Decision::Block);
    CHECK(linha_da_colisao(r) == 35);
    CHECK(inspect(base() + S6, regra_antiga()).decision == Report::Decision::Block);
}

TEST_CASE("S7 descida so em Z para dentro da peca bloqueia (regra nova)", "[FilunaGCodeSafety]")
{
    const Report r = inspect(base() + S7);
    CHECK(r.decision == Report::Decision::Block);
    CHECK(linha_da_colisao(r) == 36);
    CHECK(inspect(base() + S7, regra_antiga()).decision == Report::Decision::Pass); // a antiga nao confere descida em Z
}

TEST_CASE("F1-F3 falsos alarmes de hoje passam na regra nova", "[FilunaGCodeSafety]")
{
    for (const std::string* f : {&F1, &F2, &F3}) {
        INFO(*f);
        CHECK(inspect(base() + *f).decision == Report::Decision::Pass);
        const Report a = inspect(base() + *f, regra_antiga());
        CHECK(a.decision == Report::Decision::Block); // fotografia da regra de hoje
        CHECK(linha_da_colisao(a) == 37);
    }
}

// ----- conferencia unica (Imprimir e Farm) -----

namespace {
std::string gravar_temp(const std::string& nome, const std::string& conteudo)
{
    const std::filesystem::path p = std::filesystem::temp_directory_path() / ("filuna-trava-" + nome);
    std::ofstream(p, std::ios::binary | std::ios::trunc) << conteudo;
    return p.string();
}
bool tem(const std::string& texto, const char* parte) { return texto.find(parte) != std::string::npos; }
} // namespace

TEST_CASE("Conferencia: so a U1 com a conferencia ligada e conferida", "[FilunaGCodeSafety][Conferencia]")
{
    const std::string batida = base() + S1;
    CHECK(eh_u1("Snapmaker U1"));
    CHECK(eh_u1(" snapmaker u1 "));
    CHECK_FALSE(eh_u1("Snapmaker A350"));
    const Conferencia outra = conferir_gcode("Creality K1", batida, true);
    CHECK(outra.liberado());
    CHECK_FALSE(outra.conferido);
    const Conferencia desligada = conferir_gcode("Snapmaker U1", batida, false);
    CHECK(desligada.liberado());
    CHECK_FALSE(desligada.conferido);
    const Conferencia u1 = conferir_gcode("Snapmaker U1", batida, true);
    CHECK(u1.conferido);
    CHECK(u1.decisao == Report::Decision::Block);
    CHECK(u1.codigo == "GCODE_TRAVEL_CROSSES_ALREADY_PRINTED_PART");
}

TEST_CASE("Conferencia: a chave escolhe a regra", "[FilunaGCodeSafety][Conferencia]")
{
    CHECK(conferir_gcode("Snapmaker U1", base() + F1, true, Regra::Nova).liberado());
    CHECK(conferir_gcode("Snapmaker U1", base() + F1, true, Regra::Antiga).decisao == Report::Decision::Block);
    CHECK(conferir_gcode("Snapmaker U1", base() + S1, true, Regra::Nova).decisao == Report::Decision::Block);
    CHECK(conferir_gcode("Snapmaker U1", base() + S1, true, Regra::Antiga).liberado());
}

TEST_CASE("Conferencia: mensagem ao cliente diz linha e altura, sem codigo", "[FilunaGCodeSafety][Conferencia]")
{
    const std::string arq = gravar_temp("s1.gcode", base() + S1);
    const Conferencia c   = conferir_envio("Snapmaker U1", arq, true, false);
    INFO(c.texto);
    CHECK(c.decisao == Report::Decision::Block);
    CHECK(tem(c.texto, "na linha 35 do G-code"));
    CHECK(tem(c.texto, "altura 0,50 mm"));
    CHECK(tem(c.texto, "chega a 1,00 mm"));
    CHECK(tem(c.texto, "O arquivo não foi alterado"));
    CHECK_FALSE(tem(c.texto, "GCODE_"));
    CHECK_FALSE(tem(c.texto, "TRAVEL"));
    const Conferencia falta = conferir_envio("Snapmaker U1", arq + ".nao-existe", true, false);
    CHECK(falta.decisao == Report::Decision::Review);
    CHECK(falta.codigo == "GCODE_FILE_NOT_READABLE");
    CHECK(tem(falta.texto, "não foi encontrado"));
    CHECK_FALSE(tem(falta.texto, "GCODE_"));
    const Conferencia grande = conferir_gcode("Snapmaker U1", std::string(50u * 1024u * 1024u + 1u, ';'), true);
    CHECK(tem(grande.texto, "passa de 50 MB"));
    std::filesystem::remove(arq);
}

TEST_CASE("Conferencia: 3MF e conferido pelo G-code da placa em vez de recusado", "[FilunaGCodeSafety][Conferencia]")
{
    Leitor l;
    int    placa_pedida = 0;
    std::string conteudo = base() + S4;
    l.placa_3mf = [&](const std::string&, int placa, std::string& gcode, std::string&) {
        placa_pedida = placa;
        gcode        = conteudo;
        return true;
    };
    const Conferencia ok = conferir_envio("Snapmaker U1", "projeto.gcode.3mf", true, true, Regra::Nova, 2, l);
    CHECK(ok.conferido);
    CHECK(ok.liberado());
    CHECK(placa_pedida == 2);
    conteudo = base() + S1;
    const Conferencia bate = conferir_envio("Snapmaker U1", "projeto.gcode.3mf", true, true, Regra::Nova, 1, l);
    CHECK(bate.decisao == Report::Decision::Block);
    CHECK(tem(bate.texto, "na linha 35"));
    // sem como abrir o 3MF (ou sem o G-code da placa): recusa com o motivo
    const Conferencia sem = conferir_envio("Snapmaker U1", "projeto.3mf", true, false);
    CHECK(sem.decisao == Report::Decision::Review);
    CHECK(sem.codigo == "PLATE_GCODE_NOT_IN_3MF");
    CHECK(tem(sem.texto, "G-code da placa"));
}

TEST_CASE("Farm: enviar_conferido so envia quando a conferencia libera", "[FilunaGCodeSafety][Conferencia][Farm]")
{
    const std::string batida = gravar_temp("farm-batida.gcode", base() + S1);
    const std::string boa    = gravar_temp("farm-boa.gcode", base() + S4);
    int               envios = 0;
    auto              enviar = [&envios] { ++envios; };
    const Conferencia b = enviar_conferido("Snapmaker U1", batida, true, false, Regra::Nova, enviar);
    CHECK(envios == 0);
    CHECK(b.decisao == Report::Decision::Block);
    CHECK_FALSE(b.texto.empty());
    const Conferencia p = enviar_conferido("Snapmaker U1", boa, true, false, Regra::Nova, enviar);
    CHECK(envios == 1);
    CHECK(p.liberado());
    // outra marca: envia sem conferir (como antes)
    enviar_conferido("Bambu Lab P1S", batida, true, false, Regra::Nova, enviar);
    CHECK(envios == 2);
    // conferencia desligada pelo cliente: envia
    enviar_conferido("Snapmaker U1", batida, false, false, Regra::Nova, enviar);
    CHECK(envios == 3);
    // regra antiga (chave 0) com S1: passa e envia (fotografia de hoje)
    enviar_conferido("Snapmaker U1", batida, true, false, Regra::Antiga, enviar);
    CHECK(envios == 4);
    std::filesystem::remove(batida);
    std::filesystem::remove(boa);
}

// ----- G-codes oficiais da U1 (so com FILUNA_CASOS_U1; sem ela, SKIP) -----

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

// M1 (centro=false): na 10a ;LAYER_CHANGE, "G1 X<x> Y<y> Z0.3 F6000" + "G1 X<x+5> Y<y>" com o X/Y do ultimo G1 com E
// positivo antes dela. M2 (centro=true): o segundo movimento vai ao centro da peca (media dos X/Y extrudados ate ali).
// Devolve o numero (1..n) da segunda linha inserida.
size_t mutante(std::vector<std::string>& v, bool centro)
{
    size_t dez = 0, vistas = 0;
    for (size_t i = 0; i < v.size() && dez == 0; ++i)
        if (v[i].rfind(";LAYER_CHANGE", 0) == 0 && ++vistas == 10)
            dez = i;
    REQUIRE(dez > 0);
    double x = 0, y = 0, sx = 0, sy = 0;
    size_t n = 0;
    for (size_t i = 0; i < dez; ++i) {
        const std::string code = v[i].substr(0, v[i].find(';'));
        if (code.rfind("G1 ", 0) != 0)
            continue;
        const auto w = words(code);
        if (w.count('E') && w.at('E') > 0 && w.count('X') && w.count('Y')) {
            x = w.at('X'), y = w.at('Y');
            sx += x, sy += y, ++n;
        }
    }
    REQUIRE(n > 0);
    std::ostringstream a, b;
    a << "G1 X" << x << " Y" << y << " Z0.3 F6000";
    if (centro)
        b << "G1 X" << sx / double(n) << " Y" << sy / double(n);
    else
        b << "G1 X" << x + 5 << " Y" << y;
    v.insert(v.begin() + dez + 1, {a.str(), b.str()});
    return dez + 3;
}

bool aponta(const Report& r, size_t inserida)
{
    for (const Risk& c : r.collisions)
        if (c.line + 1 >= inserida && c.line <= inserida + 1)
            return true;
    return false;
}
} // namespace

TEST_CASE("M1 e M2: deslocamento baixo inserido nos G-codes oficiais da U1 bloqueia na linha inserida", "[FilunaGCodeSafety][U1Oficial]")
{
    const std::string pasta = casos_u1();
    if (pasta.empty())
        SKIP("FILUNA_CASOS_U1 não definida");
    for (const char* caso : {"073", "075", "076"})
        for (bool centro : {false, true}) {
            INFO("caso " << caso << (centro ? " M2" : " M1"));
            std::vector<std::string> v = ler_linhas(pasta + "/" + caso + "/cubo-oficial-A/plate_1.gcode");
            REQUIRE_FALSE(v.empty());
            const size_t inserida = mutante(v, centro);
            const std::string g   = juntar(v);
            const Report r = inspect(g);
            INFO("decisao " << int(r.decision) << " " << r.explanation << " linha " << linha_da_colisao(r) << " inserida " << inserida);
            CHECK(r.decision == Report::Decision::Block);
            CHECK(aponta(r, inserida));
            // regra antiga: o deslocamento inserido nao e conferido (fotografia de hoje)
            CHECK_FALSE(aponta(inspect(g, regra_antiga()), inserida));
        }
}

TEST_CASE("Os 18 G-codes oficiais da U1 passam na regra nova", "[FilunaGCodeSafety][U1Oficial]")
{
    const std::string pasta = casos_u1();
    if (pasta.empty())
        SKIP("FILUNA_CASOS_U1 não definida");
    for (const char* caso : {"073", "075", "076"})
        for (const char* tipo : {"cubo", "cores"})
            for (const char* origem : {"oficial-A", "oficial-B", "compilado"}) {
                const std::string arq = pasta + "/" + caso + "/" + tipo + "-" + origem + "/plate_1.gcode";
                INFO(arq);
                const Report r = inspect_file(arq);
                INFO(r.explanation << " colisoes " << r.collisions.size() << " linha " << linha_da_colisao(r));
                CHECK(r.decision == Report::Decision::Pass);
                CHECK(r.checked_travels > 0);
                // regra antiga (fotografia de hoje): so 073 e 075 cubo passam
                const bool passa_hoje = std::string(tipo) == "cubo" && std::string(caso) != "076";
                CHECK((inspect_file(arq, regra_antiga()).decision == Report::Decision::Pass) == passa_hoje);
                // a conferencia unica (Imprimir e Farm) libera o arquivo oficial
                CHECK(conferir_envio("Snapmaker U1", arq, true, false).liberado());
            }
}

TEST_CASE("R1 relatorio dos 18 G-codes oficiais da U1", "[.][U1Relatorio]")
{
    const std::string pasta = casos_u1();
    if (pasta.empty())
        SKIP("FILUNA_CASOS_U1 não definida");
    static const char* const nomes[] = {"Pass", "Warn", "Block", "Review"};
    int contagem[2][4] = {{0, 0, 0, 0}, {0, 0, 0, 0}};
    for (const char* caso : {"073", "075", "076"})
        for (const char* tipo : {"cubo", "cores"})
            for (const char* origem : {"oficial-A", "oficial-B", "compilado"}) {
                const std::string arq = pasta + "/" + caso + "/" + tipo + "-" + origem + "/plate_1.gcode";
                const std::vector<std::string> v = ler_linhas(arq);
                for (int nova = 1; nova >= 0; --nova) {
                    Policy p;
                    p.regra = nova ? Regra::Nova : Regra::Antiga;
                    const Report r = inspect_file(arq, p);
                    ++contagem[nova][int(r.decision)];
                    std::cout << "=== " << (nova ? "nova   " : "antiga ") << caso << "/" << tipo << "-" << origem << ": "
                              << nomes[int(r.decision)] << " " << r.explanation << " | extrusoes peca " << r.object_extrusions
                              << " torre " << r.tower_extrusions << " deslocamentos conferidos " << r.checked_travels << " colisoes "
                              << r.collisions.size() << " avisos " << r.warnings.size() << "\n";
                    auto mostrar = [&](const char* rot, const Risk& k) {
                        std::cout << "  " << rot << " linha " << k.line << " camada " << k.layer << " X" << k.xyz[0] << " Y" << k.xyz[1]
                                  << " Z" << k.xyz[2] << " topo " << k.printed_z << " motivo " << k.reason << "\n";
                        const size_t de = k.line > 4 ? k.line - 4 : 0, ate = std::min(v.size(), size_t(k.line + 3));
                        for (size_t i = de; i < ate; ++i)
                            std::cout << (i + 1 == k.line ? "    > " : "      ") << (i + 1) << ": " << v[i] << "\n";
                    };
                    for (const Risk& k : r.collisions)
                        mostrar("COLISAO", k);
                    for (const Risk& k : r.warnings)
                        mostrar("AVISO", k);
                }
            }
    for (int nova = 1; nova >= 0; --nova)
        std::cout << "TOTAL " << (nova ? "nova  " : "antiga") << ": Pass " << contagem[nova][0] << " Warn " << contagem[nova][1]
                  << " Block " << contagem[nova][2] << " Review " << contagem[nova][3] << "\n";
    SUCCEED();
}
