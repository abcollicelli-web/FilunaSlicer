#include <catch2/catch_test_macros.hpp>

#include <map>
#include <string>
#include <vector>

#include <boost/filesystem.hpp>
#include <boost/nowide/fstream.hpp>

#include "slic3r/Utils/FilunaGcodeFerramentas.hpp"

using namespace Slic3r;

// Caso Caio (18/12/2026): Kobra X com a entrada 1 vazia e o preto na entrada 4. O Filuna troca as ferramentas do
// G-code para as entradas escolhidas, porque a Anycubic em modo LAN imprime o filamento N pela entrada N.

TEST_CASE("so a linha de troca de ferramenta muda", "[FilunaGcodeFerramentas]")
{
    const std::map<int, int> mapa{{0, 3}, {1, 1}, {2, 2}};
    CHECK(Filuna::trocar_ferramenta_na_linha("T0", mapa) == "T3");
    CHECK(Filuna::trocar_ferramenta_na_linha("T0 ; change extruder", mapa) == "T3 ; change extruder");
    CHECK(Filuna::trocar_ferramenta_na_linha("T0\r", mapa) == "T3\r");
    CHECK(Filuna::trocar_ferramenta_na_linha("T1", mapa) == "T1");                          // mesma entrada
    CHECK(Filuna::trocar_ferramenta_na_linha("T7", mapa) == "T7");                          // fora do mapa
    CHECK(Filuna::trocar_ferramenta_na_linha("M204 P6500 R6500 T10000", mapa) == "M204 P6500 R6500 T10000");
    CHECK(Filuna::trocar_ferramenta_na_linha("; end of layer_num: 1, T: 0", mapa) == "; end of layer_num: 1, T: 0");
    CHECK(Filuna::trocar_ferramenta_na_linha("T0X", mapa) == "T0X");
    CHECK(Filuna::trocar_ferramenta_na_linha("TIMELAPSE_TAKE_FRAME", mapa) == "TIMELAPSE_TAKE_FRAME");
}

TEST_CASE("troca cruzada nao se embaralha", "[FilunaGcodeFerramentas]")
{
    const std::map<int, int> mapa{{0, 1}, {1, 0}};
    CHECK(Filuna::trocar_ferramenta_na_linha("T0", mapa) == "T1");
    CHECK(Filuna::trocar_ferramenta_na_linha("T1", mapa) == "T0");
}

TEST_CASE("paint_info no formato do Anycubic Slicer Next", "[FilunaGcodeFerramentas]")
{
    const std::string l = Filuna::linha_paint_info({{3, "PLA", "#1A1A1A"}, {1, "PLA", "E8D5B0"}, {3, "PLA", "000000"}});
    CHECK(l == "; paint_info = [{\"material_type\":\"PLA\",\"paint_color\":[26,26,26],\"paint_index\":3},"
               "{\"material_type\":\"PLA\",\"paint_color\":[232,213,176],\"paint_index\":1}]");
}

static std::string ler(const boost::filesystem::path& p)
{
    boost::nowide::ifstream in(p.string(), std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

static void gravar(const boost::filesystem::path& p, const std::string& t)
{
    boost::nowide::ofstream out(p.string(), std::ios::binary | std::ios::trunc);
    out << t;
}

TEST_CASE("arquivo inteiro: ferramentas e cabecalho trocados, o resto igual", "[FilunaGcodeFerramentas]")
{
    namespace fs        = boost::filesystem;
    const fs::path pasta = fs::temp_directory_path() / fs::unique_path("filuna-ferr-%%%%-%%%%");
    fs::create_directories(pasta);
    const std::string original =
        "; HEADER_BLOCK_START\n"
        "; total layer number: 2\n"
        "; paint_info = [{\"material_type\":\"PLA\",\"paint_color\":[0,0,0],\"paint_index\":0}]\n"
        "; HEADER_BLOCK_END\n"
        "M204 P6500 R6500 T10000\n"
        "T0\n"
        "G1 X10 Y10 E1\n"
        "T1 ; change extruder\n"
        "G1 X20 E2\n"
        "T2\n"
        "; end of layer_num: 1, T: 2\n"
        "; paint_info = [{\"material_type\":\"PLA\",\"paint_color\":[0,0,0],\"paint_index\":0}]\n"
        "M84";
    gravar(pasta / "a.gcode", original);
    std::string erro;
    int         trocas = -1;
    const std::map<int, int> mapa{{0, 3}, {1, 1}, {2, 2}};
    REQUIRE(Filuna::remapear_ferramentas((pasta / "a.gcode").string(), (pasta / "b.gcode").string(), mapa,
                                         {{3, "PLA", "000000"}, {1, "PLA", "E8D5B0"}, {2, "PLA", "8B5A2B"}}, erro, &trocas));
    CHECK(trocas == 1);
    const std::string novo = ler(pasta / "b.gcode");
    CHECK(novo ==
          "; HEADER_BLOCK_START\n"
          "; total layer number: 2\n"
          "; paint_info = [{\"material_type\":\"PLA\",\"paint_color\":[0,0,0],\"paint_index\":3},"
          "{\"material_type\":\"PLA\",\"paint_color\":[232,213,176],\"paint_index\":1},"
          "{\"material_type\":\"PLA\",\"paint_color\":[139,90,43],\"paint_index\":2}]\n"
          "; HEADER_BLOCK_END\n"
          "M204 P6500 R6500 T10000\n"
          "T3\n"
          "G1 X10 Y10 E1\n"
          "T1 ; change extruder\n"
          "G1 X20 E2\n"
          "T2\n"
          "; end of layer_num: 1, T: 2\n"
          "; paint_info = [{\"material_type\":\"PLA\",\"paint_color\":[0,0,0],\"paint_index\":3},"
          "{\"material_type\":\"PLA\",\"paint_color\":[232,213,176],\"paint_index\":1},"
          "{\"material_type\":\"PLA\",\"paint_color\":[139,90,43],\"paint_index\":2}]\n"
          "M84");

    // G-code do Filuna (sem paint_info): a linha entra no fim do cabeçalho; finais de linha do Windows ficam
    gravar(pasta / "c.gcode", "; HEADER_BLOCK_START\r\n; x\r\n; HEADER_BLOCK_END\r\nT0\r\nG1 E1\r\n");
    REQUIRE(Filuna::remapear_ferramentas((pasta / "c.gcode").string(), (pasta / "d.gcode").string(), {{0, 3}}, {{3, "PLA", "000000"}}, erro));
    CHECK(ler(pasta / "d.gcode") ==
          "; HEADER_BLOCK_START\r\n; x\r\n"
          "; paint_info = [{\"material_type\":\"PLA\",\"paint_color\":[0,0,0],\"paint_index\":3}]\r\n"
          "; HEADER_BLOCK_END\r\nT3\r\nG1 E1\r\n");

    CHECK_FALSE(Filuna::remapear_ferramentas((pasta / "nao-existe.gcode").string(), (pasta / "e.gcode").string(), mapa, {}, erro));
    CHECK(!erro.empty());
    fs::remove_all(pasta);
}
