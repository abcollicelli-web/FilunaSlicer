#include "FilunaElegooCC2Agent.hpp"
#include "FilunaArquivo.hpp"
#include "FilunaRede.hpp"

#include <algorithm>
#include <boost/algorithm/string.hpp>
#include <atomic>
#include <chrono>
#include <deque>
#include <fstream>
#include <map>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

#include <boost/asio/connect.hpp>
#include <boost/asio/io_context.hpp>
#include <boost/asio/ip/tcp.hpp>
#include <boost/asio/ip/udp.hpp>
#include <boost/beast/core.hpp>
#include <boost/beast/http.hpp>
#include <boost/filesystem/path.hpp>
#include <boost/log/trivial.hpp>
#include <openssl/evp.h>

#include "FilunaMqttClient.hpp"
#include "FilunaCameraUrls.hpp"

namespace Slic3r {

namespace net   = boost::asio;
namespace beast = boost::beast;
namespace http  = boost::beast::http;
using json      = nlohmann::json;

namespace {

std::string md5_file(const std::string& path)
{
    auto in_arquivo = Slic3r::Filuna::abrir_leitura(path); // aceita acento no nome e na pasta
    std::istream& in = *in_arquivo;
    EVP_MD_CTX*   ctx = EVP_MD_CTX_new();
    EVP_DigestInit_ex(ctx, EVP_md5(), nullptr);
    std::vector<char> buf(1 << 16);
    while (in) {
        in.read(buf.data(), std::streamsize(buf.size()));
        if (in.gcount() > 0)
            EVP_DigestUpdate(ctx, buf.data(), std::size_t(in.gcount()));
    }
    unsigned char md[EVP_MAX_MD_SIZE];
    unsigned int  n = 0;
    EVP_DigestFinal_ex(ctx, md, &n);
    EVP_MD_CTX_free(ctx);
    static const char* hex = "0123456789abcdef";
    std::string        out;
    for (unsigned i = 0; i < n; ++i) {
        out.push_back(hex[md[i] >> 4]);
        out.push_back(hex[md[i] & 15]);
    }
    return out;
}

std::string hex_rgba(std::string c)
{
    if (!c.empty() && c[0] == '#')
        c.erase(0, 1);
    std::transform(c.begin(), c.end(), c.begin(), ::toupper);
    if (c.size() == 6)
        c += "FF";
    return c.size() == 8 ? c : std::string("FFFFFFFF");
}

// Resultados dos controles por impressora (dev_id). Guardados aqui até existir a guarda única
// Utils/FilunaResultados.hpp (pedido em FILUNA/MARCAS/elegoo-cc2.md).
struct ResultadoControle
{
    int         pedido = 0;
    std::string controle, estado, motivo;
    int         codigo   = 0;
    int         prazo_ms = 0;
    double      prazo_s  = 0; // relógio steady, em segundos
};
std::mutex& resultados_mutex()
{
    static std::mutex m;
    return m;
}
std::map<std::string, std::deque<ResultadoControle>>& resultados_map()
{
    static std::map<std::string, std::deque<ResultadoControle>> m;
    return m;
}
constexpr std::size_t RESULTADOS_GUARDADOS = 8;

// 2.5.122: série por IP (com a hora em que foi achada), compartilhada entre os agentes da CC2 deste programa
std::mutex& cc2_mx()
{
    static std::mutex m;
    return m;
}
std::map<std::string, std::pair<std::string, double>>& cc2_series()
{
    static std::map<std::string, std::pair<std::string, double>> m;
    return m;
}

} // namespace

void FilunaElegooCC2Agent::lembrar_serie(const std::string& ip, const std::string& serie, double agora)
{
    if (ip.empty() || serie.empty() || boost::starts_with(serie, "ip-"))
        return;
    std::lock_guard<std::mutex> l(cc2_mx());
    cc2_series()[ip] = {serie, agora >= 0 ? agora : agora_s()};
}

std::string FilunaElegooCC2Agent::serie_lembrada(const std::string& ip, double agora)
{
    std::lock_guard<std::mutex> l(cc2_mx());
    auto it = cc2_series().find(ip);
    if (it == cc2_series().end())
        return {};
    if ((agora >= 0 ? agora : agora_s()) - it->second.second > SERIE_VALE_S) { // velha: procura de novo (achado 5)
        cc2_series().erase(it);
        return {};
    }
    return it->second.first;
}

void FilunaElegooCC2Agent::esquecer_serie(const std::string& ip)
{
    std::lock_guard<std::mutex> l(cc2_mx());
    cc2_series().erase(ip);
}

int FilunaElegooCC2Agent::prazo_ms(const std::string& c)
{
    // Prazos do aplicativo da Elegoo para a CC2 (pacote Elegoo Link, só lido): zerar 50 s, mover 25 s, carregar e
    // descarregar pelo Canvas 5 min, continuar 60 s. Nos demais, 15 s (plano, seção 4.2).
    if (c == "home")
        return 50000;
    if (c == "mover")
        return 25000;
    if (c == "carregar" || c == "descarregar")
        return 300000;
    if (c == "continuar")
        return 60000;
    return 15000;
}

std::string FilunaElegooCC2Agent::motivo_da_recusa(int ec)
{
    // Códigos de resposta a pedido da CC2 (lista do SDK aberto Elegoo-Link, convertRequestErrorToElegooError, e do
    // pacote Elegoo Link). Texto nosso, em português simples, sem o número.
    switch (ec) {
    case 0: return std::string();
    case 109: return "Sem filamento. Coloque filamento e tente de novo.";
    case 1000: return "A impressora não aceitou o código de acesso. Confira o código na tela dela e conecte de novo.";
    case 1001: return "Esta impressora não conhece este comando. A versão dela pode não ter este controle.";
    case 1003: return "A impressora não aceitou o valor enviado. Confira o número e tente de novo.";
    case 1009: return "A impressora está ocupada agora. Espere ela terminar o que está fazendo e tente de novo.";
    case 1010: return "A impressora não está imprimindo, então este comando não vale agora.";
    case 1012: return "A impressora não achou esse trabalho.";
    case 1014: return "O arquivo de impressão não é válido. Fatie de novo e envie.";
    case 1017: return "A impressora não achou o pen drive.";
    case 1018: return "O pen drive foi retirado.";
    case 1021: return "A impressora não achou o arquivo para imprimir. Envie de novo.";
    case 1026: return "Falta o nivelamento da mesa. Faça o nivelamento na impressora e tente de novo.";
    case 1036: return "Uma parte da impressora precisa ser atualizada antes. Atualize pela tela dela.";
    default: return "A impressora recusou o comando. Olhe a tela dela para ver o motivo.";
    }
}

json FilunaElegooCC2Agent::ler_resposta(const json& result)
{
    if (!result.is_object() || !result.contains("error_code") || !result["error_code"].is_number_integer())
        return json{{"estado", "incerto"}, {"motivo", "A impressora respondeu, mas não disse se fez. Confira na tela dela."}, {"codigo", 0}};
    const int ec = result["error_code"].get<int>();
    if (ec == 0)
        return json{{"estado", "feito"}, {"motivo", "Feito."}, {"codigo", 0}};
    return json{{"estado", "recusou"}, {"motivo", "A impressora recusou: " + motivo_da_recusa(ec)}, {"codigo", ec}};
}

double FilunaElegooCC2Agent::agora_s()
{
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

void FilunaElegooCC2Agent::registrar_pedido(const std::string& dev, int pedido, const std::string& controle, int prazo, double agora)
{
    ResultadoControle r;
    r.pedido   = pedido;
    r.controle = controle;
    r.estado   = "esperando";
    r.motivo   = "Pedido enviado. Esperando a impressora…";
    r.prazo_ms = prazo;
    r.prazo_s  = agora + prazo / 1000.0;
    std::lock_guard<std::mutex> g(resultados_mutex());
    auto& lista = resultados_map()[dev];
    lista.push_front(r);
    while (lista.size() > RESULTADOS_GUARDADOS)
        lista.pop_back();
}

bool FilunaElegooCC2Agent::registrar_resposta(const std::string& dev, int pedido, const json& result)
{
    const json lido = ler_resposta(result);
    std::lock_guard<std::mutex> g(resultados_mutex());
    auto it = resultados_map().find(dev);
    if (it == resultados_map().end())
        return false;
    for (auto& r : it->second)
        if (r.pedido == pedido && r.estado == "esperando") {
            // resposta depois do prazo ainda vale: a impressora disse o que fez
            r.estado = lido.value("estado", std::string());
            r.motivo = lido.value("motivo", std::string());
            r.codigo = lido.value("codigo", 0);
            BOOST_LOG_TRIVIAL(info) << "FilunaElegooCC2Agent: controle " << r.controle << " (pedido " << pedido << "): " << r.estado
                                    << (r.codigo ? " código " + std::to_string(r.codigo) : std::string());
            return true;
        } else if (r.pedido == pedido && r.estado == "sem_resposta") {
            r.estado = lido.value("estado", std::string());
            r.motivo = lido.value("motivo", std::string()) + " (a resposta chegou depois do prazo)";
            r.codigo = lido.value("codigo", 0);
            return true;
        }
    return false;
}

void FilunaElegooCC2Agent::registrar_sem_conexao(const std::string& dev, int pedido)
{
    std::lock_guard<std::mutex> g(resultados_mutex());
    auto it = resultados_map().find(dev);
    if (it == resultados_map().end())
        return;
    for (auto& r : it->second)
        if (r.pedido == pedido) {
            r.estado = "sem_conexao";
            r.motivo = "Sem conexão com a impressora. Confira se ela está ligada e na mesma rede.";
        }
}

json FilunaElegooCC2Agent::resultados(const std::string& dev, double agora)
{
    json saida = json::array();
    std::lock_guard<std::mutex> g(resultados_mutex());
    auto it = resultados_map().find(dev);
    if (it == resultados_map().end())
        return saida;
    for (auto& r : it->second) {
        if (r.estado == "esperando" && agora > r.prazo_s) {
            r.estado = "sem_resposta";
            r.motivo = "A impressora não respondeu em " + std::to_string((r.prazo_ms + 999) / 1000) + " s. Confira na tela dela.";
            BOOST_LOG_TRIVIAL(warning) << "FilunaElegooCC2Agent: controle " << r.controle << " (pedido " << r.pedido << ") sem resposta no prazo";
        }
        saida.push_back({{"pedido", r.pedido}, {"controle", r.controle}, {"estado", r.estado}, {"motivo", r.motivo}, {"codigo", r.codigo}});
    }
    return saida;
}

json FilunaElegooCC2Agent::resultados(const std::string& dev) { return resultados(dev, agora_s()); }

AgentInfo FilunaElegooCC2Agent::get_agent_info_static()
{
    return AgentInfo{FILUNA_ELEGOO_CC2_AGENT_ID, "Elegoo Centauri Carbon 2 (LAN aberto)", "1.0.0",
                     "Protocolo LAN do SDK aberto Elegoo-Link: UDP 52700, MQTT 1883, HTTP /upload"};
}

FilunaElegooCC2Agent::FilunaElegooCC2Agent(std::string)
{
    m_client_id = "filuna" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count() % 100000);
}

FilunaElegooCC2Agent::~FilunaElegooCC2Agent()
{
    start_discovery(false, false);
    disconnect_printer();
}

json FilunaElegooCC2Agent::to_push_status(const json& s)
{
    json p;
    p["command"]     = "push_status";
    p["sequence_id"] = "0";
    const auto ms    = s.value("machine_status", json::object());
    const int  st    = ms.value("status", -1);
    const int  sub   = ms.value("sub_status", 0);
    // Códigos reais da CC2 (adaptador aberto elegoo-link, elegoo_fdm_cc2_message_adapter): 0 iniciando, 1 livre, 2 imprimindo,
    // 3/4/13 operando filamento, 5 nivelando, 6 PID, 7 ressonância, 8 autoteste, 9 atualizando, 10 home, 11 recebendo
    // arquivo, 12 vídeo, 14 parada de emergência, 15 retomando após queda de energia. Sub do 2: 2501/2502/2505 pausa,
    // 2077 concluída, 2503/2504 parando/parada. Os ocupados (3 a 13, 15) e a leitura sem machine_status são "INCERTO":
    // no meio da impressão continuam imprimindo (troca de cor do Canvas, nivelamento) — antes viravam "livre".
    std::string gs   = "INCERTO";
    if (st == 2)
        gs = (sub == 2501 || sub == 2502 || sub == 2505) ? "PAUSE" : sub == 2077 ? "FINISH" : (sub == 2503 || sub == 2504) ? "FAILED" : "RUNNING";
    else if (st == 1)
        gs = "IDLE";
    else if (st == 14)
        gs = "FAILED";
    else if (st == 0)
        gs = "INIT";
    p["gcode_state"]    = gs;
    p["filuna_incerto"] = false; // 2.5.122: sempre presente (o acompanhamento mescla relatórios; um true antigo não fica)
    const auto ps    = s.value("print_status", json::object());
    const auto num = [&ps](const char* k) { return ps.contains(k) && ps[k].is_number() ? ps[k].get<double>() : 0.; };
    double     pct = num("progress");
    // sem "progress" (ou zerado no meio da impressão): tempo já impresso ÷ (impresso + restante), senão as camadas
    if (pct <= 0 && num("print_duration") > 0 && num("remaining_time_sec") > 0)
        pct = 100. * num("print_duration") / (num("print_duration") + num("remaining_time_sec"));
    else if (pct <= 0 && num("total_layer") > 0 && num("current_layer") > 0)
        pct = 100. * num("current_layer") / num("total_layer");
    p["mc_percent"]  = int(std::clamp(pct, 0., 100.));
    p["mc_remaining_time"] = int(num("remaining_time_sec")) / 60;
    p["subtask_name"]      = ps.value("filename", std::string());
    p["gcode_file"]        = ps.value("filename", std::string());
    p["layer_num"]         = ps.value("current_layer", 0);
    p["total_layer_num"]   = ps.value("total_layer", 0);
    const auto ex = s.value("extruder", json::object());
    const auto hb = s.value("heater_bed", json::object());
    p["nozzle_temper"]        = ex.value("temperature", 0.0);
    p["nozzle_target_temper"] = ex.value("target", 0.0);
    p["bed_temper"]           = hb.value("temperature", 0.0);
    p["bed_target_temper"]    = hb.value("target", 0.0);
    // Câmara: a CC2 só informa (não tem aquecedor de câmara); o SDK aberto lê "ztemperature_sensor" como câmara.
    if (s.contains("ztemperature_sensor") && s["ztemperature_sensor"].is_object() && s["ztemperature_sensor"].contains("temperature") &&
        s["ztemperature_sensor"]["temperature"].is_number())
        p["chamber_temper"] = s["ztemperature_sensor"]["temperature"].get<double>();
    // luz real da câmara (led.status)
    if (s.contains("led") && s["led"].is_object() && s["led"].contains("status") && s["led"]["status"].is_number())
        p["lights_report"] = json::array({json{{"node", "chamber_light"}, {"mode", s["led"]["status"].get<int>() ? "on" : "off"}}});
    // Canvas (sistema de cores da CC2) -> unidades "ams" no formato do DeviceManager
    if (s.contains("canvas_info") && s["canvas_info"].is_object()) {
        json units = json::array();
        for (const auto& c : s["canvas_info"].value("canvas_list", json::array())) {
            json trays = json::array();
            for (const auto& t : c.value("tray_list", json::array())) {
                json tr;
                tr["id"]         = std::to_string(t.value("tray_id", 0));
                tr["tray_type"]  = t.value("filament_type", std::string());
                tr["tray_info_idx"] = ""; // sem este campo o DeviceManager descarta o tipo (PLA, PETG, ABS…)
                tr["tray_color"] = hex_rgba(t.value("filament_color", std::string()));
                // marca e linha do filamento ("ELEGOO" + "PLA+"): o perfil de impressão é escolhido por marca e tipo
                tr["tray_sub_brands"] = boost::trim_copy(t.value("brand", std::string()) + " " + t.value("filament_name", std::string()));
                trays.push_back(tr);
            }
            units.push_back({{"id", std::to_string(c.value("canvas_id", 0))}, {"tray", trays}});
        }
        p["ams"] = {{"ams", units}, {"ams_exist_bits", units.empty() ? "0" : "1"},
                    {"tray_now", std::to_string(s["canvas_info"].value("active_tray_id", 255))}};
    }
    return json{{"print", p}};
}

json FilunaElegooCC2Agent::to_cc2_request(const json& cmd, int id)
{
    std::string c;
    if (cmd.contains("print"))
        c = cmd["print"].value("command", std::string());
    else if (cmd.contains("pushing"))
        c = cmd["pushing"].value("command", std::string());
    int method = 0;
    if (c == "pause")
        method = 1021;
    else if (c == "resume")
        method = 1023;
    else if (c == "stop")
        method = 1022;
    else if (c == "pushall")
        method = 1002;
    if (!method)
        return {};
    return json{{"id", id}, {"method", method}, {"params", json::object()}};
}

std::string FilunaElegooCC2Agent::discovery_reply_to_json(const std::string& reply, const std::string& ip)
{
    json r = json::parse(reply, nullptr, false);
    if (!r.is_object() || !r.contains("id") || !r.contains("result") || !r["result"].is_object())
        return {};
    const json& x = r["result"];
    if (x.value("sn", std::string()).empty())
        return {};
    json j;
    j["dev_id"]       = x.value("sn", std::string());
    j["dev_ip"]       = ip;
    j["dev_type"]     = x.value("machine_model", std::string("Centauri Carbon 2"));
    j["dev_name"]     = x.value("host_name", j["dev_type"].get<std::string>());
    j["dev_signal"]   = "0";
    j["connect_type"] = "lan";
    j["bind_state"]   = "free";
    j["sec_link"]     = "secure";
    j["ssdp_version"] = "v1";
    return j.dump();
}

bool FilunaElegooCC2Agent::request(int method, const json& params)
{
    std::lock_guard<std::recursive_mutex> l(m_mutex);
    if (!m_mqtt || !m_mqtt->connected())
        return false;
    json r{{"id", m_next_id++}, {"method", method}, {"params", params}};
    return m_mqtt->publish("elegoo/" + m_topico + "/" + m_client_id + "/api_request", r.dump());
}

bool FilunaElegooCC2Agent::pedir_com_resposta(const std::string& controle, int method, const json& params)
{
    std::lock_guard<std::recursive_mutex> l(m_mutex);
    const int id    = m_next_id++;
    const int prazo = m_prazo_fixo_ms > 0 ? m_prazo_fixo_ms : prazo_ms(controle);
    // registra antes de publicar: a resposta pode chegar pela linha do MQTT antes de publish() voltar
    registrar_pedido(m_sn, id, controle, prazo, agora_s());
    json r{{"id", id}, {"method", method}, {"params", params}};
    if (!m_mqtt || !m_mqtt->connected() || !m_mqtt->publish("elegoo/" + m_topico + "/" + m_client_id + "/api_request", r.dump())) {
        registrar_sem_conexao(m_sn, id);
        return false;
    }
    return true;
}

bool FilunaElegooCC2Agent::request_wait(int method, const json& params, int timeout_ms, json& result)
{
    int id = 0;
    {
        std::lock_guard<std::recursive_mutex> l(m_mutex);
        if (!m_mqtt || !m_mqtt->connected())
            return false;
        id = m_next_id++;
        {
            std::lock_guard<std::mutex> w(m_wait_mutex);
            m_wait[id] = json();
        }
        json r{{"id", id}, {"method", method}, {"params", params}};
        if (!m_mqtt->publish("elegoo/" + m_topico + "/" + m_client_id + "/api_request", r.dump())) {
            std::lock_guard<std::mutex> w(m_wait_mutex);
            m_wait.erase(id);
            return false;
        }
    }
    std::unique_lock<std::mutex> w(m_wait_mutex);
    const bool chegou = m_wait_cv.wait_for(w, std::chrono::milliseconds(timeout_ms), [&] { return !m_wait[id].is_null(); });
    if (chegou)
        result = m_wait[id];
    m_wait.erase(id);
    return chegou;
}

void FilunaElegooCC2Agent::on_mqtt(const std::string& topic, const std::string& payload)
{
    json j = json::parse(payload, nullptr, false);
    if (!j.is_object())
        return;
    // resposta esperada por request_wait (mesmo id do pedido)
    bool resposta_de_controle = false;
    if (j.contains("id") && j.contains("result") && (j["id"].is_number_integer() || j["id"].is_string())) {
        int rid = -1;
        try {
            rid = j["id"].is_string() ? std::stoi(j["id"].get<std::string>()) : j["id"].get<int>();
        } catch (...) {}
        {
            std::lock_guard<std::mutex> w(m_wait_mutex);
            auto it = m_wait.find(rid);
            if (it != m_wait.end()) {
                it->second = j["result"].is_null() ? json::object() : j["result"];
                m_wait_cv.notify_all();
            }
        }
        // resposta a um controle da tela: vira "feito" / "recusou" com o motivo
        std::string dev;
        {
            std::lock_guard<std::recursive_mutex> l(m_mutex);
            dev = m_sn;
        }
        resposta_de_controle = registrar_resposta(dev, rid, j["result"]);
    }
    if (topic.size() >= 18 && topic.compare(topic.size() - 18, 18, "/register_response") == 0)
        return;
    // resposta a pedido (api_response) ou empurrão de estado (api_status, método 6000)
    json result = j.contains("result") ? j["result"] : (j.contains("params") ? j["params"] : json());
    if (!result.is_object())
        return;
    // A resposta de um controle é só {"error_code": N}: não é estado da impressora (antes entrava no estado mesclado).
    // A lista de arquivos (1044) segue abaixo.
    if (resposta_de_controle && !result.contains("file_list"))
        return;
    json snapshot;
    {
        std::lock_guard<std::recursive_mutex> l(m_mutex);
        // Batimento: o aplicativo oficial manda {"type":"PING"} a cada 30 s no tópico de pedidos. Sem ele a
        // impressora deixa de atender este cliente depois de um tempo — a câmera respondia logo ao conectar,
        // mas o pedido de impressão, feito minutos depois, ficava sem resposta.
        {
            const auto agora = std::chrono::steady_clock::now();
            if (m_mqtt && agora - m_ultimo_ping > std::chrono::seconds(25)) {
                m_ultimo_ping = agora;
                m_mqtt->publish("elegoo/" + m_topico + "/" + m_client_id + "/api_request", json{{"type", "PING"}}.dump());
            }
        }
        // resposta do método 1042 (GetLivingVideoUrl): {"error_code":0,"url":"http://..."} — câmera ao vivo
        if (result.contains("url") && result["url"].is_string() && result["url"].get<std::string>().rfind("http", 0) == 0) {
            Filuna::set_camera_url(m_sn, result["url"].get<std::string>());
            BOOST_LOG_TRIVIAL(info) << "FilunaElegooCC2Agent: câmera ao vivo em " << result["url"].get<std::string>();
            m_pediu_camera = std::chrono::steady_clock::now(); // a lista de arquivos sai uns segundos depois
        } else if (Filuna::camera_url(m_sn).empty()) {
            // Regra para todo agente: ao conectar só vai pedido já provado na impressora. A lista de arquivos
            // (1044) saiu daqui: na versão em que foi pedida junto, a CC2 deixou de responder à câmera e ao
            // pedido de impressão. Volta quando for provada isoladamente.
            // a câmera ainda não respondeu: pede de novo, no máximo a cada 10 s
            const auto agora = std::chrono::steady_clock::now();
            if (agora - m_pediu_camera > std::chrono::seconds(10)) {
                m_pediu_camera = agora;
                request(1042, json::object());
            }
        }
        // 2.5.122 (FILUNA/MARCAS/elegoo-cc2.md seção 9): sem machine_status a CC2 aparece "ocupada" (não se sabe o que
        // faz). Os empurrões de estado só trazem o que mudou; se a resposta do 1002 do começo se perdeu, a situação não
        // chegava até a impressora mudar de estado (8 min no caso do dono). Pede o estado de novo, no máximo a cada 10 s.
        if (!m_status.contains("machine_status") && !result.contains("machine_status")) {
            const auto agora = std::chrono::steady_clock::now();
            if (agora - m_pediu_estado > std::chrono::seconds(10)) {
                m_pediu_estado = agora;
                request(1002, json::object());
            }
        }
        // resposta do método 1044 (GetFileList): arquivos guardados na impressora
        if (result.contains("file_list") && result["file_list"].is_array()) {
            std::vector<json> fl;
            for (const auto& f : result["file_list"])
                if (f.is_object() && f.contains("filename") && f["filename"].is_string())
                    fl.push_back({{"nome", f["filename"]},
                                  {"impresso_em", f.value("last_print_time", 0LL) > 0 ? f.value("last_print_time", 0LL) : f.value("create_time", 0LL)},
                                  {"vezes", f.value("total_print_times", 0)},
                                  {"tempo_s", f.value("print_time", 0LL)}});
            std::sort(fl.begin(), fl.end(), [](const json& a, const json& b) { return a.value("impresso_em", 0LL) > b.value("impresso_em", 0LL); });
            if (fl.size() > 8)
                fl.resize(8);
            Filuna::set_arquivos(m_sn, json(fl).dump());
            return; // lista não é estado da impressora
        }
        m_status.merge_patch(result);
        snapshot = m_status;
    }
    {
        // Estado real (não o "último comando enviado"): ventiladores vêm de 0 a 255, velocidade em gcode_move.speed_mode
        json       aj   = json::object();
        const json fans = snapshot.value("fans", json::object());
        const std::pair<const char*, const char*> CH[] = {{"fan", "ventilador"}, {"aux_fan", "ventilador_aux"}, {"box_fan", "ventilador_caixa"}};
        for (const auto& c : CH)
            if (fans.contains(c.first) && fans[c.first].is_object() && fans[c.first].contains("speed") && fans[c.first]["speed"].is_number())
                aj[c.second] = int(fans[c.first]["speed"].get<double>() * 100.0 / 255.0 + 0.5);
        const json gm = snapshot.value("gcode_move", json::object());
        if (gm.contains("speed_mode") && gm["speed_mode"].is_number())
            aj["velocidade"] = gm["speed_mode"].get<int>();
        if (!aj.empty())
            Filuna::set_ajustes(m_sn, aj.dump());
        // Erros que a impressora informa (machine_status.exception_status = lista de códigos): vão para a tela,
        // para o aviso e para o site, com o código — a mesma regra de todas as marcas.
        const json ms = snapshot.value("machine_status", json::object());
        if (ms.contains("exception_status") && ms["exception_status"].is_array()) {
            std::string cods;
            std::vector<long long> lista;
            for (const auto& c : ms["exception_status"])
                if (c.is_number()) {
                    lista.push_back(c.get<long long>());
                    cods += (cods.empty() ? "" : ", ") + std::to_string(lista.back());
                }
            // O cliente vê o nome do problema, sem número (pedido do dono, 15/12/2026); o código vai só para o Raio X (bruto).
            const bool no_meio = m_gs_anterior == "RUNNING" || m_gs_anterior == "PAUSE";
            Filuna::set_erro(m_sn, lista.empty() ? std::string() : texto_do_erro(lista, no_meio));
        }
    }
    Filuna::set_bruto(m_sn, snapshot.dump()); // Raio X: relatório da CC2 inteiro
    const double agora = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
    json ps = estado_seguro(to_push_status(snapshot), m_gs_anterior, agora, m_livre_desde);
    m_gs_anterior = ps.contains("print") ? ps["print"].value("gcode_state", std::string()) : std::string();
    {
        // 2.5.122: ocupada sem impressão (FILUNA/MARCAS/elegoo-cc2.md seção 9). O código vai ao registro uma vez por mudança.
        const bool  ocupada = m_gs_anterior == "PREPARE" && ps["print"].value("filuna_incerto", false);
        const json  ms     = snapshot.value("machine_status", json::object());
        const std::string cod = !ocupada ? std::string()
                                : ms.is_object() && ms.contains("status") ? std::to_string(ms.value("status", -1)) + "/" + std::to_string(ms.value("sub_status", 0))
                                                                          : std::string("sem machine_status");
        if (cod != m_ultimo_ocupada) {
            m_ultimo_ocupada = cod;
            if (ocupada)
                BOOST_LOG_TRIVIAL(info) << "FilunaElegooCC2Agent: ocupada sem impressão (situação " << cod << ")";
        }
    }
    dispatch(ps.dump());
}

std::string FilunaElegooCC2Agent::texto_do_erro(const std::vector<long long>& codigos, bool no_meio_da_impressao)
{
    // Textos da Elegoo (wiki da Centauri Carbon 2) em português simples — os mesmos do site (traducao_erros.py).
    static const std::map<long long, const char*> T = {
        {101, "Erro na mesa aquecida: confira a mesa e os cabos com a impressora desligada"},
        {102, "O sensor de temperatura da mesa está desconectado"},
        {103, "O bico não esquentou como esperado"},
        {104, "O sensor de temperatura do bico está desconectado"},
        {109, "O filtro de ar está perto do fim: troque o filtro"},
        {304, "Erro no motor do eixo Z: confira o motor e os cabos com a impressora desligada"},
        {605, "Erro nos dados do sensor de pressão"},
        {701, "Erro na ventoinha da placa principal: confira a ventoinha e os cabos"},
        {702, "Erro na ventoinha do dissipador do cabeçote: confira a ventoinha e os cabos com a impressora desligada"},
        {703, "Erro na ventoinha da peça: confira a ventoinha e os cabos"},
        {704, "O nivelamento da mesa falhou: tente de novo"},
        {705, "Erro na ventoinha auxiliar"},
        {706, "Erro na ventoinha da câmara: confira a ventoinha e os cabos"},
        {707, "A tampa frontal do cabeçote está solta: encaixe a tampa e confira se os ímãs ainda seguram"},
        {801, "Erro de comunicação entre o extrusor e a placa: confira as conexões com a impressora desligada"},
        {802, "Erro de comunicação do sensor de nivelamento"},
        {1101, "A saída de ar não abriu: veja se está bloqueada"},
        {1102, "A saída de ar não fechou: veja se está travada"},
        {1211, "O filamento acabou no CANVAS: coloque filamento na mesma entrada e toque em Continuar"},
        {1220, "Filamento anormal no extrusor: retire manualmente"},
        {1231, "O corte do filamento falhou: confira se o bloco do cortador foi retirado"},
        {1241, "Erro ao carregar o filamento: o tubo de PTFE pode estar solto"},
        {1242, "Falha ao descarregar o filamento no cabeçote: ele pode ter escorregado ou travado no CANVAS"},
        {1243, "Falha ao extrudar no cabeçote: confira se o bico está entupido"},
        {1251, "Falha ao descarregar o filamento no cabeçote: ele pode ter partido ou travado no CANVAS"},
        {1252, "Falha ao descarregar o filamento no cabeçote: o bico pode estar entupido ou o filamento preso no extrusor"},
        {1263, "Falha ao extrudar no cabeçote: o filamento pode estar embolado"},
        {1265, "O cabeçote não detectou o filamento: ele pode estar travado; tente retirar à mão"},
        {1266, "Leitura anormal da placa de detecção de filamento durante a impressão"},
        {1267, "Leitura anormal da placa de detecção de filamento durante a impressão"},
    };
    for (long long c : codigos) {
        // 704 só é "nivelamento" antes de imprimir; no meio da impressão é a pausa por objeto detectado na mesa
        if (c == 704 && no_meio_da_impressao)
            return "Pausa automática: objeto detectado na mesa. Tire o objeto e toque em Continuar";
        if (auto it = T.find(c); it != T.end())
            return it->second;
    }
    return "A impressora parou e avisou um problema. Olhe a tela da impressora para ver o que ela pede";
}

json FilunaElegooCC2Agent::estado_seguro(const json& push, const std::string& anterior, double agora_s, double& livre_desde)
{
    json saida = push;   // to_push_status devolve {"print": {...}}: o estado fica dentro de "print"
    if (!saida.contains("print") || !saida["print"].is_object())
        return saida;
    json& p = saida["print"];
    const std::string gs = p.value("gcode_state", std::string());
    const bool imprimia  = anterior == "RUNNING" || anterior == "PAUSE";
    if (gs == "INCERTO") {
        // no meio da impressão continua imprimindo (a tela avisa "estado incerto"); fora dela, nada de "livre" inventado
        p["gcode_state"]   = imprimia ? anterior : "PREPARE";   // ocupada fora da impressão: preparando, nunca "livre"
        p["filuna_incerto"] = true;
        return saida;
    }
    if (gs == "IDLE" && imprimia) {
        // livre só depois de a impressora confirmar por alguns segundos; até lá mantém imprimindo (sem fechar o trabalho)
        if (livre_desde <= 0)
            livre_desde = agora_s;
        if (agora_s - livre_desde < LIVRE_CONFIRMA_S) {
            p["gcode_state"]    = anterior;
            p["filuna_incerto"] = true;
            return saida;
        }
    }
    if (gs != "IDLE")
        livre_desde = 0;
    return saida;
}

void FilunaElegooCC2Agent::dispatch(const std::string& payload)
{
    OnMessageFn   local, cloud;
    QueueOnMainFn q;
    std::string   dev;
    {
        std::lock_guard<std::recursive_mutex> l(m_mutex);
        local = m_on_local_message;
        cloud = m_on_message;
        q     = m_queue_on_main;
        dev   = m_sn;
    }
    auto call = [local, cloud, dev, payload] {
        if (local)
            local(dev, payload);
        else if (cloud)
            cloud(dev, payload);
    };
    q ? q(call) : call();
}

void FilunaElegooCC2Agent::dispatch_connect(int state, const std::string& msg)
{
    OnLocalConnectedFn fn;
    QueueOnMainFn      q;
    std::string        dev;
    {
        std::lock_guard<std::recursive_mutex> l(m_mutex);
        fn  = m_on_local_connect;
        q   = m_queue_on_main;
        dev = m_sn;
    }
    if (state == ConnectStatusFailed || state == ConnectStatusLost) { // 2.5.122: o IP pode ser de outra impressora agora
        std::string ip;
        {
            std::lock_guard<std::recursive_mutex> l(m_mutex);
            ip = m_ip;
        }
        esquecer_serie(ip);
    }
    if (!fn)
        return;
    auto call = [fn, state, dev, msg] { fn(state, dev, msg); };
    q ? q(call) : call();
}

int FilunaElegooCC2Agent::send_message(std::string dev_id, std::string json_str, int qos, int flag)
{
    return send_message_to_printer(std::move(dev_id), std::move(json_str), qos, flag);
}

int FilunaElegooCC2Agent::connect_printer(const PrinterConnectionParams& p)
{
    disconnect_printer();
    {
        std::lock_guard<std::recursive_mutex> l(m_mutex);
        m_sn   = p.dev_id;
        m_ip   = p.host;
        m_code = p.password.empty() ? std::string("123456") : p.password; // código padrão da CC2 sem PIN
        m_status = json::object();
        if (m_sn.empty())
            for (const auto& [sn, js] : m_seen)
                if (json::parse(js, nullptr, false).value("dev_ip", "") == p.host)
                    m_sn = sn;
        m_topico = m_sn;
        // Cadastrada pelo IP ("ip-<endereço>"): com isso nos tópicos o login passava, mas a impressora não ouvia nada (sem
        // estado, sem temperatura, sem resposta ao imprimir); só o envio do arquivo por HTTP, que não usa a série, ia.
        if (boost::starts_with(m_topico, "ip-")) {
            m_topico.clear();
            for (const auto& [sn, js] : m_seen)
                if (!boost::starts_with(sn, "ip-") && json::parse(js, nullptr, false).value("dev_ip", "") == p.host)
                    m_topico = sn;
        }
    }
    if (m_topico.empty() && !m_sn.empty()) {
        // 2.5.122: série já achada por outro agente da CC2 neste programa (o acompanhamento, a reconexão): sem procurar
        const std::string sn = serie_lembrada(p.host);
        if (!sn.empty()) {
            BOOST_LOG_TRIVIAL(info) << "FilunaElegooCC2Agent: série guardada usada (sem procurar pela rede)";
            std::lock_guard<std::recursive_mutex> l(m_mutex);
            m_topico = sn;
        }
    }
    if (m_topico.empty() && !m_sn.empty()) {
        const std::string sn = serie_pelo_ip(p.host);
        std::lock_guard<std::recursive_mutex> l(m_mutex);
        m_topico = sn;
    }
    if (m_topico.empty() && !m_sn.empty()) {
        dispatch_connect(ConnectStatusFailed, "A impressora não informou o número de série. Confira se ela está ligada, na mesma rede "
                                              "e com o Modo LAN ligado.");
        return BAMBU_NETWORK_ERR_CONNECT_FAILED;
    }
    if (m_sn.empty() || m_ip.empty()) {
        dispatch_connect(ConnectStatusFailed, "Informe IP e número de série da impressora.");
        return BAMBU_NETWORK_ERR_CONNECT_FAILED;
    }
    lembrar_serie(m_ip, m_topico);
    Filuna::MqttClient::Options o;
    o.host      = m_ip;
    o.port      = p.port.empty() ? m_ports.mqtt : static_cast<unsigned short>(std::stoi(p.port));
    o.tls       = false;
    o.client_id = m_client_id;
    o.username  = p.username.empty() ? std::string("elegoo") : p.username;
    o.password  = m_code;
    o.keepalive = std::chrono::seconds(30);
    const std::string request_id = m_client_id; // o SDK usa um id próprio; qualquer um serve à impressora
    auto        c = std::make_unique<Filuna::MqttClient>();
    std::string err;
    const std::string base = "elegoo/" + m_topico + "/";
    const bool ok = c->connect(o, {base + m_client_id + "/api_response", base + "api_status", base + request_id + "/register_response"},
                               [this](const std::string& t, const std::string& pl) { on_mqtt(t, pl); },
                               [this](const std::string& why) { dispatch_connect(ConnectStatusLost, why); }, err);
    if (!ok) {
        dispatch_connect(ConnectStatusFailed, err);
        return BAMBU_NETWORK_ERR_CONNECT_FAILED;
    }
    c->publish(base + "api_register", json{{"client_id", m_client_id}, {"request_id", request_id}}.dump());
    {
        std::lock_guard<std::recursive_mutex> l(m_mutex);
        m_mqtt = std::move(c);
        if (m_selected.empty())
            m_selected = m_sn;
    }
    request(1001, json::object()); // atributos (negociação de versão)
    {
        std::lock_guard<std::recursive_mutex> l(m_mutex);
        m_pediu_estado = std::chrono::steady_clock::now(); // antes do pedido: uma resposta rápida não manda um 2º colado
    }
    request(1002, json::object()); // estado
    request(2005, json::object()); // canvas (cores)
    m_pediu_arquivos = false;
    m_pediu_camera   = std::chrono::steady_clock::now();
    request(1042, json::object()); // endereço da câmera ao vivo; a lista de arquivos (1044) só é pedida depois
                                   // que a câmera responde — dois pedidos seguidos faziam a câmera não responder
    dispatch_connect(ConnectStatusOk, "");
    if (m_on_connected)
        m_on_connected(base + "api_status");
    return BAMBU_NETWORK_SUCCESS;
}

int FilunaElegooCC2Agent::disconnect_printer()
{
    std::unique_ptr<Filuna::MqttClient> c;
    {
        std::lock_guard<std::recursive_mutex> l(m_mutex);
        c = std::move(m_mqtt);
    }
    if (c)
        c->close();
    return BAMBU_NETWORK_SUCCESS;
}

int FilunaElegooCC2Agent::send_message_to_printer(std::string, std::string json_str, int, int)
{
    json cmd = json::parse(json_str, nullptr, false);
    if (!cmd.is_object())
        return BAMBU_NETWORK_ERR_INVALID_HANDLE;
    int id;
    {
        std::lock_guard<std::recursive_mutex> l(m_mutex);
        id = m_next_id;
    }
    // Controles do Filuna ({"filuna": {...}}) -> métodos da CC2 (SDK Elegoo-Link)
    if (cmd.contains("filuna") && cmd["filuna"].is_object()) {
        const json&       f = cmd["filuna"];
        const std::string c = f.value("command", std::string());
        int               metodo = 0;
        json              params = json::object();
        if (c == "bico")
            metodo = 1028, params = {{"extruder", f.value("valor", 0)}};
        else if (c == "mesa")
            metodo = 1028, params = {{"heater_bed", f.value("valor", 0)}};
        else if (c == "home")
            metodo = 1026, params = {{"homed_axes", f.value("eixos", std::string("xyz"))}};
        else if (c == "mover")
            metodo = 1027, params = {{"axes", f.value("eixo", std::string("x"))}, {"distance", f.value("distancia", 0.0)}};
        else if (c == "luz")
            metodo = 1029, params = {{"power", f.value("ligar", false) ? 1 : 0}};
        else if (c == "arquivos") // só quando o cliente pede na tela (não mais ao conectar)
            metodo = 1044, params = {{"storage_media", "local"}, {"offset", 0}, {"limit", 20}};
        else if (c == "ventilador")
            metodo = 1030, params = {{"fan", f.value("valor", 0)}};
        else if (c == "ventilador_aux")
            metodo = 1030, params = {{"aux_fan", f.value("valor", 0)}};
        else if (c == "ventilador_caixa")
            metodo = 1030, params = {{"box_fan", f.value("valor", 0)}};
        else if (c == "velocidade")
            metodo = 1031, params = {{"mode", f.value("valor", 1)}};
        else if (c == "carregar")
            metodo = 2001, params = {{"canvas_id", f.value("unidade", 0)}, {"tray_id", f.value("slot", 0)}};
        else if (c == "descarregar")
            metodo = 2002, params = {{"canvas_id", f.value("unidade", 0)}, {"tray_id", f.value("slot", 0)}};
        else if (c == "emergencia")
            metodo = 1007;
        if (!metodo)
            return BAMBU_NETWORK_ERR_INVALID_HANDLE;
        BOOST_LOG_TRIVIAL(info) << "FilunaElegooCC2Agent: controle " << c << " -> método " << metodo << " " << params.dump();
        // Não espera aqui (esta é a linha da tela): o pedido fica "esperando" e a resposta da impressora o completa
        // (resultados(dev_id)). Sem conexão volta erro na hora.
        if (!pedir_com_resposta(c, metodo, params))
            return BAMBU_NETWORK_ERR_CONNECT_FAILED;
        request(1002, json::object()); // estado atualizado depois do comando
        return BAMBU_NETWORK_SUCCESS;
    }
    json r = to_cc2_request(cmd, id);
    if (r.empty())
        // comando que esta marca não tem (o programa manda vários por conta própria): ignora em silêncio.
        // Devolver "não suportado" abria a cada vez a janela "controle não suportado", que travava o programa.
        return BAMBU_NETWORK_SUCCESS;
    const int         metodo_dm = r["method"].get<int>();
    const std::string nome_dm   = metodo_dm == 1021 ? "pausar" : metodo_dm == 1023 ? "continuar" : metodo_dm == 1022 ? "parar" : "";
    // pausar / continuar / parar também ganham resposta real; o "pedir tudo" (1002) não
    if (!(nome_dm.empty() ? request(metodo_dm, r["params"]) : pedir_com_resposta(nome_dm, metodo_dm, r["params"])))
        return BAMBU_NETWORK_ERR_CONNECT_FAILED;
    if (r["method"].get<int>() == 1002)
        request(2005, json::object());
    return BAMBU_NETWORK_SUCCESS;
}

bool FilunaElegooCC2Agent::start_discovery(bool start, bool)
{
    if (!start) {
        m_discovering = false;
        if (m_discovery.joinable())
            m_discovery.join();
        return true;
    }
    if (m_discovering.exchange(true))
        return true;
    const unsigned short port = m_ports.discovery;
    m_discovery = std::thread([this, port] {
        using udp = net::ip::udp;
        try {
            net::io_context ioc;
            udp::socket     s(ioc, udp::endpoint(udp::v4(), 0));
            s.set_option(net::socket_base::broadcast(true));
            s.non_blocking(true);
            const std::string probe = R"({"id":0,"method":7000})";
            auto              last  = std::chrono::steady_clock::time_point{};
            const std::vector<std::string> redes  = Filuna::redes_locais();
            unsigned                       rodada = 0;
            char              buf[2048];
            while (m_discovering) {
                if (std::chrono::steady_clock::now() - last > std::chrono::seconds(2)) {
                    boost::system::error_code ec;
                    s.send_to(net::buffer(probe), udp::endpoint(net::ip::address_v4::broadcast(), port), 0, ec);
                    s.send_to(net::buffer(probe), udp::endpoint(net::ip::address_v4::loopback(), port), 0, ec);
                    // também direto para cada endereço da rede (o firewall do Windows deixa a resposta entrar)
                    if (rodada++ % 3 == 0)
                        Filuna::enviar_para_rede(s, port, probe, redes);
                    last = std::chrono::steady_clock::now();
                }
                udp::endpoint             from;
                boost::system::error_code ec;
                const std::size_t         n = s.receive_from(net::buffer(buf), from, 0, ec);
                if (ec == net::error::would_block) {
                    std::this_thread::sleep_for(std::chrono::milliseconds(100));
                    continue;
                }
                if (ec)
                    continue;
                const std::string js = discovery_reply_to_json(std::string(buf, n), from.address().to_string());
                if (js.empty())
                    continue;
                OnMsgArrivedFn fn;
                {
                    std::lock_guard<std::recursive_mutex> l(m_mutex);
                    m_seen[json::parse(js).value("dev_id", "")] = js;
                    fn = m_on_ssdp;
                    lembrar_serie(from.address().to_string(), json::parse(js).value("dev_id", ""));
                }
                if (fn)
                    fn(js);
            }
        } catch (const std::exception& e) {
            BOOST_LOG_TRIVIAL(warning) << "FilunaElegooCC2Agent: descoberta parou: " << e.what();
        }
    });
    return true;
}

std::string FilunaElegooCC2Agent::serie_pelo_ip(const std::string& ip)
{
    using udp = net::ip::udp;
    try {
        net::io_context ioc;
        udp::socket     s(ioc, udp::endpoint(udp::v4(), 0));
        s.non_blocking(true);
        const udp::endpoint alvo(net::ip::make_address_v4(ip), m_ports.discovery);
        const std::string   probe = R"({"id":0,"method":7000})";
        char                buf[2048];
        const auto          fim   = std::chrono::steady_clock::now() + std::chrono::seconds(4);
        auto                envio = std::chrono::steady_clock::time_point{};
        while (std::chrono::steady_clock::now() < fim) {
            boost::system::error_code ec;
            if (std::chrono::steady_clock::now() - envio > std::chrono::seconds(1)) {
                s.send_to(net::buffer(probe), alvo, 0, ec);
                envio = std::chrono::steady_clock::now();
            }
            udp::endpoint     from;
            const std::size_t n = s.receive_from(net::buffer(buf), from, 0, ec);
            if (ec == net::error::would_block) {
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
                continue;
            }
            if (ec || from.address().to_string() != ip)
                continue;
            const std::string js = discovery_reply_to_json(std::string(buf, n), ip);
            if (js.empty())
                continue;
            const std::string sn = json::parse(js).value("dev_id", "");
            lembrar_serie(ip, sn);
            std::lock_guard<std::recursive_mutex> l(m_mutex);
            m_seen[sn] = js;
            return sn;
        }
    } catch (const std::exception& e) {
        BOOST_LOG_TRIVIAL(warning) << "FilunaElegooCC2Agent: série pelo IP " << ip << ": " << e.what();
    }
    BOOST_LOG_TRIVIAL(warning) << "FilunaElegooCC2Agent: a impressora em " << ip << " não informou o número de série";
    return {};
}

int FilunaElegooCC2Agent::bind_detect(std::string dev_ip, std::string, detectResult& d)
{
    std::lock_guard<std::recursive_mutex> l(m_mutex);
    for (const auto& [sn, js] : m_seen) {
        json j = json::parse(js, nullptr, false);
        if (j.value("dev_ip", "") == dev_ip) {
            d.dev_id = sn, d.model_id = j.value("dev_type", ""), d.dev_name = j.value("dev_name", sn);
            d.connect_type = "lan", d.bind_state = "free", d.result_msg = "ok";
            return BAMBU_NETWORK_SUCCESS;
        }
    }
    d.result_msg = "impressora não respondeu à descoberta";
    return BAMBU_NETWORK_ERR_CONNECT_FAILED;
}

std::string FilunaElegooCC2Agent::get_user_selected_machine() { std::lock_guard<std::recursive_mutex> l(m_mutex); return m_selected; }
int FilunaElegooCC2Agent::set_user_selected_machine(std::string d) { std::lock_guard<std::recursive_mutex> l(m_mutex); m_selected = std::move(d); return 0; }

bool FilunaElegooCC2Agent::upload_http(const std::string& local, const std::string& remote, OnUpdateStatusFn update_fn,
                                       WasCancelledFn cancel_fn, std::string& error)
{
    auto in_arquivo = Slic3r::Filuna::abrir_leitura(local); // aceita acento no nome e na pasta
    std::istream& in = *in_arquivo;
    if (!in) {
        error = "não foi possível abrir " + local;
        return false;
    }
    in.seekg(0, std::ios::end);
    const std::uint64_t total = std::uint64_t(in.tellg());
    in.seekg(0);
    const std::string md5 = md5_file(local);
    std::string ip, code;
    {
        std::lock_guard<std::recursive_mutex> l(m_mutex);
        ip = m_ip, code = m_code;
    }
    // Como o ElegooLink oficial: todos os pedaços na MESMA conexão (keep-alive). Com uma conexão nova por pedaço a CC2
    // respondia 9004 (MD5 não confere) no fim de todo arquivo de mais de 1 MB. Se ainda assim vier 9004 ou 9000
    // (offset), o arquivo vai de novo uma vez; 429 (impressora ocupada) espera e repete o mesmo pedaço.
    try {
        net::io_context         ioc;
        net::ip::tcp::resolver  res(ioc);
        const auto              ends  = res.resolve(ip, std::to_string(m_ports.http));
        const std::size_t       chunk = 1024 * 1024; // máximo aceito pela CC2 (SDK Elegoo-Link)
        std::vector<char>       buf(chunk);
        for (int tentativa = 1; tentativa <= 2; ++tentativa) {
            std::unique_ptr<beast::tcp_stream> s;
            beast::flat_buffer                 b;
            std::uint64_t                      off = 0;
            int                                last = -1, codigo = 0, ocupada = 0, reaberturas = 0;
            bool                               recusou = false;
            while (off < total || total == 0) {
                in.clear();
                in.seekg(std::streamoff(off));
                in.read(buf.data(), std::streamsize(chunk));
                const std::size_t n = std::size_t(in.gcount());
                if (!s) {
                    s = std::make_unique<beast::tcp_stream>(ioc);
                    s->expires_after(std::chrono::seconds(30));
                    s->connect(ends);
                    b.clear();
                }
                s->expires_after(std::chrono::seconds(180));
                http::request<http::string_body> req{http::verb::put, "/upload", 11};
                req.set(http::field::host, ip);
                req.set(http::field::content_type, "application/octet-stream");
                req.set("Content-Range", "bytes " + std::to_string(off) + "-" + std::to_string(off + n - 1) + "/" + std::to_string(total));
                req.set("X-File-Name", remote);
                req.set("X-File-MD5", md5);
                req.set("X-Token", code);
                req.keep_alive(true);
                req.body().assign(buf.data(), n);
                req.prepare_payload();
                http::response<http::string_body> resp;
                beast::error_code                 ec;
                http::write(*s, req, ec);
                if (!ec)
                    http::read(*s, b, resp, ec);
                if (ec) {
                    // a impressora fechou a conexão parada: abre outra e manda o mesmo pedaço
                    s.reset();
                    if (++reaberturas > 3) {
                        error = "falha no envio HTTP: " + ec.message();
                        return false;
                    }
                    continue;
                }
                if (!resp.keep_alive()) {
                    beast::error_code ign;
                    s->socket().shutdown(net::ip::tcp::socket::shutdown_both, ign);
                    s.reset();
                }
                if (resp.result_int() == 429 && ++ocupada <= 5) {
                    std::this_thread::sleep_for(std::chrono::seconds(ocupada));
                    continue;
                }
                json r = json::parse(resp.body(), nullptr, false);
                codigo = r.is_object() && r.contains("error_code") && r["error_code"].is_number_integer() ? r["error_code"].get<int>() : 0;
                if (resp.result_int() != 200 || codigo != 0) {
                    error = (codigo == 9004 ? std::string("a impressora recebeu o arquivo, mas a conferência (MD5) não bateu (erro 9004): ")
                                            : "a impressora recusou o pedaço do arquivo (HTTP " + std::to_string(resp.result_int()) + "): ") +
                            resp.body();
                    recusou = true;
                    break;
                }
                off += n;
                if (cancel_fn && cancel_fn()) {
                    error = "envio cancelado";
                    return false;
                }
                const int pct = total ? int(off * 100 / total) : 100;
                if (update_fn && pct != last)
                    update_fn(PrintingStageUpload, last = pct, "");
                if (total == 0)
                    break;
            }
            if (s) {
                beast::error_code ign;
                s->socket().shutdown(net::ip::tcp::socket::shutdown_both, ign);
            }
            if (!recusou)
                return true;
            if ((codigo != 9004 && codigo != 9000) || tentativa == 2)
                return false;
            BOOST_LOG_TRIVIAL(warning) << "Filuna CC2: " << error << " — mandando o arquivo de novo";
            std::this_thread::sleep_for(std::chrono::seconds(2));
        }
    } catch (const std::exception& e) {
        error = std::string("falha no envio HTTP: ") + e.what();
        return false;
    }
    return false;
}

int FilunaElegooCC2Agent::start_local_print(PrintParams p, OnUpdateStatusFn update_fn, WasCancelledFn cancel_fn)
{
    const std::string remote = p.dst_file.empty() ? boost::filesystem::path(p.filename).filename().string() : p.dst_file;
    std::string       err;
    if (update_fn)
        update_fn(PrintingStageCreate, 0, "");
    if (!upload_http(p.filename, remote, update_fn, cancel_fn, err)) {
        if (update_fn)
            update_fn(PrintingStageERROR, BAMBU_NETWORK_ERR_FTP_UPLOAD_FAILED, err);
        return BAMBU_NETWORK_ERR_FTP_UPLOAD_FAILED;
    }
    json cfg{{"delay_video", p.task_record_timelapse}, {"printer_check", p.task_bed_leveling}, {"print_layout", "A"},
             {"bedlevel_force", false}};
    // ams_mapping do Slicer: posição = filamento do projeto, valor = bandeja (-1 = sem bandeja)
    json m = json::parse(p.ams_mapping.empty() ? std::string("[]") : p.ams_mapping, nullptr, false);
    json slot_map = json::array();
    if (m.is_array())
        for (std::size_t i = 0; i < m.size(); ++i)
            if (m[i].is_number_integer() && m[i].get<int>() >= 0)
                slot_map.push_back({{"t", int(i)}, {"canvas_id", m[i].get<int>() / 4}, {"tray_id", m[i].get<int>() % 4}});
    if (!slot_map.empty())
        cfg["slot_map"] = slot_map;
    if (update_fn)
        update_fn(PrintingStageSending, 0, "");
    // Mesmo pedido do aplicativo oficial (StartPrint 1020). A impressora responde com error_code:
    // 0 = aceito; 1026 = falta a malha da mesa -> repete forçando o nivelamento, como o oficial faz.
    json resp;
    bool ok = request_wait(1020, json{{"filename", remote}, {"storage_media", "local"}, {"config", cfg}}, 20000, resp);
    int  ec = ok && resp.is_object() ? resp.value("error_code", 0) : 0;
    if (ok && ec == 1026) {
        cfg["bedlevel_force"] = true;
        ok = request_wait(1020, json{{"filename", remote}, {"storage_media", "local"}, {"config", cfg}}, 20000, resp);
        ec = ok && resp.is_object() ? resp.value("error_code", 0) : 0;
    }
    if (!ok) {
        // sem resposta: o registro deste cliente pode ter caducado. Registra de novo e repete uma vez.
        {
            std::lock_guard<std::recursive_mutex> l(m_mutex);
            if (m_mqtt) {
                m_mqtt->publish("elegoo/" + m_topico + "/api_register", json{{"client_id", m_client_id}, {"request_id", m_client_id}}.dump());
                m_mqtt->publish("elegoo/" + m_topico + "/" + m_client_id + "/api_request", json{{"type", "PING"}}.dump());
            }
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1500));
        ok = request_wait(1020, json{{"filename", remote}, {"storage_media", "local"}, {"config", cfg}}, 20000, resp);
        ec = ok && resp.is_object() ? resp.value("error_code", 0) : 0;
    }
    if (!ok || ec != 0) {
        // o cliente vê o motivo em português simples; o número fica só no registro
        const std::string motivo = !ok ? "a impressora não respondeu ao pedido de impressão (arquivo enviado: " + remote + ")" :
                                         "a impressora recusou iniciar a impressão: " + motivo_da_recusa(ec);
        BOOST_LOG_TRIVIAL(error) << "FilunaElegooCC2Agent: StartPrint: " << motivo << " código=" << ec << " resposta=" << resp.dump();
        if (update_fn)
            update_fn(PrintingStageERROR, BAMBU_NETWORK_ERR_CONNECT_FAILED, motivo);
        return BAMBU_NETWORK_ERR_CONNECT_FAILED;
    }
    if (update_fn)
        update_fn(PrintingStageFinished, 0, "");
    return BAMBU_NETWORK_SUCCESS;
}

