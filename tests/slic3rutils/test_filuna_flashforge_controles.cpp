// Filuna: controles da Flashforge (5M, 5M Pro, AD5X, Creator 5) pela API local, com impressora FALSA na própria máquina.
// Fontes do protocolo: Parallel-7/flashforge-api-docs (wiki e endpoints/*.yaml) e @ghosttypes/ff-api 3.0.0 — ver
// FILUNA/MARCAS/flashforge.md. Nenhum teste fala com impressora real.
#include <catch2/catch_test_macros.hpp>

#include "slic3r/Utils/FilunaCameraUrls.hpp"
#include "slic3r/Utils/FilunaFlashforgeAgent.hpp"

#include <boost/algorithm/string/predicate.hpp>
#include <boost/asio.hpp>
#include <boost/beast/core.hpp>
#include <boost/beast/core/detail/base64.hpp>
#include <boost/beast/http.hpp>
#include <boost/filesystem.hpp>
#include <boost/log/core.hpp>
#include <boost/log/sinks/sync_frontend.hpp>
#include <boost/log/sinks/text_ostream_backend.hpp>
#include <boost/log/expressions.hpp>
#include <boost/log/trivial.hpp>
#include <boost/smart_ptr/make_shared_object.hpp>

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

using namespace Slic3r;
using json      = nlohmann::json;
namespace net   = boost::asio;
namespace beast = boost::beast;
namespace http  = boost::beast::http;
using tcp       = net::ip::tcp;
using FF        = FilunaFlashforgeAgent;
using Via       = FF::Traducao::Via;

namespace {

const char* SERIE  = "SNTESTEFF01";
const char* CODIGO = "cod-teste-77";

json detalhe(const char* pid, const char* status = "ready")
{
    json d = {{"pid", pid}, {"status", status}, {"rightTemp", 25.0}, {"rightTargetTemp", 0.0}, {"platTargetTemp", 0.0},
              {"lightStatus", "close"}, {"coolingFanSpeed", 0}, {"chamberFanSpeed", 0}, {"printSpeedAdjust", 100},
              {"cameraStreamUrl", ""}, {"ipAddr", "10.1.2.3"}, {"macAddr", "AA:BB"}, {"flashRegisterCode", "R1"}};
    if (std::string(pid) == "0026")
        d.update(json{{"hasMatlStation", 1},
                      {"moveCtrl", 1},
                      {"extrudeCtrl", 1},
                      {"matlStationInfo",
                       {{"currentSlot", 0},
                        {"stateAction", 0},
                        {"slotInfos", json::array({{{"slotId", 1}, {"hasFilament", true}, {"materialName", "PLA"}, {"materialColor", "#7c4b00"}},
                                                   {{"slotId", 2}, {"hasFilament", true}, {"materialName", "PLA"}, {"materialColor", "#FEF043"}},
                                                   {{"slotId", 3}, {"hasFilament", false}, {"materialName", ""}, {"materialColor", ""}},
                                                   {{"slotId", 4}, {"hasFilament", true}, {"materialName", "PETG"}, {"materialColor", "#161616"}}})}}}});
    return d;
}

FF::Traducao tr(const json& f, const json& d) { return FF::traduzir(f, d); }

// ---------------------------------------------------------------------------------------------------------------
// Impressora falsa mínima: HTTP (8898) e canal de G-code (8899) em portas livres de 127.0.0.1.
struct Falsa
{
    net::io_context          ioc;
    tcp::acceptor            ah{ioc}, at{ioc};
    std::thread              th, tt;
    std::atomic<bool>        rodando{true};
    std::mutex               m;
    json                     det;
    std::vector<json>        reg; // o que a falsa recebeu
    unsigned short           porta_http = 0, porta_tcp = 0;

