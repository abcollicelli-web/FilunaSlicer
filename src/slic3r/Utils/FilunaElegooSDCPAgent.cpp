#include "FilunaElegooSDCPAgent.hpp"
#include "FilunaArquivo.hpp"
#include "FilunaCameraUrls.hpp"
#include "FilunaRede.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <ctime>
#include <deque>
#include <fstream>
#include <random>
#include <vector>

#include <boost/asio/connect.hpp>
#include <boost/asio/io_context.hpp>
#include <boost/asio/ip/tcp.hpp>
#include <boost/asio/ip/udp.hpp>
#include <boost/asio/post.hpp>
#include <boost/beast/core.hpp>
#include <boost/beast/http.hpp>
#include <boost/beast/websocket.hpp>
#include <boost/filesystem/path.hpp>
#include <boost/log/trivial.hpp>
#include <openssl/evp.h>

namespace Slic3r {

namespace net       = boost::asio;
namespace beast     = boost::beast;
namespace http      = boost::beast::http;
namespace websocket = boost::beast::websocket;
using json          = nlohmann::json;

namespace {

std::string hexid(int bytes)
{
    static thread_local std::mt19937_64 rng{std::random_device{}()};
    static const char*                  hex = "0123456789abcdef";
    std::string                         s;
    for (int i = 0; i < bytes * 2; ++i)
        s.push_back(hex[rng() % 16]);
    return s;
}

std::string md5_hex(const std::string& data)
{
    unsigned char md[EVP_MAX_MD_SIZE];
    unsigned int  n = 0;
    EVP_Digest(data.data(), data.size(), md, &n, EVP_md5(), nullptr);
    static const char* hex = "0123456789abcdef";
    std::string        o;
    for (unsigned i = 0; i < n; ++i)
        o.push_back(hex[md[i] >> 4]), o.push_back(hex[md[i] & 15]);
    return o;
}

} // namespace

struct FilunaElegooSDCPAgent::Ws
{
    net::io_context                       ioc;
    websocket::stream<beast::tcp_stream>  ws{ioc};
    beast::flat_buffer                    buf;
    std::deque<std::string>               tx;
    std::function<void(const std::string&)> on_text;
    std::function<void(const std::string&)> on_closed;
    bool                                  closing = false;