int FilunaElegooCC2Agent::start_print(PrintParams p, OnUpdateStatusFn u, WasCancelledFn c, OnWaitFn) { return start_local_print(std::move(p), std::move(u), std::move(c)); }
int FilunaElegooCC2Agent::start_local_print_with_record(PrintParams p, OnUpdateStatusFn u, WasCancelledFn c, OnWaitFn) { return start_local_print(std::move(p), std::move(u), std::move(c)); }

int FilunaElegooCC2Agent::start_send_gcode_to_sdcard(PrintParams p, OnUpdateStatusFn u, WasCancelledFn c, OnWaitFn)
{
    std::string err;
    const std::string remote = p.dst_file.empty() ? boost::filesystem::path(p.filename).filename().string() : p.dst_file;
    const bool ok = upload_http(p.filename, remote, u, c, err);
    if (u)
        u(ok ? PrintingStageFinished : PrintingStageERROR, ok ? 0 : BAMBU_NETWORK_ERR_FTP_UPLOAD_FAILED, err);
    return ok ? BAMBU_NETWORK_SUCCESS : BAMBU_NETWORK_ERR_FTP_UPLOAD_FAILED;
}

int FilunaElegooCC2Agent::start_sdcard_print(PrintParams p, OnUpdateStatusFn u, WasCancelledFn)
{
    // Imprimir arquivo que já está na impressora: espera a resposta (antes dizia "pronto" só por ter publicado).
    // Esta função roda na linha do envio, não na da tela.
    json       resp;
    const bool chegou = request_wait(1020, json{{"filename", p.dst_file.empty() ? p.ftp_file : p.dst_file}, {"storage_media", "local"}, {"config", json::object()}},
                                     20000, resp);
    const int  ec     = chegou && resp.is_object() ? resp.value("error_code", 0) : 0;
    const bool ok     = chegou && ec == 0;
    const std::string motivo = ok ? std::string() : !chegou ? std::string("a impressora não respondeu ao pedido de impressão") :
                                                              "a impressora recusou iniciar a impressão: " + motivo_da_recusa(ec);
    if (!ok)
        BOOST_LOG_TRIVIAL(error) << "FilunaElegooCC2Agent: StartPrint (arquivo na impressora): " << motivo << " código=" << ec;
    if (u)
        u(ok ? PrintingStageFinished : PrintingStageERROR, ok ? 0 : BAMBU_NETWORK_ERR_CONNECT_FAILED, motivo);
    return ok ? BAMBU_NETWORK_SUCCESS : BAMBU_NETWORK_ERR_CONNECT_FAILED;
}