    explicit Falsa(json d) : det(std::move(d))
    {
        for (auto* a : {&ah, &at}) {
            a->open(tcp::v4());
            a->set_option(net::socket_base::reuse_address(true));
            a->bind(tcp::endpoint(net::ip::make_address("127.0.0.1"), 0));
            a->listen();
            a->non_blocking(true);
        }
        porta_http = ah.local_endpoint().port();
        porta_tcp  = at.local_endpoint().port();
        th = std::thread([this] { laco(ah, true); });
        tt = std::thread([this] { laco(at, false); });
    }
    ~Falsa()
    {
        rodando = false;
        th.join();
        tt.join();
    }
    void anotar(json j)
    {
        std::lock_guard<std::mutex> l(m);
        reg.push_back(std::move(j));
    }
    std::vector<json> registro()
    {
        std::lock_guard<std::mutex> l(m);
        return reg;
    }
    void laco(tcp::acceptor& a, bool eh_http)
    {
        while (rodando) {
            boost::system::error_code ec;
            tcp::socket               s(ioc);
            a.accept(s, ec);
            if (ec) {
                std::this_thread::sleep_for(std::chrono::milliseconds(10));
                continue;
            }
            s.non_blocking(false);
            try {
                eh_http ? atender_http(s) : atender_tcp(s);
            } catch (...) {
            }
        }
    }
    void atender_http(tcp::socket& s)
    {
        beast::flat_buffer                      b;
        http::request_parser<http::string_body> p;
        p.body_limit(64 << 20);
        http::read_header(s, b, p);
        const bool expect = boost::iequals(std::string(p.get()[http::field::expect]), "100-continue");
        if (expect) {
            http::response<http::empty_body> c{http::status::continue_, 11};
            http::write(s, c);
        }
        http::read(s, b, p);
        const auto&       req  = p.get();
        const std::string alvo = std::string(req.target());
        json              resp = {{"code", 0}, {"message", "Success"}};
        if (alvo == "/uploadGcode") {
            const std::string corpo = req.body();
            std::string       nome;
            if (auto i = corpo.find("filename=\""); i != std::string::npos)
                nome = corpo.substr(i + 10, corpo.find('"', i + 10) - i - 10);
            std::string m64 = std::string(req["materialMappings"]);
            std::string dec(beast::detail::base64::decoded_size(m64.size()), '\0');
            dec.resize(beast::detail::base64::decode(dec.data(), m64.data(), m64.size()).first);
            anotar({{"rota", alvo}, {"expect", expect}, {"nome", nome}, {"serie_ok", std::string(req["serialNumber"]) == SERIE},
                    {"codigo_ok", std::string(req["checkCode"]) == CODIGO}, {"printNow", std::string(req["printNow"])},
                    {"useMatlStation", std::string(req["useMatlStation"])}, {"gcodeToolCnt", std::string(req["gcodeToolCnt"])},
                    {"mapas", json::parse(dec, nullptr, false)}, {"fileSize", std::string(req["fileSize"])}});
        } else {
            const json c = json::parse(req.body(), nullptr, false);
            if (!c.is_object() || c.value("serialNumber", "") != SERIE || c.value("checkCode", "") != CODIGO)
                resp = {{"code", 1}, {"message", "Access code is different"}};
            else if (alvo == "/detail") {
                std::lock_guard<std::mutex> l(m);
                resp["detail"] = det;
            } else if (alvo == "/gcodeList")
                resp["gcodeList"] = json::array({"a.gcode", "b.3mf"});
            else if (alvo == "/control") {
                const json pl = c.value("payload", json::object());
                anotar({{"rota", alvo}, {"cmd", pl.value("cmd", "")}, {"args", pl.value("args", json::object())}});
                std::lock_guard<std::mutex> l(m);
                const json a = pl.value("args", json::object());
                if (pl.value("cmd", "") == "lightControl_cmd")
                    det["lightStatus"] = a.value("status", "close");
                if (pl.value("cmd", "") == "temperatureCtl_cmd" && a.contains("rightNozzle"))
                    det["rightTargetTemp"] = a["rightNozzle"];
                // mesa: a falsa "esquece" de mudar o alvo, para provar o aviso "sem confirmação"
            }
        }
        http::response<http::string_body> r{http::status::ok, 11};
        r.set(http::field::content_type, "application/json");
        r.body() = resp.dump();
        r.prepare_payload();
        http::write(s, r);
    }
    void atender_tcp(tcp::socket& s)
    {
        std::string buf;
        char        c[256];
        bool        dono = false;
        for (;;) {
            boost::system::error_code ec;
            const std::size_t         n = s.read_some(net::buffer(c), ec);
            if (ec)
                return;
            buf.append(c, n);
            std::size_t p;
            while ((p = buf.find('\n')) != std::string::npos) {
                std::string l = buf.substr(0, p);
                buf.erase(0, p + 1);
                if (!l.empty() && l.back() == '\r')
                    l.pop_back();
                anotar({{"rota", "tcp"}, {"linha", l}});
                const std::string cmd = l.substr(1, l.find(' ') == std::string::npos ? std::string::npos : l.find(' ') - 1);
                std::string       r;
                if (cmd == "M601")
                    dono = true, r = "CMD M601 Received.\r\nControl Success V2.1.\r\nok\r\n";
                else if (!dono)
                    r = "Error: no control\r\n";
                else
                    r = "CMD " + cmd + " Received.\r\nok\r\n";
                net::write(s, net::buffer(r), ec);
            }
        }
    }
};

FF::Ports portas(const Falsa& f)
{
    FF::Ports p;
    p.http        = f.porta_http;
    p.tcp         = f.porta_tcp;
    p.poll_ms     = 100;
    p.prazo_ms    = 3000;
    p.conferir_ms = 1500;
    p.listen      = 0;
    return p;
}

bool conectar(FF& ag, Falsa& f)
{
    ag.set_ports(portas(f));
    PrinterConnectionParams c;
    c.dev_id   = SERIE;
    c.host     = "127.0.0.1";
    c.password = CODIGO;
    return ag.connect_printer(c) == BAMBU_NETWORK_SUCCESS;
}

FF::Resultado esperar_resultado(const std::string& pedido, std::initializer_list<const char*> finais, int ms = 5000,
                                const std::string& dev = SERIE)
{
    FF::Resultado r;
    for (int i = 0; i < ms / 50; ++i) {
        r = FF::resultado_de(dev);
        if (r.pedido == pedido)
            for (const char* f : finais)
                if (r.estado == f)
                    return r;
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    return r;
}

int mandar(FF& ag, const json& f) { return ag.send_message_to_printer(SERIE, json{{"filuna", f}}.dump(), 0, 0); }

} // namespace

TEST_CASE("Flashforge: modelo pelo pid do /detail", "[filuna][flashforge]")
{
    CHECK(FF::modelo_de(json{{"pid", "0023"}}) == FF::Modelo::m5);
    CHECK(FF::modelo_de(json{{"pid", "0024"}}) == FF::Modelo::m5pro);
    CHECK(FF::modelo_de(json{{"pid", "0026"}}) == FF::Modelo::ad5x); // hexadecimal: 0x26 = 38
    CHECK(FF::modelo_de(json{{"pid", "0028"}}) == FF::Modelo::creator5);
    CHECK(FF::modelo_de(json{{"detail", {{"pid", "0029"}}}}) == FF::Modelo::creator5);
    CHECK(FF::modelo_de(json{{"hasMatlStation", 1}, {"moveCtrl", 1}}) == FF::Modelo::ad5x);
    CHECK(FF::modelo_de(json{{"pid", "0025"}}) == FF::Modelo::desconhecido); // Guider 4: fora do catálogo
    CHECK(FF::modelo_de(json::object()) == FF::Modelo::desconhecido);
}

TEST_CASE("Flashforge: traducao dos controles da AD5X", "[filuna][flashforge]")
{
    const json d = detalhe("0026");
    auto t = tr({{"command", "bico"}, {"valor", 210}}, d);
    CHECK(t.via == Via::http);
    CHECK(t.payload == json{{"cmd", "temperatureCtl_cmd"}, {"args", {{"rightNozzle", 210}}}});
    CHECK(t.conferir == "rightTargetTemp");
    CHECK(tr({{"command", "bico"}, {"valor", 300}}, d).via == Via::recusado);
    CHECK(tr({{"command", "mesa"}, {"valor", 60}}, d).payload == json{{"cmd", "temperatureCtl_cmd"}, {"args", {{"platform", 60}}}});
    CHECK(tr({{"command", "luz"}, {"ligar", true}}, d).payload == json{{"cmd", "lightControl_cmd"}, {"args", {{"status", "open"}}}});
    CHECK(tr({{"command", "home"}}, d).payload == json{{"cmd", "homingCtrl_cmd"}, {"args", json::object()}});
    CHECK(tr({{"command", "mover"}, {"eixo", "z"}, {"distancia", -5}}, d).payload ==
          json{{"cmd", "moveCtrl_cmd"}, {"args", {{"axis", "z"}, {"delta", -5.0}}}});
    // IFS: a tela conta as entradas de 0, a API de 1
    t = tr({{"command", "carregar"}, {"unidade", 0}, {"slot", 1}}, d);
    CHECK(t.payload == json{{"cmd", "ms_cmd"}, {"args", {{"action", 0}, {"slot", 2}}}});
    CHECK(t.conferir == "matlStationInfo.stateAction");
    t = tr({{"command", "carregar"}, {"unidade", 0}, {"slot", 2}}, d);
    CHECK(t.via == Via::recusado);
    CHECK(t.motivo == "A entrada 3 está vazia.");
    CHECK(tr({{"command", "descarregar"}, {"unidade", 0}, {"slot", 0}}, d).payload == json{{"cmd", "ms_cmd"}, {"args", {{"action", 1}, {"slot", 1}}}});
    CHECK(tr({{"command", "emergencia"}}, d).gcode == std::vector<std::string>{"M112"});
    // extrudar exige bico quente; quente vai por extrudeCtrl_cmd
    CHECK(tr({{"command", "extrudar"}, {"distancia", 10}}, d).via == Via::recusado);
    json quente = d;
    quente["rightTemp"] = 215.0;
    CHECK(tr({{"command", "recuar"}, {"distancia", 5}}, quente).payload == json{{"cmd", "extrudeCtrl_cmd"}, {"args", {{"axis", "e"}, {"delta", -5.0}}}});
    // ventilador e velocidade: só com impressão em andamento
    t = tr({{"command", "ventilador"}, {"valor", 60}}, d);
    CHECK(t.via == Via::recusado);
    CHECK(t.motivo == "Esta impressora só aceita este ajuste durante uma impressão.");
    const json imprimindo = detalhe("0026", "printing");
    CHECK(tr({{"command", "ventilador"}, {"valor", 60}}, imprimindo).payload == json{{"cmd", "printerCtl_cmd"}, {"args", {{"coolingFan", 60}}}});
    CHECK(tr({{"command", "velocidade"}, {"valor", 3}}, imprimindo).payload == json{{"cmd", "printerCtl_cmd"}, {"args", {{"speed", 150}}}});
    CHECK(tr({{"command", "mover"}, {"eixo", "x"}, {"distancia", 10}}, imprimindo).via == Via::recusado);
    // o que a AD5X não tem
    for (const char* c : {"ventilador_aux", "ventilador_caixa", "camara", "camera", "pular_peca", "secar", "inventado"})
        CHECK(tr({{"command", c}}, imprimindo).via == Via::nao_existe);
    CHECK(tr({{"command", "diagnostico"}}, d).via == Via::silencioso);
}

TEST_CASE("Flashforge: traducao dos controles da 5M, 5M Pro e Creator 5", "[filuna][flashforge]")
{
    const json m5 = detalhe("0023"), pro = detalhe("0024"), c5 = detalhe("0028");
    CHECK(tr({{"command", "home"}}, m5).gcode == std::vector<std::string>{"G28"});
    CHECK(tr({{"command", "home"}, {"eixos", "z"}}, m5).gcode == std::vector<std::string>{"G28 Z"});
    CHECK(tr({{"command", "mover"}, {"eixo", "x"}, {"distancia", 10}}, m5).gcode == std::vector<std::string>{"G91", "G1 X10 F3000", "G90"});
    CHECK(tr({{"command", "mover"}, {"eixo", "z"}, {"distancia", -1}}, m5).gcode == std::vector<std::string>{"G91", "G1 Z-1 F600", "G90"});
    json quente = m5;
    quente["rightTemp"] = 220.0;
    CHECK(tr({{"command", "extrudar"}, {"distancia", 10}}, quente).gcode == std::vector<std::string>{"G1 E10 F300"});
    for (const char* c : {"carregar", "descarregar", "emergencia", "ventilador_caixa"})
        CHECK(tr({{"command", c}}, m5).via == Via::nao_existe);
    CHECK(tr({{"command", "camera"}, {"ligar", true}}, pro).payload == json{{"cmd", "streamCtrl_cmd"}, {"args", {{"action", "open"}}}});
    CHECK(tr({{"command", "ventilador_caixa"}, {"valor", 40}}, detalhe("0024", "printing")).payload ==
          json{{"cmd", "printerCtl_cmd"}, {"args", {{"chamberFan", 40}}}});
    // Creator 5: sem eixos pela rede e bico por cabeça (não feito)
    for (const char* c : {"bico", "home", "mover", "extrudar", "carregar", "emergencia", "camera"})
        CHECK(tr({{"command", c}, {"valor", 200}}, c5).via == Via::nao_existe);
    CHECK(tr({{"command", "mesa"}, {"valor", 60}}, c5).via == Via::http);
    // modelo desconhecido: só pausar/continuar/parar e arquivos
    const json nd = {{"status", "printing"}};
    CHECK(tr({{"command", "bico"}, {"valor", 200}}, nd).via == Via::nao_existe);
    CHECK(tr({{"command", "pausar"}}, nd).payload == json{{"cmd", "jobCtl_cmd"}, {"args", {{"jobID", ""}, {"action", "pause"}}}});
    CHECK(tr({{"command", "arquivos"}}, nd).via == Via::leitura);
}

TEST_CASE("Flashforge: controles que existem em cada modelo (para o cartao)", "[filuna][flashforge]")
{
    using V = std::vector<std::string>;
    CHECK(FF::controles_existentes(detalhe("0026")) ==
          V{"bico", "mesa", "home", "mover", "luz", "ventilador", "velocidade", "carregar", "descarregar", "extrudar", "recuar", "emergencia", "arquivos"});
    CHECK(FF::controles_existentes(detalhe("0023")) == V{"bico", "mesa", "home", "mover", "luz", "ventilador", "velocidade", "extrudar", "recuar", "camera", "arquivos"});
    CHECK(FF::controles_existentes(detalhe("0024")) ==
          V{"bico", "mesa", "home", "mover", "luz", "ventilador", "ventilador_caixa", "velocidade", "extrudar", "recuar", "camera", "arquivos"});
    CHECK(FF::controles_existentes(json{{"detail", detalhe("0028")}}) == V{"mesa", "luz", "ventilador", "velocidade", "arquivos"});
    CHECK(FF::controles_existentes(json{{"status", "ready"}}) == V{"arquivos"}); // modelo desconhecido
}

TEST_CASE("Flashforge: estado, camera vazia, mapa de materiais, nome e dados pessoais", "[filuna][flashforge]")
{
    // a pausa da API se escreve "pause"
    CHECK(FF::to_push_status(json{{"detail", {{"status", "pause"}}}})["print"]["gcode_state"] == "PAUSE");
    CHECK(FF::to_push_status(json{{"detail", {{"status", "printing"}}}})["print"]["gcode_state"] == "RUNNING");
    CHECK_FALSE(FF::to_push_status(json{{"detail", {{"cameraStreamUrl", ""}}}})["print"].contains("ipcam"));
    CHECK(FF::to_push_status(json{{"detail", {{"cameraStreamUrl", "http://x:8080/?action=stream"}}}})["print"].contains("ipcam"));

    std::string erro;
    const json  m = FF::mapa_materiais("[0,-1,3]", detalhe("0026"), erro);
    CHECK(erro.empty());
    REQUIRE(m.size() == 2);
    CHECK(m[0] == json{{"toolId", 0}, {"slotId", 1}, {"materialName", "PLA"}, {"toolMaterialColor", "#7C4B00"}, {"slotMaterialColor", "#7C4B00"}});
    CHECK(m[1] == json{{"toolId", 2}, {"slotId", 4}, {"materialName", "PETG"}, {"toolMaterialColor", "#161616"}, {"slotMaterialColor", "#161616"}});
    FF::mapa_materiais("[0,1,2,3,0]", detalhe("0026"), erro);
    CHECK_FALSE(erro.empty());

    CHECK(FF::nome_seguro("C:\\tmp\\Peça do João.gcode") == "Pe_a_do_Jo_o.gcode");
    CHECK(FF::nome_seguro("/tmp/caixa-1.3mf") == "caixa-1.3mf");
    CHECK(FF::nome_seguro("\"x\".gcode") == "x_.gcode");
    CHECK(FF::nome_seguro("___") == "filuna.gcode");

    const json s = FF::sem_dados_pessoais(json{{"code", 0}, {"detail", detalhe("0024")}});
    for (const char* k : {"ipAddr", "macAddr", "flashRegisterCode", "cameraStreamUrl"})
        CHECK_FALSE(s["detail"].contains(k));
    CHECK(s["detail"].contains("rightTemp"));

    CHECK(FF::motivo_da_api(2, "Printer is busy") == "A impressora está ocupada. Espere ela terminar o que está fazendo e tente de novo.");
    CHECK(boost::contains(FF::motivo_da_api(-1, "Send file error"), "não conseguiu gravar"));
    CHECK(boost::contains(FF::motivo_da_api(-2, "Lan mode error"), "modo somente LAN"));
}

TEST_CASE("Flashforge: controles de verdade na impressora falsa (HTTP), com resultado e sem dado sensivel no registro",
          "[filuna][flashforge]")
{
    // registro do programa capturado para provar que série e código não aparecem
    auto texto = boost::make_shared<std::ostringstream>();
    using sink_t = boost::log::sinks::synchronous_sink<boost::log::sinks::text_ostream_backend>;
    auto sink    = boost::make_shared<sink_t>();
    sink->locked_backend()->add_stream(texto);
    sink->locked_backend()->auto_flush(true);
    boost::log::core::get()->add_sink(sink);
    // O programa do Windows (e o libslic3r ao carregar) deixa o registro só em aviso e erro; a linha
    // "controle luz" é informação. Liga a informação só durante este teste e volta para aviso no fim.
    boost::log::core::get()->set_filter(boost::log::trivial::severity >= boost::log::trivial::info);
    struct VoltaFiltro
    {
        ~VoltaFiltro() { boost::log::core::get()->set_filter(boost::log::trivial::severity >= boost::log::trivial::warning); }
    } volta_filtro;

    Falsa f(detalhe("0026"));
    {
        FF ag("");
        REQUIRE(conectar(ag, f));
        // luz: a falsa muda o lightStatus -> "feito"
        CHECK(mandar(ag, {{"command", "luz"}, {"ligar", true}}) == BAMBU_NETWORK_SUCCESS);
        CHECK(esperar_resultado("luz", {"feito"}).estado == "feito");
        // mesa: a falsa responde 0 mas não muda o alvo -> "sem_confirmacao" (a API responde 0 mesmo sem fazer nada)
        CHECK(mandar(ag, {{"command", "mesa"}, {"valor", 55}}) == BAMBU_NETWORK_SUCCESS);
        const auto rm = esperar_resultado("mesa", {"sem_confirmacao", "feito"});
        CHECK(rm.estado == "sem_confirmacao");
        CHECK(boost::contains(rm.motivo, "não mostrou a mudança"));
        // o que não existe: código de "não suportado" e motivo
        CHECK(mandar(ag, {{"command", "camara"}, {"valor", 40}}) == ORCA_NETWORK_ERR_CMD_NOT_SUPPORTED);
        CHECK(FF::resultado_de(SERIE).estado == "nao_existe");
        // recusa local (ventilador parado): nada vai à impressora
        CHECK(mandar(ag, {{"command", "ventilador"}, {"valor", 50}}) == BAMBU_NETWORK_ERR_INVALID_HANDLE);
        // pedido automático no formato da Bambu: silêncio, nada vai à impressora
        CHECK(ag.send_message_to_printer(SERIE, R"({"print":{"command":"gcode_line","param":"M104 S200"}})", 0, 0) == BAMBU_NETWORK_SUCCESS);
        // pausar pelo botão "Controle local" (formato da Bambu) continua indo como jobCtl_cmd
        CHECK(ag.send_message_to_printer(SERIE, R"({"print":{"command":"pause"}})", 0, 0) == BAMBU_NETWORK_SUCCESS);
        // arquivos
        CHECK(mandar(ag, {{"command", "arquivos"}}) == BAMBU_NETWORK_SUCCESS);
        CHECK(json::parse(Filuna::arquivos(SERIE))[0]["nome"] == "a.gcode");
        ag.disconnect_printer();
    }
    std::vector<std::string> cmds;
    for (const auto& r : f.registro())
        if (r.value("rota", "") == "/control")
            cmds.push_back(r.value("cmd", ""));
    CHECK(cmds == std::vector<std::string>{"lightControl_cmd", "temperatureCtl_cmd", "jobCtl_cmd"});
    // Raio X sem IP/MAC
    CHECK_FALSE(boost::contains(Filuna::bruto(SERIE), "10.1.2.3"));

    boost::log::core::get()->remove_sink(sink);
    const std::string reg = texto->str();
    CHECK(boost::contains(reg, "controle luz"));
    CHECK_FALSE(boost::contains(reg, SERIE));
    CHECK_FALSE(boost::contains(reg, CODIGO));
}

TEST_CASE("Flashforge 5M: home e mover pelo canal 8899 (M601 S1 antes, M602 no fim)", "[filuna][flashforge]")
{
    Falsa f(detalhe("0023"));
    FF    ag("");
    REQUIRE(conectar(ag, f));
    CHECK(mandar(ag, {{"command", "mover"}, {"eixo", "y"}, {"distancia", 5}}) == BAMBU_NETWORK_SUCCESS);
    CHECK(esperar_resultado("mover", {"aceito", "recusado", "sem_resposta"}).estado == "aceito");
    ag.disconnect_printer();
    std::vector<std::string> linhas;
    for (const auto& r : f.registro())
        if (r.value("rota", "") == "tcp")
            linhas.push_back(r.value("linha", ""));
    CHECK(linhas == std::vector<std::string>{"~M601 S1", "~G91", "~G1 Y5 F3000", "~G90", "~M602"});
}

TEST_CASE("Flashforge AD5X: envio com Expect 100-continue, nome ASCII e mapa de 5 campos", "[filuna][flashforge]")
{
    Falsa f(detalhe("0026"));
    FF    ag("");
    REQUIRE(conectar(ag, f));
    const auto arq = boost::filesystem::temp_directory_path() / "Peça teste ff.gcode";
    {
        std::ofstream o(arq.string(), std::ios::binary);
        o << "; teste\nG1 X1\n";
    }
    PrintParams p{};
    p.filename      = arq.string();
    p.ams_mapping   = "[0,1]";
    p.task_use_ams  = true;
    std::string erro;
    int         rc = ag.start_local_print(p, [&](int etapa, int, std::string m) { if (etapa == PrintingStageERROR) erro = m; }, nullptr);
    CHECK(rc == BAMBU_NETWORK_SUCCESS);
    CHECK(erro.empty());
    ag.disconnect_printer();
    boost::filesystem::remove(arq);
    json up;
    for (const auto& r : f.registro())
        if (r.value("rota", "") == "/uploadGcode")
            up = r;
    REQUIRE(up.is_object());
    CHECK(up["expect"] == true);
    CHECK(up["nome"] == "Pe_a_teste_ff.gcode");
    CHECK(up["serie_ok"] == true);
    CHECK(up["codigo_ok"] == true);
    CHECK(up["printNow"] == "true");
    CHECK(up["useMatlStation"] == "true");
    CHECK(up["gcodeToolCnt"] == "2");
    CHECK(up["fileSize"] == "14"); // "; teste\nG1 X1\n"
    REQUIRE(up["mapas"].size() == 2);
    CHECK(up["mapas"][1] == json{{"toolId", 1}, {"slotId", 2}, {"materialName", "PLA"}, {"toolMaterialColor", "#FEF043"}, {"slotMaterialColor", "#FEF043"}});
}

// Laboratório (escondido): roda todos os controles contra a Flashforge FALSA em Python do laboratório
// (/root/trabalho/lab-120-flashforge/flashforge_falsa.py). FF_LAB_HTTP / FF_LAB_TCP = portas da falsa.
TEST_CASE("Flashforge: laboratorio com a falsa em Python", "[.lab][flashforge]")
{
    const char* ph = std::getenv("FF_LAB_HTTP");
    const char* pt = std::getenv("FF_LAB_TCP");
    if (ph == nullptr)
        return;
    FF        ag("");
    FF::Ports p;
    p.http = (unsigned short) std::atoi(ph), p.tcp = (unsigned short) std::atoi(pt ? pt : "0"), p.poll_ms = 200, p.prazo_ms = 4000,
    p.conferir_ms = 3000, p.listen = 0;
    ag.set_ports(p);
    PrinterConnectionParams c;
    c.dev_id = "SNFALSA0001", c.host = "127.0.0.1", c.password = "codigo-falso";
    REQUIRE(ag.connect_printer(c) == BAMBU_NETWORK_SUCCESS);
    const std::vector<json> pedidos = {
        {{"command", "bico"}, {"valor", 200}}, {{"command", "mesa"}, {"valor", 60}}, {{"command", "luz"}, {"ligar", true}},
        {{"command", "home"}}, {{"command", "mover"}, {"eixo", "x"}, {"distancia", 10}}, {{"command", "extrudar"}, {"distancia", 5}},
        {{"command", "carregar"}, {"unidade", 0}, {"slot", 0}}, {{"command", "descarregar"}, {"unidade", 0}, {"slot", 0}},
        {{"command", "camera"}, {"ligar", true}}, {{"command", "emergencia"}}, {{"command", "ventilador"}, {"valor", 50}},
        {{"command", "ventilador_caixa"}, {"valor", 50}}, {{"command", "velocidade"}, {"valor", 2}}, {{"command", "arquivos"}},
        {{"command", "pausar"}}, {{"command", "camara"}}};
    for (const auto& pd : pedidos) {
        const int rc = ag.send_message_to_printer(c.dev_id, json{{"filuna", pd}}.dump(), 0, 0);
        auto      r  = esperar_resultado(pd["command"], {"feito", "aceito", "recusado", "sem_resposta", "sem_confirmacao", "nao_existe"}, 8000, c.dev_id);
        std::cout << "LAB " << pd.dump() << " -> rc=" << rc << " estado=" << r.estado << " motivo=" << r.motivo << std::endl;
    }
    if (std::getenv("FF_LAB_ENVIO") != nullptr) { // envio (sem imprimir) com nome acentuado e mapa de duas cores
        const auto arq = boost::filesystem::temp_directory_path() / "Peça lab ff.gcode";
        {
            std::ofstream o(arq.string(), std::ios::binary);
            o << "; lab\nG1 X1\n";
        }
        PrintParams pp{};
        pp.filename     = arq.string();
        pp.ams_mapping  = "[0,1]";
        pp.task_use_ams = true;
        std::string erro;
        const int   rc = ag.start_send_gcode_to_sdcard(pp, [&](int e, int, std::string m) { if (e == PrintingStageERROR) erro = m; }, nullptr, nullptr);
        std::cout << "LAB envio -> rc=" << rc << " erro=" << erro << std::endl;
        boost::filesystem::remove(arq);
    }
    ag.disconnect_printer();
}
