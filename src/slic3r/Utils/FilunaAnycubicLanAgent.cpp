#include "FilunaAnycubicLanAgent.hpp"

#include <cctype>
#include "FilunaArquivo.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <fstream>
#include <random>
#include <sstream>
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

const char* const   PREFIXO   = "anycubic/anycubicCloud/v1";
const unsigned short PORTA_INFO = 18910;

std::string hex(const unsigned char* d, unsigned n)
{
    static const char* h = "0123456789abcdef";
    std::string        out;
    for (unsigned i = 0; i < n; ++i) {
        out.push_back(h[d[i] >> 4]);
        out.push_back(h[d[i] & 15]);
    }
    return out;
}

std::string md5_hex(const std::string& s)
{
    unsigned char md[EVP_MAX_MD_SIZE];
    unsigned int  n   = 0;
    EVP_MD_CTX*   ctx = EVP_MD_CTX_new();
    EVP_DigestInit_ex(ctx, EVP_md5(), nullptr);
    EVP_DigestUpdate(ctx, s.data(), s.size());
    EVP_DigestFinal_ex(ctx, md, &n);
    EVP_MD_CTX_free(ctx);
    return hex(md, n);
}

std::string md5_arquivo(const std::string& path, std::uint64_t& tamanho)
{
    auto in_arquivo = Slic3r::Filuna::abrir_leitura(path); // aceita acento no nome e na pasta
    std::istream& in = *in_arquivo;
    EVP_MD_CTX*   ctx = EVP_MD_CTX_new();
    EVP_DigestInit_ex(ctx, EVP_md5(), nullptr);
    std::vector<char> buf(1 << 16);
    tamanho = 0;
    while (in) {
        in.read(buf.data(), std::streamsize(buf.size()));
        if (in.gcount() > 0) {
            EVP_DigestUpdate(ctx, buf.data(), std::size_t(in.gcount()));
            tamanho += std::uint64_t(in.gcount());
        }
    }
    unsigned char md[EVP_MAX_MD_SIZE];
    unsigned int  n = 0;
    EVP_DigestFinal_ex(ctx, md, &n);
    EVP_MD_CTX_free(ctx);
    return hex(md, n);
}

std::string base64_decodificar(const std::string& b64)
{
    std::string limpo;
    for (char c : b64)
        if (c != '\n' && c != '\r' && c != ' ')
            limpo.push_back(c);
    if (limpo.empty() || limpo.size() % 4 != 0)
        return {};
    std::string out(limpo.size() / 4 * 3, '\0');
    const int   n = EVP_DecodeBlock(reinterpret_cast<unsigned char*>(&out[0]), reinterpret_cast<const unsigned char*>(limpo.data()),
                                    int(limpo.size()));
    if (n < 0)
        return {};
    std::size_t corte = 0;
    if (limpo.size() >= 1 && limpo[limpo.size() - 1] == '=')
        ++corte;
    if (limpo.size() >= 2 && limpo[limpo.size() - 2] == '=')
        ++corte;
    out.resize(std::size_t(n) - corte);
    return out;
}

std::string aleatorio(std::size_t n, const std::string& alfabeto)
{
    static std::mt19937                        g{std::random_device{}()};
    std::uniform_int_distribution<std::size_t> d(0, alfabeto.size() - 1);
    std::string                                s;
    for (std::size_t i = 0; i < n; ++i)
        s.push_back(alfabeto[d(g)]);
    return s;
}

long long agora_ms()
{
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
}

// Pedido HTTP simples com prazo. 'alvo' já vem com caminho e consulta. Devolve false se não houve resposta HTTP.
bool http_pedir(http::verb verbo, const std::string& host, unsigned short porta, const std::string& alvo, const std::string& corpo,
                const std::vector<std::pair<std::string, std::string>>& cabecalhos, int prazo_conexao_ms, int prazo_total_s,
                unsigned& status, std::string& resposta)
{
    try {
        net::io_context        ioc;
        net::ip::tcp::resolver res(ioc);
        const auto             ends = res.resolve(host, std::to_string(porta));
        beast::tcp_stream      s(ioc);
        s.expires_after(std::chrono::milliseconds(prazo_conexao_ms));
        s.connect(ends);
        s.expires_after(std::chrono::seconds(prazo_total_s));
        http::request<http::string_body> req{verbo, alvo, 11};
        req.set(http::field::host, host + ":" + std::to_string(porta));
        req.set(http::field::user_agent, "FilunaSlicer");
        for (const auto& [k, v] : cabecalhos)
            req.set(k, v);
        req.body() = corpo;
        req.prepare_payload();
        http::write(s, req);
        beast::flat_buffer                 b;
        http::response_parser<http::string_body> p;
        p.body_limit(8 * 1024 * 1024);
        http::read(s, b, p);
        beast::error_code ec;
        s.socket().shutdown(net::ip::tcp::socket::shutdown_both, ec);
        status   = p.get().result_int();
        resposta = p.get().body();
        return true;
    } catch (const std::exception&) {
        return false;
    }
}

// "http://192.168.1.50:18910/ctrl?x=1" -> porta, caminho ("/ctrl") e consulta ("x=1"). O host é sempre o informado
// pelo usuário: o que a impressora devolve só diz ONDE nesse mesmo host.
void partes_da_url(const std::string& url, unsigned short porta_padrao, unsigned short& porta, std::string& caminho, std::string& consulta)
{
    porta = porta_padrao;
    caminho = "/";
    consulta.clear();
    std::string r = url;
    const auto  esq = r.find("://");
    if (esq != std::string::npos)
        r.erase(0, esq + 3);
    const auto barra = r.find('/');
    std::string hostporta = barra == std::string::npos ? r : r.substr(0, barra);
    std::string resto     = barra == std::string::npos ? std::string("/") : r.substr(barra);
    const auto dois = hostporta.rfind(':');
    if (dois != std::string::npos) {
        try {
            porta = static_cast<unsigned short>(std::stoi(hostporta.substr(dois + 1)));
        } catch (const std::exception&) {}
    }
    const auto q = resto.find('?');
    caminho  = q == std::string::npos ? resto : resto.substr(0, q);
    consulta = q == std::string::npos ? std::string() : resto.substr(q + 1);
    if (caminho.empty() || caminho[0] != '/')
        caminho = "/" + caminho;
}

std::string cor_rgba(const json& cor)
{
    // [R,G,B] ou [R,G,B,A] -> "RRGGBBAA"
    if (!cor.is_array() || cor.size() < 3)
        return "FFFFFFFF";
    unsigned char c[4] = {255, 255, 255, 255};
    for (std::size_t i = 0; i < 4 && i < cor.size(); ++i)
        if (cor[i].is_number())
            c[i] = static_cast<unsigned char>(std::max(0, std::min(255, cor[i].get<int>())));
    std::string h = hex(c, 4);
    std::transform(h.begin(), h.end(), h.begin(), ::toupper);
    return h;
}

double num(const json& o, const char* k)
{
    return o.is_object() && o.contains(k) && o[k].is_number() ? o[k].get<double>() : 0.0;
}

// Endereço IPv4 local usado para sair para a rede (sem enviar nada): base da varredura da sub-rede.
std::string ip_local()
{
    try {
        net::io_context       ioc;
        net::ip::udp::socket  s(ioc);
        s.connect(net::ip::udp::endpoint(net::ip::make_address("192.0.2.1"), 9));
        return s.local_endpoint().address().to_string();
    } catch (const std::exception&) {
        return {};
    }
}

} // namespace

AgentInfo FilunaAnycubicLanAgent::get_agent_info_static()
{
    return AgentInfo{FILUNA_ANYCUBIC_LAN_AGENT_ID, "Anycubic Kobra (Modo LAN de fábrica)", "1.0.0",
                     "Modo LAN da Anycubic: /info e /ctrl na porta 18910, MQTT/TLS no broker da impressora, envio HTTP"};
}

FilunaAnycubicLanAgent::FilunaAnycubicLanAgent(std::string)
{
    m_client_id = "filuna" + aleatorio(10, "abcdefghijklmnopqrstuvwxyz0123456789");
}

FilunaAnycubicLanAgent::~FilunaAnycubicLanAgent()
{
    start_discovery(false, false);
    disconnect_printer();
}

std::string FilunaAnycubicLanAgent::sign(const std::string& token, long long ts, const std::string& nonce)
{
    return md5_hex(md5_hex(token.substr(0, 16)) + std::to_string(ts) + nonce);
}

std::string FilunaAnycubicLanAgent::decrypt_ctrl(const std::string& info_b64, const std::string& token, const std::string& local_token)
{
    if (token.size() < 32)
        return {};
    const std::string cifrado = base64_decodificar(info_b64);
    if (cifrado.empty() || cifrado.size() % 16 != 0)
        return {};
    unsigned char chave[16], iv[16] = {0};
    std::copy(token.begin() + 16, token.begin() + 32, chave);
    for (std::size_t i = 0; i < 16 && i < local_token.size(); ++i)
        iv[i] = static_cast<unsigned char>(local_token[i]);
    std::string     claro(cifrado.size() + 16, '\0');
    int             n1 = 0, n2 = 0;
    EVP_CIPHER_CTX* ctx = EVP_CIPHER_CTX_new();
    bool            ok  = EVP_DecryptInit_ex(ctx, EVP_aes_128_cbc(), nullptr, chave, iv) == 1 &&
              EVP_DecryptUpdate(ctx, reinterpret_cast<unsigned char*>(&claro[0]), &n1,
                                reinterpret_cast<const unsigned char*>(cifrado.data()), int(cifrado.size())) == 1 &&
              EVP_DecryptFinal_ex(ctx, reinterpret_cast<unsigned char*>(&claro[0]) + n1, &n2) == 1;
    EVP_CIPHER_CTX_free(ctx);
    if (!ok)
        return {};
    claro.resize(std::size_t(n1 + n2));
    return claro;
}

std::string FilunaAnycubicLanAgent::info_to_discovery_json(const json& info, const std::string& ip)
{
    if (!info.is_object() || !info.contains("cn") || !info["cn"].is_string() || info["cn"].get<std::string>().empty() ||
        !info.contains("modelId"))
        return {};
    const std::string modelo = info.value("modelName", std::string("Anycubic"));
    json              j;
    j["dev_id"]       = info["cn"].get<std::string>();
    j["dev_ip"]       = ip;
    j["dev_type"]     = modelo;
    j["dev_name"]     = modelo;
    j["dev_signal"]   = "0";
    j["connect_type"] = "lan";
    j["bind_state"]   = "free";
    j["sec_link"]     = "secure";
    j["ssdp_version"] = "v1";
    return j.dump();
}

