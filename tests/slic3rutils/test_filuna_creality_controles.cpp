// Agente Creality (2.5.120): regras do comando com resposta real (CrealityPrintAgent.hpp, creality_regras), sem rede.
// Moonraker primeiro; o canal 9999 da Creality só quando não há Moonraker; recusa do Klipper em português simples;
// extrudar/recuar só com o bico a 170 °C ou mais. As respostas abaixo têm o formato do Moonraker (o mesmo do falso em
// /root/trabalho/lab-120-creality/moonraker_falso.py).
#include <catch2/catch_test_macros.hpp>

#include "slic3r/Utils/CrealityPrintAgent.hpp"

#include <string>
#include <vector>

using namespace Slic3r::creality_regras;

namespace {

struct Falso
{
    std::vector<RespostaHttp> respostas_post; // na ordem
    RespostaHttp              resposta_get{200, R"({"result":{"eventtime":1.0,"status":{"extruder":{"temperature":215.3}}}})", {}};
    bool                      canal_ok = true;
    std::vector<std::string>  caminhos_post, corpos_post, canal_enviados;
    std::vector<int>          tempos;
    int                       gets = 0;

    PostFn post()
    {
        return [this](const std::string& c, const std::string& corpo, int t) {
            caminhos_post.push_back(c);
            corpos_post.push_back(corpo);
            tempos.push_back(t);
            RespostaHttp r = respostas_post.empty() ? RespostaHttp{200, R"({"result":"ok"})", {}} : respostas_post.front();
            if (!respostas_post.empty())
                respostas_post.erase(respostas_post.begin());
            return r;
        };
    }
    GetFn get()
    {
        return [this](const std::string&, int) {
            ++gets;
            return resposta_get;
        };
    }
    Canal9999 canal()
    {
        return [this](const std::string& g, std::string& erro) {
            canal_enviados.push_back(g);
            if (!canal_ok)
                erro = "Connection refused";
            return canal_ok;
        };
    }
};

const char* RECUSA_HOME = R"({"error":{"code":400,"message":"Must home axis first: 0.000 0.000 0.000 [0.000]","traceback":"..."}})";

} // namespace

TEST_CASE("Creality: Moonraker confirmou -> feito, sem canal 9999", "[filuna][creality]")
{
    Falso f;
    const Resultado r = executar("G28", f.post(), f.get(), f.canal());
    CHECK(r.ok);
    CHECK(r.confirmado);
    CHECK(r.caminho == "moonraker");
    CHECK(r.motivo.empty());
    REQUIRE(f.caminhos_post.size() == 1);
    CHECK(f.caminhos_post[0] == "/printer/gcode/script");
    CHECK(f.corpos_post[0] == R"({"script":"G28"})");
    CHECK(f.tempos[0] == 180); // home: espera longa (antes 10 s)
    CHECK(f.canal_enviados.empty());
}

TEST_CASE("Creality: recusa do Klipper volta em portugues e NAO repete pela 9999", "[filuna][creality]")
{
    Falso f;
    f.respostas_post = {RespostaHttp{400, RECUSA_HOME, {}}};
    const Resultado r = executar("G91\nG1 X10 F3000\nG90", f.post(), f.get(), f.canal());
    CHECK_FALSE(r.ok);
    CHECK(r.motivo == "Zere os eixos antes (botão Home).");
    CHECK(r.detalhe.find("Must home axis first") == 0);
    CHECK(f.canal_enviados.empty());
    CHECK(f.tempos[0] == 30);
}

TEST_CASE("Creality: pedido chegou mas a resposta demorou -> nao repete (evita mover duas vezes)", "[filuna][creality]")
{
    Falso f;
    f.respostas_post = {RespostaHttp{0, {}, "curl:Timeout was reached:\nOperation timed out after 180001 milliseconds with 0 bytes received\n[Error 28]"}};
    const Resultado r = executar("G28", f.post(), f.get(), f.canal());
    CHECK_FALSE(r.ok);
    CHECK(r.motivo.find("não respondeu a tempo") != std::string::npos);
    CHECK(f.canal_enviados.empty());
}

