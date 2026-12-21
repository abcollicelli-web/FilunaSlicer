#include "FilunaFlashforgeAgent.hpp"
#include "FilunaArquivo.hpp"
#include "FilunaCameraUrls.hpp"
#include "FilunaRede.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <ctime>
#include <fstream>
#include <optional>
#include <sstream>
#include <thread>
#include <vector>

#include <boost/algorithm/string/case_conv.hpp>
#include <boost/algorithm/string/predicate.hpp>
#include <boost/algorithm/string/trim.hpp>
#include <boost/asio/connect.hpp>
#include <boost/asio/io_context.hpp>
#include <boost/asio/ip/tcp.hpp>
#include <boost/asio/ip/udp.hpp>
#include <boost/asio/write.hpp>
#include <boost/beast/core.hpp>
#include <boost/beast/core/detail/base64.hpp>
#include <boost/beast/http.hpp>
#include <boost/filesystem/path.hpp>
#include <boost/log/trivial.hpp>

namespace Slic3r {

namespace net   = boost::asio;
namespace beast = boost::beast;
namespace http  = boost::beast::http;
using json      = nlohmann::json;
using tcp       = net::ip::tcp;
using ms        = std::chrono::milliseconds;

namespace {

const std::array<unsigned char, 20> DISCOVERY_MSG = {0x77, 0x77, 0x77, 0x2e, 0x75, 0x73, 0x72, 0x22, 0x65, 0x36,
                                                     0xc0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};

// Creator 5 / 5 Pro (e firmwares novos da 5M/AD5X): respondem à descoberta no grupo 225.0.0.9, porta 19000, e podem
// não responder na 48899. A pergunta vai pelos dois caminhos; a resposta tem o mesmo formato (276 bytes ou mais).
constexpr unsigned short PORTA_NOVA = 19000;
const char*              GRUPO_NOVO = "225.0.0.9";

void perguntar_grupo(net::ip::udp::socket& s)
{
    boost::system::error_code ec;
    s.send_to(net::buffer(DISCOVERY_MSG), net::ip::udp::endpoint(net::ip::make_address_v4(GRUPO_NOVO, ec), PORTA_NOVA), 0, ec);
}

std::string cstr(const char* d, std::size_t n)
{
    std::string s(d, d + n);
    if (auto p = s.find('\0'); p != std::string::npos)
        s.resize(p);
    boost::trim(s);
    return s;
}

std::string b64(const std::string& s)
{
    std::string out(beast::detail::base64::encoded_size(s.size()), '\0');
    out.resize(beast::detail::base64::encode(out.data(), s.data(), s.size()));
    return out;
}

std::string color_rgba(std::string c)
{
    if (!c.empty() && c[0] == '#')
        c.erase(0, 1);
    for (auto& ch : c)
        ch = char(::toupper(ch));
    return c.size() == 6 ? c + "FF" : (c.size() == 8 ? c : std::string("FFFFFFFF"));
}

// "#RRGGBB" (o formato que a API pede no mapa de materiais); cor desconhecida vira branco.
std::string cor_hex(std::string c)
{
    if (!c.empty() && c[0] == '#')
        c.erase(0, 1);
    if (c.size() < 6)
        return "#FFFFFF";
    c.resize(6);
    for (auto& ch : c) {
        if (!std::isxdigit(static_cast<unsigned char>(ch)))
            return "#FFFFFF";
        ch = char(::toupper(ch));
    }
    return "#" + c;
}

long long agora_s() { return (long long) std::time(nullptr); }

// Sinal "sim/não" da API: o firmware manda ora true/false, ora 1/0 (ex.: hasMatlStation, hasFilament).
bool sim(const json& o, const char* k)
{
    if (!o.is_object() || !o.contains(k))
        return false;
    const json& v = o[k];
    return v.is_boolean() ? v.get<bool>() : v.is_number() ? v.get<double>() != 0.0 : false;
}

std::string minusc(std::string s)
{
    boost::to_lower(s);
    return s;
}

// Roda o que está pendente no io_context até `fim` ou até o prazo. No prazo vencido fecha o socket (cancela tudo).
bool esperar(net::io_context& ioc, tcp::socket& s, const bool& fim, ms prazo)
{
    ioc.restart();
    ioc.run_for(prazo);
    if (fim)
        return true;
    boost::system::error_code ig;
    s.close(ig);
    ioc.restart();
    ioc.run(); // deixa os pedidos cancelados terminarem
    return false;
}

bool conectar(net::io_context& ioc, tcp::socket& s, const std::string& host, unsigned short porta, ms prazo, std::string& erro)
{
    boost::system::error_code ec;
    tcp::resolver             res(ioc);
    const auto                eps = res.resolve(host, std::to_string(porta), ec);
    if (ec) {
        erro = "O endereço da impressora não é válido.";
        return false;
    }
    bool                      fim = false;
    boost::system::error_code r;
    net::async_connect(s, eps, [&](const boost::system::error_code& e, const tcp::endpoint&) { r = e, fim = true; });
    if (!esperar(ioc, s, fim, prazo)) {
        erro = "A impressora não respondeu em " + std::to_string(prazo.count() / 1000) + " s. Confira se ela está ligada e na mesma rede.";
        return false;
    }
    if (r) {
        erro = "Não foi possível conectar à impressora. Confira se ela está ligada e na mesma rede.";
        return false;
    }
    return true;
}

// Uma ida e volta HTTP com prazo. Com `espera_continue`, manda os cabeçalhos com "Expect: 100-continue", espera até
// 3 s pelo "100 Continue" (se não vier, manda o corpo assim mesmo, como o curl e a biblioteca ff-api) e só então o
// arquivo. Assim a impressora pode recusar (ocupada, código errado) antes de receber o arquivo inteiro.
bool http_ida_volta(const std::string& host, unsigned short porta, http::request<http::string_body>& req, bool espera_continue,
                    ms prazo_envio, ms prazo_resposta, unsigned& status, std::string& corpo, std::string& erro)
{
    net::io_context ioc;
    tcp::socket     s(ioc);
    if (!conectar(ioc, s, host, porta, ms(std::min<long long>(prazo_resposta.count(), 10000)), erro))
        return false;
    if (espera_continue)
        req.set(http::field::expect, "100-continue");
    req.prepare_payload();
    http::request_serializer<http::string_body> sr{req};
    beast::flat_buffer                          b;
    boost::system::error_code                   ec;
    bool                                        fim = false;
    auto                                        pronto = [&](const boost::system::error_code& e, std::size_t) { ec = e, fim = true; };
    if (espera_continue) {
        http::async_write_header(s, sr, pronto);
        if (!esperar(ioc, s, fim, ms(10000)) || ec) {
            erro = "A impressora fechou a conexão antes do envio.";
            return false;
        }
        http::response_parser<http::string_body> p0;
        p0.body_limit(1 << 20);
        fim = false;
        http::async_read_header(s, b, p0, pronto);
        ioc.restart();
        ioc.run_for(ms(3000));
        if (!fim) { // não veio o "100 Continue": cancela a leitura e manda o corpo
            boost::system::error_code ig;
            s.cancel(ig);
            ioc.restart();
            ioc.run();
        } else if (ec) {
            erro = "A impressora fechou a conexão antes do envio.";
            return false;
        } else if (p0.get().result() != http::status::continue_) {
            // resposta final antes do arquivo (ex.: impressora ocupada ou código errado)
            fim = false;
            http::async_read(s, b, p0, pronto);
            esperar(ioc, s, fim, prazo_resposta);
            status = p0.get().result_int();
            corpo  = p0.get().body();
            return true;
        }
    }
    fim = false;
    http::async_write(s, sr, pronto);
    if (!esperar(ioc, s, fim, prazo_envio) || ec) {
        erro = "O envio para a impressora parou no meio (prazo de " + std::to_string(prazo_envio.count() / 1000) + " s).";
        return false;
    }
    for (int i = 0; i < 3; ++i) { // um "100 Continue" atrasado pode chegar antes da resposta final
        http::response_parser<http::string_body> p;
        p.body_limit(16 << 20);
        fim = false;
        http::async_read(s, b, p, pronto);
        if (!esperar(ioc, s, fim, prazo_resposta) || ec) {
            erro = "A impressora não respondeu em " + std::to_string(prazo_resposta.count() / 1000) + " s.";
            return false;
        }
        if (p.get().result() == http::status::continue_)
            continue;
        status = p.get().result_int();
        corpo  = p.get().body();
        boost::system::error_code ig;
        s.shutdown(tcp::socket::shutdown_both, ig);
        return true;
    }
    erro = "A impressora respondeu de um jeito inesperado.";
    return false;
}

// Uma resposta do canal 8899 terminou: linha "ok", erro ou recusa do controle.
bool resposta_completa(const std::string& r)
{
    const std::string m = minusc(r);
    if (m.find("error") != std::string::npos || m.find("control failed") != std::string::npos)
        return true;
    std::istringstream in(r);
    std::string        l;
    while (std::getline(in, l)) {
        boost::trim(l);
        if (l == "ok")
            return true;
    }
    return false;
}

std::mutex& resultados_mutex()
{
    static std::mutex m;
    return m;
}
std::map<std::string, FilunaFlashforgeAgent::Resultado>& resultados()
{
    static std::map<std::string, FilunaFlashforgeAgent::Resultado> m;
    return m;
}

const char* SO_IMPRIMINDO = "Esta impressora só aceita este ajuste durante uma impressão.";
const char* EIXOS_PARADOS = "Os eixos só se mexem com a impressora parada (sem impressão em andamento).";

} // namespace

AgentInfo FilunaFlashforgeAgent::get_agent_info_static()
{
    return AgentInfo{FILUNA_FLASHFORGE_AGENT_ID, "Flashforge (API local aberta)", "1.1.0",
                     "API HTTP local 8898 das Flashforge AD5M/AD5X/Creator 5, sem biblioteca fechada"};
}

FilunaFlashforgeAgent::FilunaFlashforgeAgent(std::string) {}

FilunaFlashforgeAgent::~FilunaFlashforgeAgent()
{
    start_discovery(false, false);
    disconnect_printer();
    if (m_tcp.joinable())
        m_tcp.join();
}

bool FilunaFlashforgeAgent::parse_discovery(const std::string& d, std::string& name, std::string& serial)
{
    if (d.size() < 0xC4)
        return false;
    name   = cstr(d.data(), 32);
    serial = cstr(d.data() + 0x92, 32);
    return !(name.empty() && serial.empty());
}

bool FilunaFlashforgeAgent::perguntar(const std::string& ip, std::string& name, std::string& serial, int wait_ms, unsigned short port)
{
    using udp = net::ip::udp;
    boost::system::error_code ec;
    const auto                alvo = net::ip::make_address_v4(ip, ec);
    if (ec)
        return false;
    net::io_context ioc;
    udp::socket     s(ioc);
    s.open(udp::v4(), ec);
    if (ec)
        return false;
    s.non_blocking(true, ec);
    const auto fim = std::chrono::steady_clock::now() + std::chrono::milliseconds(wait_ms);
    auto       ultimo = std::chrono::steady_clock::time_point{};
    char       buf[1024];
    while (std::chrono::steady_clock::now() < fim) {
        if (std::chrono::steady_clock::now() - ultimo > std::chrono::milliseconds(700)) { // pacote UDP pode se perder
            s.send_to(net::buffer(DISCOVERY_MSG), udp::endpoint(alvo, port), 0, ec);
            if (port != PORTA_NOVA)
                s.send_to(net::buffer(DISCOVERY_MSG), udp::endpoint(alvo, PORTA_NOVA), 0, ec); // Creator 5
            ultimo = std::chrono::steady_clock::now();
        }
        udp::endpoint de;
        const std::size_t n = s.receive_from(net::buffer(buf), de, 0, ec);
        if (ec) { // would_block, ou ICMP de porta fechada no Windows: espera e tenta de novo
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
            continue;
        }
        if (de.address().to_string() == ip && parse_discovery(std::string(buf, n), name, serial))
            return true;
    }
    return false;
}

std::map<std::string, std::pair<std::string, std::string>> FilunaFlashforgeAgent::perguntar_rede(int wait_ms, unsigned short port)
{
    using udp = net::ip::udp;
    std::map<std::string, std::pair<std::string, std::string>> achadas;
    boost::system::error_code ec;
    net::io_context           ioc;
    udp::socket               s(ioc);
    s.open(udp::v4(), ec);
    if (ec)
        return achadas;
    s.non_blocking(true, ec);
    const std::vector<std::string> redes = Filuna::redes_locais();
    const std::string              msg(DISCOVERY_MSG.begin(), DISCOVERY_MSG.end());
    const auto inicio = std::chrono::steady_clock::now(), fim = inicio + std::chrono::milliseconds(wait_ms);
    bool       segunda = false;
    auto pergunta = [&] {
        Filuna::enviar_para_rede(s, port, msg, redes);
        if (port != PORTA_NOVA) { // Creator 5: no grupo e direto a cada endereço, na porta nova
            perguntar_grupo(s);
            Filuna::enviar_para_rede(s, PORTA_NOVA, msg, redes);
        }
    };
    pergunta();
    char buf[1024];
    while (std::chrono::steady_clock::now() < fim) {
        if (!segunda && std::chrono::steady_clock::now() - inicio > std::chrono::milliseconds(wait_ms / 2)) {
            pergunta(); // pacote UDP pode se perder: manda de novo na metade
            segunda = true;
        }
        udp::endpoint     de;
        const std::size_t n = s.receive_from(net::buffer(buf), de, 0, ec);
        if (ec) {
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
            continue;
        }
        std::string name, serial;
        if (parse_discovery(std::string(buf, n), name, serial))
            achadas[de.address().to_string()] = {name, serial};
    }
    return achadas;
}

json FilunaFlashforgeAgent::to_push_status(const json& reply)
{
    const json d = reply.contains("detail") ? reply["detail"] : reply;
    json       p;
    p["command"]     = "push_status";
    p["sequence_id"] = "0";
    const std::string st = d.value("status", std::string());
    std::string       gs = "IDLE";
    // estados da API: ready, busy, calibrate_doing, error, heating, printing, pausing, pause, canceling, cancel,
    // completed, downloading... A pausa se escreve "pause" (antes só "paused" era lido e a pausa aparecia como livre).
    if (st == "printing" || st == "busy" || st == "heating" || st == "calibrate_doing" || st == "canceling")
        gs = "RUNNING";
    else if (st == "pause" || st == "paused" || st == "pausing")
        gs = "PAUSE";
    else if (st == "completed")
        gs = "FINISH";
    else if (st == "error")
        gs = "FAILED";
    else if (st == "cancel")
        gs = "FAILED";
    p["gcode_state"]          = gs;
    {   // erro informado pela impressora: texto para a tela e os alertas (vazio limpa)
        std::string cod;
        if (d.contains("errorCode") && d["errorCode"].is_string())
            cod = d["errorCode"].get<std::string>();
        else if (d.contains("errorCode") && d["errorCode"].is_number() && d["errorCode"].get<long long>() != 0)
            cod = std::to_string(d["errorCode"].get<long long>());
        if (cod == "0")
            cod.clear();
        p["filuna_erro"] = st != "error" ? std::string() : // só com a impressora em erro (o código antigo pode ficar no relatório)
                           !cod.empty() ? "A impressora informou um erro (código " + cod + ")" : std::string("A impressora informou um erro");
    }
    p["mc_percent"]           = int(d.value("printProgress", 0.0) * 100.0 + 0.5);
    p["mc_remaining_time"]    = int(d.value("estimatedTime", 0.0) / 60);
    p["subtask_name"]         = d.value("printFileName", std::string());
    p["gcode_file"]           = d.value("printFileName", std::string());
    p["layer_num"]            = d.value("printLayer", 0);
    p["total_layer_num"]      = d.value("targetPrintLayer", 0);
    p["nozzle_temper"]        = d.value("rightTemp", d.value("nozzleTemp", 0.0));
    p["nozzle_target_temper"] = d.value("rightTargetTemp", d.value("nozzleTargetTemp", 0.0));
    p["bed_temper"]           = d.value("platTemp", 0.0);
    p["bed_target_temper"]    = d.value("platTargetTemp", 0.0);
    if (sim(d, "hasMatlStation") && d.contains("matlStationInfo")) {
        json trays = json::array();
        for (const auto& s : d["matlStationInfo"].value("slotInfos", json::array())) {
            json t;
            t["id"]         = std::to_string(s.value("slotId", 1) - 1);
            t["tray_type"]  = sim(s, "hasFilament") ? s.value("materialName", std::string()) : std::string();
            // entrada vazia (hasFilament falso) sem cor: senão a cor antiga parecia um rolo carregado sem material
            t["tray_color"] = sim(s, "hasFilament") ? color_rgba(s.value("materialColor", std::string())) : std::string();
            trays.push_back(t);
        }
        p["ams"] = {{"ams", json::array({{{"id", "0"}, {"tray", trays}}})}, {"ams_exist_bits", "1"},
                    {"tray_now", std::to_string(d["matlStationInfo"].value("currentSlot", 0) - 1)}};
    }
    // câmera só quando a impressora informa um endereço (o campo vem vazio sem câmera instalada: antes a tela
    // mostrava câmera numa AD5X sem câmera)
    if (d.contains("cameraStreamUrl") && d["cameraStreamUrl"].is_string() && !d["cameraStreamUrl"].get<std::string>().empty())
        p["ipcam"] = {{"rtsp_url", d["cameraStreamUrl"].get<std::string>()}};
    return json{{"print", p}};
}

std::string FilunaFlashforgeAgent::action_for(const json& cmd)
{
    const std::string c = cmd.contains("print") && cmd["print"].is_object() ? cmd["print"].value("command", std::string()) : std::string();
    if (c == "pause")
        return "pause";
    if (c == "resume")
        return "continue";
    if (c == "stop")
        return "cancel";
    return {};
}

FilunaFlashforgeAgent::Modelo FilunaFlashforgeAgent::modelo_de(const json& detail)
{
    const json& d   = detail.contains("detail") ? detail["detail"] : detail;
    int         pid = 0;
    if (d.contains("pid") && d["pid"].is_string()) {
        try {
            pid = std::stoi(d["pid"].get<std::string>(), nullptr, 16); // "0026" = 38
        } catch (...) {
            pid = 0;
        }
    } else if (d.contains("pid") && d["pid"].is_number_integer())
        pid = d["pid"].get<int>();
    switch (pid) {
    case 35: return Modelo::m5;
    case 36: return Modelo::m5pro;
    case 38: return Modelo::ad5x;
    case 40:
    case 41: return Modelo::creator5;
    default: break;
    }
    // firmware sem "pid": a AD5X se reconhece pela estação de material e pelos campos de controle manual
    if (sim(d, "hasMatlStation") && d.contains("moveCtrl"))
        return Modelo::ad5x;
    return Modelo::desconhecido;
}

std::string FilunaFlashforgeAgent::motivo_da_api(int code, const std::string& message)
{
    const std::string m = minusc(message);
    switch (code) {
    case 0: return {};
    case -2: return "A impressora está no modo nuvem. Ligue o modo somente LAN (Configurações › Rede) e reinicie a impressora.";
    case 1: return "O número de série ou o código de verificação não confere. Confira na impressora (Configurações › Rede, modo somente LAN).";
    case 2: return "A impressora está ocupada. Espere ela terminar o que está fazendo e tente de novo.";
    case 3: return "O arquivo não está mais na impressora.";
    case -1:
        if (m.find("send file") != std::string::npos)
            return "A impressora não conseguiu gravar o arquivo. Confira o espaço livre na memória dela e tente de novo.";
        if (m.find("file size") != std::string::npos)
            return "O arquivo saiu vazio. Fatie de novo e tente outra vez.";
        if (m.find("content-type") != std::string::npos)
            return "A impressora não entendeu o envio do arquivo.";
        return "A impressora não entendeu o pedido.";
    default: break;
    }
    return "A impressora recusou o pedido (código " + std::to_string(code) + ").";
}

FilunaFlashforgeAgent::Traducao FilunaFlashforgeAgent::traduzir(const json& f, const json& detail)
{
    using Via         = Traducao::Via;
    const json& d     = detail.contains("detail") ? detail["detail"] : detail;
    const std::string c  = f.value("command", std::string());
    const Modelo      mo = modelo_de(d);
    const std::string st = d.value("status", std::string());
    const bool parado      = st.empty() || st == "ready" || st == "completed" || st == "cancel";
    const bool em_trabalho = st == "printing" || st == "pause" || st == "pausing" || st == "heating" || st == "calibrate_doing";
    const bool ad5x = mo == Modelo::ad5x, m5 = mo == Modelo::m5 || mo == Modelo::m5pro, c5 = mo == Modelo::creator5;
    const bool conhecido = mo != Modelo::desconhecido;
    Traducao t;
    auto nao = [&](const std::string& m) { t.via = Via::nao_existe, t.motivo = m; return t; };
    auto recusa = [&](const std::string& m) { t.via = Via::recusado, t.motivo = m; return t; };
    auto ctl = [&](const char* cmd, json args, const std::string& campo = {}, json esperado = nullptr) {
        t.via = Via::http, t.payload = {{"cmd", cmd}, {"args", std::move(args)}}, t.conferir = campo, t.esperado = std::move(esperado);
        return t;
    };
    auto gcode = [&](std::vector<std::string> linhas) { t.via = Via::tcp, t.gcode = std::move(linhas); return t; };
    auto inteiro = [&](const char* k, int padrao) {
        return f.contains(k) && f[k].is_number() ? int(std::lround(f[k].get<double>())) : padrao;
    };

    if (c == "diagnostico") { // leitura do Raio X (automática): nada a fazer aqui, sem aviso
        t.via = Via::silencioso;
        return t;
    }
    // pausar / continuar / parar: jobCtl_cmd em todas as que falam a API local
    if (c == "pausar" || c == "continuar" || c == "parar") {
        const char* a = c == "pausar" ? "pause" : c == "continuar" ? "continue" : "cancel";
        const json  esp = c == "pausar" ? json::array({"pause", "pausing"}) :
                          c == "continuar" ? json::array({"printing", "heating", "busy"}) :
                                             json::array({"cancel", "canceling", "ready"});
        return ctl("jobCtl_cmd", {{"jobID", ""}, {"action", a}}, "status", esp);
    }
    if (c == "arquivos") {
        t.via = Via::leitura;
        return t;
    }
    if (!conhecido)
        return nao("Não reconhecemos o modelo desta Flashforge; por segurança este controle fica desligado.");

    if (c == "bico") {
        if (c5)
            return nao("Na Creator 5 o bico é por cabeça; este controle ainda não existe no Filuna.");
        const int v = inteiro("valor", -1);
        if (v < 0 || v > 265)
            return recusa("Temperatura do bico fora do limite (0 a 265 °C).");
        return ctl("temperatureCtl_cmd", {{"rightNozzle", v}}, "rightTargetTemp", v);
    }
    if (c == "mesa") {
        const int v = inteiro("valor", -1);
        if (v < 0 || v > 100)
            return recusa("Temperatura da mesa fora do limite (0 a 100 °C).");
        return ctl("temperatureCtl_cmd", {{"platform", v}}, "platTargetTemp", v);
    }
    if (c == "camara")
        return nao("Esta impressora não tem aquecimento de câmara controlável.");
    if (c == "luz") {
        const bool on = f.value("ligar", false);
        return ctl("lightControl_cmd", {{"status", on ? "open" : "close"}}, "lightStatus", on ? "open" : "close");
    }
    if (c == "ventilador" || c == "ventilador_caixa") {
        if (c == "ventilador_caixa" && mo != Modelo::m5pro)
            return nao("Esta impressora não tem ventilador de câmara controlável.");
        if (!em_trabalho)
            return recusa(SO_IMPRIMINDO);
        const int v = std::max(0, std::min(100, inteiro("valor", 0))); // por cento (0 a 100) nesta API
        return c == "ventilador" ? ctl("printerCtl_cmd", {{"coolingFan", v}}, "coolingFanSpeed", v) :
                                   ctl("printerCtl_cmd", {{"chamberFan", v}}, "chamberFanSpeed", v);
    }
    if (c == "ventilador_aux")
        return nao("Esta impressora não tem ventilador auxiliar controlável.");
    if (c == "velocidade") {
        if (!em_trabalho)
            return recusa(SO_IMPRIMINDO);
        static const int pct[] = {50, 100, 125, 150}; // silencioso, padrão, esporte, turbo (até 150% vale na 5M)
        const int        v     = pct[std::max(0, std::min(3, inteiro("valor", 1)))];
        return ctl("printerCtl_cmd", {{"speed", v}}, "printSpeedAdjust", v);
    }
    if (c == "home" || c == "mover" || c == "extrudar" || c == "recuar") {
        if (c5)
            return nao("A Creator 5 não aceita mover os eixos pela rede.");
        if (!parado)
            return recusa(EIXOS_PARADOS);
        if (c == "home") {
            if (ad5x)
                return ctl("homingCtrl_cmd", json::object()); // zera os três eixos juntos
            const std::string e = minusc(f.value("eixos", std::string("xyz")));
            std::string       g = "G28";
            if (e != "xyz" && !e.empty() && e.find_first_not_of("xyz") == std::string::npos)
                for (char x : e)
                    g += std::string(" ") + char(::toupper(x));
            return gcode({g});
        }
        if (c == "mover") {
            const std::string e = minusc(f.value("eixo", std::string()));
            if (e != "x" && e != "y" && e != "z")
                return recusa("Eixo inválido.");
            double dist = f.contains("distancia") && f["distancia"].is_number() ? f["distancia"].get<double>() : 0.0;
            dist        = std::max(-100.0, std::min(100.0, dist));
            if (std::abs(dist) < 0.01)
                return recusa("Distância zero: nada a mover.");
            if (ad5x)
                return ctl("moveCtrl_cmd", {{"axis", e}, {"delta", dist}});
            std::ostringstream g1;
            g1 << "G1 " << char(::toupper(e[0])) << dist << " F" << (e == "z" ? 600 : 3000);
            return gcode({"G91", g1.str(), "G90"});
        }
        // extrudar / recuar: o bico precisa estar quente (o firmware recusa extrusão fria sem avisar pela rede)
        const double temp = d.value("rightTemp", d.value("nozzleTemp", 0.0));
        if (temp < 170.0)
            return recusa("Aqueça o bico antes (pelo menos 170 °C).");
        double dist = f.contains("distancia") && f["distancia"].is_number() ? std::abs(f["distancia"].get<double>()) : 10.0;
        dist        = std::max(1.0, std::min(50.0, dist));
        if (c == "recuar")
            dist = -dist;
        if (ad5x)
            return ctl("extrudeCtrl_cmd", {{"axis", "e"}, {"delta", dist}});
        std::ostringstream g1;
        g1 << "G1 E" << dist << " F300"; // o firmware põe G92 E0 antes de todo G1 com E
        return gcode({g1.str()});
    }
    if (c == "carregar" || c == "descarregar") {
        if (!ad5x)
            return nao("Esta impressora não carrega filamento pela rede.");
        if (!parado)
            return recusa("Carregar e descarregar só com a impressora parada.");
        if (inteiro("unidade", 0) != 0)
            return recusa("A AD5X tem uma estação só, com 4 entradas.");
        const json ms_ = d.value("matlStationInfo", json::object());
        int        slot = inteiro("slot", 0) + 1; // a tela conta de 0; a API, de 1
        if (c == "descarregar" && ms_.value("currentSlot", 0) > 0)
            slot = ms_.value("currentSlot", 0); // devolve para a entrada de onde o filamento veio
        if (slot < 1 || slot > 4)
            return recusa("Entrada inválida (a AD5X tem as entradas 1 a 4).");
        if (c == "carregar")
            for (const auto& s : ms_.value("slotInfos", json::array()))
                if (s.value("slotId", 0) == slot && !sim(s, "hasFilament"))
                    return recusa("A entrada " + std::to_string(slot) + " está vazia.");
        return ctl("ms_cmd", {{"action", c == "carregar" ? 0 : 1}, {"slot", slot}}, "matlStationInfo.stateAction", c == "carregar" ? 1 : 2);
    }
    if (c == "emergencia") {
        if (!ad5x)
            return nao("Nesta impressora a parada de emergência pela rede não faz nada; use Parar.");
        return gcode({"M112"});
    }
    if (c == "camera") {
        if (!m5)
            return nao("A câmera desta impressora não liga pela rede; se houver câmera, ela aparece sozinha.");
        return ctl("streamCtrl_cmd", {{"action", f.value("ligar", true) ? "open" : "close"}});
    }
    if (c == "pular_peca")
        return nao("Esta impressora não pula peças pela rede.");
    if (c == "secar")
        return nao("Esta impressora não seca filamento pela rede.");
    return nao("Este controle não existe nesta impressora.");
}

std::vector<std::string> FilunaFlashforgeAgent::controles_existentes(const json& detail)
{
    // a mesma regra de traduzir(): um controle existe se não dá "não existe" com a impressora no estado em que ele vale
    json parado = detail.contains("detail") ? detail["detail"] : detail, imprimindo = parado;
    if (!parado.is_object())
        return {};
    parado["status"] = "ready", parado["rightTemp"] = 220.0, imprimindo["status"] = "printing";
    const auto so = so_imprimindo();
    std::vector<std::string> r;
    for (const char* c : {"bico", "mesa", "home", "mover", "luz", "ventilador", "ventilador_aux", "ventilador_caixa", "velocidade",
                          "carregar", "descarregar", "extrudar", "recuar", "emergencia", "camera", "arquivos"}) {
        const bool imp = std::find(so.begin(), so.end(), c) != so.end();
        if (traduzir(json{{"command", c}, {"valor", 50}, {"eixo", "x"}, {"distancia", 1}}, imp ? imprimindo : parado).via != Traducao::Via::nao_existe)
            r.push_back(c);
    }
    return r;
}

bool FilunaFlashforgeAgent::conferiu(const Traducao& t, const json& detail)
{
    if (t.conferir.empty())
        return false;
    const json* v = detail.contains("detail") ? &detail["detail"] : &detail;
    std::istringstream partes(t.conferir);
    std::string        p;
    while (std::getline(partes, p, '.')) {
        if (!v->is_object() || !v->contains(p))
            return false;
        v = &(*v)[p];
    }
    auto igual = [&](const json& e) {
        if (e.is_number() && v->is_number())
            return std::abs(e.get<double>() - v->get<double>()) < 0.5;
        if (e.is_string() && v->is_string())
            return e.get<std::string>() == v->get<std::string>();
        return false;
    };
    if (t.esperado.is_array()) {
        for (const auto& e : t.esperado)
            if (igual(e))
                return true;
        return false;
    }
    return igual(t.esperado);
}

json FilunaFlashforgeAgent::mapa_materiais(const std::string& ams_mapping, const json& detail, std::string& erro)
{
    const json& d    = detail.contains("detail") ? detail["detail"] : detail;
    json        maps = json::array();
    const json  m    = json::parse(ams_mapping.empty() ? std::string("[]") : ams_mapping, nullptr, false);
    if (!m.is_array())
        return maps;
    const json slots = d.value("matlStationInfo", json::object()).value("slotInfos", json::array());
    for (std::size_t i = 0; i < m.size(); ++i) {
        if (!m[i].is_number_integer() || m[i].get<int>() < 0)
            continue;
        const int slot = m[i].get<int>() + 1;
        if (i > 3 || slot > 4) {
            erro = "A AD5X imprime até 4 cores (entradas 1 a 4).";
            return json::array();
        }
        std::string nome = "PLA", cor = "#FFFFFF";
        for (const auto& s : slots)
            if (s.value("slotId", 0) == slot) {
                if (!s.value("materialName", std::string()).empty())
                    nome = s.value("materialName", std::string());
                cor = cor_hex(s.value("materialColor", std::string()));
            }
        // o G-code já sai com a ferramenta = entrada escolhida (FilunaImpressao), então a cor da ferramenta é a da entrada
        maps.push_back({{"toolId", int(i)}, {"slotId", slot}, {"materialName", nome}, {"toolMaterialColor", cor}, {"slotMaterialColor", cor}});
    }
    return maps;
}

std::string FilunaFlashforgeAgent::nome_seguro(const std::string& nome)
{
    // só o nome, sem a pasta (com "/" ou "\\", em qualquer sistema)
    std::string base = nome.substr(nome.find_last_of("/\\") == std::string::npos ? 0 : nome.find_last_of("/\\") + 1), ext;
    for (const char* e : {".gcode", ".3mf", ".gx", ".g"})
        if (boost::iends_with(base, e)) {
            ext = e;
            base.resize(base.size() - ext.size());
            break;
        }
    std::string limpo;
    for (unsigned char ch : base) {
        const bool ok = (ch < 0x80 && std::isalnum(ch)) || ch == '-' || ch == '_' || ch == '.';
        if (ok)
            limpo += char(ch);
        else if (limpo.empty() || limpo.back() != '_')
            limpo += '_';
    }
    while (!limpo.empty() && (limpo.front() == '_' || limpo.front() == '.'))
        limpo.erase(0, 1);
    if (limpo.size() > 60)
        limpo.resize(60);
    if (limpo.empty())
        limpo = "filuna";
    return limpo + (ext.empty() ? std::string(".gcode") : ext);
}

json FilunaFlashforgeAgent::sem_dados_pessoais(const json& reply)
{
    json r = reply;
    json& d = r.contains("detail") && r["detail"].is_object() ? r["detail"] : r;
    for (const char* k : {"ipAddr", "macAddr", "flashRegisterCode", "polarRegisterCode", "cameraStreamUrl", "printFileThumbUrl", "location"})
        d.erase(k);
    return r;
}

FilunaFlashforgeAgent::Resultado FilunaFlashforgeAgent::canal_gcode(const std::string& ip, unsigned short porta, const std::vector<std::string>& linhas, int prazo_ms)
{
    Resultado       r;
    r.em = agora_s();
    net::io_context ioc;
    tcp::socket     s(ioc);
    std::string     erro;
    if (!conectar(ioc, s, ip, porta, ms(std::min(prazo_ms, 5000)), erro)) {
        r.estado = "sem_resposta", r.motivo = "O canal de comandos da impressora (porta 8899) não respondeu.";
        return r;
    }
    auto troca = [&](const std::string& linha, int prazo, std::string& resp) -> bool {
        const std::string         out = "~" + linha + "\r\n";
        boost::system::error_code ec;
        bool                      fim = false;
        net::async_write(s, net::buffer(out), [&](const boost::system::error_code& e, std::size_t) { ec = e, fim = true; });
        if (!esperar(ioc, s, fim, ms(prazo)) || ec)
            return false;
        resp.clear();
        std::array<char, 512> b;
        const auto            limite = std::chrono::steady_clock::now() + ms(prazo);
        while (true) {
            const auto falta = std::chrono::duration_cast<ms>(limite - std::chrono::steady_clock::now());
            if (falta.count() <= 0)
                return false;
            std::size_t n = 0;
            fim           = false;
            s.async_read_some(net::buffer(b), [&](const boost::system::error_code& e, std::size_t k) { ec = e, n = k, fim = true; });
            if (!esperar(ioc, s, fim, falta))
                return false;
            resp.append(b.data(), n);
            if (resposta_completa(resp))
                return true;
            if (ec)
                return false;
        }
    };
    std::string resp;
    if (!troca("M601 S1", std::min(prazo_ms, 5000), resp) || minusc(resp).find("control success") == std::string::npos) {
        r.estado = resp.empty() ? "sem_resposta" : "recusado";
        r.motivo = resp.empty() ? "A impressora não respondeu ao pedido de controle (porta 8899)." :
                                  "Outro programa está com o controle da impressora (por exemplo o FlashPrint). Feche-o e tente de novo.";
        return r;
    }
    for (const auto& l : linhas) {
        const int prazo = boost::starts_with(l, "G28") ? std::max(prazo_ms, 40000) : prazo_ms; // home pode responder só no fim
        if (!troca(l, prazo, resp)) {
            r.estado = "sem_resposta", r.motivo = "A impressora não respondeu em " + std::to_string(prazo / 1000) + " s. Confira na tela dela.";
            break;
        }
        if (minusc(resp).find("error") != std::string::npos || minusc(resp).find("received") == std::string::npos) {
            r.estado = "recusado", r.motivo = "A impressora recusou o comando.";
            std::string l1 = resp.substr(0, resp.find_first_of("\r\n"));
            BOOST_LOG_TRIVIAL(warning) << "FilunaFlashforgeAgent: 8899 recusou " << l.substr(0, l.find(' ')) << ": " << l1.substr(0, 80);
            break;
        }
    }
    if (r.estado.empty())
        r.estado = "aceito", r.motivo = "A impressora confirmou que recebeu o comando.";
    troca("M602", 3000, resp); // devolve o controle (o FlashPrint e a tela da impressora voltam a poder usar)
    boost::system::error_code ig;
    s.close(ig);
    return r;
}

FilunaFlashforgeAgent::RespostaApi FilunaFlashforgeAgent::api(const std::string& path, json corpo, int prazo_ms)
{
    RespostaApi    a;
    std::string    ip;
    unsigned short porta;
    {
        std::lock_guard<std::recursive_mutex> l(m_mutex);
        ip = m_ip, porta = m_ports.http;
        corpo["serialNumber"] = m_sn; // dados do cliente: só no corpo do pedido, nunca no registro
        corpo["checkCode"]    = m_code;
    }
    http::request<http::string_body> req{http::verb::post, "/" + path, 11};
    req.set(http::field::host, ip);
    req.set(http::field::content_type, "application/json");
    req.body() = corpo.dump();
    unsigned    status = 0;
    std::string body, erro;
    if (!http_ida_volta(ip, porta, req, false, ms(prazo_ms), ms(prazo_ms), status, body, erro)) {
        a.motivo = erro;
        return a;
    }
    a.respondeu = true;
    a.corpo     = json::parse(body, nullptr, false);
    if (status != 200 || !a.corpo.is_object()) {
        a.codigo = int(status);
        a.motivo = status == 404 ? "Esta impressora não tem este recurso na API local." : "A impressora respondeu de um jeito inesperado (HTTP " + std::to_string(status) + ").";
        return a;
    }
    a.codigo = a.corpo.value("code", 0);
    a.ok     = a.codigo == 0;
    if (!a.ok)
        a.motivo = motivo_da_api(a.codigo, a.corpo.value("message", std::string()));
    return a;
}

void FilunaFlashforgeAgent::dispatch(const std::string& payload)
{
    OnMessageFn   local, cloud;
    QueueOnMainFn q;
    std::string   dev;
    {
        std::lock_guard<std::recursive_mutex> l(m_mutex);
        local = m_on_local_message, cloud = m_on_message, q = m_queue_on_main, dev = m_sn;
    }
    auto call = [local, cloud, dev, payload] {
        if (local)
            local(dev, payload);
        else if (cloud)
            cloud(dev, payload);
    };
    q ? q(call) : call();
}

void FilunaFlashforgeAgent::dispatch_connect(int state, const std::string& msg)
{
    OnLocalConnectedFn fn;
    QueueOnMainFn      q;
    std::string        dev;
    {
        std::lock_guard<std::recursive_mutex> l(m_mutex);
        fn = m_on_local_connect, q = m_queue_on_main, dev = m_sn;
    }
    if (!fn)
        return;
    auto call = [fn, state, dev, msg] { fn(state, dev, msg); };
    q ? q(call) : call();
}

void FilunaFlashforgeAgent::registrar(const Resultado& r)
{
    std::string sn;
    {
        std::lock_guard<std::recursive_mutex> l(m_mutex);
        sn = m_sn;
    }
    {
        std::lock_guard<std::mutex> g(resultados_mutex());
        resultados()[sn] = r;
    }
    BOOST_LOG_TRIVIAL(info) << "FilunaFlashforgeAgent: controle " << r.pedido << " -> " << r.estado; // sem série, código ou IP
}

FilunaFlashforgeAgent::Resultado FilunaFlashforgeAgent::resultado_de(const std::string& dev_id)
{
    std::lock_guard<std::mutex> g(resultados_mutex());
    auto it = resultados().find(dev_id);
    return it == resultados().end() ? Resultado{} : it->second;
}

void FilunaFlashforgeAgent::poll_loop()
{
    int falhas = 0;
    while (m_polling) {
        std::string sn;
        {
            std::lock_guard<std::recursive_mutex> l(m_mutex);
            sn = m_sn;
        }
        RespostaApi a = api("detail", json::object(), m_ports.prazo_ms);
        if (a.ok) {
            falhas = 0;
            const json d  = a.corpo.value("detail", json::object());
            const json ps = to_push_status(a.corpo);
            std::optional<Resultado> fim;
            {
                std::lock_guard<std::recursive_mutex> l(m_mutex);
                m_detalhe = d;
                if (m_pendente.ativo) {
                    if (conferiu(m_pendente.t, d))
                        fim = Resultado{m_pendente.pedido, "feito", "A impressora mostrou a mudança.", agora_s()};
                    else if (std::chrono::steady_clock::now() > m_pendente.limite)
                        fim = Resultado{m_pendente.pedido, "sem_confirmacao",
                                        "A impressora aceitou o pedido, mas não mostrou a mudança em " + std::to_string(m_ports.conferir_ms / 1000) +
                                            " s. Confira na tela dela.",
                                        agora_s()};
                    if (fim)
                        m_pendente.ativo = false;
                }
            }
            if (fim)
                registrar(*fim);
            {   // ajustes como a impressora informa (ventiladores em %, velocidade no nível da tela)
                json aj = json::object();
                if (d.contains("coolingFanSpeed") && d["coolingFanSpeed"].is_number())
                    aj["ventilador"] = d["coolingFanSpeed"].get<int>();
                if (modelo_de(d) == Modelo::m5pro && d.contains("chamberFanSpeed") && d["chamberFanSpeed"].is_number())
                    aj["ventilador_caixa"] = d["chamberFanSpeed"].get<int>();
                if (d.contains("printSpeedAdjust") && d["printSpeedAdjust"].is_number()) {
                    const int v = d["printSpeedAdjust"].get<int>();
                    aj["velocidade"] = v <= 75 ? 0 : v <= 112 ? 1 : v <= 137 ? 2 : 3;
                }
                if (!aj.empty())
                    Filuna::set_ajustes(sn, aj.dump());
            }
            Filuna::set_erro(sn, ps["print"].value("filuna_erro", std::string()));
            Filuna::set_bruto(sn, sem_dados_pessoais(a.corpo).dump()); // Raio X: /detail sem IP, MAC e registros
            dispatch(ps.dump());
        } else if (++falhas == 5) {
            dispatch_connect(ConnectStatusLost, a.motivo);
        }
        for (int i = 0; i < m_ports.poll_ms / 50 && m_polling; ++i)
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
}

int FilunaFlashforgeAgent::send_message(std::string d, std::string j, int q, int f) { return send_message_to_printer(std::move(d), std::move(j), q, f); }

int FilunaFlashforgeAgent::connect_printer(const PrinterConnectionParams& p)
{
    disconnect_printer();
    {
        std::lock_guard<std::recursive_mutex> l(m_mutex);
        m_sn = p.dev_id, m_ip = p.host, m_code = p.password;
        if (m_sn.empty())
            for (const auto& [sn, js] : m_seen)
                if (json::parse(js, nullptr, false).value("dev_ip", "") == p.host)
                    m_sn = sn;
        if (!p.port.empty())
            m_ports.http = static_cast<unsigned short>(std::stoi(p.port));
    }
    std::string sn;
    {
        std::lock_guard<std::recursive_mutex> l(m_mutex);
        sn = m_sn;
    }
    if (sn.empty()) {
        dispatch_connect(ConnectStatusFailed, "Informe IP, número de série e código da impressora.");
        return BAMBU_NETWORK_ERR_CONNECT_FAILED;
    }
    RespostaApi a = api("detail", json::object(), std::max(m_ports.prazo_ms, 10000));
    if (!a.ok) {
        dispatch_connect(ConnectStatusFailed, a.motivo);
        return BAMBU_NETWORK_ERR_CONNECT_FAILED;
    }
    {
        std::lock_guard<std::recursive_mutex> l(m_mutex);
        m_detalhe = a.corpo.value("detail", json::object());
        if (m_selected.empty())
            m_selected = m_sn;
    }
    dispatch_connect(ConnectStatusOk, "");
    dispatch(to_push_status(a.corpo).dump());
    if (m_on_connected)
        m_on_connected("detail");
    m_polling = true;
    m_poll    = std::thread([this] { poll_loop(); });
    return BAMBU_NETWORK_SUCCESS;
}

int FilunaFlashforgeAgent::disconnect_printer()
{
    m_polling = false;
    if (m_poll.joinable())
        m_poll.join();
    return BAMBU_NETWORK_SUCCESS;
}

int FilunaFlashforgeAgent::send_message_to_printer(std::string, std::string json_str, int, int)
{
    json cmd = json::parse(json_str, nullptr, false);
    if (!cmd.is_object())
        return BAMBU_NETWORK_ERR_INVALID_HANDLE;
    // Controles da tela do Filuna ({"filuna": {...}}): fazem de verdade ou dizem por que não
    if (cmd.contains("filuna") && cmd["filuna"].is_object())
        return controle_filuna(cmd["filuna"]);
    if (cmd.contains("pushing"))
        return BAMBU_NETWORK_SUCCESS; // o estado já chega pela consulta periódica
    const std::string action = action_for(cmd);
    if (action.empty())
        // comando no formato da Bambu que esta marca não tem (o programa manda vários por conta própria): ignora em
        // silêncio. Devolver "não suportado" abria a cada vez a janela "controle não suportado", que travava o programa.
        return BAMBU_NETWORK_SUCCESS;
    return controle_filuna(json{{"command", action == "pause" ? "pausar" : action == "continue" ? "continuar" : "parar"}});
}

int FilunaFlashforgeAgent::controle_filuna(const json& f)
{
    json        d;
    std::string ip;
    {
        std::lock_guard<std::recursive_mutex> l(m_mutex);
        d = m_detalhe, ip = m_ip;
    }
    const Traducao t = traduzir(f, d);
    Resultado      r{f.value("command", std::string()), "", "", agora_s()};
    using Via = Traducao::Via;
    switch (t.via) {
    case Via::silencioso: return BAMBU_NETWORK_SUCCESS;
    case Via::nao_existe:
        r.estado = "nao_existe", r.motivo = t.motivo;
        registrar(r);
        return ORCA_NETWORK_ERR_CMD_NOT_SUPPORTED;
    case Via::recusado:
        r.estado = "recusado", r.motivo = t.motivo;
        registrar(r);
        return BAMBU_NETWORK_ERR_INVALID_HANDLE;
    case Via::leitura: {
        RespostaApi a = api("gcodeList", json::object(), m_ports.prazo_ms);
        if (!a.ok) {
            r.estado = a.respondeu ? "recusado" : "sem_resposta", r.motivo = a.motivo;
            registrar(r);
            return BAMBU_NETWORK_ERR_CONNECT_FAILED;
        }
        std::vector<json> fl;
        if (a.corpo.contains("gcodeListDetail") && a.corpo["gcodeListDetail"].is_array()) { // AD5X: com tempo de impressão
            for (const auto& e : a.corpo["gcodeListDetail"])
                if (e.is_object() && e.contains("gcodeFileName") && e["gcodeFileName"].is_string())
                    fl.push_back({{"nome", e["gcodeFileName"]}, {"tempo_s", e.value("printingTime", 0LL)}});
        } else
            for (const auto& e : a.corpo.value("gcodeList", json::array()))
                if (e.is_string())
                    fl.push_back({{"nome", e}});
        if (fl.size() > 8)
            fl.resize(8);
        std::string sn;
        {
            std::lock_guard<std::recursive_mutex> l(m_mutex);
            sn = m_sn;
        }
        Filuna::set_arquivos(sn, json(fl).dump());
        r.estado = "feito";
        registrar(r);
        return BAMBU_NETWORK_SUCCESS;
    }
    case Via::http: {
        RespostaApi a = api("control", json{{"payload", t.payload}}, m_ports.prazo_ms);
        if (!a.ok) {
            r.estado = a.respondeu ? "recusado" : "sem_resposta", r.motivo = a.motivo;
            registrar(r);
            return BAMBU_NETWORK_ERR_CONNECT_FAILED;
        }
        // A API responde 0 a todo /control com o código certo, mesmo quando não faz nada: quando o /detail mostra a
        // mudança, a consulta periódica confere e troca "conferindo" por "feito" (ou "sem_confirmacao" no prazo).
        if (t.conferir.empty())
            r.estado = "aceito", r.motivo = "A impressora aceitou o pedido (ela não informa quando termina).";
        else {
            r.estado = "conferindo", r.motivo = "Pedido aceito; conferindo na impressora.";
            std::lock_guard<std::recursive_mutex> l(m_mutex);
            m_pendente = Pendente{true, t, r.pedido, std::chrono::steady_clock::now() + ms(m_ports.conferir_ms)};
        }
        registrar(r);
        return BAMBU_NETWORK_SUCCESS;
    }
    case Via::tcp: {
        if (m_tcp_ocupado) {
            r.estado = "recusado", r.motivo = "Espere o comando anterior terminar.";
            registrar(r);
            return BAMBU_NETWORK_ERR_INVALID_HANDLE;
        }
        if (m_tcp.joinable())
            m_tcp.join();
        r.estado = "conferindo", r.motivo = "Comando enviado; esperando a impressora responder.";
        registrar(r);
        m_tcp_ocupado = true;
        const unsigned short porta = m_ports.tcp;
        const int            prazo = m_ports.prazo_ms;
        const std::string    pedido = r.pedido;
        // em segundo plano: o home da 5M pode levar dezenas de segundos e a tela não pode travar
        m_tcp = std::thread([this, ip, porta, prazo, pedido, linhas = t.gcode] {
            Resultado fim = canal_gcode(ip, porta, linhas, prazo);
            fim.pedido    = pedido;
            registrar(fim);
            m_tcp_ocupado = false;
        });
        return BAMBU_NETWORK_SUCCESS;
    }
    }
    return BAMBU_NETWORK_ERR_INVALID_HANDLE;
}

bool FilunaFlashforgeAgent::upload(const PrintParams& p, bool print_now, OnUpdateStatusFn update_fn, std::string& error)
{
    auto in_arquivo = Slic3r::Filuna::abrir_leitura(p.filename); // aceita acento no nome e na pasta
    std::istream& in = *in_arquivo;
    if (!in) {
        error = "Não foi possível abrir o arquivo para enviar.";
        return false;
    }
    std::string data((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (data.empty()) {
        error = "O arquivo saiu vazio. Fatie de novo e tente outra vez.";
        return false;
    }
    // nome que a impressora consegue gravar: só ASCII (um nome com acento ou espaço vira "_")
    const std::string name = nome_seguro(p.dst_file.empty() ? boost::filesystem::path(p.filename).filename().string() : p.dst_file);
    std::string    sn, code, ip;
    unsigned short porta;
    json           d;
    {
        std::lock_guard<std::recursive_mutex> l(m_mutex);
        sn = m_sn, code = m_code, ip = m_ip, porta = m_ports.http, d = m_detalhe;
    }
    const Modelo mo = modelo_de(d);
    // Estação de material: só a AD5X (e a Creator 5, que só aceita o mapa quando já começa a imprimir). O mapa vai com
    // os 5 campos que a API documenta (ferramenta, entrada, material, cor da ferramenta, cor da entrada).
    json maps = json::array();
    if (p.task_use_ams && (mo == Modelo::ad5x || (mo == Modelo::creator5 && print_now))) {
        std::string erro_mapa;
        maps = mapa_materiais(p.ams_mapping, d, erro_mapa);
        if (!erro_mapa.empty()) {
            error = erro_mapa;
            return false;
        }
    }
    const bool        estacao  = !maps.empty();
    const std::string boundary = "----FilunaFlashforge7d3a";
    http::request<http::string_body> req{http::verb::post, "/uploadGcode", 11};
    req.set(http::field::host, ip);
    req.set(http::field::content_type, "multipart/form-data; boundary=" + boundary);
    req.set("serialNumber", sn);
    req.set("checkCode", code);
    req.set("fileSize", std::to_string(data.size()));
    req.set("printNow", print_now ? "true" : "false");
    req.set("levelingBeforePrint", p.task_bed_leveling ? "true" : "false");
    req.set("flowCalibration", "false");
    req.set("firstLayerInspection", "false");
    req.set("timeLapseVideo", p.task_record_timelapse ? "true" : "false");
    req.set("useMatlStation", estacao ? "true" : "false");
    req.set("gcodeToolCnt", std::to_string(maps.size())); // 0 sem estação, como a ff-api
    req.set("materialMappings", b64(maps.dump()));         // "W10=" = []
    req.body() = "--" + boundary + "\r\nContent-Disposition: form-data; name=\"gcodeFile\"; filename=\"" + name +
                 "\"\r\nContent-Type: application/octet-stream\r\n\r\n" + data + "\r\n--" + boundary + "--\r\n";
    data.clear();
    if (update_fn)
        update_fn(PrintingStageUpload, 0, "");
    unsigned    status = 0;
    std::string body, erro;
    if (!http_ida_volta(ip, porta, req, true, ms(600000), ms(60000), status, body, erro)) {
        error = erro;
        return false;
    }
    if (update_fn)
        update_fn(PrintingStageUpload, 100, "");
    const json j = json::parse(body, nullptr, false);
    if (status != 200 || !j.is_object() || j.value("code", 0) != 0) {
        const int cod = j.is_object() ? j.value("code", 0) : int(status);
        error = j.is_object() ? motivo_da_api(cod, j.value("message", std::string())) : "A impressora respondeu de um jeito inesperado ao envio.";
        BOOST_LOG_TRIVIAL(warning) << "FilunaFlashforgeAgent: envio recusado, HTTP " << status << " código " << cod;
        return false;
    }
    return true;
}

int FilunaFlashforgeAgent::start_local_print(PrintParams p, OnUpdateStatusFn u, WasCancelledFn)
{
    std::string err;
    if (u)
        u(PrintingStageCreate, 0, "");
    if (!upload(p, true, u, err)) {
        if (u)
            u(PrintingStageERROR, BAMBU_NETWORK_ERR_FTP_UPLOAD_FAILED, err);
        return BAMBU_NETWORK_ERR_FTP_UPLOAD_FAILED;
    }
    if (u)
        u(PrintingStageFinished, 0, "");
    return BAMBU_NETWORK_SUCCESS;
}
int FilunaFlashforgeAgent::start_print(PrintParams p, OnUpdateStatusFn u, WasCancelledFn c, OnWaitFn) { return start_local_print(std::move(p), std::move(u), std::move(c)); }
int FilunaFlashforgeAgent::start_local_print_with_record(PrintParams p, OnUpdateStatusFn u, WasCancelledFn c, OnWaitFn) { return start_local_print(std::move(p), std::move(u), std::move(c)); }
int FilunaFlashforgeAgent::start_send_gcode_to_sdcard(PrintParams p, OnUpdateStatusFn u, WasCancelledFn, OnWaitFn)
{
    std::string err;
    const bool  ok = upload(p, false, u, err);
    if (u)
        u(ok ? PrintingStageFinished : PrintingStageERROR, ok ? 0 : BAMBU_NETWORK_ERR_FTP_UPLOAD_FAILED, err);
    return ok ? BAMBU_NETWORK_SUCCESS : BAMBU_NETWORK_ERR_FTP_UPLOAD_FAILED;
}
int FilunaFlashforgeAgent::start_sdcard_print(PrintParams, OnUpdateStatusFn u, WasCancelledFn)
{
    if (u)
        u(PrintingStageERROR, ORCA_NETWORK_ERR_CMD_NOT_SUPPORTED, "imprimir arquivo já guardado ainda não existe no Filuna para a Flashforge");
    return ORCA_NETWORK_ERR_CMD_NOT_SUPPORTED;
}

bool FilunaFlashforgeAgent::start_discovery(bool start, bool)
{
    if (!start) {
        m_discovering = false;
        if (m_discovery.joinable())
            m_discovery.join();
        return true;
    }
    if (m_discovering.exchange(true))
        return true;
    m_discovery = std::thread([this] {
        using udp = net::ip::udp;
        try {
            net::io_context ioc;
            udp::socket     s(ioc);
            s.open(udp::v4());
            s.set_option(net::socket_base::reuse_address(true));
            s.set_option(net::socket_base::broadcast(true));
            s.bind(udp::endpoint(udp::v4(), m_ports.listen));
            s.non_blocking(true);
            auto last = std::chrono::steady_clock::time_point{}, last_rede = last;
            char buf[1024];
            const std::vector<std::string> redes = Filuna::redes_locais();
            const std::string              msg(DISCOVERY_MSG.begin(), DISCOVERY_MSG.end());
            while (m_discovering) {
                if (std::chrono::steady_clock::now() - last > std::chrono::seconds(2)) {
                    boost::system::error_code ec;
                    for (auto a : {net::ip::address_v4::broadcast(), net::ip::address_v4::loopback()})
                        s.send_to(net::buffer(DISCOVERY_MSG), udp::endpoint(a, m_ports.discovery), 0, ec);
                    perguntar_grupo(s); // Creator 5
                    last = std::chrono::steady_clock::now();
                }
                // O firewall do Windows barra a resposta a um broadcast; a resposta a um pedido mandado direto ao
                // endereço passa. A cada 6 s o pedido vai também para cada endereço das redes do computador.
                if (std::chrono::steady_clock::now() - last_rede > std::chrono::seconds(6)) {
                    Filuna::enviar_para_rede(s, m_ports.discovery, msg, redes);
                    Filuna::enviar_para_rede(s, PORTA_NOVA, msg, redes); // Creator 5
                    last_rede = std::chrono::steady_clock::now();
                }
                udp::endpoint             from;
                boost::system::error_code ec;
                const std::size_t         n = s.receive_from(net::buffer(buf), from, 0, ec);
                if (ec == net::error::would_block) {
                    std::this_thread::sleep_for(std::chrono::milliseconds(100));
                    continue;
                }
                std::string name, serial;
                if (ec || !parse_discovery(std::string(buf, n), name, serial))
                    continue;
                json j{{"dev_id", serial}, {"dev_ip", from.address().to_string()}, {"dev_name", name}, {"dev_type", name},
                       {"dev_signal", "0"}, {"connect_type", "lan"}, {"bind_state", "free"}, {"sec_link", "secure"}, {"ssdp_version", "v1"}};
                OnMsgArrivedFn fn;
                {
                    std::lock_guard<std::recursive_mutex> l(m_mutex);
                    m_seen[serial] = j.dump();
                    fn             = m_on_ssdp;
                }
                if (fn)
                    fn(j.dump());
            }
        } catch (const std::exception& e) {
            BOOST_LOG_TRIVIAL(warning) << "FilunaFlashforgeAgent: descoberta parou: " << e.what();
        }
    });
    return true;
}

int FilunaFlashforgeAgent::bind_detect(std::string dev_ip, std::string, detectResult& d)
{
    std::lock_guard<std::recursive_mutex> l(m_mutex);
    for (const auto& [sn, js] : m_seen) {
        json j = json::parse(js, nullptr, false);
        if (j.value("dev_ip", "") == dev_ip) {
            d.dev_id = sn, d.dev_name = j.value("dev_name", sn), d.model_id = j.value("dev_type", "");
            d.connect_type = "lan", d.bind_state = "free", d.result_msg = "ok";
            return BAMBU_NETWORK_SUCCESS;
        }
    }
    d.result_msg = "impressora não respondeu à descoberta";
    return BAMBU_NETWORK_ERR_CONNECT_FAILED;
}

std::string FilunaFlashforgeAgent::get_user_selected_machine() { std::lock_guard<std::recursive_mutex> l(m_mutex); return m_selected; }
int FilunaFlashforgeAgent::set_user_selected_machine(std::string d) { std::lock_guard<std::recursive_mutex> l(m_mutex); m_selected = std::move(d); return 0; }
int FilunaFlashforgeAgent::set_on_ssdp_msg_fn(OnMsgArrivedFn fn) { std::lock_guard<std::recursive_mutex> l(m_mutex); m_on_ssdp = std::move(fn); return 0; }
int FilunaFlashforgeAgent::set_on_printer_connected_fn(OnPrinterConnectedFn fn) { std::lock_guard<std::recursive_mutex> l(m_mutex); m_on_connected = std::move(fn); return 0; }
int FilunaFlashforgeAgent::set_on_message_fn(OnMessageFn fn) { std::lock_guard<std::recursive_mutex> l(m_mutex); m_on_message = std::move(fn); return 0; }
int FilunaFlashforgeAgent::set_on_local_connect_fn(OnLocalConnectedFn fn) { std::lock_guard<std::recursive_mutex> l(m_mutex); m_on_local_connect = std::move(fn); return 0; }
int FilunaFlashforgeAgent::set_on_local_message_fn(OnMessageFn fn) { std::lock_guard<std::recursive_mutex> l(m_mutex); m_on_local_message = std::move(fn); return 0; }
int FilunaFlashforgeAgent::set_queue_on_main_fn(QueueOnMainFn fn) { std::lock_guard<std::recursive_mutex> l(m_mutex); m_queue_on_main = std::move(fn); return 0; }

} // namespace Slic3r
