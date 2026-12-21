#include "FilunaPrusaLinkAgent.hpp"
#include "FilunaArquivo.hpp"
#include "FilunaCameraUrls.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <ctime>
#include <thread>
#include <vector>
#include <fstream>
#include <regex>

#include <boost/asio/connect.hpp>
#include <boost/asio/io_context.hpp>
#include <boost/asio/ip/tcp.hpp>
#include <boost/beast/core.hpp>
#include <boost/beast/http.hpp>
#include <boost/filesystem/path.hpp>
#include <boost/log/trivial.hpp>
#include <openssl/evp.h>

namespace Slic3r {

namespace net   = boost::asio;
namespace beast = boost::beast;
namespace http  = boost::beast::http;
using json      = nlohmann::json;

namespace {

std::string md5_hex(const std::string& s)
{
    unsigned char md[EVP_MAX_MD_SIZE];
    unsigned int  n = 0;
    EVP_Digest(s.data(), s.size(), md, &n, EVP_md5(), nullptr);
    static const char* hex = "0123456789abcdef";
    std::string        out;
    for (unsigned i = 0; i < n; ++i)
        out.push_back(hex[md[i] >> 4]), out.push_back(hex[md[i] & 15]);
    return out;
}

std::string campo(const std::string& ch, const std::string& k)
{
    std::smatch m;
    if (std::regex_search(ch, m, std::regex(k + "=\"([^\"]*)\"")) || std::regex_search(ch, m, std::regex(k + "=([^,\\s]+)")))
        return m[1];
    return {};
}

std::string url_nome(const std::string& s)
{
    std::string o;
    char        b[4];
    for (unsigned char c : s) {
        if ((c < 0x80 && isalnum(c)) || c == '-' || c == '_' || c == '.') // byte acima de 127 vai codificado (%XX)
            o.push_back(char(c));
        else
            std::snprintf(b, sizeof b, "%%%02X", c), o += b;
    }
    return o;
}

} // namespace

AgentInfo FilunaPrusaLinkAgent::get_agent_info_static()
{
    return AgentInfo{FILUNA_PRUSALINK_AGENT_ID, "Prusa (PrusaLink)", "1.0.0", "API aberta PrusaLink v1: estado, envio, pausa, retomada e parada"};
}

FilunaPrusaLinkAgent::FilunaPrusaLinkAgent(std::string) {}
FilunaPrusaLinkAgent::~FilunaPrusaLinkAgent() { disconnect_printer(); }

std::string FilunaPrusaLinkAgent::digest_header(const std::string& ch, const std::string& user, const std::string& pass,
                                                const std::string& method, const std::string& uri, const std::string& cnonce, int nc)
{
    const std::string realm = campo(ch, "realm"), nonce = campo(ch, "nonce"), qop = campo(ch, "qop"), opaque = campo(ch, "opaque");
    const std::string ha1 = md5_hex(user + ":" + realm + ":" + pass), ha2 = md5_hex(method + ":" + uri);
    char              ncs[9];
    std::snprintf(ncs, sizeof ncs, "%08x", nc);
    const bool        auth_qop = qop.find("auth") != std::string::npos;
    const std::string resp     = auth_qop ? md5_hex(ha1 + ":" + nonce + ":" + ncs + ":" + cnonce + ":auth:" + ha2) : md5_hex(ha1 + ":" + nonce + ":" + ha2);
    std::string h = "Digest username=\"" + user + "\", realm=\"" + realm + "\", nonce=\"" + nonce + "\", uri=\"" + uri +
                    "\", response=\"" + resp + "\"";
    if (auth_qop)
        h += std::string(", qop=auth, nc=") + ncs + ", cnonce=\"" + cnonce + "\"";
    if (!opaque.empty())
        h += ", opaque=\"" + opaque + "\"";
    return h;
}

int FilunaPrusaLinkAgent::call(const std::string& method, const std::string& path, const std::string& body, std::string& reply,
                               const std::map<std::string, std::string>& headers, int prazo_s)
{
    std::string ip, port, user, pass, key, ch;
    {
        std::lock_guard<std::recursive_mutex> l(m_mutex);
        ip = m_ip, port = m_port, user = m_user, pass = m_password, key = m_api_key, ch = m_challenge;
    }
    for (int tentativa = 0; tentativa < 2; ++tentativa) {
        try {
            net::io_context        ioc;
            net::ip::tcp::resolver res(ioc);
            beast::tcp_stream      s(ioc);
            s.expires_after(std::chrono::seconds(prazo_s));
            s.connect(res.resolve(ip, port));
            http::request<http::string_body> req{http::string_to_verb(method), path, 11};
            req.set(http::field::host, ip);
            for (const auto& [k, v] : headers)
                req.set(k, v);
            if (!key.empty())
                req.set("X-Api-Key", key);
            else if (!ch.empty()) {
                int nc;
                {
                    std::lock_guard<std::recursive_mutex> l(m_mutex);
                    nc = ++m_nc;
                }
                req.set(http::field::authorization, digest_header(ch, user, pass, method, path, "f1u7a" + std::to_string(nc), nc));
            }
            req.body() = body;
            req.prepare_payload();
            http::write(s, req);
            beast::flat_buffer                b;
            http::response<http::string_body> r;
            http::read(s, b, r);
            reply = r.body();
            if (r.result_int() == 401 && key.empty() && tentativa == 0 && r.count(http::field::www_authenticate)) {
                ch = std::string(r[http::field::www_authenticate]);
                std::lock_guard<std::recursive_mutex> l(m_mutex);
                m_challenge = ch, m_nc = 0;
                continue; // repete com o desafio novo (nonce expira)
            }
            return int(r.result_int());
        } catch (const std::exception& e) {
            reply = e.what();
            return 0;
        }
    }
    return 401;
}

json FilunaPrusaLinkAgent::to_push_status(const json& s)
{
    const json pr = s.value("printer", json::object());
    const json jb = s.value("job", json::object());
    const std::string st = pr.value("state", std::string());
    std::string       gs = "IDLE";
    if (st == "PRINTING" || st == "BUSY")
        gs = "RUNNING";
    else if (st == "PAUSED")
        gs = "PAUSE";
    else if (st == "FINISHED")
        gs = "FINISH";
    else if (st == "STOPPED" || st == "ERROR")
        gs = "FAILED";
    json p{{"command", "push_status"}, {"sequence_id", "0"}, {"gcode_state", gs},
           {"mc_percent", int(jb.value("progress", 0.0) + 0.5)}, {"mc_remaining_time", jb.value("time_remaining", 0) / 60},
           {"nozzle_temper", pr.value("temp_nozzle", 0.0)}, {"nozzle_target_temper", pr.value("target_nozzle", 0.0)},
           {"bed_temper", pr.value("temp_bed", 0.0)}, {"bed_target_temper", pr.value("target_bed", 0.0)}};
    // erro ou pedido de atenção da impressora (filamento acabou, falha…): texto para a tela e os alertas
    p["filuna_erro"] = st == "ERROR" ? std::string("A impressora informou um erro: veja a tela dela") :
                       st == "ATTENTION" ? std::string("A impressora pede atenção: veja a tela dela") : std::string();
    return json{{"print", p}};
}

void FilunaPrusaLinkAgent::dispatch(const std::string& payload)
{
    OnMessageFn   local, cloud;
    QueueOnMainFn q;
    std::string   dev;
    {
        std::lock_guard<std::recursive_mutex> l(m_mutex);
        local = m_on_local_message, cloud = m_on_message, q = m_queue_on_main, dev = m_dev_id;
    }
    auto call_fn = [local, cloud, dev, payload] {
        if (local)
            local(dev, payload);
        else if (cloud)
            cloud(dev, payload);
    };
    q ? q(call_fn) : call_fn();
}

void FilunaPrusaLinkAgent::dispatch_connect(int state, const std::string& msg)
{
    OnLocalConnectedFn fn;
    QueueOnMainFn      q;
    std::string        dev;
    {
        std::lock_guard<std::recursive_mutex> l(m_mutex);
        fn = m_on_local_connect, q = m_queue_on_main, dev = m_dev_id;
    }
    if (!fn)
        return;
    auto c = [fn, state, dev, msg] { fn(state, dev, msg); };
    q ? q(c) : c();
}

void FilunaPrusaLinkAgent::poll_loop()
{
    int falhas = 0;
    while (m_polling) {
        std::string body;
        const int   code = call("GET", "/api/v1/status", "", body, {}, PRAZO_CONTROLE_S);
        json        j    = json::parse(body, nullptr, false);
        if (code == 200 && j.is_object()) {
            falhas = 0;
            if (j.contains("job") && j["job"].contains("id")) {
                std::lock_guard<std::recursive_mutex> l(m_mutex);
                m_job_id = j["job"].value("id", 0);
            }
            const json ps = to_push_status(j);
            std::string dev;
            {
                std::lock_guard<std::recursive_mutex> l(m_mutex);
                dev = m_dev_id;
            }
            Filuna::set_erro(dev, ps["print"].value("filuna_erro", std::string()));
            Filuna::set_bruto(dev, j.dump()); // Raio X: /api/v1/status inteiro
            dispatch(ps.dump());
        } else if (++falhas == 5)
            dispatch_connect(ConnectStatusLost, "sem resposta da PrusaLink");
        for (int i = 0; i < m_poll_ms / 50 && m_polling; ++i)
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
}

int FilunaPrusaLinkAgent::send_message(std::string d, std::string j, int q, int f) { return send_message_to_printer(std::move(d), std::move(j), q, f); }

int FilunaPrusaLinkAgent::connect_printer(const PrinterConnectionParams& p)
{
    disconnect_printer();
    {
        std::lock_guard<std::recursive_mutex> l(m_mutex);
        m_ip = p.host, m_port = p.port.empty() ? "80" : p.port, m_dev_id = p.dev_id.empty() ? p.host : p.dev_id;
        // usuário preenchido = Digest (firmware atual); só a senha = chave de API (firmware antigo)
        if (p.username.empty())
            m_api_key = p.password, m_user.clear(), m_password.clear();
        else
            m_user = p.username, m_password = p.password, m_api_key.clear();
        m_challenge.clear();
        if (m_selected.empty())
            m_selected = m_dev_id;
    }
    std::string body;
    const int   code = call("GET", "/api/v1/status", "", body, {}, PRAZO_CONTROLE_S);
    if (code != 200) {
        dispatch_connect(ConnectStatusFailed, code == 401 ? "usuário ou senha da PrusaLink recusados" : "PrusaLink não respondeu: " + body);
        return BAMBU_NETWORK_ERR_CONNECT_FAILED;
    }
    dispatch_connect(ConnectStatusOk, "");
    {
        // onde gravar os envios: pendrive no Buddy (MK4/MK3.9/MK3.5/MINI/XL/CORE One), "local" na PrusaLink do Raspberry (MK3)
        std::string st;
        const int   cs = call("GET", "/api/v1/storage", "", st, {}, PRAZO_CONTROLE_S);
        const json  sj = json::parse(st, nullptr, false);
        std::lock_guard<std::recursive_mutex> l(m_mutex);
        m_storage = cs == 200 && sj.is_object() ? escolher_armazenamento(sj) : std::string();
    }
    dispatch(to_push_status(json::parse(body, nullptr, false)).dump());
    if (m_on_connected)
        m_on_connected("/api/v1/status");
    m_polling = true;
    m_poll    = std::thread([this] { poll_loop(); });
    return BAMBU_NETWORK_SUCCESS;
}

int FilunaPrusaLinkAgent::disconnect_printer()
{
    m_polling = false;
    if (m_poll.joinable())
        m_poll.join();
    return BAMBU_NETWORK_SUCCESS;
}

FilunaPrusaLinkAgent::Pedido FilunaPrusaLinkAgent::classificar(const json& cmd, std::string& tipo)
{
    tipo.clear();
    if (!cmd.is_object())
        return Pedido::Automatico;
    // Pedido da tela do Filuna: {"filuna": {"command": tipo, ...}} (GUI/FilunaDispositivos.cpp, controle())
    if (cmd.contains("filuna") && cmd["filuna"].is_object()) {
        const json& f = cmd["filuna"];
        tipo          = f.contains("command") && f["command"].is_string() ? f["command"].get<std::string>() : std::string();
        if (tipo == "diagnostico")
            return Pedido::Diagnostico;
        if (tipo == "pausar" || tipo == "pause")
            return Pedido::Pausar;
        if (tipo == "continuar" || tipo == "retomar" || tipo == "resume")
            return Pedido::Continuar;
        if (tipo == "parar" || tipo == "cancelar" || tipo == "stop")
            return Pedido::Parar;
        if (tipo == "arquivos")
            return Pedido::Arquivos;
        return Pedido::NaoExiste; // bico, mesa, mover, luz, ventilador, emergência… : a PrusaLink não tem
    }
    // Comandos do motor do Orca ({"print": {"command": ...}}): pausar/continuar/parar são os botões
    // "Controle local" (MachineObject::command_task_pause/resume/abort); o resto o programa manda sozinho.
    if (cmd.contains("print") && cmd["print"].is_object()) {
        const std::string c = cmd["print"].value("command", std::string());
        if (c == "pause")
            return Pedido::Pausar;
        if (c == "resume")
            return Pedido::Continuar;
        if (c == "stop")
            return Pedido::Parar;
    }
    return Pedido::Automatico;
}

std::string FilunaPrusaLinkAgent::motivo_http(int http, const std::string& acao)
{
    if (http >= 200 && http < 300) {
        if (acao == "pausar")
            return "Impressão pausada.";
        if (acao == "continuar")
            return "Impressão continuando.";
        if (acao == "parar")
            return "Impressão parada.";
        if (acao == "enviar")
            return "Arquivo enviado para a impressora.";
        if (acao == "imprimir")
            return "A impressora começou a imprimir.";
        return "Feito.";
    }
    if (http == 0)
        return "A impressora não respondeu em " + std::to_string(PRAZO_CONTROLE_S) + " s. Confira se ela está ligada e na mesma rede.";
    if (http == 401)
        return "A PrusaLink recusou o usuário ou a senha. Confira na tela da impressora (Configurações > Rede > PrusaLink).";
    if (http == 403)
        return "A PrusaLink não deixou fazer isso.";
    if (http == 404) {
        if (acao == "pausar" || acao == "continuar" || acao == "parar")
            return "Não há impressão em andamento agora (ela pode ter acabado).";
        if (acao == "enviar" || acao == "arquivos")
            return "A impressora não achou o pendrive. Coloque o pendrive nela e tente de novo.";
        return "A impressora não achou o que foi pedido.";
    }
    if (http == 409) {
        if (acao == "pausar")
            return "A impressora só pausa durante uma impressão.";
        if (acao == "continuar")
            return "A impressora só continua uma impressão que está pausada.";
        if (acao == "parar")
            return "Não há impressão para parar.";
        if (acao == "enviar")
            return "A impressora não aceitou o arquivo agora: ela está ocupada ou esse arquivo está imprimindo.";
        if (acao == "imprimir")
            return "A impressora está ocupada ou não está pronta para imprimir. Veja a tela dela.";
        return "A impressora está ocupada agora.";
    }
    if (http == 400)
        return "A impressora não entendeu o pedido.";
    if (http == 413)
        return "O arquivo é grande demais para a impressora.";
    if (http == 414)
        return "O nome do arquivo é comprido demais para a impressora.";
    if (http == 507)
        return "Não há espaço no pendrive da impressora.";
    return "A impressora respondeu com um erro.";
}

std::string FilunaPrusaLinkAgent::escolher_armazenamento(const json& storage)
{
    if (!storage.is_object() || !storage.contains("storage_list") || !storage["storage_list"].is_array())
        return "usb";
    std::string achado;
    int         melhor = 99;
    for (const auto& s : storage["storage_list"]) {
        if (!s.is_object() || !s.value("available", false) || s.value("read_only", true))
            continue;
        std::string n = s.contains("path") && s["path"].is_string() ? s["path"].get<std::string>() : s.value("name", std::string());
        while (!n.empty() && n.front() == '/')
            n.erase(n.begin());
        while (!n.empty() && n.back() == '/')
            n.pop_back();
        if (n.empty() || n.find_first_of("/?#% ") != std::string::npos)
            continue;
        const int ordem = n == "usb" ? 0 : n == "local" ? 1 : 2; // pendrive primeiro (é o que a impressora lista na tela)
        if (ordem < melhor)
            melhor = ordem, achado = n;
    }
    return achado.empty() ? std::string("usb") : achado;
}

json FilunaPrusaLinkAgent::arquivos_de(const json& pasta)
{
    std::vector<json> fl;
    if (pasta.is_object() && pasta.contains("children") && pasta["children"].is_array())
        for (const auto& f : pasta["children"]) {
            if (!f.is_object() || f.value("type", std::string()) != "PRINT_FILE")
                continue;
            std::string nome = f.contains("display_name") && f["display_name"].is_string() ? f["display_name"].get<std::string>() :
                                                                                             f.value("name", std::string());
            if (nome.empty())
                continue;
            fl.push_back({{"nome", nome}, {"impresso_em", f.value("m_timestamp", 0LL)}, {"vezes", 0}, {"tempo_s", 0}});
        }
    std::stable_sort(fl.begin(), fl.end(), [](const json& a, const json& b) { return a.value("impresso_em", 0LL) > b.value("impresso_em", 0LL); });
    if (fl.size() > 8)
        fl.resize(8);
    return json(fl);
}

FilunaPrusaLinkAgent::Resultado FilunaPrusaLinkAgent::ultimo_resultado()
{
    std::lock_guard<std::recursive_mutex> l(m_mutex);
    return m_resultado;
}

void FilunaPrusaLinkAgent::guardar(const std::string& acao, int http, bool ok, const std::string& motivo)
{
    {
        std::lock_guard<std::recursive_mutex> l(m_mutex);
        m_resultado = Resultado{acao, http, ok, motivo};
    }
    // registro: só a ação, o código e o motivo (nunca usuário, senha, chave ou endereço)
    BOOST_LOG_TRIVIAL(info) << "PrusaLink: " << acao << " -> HTTP " << http << " (" << motivo << ")";
}

std::string FilunaPrusaLinkAgent::armazenamento()
{
    std::lock_guard<std::recursive_mutex> l(m_mutex);
    return m_storage.empty() ? std::string("usb") : m_storage;
}

int FilunaPrusaLinkAgent::job_atual(int* http)
{
    std::string r;
    const int   code = call("GET", "/api/v1/job", "", r, {}, PRAZO_CONTROLE_S);
    if (http)
        *http = code;
    const json  j    = json::parse(r, nullptr, false);
    const int   id   = code == 200 && j.is_object() ? j.value("id", 0) : 0;
    std::lock_guard<std::recursive_mutex> l(m_mutex);
    m_job_id = id;
    return id;
}

int FilunaPrusaLinkAgent::comando_trabalho(Pedido p)
{
    const std::string acao = p == Pedido::Pausar ? "pausar" : p == Pedido::Continuar ? "continuar" : "parar";
    int               id;
    {
        std::lock_guard<std::recursive_mutex> l(m_mutex);
        id = m_job_id;
    }
    int pergunta = 204;
    if (id == 0)
        id = job_atual(&pergunta); // o relatório ainda não trouxe o número do trabalho
    if (id == 0) {
        // 204 = a impressora disse que não há trabalho; outro código = não deu para perguntar
        const bool vazio = pergunta == 204 || pergunta == 200;
        guardar(acao, vazio ? -1 : pergunta, false, vazio ? std::string("Não há impressão em andamento agora.") : motivo_http(pergunta, acao));
        return pergunta == 0 ? BAMBU_NETWORK_ERR_TIMEOUT : BAMBU_NETWORK_ERR_SEND_MSG_FAILED;
    }
    auto enviar = [&](int n, std::string& r) {
        const std::string job = "/api/v1/job/" + std::to_string(n);
        return p == Pedido::Parar ? call("DELETE", job, "", r, {}, PRAZO_CONTROLE_S) :
                                    call("PUT", job + (p == Pedido::Pausar ? "/pause" : "/resume"), "", r, {}, PRAZO_CONTROLE_S);
    };
    std::string r;
    int         code = enviar(id, r);
    if (code == 404) { // número antigo (outra impressão começou pela tela dela): confere e tenta uma vez
        const int novo = job_atual();
        if (novo != 0 && novo != id)
            code = enviar(novo, r);
    }
    const bool ok = code >= 200 && code < 300;
    guardar(acao, code, ok, motivo_http(code, acao));
    return ok ? BAMBU_NETWORK_SUCCESS : code == 0 ? BAMBU_NETWORK_ERR_TIMEOUT : BAMBU_NETWORK_ERR_SEND_MSG_FAILED;
}

int FilunaPrusaLinkAgent::pedir_arquivos()
{
    std::string r;
    const int   code = call("GET", "/api/v1/files/" + armazenamento() + "/", "", r, {{"Accept", "application/json"}}, PRAZO_CONTROLE_S);
    const json  j    = json::parse(r, nullptr, false);
    const bool  ok   = code == 200 && j.is_object();
    if (ok) {
        std::string dev;
        {
            std::lock_guard<std::recursive_mutex> l(m_mutex);
            dev = m_dev_id;
        }
        Filuna::set_arquivos(dev, arquivos_de(j).dump());
    }
    guardar("arquivos", code, ok, ok ? std::string("Lista de arquivos atualizada.") : motivo_http(code, "arquivos"));
    return ok ? BAMBU_NETWORK_SUCCESS : code == 0 ? BAMBU_NETWORK_ERR_TIMEOUT : BAMBU_NETWORK_ERR_SEND_MSG_FAILED;
}

int FilunaPrusaLinkAgent::send_message_to_printer(std::string, std::string json_str, int, int)
{
    json cmd = json::parse(json_str, nullptr, false);
    if (!cmd.is_object())
        return BAMBU_NETWORK_ERR_INVALID_HANDLE;
    std::string  tipo;
    const Pedido p = classificar(cmd, tipo);
    switch (p) {
    case Pedido::Diagnostico:
        // Raio X: leitura profunda pedida pelo diagnóstico (identificação, versão, impressora completa e armazenamento)
        std::thread([this] {
            json out = json::object();
            for (const char* rota : {"/api/v1/info", "/api/version", "/api/printer", "/api/v1/storage"}) {
                std::string b;
                const int   c = call("GET", rota, "", b, {}, PRAZO_CONTROLE_S);
                json        v = json::parse(b, nullptr, false);
                out[rota]     = c == 200 && !v.is_discarded() ? v : json{{"http", c}};
            }
            out["em"] = (long long) std::time(nullptr);
            std::string dev;
            {
                std::lock_guard<std::recursive_mutex> l(m_mutex);
                dev = m_dev_id;
            }
            Filuna::set_diag(dev, out.dump());
        }).detach();
        return BAMBU_NETWORK_SUCCESS;
    case Pedido::Pausar:
    case Pedido::Continuar:
    case Pedido::Parar: return comando_trabalho(p);
    case Pedido::Arquivos: return pedir_arquivos();
    case Pedido::NaoExiste:
        // pedido da tela do Filuna que a PrusaLink não tem: diz a verdade (nada é enviado à impressora)
        guardar(tipo.empty() ? std::string("controle") : tipo, -1, false, "Este controle não existe na Prusa pela rede local (PrusaLink).");
        return ORCA_NETWORK_ERR_CMD_NOT_SUPPORTED;
    case Pedido::Automatico:
    default:
        // comando que o motor do Orca manda sozinho (pushall, get_version, gcode_line…): ignora em silêncio.
        // Devolver "não suportado" aqui abria a cada vez a janela "controle não suportado", que travava o programa.
        return BAMBU_NETWORK_SUCCESS;
    }
}

int FilunaPrusaLinkAgent::upload(const PrintParams& p, bool print, OnUpdateStatusFn u, std::string& error)
{
    auto in_arquivo = Slic3r::Filuna::abrir_leitura(p.filename); // aceita acento no nome e na pasta
    std::istream& in = *in_arquivo;
    if (!in) {
        error = "não foi possível abrir " + p.filename;
        return BAMBU_NETWORK_ERR_FTP_UPLOAD_FAILED;
    }
    std::string data((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    const std::string name = p.dst_file.empty() ? boost::filesystem::path(p.filename).filename().string() : p.dst_file;
    if (u)
        u(PrintingStageUpload, 0, "");
    std::string r;
    // Print-After-Upload só vai quando é para imprimir: firmware antigo da PrusaLink tratava QUALQUER valor (até "?0")
    // como sim e começava a imprimir no "só enviar" (aviso no próprio Orca, Utils/OctoPrint.cpp:1041-1043).
    std::map<std::string, std::string> cab{{"Content-Type", "application/octet-stream"}, {"Overwrite", "?1"}};
    if (print)
        cab["Print-After-Upload"] = "?1";
    const int code = call("PUT", "/api/v1/files/" + armazenamento() + "/" + url_nome(name), data, r, cab);
    const bool  ok   = code == 201 || code == 204 || code == 200;
    guardar(print ? "enviar_e_imprimir" : "enviar", code, ok, motivo_http(code, "enviar"));
    if (!ok) {
        error = motivo_http(code, "enviar"); // texto simples; o código HTTP fica no registro
        return BAMBU_NETWORK_ERR_FTP_UPLOAD_FAILED;
    }
    if (u)
        u(PrintingStageUpload, 100, "");
    return BAMBU_NETWORK_SUCCESS;
}

int FilunaPrusaLinkAgent::start_local_print(PrintParams p, OnUpdateStatusFn u, WasCancelledFn)
{
    std::string err;
    const int   rc = upload(p, true, u, err);
    if (u)
        u(rc == BAMBU_NETWORK_SUCCESS ? PrintingStageFinished : PrintingStageERROR, rc, err);
    return rc;
}
int FilunaPrusaLinkAgent::start_print(PrintParams p, OnUpdateStatusFn u, WasCancelledFn c, OnWaitFn) { return start_local_print(std::move(p), std::move(u), std::move(c)); }
int FilunaPrusaLinkAgent::start_local_print_with_record(PrintParams p, OnUpdateStatusFn u, WasCancelledFn c, OnWaitFn) { return start_local_print(std::move(p), std::move(u), std::move(c)); }
int FilunaPrusaLinkAgent::start_send_gcode_to_sdcard(PrintParams p, OnUpdateStatusFn u, WasCancelledFn, OnWaitFn)
{
    std::string err;
    const int   rc = upload(p, false, u, err);
    if (u)
        u(rc == BAMBU_NETWORK_SUCCESS ? PrintingStageFinished : PrintingStageERROR, rc, err);
    return rc;
}
int FilunaPrusaLinkAgent::start_sdcard_print(PrintParams p, OnUpdateStatusFn u, WasCancelledFn)
{
    std::string r;
    const int   code = call("POST", "/api/v1/files/" + armazenamento() + "/" + url_nome(p.dst_file.empty() ? p.ftp_file : p.dst_file), "", r,
                            {}, PRAZO_CONTROLE_S);
    const bool  ok   = code >= 200 && code < 300;
    guardar("imprimir", code, ok, motivo_http(code, "imprimir"));
    const int rc = ok ? BAMBU_NETWORK_SUCCESS : BAMBU_NETWORK_ERR_CONNECT_FAILED;
    if (u)
        u(ok ? PrintingStageFinished : PrintingStageERROR, rc, motivo_http(code, "imprimir"));
    return rc;
}

int FilunaPrusaLinkAgent::bind_detect(std::string dev_ip, std::string, detectResult& d)
{
    d.dev_id = dev_ip, d.dev_name = dev_ip, d.connect_type = "lan", d.bind_state = "free", d.result_msg = "ok";
    return BAMBU_NETWORK_SUCCESS;
}

std::string FilunaPrusaLinkAgent::get_user_selected_machine() { std::lock_guard<std::recursive_mutex> l(m_mutex); return m_selected; }
int FilunaPrusaLinkAgent::set_user_selected_machine(std::string d) { std::lock_guard<std::recursive_mutex> l(m_mutex); m_selected = std::move(d); return 0; }
int FilunaPrusaLinkAgent::set_on_ssdp_msg_fn(OnMsgArrivedFn fn) { std::lock_guard<std::recursive_mutex> l(m_mutex); m_on_ssdp = std::move(fn); return 0; }
int FilunaPrusaLinkAgent::set_on_printer_connected_fn(OnPrinterConnectedFn fn) { std::lock_guard<std::recursive_mutex> l(m_mutex); m_on_connected = std::move(fn); return 0; }
int FilunaPrusaLinkAgent::set_on_message_fn(OnMessageFn fn) { std::lock_guard<std::recursive_mutex> l(m_mutex); m_on_message = std::move(fn); return 0; }
int FilunaPrusaLinkAgent::set_on_local_connect_fn(OnLocalConnectedFn fn) { std::lock_guard<std::recursive_mutex> l(m_mutex); m_on_local_connect = std::move(fn); return 0; }
int FilunaPrusaLinkAgent::set_on_local_message_fn(OnMessageFn fn) { std::lock_guard<std::recursive_mutex> l(m_mutex); m_on_local_message = std::move(fn); return 0; }
int FilunaPrusaLinkAgent::set_queue_on_main_fn(QueueOnMainFn fn) { std::lock_guard<std::recursive_mutex> l(m_mutex); m_queue_on_main = std::move(fn); return 0; }

} // namespace Slic3r
