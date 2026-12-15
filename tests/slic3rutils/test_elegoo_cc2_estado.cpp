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
    anterior     = p.value("gcode_state", std::string());
    return anterior;
}
} // namespace

TEST_CASE("CC2: códigos reais viram o estado certo", "[filuna][cc2]")
{
    CHECK(FilunaElegooCC2Agent::to_push_status(leitura(1))["gcode_state"] == "IDLE");
    CHECK(FilunaElegooCC2Agent::to_push_status(leitura(2, 2075))["gcode_state"] == "RUNNING");
    CHECK(FilunaElegooCC2Agent::to_push_status(leitura(2, 2502))["gcode_state"] == "PAUSE");
    CHECK(FilunaElegooCC2Agent::to_push_status(leitura(2, 2077))["gcode_state"] == "FINISH");
    CHECK(FilunaElegooCC2Agent::to_push_status(leitura(14))["gcode_state"] == "FAILED");
    CHECK(FilunaElegooCC2Agent::to_push_status(leitura(3, 1133))["gcode_state"] == "INCERTO");
}

TEST_CASE("CC2: status inesperado ou leitura parcial no meio da impressão não vira livre", "[filuna][cc2]")
{
    std::string ant;
    double      livre = 0;
    REQUIRE(estado(leitura(2, 2075), ant, 0, livre) == "RUNNING");
    CHECK(estado(leitura(3, 1133), ant, 1, livre) == "RUNNING");   // troca de cor do Canvas
    CHECK(estado(leitura(5), ant, 2, livre) == "RUNNING");         // nivelamento
    CHECK(estado(json::object(), ant, 3, livre) == "RUNNING");     // leitura sem machine_status
    CHECK(estado(leitura(99), ant, 4, livre) == "RUNNING");        // código desconhecido
}

TEST_CASE("CC2: livre só depois de confirmar alguns segundos", "[filuna][cc2]")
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
