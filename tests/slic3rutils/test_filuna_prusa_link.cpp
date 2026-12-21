// Agente Prusa (PrusaLink v1) do Filuna, 2.5.120: o que a API deixa fazer, com resposta real, e o que não existe.
// Casos [sem_rede]: classificação dos pedidos, motivos em português, armazenamento e lista de arquivos.
// Casos [lab]: contra o PrusaLink FALSO (/root/trabalho/lab-120-prusa/prusalink_falso.py, Digest igual ao Buddy).
// Sem a variável FILUNA_PRUSA_LAB_PORTA os casos [lab] são pulados (nunca falam com impressora real).
#include <catch2/catch_test_macros.hpp>

#include "slic3r/Utils/FilunaPrusaLinkAgent.hpp"
#include "slic3r/Utils/FilunaCameraUrls.hpp"

#include <boost/asio/connect.hpp>
#include <boost/asio/io_context.hpp>
#include <boost/asio/ip/tcp.hpp>
#include <boost/beast/core.hpp>
#include <boost/beast/http.hpp>
#include <boost/filesystem.hpp>

#include <cstdlib>
#include <fstream>
#include <string>

using namespace Slic3r;
using json   = nlohmann::json;
using Pedido = FilunaPrusaLinkAgent::Pedido;

namespace {

Pedido classe(const json& j)
{
    std::string t;
    return FilunaPrusaLinkAgent::classificar(j, t);
}

std::string porta_lab(const char* var)
{
    const char* p = std::getenv(var);
    return p ? std::string(p) : std::string();
}

// Rotas /_lab do PrusaLink falso (sem senha; só existem no laboratório)
json lab(const std::string& porta, const std::string& alvo)
{
    namespace http = boost::beast::http;
    boost::asio::io_context        ioc;
    boost::asio::ip::tcp::resolver res(ioc);
    boost::beast::tcp_stream       s(ioc);
    s.connect(res.resolve("127.0.0.1", porta));
    http::request<http::string_body> req{http::verb::get, alvo, 11};
    req.set(http::field::host, "127.0.0.1");
    http::write(s, req);
    boost::beast::flat_buffer         b;
    http::response<http::string_body> r;
    http::read(s, b, r);
    return json::parse(r.body(), nullptr, false);
}

int contagem(const json& e, const std::string& k) { return e["contagem"].value(k, 0); }

PrinterConnectionParams conexao(const std::string& porta, const std::string& senha)
{
    PrinterConnectionParams p;
    p.dev_id   = "prusa-lab";
    p.host     = "127.0.0.1";
    p.port     = porta;
    p.username = "maker";
    p.password = senha;
    return p;
}

std::string arquivo_temp(const std::string& nome)
{
    const auto c = boost::filesystem::temp_directory_path() / nome;
    std::ofstream(c.string(), std::ios::binary) << "; G-code de laboratório\nG28\n";
    return c.string();
}

} // namespace

TEST_CASE("PrusaLink: pedidos da tela, botões de trabalho e automáticos", "[filuna_prusa][sem_rede]")
{
    CHECK(classe(json{{"print", {{"command", "pause"}}}}) == Pedido::Pausar);
    CHECK(classe(json{{"print", {{"command", "resume"}}}}) == Pedido::Continuar);
    CHECK(classe(json{{"print", {{"command", "stop"}}}}) == Pedido::Parar);
    CHECK(classe(json{{"filuna", {{"command", "pausar"}}}}) == Pedido::Pausar);
    CHECK(classe(json{{"filuna", {{"command", "continuar"}}}}) == Pedido::Continuar);
    CHECK(classe(json{{"filuna", {{"command", "parar"}}}}) == Pedido::Parar);
    CHECK(classe(json{{"filuna", {{"command", "arquivos"}}}}) == Pedido::Arquivos);
    CHECK(classe(json{{"filuna", {{"command", "diagnostico"}}}}) == Pedido::Diagnostico);
    // o que a PrusaLink não tem, pedido pela tela do Filuna: "não existe"
    for (const char* t : {"bico", "mesa", "camara", "home", "mover", "extrudar", "recuar", "carregar", "descarregar", "luz",
                          "ventilador", "ventilador_aux", "ventilador_caixa", "velocidade", "emergencia", "pular_peca", "secar", ""}) {
        std::string tipo;
        CHECK(FilunaPrusaLinkAgent::classificar(json{{"filuna", {{"command", t}}}}, tipo) == Pedido::NaoExiste);
        CHECK(tipo == t);
    }
    // o que o motor do Orca manda sozinho: silêncio (nada de janela "não suportado")
    CHECK(classe(json{{"pushing", {{"command", "pushall"}}}}) == Pedido::Automatico);
    CHECK(classe(json{{"print", {{"command", "gcode_line"}, {"param", "M104 S200"}}}}) == Pedido::Automatico);
    CHECK(classe(json{{"info", {{"command", "get_version"}}}}) == Pedido::Automatico);
    CHECK(classe(json{{"system", {{"command", "ledctrl"}}}}) == Pedido::Automatico);
    CHECK(classe(json::array()) == Pedido::Automatico);
}

