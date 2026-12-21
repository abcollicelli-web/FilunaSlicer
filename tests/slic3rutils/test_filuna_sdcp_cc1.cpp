// Elegoo Centauri Carbon 1 (SDCP): tradução dos controles da tela, motivos de recusa, câmera, arquivos, limpeza
// do Raio X, e (com a CC1 FALSA do laboratório ligada) a ida e volta de cada pedido com o Ack de verdade.
// Laboratório: /root/trabalho/lab-120-elegoo-cc1 (cc1_falsa.py + rodar-testes.sh). Sem a falsa, o caso de
// laboratório é pulado. Nenhum pedido vai para impressora real.

#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>
#include <thread>

#include <nlohmann/json.hpp>

#include "slic3r/Utils/FilunaCameraUrls.hpp"
#include "slic3r/Utils/FilunaElegooSDCPAgent.hpp"

using nlohmann::json;
using Slic3r::FilunaElegooSDCPAgent;
using Fim = FilunaElegooSDCPAgent::Fim;

namespace {
FilunaElegooSDCPAgent::Traducao tr(const json& f) { return FilunaElegooSDCPAgent::traduzir_controle(f); }
} // namespace

TEST_CASE("CC1: controles com prova publica viram o Cmd 403 com os campos exatos", "[filuna][sdcp]")
{
    auto t = tr({{"command", "bico"}, {"valor", 210}});
    CHECK(t.cmd == 403);
    CHECK(t.provado);
    CHECK(t.dados == json{{"TempTargetNozzle", 210}});
    CHECK(tr({{"command", "bico"}, {"valor", 999}}).dados == json{{"TempTargetNozzle", 320}});
    CHECK(tr({{"command", "mesa"}, {"valor", 60}}).dados == json{{"TempTargetHotbed", 60}});
    CHECK(tr({{"command", "mesa"}, {"valor", 150}}).dados == json{{"TempTargetHotbed", 110}});
    CHECK(tr({{"command", "ventilador"}, {"valor", 80}}).dados == json{{"TargetFanSpeed", {{"ModelFan", 80}}}});
    CHECK(tr({{"command", "ventilador_aux"}, {"valor", 30}}).dados == json{{"TargetFanSpeed", {{"AuxiliaryFan", 30}}}});
    CHECK(tr({{"command", "ventilador_caixa"}, {"valor", 130}}).dados == json{{"TargetFanSpeed", {{"BoxFan", 100}}}});
    CHECK(tr({{"command", "luz"}, {"ligar", true}}).dados == json{{"LightStatus", {{"SecondLight", 1}, {"RgbLight", {255, 255, 255}}}}});
    CHECK(tr({{"command", "luz"}, {"ligar", false}}).dados == json{{"LightStatus", {{"SecondLight", 0}, {"RgbLight", {0, 0, 0}}}}});
    for (int v = 0; v < 4; ++v) {
        auto s = tr({{"command", "velocidade"}, {"valor", v}});
        CHECK(s.cmd == 403);
        CHECK(s.so_imprimindo);
        CHECK(s.dados["PrintSpeedPct"] == json::array({50, 100, 130, 160})[v]);
    }
}

TEST_CASE("CC1: pausar, parar, continuar, arquivos e camera usam os Cmd do SDCP oficial", "[filuna][sdcp]")
{
    CHECK(tr({{"command", "pausar"}}).cmd == 129);
    CHECK(tr({{"command", "parar"}}).cmd == 130);
    CHECK(tr({{"command", "continuar"}}).cmd == 131);
    CHECK(tr({{"command", "arquivos"}}).cmd == 258);
    CHECK(tr({{"command", "arquivos"}}).dados == json{{"Url", "/local"}}); // pedido vazio derruba o firmware
    CHECK(tr({{"command", "camera"}}).cmd == 386);
    CHECK(tr({{"command", "camera"}}).dados == json{{"Enable", 1}});
    for (const char* c : {"pausar", "parar", "continuar", "arquivos", "camera"})
        CHECK(tr({{"command", c}}).provado);
}