int FilunaElegooCC2Agent::set_on_ssdp_msg_fn(OnMsgArrivedFn fn) { std::lock_guard<std::recursive_mutex> l(m_mutex); m_on_ssdp = std::move(fn); return 0; }
int FilunaElegooCC2Agent::set_on_printer_connected_fn(OnPrinterConnectedFn fn) { std::lock_guard<std::recursive_mutex> l(m_mutex); m_on_connected = std::move(fn); return 0; }
int FilunaElegooCC2Agent::set_on_message_fn(OnMessageFn fn) { std::lock_guard<std::recursive_mutex> l(m_mutex); m_on_message = std::move(fn); return 0; }
int FilunaElegooCC2Agent::set_on_local_connect_fn(OnLocalConnectedFn fn) { std::lock_guard<std::recursive_mutex> l(m_mutex); m_on_local_connect = std::move(fn); return 0; }
int FilunaElegooCC2Agent::set_on_local_message_fn(OnMessageFn fn) { std::lock_guard<std::recursive_mutex> l(m_mutex); m_on_local_message = std::move(fn); return 0; }
int FilunaElegooCC2Agent::set_queue_on_main_fn(QueueOnMainFn fn) { std::lock_guard<std::recursive_mutex> l(m_mutex); m_queue_on_main = std::move(fn); return 0; }

} // namespace Slic3r