TEST_CASE("Creality: sem Moonraker (KE de fabrica) -> canal 9999, enviado sem confirmacao", "[filuna][creality]")
{
    for (const RespostaHttp& sem : {RespostaHttp{404, "<html>404</html>", {}},
                                    RespostaHttp{0, {}, "curl:Couldn't connect to server:\nFailed to connect\n[Error 7]"},
                                    RespostaHttp{0, {}, "curl:Timeout was reached:\nConnection timed out after 5001 milliseconds\n[Error 28]"},
                                    RespostaHttp{502, "<html>Bad Gateway</html>", {}},
                                    RespostaHttp{0, {}, "sem endereço do Moonraker [Error 3]"}}) {
        Falso f;
        f.respostas_post = {sem};
        const Resultado r = executar("M140 S60", f.post(), f.get(), f.canal());
        CHECK(r.ok);
        CHECK_FALSE(r.confirmado);
        CHECK(r.caminho == "9999");
        REQUIRE(f.canal_enviados.size() == 1);
        CHECK(f.canal_enviados[0] == "M140 S60");
    }
}

TEST_CASE("Creality: sem Moonraker e sem 9999 -> motivo simples", "[filuna][creality]")
{
    Falso f;
    f.respostas_post = {RespostaHttp{404, {}, {}}};
    f.canal_ok       = false;
    const Resultado r = executar("M140 S60", f.post(), f.get(), f.canal());
    CHECK_FALSE(r.ok);
    CHECK(r.caminho == "nenhum");
    CHECK(r.motivo.find("não respondeu pela rede") != std::string::npos);
}

TEST_CASE("Creality: Moonraker com erro JSON 503 existe -> recusa dele, sem 9999", "[filuna][creality]")
{
    Falso f;
    f.respostas_post = {RespostaHttp{503, R"({"error":{"code":503,"message":"Klippy Disconnected"}})", {}}};
    const Resultado r = executar("M104 S200", f.post(), f.get(), f.canal());
    CHECK_FALSE(r.ok);
    CHECK(r.motivo.find("Klipper da impressora ainda não está pronto") != std::string::npos);
    CHECK(f.canal_enviados.empty());
}

TEST_CASE("Creality: chave recusada (401) nao vai pela 9999", "[filuna][creality]")
{
    Falso f;
    f.respostas_post = {RespostaHttp{401, R"({"error":{"code":401,"message":"Unauthorized"}})", {}}};
    const Resultado r = executar("M104 S200", f.post(), f.get(), f.canal());
    CHECK_FALSE(r.ok);
    CHECK(r.motivo.find("chave de acesso") != std::string::npos);
    CHECK(f.canal_enviados.empty());
}

TEST_CASE("Creality: emergencia vai por /printer/emergency_stop", "[filuna][creality]")
{
    Falso f;
    const Resultado r = executar("M112", f.post(), f.get(), f.canal());
    CHECK(r.ok);
    REQUIRE(f.caminhos_post.size() == 1);
    CHECK(f.caminhos_post[0] == "/printer/emergency_stop");
    CHECK(f.tempos[0] == 5);
}

TEST_CASE("Creality: extrudar so com bico >= 170 C, lido da impressora antes", "[filuna][creality]")
{
    SECTION("bico frio: nem chega ao Moonraker")
    {
        Falso f;
        f.resposta_get    = RespostaHttp{200, R"({"result":{"status":{"extruder":{"temperature":24.6}}}})", {}};
        const Resultado r = executar("M83\nG1 E10 F300", f.post(), f.get(), f.canal());
        CHECK_FALSE(r.ok);
        CHECK(r.motivo == "O bico está a 25 °C. Aqueça até 170 °C ou mais antes de extrudar ou recuar.");
        CHECK(f.gets == 1);
        CHECK(f.caminhos_post.empty());
        CHECK(f.canal_enviados.empty());
    }
    SECTION("temperatura nao lida: nao manda")
    {
        Falso f;
        f.resposta_get    = RespostaHttp{0, {}, "[Error 7]"};
        const Resultado r = executar("M83\nG1 E-5 F300", f.post(), f.get(), f.canal());
        CHECK_FALSE(r.ok);
        CHECK(r.motivo.find("Não deu para ler a temperatura") != std::string::npos);
        CHECK(f.caminhos_post.empty());
        CHECK(f.canal_enviados.empty());
    }
    SECTION("bico quente: manda")
    {
        Falso f;
        const Resultado r = executar("M83\nG1 E10 F300", f.post(), f.get(), f.canal());
        CHECK(r.ok);
        CHECK(f.gets == 1);
        CHECK(f.corpos_post[0] == R"({"script":"M83\nG1 E10 F300"})");
    }
    SECTION("grande demais")
    {
        Falso f;
        const Resultado r = executar("M83\nG1 E80 F300", f.post(), f.get(), f.canal());
        CHECK_FALSE(r.ok);
        CHECK(r.motivo == "Extrusão grande demais de uma vez (no máximo 50 mm).");
    }
    SECTION("sem extrusao: nao le temperatura")
    {
        Falso f;
        executar("G92 E0\nG1 X10", f.post(), f.get(), f.canal());
        CHECK(f.gets == 0);
    }
}