TEST_CASE("CC1: o que nao tem prova nao sai (home, mover) e o que nao existe fica -1", "[filuna][sdcp]")
{
    auto h = tr({{"command", "home"}, {"eixos", "xyz"}});
    CHECK(h.cmd == 402);
    CHECK_FALSE(h.provado);
    CHECK(h.dados == json{{"Axis", "XYZ"}});
    auto m = tr({{"command", "mover"}, {"eixo", "z"}, {"distancia", 10}});
    CHECK(m.cmd == 401);
    CHECK_FALSE(m.provado);
    for (const char* c : {"camara", "extrudar", "recuar", "carregar", "descarregar", "emergencia", "pular_peca", "secar", "qualquer", ""}) {
        CHECK(tr({{"command", c}}).cmd == -1);
        CHECK_FALSE(tr({{"command", c}}).provado);
    }
    CHECK(tr(json::array()).cmd == -1);
}

TEST_CASE("CC1: motivo da recusa em portugues simples", "[filuna][sdcp]")
{
    CHECK(FilunaElegooSDCPAgent::motivo_ack(403, 0).empty());
    CHECK(FilunaElegooSDCPAgent::motivo_ack(128, 1).find("ocupada") != std::string::npos);
    CHECK(FilunaElegooSDCPAgent::motivo_ack(128, 2).find("não achou o arquivo") != std::string::npos);
    CHECK(FilunaElegooSDCPAgent::motivo_ack(128, 7).find("outro modelo") != std::string::npos);
    CHECK(FilunaElegooSDCPAgent::motivo_ack(386, 1).find("máximo") != std::string::npos);
    CHECK(FilunaElegooSDCPAgent::motivo_ack(386, 2).find("não tem câmera") != std::string::npos);
    CHECK(FilunaElegooSDCPAgent::motivo_ack(129, 1).find("recusou") != std::string::npos);
    CHECK(FilunaElegooSDCPAgent::motivo_ack(130, -1).find("sem confirmar") != std::string::npos);
    for (int a = 1; a < 9; ++a) // nenhum motivo mostra número de código
        CHECK(FilunaElegooSDCPAgent::motivo_ack(128, a).find_first_of("0123456789") == std::string::npos);
}

TEST_CASE("CC1: codigo de retorno de cada resultado", "[filuna][sdcp]")
{
    FilunaElegooSDCPAgent::Resultado r;
    r.fim = Fim::feito;
    CHECK(FilunaElegooSDCPAgent::codigo_de_retorno(r) == BAMBU_NETWORK_SUCCESS);
    r.fim = Fim::nao_existe;
    CHECK(FilunaElegooSDCPAgent::codigo_de_retorno(r) == ORCA_NETWORK_ERR_CMD_NOT_SUPPORTED);
    r.fim = Fim::recusou;
    CHECK(FilunaElegooSDCPAgent::codigo_de_retorno(r) == BAMBU_NETWORK_ERR_INVALID_RESULT);
    r.fim = Fim::sem_resposta;
    CHECK(FilunaElegooSDCPAgent::codigo_de_retorno(r) == BAMBU_NETWORK_ERR_TIMEOUT);
    r.fim = Fim::sem_conexao;
    CHECK(FilunaElegooSDCPAgent::codigo_de_retorno(r) == BAMBU_NETWORK_ERR_CONNECT_FAILED);
}

TEST_CASE("CC1: camera so no mesmo IP e por http", "[filuna][sdcp]")
{
    CHECK(FilunaElegooSDCPAgent::camera_do_video("http://10.0.0.5:3031/video", "10.0.0.5") == "http://10.0.0.5:3031/video");
    CHECK(FilunaElegooSDCPAgent::camera_do_video("10.0.0.5:3031/video", "10.0.0.5") == "http://10.0.0.5:3031/video");
    CHECK(FilunaElegooSDCPAgent::camera_do_video("http://10.0.0.6:3031/video", "10.0.0.5").empty());
    CHECK(FilunaElegooSDCPAgent::camera_do_video("http://10.0.0.55:3031/video", "10.0.0.5").empty());
    CHECK(FilunaElegooSDCPAgent::camera_do_video("rtsp://10.0.0.5/live", "10.0.0.5").empty());
    CHECK(FilunaElegooSDCPAgent::camera_do_video("https://exemplo.com/video", "10.0.0.5").empty());
    CHECK(FilunaElegooSDCPAgent::camera_do_video("", "10.0.0.5").empty());
    CHECK(FilunaElegooSDCPAgent::camera_do_video("xxxx", "10.0.0.5").empty());
}