    void read()
    {
        ws.async_read(buf, [this](beast::error_code ec, std::size_t) {
            if (ec) {
                if (!closing && on_closed)
                    on_closed(ec.message());
                return;
            }
            const std::string t = beast::buffers_to_string(buf.data());
            buf.consume(buf.size());
            if (on_text)
                on_text(t);
            read();
        });
    }
    void write_next()
    {
        if (tx.empty())
            return;
        ws.async_write(net::buffer(tx.front()), [this](beast::error_code ec, std::size_t) {
            if (ec)
                return;
            tx.pop_front();
            write_next();
        });
    }
    void send(std::string s)
    {
        const bool idle = tx.empty();
        tx.push_back(std::move(s));
        if (idle)
            write_next();
    }
};

AgentInfo FilunaElegooSDCPAgent::get_agent_info_static()
{
    return AgentInfo{FILUNA_ELEGOO_SDCP_AGENT_ID, "Elegoo Centauri Carbon (SDCP)", "1.0.0", "Protocolo aberto SDCP v3: UDP 3000, WebSocket 3030, HTTP de envio"};
}

FilunaElegooSDCPAgent::FilunaElegooSDCPAgent(std::string) {}
FilunaElegooSDCPAgent::~FilunaElegooSDCPAgent()
{
    m_fim  = true;
    m_quer = false;
    if (m_vigia.joinable())
        m_vigia.join();
    start_discovery(false, false);
    fechar();
}

void FilunaElegooSDCPAgent::vigia()
{
    auto ultimo_ping = std::chrono::steady_clock::now(), ultimo_estado = ultimo_ping, ultima_tentativa = ultimo_ping;
    while (!m_fim) {
        std::this_thread::sleep_for(std::chrono::seconds(1));
        const auto agora = std::chrono::steady_clock::now();
        if (m_running && !m_caiu) {
            if (agora - ultimo_ping >= std::chrono::seconds(25)) {
                ultimo_ping = agora;
                std::lock_guard<std::recursive_mutex> l(m_mutex);
                if (m_ws)
                    net::post(m_ws->ioc, [w = m_ws.get()] {
                        w->ws.async_ping({}, [](beast::error_code) {});
                    });
            }
            if (agora - ultimo_estado >= std::chrono::seconds(60)) {
                ultimo_estado = agora;
                send_cmd(0, json::object()); // estado: mantém a impressora mandando o relatório
            }
        }
        if (m_quer && m_caiu && agora - ultima_tentativa >= std::chrono::seconds(10)) {
            ultima_tentativa = agora;
            std::unique_lock<std::mutex> g(m_conectando, std::try_to_lock);
            if (!g.owns_lock() || !m_quer)
                continue;
            PrinterConnectionParams p;
            {
                std::lock_guard<std::recursive_mutex> l(m_mutex);
                p = m_params;
            }
            BOOST_LOG_TRIVIAL(info) << "FilunaElegooSDCPAgent: conexão caiu, religando"; // sem IP no registro
            if (conectar(p, true) == BAMBU_NETWORK_SUCCESS)
                ultimo_ping = ultimo_estado = std::chrono::steady_clock::now();
        }
    }
}

json FilunaElegooSDCPAgent::to_push_status(const json& msg)
{
    const json st = msg.contains("Status") ? msg["Status"] : msg;
    const json pi = st.value("PrintInfo", json::object());
    const int  ps = pi.value("Status", 0);
    bool       ativo = false;
    for (const auto& c : st.value("CurrentStatus", json::array()))
        ativo |= c.is_number_integer() && c.get<int>() == 1;
    std::string gs = "IDLE";
    if (ps == 5 || ps == 6)
        gs = "PAUSE";
    else if (ps == 7 || ps == 8)
        gs = "FAILED";
    else if (ps == 9)
        gs = "FINISH";
    else if (ps != 0 || ativo)
        gs = "RUNNING";
    json p{{"command", "push_status"}, {"sequence_id", "0"}, {"gcode_state", gs},
           {"mc_percent", pi.value("Progress", 0)}, {"layer_num", pi.value("CurrentLayer", 0)}, {"total_layer_num", pi.value("TotalLayer", 0)},
           {"subtask_name", pi.value("Filename", std::string())}, {"gcode_file", pi.value("Filename", std::string())},
           {"mc_remaining_time", std::max(0, (pi.value("TotalTicks", 0) - pi.value("CurrentTicks", 0)) / 60000)},
           {"nozzle_temper", st.value("TempOfNozzle", 0.0)}, {"nozzle_target_temper", st.value("TempTargetNozzle", 0.0)},
           {"bed_temper", st.value("TempOfHotbed", 0.0)}, {"bed_target_temper", st.value("TempTargetHotbed", 0.0)}};
    // erro informado pela impressora (PrintInfo.ErrorNumber, 0 = sem erro): texto para a tela e os alertas
    const int en = pi.contains("ErrorNumber") && pi["ErrorNumber"].is_number_integer() ? pi["ErrorNumber"].get<int>() : 0;
    p["filuna_erro"] = en != 0 ? "A impressora informou um erro (código " + std::to_string(en) + ")" : std::string();
    // Câmara, ventiladores e luz como a impressora informa (nomes do relatório SDCP: TempOfBox, CurrentFanSpeed em
    // 0-100, LightStatus.SecondLight), no formato que o motor do Orca já lê (DevFan: texto de 0 a 15; lights_report).
    if (st.contains("TempOfBox") && st["TempOfBox"].is_number())
        p["chamber_temper"] = st["TempOfBox"].get<double>();
    const json fan = st.value("CurrentFanSpeed", json::object());
    const std::pair<const char*, const char*> FANS[] = {{"ModelFan", "cooling_fan_speed"}, {"AuxiliaryFan", "big_fan1_speed"}, {"BoxFan", "big_fan2_speed"}};
    for (const auto& f : FANS)
        if (fan.is_object() && fan.contains(f.first) && fan[f.first].is_number())
            p[f.second] = std::to_string(int(std::max(0.0, std::min(100.0, fan[f.first].get<double>())) * 15.0 / 100.0 + 0.5));
    const json luz = st.value("LightStatus", json::object());
    if (luz.is_object() && luz.contains("SecondLight") && luz["SecondLight"].is_number())
        p["lights_report"] = json::array({{{"node", "chamber_light"}, {"mode", luz["SecondLight"].get<double>() != 0 ? "on" : "off"}}});
    return json{{"print", p}};
}

// Controle da tela -> pedido SDCP. Fontes (links e datas no FILUNA/MARCAS/elegoo-cc1-sdcp.md):
//  [E] SDK oficial Elegoo-Link, adaptador elegoo_fdm_cc (formato do pedido; a própria Elegoo deixa 401/402/403 desligados)
//  [P] pycentauri docs/PROTOCOL.md (testado na CC1, firmware V1.1.46 e OpenCentauri V0.3.0-o)
//  [H] elegoo-homeassistant (integração usada na CC1 de fábrica)
//  [S] SDCP V3.0.0 oficial (cbd-tech)
FilunaElegooSDCPAgent::Traducao FilunaElegooSDCPAgent::traduzir_controle(const json& f)
{
    Traducao          t;
    const std::string c = f.is_object() ? f.value("command", std::string()) : std::string();
    auto num = [&](const char* k, double lo, double hi) {
        const double v = f.contains(k) && f[k].is_number() ? f[k].get<double>() : 0.0;
        return std::max(lo, std::min(hi, v));
    };
    auto ajuste = [&](json d) { t.cmd = 403, t.dados = std::move(d), t.provado = true; };
    if (c == "bico")
        ajuste({{"TempTargetNozzle", int(num("valor", 0, 320))}}); // [E][P][H]
    else if (c == "mesa")
        ajuste({{"TempTargetHotbed", int(num("valor", 0, 110))}}); // [E][P][H]; a mesa da CC1 vai até 110 °C
    else if (c == "ventilador")
        ajuste({{"TargetFanSpeed", {{"ModelFan", int(num("valor", 0, 100))}}}}); // [E][P][H]
    else if (c == "ventilador_aux")
        ajuste({{"TargetFanSpeed", {{"AuxiliaryFan", int(num("valor", 0, 100))}}}});
    else if (c == "ventilador_caixa")
        ajuste({{"TargetFanSpeed", {{"BoxFan", int(num("valor", 0, 100))}}}});
    else if (c == "luz") {
        const bool l = f.value("ligar", false);
        ajuste({{"LightStatus", {{"SecondLight", l ? 1 : 0}, {"RgbLight", l ? json::array({255, 255, 255}) : json::array({0, 0, 0})}}}}); // [H][P]
    } else if (c == "velocidade") {
        // tela: 0 silencioso, 1 normal, 2 esporte, 3 máximo -> PrintSpeedPct 50/100/130/160 [P][E]; só vale imprimindo [P]
        static const int PCT[] = {50, 100, 130, 160};
        ajuste({{"PrintSpeedPct", PCT[int(num("valor", 0, 3))]}});
        t.so_imprimindo = true;
    } else if (c == "pausar")
        t.cmd = 129, t.provado = true; // [S]
    else if (c == "parar")
        t.cmd = 130, t.provado = true;
    else if (c == "continuar")
        t.cmd = 131, t.provado = true;
    else if (c == "arquivos")
        t.cmd = 258, t.dados = {{"Url", "/local"}}, t.provado = true; // [S][P]; pedido vazio derruba o firmware [P]
    else if (c == "camera")
        t.cmd = 386, t.dados = {{"Enable", 1}}, t.provado = true; // [S][H]
    else if (c == "home") {
        // 402 existe só no SDK, desligado pela Elegoo, e a integração [H] marca como da CC2: sem prova na CC1, não sai.
        std::string e = f.value("eixos", std::string("xyz"));
        std::transform(e.begin(), e.end(), e.begin(), [](unsigned char ch) { return char(std::toupper(ch)); });
        t.cmd = 402, t.dados = {{"Axis", e}};
    } else if (c == "mover") {
        std::string e = f.value("eixo", std::string("x"));
        std::transform(e.begin(), e.end(), e.begin(), [](unsigned char ch) { return char(std::toupper(ch)); });
        t.cmd = 401, t.dados = {{"Axis", e}, {"Step", num("distancia", -100, 100)}}; // idem: não sai
    }
    // camara (a CC1 não tem aquecedor de câmara), extrudar, recuar, carregar, descarregar (1024/1025 sem formato
    // publicado), emergencia, pular_peca: não existem no SDCP da CC1 -> cmd -1.
    return t;
}

std::string FilunaElegooSDCPAgent::motivo_ack(int cmd, int ack)
{
    if (ack == 0)
        return {};
    if (cmd == 128) // [S] e ElegooLink.cpp do Orca
        switch (ack) {
        case 1: return "A impressora está ocupada. Espere ela terminar o que está fazendo.";
        case 2: return "A impressora não achou o arquivo enviado. Envie de novo.";
        case 3: return "O arquivo chegou com defeito na impressora. Envie de novo.";
        case 4: return "A impressora não conseguiu ler o arquivo. Envie de novo.";
        case 5: return "O arquivo não serve para esta impressora.";
        case 6: return "A impressora não reconhece o formato do arquivo.";
        case 7: return "O arquivo foi preparado para outro modelo de impressora. Escolha a impressora certa e fatie de novo.";
        default: break;
        }
    if (cmd == 386) // [S]
        switch (ack) {
        case 1: return "A câmera já está aberta no máximo de lugares. Feche a câmera em outro aparelho e tente de novo.";
        case 2: return "Esta impressora não tem câmera ligada.";
        default: return "A câmera da impressora deu um erro. Desligue e ligue a impressora se continuar.";
        }
    if (ack < 0)
        return "A impressora respondeu sem confirmar o pedido.";
    return "A impressora recusou o pedido. Confira na tela dela se está ocupada ou com algum aviso.";
}

std::string FilunaElegooSDCPAgent::camera_do_video(const std::string& video_url, const std::string& ip)
{
    // Só http:// no MESMO endereço da impressora (a mesma regra das outras marcas); o resto é descartado.
    std::string u = video_url;
    if (u.empty() || ip.empty())
        return {};
    if (u.find("://") == std::string::npos)
        u = "http://" + u; // a CC1 pode responder "IP:3031/video" sem o começo [H]
    if (u.rfind("http://", 0) != 0)
        return {};
    const std::string resto = u.substr(7);
    const std::string host  = resto.substr(0, resto.find_first_of(":/"));
    return host == ip ? u : std::string();
}

json FilunaElegooSDCPAgent::arquivos_do_258(const json& r)
{
    json lista = json::array();
    if (!r.is_object() || !r.contains("FileList") || !r["FileList"].is_array())
        return lista;
    for (const auto& a : r["FileList"]) {
        if (!a.is_object() || a.value("type", 1) != 1) // 0 = pasta, 1 = arquivo [S]
            continue;
        std::string n = a.value("name", std::string());
        n             = n.substr(n.find_last_of('/') == std::string::npos ? 0 : n.find_last_of('/') + 1);
        if (!n.empty())
            lista.push_back({{"nome", n}});
        if (lista.size() >= 20)
            break;
    }
    return lista;
}

json FilunaElegooSDCPAgent::limpar_atributos(const json& a)
{
    if (!a.is_object())
        return json::object();
    json l = a;
    for (const char* k : {"MainboardIP", "MainboardID", "MainboardMAC", "SerialNumber", "SN", "MacAddress", "IP", "Mac"})
        l.erase(k);
    return l;
}

json FilunaElegooSDCPAgent::ajustes_do_status(const json& msg)
{
    const json st = msg.contains("Status") ? msg["Status"] : msg;
    json       aj = json::object();
    const json fan = st.value("CurrentFanSpeed", json::object());
    const std::pair<const char*, const char*> FANS[] = {{"ModelFan", "ventilador"}, {"AuxiliaryFan", "ventilador_aux"}, {"BoxFan", "ventilador_caixa"}};
    for (const auto& f : FANS)
        if (fan.is_object() && fan.contains(f.first) && fan[f.first].is_number())
            aj[f.second] = int(std::max(0.0, std::min(100.0, fan[f.first].get<double>())) + 0.5);
    const json pi = st.value("PrintInfo", json::object());
    if (pi.is_object() && pi.contains("PrintSpeedPct") && pi["PrintSpeedPct"].is_number()) {
        const int pct = int(pi["PrintSpeedPct"].get<double>());
        if (pct > 0)
            aj["velocidade"] = pct < 100 ? 0 : pct < 130 ? 1 : pct < 160 ? 2 : 3;
    }
    return aj;
}

int FilunaElegooSDCPAgent::codigo_de_retorno(const Resultado& r)
{
    switch (r.fim) {
    case Fim::feito: return BAMBU_NETWORK_SUCCESS;
    case Fim::recusou: return BAMBU_NETWORK_ERR_INVALID_RESULT;
    case Fim::sem_resposta: return BAMBU_NETWORK_ERR_TIMEOUT;
    case Fim::nao_existe: return ORCA_NETWORK_ERR_CMD_NOT_SUPPORTED;
    case Fim::sem_conexao:
    default: return BAMBU_NETWORK_ERR_CONNECT_FAILED;
    }
}

std::string FilunaElegooSDCPAgent::discovery_to_json(const std::string& reply, const std::string& ip)
{
    json r = json::parse(reply, nullptr, false);
    if (!r.is_object() || !r.contains("Data") || !r["Data"].is_object())
        return {};
    const json& d = r["Data"];
    if (d.value("MainboardID", std::string()).empty())
        return {};
    json j{{"dev_id", d.value("MainboardID", std::string())}, {"dev_ip", d.value("MainboardIP", ip)},
           {"dev_name", d.value("Name", d.value("MachineName", std::string("Elegoo")))}, {"dev_type", d.value("MachineName", std::string())},
           {"dev_signal", "0"}, {"connect_type", "lan"}, {"bind_state", "free"}, {"sec_link", "secure"},
           {"ssdp_version", d.value("ProtocolVersion", std::string("V3.0.0"))}};
    return j.dump();
}

void FilunaElegooSDCPAgent::dispatch(const std::string& payload)
{
    OnMessageFn   local, cloud;
    QueueOnMainFn q;
    std::string   dev;
    {
        std::lock_guard<std::recursive_mutex> l(m_mutex);
        local = m_on_local_message, cloud = m_on_message, q = m_queue_on_main, dev = m_mainboard;
    }
    auto c = [local, cloud, dev, payload] {
        if (local)
            local(dev, payload);
        else if (cloud)
            cloud(dev, payload);
    };
    q ? q(c) : c();
}

void FilunaElegooSDCPAgent::dispatch_connect(int state, const std::string& msg)
{
    OnLocalConnectedFn fn;
    QueueOnMainFn      q;
    std::string        dev;
    {
        std::lock_guard<std::recursive_mutex> l(m_mutex);
        fn = m_on_local_connect, q = m_queue_on_main, dev = m_mainboard;
    }
    if (!fn)
        return;
    auto c = [fn, state, dev, msg] { fn(state, dev, msg); };
    q ? q(c) : c();
}

bool FilunaElegooSDCPAgent::send_cmd(int cmd, const json& data) { return !enviar(cmd, data).empty(); }

std::string FilunaElegooSDCPAgent::enviar(int cmd, const json& data, std::string rid)
{
    std::lock_guard<std::recursive_mutex> l(m_mutex);
    if (!m_ws || !m_running)
        return {};
    if (rid.empty())
        rid = hexid(16);
    const auto ts = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
    json       req{{"Id", hexid(16)},
                   {"Data", {{"Cmd", cmd}, {"Data", data}, {"RequestID", rid}, {"MainboardID", m_mainboard}, {"TimeStamp", ts}, {"From", 0}}},
                   {"Topic", "sdcp/request/" + m_mainboard}};
    net::post(m_ws->ioc, [w = m_ws.get(), s = req.dump()]() mutable { w->send(std::move(s)); });
    return rid;
}

void FilunaElegooSDCPAgent::entregar(const std::string& rid, int cmd, const json& dados)
{
    std::lock_guard<std::mutex> w(m_espera_mutex);
    auto it = rid.empty() ? m_espera.end() : m_espera.find(rid);
    if (it == m_espera.end() && rid.empty())
        // resposta sem RequestID: entrega ao pedido mais antigo do mesmo Cmd (como o SDK da Elegoo faz). Com um
        // RequestID que ninguém espera (pedido que já passou do prazo) não entrega a ninguém.
        it = std::find_if(m_espera.begin(), m_espera.end(), [&](const auto& e) { return e.second.cmd == cmd && !e.second.chegou; });
    if (it == m_espera.end())
        return;
    it->second.chegou = true;
    it->second.dados  = dados;
    m_espera_cv.notify_all();
}

FilunaElegooSDCPAgent::Resultado FilunaElegooSDCPAgent::pedir(int cmd, const json& dados, int prazo_ms)
{
    Resultado         r;
    const std::string rid = hexid(16);
    {
        std::lock_guard<std::mutex> w(m_espera_mutex);
        m_espera[rid].cmd = cmd;
    }
    if (enviar(cmd, dados, rid).empty()) {
        std::lock_guard<std::mutex> w(m_espera_mutex);
        m_espera.erase(rid);
        r.fim    = Fim::sem_conexao;
        r.motivo = "A impressora está desligada ou fora da rede.";
        return r;
    }
    std::unique_lock<std::mutex> w(m_espera_mutex);
    const bool chegou = m_espera_cv.wait_for(w, std::chrono::milliseconds(prazo_ms), [&] { return m_espera[rid].chegou || m_caiu.load(); }) &&
                        m_espera[rid].chegou;
    const json resp = m_espera[rid].dados;
    m_espera.erase(rid);
    if (!chegou) {
        r.fim    = m_caiu ? Fim::sem_conexao : Fim::sem_resposta;
        r.motivo = m_caiu ? "A conexão com a impressora caiu. O Filuna está religando." :
                            "A impressora não respondeu em " + std::to_string(prazo_ms / 1000) + " s. Confira na tela dela.";
        return r;
    }
    r.dados = resp.is_object() ? resp : json::object();
    r.ack   = r.dados.contains("Ack") && r.dados["Ack"].is_number_integer() ? r.dados["Ack"].get<int>() : -1;
    r.fim   = r.ack == 0 ? Fim::feito : Fim::recusou;
    r.motivo = motivo_ack(cmd, r.ack);
    return r;
}

namespace {
std::mutex&                            resultados_mutex() { static std::mutex m; return m; }
std::map<std::string, nlohmann::json>& resultados() { static std::map<std::string, nlohmann::json> m; return m; }
} // namespace

void FilunaElegooSDCPAgent::guardar_resultado(const std::string& pedido, const Resultado& r)
{
    const json  u = json{{"pedido", pedido}, {"ok", r.fim == Fim::feito}, {"motivo", r.motivo}, {"em", (long long) std::time(nullptr)}};
    std::string dev;
    {
        std::lock_guard<std::recursive_mutex> l(m_mutex);
        m_ultimo = u;
        dev      = m_mainboard;
    }
    if (!dev.empty()) {
        std::lock_guard<std::mutex> g(resultados_mutex());
        resultados()[dev] = u;
    }
}

json FilunaElegooSDCPAgent::resultado_de(const std::string& dev_id)
{
    std::lock_guard<std::mutex> g(resultados_mutex());
    auto it = resultados().find(dev_id);
    return it == resultados().end() ? json::object() : it->second;
}

json FilunaElegooSDCPAgent::ultimo_resultado()
{
    std::lock_guard<std::recursive_mutex> l(m_mutex);
    return m_ultimo;
}

bool FilunaElegooSDCPAgent::imprimindo()
{
    json st;
    {
        std::lock_guard<std::recursive_mutex> l(m_mutex);
        st = m_status;
    }
    const std::string gs = to_push_status(st)["print"].value("gcode_state", std::string());
    return gs == "RUNNING" || gs == "PAUSE";
}

FilunaElegooSDCPAgent::Resultado FilunaElegooSDCPAgent::resultado_da_tela(const std::string& pedido, const json& f)
{
    Resultado      r;
    const Traducao t = traduzir_controle(f);
    if (t.cmd < 0 || !t.provado) {
        r.fim    = Fim::nao_existe;
        r.motivo = "Este controle não existe nesta impressora.";
    } else if (t.so_imprimindo && !imprimindo()) {
        r.fim    = Fim::recusou;
        r.motivo = "Esta impressora só aceita este ajuste durante uma impressão.";
    } else {
        r = pedir(t.cmd, t.dados, PRAZO_CONTROLE_MS);
        if (r.fim == Fim::feito && t.cmd == 403)
            send_cmd(0, json::object()); // estado novo na tela logo depois do ajuste
    }
    guardar_resultado(pedido, r);
    BOOST_LOG_TRIVIAL(info) << "FilunaElegooSDCPAgent: " << pedido << " -> Cmd " << t.cmd << ", resultado " << int(r.fim) << " ack " << r.ack;
    return r;
}

int FilunaElegooSDCPAgent::send_message(std::string d, std::string j, int q, int f) { return send_message_to_printer(std::move(d), std::move(j), q, f); }

int FilunaElegooSDCPAgent::connect_printer(const PrinterConnectionParams& p)
{
    std::lock_guard<std::mutex> g(m_conectando);
    {
        std::lock_guard<std::recursive_mutex> l(m_mutex);
        m_params = p;
    }
    const int r = conectar(p, false);
    m_quer      = r == BAMBU_NETWORK_SUCCESS; // só religa sozinho uma conexão que já deu certo uma vez
    if (m_quer && !m_vigia.joinable())
        m_vigia = std::thread([this] { vigia(); });
    return r;
}

int FilunaElegooSDCPAgent::conectar(const PrinterConnectionParams& p, bool silencioso)
{
    fechar();
    {
        std::lock_guard<std::recursive_mutex> l(m_mutex);
        m_ip = p.host, m_mainboard = p.dev_id, m_status = json::object();
        if (m_mainboard.empty())
            for (const auto& [id, js] : m_seen)
                if (json::parse(js, nullptr, false).value("dev_ip", "") == p.host)
                    m_mainboard = id;
        if (!p.port.empty())
            m_ports.ws = m_ports.http = static_cast<unsigned short>(std::stoi(p.port));
    }
    if (m_mainboard.empty()) {
        if (!silencioso)
            dispatch_connect(ConnectStatusFailed, "MainboardID não descoberto: faça a busca na rede primeiro.");
        return BAMBU_NETWORK_ERR_CONNECT_FAILED;
    }
    auto w = std::make_unique<Ws>();
    try {
        net::ip::tcp::resolver res(w->ioc);
        beast::get_lowest_layer(w->ws).expires_after(std::chrono::seconds(10));
        beast::get_lowest_layer(w->ws).connect(res.resolve(m_ip, std::to_string(m_ports.ws)));
        beast::get_lowest_layer(w->ws).expires_never();
        w->ws.set_option(websocket::stream_base::timeout::suggested(beast::role_type::client));
        w->ws.handshake(m_ip + ":" + std::to_string(m_ports.ws), "/websocket");
    } catch (const std::exception& e) {
        if (!silencioso)
            dispatch_connect(ConnectStatusFailed, std::string("WebSocket SDCP: ") + e.what());
        return BAMBU_NETWORK_ERR_CONNECT_FAILED;
    }
    w->on_text = [this](const std::string& t) {
        json j = json::parse(t, nullptr, false);
        if (!j.is_object())
            return;
        const std::string topic = j.value("Topic", std::string());
        if (topic.rfind("sdcp/status/", 0) == 0 && j.contains("Status")) {
            json snap;
            {
                std::lock_guard<std::recursive_mutex> l(m_mutex);
                m_status.merge_patch(j["Status"]);
                snap = m_status;
            }
            const json ps = to_push_status(snap);
            std::string dev;
            {
                std::lock_guard<std::recursive_mutex> l(m_mutex);
                dev = m_mainboard;
            }
            Filuna::set_erro(dev, ps["print"].value("filuna_erro", std::string()));
            Filuna::set_bruto(dev, snap.dump()); // Raio X: relatório SDCP inteiro (não tem IP nem série)
            const json aj = ajustes_do_status(snap);
            if (!aj.empty())
                Filuna::set_ajustes(dev, aj.dump()); // ventiladores e velocidade lidos da impressora
            dispatch(ps.dump());
            return;
        }
        if (topic.rfind("sdcp/response/", 0) == 0 && j.contains("Data") && j["Data"].is_object()) {
            const json&       D   = j["Data"];
            const int         c   = D.contains("Cmd") && D["Cmd"].is_number_integer() ? D["Cmd"].get<int>() : -1;
            const json        dd  = D.contains("Data") && D["Data"].is_object() ? D["Data"] : json::object();
            const std::string rid = D.contains("RequestID") && D["RequestID"].is_string() ? D["RequestID"].get<std::string>() : std::string();
            const bool        ok  = dd.contains("Ack") && dd["Ack"].is_number_integer() && dd["Ack"].get<int>() == 0;
            std::string       dev, ip;
            {
                std::lock_guard<std::recursive_mutex> l(m_mutex);
                dev = m_mainboard, ip = m_ip;
            }
            if (c == 386) {
                // câmera: VideoUrl só se for http:// no mesmo IP; o endereço não vai para registro nem diagnóstico
                const std::string url = ok ? camera_do_video(dd.value("VideoUrl", std::string()), ip) : std::string();
                if (!url.empty())
                    Filuna::set_camera_url(dev, url);
                BOOST_LOG_TRIVIAL(info) << "FilunaElegooSDCPAgent: câmera " << (url.empty() ? "sem endereço válido" : "pronta")
                                        << (ok ? "" : " - " + motivo_ack(386, dd.value("Ack", -1)));
            } else if (c == 258 && ok)
                Filuna::set_arquivos(dev, arquivos_do_258(dd).dump());
            else if (c == 320) {
                json d = json::parse(Filuna::diag(dev), nullptr, false);
                if (!d.is_object())
                    d = json::object();
                d["historico"] = dd; // Raio X: histórico de tarefas com o motivo da falha
                d["em"]        = (long long) std::time(nullptr);
                Filuna::set_diag(dev, d.dump());
            }
            entregar(rid, c, dd);
            return;
        }
        if (topic.rfind("sdcp/attributes/", 0) == 0 && j.contains("Attributes")) {
            // Raio X: atributos da impressora (firmware, placa, recursos), sem IP, MainboardID, MAC e série
            std::string dev;
            {
                std::lock_guard<std::recursive_mutex> l(m_mutex);
                dev = m_mainboard;
            }
            json d = json::parse(Filuna::diag(dev), nullptr, false);
            if (!d.is_object())
                d = json::object();
            d["atributos"] = limpar_atributos(j["Attributes"]);
            d["em"]        = (long long) std::time(nullptr);
            Filuna::set_diag(dev, d.dump());
        }
    };
    w->on_closed = [this](const std::string& why) {
        m_caiu = true; // o vigia religa em até 10 s
        {
            std::lock_guard<std::mutex> g(m_espera_mutex);
            m_espera_cv.notify_all(); // quem espera resposta fica sabendo na hora
        }
        dispatch_connect(ConnectStatusLost, why);
    };
    {
        std::lock_guard<std::recursive_mutex> l(m_mutex);
        m_ws = std::move(w);
        if (m_selected.empty())
            m_selected = m_mainboard;
    }
    m_running = true;
    m_caiu    = false;
    m_ws->read();
    m_reader = std::thread([w = m_ws.get()] {
        try {
            w->ioc.run();
        } catch (const std::exception& e) {
            BOOST_LOG_TRIVIAL(warning) << "FilunaElegooSDCPAgent: " << e.what();
        }
    });
    send_cmd(1, json::object()); // atributos
    send_cmd(0, json::object()); // estado
    // câmera (Cmd 386 do SDCP oficial, {"Enable":1}): a resposta traz o VideoUrl (MJPEG na porta 3031, /video).
    // Uma vez por conexão: o servidor de vídeo da CC1 tem poucas vagas e perde vaga com abre-e-fecha.
    send_cmd(386, json{{"Enable", 1}});
    dispatch_connect(ConnectStatusOk, "");
    if (m_on_connected)
        m_on_connected("sdcp/status/" + m_mainboard);
    return BAMBU_NETWORK_SUCCESS;
}

int FilunaElegooSDCPAgent::disconnect_printer()
{
    m_quer = false; // desligado pelo usuário/programa: não religa
    std::lock_guard<std::mutex> g(m_conectando);
    return fechar();
}

int FilunaElegooSDCPAgent::fechar()
{
    std::unique_ptr<Ws> w;
    {
        std::lock_guard<std::recursive_mutex> l(m_mutex);
        w = std::move(m_ws);
    }
    m_running = false;
    if (w) {
        net::post(w->ioc, [p = w.get()] {
            p->closing = true;
            beast::error_code ec;
            beast::get_lowest_layer(p->ws).socket().close(ec);
            p->ioc.stop();
        });
        if (m_reader.joinable())
            m_reader.join();
    }
    return BAMBU_NETWORK_SUCCESS;
}

int FilunaElegooSDCPAgent::send_message_to_printer(std::string, std::string json_str, int, int)
{
    json cmd = json::parse(json_str, nullptr, false);
    if (!cmd.is_object())
        return BAMBU_NETWORK_ERR_INVALID_HANDLE;
    if (cmd.contains("pushing"))
        return send_cmd(0, json::object()) ? BAMBU_NETWORK_SUCCESS : BAMBU_NETWORK_ERR_CONNECT_FAILED;
    if (cmd.contains("filuna") && cmd["filuna"].is_object() && cmd["filuna"].value("command", std::string()) == "diagnostico") {
        // Raio X: atributos (1) e histórico de tarefas (320); as respostas chegam pelo on_text
        const bool ok = send_cmd(1, json::object());
        send_cmd(320, json::object());
        return ok ? BAMBU_NETWORK_SUCCESS : BAMBU_NETWORK_ERR_CONNECT_FAILED;
    }
    if (cmd.contains("filuna") && cmd["filuna"].is_object()) {
        // Pedido da tela do Filuna: resposta real (feito / recusou com o motivo / não respondeu / não existe).
        const json& f = cmd["filuna"];
        return codigo_de_retorno(resultado_da_tela(f.value("command", std::string()), f));
    }
    const std::string c = cmd.contains("print") && cmd["print"].is_object() ? cmd["print"].value("command", std::string()) : std::string();
    const char*       t = c == "pause" ? "pausar" : c == "stop" ? "parar" : c == "resume" ? "continuar" : nullptr;
    if (t == nullptr)
        // comando automático do programa que esta marca não tem: ignora em silêncio. Devolver "não suportado" abria a
        // cada vez a janela "controle não suportado", que travava o programa. Os botões da tela não passam mais por
        // aqui: vêm como {"filuna": ...} e recebem a resposta de verdade.
        return BAMBU_NETWORK_SUCCESS;
    // pausar / parar / continuar (botões da tela e do programa): espera a confirmação da impressora
    return codigo_de_retorno(resultado_da_tela(t, json{{"command", t}}));
}

bool FilunaElegooSDCPAgent::upload(const std::string& local, const std::string& remote, OnUpdateStatusFn u, std::string& error)
{
    auto in_arquivo = Slic3r::Filuna::abrir_leitura(local); // aceita acento no nome e na pasta
    std::istream& in = *in_arquivo;
    if (!in) {
        error = "não foi possível abrir " + local;
        return false;
    }
    std::string data((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    const std::string md5 = md5_hex(data), uuid = hexid(16);
    std::string       ip;
    {
        std::lock_guard<std::recursive_mutex> l(m_mutex);
        ip = m_ip;
    }
    const std::size_t chunk = 1024 * 1024;
    int               last  = -1;
    try {
        net::io_context        ioc;
        net::ip::tcp::resolver res(ioc);
        const auto             ends = res.resolve(ip, std::to_string(m_ports.http));
        for (std::size_t off = 0; off < data.size() || (data.empty() && off == 0); off += chunk) {
            const std::string part = data.substr(off, chunk);
            const std::string b    = "----FilunaSDCP" + uuid;
            auto field = [&](const std::string& k, const std::string& v) {
                return "--" + b + "\r\nContent-Disposition: form-data; name=\"" + k + "\"\r\n\r\n" + v + "\r\n";
            };
            std::string body = field("S-File-MD5", md5) + field("Check", "1") + field("Offset", std::to_string(off)) + field("Uuid", uuid) +
                               field("TotalSize", std::to_string(data.size())) + "--" + b +
                               "\r\nContent-Disposition: form-data; name=\"File\"; filename=\"" + remote +
                               "\"\r\nContent-Type: application/octet-stream\r\n\r\n" + part + "\r\n--" + b + "--\r\n";
            beast::tcp_stream s(ioc);
            s.expires_after(std::chrono::seconds(120));
            s.connect(ends);
            http::request<http::string_body> req{http::verb::post, "/uploadFile/upload", 11};
            req.set(http::field::host, ip);
            req.set(http::field::content_type, "multipart/form-data; boundary=" + b);
            req.body() = std::move(body);
            req.prepare_payload();
            http::write(s, req);
            beast::flat_buffer                fb;
            http::response<http::string_body> r;
            http::read(s, fb, r);
            json j = json::parse(r.body(), nullptr, false);
            if (r.result_int() != 200 || !j.is_object() || !j.value("success", false)) {
                error = "a impressora recusou o pedaço do arquivo: " + r.body();
                return false;
            }
            const int pct = data.empty() ? 100 : int(std::min(data.size(), off + chunk) * 100 / data.size());
            if (u && pct != last)
                u(PrintingStageUpload, last = pct, "");
            if (data.empty())
                break;
        }
    } catch (const std::exception& e) {
        error = std::string("falha no envio: ") + e.what();
        return false;
    }
    return true;
}

int FilunaElegooSDCPAgent::start_local_print(PrintParams p, OnUpdateStatusFn u, WasCancelledFn)
{
    const std::string remote = p.dst_file.empty() ? boost::filesystem::path(p.filename).filename().string() : p.dst_file;
    std::string       err;
    if (u)
        u(PrintingStageCreate, 0, "");
    if (!upload(p.filename, remote, u, err)) {
        if (u)
            u(PrintingStageERROR, BAMBU_NETWORK_ERR_FTP_UPLOAD_FAILED, err);
        return BAMBU_NETWORK_ERR_FTP_UPLOAD_FAILED;
    }
    // iniciar (128): espera a confirmação; a recusa vem com o motivo (ocupada, arquivo não achado, modelo errado...)
    const Resultado r = pedir(128, json{{"Filename", "/local/" + remote}, {"StartLayer", 0}, {"Calibration_switch", p.task_bed_leveling ? 1 : 0},
                                        {"PrintPlatformType", 0}, {"Tlp_Switch", p.task_record_timelapse ? 1 : 0}},
                              PRAZO_INICIO_MS);
    guardar_resultado("imprimir", r);
    const int rc = codigo_de_retorno(r);
    if (u)
        u(rc == 0 ? PrintingStageFinished : PrintingStageERROR, rc, r.motivo);
    return rc;
}
int FilunaElegooSDCPAgent::start_print(PrintParams p, OnUpdateStatusFn u, WasCancelledFn c, OnWaitFn) { return start_local_print(std::move(p), std::move(u), std::move(c)); }
int FilunaElegooSDCPAgent::start_local_print_with_record(PrintParams p, OnUpdateStatusFn u, WasCancelledFn c, OnWaitFn) { return start_local_print(std::move(p), std::move(u), std::move(c)); }
int FilunaElegooSDCPAgent::start_send_gcode_to_sdcard(PrintParams p, OnUpdateStatusFn u, WasCancelledFn, OnWaitFn)
{
    std::string err;
    const bool  ok = upload(p.filename, p.dst_file.empty() ? boost::filesystem::path(p.filename).filename().string() : p.dst_file, u, err);
    if (u)
        u(ok ? PrintingStageFinished : PrintingStageERROR, ok ? 0 : BAMBU_NETWORK_ERR_FTP_UPLOAD_FAILED, err);
    return ok ? BAMBU_NETWORK_SUCCESS : BAMBU_NETWORK_ERR_FTP_UPLOAD_FAILED;
}
int FilunaElegooSDCPAgent::start_sdcard_print(PrintParams p, OnUpdateStatusFn u, WasCancelledFn)
{
    const Resultado r = pedir(128, json{{"Filename", "/local/" + (p.dst_file.empty() ? p.ftp_file : p.dst_file)}, {"StartLayer", 0}}, PRAZO_INICIO_MS);
    guardar_resultado("imprimir", r);
    const int rc = codigo_de_retorno(r);
    if (u)
        u(rc == 0 ? PrintingStageFinished : PrintingStageERROR, rc, r.motivo);
    return rc;
}

bool FilunaElegooSDCPAgent::start_discovery(bool start, bool)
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
            udp::socket     s(ioc, udp::endpoint(udp::v4(), 0));
            s.set_option(net::socket_base::broadcast(true));
            s.non_blocking(true);
            auto last = std::chrono::steady_clock::time_point{};
            const std::vector<std::string> redes  = Filuna::redes_locais();
            unsigned                       rodada = 0;
            char buf[2048];
            while (m_discovering) {
                if (std::chrono::steady_clock::now() - last > std::chrono::seconds(2)) {
                    boost::system::error_code ec;
                    for (auto a : {net::ip::address_v4::broadcast(), net::ip::address_v4::loopback()})
                        s.send_to(net::buffer(std::string("M99999")), udp::endpoint(a, m_ports.discovery), 0, ec);
                    // também direto para cada endereço da rede (o firewall do Windows deixa a resposta entrar), a cada
                    // 3 rodadas, para não encher a rede
                    if (rodada++ % 3 == 0)
                        Filuna::enviar_para_rede(s, m_ports.discovery, "M99999", redes);
                    last = std::chrono::steady_clock::now();
                }
                udp::endpoint             from;
                boost::system::error_code ec;
                const std::size_t         n = s.receive_from(net::buffer(buf), from, 0, ec);
                if (ec == net::error::would_block) {
                    std::this_thread::sleep_for(std::chrono::milliseconds(100));
                    continue;
                }
                const std::string js = ec ? std::string() : discovery_to_json(std::string(buf, n), from.address().to_string());
                if (js.empty())
                    continue;
                OnMsgArrivedFn fn;
                {
                    std::lock_guard<std::recursive_mutex> l(m_mutex);
                    m_seen[json::parse(js).value("dev_id", "")] = js;
                    fn                                         = m_on_ssdp;
                }
                if (fn)
                    fn(js);
            }
        } catch (const std::exception& e) {
            BOOST_LOG_TRIVIAL(warning) << "FilunaElegooSDCPAgent: descoberta parou: " << e.what();
        }
    });
    return true;
}

