// Filuna 2.5.120 (E3, parte Klipper): o agente Moonraker devolve o resultado REAL do Klipper, com o motivo da recusa em
// português simples, sem travar quem pediu. Documento: FILUNA/MARCAS/klipper-snapmaker.md.
//
// Os casos [FilunaKlipper] não usam rede. Os casos [MoonrakerFalso] falam com o Moonraker falso do laboratório
// (moonraker_falso.py) e só rodam com a variável FILUNA_MOONRAKER_FALSO (ex.: http://127.0.0.1:17125); sem ela, SKIP.
#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <cstdlib>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include <nlohmann/json.hpp>

#include "slic3r/Utils/IPrinterAgent.hpp"
#include "slic3r/Utils/MoonrakerPrinterAgent.hpp"
#include "slic3r/Utils/bambu_networking.hpp"

using namespace Slic3r;
using Resposta = MoonrakerPrinterAgent::RespostaKlipper;

TEST_CASE("Recusas comuns do Klipper viram frases simples", "[FilunaKlipper]")
{
    CHECK(MoonrakerPrinterAgent::motivo_em_portugues("Must home axis first: 0.000 0.000 0.000 [0.000]") == "Zere os eixos antes (botão Home).");
    CHECK(MoonrakerPrinterAgent::motivo_em_portugues("Extrude below minimum temp\nSee the 'min_extrude_temp' config option for details") ==
          "Aqueça o bico antes de extrudar (mínimo de 170 °C).");
    CHECK(MoonrakerPrinterAgent::motivo_em_portugues("Move out of range: 300.000 10.000 10.000 [0.000]") ==
          "Esse movimento passa do limite da impressora.");
    CHECK(MoonrakerPrinterAgent::motivo_em_portugues("Requested temperature (400.0) out of range (0.0:300.0)") ==
          "Temperatura fora do limite da impressora.");
    CHECK(MoonrakerPrinterAgent::motivo_em_portugues("Unknown command:\"FOO\"") == "A impressora não conhece este comando.");
    CHECK(MoonrakerPrinterAgent::motivo_em_portugues("Klippy Disconnected") == "O Klipper da impressora ainda não está pronto. Confira a tela dela.");
    CHECK(MoonrakerPrinterAgent::motivo_em_portugues("qualquer outra coisa") == "A impressora recusou o comando.");
}

TEST_CASE("A resposta do Moonraker vira feito, recusou, sem resposta ou sem conexão", "[FilunaKlipper]")
{
    CHECK(MoonrakerPrinterAgent::ler_resposta_klipper(200, "{\"result\":\"ok\"}", "").estado == Resposta::Estado::Feito);

    const Resposta recusa = MoonrakerPrinterAgent::ler_resposta_klipper(
        400, "{\"error\":{\"code\":400,\"message\":\"Must home axis first: 0.000 0.000 0.000 [0.000]\"}}", "");
    CHECK(recusa.estado == Resposta::Estado::Recusou);
    CHECK(recusa.motivo == "Zere os eixos antes (botão Home).");
    CHECK(recusa.texto_klipper == "Must home axis first: 0.000 0.000 0.000 [0.000]");

    const Resposta demora = MoonrakerPrinterAgent::ler_resposta_klipper(0, "", "curl:Timeout was reached:\n\n[Error 28]");
    CHECK(demora.estado == Resposta::Estado::SemResposta);

    // O texto do curl traz o endereço; o que fica guardado/registrado não
    const Resposta caiu = MoonrakerPrinterAgent::ler_resposta_klipper(
        0, "", "curl:Couldn't connect to server:\nFailed to connect to 10.0.0.5 port 7125: Connection refused\n[Error 7]");
    CHECK(caiu.estado == Resposta::Estado::SemConexao);
    CHECK(caiu.texto_klipper.find("10.0.0.5") == std::string::npos);
    CHECK(caiu.motivo.find("10.0.0.5") == std::string::npos);

    CHECK(MoonrakerPrinterAgent::ler_resposta_klipper(401, "", "").motivo.find("chave de acesso") != std::string::npos);
    CHECK(MoonrakerPrinterAgent::ler_resposta_klipper(503, "{\"error\":{\"code\":503,\"message\":\"Klippy Disconnected\"}}", "").motivo ==
          "O Klipper da impressora ainda não está pronto. Confira a tela dela.");
}

TEST_CASE("O prazo cobre os comandos que o Klipper demora para terminar", "[FilunaKlipper]")
{
    CHECK(MoonrakerPrinterAgent::prazo_do_gcode("G28") == 120);
    CHECK(MoonrakerPrinterAgent::prazo_do_gcode("CANCEL_PRINT") == 120);
    CHECK(MoonrakerPrinterAgent::prazo_do_gcode("M104 S200") == 15);
    CHECK(MoonrakerPrinterAgent::prazo_do_gcode("G91\nG1 X10 F3000\nG90") == 15);
}