TEST_CASE("CC1: lista de arquivos (258) so com arquivos, sem a pasta", "[filuna][sdcp]")
{
    json r = {{"Ack", 0}, {"FileList", {{{"name", "/local/pasta"}, {"type", 0}}, {{"name", "/local/peca.gcode"}, {"type", 1}}, {{"name", "b.gcode"}, {"type", 1}}}}};
    CHECK(FilunaElegooSDCPAgent::arquivos_do_258(r) == json::array({{{"nome", "peca.gcode"}}, {{"nome", "b.gcode"}}}));
    CHECK(FilunaElegooSDCPAgent::arquivos_do_258(json::object()).empty());
    CHECK(FilunaElegooSDCPAgent::arquivos_do_258(json{{"FileList", "x"}}).empty());
}

TEST_CASE("CC1: Raio X sem IP, MainboardID, MAC e serie", "[filuna][sdcp]")
{
    json a = {{"FirmwareVersion", "V1.1.46"}, {"MainboardIP", "10.0.0.5"}, {"MainboardID", "abc"}, {"MainboardMAC", "aa"}, {"SerialNumber", "s"}, {"Name", "CC1"}};
    const json l = FilunaElegooSDCPAgent::limpar_atributos(a);
    CHECK(l == json{{"FirmwareVersion", "V1.1.46"}, {"Name", "CC1"}});
    CHECK(l.dump().find("10.0.0.5") == std::string::npos);
}

TEST_CASE("CC1: estado lido vira ventiladores, luz, camara e velocidade", "[filuna][sdcp]")
{
    json st = {{"Status",
                {{"TempOfBox", 31.5},
                 {"CurrentFanSpeed", {{"ModelFan", 100}, {"AuxiliaryFan", 50}, {"BoxFan", 0}}},
                 {"LightStatus", {{"SecondLight", 1}}},
                 {"PrintInfo", {{"Status", 13}, {"PrintSpeedPct", 130}}}}}};
    const json p = FilunaElegooSDCPAgent::to_push_status(st)["print"];
    CHECK(p["gcode_state"] == "RUNNING");
    CHECK(p["chamber_temper"] == 31.5);
    CHECK(p["cooling_fan_speed"] == "15");
    CHECK(p["big_fan1_speed"] == "8");
    CHECK(p["big_fan2_speed"] == "0");
    CHECK(p["lights_report"] == json::array({{{"node", "chamber_light"}, {"mode", "on"}}}));
    CHECK(FilunaElegooSDCPAgent::ajustes_do_status(st) == json{{"ventilador", 100}, {"ventilador_aux", 50}, {"ventilador_caixa", 0}, {"velocidade", 2}});
    // relatório sem esses campos: nada inventado
    const json vazio = FilunaElegooSDCPAgent::to_push_status(json{{"Status", json::object()}})["print"];
    CHECK_FALSE(vazio.contains("cooling_fan_speed"));
    CHECK_FALSE(vazio.contains("lights_report"));
    CHECK(FilunaElegooSDCPAgent::ajustes_do_status(json::object()).empty());
}

TEST_CASE("CC1: sem conexao, pedido da tela responde 'fora da rede' e automatico continua em silencio", "[filuna][sdcp]")
{
    FilunaElegooSDCPAgent a("");
    CHECK(a.send_message_to_printer("x", R"({"filuna":{"command":"bico","valor":200}})", 0, 0) == BAMBU_NETWORK_ERR_CONNECT_FAILED);
    CHECK(a.ultimo_resultado()["motivo"] == "A impressora está desligada ou fora da rede.");
    CHECK(a.send_message_to_printer("x", R"({"filuna":{"command":"home"}})", 0, 0) == ORCA_NETWORK_ERR_CMD_NOT_SUPPORTED);
    CHECK(a.send_message_to_printer("x", R"({"print":{"command":"gcode_line","param":"M104 S200"}})", 0, 0) == BAMBU_NETWORK_SUCCESS);
    CHECK(a.send_message_to_printer("x", R"({"system":{"command":"ledctrl"}})", 0, 0) == BAMBU_NETWORK_SUCCESS);
}