TEST_CASE("PrusaLink: motivo simples por código HTTP", "[filuna_prusa][sem_rede]")
{
    CHECK(FilunaPrusaLinkAgent::motivo_http(204, "pausar") == "Impressão pausada.");
    CHECK(FilunaPrusaLinkAgent::motivo_http(204, "continuar") == "Impressão continuando.");
    CHECK(FilunaPrusaLinkAgent::motivo_http(204, "parar") == "Impressão parada.");
    CHECK(FilunaPrusaLinkAgent::motivo_http(201, "enviar") == "Arquivo enviado para a impressora.");
    CHECK(FilunaPrusaLinkAgent::motivo_http(409, "pausar") == "A impressora só pausa durante uma impressão.");
    CHECK(FilunaPrusaLinkAgent::motivo_http(409, "continuar") == "A impressora só continua uma impressão que está pausada.");
    CHECK(FilunaPrusaLinkAgent::motivo_http(409, "parar") == "Não há impressão para parar.");
    CHECK(FilunaPrusaLinkAgent::motivo_http(404, "parar") == "Não há impressão em andamento agora (ela pode ter acabado).");
    CHECK(FilunaPrusaLinkAgent::motivo_http(404, "enviar") == "A impressora não achou o pendrive. Coloque o pendrive nela e tente de novo.");
    CHECK(FilunaPrusaLinkAgent::motivo_http(0, "pausar") == "A impressora não respondeu em 10 s. Confira se ela está ligada e na mesma rede.");
    CHECK(FilunaPrusaLinkAgent::motivo_http(401, "enviar").find("senha") != std::string::npos);
    // nenhum motivo leva número de código (o código fica só no registro)
    for (int c : {400, 401, 403, 404, 409, 413, 414, 500, 507})
        for (const char* a : {"pausar", "continuar", "parar", "enviar", "imprimir", "arquivos"})
            CHECK(FilunaPrusaLinkAgent::motivo_http(c, a).find(std::to_string(c)) == std::string::npos);
}

TEST_CASE("PrusaLink: armazenamento gravável e lista de arquivos", "[filuna_prusa][sem_rede]")
{
    // Buddy (basic_gets.cpp:482-497): pendrive "/usb/" e memória interna
    CHECK(FilunaPrusaLinkAgent::escolher_armazenamento(json::parse(
              R"({"storage_list":[{"path":"/usb/","name":"usb","type":"USB","read_only":false,"available":true}]})")) == "usb");
    CHECK(FilunaPrusaLinkAgent::escolher_armazenamento(json::parse(
              R"({"storage_list":[{"path":"/usb/","name":"usb","read_only":false,"available":false},
                                  {"path":"/internal/","name":"internal","type":"LOCAL","read_only":false,"available":true}]})")) == "internal");
    // PrusaLink do Raspberry (MK3): "/local" gravável, "/sdcard" só leitura
    CHECK(FilunaPrusaLinkAgent::escolher_armazenamento(json::parse(
              R"({"storage_list":[{"type":"SDCARD","path":"/sdcard","read_only":true,"available":true},
                                  {"type":"LOCAL","path":"/local","read_only":false,"available":true}]})")) == "local");
    CHECK(FilunaPrusaLinkAgent::escolher_armazenamento(json::object()) == "usb");
    CHECK(FilunaPrusaLinkAgent::escolher_armazenamento(json::parse(
              R"({"storage_list":[{"path":"/../x","read_only":false,"available":true}]})")) == "usb");

    const json pasta = json::parse(R"({"type":"FOLDER","children":[
        {"name":"A.BGC","display_name":"velho.bgcode","type":"PRINT_FILE","m_timestamp":100},
        {"name":"SUB","type":"FOLDER","m_timestamp":900},
        {"name":"B.BGC","display_name":"novo.bgcode","type":"PRINT_FILE","m_timestamp":500}]})");
    const json l = FilunaPrusaLinkAgent::arquivos_de(pasta);
    REQUIRE(l.size() == 2);
    CHECK(l[0]["nome"] == "novo.bgcode");
    CHECK(l[0]["impresso_em"] == 500);
    CHECK(l[1]["nome"] == "velho.bgcode");
    CHECK(FilunaPrusaLinkAgent::arquivos_de(json::object()).empty());
}

