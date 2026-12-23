#include <catch2/catch_test_macros.hpp>

#include <string>

#include <nlohmann/json.hpp>

#include "slic3r/Utils/FilunaElegooCC2Agent.hpp"

using nlohmann::json;
using Slic3r::FilunaElegooCC2Agent;

namespace {
json leitura(int status, int sub = 0) { return json{{"machine_status", json{{"status", status}, {"sub_status", sub}}}}; }
std::string estado(const json& cc2, std::string& anterior, double agora, double& livre)
{
    const json p = FilunaElegooCC2Agent::estado_seguro(FilunaElegooCC2Agent::to_push_status(cc2), anterior, agora, livre);
    anterior     = p["print"].value("gcode_state", std::string());
    return anterior;
}
} // namespace

TEST_CASE("CC2 codigos reais viram o estado certo", "[filuna][cc2]")
{
    CHECK(FilunaElegooCC2Agent::to_push_status(leitura(1))["print"]["gcode_state"] == "IDLE");
    CHECK(FilunaElegooCC2Agent::to_push_status(leitura(2, 2075))["print"]["gcode_state"] == "RUNNING");
    CHECK(FilunaElegooCC2Agent::to_push_status(leitura(2, 2502))["print"]["gcode_state"] == "PAUSE");
    CHECK(FilunaElegooCC2Agent::to_push_status(leitura(2, 2077))["print"]["gcode_state"] == "FINISH");
    CHECK(FilunaElegooCC2Agent::to_push_status(leitura(14))["print"]["gcode_state"] == "FAILED");
    CHECK(FilunaElegooCC2Agent::to_push_status(leitura(3, 1133))["print"]["gcode_state"] == "INCERTO");
}

TEST_CASE("CC2 status inesperado ou leitura parcial no meio da impressao nao vira livre", "[filuna][cc2]")
{
    std::string ant;
    double      livre = 0;
    REQUIRE(estado(leitura(2, 2075), ant, 0, livre) == "RUNNING");
    CHECK(estado(leitura(3, 1133), ant, 1, livre) == "RUNNING");   // troca de cor do Canvas
    CHECK(estado(leitura(5), ant, 2, livre) == "RUNNING");         // nivelamento
    CHECK(estado(json::object(), ant, 3, livre) == "RUNNING");     // leitura sem machine_status
    CHECK(estado(leitura(99), ant, 4, livre) == "RUNNING");        // código desconhecido
}

TEST_CASE("CC2 livre so depois de confirmar alguns segundos", "[filuna][cc2]")
{
    std::string ant;
    double      livre = 0;
    estado(leitura(2, 2075), ant, 0, livre);
    CHECK(estado(leitura(1), ant, 10, livre) == "RUNNING");   // 1ª leitura livre: ainda não fecha o trabalho
    CHECK(estado(leitura(2, 2075), ant, 12, livre) == "RUNNING");
    CHECK(livre == 0);                                         // voltou a imprimir: zera a contagem
    CHECK(estado(leitura(1), ant, 20, livre) == "RUNNING");
    CHECK(estado(leitura(1), ant, 20 + FilunaElegooCC2Agent::LIVRE_CONFIRMA_S + 1, livre) == "IDLE");
    CHECK(estado(leitura(3), ant, 40, livre) == "PREPARE");   // fora da impressão, ocupado não é "livre"
}

TEST_CASE("CC2 alerta com nome e sem numero", "[filuna][cc2]")
{
    CHECK(FilunaElegooCC2Agent::texto_do_erro({707}, false).find("tampa frontal") != std::string::npos);
    CHECK(FilunaElegooCC2Agent::texto_do_erro({704}, true).rfind("Pausa automática", 0) == 0);
    CHECK(FilunaElegooCC2Agent::texto_do_erro({704}, false).find("nivelamento") != std::string::npos);
    const std::string d = FilunaElegooCC2Agent::texto_do_erro({9999}, false);
    CHECK(d.find_first_of("0123456789") == std::string::npos);
}

// 2.5.122 (FILUNA/MARCAS/elegoo-cc2.md seção 9): "ocupada" sem impressão; incerto sempre presente; série guardada por IP
TEST_CASE("CC2 2.5.122 incerto sempre presente e so com ocupada fora da impressao", "[filuna][cc2]")
{
    std::string ant;
    double      livre = 0;
    // leitura livre: incerto existe e é false (o acompanhamento mescla relatórios: um true antigo não pode ficar)
    json p = FilunaElegooCC2Agent::estado_seguro(FilunaElegooCC2Agent::to_push_status(leitura(1)), ant, 0, livre);
    REQUIRE(p["print"].contains("filuna_incerto"));
    CHECK(p["print"]["filuna_incerto"] == false);
    // ocupada parada (código 12, sem impressão): PREPARE com incerto
    p = FilunaElegooCC2Agent::estado_seguro(FilunaElegooCC2Agent::to_push_status(leitura(12)), ant, 1, livre);
    CHECK(p["print"]["gcode_state"] == "PREPARE");
    CHECK(p["print"]["filuna_incerto"] == true);
    // sem machine_status e sem impressão anterior: também ocupada
    std::string ant2;
    p = FilunaElegooCC2Agent::estado_seguro(FilunaElegooCC2Agent::to_push_status(json::object()), ant2, 0, livre);
    CHECK(p["print"]["gcode_state"] == "PREPARE");
    CHECK(p["print"]["filuna_incerto"] == true);
    // no meio da impressão continua RUNNING (incerto, mas não "ocupada")
    std::string ant3 = "RUNNING";
    p = FilunaElegooCC2Agent::estado_seguro(FilunaElegooCC2Agent::to_push_status(leitura(3, 1133)), ant3, 0, livre);
    CHECK(p["print"]["gcode_state"] == "RUNNING");
}

TEST_CASE("CC2 2.5.122 serie guardada por IP vale 10 min e esquece na falha", "[filuna][cc2]")
{
    const double t0 = 1000;
    CHECK(FilunaElegooCC2Agent::serie_lembrada("10.0.0.9", t0).empty());
    FilunaElegooCC2Agent::lembrar_serie("10.0.0.9", "ip-10.0.0.9", t0); // id de cadastro pelo IP não é série
    CHECK(FilunaElegooCC2Agent::serie_lembrada("10.0.0.9", t0).empty());
    FilunaElegooCC2Agent::lembrar_serie("10.0.0.9", "F01ABC", t0);
    CHECK(FilunaElegooCC2Agent::serie_lembrada("10.0.0.9", t0 + 5) == "F01ABC");
    FilunaElegooCC2Agent::lembrar_serie("10.0.0.9", "", t0);              // vazio não apaga
    CHECK(FilunaElegooCC2Agent::serie_lembrada("10.0.0.9", t0 + 5) == "F01ABC");
    CHECK(FilunaElegooCC2Agent::serie_lembrada("10.0.0.9", t0 + FilunaElegooCC2Agent::SERIE_VALE_S + 1).empty()); // velha
    FilunaElegooCC2Agent::lembrar_serie("10.0.0.9", "F01ABC", t0);
    FilunaElegooCC2Agent::esquecer_serie("10.0.0.9");                    // conexão falhou ou caiu
    CHECK(FilunaElegooCC2Agent::serie_lembrada("10.0.0.9", t0 + 5).empty());
}