TEST_CASE("Controles que dependem da configuração do Klipper", "[FilunaKlipper]")
{
    // Snapmaker U1 (u1-klipper 2.2.0, lava/printer.cfg): [led cavity_led], [fan_generic cavity_fan], fan_generic por bico
    const nlohmann::json u1 = MoonrakerPrinterAgent::capacidades_dos_objetos(
        {"extruder", "extruder1", "heater_bed", "led cavity_led", "fan_generic cavity_fan", "fan_generic e1_fan", "purifier"});
    CHECK(u1.value("luz", std::string()) == "SET_LED LED=cavity_led WHITE=1");
    CHECK(u1.value("luz_desligar", std::string()) == "SET_LED LED=cavity_led WHITE=0");
    CHECK(u1.value("ventilador_caixa", std::string()) == "cavity_fan");
    CHECK_FALSE(u1.contains("ventilador_aux"));
    CHECK(u1.value("extrudar", false));

    const nlohmann::json pino = MoonrakerPrinterAgent::capacidades_dos_objetos(
        {"extruder", "output_pin caselight", "fan_generic auxiliary_cooling_fan", "fan_generic chamber_fan", "neopixel sb_leds"});
    CHECK(pino.value("luz", std::string()) == "SET_PIN PIN=caselight VALUE=1");
    CHECK(pino.value("ventilador_aux", std::string()) == "auxiliary_cooling_fan");
    CHECK(pino.value("ventilador_caixa", std::string()) == "chamber_fan");

    // LED de estado não é luz; sem objeto, o controle não existe
    const nlohmann::json simples = MoonrakerPrinterAgent::capacidades_dos_objetos({"extruder", "heater_bed", "led status_led"});
    CHECK_FALSE(simples.contains("luz"));
    CHECK_FALSE(simples.contains("ventilador_caixa"));
    CHECK(MoonrakerPrinterAgent::capacidades_dos_objetos({}).empty());

    CHECK(MoonrakerPrinterAgent::gcode_extrudar(10) ==
          "SAVE_GCODE_STATE NAME=filuna_extrudar\nM83\nG1 E10.0 F300\nRESTORE_GCODE_STATE NAME=filuna_extrudar");
    CHECK(MoonrakerPrinterAgent::gcode_extrudar(-5) ==
          "SAVE_GCODE_STATE NAME=filuna_extrudar\nM83\nG1 E-5.0 F300\nRESTORE_GCODE_STATE NAME=filuna_extrudar");
}