int FilunaElegooSDCPAgent::bind_detect(std::string dev_ip, std::string, detectResult& d)
{
    std::lock_guard<std::recursive_mutex> l(m_mutex);
    for (const auto& [id, js] : m_seen) {
        json j = json::parse(js, nullptr, false);
        if (j.value("dev_ip", "") == dev_ip) {
            d.dev_id = id, d.dev_name = j.value("dev_name", id), d.model_id = j.value("dev_type", "");
            d.connect_type = "lan", d.bind_state = "free", d.result_msg = "ok";
            return BAMBU_NETWORK_SUCCESS;
        }
    }
    d.result_msg = "impressora não respondeu à descoberta";
    return BAMBU_NETWORK_ERR_CONNECT_FAILED;
}

std::string FilunaElegooSDCPAgent::get_user_selected_machine() { std::lock_guard<std::recursive_mutex> l(m_mutex); return m_selected; }
int FilunaElegooSDCPAgent::set_user_selected_machine(std::string d) { std::lock_guard<std::recursive_mutex> l(m_mutex); m_selected = std::move(d); return 0; }
int FilunaElegooSDCPAgent::set_on_ssdp_msg_fn(OnMsgArrivedFn fn) { std::lock_guard<std::recursive_mutex> l(m_mutex); m_on_ssdp = std::move(fn); return 0; }
int FilunaElegooSDCPAgent::set_on_printer_connected_fn(OnPrinterConnectedFn fn) { std::lock_guard<std::recursive_mutex> l(m_mutex); m_on_connected = std::move(fn); return 0; }
int FilunaElegooSDCPAgent::set_on_message_fn(OnMessageFn fn) { std::lock_guard<std::recursive_mutex> l(m_mutex); m_on_message = std::move(fn); return 0; }
int FilunaElegooSDCPAgent::set_on_local_connect_fn(OnLocalConnectedFn fn) { std::lock_guard<std::recursive_mutex> l(m_mutex); m_on_local_connect = std::move(fn); return 0; }
int FilunaElegooSDCPAgent::set_on_local_message_fn(OnMessageFn fn) { std::lock_guard<std::recursive_mutex> l(m_mutex); m_on_local_message = std::move(fn); return 0; }
int FilunaElegooSDCPAgent::set_queue_on_main_fn(QueueOnMainFn fn) { std::lock_guard<std::recursive_mutex> l(m_mutex); m_queue_on_main = std::move(fn); return 0; }

} // namespace Slic3r