// ------------------------------------------------------------------------------------------------------------------
// Laboratório: CC1 FALSA (cc1_falsa.py) em 127.0.0.1. Variáveis: FILUNA_CC1_FALSA_PORTA e FILUNA_CC1_FALSA_REGISTRO.
namespace {
json ler_registro(const char* caminho)
{
    std::ifstream f(caminho);
    std::stringstream s;
    s << f.rdbuf();
    return json::parse(s.str(), nullptr, false);
}
template<class F> bool esperar(F&& f, int ms = 3000)
{
    for (int i = 0; i < ms / 50; ++i) {
        if (f())
            return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    return f();
}
int controle(FilunaElegooSDCPAgent& a, const json& f) { return a.send_message_to_printer("LAB000CC1FALSA", json{{"filuna", f}}.dump(), 0, 0); }
} // namespace

TEST_CASE("CC1 FALSA: cada controle vai, volta com o Ack e a recusa tem motivo", "[filuna][sdcp][lab]")
{
    const char* porta = std::getenv("FILUNA_CC1_FALSA_PORTA");
    const char* reg   = std::getenv("FILUNA_CC1_FALSA_REGISTRO");
    if (porta == nullptr || reg == nullptr)
        SKIP("CC1 falsa desligada (rode /root/trabalho/lab-120-elegoo-cc1/rodar-testes.sh)");
    const std::string dev = "LAB000CC1FALSA";
    FilunaElegooSDCPAgent a("");
    Slic3r::PrinterConnectionParams p;
    p.dev_id = dev, p.host = "127.0.0.1", p.port = porta;
    REQUIRE(a.connect_printer(p) == BAMBU_NETWORK_SUCCESS);

    // câmera pedida uma vez ao conectar (386) e aceita só no mesmo IP
    REQUIRE(esperar([&] { return !Slic3r::Filuna::camera_url(dev).empty(); }));
    CHECK(Slic3r::Filuna::camera_url(dev) == "http://127.0.0.1:" + std::string(porta) + "/video");
    // Raio X: atributos sem IP, MainboardID, MAC e série
    REQUIRE(esperar([&] { return Slic3r::Filuna::diag(dev).find("atributos") != std::string::npos; }));
    CHECK(Slic3r::Filuna::diag(dev).find("127.0.0.1") == std::string::npos);
    CHECK(Slic3r::Filuna::diag(dev).find("LABSERIE") == std::string::npos);
    CHECK(Slic3r::Filuna::diag(dev).find("LAB000CC1FALSA") == std::string::npos);

    // ajustes com prova: Ack 0 -> sucesso
    CHECK(controle(a, {{"command", "bico"}, {"valor", 200}}) == BAMBU_NETWORK_SUCCESS);
    CHECK(a.ultimo_resultado()["ok"] == true);
    CHECK(controle(a, {{"command", "mesa"}, {"valor", 60}}) == BAMBU_NETWORK_SUCCESS);
    CHECK(controle(a, {{"command", "ventilador"}, {"valor", 50}}) == BAMBU_NETWORK_SUCCESS);
    CHECK(controle(a, {{"command", "ventilador_aux"}, {"valor", 40}}) == BAMBU_NETWORK_SUCCESS);
    CHECK(controle(a, {{"command", "ventilador_caixa"}, {"valor", 30}}) == BAMBU_NETWORK_SUCCESS);
    CHECK(controle(a, {{"command", "luz"}, {"ligar", true}}) == BAMBU_NETWORK_SUCCESS);
    // o estado volta com o que a impressora informa (ventiladores lidos, não o último pedido)
    REQUIRE(esperar([&] { return Slic3r::Filuna::ajustes(dev).find("\"ventilador_caixa\":30") != std::string::npos; }));

    // sem prova / não existe: não sai e a tela recebe "não existe"
    CHECK(controle(a, {{"command", "home"}, {"eixos", "xyz"}}) == ORCA_NETWORK_ERR_CMD_NOT_SUPPORTED);
    CHECK(a.ultimo_resultado()["motivo"] == "Este controle não existe nesta impressora.");
    CHECK(controle(a, {{"command", "mover"}, {"eixo", "x"}, {"distancia", 10}}) == ORCA_NETWORK_ERR_CMD_NOT_SUPPORTED);
    CHECK(controle(a, {{"command", "carregar"}}) == ORCA_NETWORK_ERR_CMD_NOT_SUPPORTED);
    CHECK(controle(a, {{"command", "emergencia"}}) == ORCA_NETWORK_ERR_CMD_NOT_SUPPORTED);
    // velocidade parada: recusa sem mandar nada
    CHECK(controle(a, {{"command", "velocidade"}, {"valor", 2}}) == BAMBU_NETWORK_ERR_INVALID_RESULT);
    CHECK(a.ultimo_resultado()["motivo"] == "Esta impressora só aceita este ajuste durante uma impressão.");
    CHECK(FilunaElegooSDCPAgent::resultado_de(dev) == a.ultimo_resultado()); // a tela lê pelo dev_id
    CHECK(FilunaElegooSDCPAgent::resultado_de("outra").empty());
    // comando automático que a CC1 não tem: silêncio, nada sai
    CHECK(a.send_message_to_printer(dev, R"({"print":{"command":"gcode_line","param":"G28"}})", 0, 0) == BAMBU_NETWORK_SUCCESS);
    // pausar parada (SIMULADO na falsa: Ack 1) -> recusa com motivo
    CHECK(a.send_message_to_printer(dev, R"({"print":{"command":"pause","sequence_id":"0"}})", 0, 0) == BAMBU_NETWORK_ERR_INVALID_RESULT);
    CHECK(a.ultimo_resultado()["motivo"].get<std::string>().find("recusou") != std::string::npos);

    // iniciar com arquivo que não existe na impressora: Ack 2 -> motivo
    Slic3r::PrintParams sp;
    sp.dst_file = "nao-existe.gcode";
    CHECK(a.start_sdcard_print(sp, {}, {}) == BAMBU_NETWORK_ERR_INVALID_RESULT);
    CHECK(a.ultimo_resultado()["motivo"].get<std::string>().find("não achou o arquivo") != std::string::npos);

    // enviar e imprimir: envio HTTP em pedaços com MD5 + 128 com Ack 0
    const std::string arq = std::string(reg) + ".peca.gcode";
    {
        std::ofstream o(arq, std::ios::binary);
        for (int i = 0; i < 1500000; ++i) // 1,5 MB: dois pedaços de 1 MB
            o.put(char('A' + i % 26));
    }
    Slic3r::PrintParams pp;
    pp.filename = arq, pp.dst_file = "peca.gcode";
    int ultimo_pct = -1;
    CHECK(a.start_local_print(pp, [&](int etapa, int c, std::string) { if (etapa == Slic3r::PrintingStageUpload) ultimo_pct = c; }, {}) == BAMBU_NETWORK_SUCCESS);
    CHECK(ultimo_pct == 100);
    std::remove(arq.c_str());
    // imprimindo: velocidade agora vale; arquivos lista a peça enviada
    CHECK(controle(a, {{"command", "velocidade"}, {"valor", 3}}) == BAMBU_NETWORK_SUCCESS);
    CHECK(controle(a, {{"command", "arquivos"}}) == BAMBU_NETWORK_SUCCESS);
    CHECK(Slic3r::Filuna::arquivos(dev) == R"([{"nome":"peca.gcode"}])");
    // pausar imprimindo: Ack 0
    CHECK(a.send_message_to_printer(dev, R"({"print":{"command":"pause"}})", 0, 0) == BAMBU_NETWORK_SUCCESS);
    // continuar: a falsa não responde (SIMULADO) -> prazo de 3 s e motivo
    const auto t0 = std::chrono::steady_clock::now();
    CHECK(a.send_message_to_printer(dev, R"({"print":{"command":"resume"}})", 0, 0) == BAMBU_NETWORK_ERR_TIMEOUT);
    CHECK(std::chrono::steady_clock::now() - t0 >= std::chrono::milliseconds(2900));
    CHECK(a.ultimo_resultado()["motivo"] == "A impressora não respondeu em 3 s. Confira na tela dela.");
    // parar: a falsa responde sem RequestID (SIMULADO) -> o agente entrega ao pedido do mesmo Cmd
    CHECK(a.send_message_to_printer(dev, R"({"print":{"command":"stop"}})", 0, 0) == BAMBU_NETWORK_SUCCESS);

    a.disconnect_printer();

    // o que chegou na impressora: só Cmd conhecidos, todos com RequestID e tópico certos, nada que derrube a CC1
    const json r = ler_registro(reg);
    REQUIRE(r.is_array());
    int n403 = 0, n386 = 0;
    for (const auto& e : r) {
        if (e.value("inicio", false))
            continue;
        CHECK_FALSE(e.value("derrubou", true));
        CHECK(e.value("rid_ok", false));
        CHECK(e.value("topico_ok", false));
        const int c = e.value("cmd", -1);
        CHECK(c != 401);
        CHECK(c != 402);
        n403 += c == 403;
        n386 += c == 386;
    }
    CHECK(n403 == 7); // bico, mesa, 3 ventiladores, luz e a velocidade imprimindo (a parada não saiu)
    CHECK(n386 == 1); // câmera pedida uma vez só
}