json FilunaAnycubicLanAgent::to_push_status(const json& e)
{
    json p;
    p["command"]     = "push_status";
    p["sequence_id"] = "0";
    const json info  = e.value("info", json::object());
    json       temp  = info.value("temp", json::object());
    if (e.contains("tempature") && e["tempature"].is_object()) // (sic) relatório rápido de temperatura
        temp.merge_patch(e["tempature"]);
    json proj = info.contains("project") && info["project"].is_object() ? info["project"] : json::object();
    if (e.contains("print") && e["print"].is_object() && e["print"].contains("progress"))
        proj.merge_patch(e["print"]); // o progresso vem no relatório "print", mais novo que o "info"
    std::string       estado  = info.value("state", std::string("free"));
    std::string       pestado = proj.value("state", std::string());
    // estado do relatório "print" (mais novo que o do "info")
    const std::string relato = e.value("print_estado", std::string());
    if (!relato.empty()) {
        // Parada é só o que diz que parou. Estado que o Filuna não conhece conta como trabalho em andamento
        // (18/12/2026, Kobra X do Joel: no preparo do ACE a impressora passou 3 minutos num estado fora da lista
        // antiga, a tela e o servidor leram "livre" e o aviso de impressão concluída saiu no meio da impressão).
        static const char* const PARADOS[] = {"free", "idle", "finished", "stoped", "stopped", "failed", "canceled", "cancelled",
                                              "complete", "completed"};
        static const char* const CONHECIDOS[] = {"preheating", "auto_leveling", "vibrating", "flow_calibrating", "printing", "resuming",
                                                 "resumed", "updated", "pausing", "paused", "stopping", "downloading", "checking"};
        bool ativo_relato = true, conhecido = false;
        for (const char* a : PARADOS)
            if (relato == a)
                ativo_relato = false, conhecido = true;
        for (const char* a : CONHECIDOS)
            if (relato == a)
                conhecido = true;
        if (!conhecido) {
            static std::string avisado;
            if (avisado != relato) {
                avisado = relato;
                BOOST_LOG_TRIVIAL(warning) << "FilunaAnycubicLanAgent: estado da impressão desconhecido '" << relato << "' (fica como em andamento)";
            }
        }
        pestado = relato;
        estado  = ativo_relato ? "busy" : (relato == "finished" ? estado : std::string("free"));
    }
    const int         pausa   = proj.contains("pause") && proj["pause"].is_number() ? proj["pause"].get<int>() : 0;
    std::string       gs      = "IDLE";
    if (pausa == 1 || pausa == 2 || pestado == "paused" || pestado == "pausing")
        gs = "PAUSE";
    else if (estado == "busy" && pestado != "finished" && pestado != "stoped" && pestado != "stopping")
        gs = (pestado == "preheating" || pestado == "auto_leveling" || pestado == "vibrating" || pestado == "flow_calibrating") ? "PREPARE" : "RUNNING";
    else if (pestado == "finished")
        gs = "FINISH";
    else if (pestado == "failed")
        gs = "FAILED";
    p["gcode_state"]       = gs;
    const bool ativo       = gs == "RUNNING" || gs == "PAUSE" || gs == "PREPARE";
    p["mc_percent"]        = ativo || gs == "FINISH" ? int(num(proj, "progress")) : 0;
    p["mc_remaining_time"] = ativo ? int(num(proj, "remain_time")) : 0; // já vem em minutos
    p["subtask_name"]      = ativo ? proj.value("filename", std::string()) : std::string();
    p["gcode_file"]        = p["subtask_name"];
    p["layer_num"]         = ativo ? int(num(proj, "curr_layer")) : 0;
    p["total_layer_num"]   = ativo ? int(num(proj, "total_layers")) : 0;
    p["nozzle_temper"]        = num(temp, "curr_nozzle_temp");
    p["nozzle_target_temper"] = num(temp, "target_nozzle_temp");
    p["bed_temper"]           = num(temp, "curr_hotbed_temp");
    p["bed_target_temper"]    = num(temp, "target_hotbed_temp");
    p["chamber_temper"]       = num(temp, "curr_chamber_temp");
    // luz: o relatório vem como {lights:[{status}]} (consulta) ou {status} (resposta ao comando)
    if (e.contains("light") && e["light"].is_object()) {
        const json& lz = e["light"];
        int         st = -1;
        if (lz.contains("status") && lz["status"].is_number())
            st = lz["status"].get<int>();
        else if (lz.contains("lights") && lz["lights"].is_array() && !lz["lights"].empty() && lz["lights"][0].is_object() &&
                 lz["lights"][0].contains("status") && lz["lights"][0]["status"].is_number())
            st = lz["lights"][0]["status"].get<int>();
        if (st >= 0)
            p["lights_report"] = json::array({json{{"node", "chamber_light"}, {"mode", st ? "on" : "off"}}});
    }
    // ACE / ACE Pro -> unidades "ams"
    const json caixas = e.value("multiColorBox", json::object()).value("multi_color_box", json::array());
    if (caixas.is_array() && !caixas.empty()) {
        json unidades = json::array();
        int  agora    = 255;
        int  posicao  = -1;
        for (const auto& c : caixas) {
            ++posicao;
            if (!c.is_object())
                continue;
            // A Kobra X informa o ACE Gen2 com id -1. Unidade negativa vira "sem caixa" no Orca e a impressão saía sem o
            // mapa de cores (18/12/2026: o cliente escolheu preto e saiu o branco que estava no bico). Para o Orca a
            // unidade é a posição; o id real volta nos comandos para a impressora (id_real_da_unidade).
            const int bruto = c.contains("id") && c["id"].is_number() ? c["id"].get<int>() : 0;
            const int id    = bruto >= 0 ? bruto : posicao;
            json      bandejas = json::array();
            for (const auto& s : c.value("slots", json::array())) {
                if (!s.is_object())
                    continue;
                json t;
                t["id"] = std::to_string(s.contains("index") && s["index"].is_number() ? s["index"].get<int>() : 0);
                const std::string tipo = s.value("type", std::string());
                // Entrada com carretel: situação 4 (pronto) ou 5 (no bico). A unidade guarda o último tipo e cor de
                // entradas vazias, então só o tipo preenchido mostrava 4 filamentos com 2 carretéis no ACE Pro.
                // Sem o campo situação (firmware que não informa), vale o tipo.
                const int situacao = s.contains("status") && s["status"].is_number() ? s["status"].get<int>() : -1;
                if (!tipo.empty() && (situacao < 0 || situacao == 4 || situacao == 5)) {
                    t["tray_type"]  = tipo;
                    t["tray_info_idx"] = ""; // sem este campo o DeviceManager descarta o tipo (PLA, PETG, ABS…)
                    t["tray_color"] = cor_rgba(s.value("color", json::array()));
                    {
                        // carretel com etiqueta da Anycubic traz o sku; sem etiqueta, a marca fica em branco
                        const std::string sku = s.value("sku", std::string());
                        t["tray_sub_brands"] = sku.empty() ? std::string() : "Anycubic " + sku;
                    }
                    if (s.contains("consumables_percent") && s["consumables_percent"].is_number())
                        t["remain"] = s["consumables_percent"].get<int>();
                }
                bandejas.push_back(t);
            }
            const int carregado = c.contains("loaded_slot") && c["loaded_slot"].is_number() ? c["loaded_slot"].get<int>() : -1;
            if (carregado >= 0)
                agora = id * 4 + carregado;
            json u{{"id", std::to_string(id)}, {"tray", bandejas}};
            if (c.contains("humidity") && c["humidity"].is_number())
                u["humidity_raw"] = std::to_string(c["humidity"].get<int>());
            if (c.contains("temp") && c["temp"].is_number())
                u["temp"] = std::to_string(c["temp"].get<int>());
            unidades.push_back(u);
        }
        p["ams"] = {{"ams", unidades}, {"ams_exist_bits", unidades.empty() ? "0" : "1"}, {"tray_now", std::to_string(agora)}};
    }
    return json{{"print", p}};
}