namespace {

class AgenteLab : public MoonrakerPrinterAgent
{
public:
    explicit AgenteLab(const std::string& base, long prazo) : MoonrakerPrinterAgent("")
    {
        device_info.base_url = base;
        device_info.dev_id   = "lab";
        prazo_gcode_teste    = prazo;
        set_on_local_message_fn([this](std::string, std::string msg) {
            std::lock_guard<std::mutex> l(m);
            mensagens.push_back(msg);
        });
    }
    std::vector<std::string> copia()
    {
        std::lock_guard<std::mutex> l(m);
        return mensagens;
    }

private:
    std::mutex               m;
    std::vector<std::string> mensagens;
};

nlohmann::json esperar(const std::string& pedido, int segundos = 10)
{
    const auto fim = std::chrono::steady_clock::now() + std::chrono::seconds(segundos);
    for (;;) {
        nlohmann::json r = MoonrakerPrinterAgent::resultado_do_pedido("lab", pedido);
        if (r.value("estado", std::string()) != "esperando" && !r.empty())
            return r;
        if (std::chrono::steady_clock::now() > fim)
            return r;
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
}

std::string linha(const std::string& gcode, const std::string& pedido)
{
    return nlohmann::json{{"print", {{"command", "gcode_line"}, {"param", gcode}, {"sequence_id", pedido}}}}.dump();
}

} // namespace

TEST_CASE("Moonraker falso: aceita, recusa, demora e cai", "[FilunaKlipper][MoonrakerFalso]")
{
    const char* base = std::getenv("FILUNA_MOONRAKER_FALSO");
    if (base == nullptr || *base == '\0')
        SKIP("sem FILUNA_MOONRAKER_FALSO (Moonraker falso do laboratório)");
    AgenteLab ag(base, 2);

    SECTION("aceita: Home")
    {
        REQUIRE(ag.send_message("lab", linha("G28", "f1"), 0, 0) == BAMBU_NETWORK_SUCCESS);
        const auto r = esperar("f1");
        CHECK(r.value("estado", std::string()) == "feito");
        CHECK(r.value("ok", false));
        bool ack = false;
        for (const auto& m : ag.copia()) {
            const auto j = nlohmann::json::parse(m);
            if (j.contains("print") && j["print"].value("sequence_id", std::string()) == "f1")
                ack = j["print"].value("result", std::string()) == "success" && j["filuna_resultado"].value("estado", std::string()) == "feito";
        }
        CHECK(ack);
    }
    SECTION("recusa: mover sem zerar devolve o motivo do Klipper")
    {
        REQUIRE(ag.send_message("lab", linha("G91\nG1 X10 F3000\nG90", "f2"), 0, 0) == BAMBU_NETWORK_SUCCESS);
        const auto r = esperar("f2");
        CHECK(r.value("estado", std::string()) == "recusou");
        CHECK(r.value("motivo", std::string()) == "Zere os eixos antes (botão Home).");
        bool ack = false;
        for (const auto& m : ag.copia()) {
            const auto j = nlohmann::json::parse(m);
            if (j.contains("print") && j["print"].value("sequence_id", std::string()) == "f2")
                ack = j["print"].value("result", std::string()) == "failed" &&
                      j["print"].value("reason", std::string()) == "Zere os eixos antes (botão Home).";
        }
        CHECK(ack);
    }
    SECTION("demora: passa do prazo sem travar quem pediu")
    {
        const auto t0 = std::chrono::steady_clock::now();
        REQUIRE(ag.send_message("lab", linha("M109 S200", "f3"), 0, 0) == BAMBU_NETWORK_SUCCESS);
        CHECK(std::chrono::steady_clock::now() - t0 < std::chrono::milliseconds(500)); // volta na hora
        CHECK(MoonrakerPrinterAgent::resultado_do_pedido("lab", "f3").value("estado", std::string()) == "esperando");
        const auto r = esperar("f3");
        CHECK(r.value("estado", std::string()) == "sem_resposta");
    }
    SECTION("cai: a conexão fecha sem resposta")
    {
        REQUIRE(ag.send_message("lab", linha("CAI", "f4"), 0, 0) == BAMBU_NETWORK_SUCCESS);
        CHECK(esperar("f4").value("estado", std::string()) == "sem_conexao");
    }
    SECTION("Klipper fora do ar")
    {
        REQUIRE(ag.send_message("lab", linha("KLIPPY", "f5"), 0, 0) == BAMBU_NETWORK_SUCCESS);
        const auto r = esperar("f5");
        CHECK(r.value("estado", std::string()) == "recusou");
        CHECK(r.value("motivo", std::string()) == "O Klipper da impressora ainda não está pronto. Confira a tela dela.");
    }
    SECTION("temperatura e pausar também têm resultado")
    {
        REQUIRE(ag.send_message("lab", nlohmann::json{{"print", {{"command", "set_bed_temp"}, {"temp", 60}, {"sequence_id", "f6"}}}}.dump(), 0,
                                0) == BAMBU_NETWORK_SUCCESS);
        CHECK(esperar("f6").value("estado", std::string()) == "feito");
        REQUIRE(ag.send_message("lab", nlohmann::json{{"print", {{"command", "pause"}, {"sequence_id", "f7"}}}}.dump(), 0, 0) ==
                BAMBU_NETWORK_SUCCESS);
        CHECK(esperar("f7").value("estado", std::string()) == "feito");
    }
    SECTION("extrudar com o bico frio: o Klipper recusa e a tela recebe a frase")
    {
        REQUIRE(ag.send_message("lab", nlohmann::json{{"filuna", {{"command", "extrudar"}, {"mm", 10}, {"pedido", "f8"}}}}.dump(), 0, 0) ==
                BAMBU_NETWORK_SUCCESS);
        const auto r = esperar("f8");
        CHECK(r.value("estado", std::string()) == "recusou");
        CHECK(r.value("motivo", std::string()) == "Aqueça o bico antes de extrudar (mínimo de 170 °C).");
    }
    SECTION("pedido da tela do Filuna que não existe: diz a verdade")
    {
        CHECK(ag.send_message("lab", nlohmann::json{{"filuna", {{"command", "teleporte"}, {"pedido", "f9"}}}}.dump(), 0, 0) ==
              ORCA_NETWORK_ERR_CMD_NOT_SUPPORTED);
        CHECK(esperar("f9").value("estado", std::string()) == "nao_existe");
        // sem a lista de objetos (não conectou), luz também não existe
        CHECK(ag.send_message("lab", nlohmann::json{{"filuna", {{"command", "luz"}, {"ligar", true}, {"pedido", "f10"}}}}.dump(), 0, 0) ==
              ORCA_NETWORK_ERR_CMD_NOT_SUPPORTED);
    }
    SECTION("pedido automático do motor do Orca sem tradução: continua calado (sem janela do Orca)")
    {
        CHECK(ag.send_message("lab", nlohmann::json{{"print", {{"command", "algo_do_painel_nativo"}, {"sequence_id", "f11"}}}}.dump(), 0, 0) ==
              BAMBU_NETWORK_SUCCESS);
    }
}

TEST_CASE("Impressora desligada: sem conexão", "[FilunaKlipper][MoonrakerFalso]")
{
    const char* base = std::getenv("FILUNA_MOONRAKER_FALSO");
    if (base == nullptr || *base == '\0')
        SKIP("sem FILUNA_MOONRAKER_FALSO (Moonraker falso do laboratório)");
    AgenteLab ag("http://127.0.0.1:9", 2); // porta fechada
    REQUIRE(ag.send_message("lab", linha("G28", "g1"), 0, 0) == BAMBU_NETWORK_SUCCESS);
    CHECK(esperar("g1").value("estado", std::string()) == "sem_conexao");
}
