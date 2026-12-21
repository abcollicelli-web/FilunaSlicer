// Resposta real dos controles da Elegoo Centauri Carbon 2 (etapa E3): o pedido fica "esperando" e vira
// "feito", "recusou" (com o motivo em português simples), "incerto" ou "sem_resposta" — sem esperar na linha da tela.
#include <catch2/catch_test_macros.hpp>

#include <string>

#include <nlohmann/json.hpp>

#include "slic3r/Utils/FilunaElegooCC2Agent.hpp"
#include "slic3r/Utils/bambu_networking.hpp"

using nlohmann::json;
using Slic3r::FilunaElegooCC2Agent;

namespace {
bool tem_digito(const std::string& s) { return s.find_first_of("0123456789") != std::string::npos; }
} // namespace

TEST_CASE("CC2 prazo de cada controle", "[filuna][cc2][resposta]")
{
    CHECK(FilunaElegooCC2Agent::prazo_ms("bico") == 15000);
    CHECK(FilunaElegooCC2Agent::prazo_ms("luz") == 15000);
    CHECK(FilunaElegooCC2Agent::prazo_ms("home") == 50000);
    CHECK(FilunaElegooCC2Agent::prazo_ms("mover") == 25000);
    CHECK(FilunaElegooCC2Agent::prazo_ms("carregar") == 300000);
    CHECK(FilunaElegooCC2Agent::prazo_ms("descarregar") == 300000);
    CHECK(FilunaElegooCC2Agent::prazo_ms("continuar") == 60000);
}

TEST_CASE("CC2 resposta da impressora vira feito, recusou ou incerto", "[filuna][cc2][resposta]")
{
    json ok = FilunaElegooCC2Agent::ler_resposta(json{{"error_code", 0}});
    CHECK(ok["estado"] == "feito");

    json ocupada = FilunaElegooCC2Agent::ler_resposta(json{{"error_code", 1009}});
    CHECK(ocupada["estado"] == "recusou");
    CHECK(ocupada["codigo"] == 1009);
    CHECK(ocupada["motivo"].get<std::string>().find("ocupada") != std::string::npos);
    CHECK_FALSE(tem_digito(ocupada["motivo"].get<std::string>())); // número só no registro

    json sem_codigo = FilunaElegooCC2Agent::ler_resposta(json::object());
    CHECK(sem_codigo["estado"] == "incerto");
    CHECK(FilunaElegooCC2Agent::ler_resposta(json()).value("estado", "") == "incerto");

    for (int c : {109, 1000, 1001, 1003, 1009, 1010, 1012, 1014, 1017, 1018, 1021, 1026, 1036, 4242}) {
        const std::string m = FilunaElegooCC2Agent::motivo_da_recusa(c);
        CHECK_FALSE(m.empty());
        CHECK_FALSE(tem_digito(m));
    }
    CHECK(FilunaElegooCC2Agent::motivo_da_recusa(0).empty());
}

TEST_CASE("CC2 guarda de resultados: resposta, prazo e resposta atrasada", "[filuna][cc2][resposta]")
{
    const std::string dev = "teste-cc2-guarda";
    FilunaElegooCC2Agent::registrar_pedido(dev, 10, "luz", 15000, 100.0);
    FilunaElegooCC2Agent::registrar_pedido(dev, 11, "bico", 15000, 100.0);
    FilunaElegooCC2Agent::registrar_pedido(dev, 12, "mesa", 15000, 100.0);

    json r = FilunaElegooCC2Agent::resultados(dev, 101.0);
    REQUIRE(r.size() == 3);
    CHECK(r[0]["pedido"] == 12); // o mais novo primeiro
    CHECK(r[0]["estado"] == "esperando");

    CHECK(FilunaElegooCC2Agent::registrar_resposta(dev, 10, json{{"error_code", 0}}));
    CHECK(FilunaElegooCC2Agent::registrar_resposta(dev, 11, json{{"error_code", 1009}}));
    CHECK_FALSE(FilunaElegooCC2Agent::registrar_resposta(dev, 99, json{{"error_code", 0}})); // não era controle
    CHECK_FALSE(FilunaElegooCC2Agent::registrar_resposta(dev, 10, json{{"error_code", 0}})); // já respondido

    r = FilunaElegooCC2Agent::resultados(dev, 110.0);
    CHECK(r[2]["estado"] == "feito");
    CHECK(r[1]["estado"] == "recusou");
    CHECK(r[1]["codigo"] == 1009);
    CHECK(r[0]["estado"] == "esperando"); // mesa: ainda no prazo

    r = FilunaElegooCC2Agent::resultados(dev, 116.0); // passou dos 15 s
    CHECK(r[0]["estado"] == "sem_resposta");
    CHECK(r[0]["motivo"].get<std::string>().find("15 s") != std::string::npos);

    // a resposta que chega depois do prazo ainda conta
    CHECK(FilunaElegooCC2Agent::registrar_resposta(dev, 12, json{{"error_code", 0}}));
    r = FilunaElegooCC2Agent::resultados(dev, 120.0);
    CHECK(r[0]["estado"] == "feito");
}

TEST_CASE("CC2 guarda de resultados fica só com os 8 últimos", "[filuna][cc2][resposta]")
{
    const std::string dev = "teste-cc2-oito";
    for (int i = 1; i <= 12; ++i)
        FilunaElegooCC2Agent::registrar_pedido(dev, i, "luz", 15000, 0.0);
    json r = FilunaElegooCC2Agent::resultados(dev, 1.0);
    REQUIRE(r.size() == 8);
    CHECK(r[0]["pedido"] == 12);
    CHECK(r[7]["pedido"] == 5);
    CHECK(FilunaElegooCC2Agent::resultados("teste-cc2-nenhum", 1.0).empty());
}

TEST_CASE("CC2 controle sem conexão volta erro na hora e fica sem_conexao", "[filuna][cc2][resposta]")
{
    FilunaElegooCC2Agent a("");
    const int r = a.send_message_to_printer("", json{{"filuna", {{"command", "luz"}, {"ligar", true}}}}.dump(), 0, 0);
    CHECK(r == BAMBU_NETWORK_ERR_CONNECT_FAILED);
    json lista = FilunaElegooCC2Agent::resultados("");
    REQUIRE_FALSE(lista.empty());
    CHECK(lista[0]["controle"] == "luz");
    CHECK(lista[0]["estado"] == "sem_conexao");
    // pausar também passa pela resposta real
    CHECK(a.send_message_to_printer("", json{{"print", {{"command", "pause"}}}}.dump(), 0, 0) == BAMBU_NETWORK_ERR_CONNECT_FAILED);
    CHECK(FilunaElegooCC2Agent::resultados("")[0]["controle"] == "pausar");
    // controle que a CC2 não tem: recusado na hora, sem pedido
    CHECK(a.send_message_to_printer("", json{{"filuna", {{"command", "extrudar"}}}}.dump(), 0, 0) == BAMBU_NETWORK_ERR_INVALID_HANDLE);
}

TEST_CASE("CC2 temperatura da câmara só para leitura", "[filuna][cc2][resposta]")
{
    json s{{"ztemperature_sensor", {{"temperature", 31.5}, {"measured_max_temperature", 40}}}};
    json p = FilunaElegooCC2Agent::to_push_status(s)["print"];
    CHECK(p["chamber_temper"].get<double>() == 31.5);
    CHECK_FALSE(FilunaElegooCC2Agent::to_push_status(json::object())["print"].contains("chamber_temper"));
}