TEST_CASE("PrusaLink falso (Buddy): pausar, continuar, parar, enviar, arquivos e não existe", "[filuna_prusa][lab]")
{
    const std::string porta = porta_lab("FILUNA_PRUSA_LAB_PORTA");
    if (porta.empty())
        SKIP("sem PrusaLink falso (FILUNA_PRUSA_LAB_PORTA)");
    const std::string senha = porta_lab("FILUNA_PRUSA_LAB_SENHA");

    FilunaPrusaLinkAgent ag("");
    ag.set_poll_ms(100000); // o teste conduz; o relatório automático não interfere
    REQUIRE(ag.connect_printer(conexao(porta, senha)) == BAMBU_NETWORK_SUCCESS);

    // parada, sem trabalho: nada é mandado, motivo claro
    CHECK(ag.send_message_to_printer("prusa-lab", R"({"print":{"command":"pause","sequence_id":"0"}})", 0, 0) != BAMBU_NETWORK_SUCCESS);
    CHECK(ag.ultimo_resultado().motivo == "Não há impressão em andamento agora.");
    CHECK(ag.ultimo_resultado().http == -1);

    // controle que não existe, pedido pela tela: -7010 e NENHUM pedido à impressora
    // o relatório automático (GET /api/v1/status) pode chegar a qualquer hora: fica fora da conta
    auto sem_status = [](json e) { e["contagem"].erase("GET /api/v1/status"); return e["contagem"]; };
    const json antes = sem_status(lab(porta, "/_lab/estado"));
    CHECK(ag.send_message_to_printer("prusa-lab", R"({"filuna":{"command":"bico","valor":200}})", 0, 0) == ORCA_NETWORK_ERR_CMD_NOT_SUPPORTED);
    CHECK(ag.send_message_to_printer("prusa-lab", R"({"filuna":{"command":"mover","eixo":"z","distancia":10}})", 0, 0) ==
          ORCA_NETWORK_ERR_CMD_NOT_SUPPORTED);
    CHECK(ag.ultimo_resultado().motivo == "Este controle não existe na Prusa pela rede local (PrusaLink).");
    // automático do motor: silêncio e nenhum pedido
    CHECK(ag.send_message_to_printer("prusa-lab", R"({"print":{"command":"gcode_line","param":"M104 S200"}})", 0, 0) == BAMBU_NETWORK_SUCCESS);
    CHECK(sem_status(lab(porta, "/_lab/estado")) == antes);

    // enviar e imprimir (Print-After-Upload ?1)
    PrintParams pp;
    pp.filename = arquivo_temp("filuna_lab_cubo.gcode");
    pp.dst_file = "cubo lab.gcode";
    CHECK(ag.start_local_print(pp, nullptr, nullptr) == BAMBU_NETWORK_SUCCESS);
    CHECK(ag.ultimo_resultado().http == 201);
    json e = lab(porta, "/_lab/estado");
    CHECK(e["estado"] == "PRINTING");
    CHECK(e["arquivo"] == "cubo lab.gcode");
    CHECK(contagem(e, "PUT /api/v1/files/usb/cubo%20lab.gcode") >= 1);

    // pausar (204) e pausar de novo (409 com motivo)
    CHECK(ag.send_message_to_printer("prusa-lab", R"({"print":{"command":"pause"}})", 0, 0) == BAMBU_NETWORK_SUCCESS);
    CHECK(ag.ultimo_resultado().http == 204);
    CHECK(ag.ultimo_resultado().motivo == "Impressão pausada.");
    CHECK(lab(porta, "/_lab/estado")["estado"] == "PAUSED");
    CHECK(ag.send_message_to_printer("prusa-lab", R"({"print":{"command":"pause"}})", 0, 0) == BAMBU_NETWORK_ERR_SEND_MSG_FAILED);
    CHECK(ag.ultimo_resultado().http == 409);
    CHECK(ag.ultimo_resultado().motivo == "A impressora só pausa durante uma impressão.");

    // continuar (204)
    CHECK(ag.send_message_to_printer("prusa-lab", R"({"filuna":{"command":"continuar"}})", 0, 0) == BAMBU_NETWORK_SUCCESS);
    CHECK(lab(porta, "/_lab/estado")["estado"] == "PRINTING");

    // impressão trocada na tela da impressora: número antigo dá 404, o agente confere e para a certa
    lab(porta, "/_lab/trabalho?id=99");
    CHECK(ag.send_message_to_printer("prusa-lab", R"({"print":{"command":"stop"}})", 0, 0) == BAMBU_NETWORK_SUCCESS);
    CHECK(ag.ultimo_resultado().http == 204);
    CHECK(ag.ultimo_resultado().motivo == "Impressão parada.");
    CHECK(lab(porta, "/_lab/estado")["estado"] == "STOPPED");

    // arquivos: lista vai para a guarda do Filuna (cartão)
    CHECK(ag.send_message_to_printer("prusa-lab", R"({"filuna":{"command":"arquivos"}})", 0, 0) == BAMBU_NETWORK_SUCCESS);
    const json arqs = json::parse(Filuna::arquivos("prusa-lab"), nullptr, false);
    REQUIRE(arqs.is_array());
    REQUIRE(arqs.size() == 1);
    CHECK(arqs[0]["nome"] == "cubo lab.gcode");

    // só enviar (Print-After-Upload ?0) e depois imprimir o arquivo guardado (POST)
    pp.dst_file = "so enviar.gcode";
    CHECK(ag.start_send_gcode_to_sdcard(pp, nullptr, nullptr, nullptr) == BAMBU_NETWORK_SUCCESS);
    CHECK(lab(porta, "/_lab/estado")["estado"] == "STOPPED");
    CHECK(ag.start_sdcard_print(pp, nullptr, nullptr) == BAMBU_NETWORK_SUCCESS);
    CHECK(ag.ultimo_resultado().http == 204);
    CHECK(lab(porta, "/_lab/estado")["estado"] == "PRINTING");
    // imprimir com outra impressão em andamento: 409 e motivo
    CHECK(ag.start_sdcard_print(pp, nullptr, nullptr) != BAMBU_NETWORK_SUCCESS);
    CHECK(ag.ultimo_resultado().http == 409);
    CHECK(ag.send_message_to_printer("prusa-lab", R"({"print":{"command":"stop"}})", 0, 0) == BAMBU_NETWORK_SUCCESS);

    // a API do Buddy não tem câmera: rota responde 404 no falso, e o agente não pede câmera nenhuma
    CHECK(contagem(lab(porta, "/_lab/estado"), "GET /api/v1/cameras") == 0);
    ag.disconnect_printer();
}