TEST_CASE("Creality: deteccao de extrusao", "[filuna][creality]")
{
    CHECK(tem_extrusao("G1 E5"));
    CHECK(tem_extrusao("g1 x1 e-2 ; recuo"));
    CHECK(tem_extrusao("M83\nG0 E1"));
    CHECK_FALSE(tem_extrusao("G92 E0"));
    CHECK_FALSE(tem_extrusao("G1 X10 ; E5 no comentario"));
    CHECK_FALSE(tem_extrusao("M104 S200"));
    CHECK(maior_extrusao_mm("G1 E5\nG1 E-12.5") == 12.5);
    CHECK(maior_extrusao_mm("G1 Eabc") > EXTRUSAO_MAX_MM); // valor estranho conta como enorme
}

TEST_CASE("Creality: traducao das recusas do Klipper", "[filuna][creality]")
{
    CHECK(traduzir_klipper("Extrude below minimum temp\nSee the 'min_extrude_temp' config option for details") ==
          "Aqueça o bico até 170 °C ou mais antes de extrudar ou recuar.");
    CHECK(traduzir_klipper("Move out of range: 300.000 0.000 0.000 [0.000]") == "Esse movimento passa do limite da impressora.");
    CHECK(traduzir_klipper("Requested temperature (350.0) out of range (0.0:300.0)") == "Essa temperatura passa do limite da impressora.");
    CHECK(traduzir_klipper("Printer is shutdown") ==
          "A impressora está em parada de emergência. Reinicie pela tela dela (Firmware Restart).");
    CHECK(traduzir_klipper("Print is not paused, resume aborted") == "A impressão não está pausada.");
    CHECK(traduzir_klipper("Print already paused") == "A impressão já está pausada.");
    CHECK(traduzir_klipper("Unknown command:\"FOO\"") == "A impressora não conhece esse comando.");
    CHECK(traduzir_klipper("algo novo") == "A impressora recusou o comando.");
}

TEST_CASE("Creality: tempo de espera por comando", "[filuna][creality]")
{
    CHECK(tempo_limite_s("G28 X Y") == 180);
    CHECK(tempo_limite_s("M109 S200") == 180);
    CHECK(tempo_limite_s("BOX_LOAD_MATERIAL") == 180);
    CHECK(tempo_limite_s("PAUSE") == 180);
    CHECK(tempo_limite_s("M104 S200") == 30);
    CHECK(tempo_limite_s("M112") == 5);
}

TEST_CASE("Creality: pedidos da tela que nao sao G-code comum", "[filuna][creality]")
{
    Pedido p = pedido_da_tela({{"command", "luz"}, {"ligar", true}});
    CHECK(p.gcode.empty());
    CHECK(p.params_9999 == nlohmann::json{{"lightSw", 1}});
    CHECK(pedido_da_tela({{"command", "luz"}, {"ligar", false}}).params_9999 == nlohmann::json{{"lightSw", 0}});

    p = pedido_da_tela({{"command", "extrudar"}, {"distancia", 10}});
    CHECK(p.gcode == "M83\nG1 E10 F300");
    p = pedido_da_tela({{"command", "recuar"}, {"distancia", 500}});
    CHECK(p.gcode == "M83\nG1 E-50 F300"); // limitado a 50 mm
    p = pedido_da_tela({{"command", "extrudar"}});
    CHECK(p.gcode == "M83\nG1 E10 F300");

    CHECK(pedido_da_tela({{"command", "ventilador_caixa"}, {"valor", 100}}).gcode == "M106 P1 S255");
    CHECK(pedido_da_tela({{"command", "ventilador_aux"}, {"valor", 50}}).gcode == "M106 P2 S127");

    // o Raio X manda {"filuna":{"command":"diagnostico"}} e espera o agente Moonraker responder: não é deste agente
    CHECK_FALSE(pedido_e_do_agente({{"command", "diagnostico"}, {"so_console", true}}));
    CHECK_FALSE(pedido_e_do_agente({{"command", "bico"}, {"valor", 200}}));
    CHECK_FALSE(pedido_e_do_agente(nlohmann::json()));
    for (const char* k : {"luz", "extrudar", "recuar", "ventilador_caixa", "ventilador_aux"})
        CHECK(pedido_e_do_agente({{"command", k}}));

    p = pedido_da_tela({{"command", "carregar"}});
    CHECK(p.gcode.empty());
    CHECK(p.params_9999.is_null());
    CHECK(p.recusa == "Este controle ainda não existe para esta impressora.");
}