bool FilunaAnycubicLanAgent::resposta_e_flv(const std::string& inicio)
{
    const auto fim = inicio.find("\r\n\r\n");
    if (inicio.compare(0, 5, "HTTP/") != 0 || fim == std::string::npos)
        return false;
    const std::string linha = inicio.substr(0, inicio.find("\r\n"));
    if (linha.find(" 200") == std::string::npos && linha.find(" 206") == std::string::npos)
        return false;
    // o corpo começa com a assinatura "FLV"; sem bytes ainda, vale o tipo do cabeçalho
    const std::string corpo = inicio.substr(fim + 4);
    if (corpo.size() >= 3)
        return corpo.compare(0, 3, "FLV") == 0;
    std::string cab = inicio.substr(0, fim);
    std::transform(cab.begin(), cab.end(), cab.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    return cab.find("video/x-flv") != std::string::npos;
}

// 18/12/2026 (Joel, Kobra X: câmera preta): o cabeçalho FLV diz se há áudio e vídeo; o 1º pacote de vídeo, o codec.
std::string FilunaAnycubicLanAgent::descrever_flv(const std::string& inicio)
{
    const auto fim = inicio.find("\r\n\r\n");
    const std::string c = fim == std::string::npos ? std::string() : inicio.substr(fim + 4);
    if (c.size() < 9 || c.compare(0, 3, "FLV") != 0)
        return "sem cabeçalho FLV";
    const unsigned char flags = static_cast<unsigned char>(c[4]);
    std::string r = std::string("diz ter áudio: ") + ((flags & 4) ? "sim" : "não") + ", vídeo: " + ((flags & 1) ? "sim" : "não");
    // pacotes depois do cabeçalho (9 bytes) e do tamanho anterior (4): tipo, 3 de tamanho, 7 de tempo/stream, dados
    for (std::size_t pos = 13; pos + 12 <= c.size();) {
        const unsigned char tipo = static_cast<unsigned char>(c[pos]);
        const std::size_t   tam  = (std::size_t(static_cast<unsigned char>(c[pos + 1])) << 16) |
                                (std::size_t(static_cast<unsigned char>(c[pos + 2])) << 8) | static_cast<unsigned char>(c[pos + 3]);
        if (tipo == 9) {
            const unsigned char b = static_cast<unsigned char>(c[pos + 11]);
            const int codec = (b & 0x80) ? -1 : (b & 0x0F); // bit alto: FLV "estendido" (HEVC/AV1 com FourCC)
            r += codec == 7 ? ", codec H.264" : codec == 12 ? ", codec H.265" : codec < 0 ? ", codec estendido (" + c.substr(pos + 12, 4) + ")"
                                                                                        : ", codec " + std::to_string(codec);
            break;
        }
        pos += 11 + tam + 4;
    }
    return r;
}

std::string FilunaAnycubicLanAgent::mascarar_url(const std::string& texto)
{
    std::string r = texto;
    auto        corte = [](char c) {
        return c == ' ' || c == '"' || c == '\'' || c == '?' || c == '&' || c == '#' || c == '/' || c == '\\' || c == '\r' ||
               c == '\n' || c == '\t' || c == '<' || c == '>' || c == ',' || c == ';' || c == '}' || c == ']' || c == ')';
    };
    // 1) código do vídeo: /live/<token> -> /live/***
    for (std::size_t p = r.find("/live/"); p != std::string::npos; p = r.find("/live/", p + 1)) {
        const std::size_t ini = p + 6;
        std::size_t       fim = ini;
        while (fim < r.size() && !corte(r[fim]))
            ++fim;
        if (fim > ini)
            r.replace(ini, fim - ini, "***");
    }
    // 2) valores de consulta que são chave: token=, s= (envio), sign=
    for (const char* k : {"token=", "s=", "sign="}) {
        const std::string chave = k;
        for (std::size_t p = r.find(chave); p != std::string::npos; p = r.find(chave, p + 1)) {
            if (p == 0 || (r[p - 1] != '?' && r[p - 1] != '&'))
                continue;
            const std::size_t ini = p + chave.size();
            std::size_t       fim = ini;
            while (fim < r.size() && !corte(r[fim]))
                ++fim;
            if (fim > ini)
                r.replace(ini, fim - ini, "***");
        }
    }
    // 3) IP (ou nome) de qualquer endereço http://, https://, rtsp:// -> <ip>
    for (const char* esq : {"http://", "https://", "rtsp://", "rtsps://", "mqtts://"}) {
        const std::string e = esq;
        for (std::size_t p = r.find(e); p != std::string::npos; p = r.find(e, p + 1)) {
            const std::size_t ini = p + e.size();
            std::size_t       fim = ini;
            while (fim < r.size() && r[fim] != ':' && !corte(r[fim]))
                ++fim;
            if (fim > ini && r.compare(ini, fim - ini, "<ip>") != 0)
                r.replace(ini, fim - ini, "<ip>");
        }
    }
    return r;
}

std::string FilunaAnycubicLanAgent::video_informado(const json& estado, const std::string& ip)
{
    if (ip.empty() || !estado.is_object())
        return {};
    std::vector<std::string> candidatos;
    auto                     pegar = [&](const json& o) {
        if (o.is_object() && o.contains("rtspUrl") && o["rtspUrl"].is_string())
            candidatos.push_back(o["rtspUrl"].get<std::string>());
    };
    // 1º o relatório "video" (resposta ao startCapture: a Kobra X manda o endereço novo a cada sessão), depois info.urls
    const json video = estado.value("video", json::object());
    if (video.is_object()) {
        pegar(video.value("urls", json::object()));
        pegar(video);
    }
    pegar(estado.value("info", json::object()).value("urls", json::object()));
    for (const std::string& u : candidatos) {
        // mesmo IP da impressora (regra de sempre: o que ela devolve só diz ONDE nesse mesmo endereço)
        if (u.rfind("http://" + ip + ":", 0) != 0 && u.rfind("http://" + ip + "/", 0) != 0)
            continue;
        // vai direto numa linha "GET ... HTTP/1.1": nada de espaço, quebra de linha ou caractere de controle
        bool limpo = u.size() < 512;
        for (unsigned char c : u)
            if (!(std::isalnum(c) || std::string("-._~:/?&=%+").find(char(c)) != std::string::npos))
                limpo = false;
        if (limpo)
            return u;
    }
    return {};
}

std::string FilunaAnycubicLanAgent::tipo_do_video(const std::string& inicio)
{
    const auto fim = inicio.find("\r\n\r\n");
    if (inicio.compare(0, 5, "HTTP/") != 0 || fim == std::string::npos)
        return {};
    const std::string linha = inicio.substr(0, inicio.find("\r\n"));
    if (linha.find(" 200") == std::string::npos && linha.find(" 206") == std::string::npos)
        return {};
    std::string cab = inicio.substr(0, fim);
    std::transform(cab.begin(), cab.end(), cab.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    const std::string corpo = inicio.substr(fim + 4);
    if (corpo.size() >= 3) {
        if (corpo.compare(0, 3, "FLV") == 0)
            return "flv";
        if (static_cast<unsigned char>(corpo[0]) == 0xFF && static_cast<unsigned char>(corpo[1]) == 0xD8)
            return cab.find("multipart/x-mixed-replace") != std::string::npos ? "mjpeg" : "jpeg";
        // MJPEG: o corpo começa pela fronteira ("--boundary") e o cabeçalho diz multipart
        if (corpo.compare(0, 2, "--") == 0 && cab.find("multipart/x-mixed-replace") != std::string::npos)
            return "mjpeg";
        return {};
    }
    // sem bytes do corpo ainda: vale o tipo do cabeçalho
    if (cab.find("video/x-flv") != std::string::npos)
        return "flv";
    if (cab.find("multipart/x-mixed-replace") != std::string::npos)
        return "mjpeg";
    if (cab.find("image/jpeg") != std::string::npos)
        return "jpeg";
    return {};
}

std::string FilunaAnycubicLanAgent::motivo_sem_video(const std::string& inicio)
{
    if (inicio.empty())
        return "sem resposta";
    std::string linha = inicio.substr(0, inicio.find("\r\n"));
    if (linha.compare(0, 5, "HTTP/") != 0)
        linha = "resposta que não é HTTP";
    if (linha.size() > 60)
        linha = linha.substr(0, 60);
    std::string tipo = "sem Content-Type";
    const auto  fim  = inicio.find("\r\n\r\n");
    {
        std::string cab = inicio.substr(0, fim == std::string::npos ? inicio.size() : fim);
        std::string min = cab;
        std::transform(min.begin(), min.end(), min.begin(), [](unsigned char c) { return char(std::tolower(c)); });
        const auto p = min.find("\r\ncontent-type:");
        if (p != std::string::npos) {
            const auto ini = p + 15;
            tipo           = "Content-Type " + cab.substr(ini, cab.find("\r\n", ini) - ini);
            while (tipo.size() > 13 && tipo[13] == ' ')
                tipo.erase(13, 1);
            if (tipo.size() > 60)
                tipo = tipo.substr(0, 60);
        }
    }
    std::string bytes = "sem corpo";
    if (fim != std::string::npos && inicio.size() > fim + 4) {
        const std::string corpo = inicio.substr(fim + 4, 3);
        bytes = "primeiros bytes " + hex(reinterpret_cast<const unsigned char*>(corpo.data()), unsigned(corpo.size()));
    }
    return linha + "; " + tipo + "; " + bytes;
}

bool FilunaAnycubicLanAgent::testar_video(const std::string& ip, unsigned short porta, const std::string& caminho, std::string& tipo,
                                          std::string& motivo, int prazo_conexao_ms, std::string* inicio_out)
{
    tipo.clear();
    motivo.clear();
    std::string inicio;
    struct Copia { std::string& de; std::string* para; ~Copia() { if (para) *para = de; } } copia{inicio, inicio_out};
    try {
        net::io_context        ioc;
        net::ip::tcp::resolver res(ioc);
        beast::tcp_stream      s(ioc);
        s.expires_after(std::chrono::milliseconds(prazo_conexao_ms));
        beast::error_code cec;
        s.connect(res.resolve(ip, std::to_string(porta)), cec);
        if (cec) {
            motivo = cec == net::error::connection_refused ? "conexão recusada" :
                     cec == beast::error::timeout          ? "tempo esgotado" :
                                                             "falha de rede (" + cec.message() + ")";
            return false;
        }
        s.expires_after(std::chrono::seconds(4));
        const std::string get = "GET " + caminho + " HTTP/1.1\r\nHost: " + ip + ":" + std::to_string(porta) +
                                "\r\nAccept: */*\r\nConnection: close\r\n\r\n";
        net::write(s, net::buffer(get));
        char buf[4096];
        beast::error_code lec;
        while (inicio.size() < 64 * 1024) {
            const std::size_t n = s.read_some(net::buffer(buf), lec);
            if (n)
                inicio.append(buf, n);
            if (lec)
                break;
            const auto fim = inicio.find("\r\n\r\n");
            if (fim != std::string::npos && inicio.size() >= fim + 4 + 3)
                break;
        }
        beast::error_code ec;
        s.socket().shutdown(net::ip::tcp::socket::shutdown_both, ec);
        if (inicio.empty() && lec == beast::error::timeout) {
            motivo = "tempo esgotado";
            return false;
        }
    } catch (const std::exception&) {
        if (inicio.empty()) {
            motivo = "falha de rede";
            return false;
        }
    }
    tipo = tipo_do_video(inicio);
    if (tipo.empty())
        motivo = motivo_sem_video(inicio);
    return !tipo.empty();
}

std::string FilunaAnycubicLanAgent::camera_tipo()
{
    std::lock_guard<std::recursive_mutex> l(m_mutex);
    return m_camera_tipo;
}

// Guarda o endereço que a tela toca e o tipo verificado. O tipo também vai em ajustes.camera_tipo (o cartão já leva
// "ajustes" para a tela; pedido no FILUNA/MARCAS/anycubic.md para um campo próprio).
void FilunaAnycubicLanAgent::guardar_camera(const std::string& serie, const std::string& url, const std::string& tipo)
{
    json aj;
    {
        std::lock_guard<std::recursive_mutex> l(m_mutex);
        m_camera_tipo = tipo;
        aj            = json::parse(Filuna::ajustes(serie), nullptr, false);
    }
    if (!aj.is_object())
        aj = json::object();
    if (tipo.empty())
        aj.erase("camera_tipo");
    else
        aj["camera_tipo"] = tipo;
    Filuna::set_camera_url(serie, url);
    Filuna::set_ajustes(serie, aj.dump());
}

// Pede http://<ip>:<porta>/flv e lê só o começo (o vídeo não termina): é FLV?
bool FilunaAnycubicLanAgent::video_responde(const std::string& ip, unsigned short porta, std::string* como)
{
    try {
        net::io_context        ioc;
        net::ip::tcp::resolver res(ioc);
        beast::tcp_stream      s(ioc);
        s.expires_after(std::chrono::seconds(2));
        s.connect(res.resolve(ip, std::to_string(porta)));
        s.expires_after(std::chrono::seconds(4));
        const std::string get = "GET /flv HTTP/1.1\r\nHost: " + ip + ":" + std::to_string(porta) + "\r\nAccept: */*\r\nConnection: close\r\n\r\n";
        net::write(s, net::buffer(get));
        std::string inicio;
        char        buf[4096];
        while (inicio.size() < 64 * 1024) {
            const std::size_t n = s.read_some(net::buffer(buf));
            inicio.append(buf, n);
            const auto fim = inicio.find("\r\n\r\n");
            if (fim != std::string::npos && inicio.size() >= fim + 4 + 3)
                break;
        }
        beast::error_code ec;
        s.socket().shutdown(net::ip::tcp::socket::shutdown_both, ec);
        if (como)
            *como = descrever_flv(inicio);
        return resposta_e_flv(inicio);
    } catch (const std::exception&) {
        return false;
    }
}

// Filuna 2.5.117 (método do Anderson: muitos caminhos em paralelo, o que responder a gente mantém). Testa UM caminho de
// câmera (porta + caminho). Aceita vídeo FLV (como o 18088/flv de sempre) ou MJPEG (200 com multipart/image), que é o que a
// Kobra X e as Anycubic novas (base Klipper) usam. Não muda nada do que já funciona: 18088/flv continua sendo o primeiro.
bool FilunaAnycubicLanAgent::camera_responde(const std::string& ip, unsigned short porta, const std::string& caminho,
                                             bool espera_flv, std::string* como)
{
    try {
        net::io_context        ioc;
        net::ip::tcp::resolver res(ioc);
        beast::tcp_stream      s(ioc);
        s.expires_after(std::chrono::seconds(2));
        s.connect(res.resolve(ip, std::to_string(porta)));
        s.expires_after(std::chrono::seconds(4));
        const std::string get = "GET " + caminho + " HTTP/1.1\r\nHost: " + ip + ":" + std::to_string(porta) +
                                "\r\nAccept: */*\r\nConnection: close\r\n\r\n";
        net::write(s, net::buffer(get));
        std::string inicio;
        char        buf[4096];
        while (inicio.size() < 64 * 1024) {
            beast::error_code lec;
            const std::size_t n = s.read_some(net::buffer(buf), lec);
            if (n) inicio.append(buf, n);
            if (lec) break;
            const auto fim = inicio.find("\r\n\r\n");
            if (fim != std::string::npos && inicio.size() >= fim + 4 + 3)
                break;
        }
        beast::error_code ec;
        s.socket().shutdown(net::ip::tcp::socket::shutdown_both, ec);
        if (espera_flv) {
            if (como) *como = descrever_flv(inicio);
            return resposta_e_flv(inicio);
        }
        // MJPEG: 200 e um corpo de imagem (multipart/x-mixed-replace ou image/)
        const auto primeira_linha = inicio.substr(0, inicio.find("\r\n"));
        std::string cab = inicio;
        for (auto& c : cab) c = std::tolower(static_cast<unsigned char>(c));
        const bool ok = primeira_linha.find(" 200 ") != std::string::npos &&
                        (cab.find("multipart/x-mixed-replace") != std::string::npos || cab.find("image/") != std::string::npos);
        if (como) *como = ok ? "MJPEG" : "sem imagem";
        return ok;
    } catch (const std::exception&) {
        return false;
    }
}

void FilunaAnycubicLanAgent::sondar_camera(std::string ip, std::string serie)
{
    // 2.5.120 (Kobra X, decisão do dono de 21/12): a cada tentativa relê o endereço que a impressora informa (rtspUrl:
    // http://<ip>:18088/live/<código>, o código muda quando ela reinicia ou abre outra sessão) e testa esse primeiro,
    // depois os caminhos fixos. Verificado, guarda o tipo pelos primeiros bytes e fica só de olho: se a impressora
    // informar um endereço novo, verifica de novo. O código nunca vai para o registro (mascarar_url).
    struct Cand { unsigned short porta; std::string caminho; std::string url; bool informado; };
    static const std::pair<unsigned short, const char*> FIXOS[] = {
        {18088, "/flv"},                    // Kobra 2/3/S1 (HTTP-FLV) — o que já funciona
        {8080, "/?action=stream"},          // mjpg-streamer (Klipper)
        {80, "/webcam/?action=stream"},
        {4408, "/webcam/?action=stream"},
        {8554, "/?action=stream"},
    };
    int                                tentativa  = 0;
    bool                               verificado = false;
    std::map<std::string, std::string> ja_dito; // endereço (mascarado) -> último motivo registrado
    while (!m_sonda_parar) {
        for (int i = 0; i < 10 && !m_sonda_parar; ++i)
            std::this_thread::sleep_for(std::chrono::milliseconds(500));
        if (m_sonda_parar)
            return;
        std::string informado, ja_ok;
        {
            std::lock_guard<std::recursive_mutex> l(m_mutex);
            informado = video_informado(m_estado, ip);
            ja_ok     = m_camera_url_ok;
        }
        if (verificado) {
            if (informado.empty() || informado == ja_ok)
                continue;
            BOOST_LOG_TRIVIAL(info) << "FilunaAnycubicLanAgent: câmera: a impressora informou um endereço novo ("
                                    << mascarar_url(informado) << "); verificando";
            verificado = false;
            tentativa  = 0;
            ja_dito.clear();
        }
        if (tentativa >= 12)
            continue; // desistiu: só volta se a impressora informar um endereço novo
        ++tentativa;
        std::vector<Cand> lista;
        if (!informado.empty()) {
            unsigned short porta;
            std::string    caminho, consulta;
            partes_da_url(informado, 80, porta, caminho, consulta);
            lista.push_back({porta, caminho + (consulta.empty() ? std::string() : "?" + consulta), informado, true});
        }
        for (const auto& f : FIXOS) {
            const std::string url = "http://" + ip + ":" + std::to_string(f.first) + f.second;
            if (url != informado)
                lista.push_back({f.first, f.second, url, false});
        }
        bool porta_video_atende = false; // a porta 18088 respondeu HTTP (mesmo que sem vídeo)
        for (const Cand& c : lista) {
            if (m_sonda_parar)
                return;
            std::string tipo, motivo, inicio;
            if (testar_video(ip, c.porta, c.caminho, tipo, motivo, 2000, &inicio)) {
                BOOST_LOG_TRIVIAL(info) << "FilunaAnycubicLanAgent: câmera: respondeu em " << mascarar_url(c.url)
                                        << (c.informado ? " (endereço informado pela impressora)" : "") << " (tentativa " << tentativa
                                        << "; tipo " << tipo << (tipo == "flv" ? "; " + descrever_flv(inicio) : std::string()) << ")";
                {
                    std::lock_guard<std::recursive_mutex> l(m_mutex);
                    m_camera_url_ok = c.url;
                }
                m_video_ok = true;
                guardar_camera(serie, c.url, tipo);
                verificado = true;
                break;
            }
            if (c.porta == 18088 && motivo != "conexão recusada" && motivo != "tempo esgotado" && motivo.rfind("falha de rede", 0) != 0)
                porta_video_atende = true;
            // registra o informado e a porta 18088 (os outros caminhos são palpites e encheriam o registro); só quando muda
            if (c.informado || c.porta == 18088) {
                const std::string chave = mascarar_url(c.url);
                if (ja_dito[chave] != motivo) {
                    ja_dito[chave] = motivo;
                    BOOST_LOG_TRIVIAL(info) << "FilunaAnycubicLanAgent: câmera: sem vídeo em " << chave << " (tentativa " << tentativa
                                            << "): " << mascarar_url(motivo);
                }
            }
        }
        if (verificado)
            continue;
        if (tentativa % 2 == 0) {
            if (!porta_video_atende) {
                // porta do vídeo fechada: a captura não está aberta (startCapture esquecido depois de reinício, sessão
                // antiga presa, resposta que não chegou). Fecha e reabre.
                BOOST_LOG_TRIVIAL(info) << "FilunaAnycubicLanAgent: câmera sem vídeo (tentativa " << tentativa
                                        << "): porta do vídeo fechada, reabrindo a captura";
                pedir("video", "stopCapture", nullptr);
                std::this_thread::sleep_for(std::chrono::seconds(1));
                pedir("video", "startCapture", nullptr);
            } else {
                // A porta atende: a captura está aberta. Cada sessão nova da Kobra X vem com outro rtspUrl (fonte
                // pública: anycubic_ha_local, coordinator.py), então reabrir só troca o código: relê o endereço.
                BOOST_LOG_TRIVIAL(info) << "FilunaAnycubicLanAgent: câmera sem vídeo (tentativa " << tentativa
                                        << "): a porta do vídeo atende; relendo o endereço sem reabrir a captura";
            }
        }
        pedir("info", "query", nullptr); // releitura do endereço para a próxima tentativa
        if (tentativa == 12)
            BOOST_LOG_TRIVIAL(warning) << "FilunaAnycubicLanAgent: câmera: nenhum caminho respondeu depois de 12 tentativas";
    }
}

int FilunaAnycubicLanAgent::id_real_da_unidade(const json& e, int unidade)
{
    const json caixas = e.value("multiColorBox", json::object()).value("multi_color_box", json::array());
    int        posicao = -1;
    if (caixas.is_array())
        for (const auto& c : caixas) {
            ++posicao;
            if (!c.is_object())
                continue;
            const int bruto = c.contains("id") && c["id"].is_number() ? c["id"].get<int>() : 0;
            if ((bruto >= 0 ? bruto : posicao) == unidade)
                return bruto;
        }
    return unidade;
}

bool FilunaAnycubicLanAgent::aperto_de_mao(const std::string& ip, Sessao& s, std::string& erro)
{
    unsigned    status = 0;
    std::string corpo;
    if (!http_pedir(http::verb::get, ip, PORTA_INFO, "/info", "", {}, 4000, 8, status, corpo)) {
        erro = "A impressora não respondeu em " + ip + ". Confira se ela está ligada, na mesma rede e com o Modo LAN ativo.";
        return false;
    }
    json info = json::parse(corpo, nullptr, false);
    if (status != 200 || !info.is_object()) {
        erro = "O endereço " + ip + " respondeu, mas não como uma impressora Anycubic.";
        return false;
    }
    if (info.value("ctrlType", std::string()) == "cloud") {
        erro = "A impressora está em modo nuvem. Ative o Modo LAN na tela dela: Configurações → Rede → Modo LAN.";
        return false;
    }
    const std::string token = info.contains("token") && info["token"].is_string() ? info["token"].get<std::string>() : std::string();
    const std::string ctrl  = info.contains("ctrlInfoUrl") && info["ctrlInfoUrl"].is_string() ? info["ctrlInfoUrl"].get<std::string>() : std::string();
    if (token.size() < 32 || ctrl.empty() || !info.contains("modelId") || !info.contains("cn") || !info["cn"].is_string()) {
        erro = "Esta impressora não usa o aperto de mão do Modo LAN que o Filuna conhece (linha Kobra 3 / S1).";
        return false;
    }
    s.model_id = info["modelId"].is_string() ? info["modelId"].get<std::string>() : std::to_string(info["modelId"].get<long long>());
    s.serie    = info["cn"].get<std::string>();
    s.modelo   = info.value("modelName", std::string("Anycubic"));
    const long long   ts    = agora_ms();
    const std::string nonce = aleatorio(6, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789");
    const std::string did   = aleatorio(32, "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789");
    unsigned short    porta;
    std::string       caminho, consulta;
    partes_da_url(ctrl, PORTA_INFO, porta, caminho, consulta);
    const std::string q = (consulta.empty() ? std::string() : consulta + "&") + "ts=" + std::to_string(ts) + "&nonce=" + nonce +
                          "&sign=" + sign(token, ts, nonce) + "&did=" + did;
    if (!http_pedir(http::verb::post, ip, porta, caminho + "?" + q, "", {}, 4000, 10, status, corpo)) {
        erro = "A impressora não respondeu ao pedido de controle local.";
        return false;
    }
    json r = json::parse(corpo, nullptr, false);
    if (!r.is_object() || !r.contains("code") || !r["code"].is_number() || r["code"].get<int>() != 200 || !r.contains("data") ||
        !r["data"].is_object() || !r["data"].contains("info") || !r["data"]["info"].is_string() || !r["data"].contains("token") ||
        !r["data"]["token"].is_string()) {
        erro = "A impressora recusou o controle local" +
               (r.is_object() && r.contains("message") && r["message"].is_string() ? ": " + r["message"].get<std::string>() : std::string(".")) ;
        return false;
    }
    const std::string claro = decrypt_ctrl(r["data"]["info"].get<std::string>(), token, r["data"]["token"].get<std::string>());
    json              d     = json::parse(claro, nullptr, false);
    if (!d.is_object() || !d.contains("broker") || !d["broker"].is_string() || !d.contains("username") || !d.contains("password") ||
        !d.contains("deviceId")) {
        erro = "Não foi possível ler as credenciais locais da impressora.";
        return false;
    }
    unsigned short porta_broker;
    std::string    c2, q2;
    partes_da_url(d["broker"].get<std::string>(), 9883, porta_broker, c2, q2);
    s.broker_host = ip;
    s.broker_port = porta_broker;
    s.usuario     = d["username"].is_string() ? d["username"].get<std::string>() : std::string();
    s.senha       = d["password"].is_string() ? d["password"].get<std::string>() : std::string();
    s.device_id   = d["deviceId"].is_string() ? d["deviceId"].get<std::string>() : std::string();
    if (s.usuario.empty() || s.device_id.empty()) {
        erro = "Credenciais locais da impressora incompletas.";
        return false;
    }
    return true;
}

bool FilunaAnycubicLanAgent::pedir(const std::string& tipo, const std::string& acao, const json& dados)
{
    std::lock_guard<std::recursive_mutex> l(m_mutex);
    if (!m_mqtt || !m_mqtt->connected())
        return false;
    json r{{"type", tipo}, {"action", acao}, {"timestamp", agora_ms()}, {"msgid", aleatorio(32, "0123456789abcdef")}, {"data", dados}};
    return m_mqtt->publish(std::string(PREFIXO) + "/web/printer/" + m_s.model_id + "/" + m_s.device_id + "/" + tipo, r.dump());
}

void FilunaAnycubicLanAgent::on_mqtt(const std::string& topic, const std::string& payload)
{
    // .../<tipo>/report
    const std::string fim = "/report";
    if (topic.size() <= fim.size() || topic.compare(topic.size() - fim.size(), fim.size(), fim) != 0)
        return;
    const std::string semfim = topic.substr(0, topic.size() - fim.size());
    const auto        barra  = semfim.rfind('/');
    if (barra == std::string::npos)
        return;
    const std::string tipo = semfim.substr(barra + 1);
    json              j    = json::parse(payload, nullptr, false);
    {
        // A unidade de cores (ACE) só avisa sozinha em parte das trocas: sem perguntar de tempos em tempos, um
        // carretel trocado ou retirado continuava na tela como estava ao conectar. Pergunta a cada 15 s.
        bool perguntar = false;
        {
            std::lock_guard<std::recursive_mutex> l(m_mutex);
            const auto agora = std::chrono::steady_clock::now();
            if (agora - m_ultima_caixa > std::chrono::seconds(15)) {
                m_ultima_caixa = agora;
                perguntar      = true;
            }
        }
        if (perguntar)
            pedir("multiColorBox", "getInfo", nullptr);
    }
    if (j.is_object() && tipo == "video") {
        // {"state":"initSuccess","code":200}: o vídeo ao vivo fica em http://<ip>:18088/flv (HTTP-FLV, H.264)
        const std::string st = j.value("state", std::string());
        std::string ip, serie;
        {
            std::lock_guard<std::recursive_mutex> l(m_mutex);
            ip = m_ip, serie = m_s.serie;
        }
        BOOST_LOG_TRIVIAL(info) << "FilunaAnycubicLanAgent: câmera: " << st << " " << mascarar_url(payload.substr(0, 300));
        // Kobra X: a resposta ao startCapture traz o endereço da sessão (urls.rtspUrl, com código). Guarda para a sonda
        // e para escolher o endereço abaixo (video_informado: só http:// no mesmo IP, usado como veio).
        std::string informado, verificado, tipo_ok;
        {
            std::lock_guard<std::recursive_mutex> l(m_mutex);
            json& v = m_estado["video"];
            if (!v.is_object())
                v = json::object();
            if (j.contains("data") && j["data"].is_object())
                v.merge_patch(j["data"]);
            if (j.contains("urls") && j["urls"].is_object())
                v["urls"] = j["urls"];
            informado = video_informado(m_estado, ip);
            verificado = m_camera_url_ok;
            tipo_ok    = m_camera_tipo;
        }
        // a impressora pode dizer onde está o vídeo (data.url); só vale no mesmo endereço da impressora
        std::string url;
        if (j.contains("data") && j["data"].is_object())
            for (const char* k : {"url", "flv_url", "stream_url"})
                if (j["data"].contains(k) && j["data"][k].is_string()) {
                    const std::string u = j["data"][k].get<std::string>();
                    if (!ip.empty() && u.rfind("http://" + ip + ":", 0) == 0)
                        url = u;
                }
        const bool abriu = st == "initSuccess" || st == "pushStarted" || st == "startSuccess" || st == "success" ||
                           (j.contains("code") && j["code"].is_number() && j["code"].get<int>() == 200 && j.value("action", std::string()) == "startCapture");
        if (abriu && !ip.empty()) {
            m_video_ok = true;
            // ordem: o endereço informado (rtspUrl), o data.url, o que a sonda já verificou, e o /flv de sempre
            const std::string alvo = !informado.empty() ? informado :
                                     !url.empty()       ? url :
                                     !verificado.empty() ? verificado :
                                                           "http://" + ip + ":18088/flv";
            // tipo só quando é o endereço verificado; endereço novo fica sem tipo até a sonda conferir os bytes
            guardar_camera(serie, alvo, alvo == verificado ? tipo_ok : std::string());
        } else if (st == "pushStopped") {
            m_video_ok = false;
            guardar_camera(serie, std::string(), std::string());
        }
        return;
    }
    // Erro informado pela impressora (filamento rompido, falha de aquecimento…): guarda o texto para a tela e os alertas
    if (j.is_object() && tipo == "print" && j.contains("code") && j["code"].is_number()) {
        const int         cod = j["code"].get<int>();
        const std::string est = j.value("state", std::string());
        std::string       serie_;
        {
            std::lock_guard<std::recursive_mutex> l(m_mutex);
            serie_ = m_s.serie;
        }
        static const std::map<int, const char*> ERROS = {
            {10107, "Filamento rompido ou acabou"}, {10402, "Filamento rompido ou acabou: coloque um novo"}, {11518, "Filamento preso"},
            {10105, "A impressora não conseguiu baixar o arquivo"}, {10113, "O arquivo chegou corrompido"}, {10115, "A impressora não entendeu o arquivo"},
            {10116, "Arquivo de fatiamento com defeito"}, {10118, "Falha ao zerar o eixo X"}, {10119, "Falha ao zerar o eixo Y"},
            {10120, "Falha ao zerar o eixo Z"}, {10121, "Aquecimento da mesa com defeito"}, {10122, "Aquecimento do bico com defeito"},
            {10133, "O arquivo não tem os comandos necessários"}};
        const auto it = ERROS.find(cod);
        if (it != ERROS.end() || est == "failed")
            Filuna::set_erro(serie_, (it != ERROS.end() ? std::string(it->second) : "A impressora informou uma falha") + " (código " + std::to_string(cod) + ")");
        else if (est == "printing" || est == "preheating")
            Filuna::set_erro(serie_, std::string());
    }
    if (j.is_object() && tipo == "print" && j.contains("state") && j["state"].is_string() &&
        (!j.contains("data") || !j["data"].is_object())) {
        // confirmação sem dados (ex.: {"action":"start","state":"printing","code":200}): já muda o estado na tela
        json retrato_estado;
        {
            std::lock_guard<std::recursive_mutex> l(m_mutex);
            m_estado["print_estado"] = j["state"];
            retrato_estado           = m_estado;
        }
        dispatch(to_push_status(retrato_estado).dump());
        return;
    }
    if (j.is_object() && tipo == "axis") {
        // fim do zerar X/Y: agora zera o Z (a impressora não zera os três de uma vez)
        const std::string st = j.value("state", std::string());
        bool              z  = false;
        if (j.value("action", std::string()) == "move" && (st == "done" || st == "failed")) {
            std::lock_guard<std::recursive_mutex> l(m_mutex);
            z = st == "done" && m_estado.value("zerar_z_depois", false);
            m_estado["zerar_z_depois"] = false;
        }
        if (z)
            pedir("axis", "move", json{{"axis", 3}, {"move_type", 2}, {"distance", 0}});
        return;
    }
    if (j.is_object() && tipo == "file") {
        // lista de arquivos guardados na impressora (file/listLocal): mais novos primeiro
        const json& fd = j.contains("data") ? j["data"] : json();
        json        reg = json::array();
        if (fd.is_array())
            reg = fd;
        else if (fd.is_object())
            for (const char* k : {"records", "files", "list", "file_list"})
                if (fd.contains(k) && fd[k].is_array()) {
                    reg = fd[k];
                    break;
                }
        std::vector<std::pair<double, json>> itens;
        for (const auto& r : reg) {
            if (!r.is_object() || (r.contains("is_dir") && r["is_dir"].is_boolean() && r["is_dir"].get<bool>()))
                continue;
            std::string nome = r.value("filename", std::string());
            if (nome.empty())
                nome = r.value("name", std::string());
            if (nome.empty())
                continue;
            double quando = 0;
            for (const char* k : {"timestamp", "time", "create_time", "mtime"})
                if (quando == 0 && r.contains(k) && r[k].is_number())
                    quando = r[k].get<double>();
            itens.emplace_back(quando, json{{"nome", nome}, {"impresso_em", quando}, {"vezes", 0}, {"tempo_s", 0}});
        }
        std::stable_sort(itens.begin(), itens.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
        json lista = json::array();
        for (auto& it : itens)
            lista.push_back(it.second);
        std::string serie_;
        {
            std::lock_guard<std::recursive_mutex> l(m_mutex);
            serie_ = m_s.serie;
        }
        if (!lista.empty())
            Filuna::set_arquivos(serie_, lista.dump());
        BOOST_LOG_TRIVIAL(info) << "FilunaAnycubicLanAgent: lista de arquivos com " << lista.size() << " item(ns), código "
                                << (j.contains("code") && j["code"].is_number() ? j["code"].get<int>() : 0);
        return;
    }
    if (!j.is_object() || !j.contains("data") || !j["data"].is_object())
        return;
    const json& d = j["data"];
    json        retrato;
    if (tipo == "video")
        return; // tratado antes (data pode ser nulo)
    {
        std::lock_guard<std::recursive_mutex> l(m_mutex);
        if (tipo == "multiColorBox") {
            // relatórios parciais: mescla por (id da caixa, índice do slot)
            json& guardado = m_estado["multiColorBox"];
            if (!guardado.is_object())
                guardado = json::object();
            json& caixas = guardado["multi_color_box"];
            if (!caixas.is_array())
                caixas = json::array();
            for (const auto& nova : d.value("multi_color_box", json::array())) {
                if (!nova.is_object())
                    continue;
                const int id   = nova.contains("id") && nova["id"].is_number() ? nova["id"].get<int>() : 0;
                json*     alvo = nullptr;
                for (auto& c : caixas)
                    if (c.is_object() && c.value("id", 0) == id)
                        alvo = &c;
                if (alvo == nullptr) {
                    caixas.push_back(json{{"id", id}, {"slots", json::array()}});
                    alvo = &caixas.back();
                }
                for (auto it = nova.begin(); it != nova.end(); ++it)
                    if (it.key() != "slots" && !it.value().is_null())
                        (*alvo)[it.key()] = it.value();
                json& slots = (*alvo)["slots"];
                if (!slots.is_array())
                    slots = json::array();
                for (const auto& ns : nova.value("slots", json::array())) {
                    if (!ns.is_object())
                        continue;
                    const int idx = ns.contains("index") && ns["index"].is_number() ? ns["index"].get<int>() : 0;
                    bool      achou = false;
                    for (auto& s : slots)
                        if (s.is_object() && s.value("index", -1) == idx) {
                            s     = ns;
                            achou = true;
                        }
                    if (!achou)
                        slots.push_back(ns);
                }
            }
            {
                std::string r;
                for (const auto& c : caixas)
                    for (const auto& sl : c.value("slots", json::array()))
                        if (sl.is_object())
                            r += " [" + std::to_string(sl.value("index", -1)) + ": situação " +
                                 (sl.contains("status") && sl["status"].is_number() ? std::to_string(sl["status"].get<int>()) : std::string("?")) +
                                 ", tipo '" + sl.value("type", std::string()) + "']";
                if (r != m_caixa_log) {
                    m_caixa_log = r;
                    BOOST_LOG_TRIVIAL(info) << "FilunaAnycubicLanAgent: entradas da unidade de cores:" << r;
                }
            }
        } else if (tipo == "info" || tipo == "tempature" || tipo == "fan" || tipo == "light") {
            if (!m_estado[tipo].is_object())
                m_estado[tipo] = json::object();
            m_estado[tipo].merge_patch(d);
            // a luz que existe nesta impressora (Kobra 3 e S1: tipo 2; outro modelo pode informar outro): o comando
            // usa o mesmo tipo, senão ela ignora o "ligar"
            if (tipo == "light") {
                int lt = -1;
                if (d.contains("lights") && d["lights"].is_array() && !d["lights"].empty() && d["lights"][0].is_object() &&
                    d["lights"][0].contains("type") && d["lights"][0]["type"].is_number())
                    lt = d["lights"][0]["type"].get<int>();
                else if (d.contains("type") && d["type"].is_number())
                    lt = d["type"].get<int>();
                if (lt >= 0 && lt != m_luz_tipo) {
                    m_luz_tipo = lt;
                    BOOST_LOG_TRIVIAL(info) << "FilunaAnycubicLanAgent: luz da impressora é do tipo " << lt << ": " << d.dump().substr(0, 300);
                }
            }
        } else if (tipo == "print") {
            // O estado do trabalho vem no próprio relatório "print" ("state": preheating, printing, paused,
            // finished, stoped, failed…). O relatório "info" quase não é reenviado durante a impressão, então
            // sem isto a impressora continuava "livre" na tela enquanto imprimia.
            if (j.contains("state") && j["state"].is_string())
                m_estado["print_estado"] = j["state"];
            if (d.contains("progress")) // três formatos no mesmo tópico: só o de progresso interessa
                m_estado["print"] = d;
        } else {
            return;
        }
        retrato = m_estado;
    }
    {
        // ventiladores e velocidade como a impressora informa ("info" traz tudo; "fan" traz só os ventiladores)
        json aj = json::object();
        const json inf = retrato.value("info", json::object()), fan = retrato.value("fan", json::object());
        const std::pair<const char*, const char*> CH[] = {{"fan_speed_pct", "ventilador"}, {"aux_fan_speed_pct", "ventilador_aux"},
                                                          {"box_fan_level", "ventilador_caixa"}, {"print_speed_mode", "velocidade"}};
        for (const auto& c : CH) {
            if (fan.contains(c.first) && fan[c.first].is_number())
                aj[c.second] = fan[c.first].get<int>();
            else if (inf.contains(c.first) && inf[c.first].is_number())
                aj[c.second] = inf[c.first].get<int>();
        }
        std::string serie_aj;
        {
            std::lock_guard<std::recursive_mutex> l(m_mutex);
            serie_aj = m_s.serie;
            if (!m_camera_tipo.empty())
                aj["camera_tipo"] = m_camera_tipo; // tipo do vídeo verificado (guardar_camera)
        }
        if (!aj.empty())
            Filuna::set_ajustes(serie_aj, aj.dump());
    }
    // Raio X: relatórios do Modo LAN juntos (info, print, ACE, ventiladores). Só lido pelo Raio X, que manda ao site:
    // sai sem o código do vídeo (/live/<token>), sem o código do envio (?s=) e sem IP (info.urls).
    Filuna::set_bruto(m_s.serie, mascarar_url(retrato.dump()));
    dispatch(to_push_status(retrato).dump());
}

void FilunaAnycubicLanAgent::dispatch(const std::string& payload)
{
    OnMessageFn   local, cloud;
    QueueOnMainFn q;
    std::string   dev;
    {
        std::lock_guard<std::recursive_mutex> l(m_mutex);
        local = m_on_local_message;
        cloud = m_on_message;
        q     = m_queue_on_main;
        dev   = m_s.serie;
    }
    auto call = [local, cloud, dev, payload] {
        if (local)
            local(dev, payload);
        else if (cloud)
            cloud(dev, payload);
    };
    q ? q(call) : call();
}

void FilunaAnycubicLanAgent::dispatch_connect(int state, const std::string& msg)
{
    OnLocalConnectedFn fn;
    QueueOnMainFn      q;
    std::string        dev;
    {
        std::lock_guard<std::recursive_mutex> l(m_mutex);
        fn  = m_on_local_connect;
        q   = m_queue_on_main;
        dev = m_s.serie;
    }
    if (!fn)
        return;
    auto call = [fn, state, dev, msg] { fn(state, dev, msg); };
    q ? q(call) : call();
}

int FilunaAnycubicLanAgent::send_message(std::string dev_id, std::string json_str, int qos, int flag)
{
    return send_message_to_printer(std::move(dev_id), std::move(json_str), qos, flag);
}

void FilunaAnycubicLanAgent::fim_da_conexao()
{
    {
        std::lock_guard<std::mutex> l(m_conexao_mx);
        m_conectando = false;
    }
    m_conexao_cv.notify_all();
}

// Antes de um controle: a conexão aberta é desta impressora? Se o aperto de mão ainda está em andamento, espera ele
// terminar (no máximo m_espera_conexao_ms). Registra o motivo quando não dá (sem IP nem código).
bool FilunaAnycubicLanAgent::pronta_para(const std::string& dev_id, const char* controle)
{
    std::string serie;
    {
        std::lock_guard<std::recursive_mutex> l(m_mutex);
        serie = m_s.serie;
    }
    if (!dev_id.empty() && !serie.empty() && dev_id != serie) {
        // a conexão deste agente é de outra impressora (troca de impressora ainda na fila): não manda para a errada
        BOOST_LOG_TRIVIAL(warning) << "FilunaAnycubicLanAgent: controle " << controle << " recusado: a conexão aberta é de outra impressora";
        return false;
    }
    auto conectada = [this] {
        std::lock_guard<std::recursive_mutex> l(m_mutex);
        return m_mqtt && m_mqtt->connected();
    };
    if (conectada())
        return true;
    if (m_conectando) {
        const auto inicio = std::chrono::steady_clock::now();
        {
            std::unique_lock<std::mutex> l(m_conexao_mx);
            m_conexao_cv.wait_for(l, std::chrono::milliseconds(int(m_espera_conexao_ms)), [this] { return !m_conectando.load(); });
        }
        if (conectada()) {
            BOOST_LOG_TRIVIAL(info) << "FilunaAnycubicLanAgent: controle " << controle << " esperou a conexão terminar ("
                                    << std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - inicio).count()
                                    << " ms)";
            return true;
        }
    }
    std::string motivo;
    {
        std::lock_guard<std::recursive_mutex> l(m_mutex);
        motivo = m_motivo_queda;
    }
    BOOST_LOG_TRIVIAL(warning) << "FilunaAnycubicLanAgent: controle " << controle << " sem conexão com a impressora ("
                               << (m_conectando ? std::string("ainda conectando") :
                                   motivo.empty() ? std::string("não conectada") : "conexão perdida: " + motivo)
                               << ")";
    return false;
}

int FilunaAnycubicLanAgent::connect_printer(const PrinterConnectionParams& p)
{
    disconnect_printer();
    {
        std::lock_guard<std::mutex> l(m_conexao_mx);
        m_conectando = true;
    }
    // Avisa quem espera (pronta_para) só no FIM, depois das consultas e da pausa de 1 s da câmera: assim a resposta do
    // light/query já chegou e a luz sai com o tipo que a impressora informou (Kobra X/Kobra 3: 3), não o 2 de reserva.
    struct Fim { FilunaAnycubicLanAgent* a; ~Fim() { a->fim_da_conexao(); } } fim{this};
    std::string ip = p.host;
    {
        std::lock_guard<std::recursive_mutex> l(m_mutex);
        if (ip.empty() && !p.dev_id.empty()) {
            auto it = m_seen.find(p.dev_id);
            if (it != m_seen.end())
                ip = json::parse(it->second, nullptr, false).value("dev_ip", std::string());
        }
        m_estado = json::object();
        m_s      = Sessao();
        m_s.serie = p.dev_id; // para os avisos de falha chegarem na impressora certa
        m_ip     = ip;
        m_motivo_queda.clear();
        m_camera_url_ok.clear();
        m_camera_tipo.clear();
    }
    if (ip.empty()) {
        dispatch_connect(ConnectStatusFailed, "Informe o IP da impressora.");
        return BAMBU_NETWORK_ERR_CONNECT_FAILED;
    }
    Sessao      s;
    std::string erro;
    if (!aperto_de_mao(ip, s, erro)) {
        std::string reg = erro; // a mensagem da tela leva o IP; o registro não
        for (std::size_t q = reg.find(ip); !ip.empty() && q != std::string::npos; q = reg.find(ip, q))
            reg.replace(q, ip.size(), "<ip>");
        BOOST_LOG_TRIVIAL(error) << "FilunaAnycubicLanAgent: " << reg;
        dispatch_connect(ConnectStatusFailed, erro);
        return BAMBU_NETWORK_ERR_CONNECT_FAILED;
    }
    if (!p.dev_id.empty())
        s.serie = p.dev_id; // o DeviceManager conhece a impressora por este id
    Filuna::MqttClient::Options o;
    o.host        = ip;
    o.port        = s.broker_port;
    o.tls         = true;
    o.verify_peer = false; // certificado próprio da impressora
    o.client_id   = m_client_id;
    o.username    = s.usuario;
    o.password    = s.senha;
    o.keepalive   = std::chrono::seconds(30);
    auto              c    = std::make_unique<Filuna::MqttClient>();
    const std::string base = std::string(PREFIXO) + "/printer/public/" + s.model_id + "/" + s.device_id;
    const bool        ok   = c->connect(o, {base + "/#"}, [this](const std::string& t, const std::string& pl) { on_mqtt(t, pl); },
                                        [this](const std::string& why) {
                                            {
                                                std::lock_guard<std::recursive_mutex> l(m_mutex);
                                                m_motivo_queda = why;
                                            }
                                            BOOST_LOG_TRIVIAL(warning) << "FilunaAnycubicLanAgent: conexão local caiu: " << why;
                                            dispatch_connect(ConnectStatusLost, why);
                                        }, erro);
    if (!ok) {
        BOOST_LOG_TRIVIAL(error) << "FilunaAnycubicLanAgent: MQTT na porta " << s.broker_port << " falhou: " << erro;
        {
            std::lock_guard<std::recursive_mutex> l(m_mutex);
            m_s = s;
        }
        dispatch_connect(ConnectStatusFailed, "A impressora recusou a conexão local (" + erro + ").");
        return BAMBU_NETWORK_ERR_CONNECT_FAILED;
    }
    {
        std::lock_guard<std::recursive_mutex> l(m_mutex);
        m_s    = s;
        m_mqtt = std::move(c);
        if (m_selected.empty())
            m_selected = s.serie;
    }
    BOOST_LOG_TRIVIAL(info) << "FilunaAnycubicLanAgent: conectado a " << s.modelo << " (modelId " << s.model_id << ")";
    pedir("info", "query", nullptr);
    pedir("tempature", "query", nullptr);
    pedir("multiColorBox", "getInfo", nullptr); // "query" não devolve a caixa; "getInfo" devolve
    pedir("light", "query", nullptr);           // estado real da luz
    pedir("fan", "query", nullptr);             // estado real dos ventiladores
    // Câmera: "video/startCapture" abre http://<ip>:18088/flv (HTTP-FLV); a tela toca pelo repasse local. A Kobra X
    // ignora o startCapture quando a sessão de vídeo anterior não foi fechada (reconexão, programa fechado no meio):
    // fecha antes, espera 1 s e abre, como o AnycubicSlicerNext.
    m_video_ok = false;
    pedir("video", "stopCapture", nullptr);
    std::this_thread::sleep_for(std::chrono::seconds(1));
    pedir("video", "startCapture", nullptr);
    m_video_parado = false;
    {
        if (m_sonda.joinable()) {
            m_sonda_parar = true;
            m_sonda.join();
        }
        m_sonda_parar = false;
        m_sonda       = std::thread(&FilunaAnycubicLanAgent::sondar_camera, this, ip, s.serie);
    }
    dispatch_connect(ConnectStatusOk, "");
    if (m_on_connected)
        m_on_connected(base + "/info/report");
    return BAMBU_NETWORK_SUCCESS;
}

int FilunaAnycubicLanAgent::disconnect_printer()
{
    m_sonda_parar = true;
    if (m_sonda.joinable() && m_sonda.get_id() != std::this_thread::get_id())
        m_sonda.join();
    std::unique_ptr<Filuna::MqttClient> c;
    {
        std::lock_guard<std::recursive_mutex> l(m_mutex);
        c = std::move(m_mqtt);
    }
    if (c)
        c->close();
    return BAMBU_NETWORK_SUCCESS;
}

int FilunaAnycubicLanAgent::send_message_to_printer(std::string dev_id, std::string json_str, int, int)
{
    json cmd = json::parse(json_str, nullptr, false);
    if (!cmd.is_object())
        return BAMBU_NETWORK_ERR_INVALID_HANDLE;
    // Controles do Filuna ({"filuna": {...}}) -> print/update e light/control do Modo LAN
    if (cmd.contains("filuna") && cmd["filuna"].is_object()) {
        const json&       f  = cmd["filuna"];
        const std::string fc = f.value("command", std::string());
        if (!pronta_para(dev_id, fc.c_str()))
            return BAMBU_NETWORK_ERR_CONNECT_FAILED;
        const char*       chave = fc == "bico" ? "target_nozzle_temp" : fc == "mesa" ? "target_hotbed_temp" :
                                  fc == "ventilador" ? "fan_speed_pct" : fc == "ventilador_aux" ? "aux_fan_speed_pct" :
                                  fc == "ventilador_caixa" ? "box_fan_level" : fc == "velocidade" ? "print_speed_mode" : nullptr;
        bool feito = false;
        // Com a impressora parada, print/update é ignorado: o aquecimento vai por tempature/set e os ventiladores
        // por fan/setSpeed (os mesmos pedidos que o programa da marca faz no pré-aquecimento).
        bool imprimindo = false;
        {
            std::lock_guard<std::recursive_mutex> l(m_mutex);
            const std::string pe = m_estado.value("print_estado", std::string());
            static const char* const ATIVOS[] = {"preheating", "auto_leveling", "vibrating", "flow_calibrating", "printing", "resuming",
                                                 "resumed", "updated", "pausing", "paused", "downloading", "checking"};
            for (const char* a : ATIVOS)
                if (pe == a)
                    imprimindo = true;
        }
        if (chave != nullptr) {
            int v = f.value("valor", 0);
            if (fc == "velocidade")
                v = std::max(1, std::min(3, v)); // 1 silencioso, 2 padrão, 3 esportivo
            if (imprimindo || fc == "velocidade")
                feito = pedir("print", "update", json{{"taskid", "-1"}, {"settings", {{chave, v}}}});
            else if (fc == "bico" || fc == "mesa")
                feito = pedir("tempature", "set", json{{"type", fc == "bico" ? 0 : 1}, {"target_nozzle_temp", fc == "bico" ? v : 0},
                                                       {"target_hotbed_temp", fc == "mesa" ? v : 0}});
            else
                feito = pedir("fan", "setSpeed", json{{chave, v}});
            pedir("tempature", "query", nullptr);
            pedir("fan", "query", nullptr);
        } else if (fc == "home" || fc == "mover") {
            if (imprimindo)
                return BAMBU_NETWORK_ERR_INVALID_HANDLE; // eixos não se mexem durante a impressão
            if (fc == "home") {
                // eixo 4 zera X e Y; o Z é zerado depois, quando a impressora avisa que terminou o X/Y
                const std::string e = f.value("eixos", std::string("xyz"));
                const bool xy = e.find('x') != std::string::npos || e.find('y') != std::string::npos;
                const bool z  = e.find('z') != std::string::npos;
                {
                    std::lock_guard<std::recursive_mutex> l(m_mutex);
                    m_estado["zerar_z_depois"] = xy && z;
                }
                feito = pedir("axis", "move", json{{"axis", xy ? 4 : 3}, {"move_type", 2}, {"distance", 0}});
            } else {
                const std::string e = f.value("eixo", std::string("x"));
                const double      d = f.value("distancia", 0.0);
                feito = pedir("axis", "move", json{{"axis", e == "x" ? 1 : e == "y" ? 2 : 3}, {"move_type", d < 0 ? 0 : 1},
                                                   {"distance", std::max(1, int(std::abs(d) + 0.5))}});
            }
        } else if (fc == "carregar" || fc == "descarregar") {
            if (imprimindo)
                return BAMBU_NETWORK_ERR_INVALID_HANDLE;
            // unidade de cores: multiColorBox/feedFilament (tipo 1 carrega a entrada pedida, tipo 2 recolhe o que está no bico)
            const bool car = fc == "carregar";
            int        id_caixa;
            {
                std::lock_guard<std::recursive_mutex> l(m_mutex);
                id_caixa = id_real_da_unidade(m_estado, f.value("unidade", 0));
            }
            feito = pedir("multiColorBox", "feedFilament",
                          json{{"multi_color_box", json::array({json{{"id", id_caixa},
                                                                     {"feed_status", {{"slot_index", car ? f.value("slot", 0) : -1}, {"type", car ? 1 : 2}}}}})}});
            pedir("multiColorBox", "getInfo", nullptr);
        } else if (fc == "arquivos") {
            // sem page_num/page_size a impressora recusa (código 10112)
            feito = pedir("file", "listLocal", json{{"path", "/"}, {"page_num", 1}, {"page_size", 20}});
        } else if (fc == "luz") {
            const bool on = f.value("ligar", false);
            feito = pedir("light", "control", json{{"type", tipo_da_luz()}, {"status", on ? 1 : 0}, {"brightness", on ? 100 : 0}});
        } else if (fc == "secar") {
            // secagem na unidade de cores (ACE): multiColorBox/setDry, formato capturado ao vivo na referência
            int id;
            {
                std::lock_guard<std::recursive_mutex> l(m_mutex);
                id = id_real_da_unidade(m_estado, f.value("unidade", 0));
            }
            const bool on = f.value("ligar", false);
            json       st = on ? json{{"status", 1}, {"target_temp", f.value("temperatura", 45)}, {"duration", f.value("minutos", 240)}} :
                                 json{{"status", 0}};
            feito = pedir("multiColorBox", "setDry", json{{"multi_color_box", json::array({json{{"id", id}, {"drying_status", st}}})}});
            pedir("multiColorBox", "getInfo", nullptr);
        } else
            return BAMBU_NETWORK_ERR_INVALID_HANDLE;
        BOOST_LOG_TRIVIAL(info) << "FilunaAnycubicLanAgent: controle " << fc << (feito ? " enviado" : " falhou");
        return feito ? BAMBU_NETWORK_SUCCESS : BAMBU_NETWORK_ERR_CONNECT_FAILED;
    }
    // Painel da impressora (aba Dispositivo do Orca): chega no formato da Bambu. Antes era ignorado em silêncio e
    // luz, carregar e descarregar filamento não faziam nada na Kobra.
    {
        bool imprimindo_painel = false;
        {
            std::lock_guard<std::recursive_mutex> l(m_mutex);
            const std::string pe = m_estado.value("print_estado", std::string());
            imprimindo_painel = pe == "printing" || pe == "preheating" || pe == "paused" || pe == "pausing" || pe == "resuming" ||
                                pe == "resumed" || pe == "auto_leveling" || pe == "downloading" || pe == "checking";
        }
        // luz: ledctrl da luz da câmara (a segunda luz da Bambu não existe aqui)
        if (cmd.contains("system") && cmd["system"].is_object() && cmd["system"].value("command", std::string()) == "ledctrl") {
            const json& s = cmd["system"];
            if (s.value("led_node", std::string()) != "chamber_light")
                return BAMBU_NETWORK_SUCCESS;
            const bool on = s.value("led_mode", std::string()) != "off";
            if (!pronta_para(dev_id, "luz (painel)"))
                return BAMBU_NETWORK_ERR_CONNECT_FAILED;
            const bool ok = pedir("light", "control", json{{"type", tipo_da_luz()}, {"status", on ? 1 : 0}, {"brightness", on ? 100 : 0}});
            BOOST_LOG_TRIVIAL(info) << "FilunaAnycubicLanAgent: painel luz " << (on ? "ligar" : "desligar") << (ok ? " enviado" : " falhou");
            return ok ? BAMBU_NETWORK_SUCCESS : BAMBU_NETWORK_ERR_CONNECT_FAILED;
        }
        if (cmd.contains("print") && cmd["print"].is_object()) {
            const json&       pr = cmd["print"];
            const std::string pc = pr.value("command", std::string());
            // filamento: carregar a entrada escolhida ou descarregar o que está no bico, pela unidade de cores (ACE)
            if (pc == "ams_change_filament" || pc == "unload_filament") {
                if (imprimindo_painel)
                    return BAMBU_NETWORK_ERR_INVALID_HANDLE;
                const int  alvo = pr.value("target", 255);
                const bool car  = pc == "ams_change_filament" && alvo != 255;
                int        unidade;
                {
                    std::lock_guard<std::recursive_mutex> l(m_mutex);
                    unidade = id_real_da_unidade(m_estado, car ? std::max(0, std::min(3, pr.value("ams_id", 0))) : 0);
                }
                const int  slot    = car ? std::max(0, std::min(3, pr.value("slot_id", alvo % 4))) : -1;
                const bool ok = pedir("multiColorBox", "feedFilament",
                                      json{{"multi_color_box", json::array({json{{"id", unidade},
                                                                                 {"feed_status", {{"slot_index", slot}, {"type", car ? 1 : 2}}}}})}});
                pedir("multiColorBox", "getInfo", nullptr);
                BOOST_LOG_TRIVIAL(info) << "FilunaAnycubicLanAgent: painel " << (car ? "carregar" : "descarregar") << (ok ? " enviado" : " falhou");
                return ok ? BAMBU_NETWORK_SUCCESS : BAMBU_NETWORK_ERR_CONNECT_FAILED;
            }
            // extrudar / retrair: o Modo LAN da Anycubic não tem comando de extrusão (nenhuma captura da marca, do
            // aplicativo ou das integrações abertas mostra um). Dizer isso ao cliente em vez de fingir que fez.
            if (pc == "set_extrusion_length" ||
                (pc == "gcode_line" && pr.value("param", std::string()).find(" E") != std::string::npos &&
                 pr.value("param", std::string()).find("M83") != std::string::npos)) {
                BOOST_LOG_TRIVIAL(warning) << "FilunaAnycubicLanAgent: extrusão pelo painel não existe no Modo LAN";
                return ORCA_NETWORK_ERR_CMD_NOT_SUPPORTED;
            }
        }
    }
    std::string c;
    if (cmd.contains("print") && cmd["print"].is_object())
        c = cmd["print"].value("command", std::string());
    else if (cmd.contains("pushing") && cmd["pushing"].is_object())
        c = cmd["pushing"].value("command", std::string());
    bool ok = false;
    if (c == "pause" || c == "resume" || c == "stop") {
        if (!pronta_para(dev_id, c.c_str()))
            return BAMBU_NETWORK_ERR_CONNECT_FAILED;
        ok = pedir("print", c, json{{"taskid", "-1"}});
    }
    else if (c == "pushall") {
        ok = pedir("info", "query", nullptr);
        pedir("multiColorBox", "getInfo", nullptr);
        // a câmera para sozinha depois de um tempo sem uso. Se o vídeo não abriu (sem "initSuccess"), este pedido
        // fecha a sessão antiga e o próximo abre de novo, sem travar a tela com espera.
        if (!m_video_ok && !m_video_parado) {
            pedir("video", "stopCapture", nullptr);
            m_video_parado = true;
        } else {
            pedir("video", "startCapture", nullptr);
            m_video_parado = false;
        }
    } else
        // comando que esta marca não tem (o programa manda vários por conta própria): ignora em silêncio.
        // Devolver "não suportado" abria a cada vez a janela "controle não suportado", que travava o programa.
        return BAMBU_NETWORK_SUCCESS;
    return ok ? BAMBU_NETWORK_SUCCESS : BAMBU_NETWORK_ERR_CONNECT_FAILED;
}

bool FilunaAnycubicLanAgent::start_discovery(bool start, bool)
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
        // Varre a sub-rede /24 do computador na porta 18910 e pergunta /info a quem atender.
        while (m_discovering) {
            const std::string meu = ip_local();
            const auto        pt  = meu.rfind('.');
            if (pt != std::string::npos) {
                const std::string        base = meu.substr(0, pt + 1);
                std::atomic<int>         proximo{1};
                std::vector<std::thread> trabalhadores;
                for (int w = 0; w < 32; ++w)
                    trabalhadores.emplace_back([this, base, &proximo] {
                        for (;;) {
                            const int i = proximo.fetch_add(1);
                            if (i > 254 || !m_discovering)
                                return;
                            const std::string ip = base + std::to_string(i);
                            unsigned          status = 0;
                            std::string       corpo;
                            if (!http_pedir(http::verb::get, ip, PORTA_INFO, "/info", "", {}, 350, 3, status, corpo) || status != 200)
                                continue;
                            const std::string js = info_to_discovery_json(json::parse(corpo, nullptr, false), ip);
                            if (js.empty())
                                continue;
                            OnMsgArrivedFn fn;
                            {
                                std::lock_guard<std::recursive_mutex> l(m_mutex);
                                m_seen[json::parse(js).value("dev_id", "")] = js;
                                fn = m_on_ssdp;
                            }
                            if (fn)
                                fn(js);
                        }
                    });
                for (auto& t : trabalhadores)
                    t.join();
            }
            for (int k = 0; k < 100 && m_discovering; ++k) // nova varredura a cada ~10 s
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
    });
    return true;
}

int FilunaAnycubicLanAgent::bind_detect(std::string dev_ip, std::string, detectResult& d)
{
    unsigned    status = 0;
    std::string corpo;
    if (http_pedir(http::verb::get, dev_ip, PORTA_INFO, "/info", "", {}, 3000, 6, status, corpo) && status == 200) {
        json              info = json::parse(corpo, nullptr, false);
        const std::string js   = info_to_discovery_json(info, dev_ip);
        if (!js.empty()) {
            json j = json::parse(js);
            {
                std::lock_guard<std::recursive_mutex> l(m_mutex);
                m_seen[j.value("dev_id", "")] = js;
            }
            d.dev_id = j.value("dev_id", ""), d.model_id = j.value("dev_type", ""), d.dev_name = j.value("dev_name", "");
            d.connect_type = "lan", d.bind_state = "free";
            d.result_msg   = info.value("ctrlType", std::string()) == "cloud" ? "modo nuvem: ative o Modo LAN na impressora" : "ok";
            return BAMBU_NETWORK_SUCCESS;
        }
    }
    d.result_msg = "a impressora não respondeu na porta do Modo LAN (18910)";
    return BAMBU_NETWORK_ERR_CONNECT_FAILED;
}

std::string FilunaAnycubicLanAgent::get_user_selected_machine() { std::lock_guard<std::recursive_mutex> l(m_mutex); return m_selected; }
int FilunaAnycubicLanAgent::set_user_selected_machine(std::string d) { std::lock_guard<std::recursive_mutex> l(m_mutex); m_selected = std::move(d); return 0; }

bool FilunaAnycubicLanAgent::enviar_arquivo(const std::string& local, const std::string& remoto, OnUpdateStatusFn update_fn,
                                            WasCancelledFn cancel_fn, std::string& erro)
{
    std::string ip;
    {
        std::lock_guard<std::recursive_mutex> l(m_mutex);
        ip = m_ip;
    }
    unsigned    status = 0;
    std::string corpo;
    if (!http_pedir(http::verb::get, ip, PORTA_INFO, "/info", "", {}, 4000, 8, status, corpo) || status != 200) {
        erro = "a impressora não respondeu ao pedido de envio";
        return false;
    }
    json info = json::parse(corpo, nullptr, false);
    std::string destino = info.is_object() && info.contains("fileUploadurl") && info["fileUploadurl"].is_string() ?
                              info["fileUploadurl"].get<std::string>() : std::string();
    if (destino.empty()) {
        // alguns firmwares só dão o endereço no relatório "info" do MQTT (urls.fileUploadurl)
        std::lock_guard<std::recursive_mutex> l(m_mutex);
        const json urls = m_estado.value("info", json::object()).value("urls", json::object());
        if (urls.is_object() && urls.contains("fileUploadurl") && urls["fileUploadurl"].is_string())
            destino = urls["fileUploadurl"].get<std::string>();
    }
    if (destino.empty()) {
        std::string chaves;
        if (info.is_object())
            for (auto it = info.begin(); it != info.end(); ++it)
                chaves += (chaves.empty() ? "" : ",") + it.key();
        erro = "a impressora não informou onde receber o arquivo (modo: " + (info.is_object() ? info.value("ctrlType", std::string("?")) : std::string("?")) +
               "; campos: " + chaves + ")";
        return false;
    }
    unsigned short porta;
    std::string    caminho, consulta;
    partes_da_url(destino, PORTA_INFO, porta, caminho, consulta);
    auto in_arquivo = Slic3r::Filuna::abrir_leitura(local); // aceita acento no nome e na pasta
    std::istream& in = *in_arquivo;
    if (!in) {
        erro = "não foi possível abrir " + local;
        return false;
    }
    std::string arquivo((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (cancel_fn && cancel_fn()) {
        erro = "envio cancelado";
        return false;
    }
    const std::string limite = "----FilunaAnycubic" + aleatorio(16, "0123456789abcdef");
    std::string       form;
    form.reserve(arquivo.size() + 600);
    form += "--" + limite + "\r\nContent-Disposition: form-data; name=\"filename\"\r\n\r\n" + remoto + "\r\n";
    form += "--" + limite + "\r\nContent-Disposition: form-data; name=\"gcode\"; filename=\"" + remoto +
            "\"\r\nContent-Type: application/octet-stream\r\n\r\n";
    form += arquivo;
    form += "\r\n--" + limite + "--\r\n";
    if (update_fn)
        update_fn(PrintingStageUpload, 10, "");
    if (!http_pedir(http::verb::post, ip, porta, caminho + (consulta.empty() ? std::string() : "?" + consulta), form,
                    {{"Content-Type", "multipart/form-data; boundary=" + limite}, {"X-File-Length", std::to_string(arquivo.size())}},
                    6000, 900, status, corpo)) {
        erro = "falha no envio do arquivo para a impressora";
        return false;
    }
    json r = json::parse(corpo, nullptr, false);
    const int codigo = r.is_object() && r.contains("code") && r["code"].is_number() ? r["code"].get<int>() : 0;
    if (status != 200 || (codigo != 0 && codigo != 200)) {
        erro = "a impressora recusou o arquivo (HTTP " + std::to_string(status) + ", código " + std::to_string(codigo) + ")";
        return false;
    }
    if (update_fn)
        update_fn(PrintingStageUpload, 100, "");
    return true;
}

int FilunaAnycubicLanAgent::start_local_print(PrintParams p, OnUpdateStatusFn update_fn, WasCancelledFn cancel_fn)
{
    const std::string remoto = p.dst_file.empty() ? boost::filesystem::path(p.filename).filename().string() : p.dst_file;
    std::string       erro;
    if (update_fn)
        update_fn(PrintingStageCreate, 0, "");
    if (!enviar_arquivo(p.filename, remoto, update_fn, cancel_fn, erro)) {
        BOOST_LOG_TRIVIAL(error) << "FilunaAnycubicLanAgent: envio: " << erro;
        if (update_fn)
            update_fn(PrintingStageERROR, BAMBU_NETWORK_ERR_FTP_UPLOAD_FAILED, erro);
        return BAMBU_NETWORK_ERR_FTP_UPLOAD_FAILED;
    }
    std::uint64_t     tamanho = 0;
    const std::string md5     = md5_arquivo(p.filename, tamanho);
    // ams_mapping do Slicer: posição = filamento do projeto, valor = bandeja (-1 = carretel externo)
    json mapa = json::parse(p.ams_mapping.empty() ? std::string("[]") : p.ams_mapping, nullptr, false);
    json caixa = json::array();
    json slots_atual;
    {
        std::lock_guard<std::recursive_mutex> l(m_mutex);
        const json caixas = m_estado.value("multiColorBox", json::object()).value("multi_color_box", json::array());
        slots_atual = caixas.is_array() && !caixas.empty() && caixas[0].is_object() ? caixas[0].value("slots", json::array()) : json::array();
    }
    if (mapa.is_array())
        for (std::size_t i = 0; i < mapa.size(); ++i)
            if (mapa[i].is_number_integer() && mapa[i].get<int>() >= 0) {
                const int idx = mapa[i].get<int>() % 4;
                json      cor = json::array({255, 255, 255, 255});
                std::string material;
                for (const auto& s : slots_atual)
                    if (s.is_object() && s.value("index", -1) == idx) {
                        material = s.value("type", std::string());
                        if (s.contains("color") && s["color"].is_array() && s["color"].size() >= 3)
                            cor = json::array({s["color"][0], s["color"][1], s["color"][2], 255});
                    }
                caixa.push_back({{"paint_index", int(i)}, {"ams_index", idx}, {"paint_color", cor}, {"ams_color", cor}, {"material_type", material}});
            }
    json dados{{"taskid", aleatorio(9, "123456789")},
               {"filename", remoto},
               {"filepath", "/"},
               {"filetype", 1},
               {"filesize", tamanho},
               {"md5", md5},
               {"ams_settings", {{"use_ams", !caixa.empty()}, {"ams_box_mapping", caixa}}},
               {"task_settings",
                {{"auto_leveling", p.task_bed_leveling ? 1 : 0},
                 {"vibration_compensation", p.task_vibration_cali ? 1 : 0},
                 {"flow_calibration", p.task_flow_cali ? 1 : 0},
                 {"timelapse", {{"status", p.task_record_timelapse ? 1 : 0}}},
                 {"ai_settings", {{"status", 0}}},
                 {"dry_mode", 0}}}};
    if (update_fn)
        update_fn(PrintingStageSending, 0, "");
    if (!pedir("print", "start", dados)) {
        if (update_fn)
            update_fn(PrintingStageERROR, BAMBU_NETWORK_ERR_CONNECT_FAILED, "impressora desconectada");
        return BAMBU_NETWORK_ERR_CONNECT_FAILED;
    }
    if (update_fn)
        update_fn(PrintingStageFinished, 0, "");
    return BAMBU_NETWORK_SUCCESS;
}

int FilunaAnycubicLanAgent::start_print(PrintParams p, OnUpdateStatusFn u, WasCancelledFn c, OnWaitFn) { return start_local_print(std::move(p), std::move(u), std::move(c)); }
int FilunaAnycubicLanAgent::start_local_print_with_record(PrintParams p, OnUpdateStatusFn u, WasCancelledFn c, OnWaitFn) { return start_local_print(std::move(p), std::move(u), std::move(c)); }

int FilunaAnycubicLanAgent::start_send_gcode_to_sdcard(PrintParams p, OnUpdateStatusFn u, WasCancelledFn c, OnWaitFn)
{
    std::string       erro;
    const std::string remoto = p.dst_file.empty() ? boost::filesystem::path(p.filename).filename().string() : p.dst_file;
    const bool        ok     = enviar_arquivo(p.filename, remoto, u, c, erro);
    if (u)
        u(ok ? PrintingStageFinished : PrintingStageERROR, ok ? 0 : BAMBU_NETWORK_ERR_FTP_UPLOAD_FAILED, erro);
    return ok ? BAMBU_NETWORK_SUCCESS : BAMBU_NETWORK_ERR_FTP_UPLOAD_FAILED;
}

int FilunaAnycubicLanAgent::start_sdcard_print(PrintParams p, OnUpdateStatusFn u, WasCancelledFn)
{
    const std::string nome = p.dst_file.empty() ? p.ftp_file : p.dst_file;
    const bool ok = pedir("print", "start", json{{"taskid", aleatorio(9, "123456789")}, {"filename", nome}, {"filepath", "/"}, {"filetype", 1},
                                                  {"ams_settings", {{"use_ams", false}, {"ams_box_mapping", json::array()}}}});
    if (u)
        u(ok ? PrintingStageFinished : PrintingStageERROR, 0, "");
    return ok ? BAMBU_NETWORK_SUCCESS : BAMBU_NETWORK_ERR_CONNECT_FAILED;
}

int FilunaAnycubicLanAgent::set_on_ssdp_msg_fn(OnMsgArrivedFn fn) { std::lock_guard<std::recursive_mutex> l(m_mutex); m_on_ssdp = std::move(fn); return 0; }
int FilunaAnycubicLanAgent::set_on_printer_connected_fn(OnPrinterConnectedFn fn) { std::lock_guard<std::recursive_mutex> l(m_mutex); m_on_connected = std::move(fn); return 0; }
int FilunaAnycubicLanAgent::set_on_message_fn(OnMessageFn fn) { std::lock_guard<std::recursive_mutex> l(m_mutex); m_on_message = std::move(fn); return 0; }
int FilunaAnycubicLanAgent::set_on_local_connect_fn(OnLocalConnectedFn fn) { std::lock_guard<std::recursive_mutex> l(m_mutex); m_on_local_connect = std::move(fn); return 0; }
int FilunaAnycubicLanAgent::set_on_local_message_fn(OnMessageFn fn) { std::lock_guard<std::recursive_mutex> l(m_mutex); m_on_local_message = std::move(fn); return 0; }
int FilunaAnycubicLanAgent::set_queue_on_main_fn(QueueOnMainFn fn) { std::lock_guard<std::recursive_mutex> l(m_mutex); m_queue_on_main = std::move(fn); return 0; }

} // namespace Slic3r