TEST_CASE("PrusaLink falso: senha errada e impressora desligada", "[filuna_prusa][lab]")
{
    const std::string porta = porta_lab("FILUNA_PRUSA_LAB_PORTA");
    if (porta.empty())
        SKIP("sem PrusaLink falso (FILUNA_PRUSA_LAB_PORTA)");
    std::string msg;
    int         estado = -1;
    {
        FilunaPrusaLinkAgent ag("");
        ag.set_on_local_connect_fn([&](int st, std::string, std::string m) { estado = st, msg = m; });
        CHECK(ag.connect_printer(conexao(porta, "senha-errada")) == BAMBU_NETWORK_ERR_CONNECT_FAILED);
        CHECK(msg == "usuário ou senha da PrusaLink recusados");
        CHECK(msg.find("senha-errada") == std::string::npos);
    }
    {
        // porta fechada: falha rápida, sem travar
        FilunaPrusaLinkAgent ag("");
        CHECK(ag.connect_printer(conexao("1", "x")) == BAMBU_NETWORK_ERR_CONNECT_FAILED);
        CHECK(ag.send_message_to_printer("prusa-lab", R"({"print":{"command":"pause"}})", 0, 0) != BAMBU_NETWORK_SUCCESS);
        CHECK(ag.ultimo_resultado().http == 0);
        CHECK(ag.ultimo_resultado().motivo == "A impressora não respondeu em 10 s. Confira se ela está ligada e na mesma rede.");
    }
}

TEST_CASE("PrusaLink falso (Raspberry, MK3): envio vai para /local", "[filuna_prusa][lab]")
{
    const std::string porta = porta_lab("FILUNA_PRUSA_LAB_PORTA_RPI");
    if (porta.empty())
        SKIP("sem PrusaLink falso do Raspberry (FILUNA_PRUSA_LAB_PORTA_RPI)");
    FilunaPrusaLinkAgent ag("");
    ag.set_poll_ms(100000);
    REQUIRE(ag.connect_printer(conexao(porta, porta_lab("FILUNA_PRUSA_LAB_SENHA"))) == BAMBU_NETWORK_SUCCESS);
    PrintParams pp;
    pp.filename = arquivo_temp("filuna_lab_mk3.gcode");
    pp.dst_file = "mk3.gcode";
    CHECK(ag.start_send_gcode_to_sdcard(pp, nullptr, nullptr, nullptr) == BAMBU_NETWORK_SUCCESS);
    const json e = lab(porta, "/_lab/estado");
    CHECK(contagem(e, "PUT /api/v1/files/local/mk3.gcode") >= 1);
    CHECK(contagem(e, "PUT /api/v1/files/usb/mk3.gcode") == 0);
    ag.disconnect_printer();
}
