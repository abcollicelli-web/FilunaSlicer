#include "FilunaBambuLanAgent.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <sstream>

#include <boost/algorithm/string.hpp>
#include <boost/asio/io_context.hpp>
#include <boost/asio/ip/udp.hpp>
#include <boost/filesystem/operations.hpp>
#include <boost/filesystem/path.hpp>
#include <boost/log/trivial.hpp>

#include <nlohmann/json.hpp>

#include "FilunaMqttClient.hpp"
#include "FilunaBambuEmmc.hpp"
#include "FilunaGcode3mf.hpp"
#include "FilunaFtps.hpp"
#include "ASCIIFolding.hpp"
#include "FilunaRede.hpp"
#include "FilunaCameraUrls.hpp"
#include "libslic3r/Utils.hpp"
#include <atomic>
#include <thread>
#include <utility>
#include <vector>
#include <map>
#include <mutex>

namespace Slic3r {

namespace {

std::string header(const std::string& datagram, const std::string& name)
{
    std::istringstream in(datagram);
    std::string        line;
    while (std::getline(in, line)) {
        const auto colon = line.find(':');
        if (colon == std::string::npos)
            continue;
        std::string k = line.substr(0, colon);
        boost::trim(k);
        if (boost::iequals(k, name)) {
            std::string v = line.substr(colon + 1);
            boost::trim(v);
            return v;
        }
    }
    return {};
}

std::string sanitize(std::string name)
{
    name = fold_utf8_to_ascii(name); // nome sem acento na impressora, igual em qualquer Windows
    for (char& c : name)
        if (c == '/' || c == '\\' || c == ':' || c == '"' || c == '\'' || static_cast<unsigned char>(c) < 32)
            c = '_';
    return name.empty() ? std::string("filuna.3mf") : name;
}

// Bambu Lab sem memória interna (eMMC): imprimem pelo LAN só com cartão. Códigos de modelo_pela_serie().
bool sem_memoria_interna(const std::string& modelo)
{
    static const char* const lista[] = {"BL-P001", "BL-P002", "C11", "C12", "C13", "N1", "N2S"};
    for (const char* m : lista)
        if (modelo == m)
            return true;
    return false;
}

} // namespace

AgentInfo FilunaBambuLanAgent::get_agent_info_static()
{
    return AgentInfo{FILUNA_BAMBU_LAN_AGENT_ID, "Bambu Lab (LAN aberto)", "1.0.0",
                     "Modo LAN da Bambu Lab sem plug-in fechado: MQTT/TLS 8883, FTPS 990, SSDP 2021"};
}

FilunaBambuLanAgent::FilunaBambuLanAgent(std::string) {}

FilunaBambuLanAgent::~FilunaBambuLanAgent()
{
    start_discovery(false, false);
    disconnect_printer();
}

std::string FilunaBambuLanAgent::ssdp_to_discovery_json(const std::string& d, const std::string& sender_ip)
{
    // Exemplo do anúncio: NOTIFY * HTTP/1.1 / Location: 192.168.1.20 / NT: urn:bambulab-com:device:3dprinter:1
    // USN: 01P00A000000000 / DevModel.bambu.com: C11 / DevName.bambu.com: P1P / DevConnect.bambu.com: lan
    // DevBind.bambu.com: free / Devseclink.bambu.com: secure / DevVersion.bambu.com: 01.07.00.00 / DevSignal.bambu.com: -40
    if (header(d, "NT").find("bambulab") == std::string::npos && header(d, "DevModel.bambu.com").empty())
        return {};
    const std::string serial = header(d, "USN");
    if (serial.empty())
        return {};
    std::string ip = header(d, "Location");
    if (ip.empty())
        ip = sender_ip;
    nlohmann::json j;
    j["dev_id"]       = serial;
    j["dev_ip"]       = ip;
    j["dev_type"]     = header(d, "DevModel.bambu.com");
    j["dev_name"]     = header(d, "DevName.bambu.com").empty() ? serial : header(d, "DevName.bambu.com");
    j["dev_signal"]   = header(d, "DevSignal.bambu.com").empty() ? "0" : header(d, "DevSignal.bambu.com");
    j["connect_type"] = header(d, "DevConnect.bambu.com").empty() ? "lan" : header(d, "DevConnect.bambu.com");
    j["bind_state"]   = header(d, "DevBind.bambu.com").empty() ? "free" : header(d, "DevBind.bambu.com");
    j["sec_link"]     = header(d, "Devseclink.bambu.com").empty() ? "secure" : header(d, "Devseclink.bambu.com");
    j["ssdp_version"] = header(d, "DevVersion.bambu.com").empty() ? "v1" : header(d, "DevVersion.bambu.com");
    return j.dump();
}

std::string FilunaBambuLanAgent::project_file_command(const PrintParams& p, const std::string& remote_name, const std::string& url)
{
    nlohmann::json print;
    // Um número por pedido: repetir o mesmo (era sempre "0") pode fazer a impressora recusar (err 84033544).
    static std::atomic<unsigned> seq{unsigned(std::time(nullptr) % 100000) * 10};
    print["sequence_id"]    = std::to_string(++seq);
    print["command"]        = "project_file";
    print["param"]          = "Metadata/plate_" + std::to_string(std::max(1, p.plate_index)) + ".gcode";
    print["project_id"]     = "0";
    print["profile_id"]     = "0";
    print["task_id"]        = "0";
    print["subtask_id"]     = "0";
    print["subtask_name"]   = p.project_name.empty() ? remote_name : p.project_name;
    print["url"]            = url.empty() ? "file:///sdcard/" + remote_name : url;
    print["md5"]            = url.empty() ? p.ftp_file_md5 : std::string("from_sd_card"); // memória interna: o literal, como o Bambu Studio
    if (!url.empty())
        print["file"] = remote_name;
    print["timelapse"]      = p.task_record_timelapse;
    print["bed_type"]       = p.task_bed_type.empty() ? std::string("auto") : p.task_bed_type;
    print["bed_levelling"]  = p.task_bed_leveling;
    print["bed_leveling"]   = p.task_bed_leveling;
    print["flow_cali"]      = p.task_flow_cali;
    print["vibration_cali"] = p.task_vibration_cali;
    print["layer_inspect"]  = p.task_layer_inspect;
    print["use_ams"]        = p.task_use_ams;
    nlohmann::json mapping  = nlohmann::json::parse(p.ams_mapping.empty() ? std::string("[]") : p.ams_mapping, nullptr, false);
    print["ams_mapping"]    = mapping.is_array() ? mapping : nlohmann::json::array();
    if (!p.ams_mapping2.empty()) {
        nlohmann::json m2 = nlohmann::json::parse(p.ams_mapping2, nullptr, false);
        if (m2.is_array())
            print["ams_mapping2"] = m2;
    }
    nlohmann::json cmd;
    cmd["print"] = print;
    return cmd.dump();
}

int FilunaBambuLanAgent::send_message(std::string dev_id, std::string json_str, int qos, int flag)
{
    return send_message_to_printer(std::move(dev_id), std::move(json_str), qos, flag);
}

int FilunaBambuLanAgent::connect_printer(const PrinterConnectionParams& params)
{
    disconnect_printer();
    std::string dev_id = params.dev_id;
    {
        std::lock_guard<std::recursive_mutex> lock(m_mutex);
        if (dev_id.empty()) // impressora escolhida pelo IP: o serial vem do anúncio SSDP
            for (const auto& [serial, js] : m_seen)
                if (nlohmann::json::parse(js, nullptr, false).value("dev_ip", "") == params.host)
                    dev_id = serial;
        m_dev_id      = dev_id;
        m_dev_ip      = params.host;
        m_access_code = params.password;
    }
    if (dev_id.empty() || params.host.empty() || params.password.empty()) {
        dispatch_local_connect(ConnectStatusFailed, dev_id, "Informe IP, número de série e código de acesso da impressora.");
        return BAMBU_NETWORK_ERR_CONNECT_FAILED;
    }
    Filuna::MqttClient::Options opt;
    opt.host      = params.host;
    opt.port      = params.port.empty() ? m_ports.mqtt : static_cast<unsigned short>(std::stoi(params.port));
    opt.tls       = m_ports.tls;
    opt.client_id = "filuna-" + dev_id;
    opt.username  = params.username.empty() ? std::string("bblp") : params.username;
    opt.password  = params.password;
    auto        client = std::make_unique<Filuna::MqttClient>();
    std::string error;
    const std::string report = "device/" + dev_id + "/report";
    const bool ok = client->connect(
        opt, {report},
        [this, dev_id](const std::string&, const std::string& payload) { dispatch_message(dev_id, payload); },
        [this, dev_id](const std::string& why) { dispatch_local_connect(ConnectStatusLost, dev_id, why); }, error);
    if (!ok) {
        dispatch_local_connect(ConnectStatusFailed, dev_id, error);
        return BAMBU_NETWORK_ERR_CONNECT_FAILED;
    }
    {
        std::lock_guard<std::recursive_mutex> lock(m_mutex);
        m_mqtt = std::move(client);
        if (m_selected.empty())
            m_selected = dev_id;
    }
    // relatório completo logo na conexão (estado, AMS, temperaturas)
    send_message_to_printer(dev_id, R"({"pushing":{"sequence_id":"0","command":"pushall","version":1,"push_target":1}})", 0, 0);
    dispatch_local_connect(ConnectStatusOk, dev_id, "");
    OnPrinterConnectedFn fn;
    {
        std::lock_guard<std::recursive_mutex> lock(m_mutex);
        fn = m_on_connected;
    }
    if (fn)
        fn(report);
    return BAMBU_NETWORK_SUCCESS;
}

int FilunaBambuLanAgent::disconnect_printer()
{
    std::unique_ptr<Filuna::MqttClient> c;
    {
        std::lock_guard<std::recursive_mutex> lock(m_mutex);
        c = std::move(m_mqtt);
    }
    if (c)
        c->close();
    return BAMBU_NETWORK_SUCCESS;
}

int FilunaBambuLanAgent::send_message_to_printer(std::string dev_id, std::string json_str, int, int)
{
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    if (!m_mqtt || !m_mqtt->connected())
        return BAMBU_NETWORK_ERR_CONNECT_FAILED;
    const std::string id = dev_id.empty() ? m_dev_id : dev_id;
    return m_mqtt->publish("device/" + id + "/request", json_str) ? BAMBU_NETWORK_SUCCESS : BAMBU_NETWORK_ERR_CONNECT_FAILED;
}

bool FilunaBambuLanAgent::start_discovery(bool start, bool)
{
    if (start) {
        // Já procurando (a tela pediu a busca de novo, ou a Bambu voltou a ser a marca ativa): varre a rede agora,
        // sem esperar a próxima rodada de 20 s.
        if (m_discovering.exchange(true)) {
            m_varrer_agora = true;
            return true;
        }
        m_discovery = std::thread([this] { discovery_loop(); });
        return true;
    }
    m_discovering = false;
    if (m_discovery.joinable())
        m_discovery.join();
    return true;
}

std::string FilunaBambuLanAgent::modelo_pela_serie(const std::string& serie)
{
    static const std::pair<const char*, const char*> tabela[] = {
        {"00M", "BL-P001"}, {"00W", "BL-P002"}, {"03W", "C13"}, {"01S", "C11"}, {"01P", "C12"},
        {"030", "N1"},      {"039", "N2S"},     {"094", "O1D"}, {"22E", "N7"},  {"26A", "N9"},
    };
    for (const auto& [prefixo, modelo] : tabela)
        if (serie.rfind(prefixo, 0) == 0)
            return modelo;
    return std::string();
}

void FilunaBambuLanAgent::anunciar(const std::string& js)
{
    OnMsgArrivedFn fn;
    {
        std::lock_guard<std::recursive_mutex> lock(m_mutex);
        const std::string serial = nlohmann::json::parse(js).value("dev_id", "");
        m_seen[serial]           = js;
        fn                       = m_on_ssdp;
    }
    if (fn)
        fn(js);
}

void FilunaBambuLanAgent::varrer_rede()
{
    for (const std::string& ip : Filuna::portas_abertas(Filuna::enderecos_locais(), 8883, std::chrono::milliseconds(900))) {
        if (!m_discovering)
            return;
        // Já identificada (série lida antes): anuncia de novo, sem refazer o TLS. Sem o SSDP (firewall, rede
        // pública) a varredura é o único anúncio; se ela anunciasse cada IP uma vez só, a impressora excluída e
        // procurada de novo, ou achada enquanto outra marca estava ativa (anúncio sem destino), não voltava mais.
        std::string conhecida;
        {
            std::lock_guard<std::recursive_mutex> lock(m_mutex);
            for (const auto& [serial, js] : m_seen)
                if (nlohmann::json::parse(js, nullptr, false).value("dev_ip", "") == ip)
                    conhecida = js;
        }
        if (!conhecida.empty()) {
            anunciar(conhecida);
            continue;
        }
        const std::string serie = Filuna::cn_do_certificado(ip, 8883);
        if (serie.size() < 10 || serie.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789") != std::string::npos)
            continue;
        nlohmann::json j;
        j["dev_id"]       = serie;
        j["dev_ip"]       = ip;
        j["dev_type"]     = modelo_pela_serie(serie);
        j["dev_name"]     = serie;
        j["dev_signal"]   = "0";
        j["connect_type"] = "lan";
        j["bind_state"]   = "free";
        j["sec_link"]     = "secure";
        j["ssdp_version"] = "v1";
        BOOST_LOG_TRIVIAL(info) << "FilunaBambuLanAgent: impressora achada pela porta 8883 (modelo " << modelo_pela_serie(serie) << ")";
        anunciar(j.dump());
    }
}

void FilunaBambuLanAgent::discovery_loop()
{
    namespace net = boost::asio;
    using udp     = net::ip::udp;
    net::io_context              ioc;
    std::unique_ptr<udp::socket> sock;
    try {
        sock = std::make_unique<udp::socket>(ioc);
        sock->open(udp::v4());
        sock->set_option(udp::socket::reuse_address(true));
        sock->bind(udp::endpoint(udp::v4(), m_ports.ssdp));
        sock->non_blocking(true);
    } catch (const std::exception& e) {
        // porta 2021 ocupada (ex.: Bambu Studio aberto): segue só com a varredura da porta 8883
        BOOST_LOG_TRIVIAL(warning) << "FilunaBambuLanAgent: anúncio SSDP indisponível (" << e.what() << "); procurando pela porta 8883";
        sock.reset();
    }
    char buf[2048];
    auto ultima_varredura = std::chrono::steady_clock::now() - std::chrono::seconds(15); // primeira em ~5 s
    while (m_discovering) {
        if (m_varrer_agora.exchange(false) || std::chrono::steady_clock::now() - ultima_varredura > std::chrono::seconds(20)) {
            varrer_rede();
            ultima_varredura = std::chrono::steady_clock::now();
        }
        if (!sock) {
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
            continue;
        }
        udp::endpoint             from;
        boost::system::error_code ec;
        const std::size_t         n = sock->receive_from(net::buffer(buf), from, 0, ec);
        if (ec == net::error::would_block) {
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
            continue;
        }
        if (ec) {
            BOOST_LOG_TRIVIAL(warning) << "FilunaBambuLanAgent: anúncio SSDP parou: " << ec.message();
            sock.reset();
            continue;
        }
        const std::string js = ssdp_to_discovery_json(std::string(buf, n), from.address().to_string());
        if (!js.empty())
            anunciar(js);
    }
}

int FilunaBambuLanAgent::bind_detect(std::string dev_ip, std::string, detectResult& detect)
{
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    for (const auto& [serial, js] : m_seen) {
        const auto j = nlohmann::json::parse(js, nullptr, false);
        if (j.value("dev_ip", "") == dev_ip) {
            detect.dev_id       = serial;
            detect.model_id     = j.value("dev_type", "");
            detect.dev_name     = j.value("dev_name", serial);
            detect.version      = j.value("ssdp_version", "");
            detect.connect_type = "lan";
            detect.bind_state   = j.value("bind_state", "free");
            detect.result_msg   = "ok";
            return BAMBU_NETWORK_SUCCESS;
        }
    }
    detect.result_msg = "impressora não anunciada na rede";
    return BAMBU_NETWORK_ERR_CONNECT_FAILED;
}

int         FilunaBambuLanAgent::set_server_callback(OnServerErrFn fn) { m_on_server_err = std::move(fn); return BAMBU_NETWORK_SUCCESS; }
std::string FilunaBambuLanAgent::get_user_selected_machine() { std::lock_guard<std::recursive_mutex> l(m_mutex); return m_selected; }
int FilunaBambuLanAgent::set_user_selected_machine(std::string dev_id) { std::lock_guard<std::recursive_mutex> l(m_mutex); m_selected = std::move(dev_id); return BAMBU_NETWORK_SUCCESS; }

bool FilunaBambuLanAgent::upload_ftps(const PrintParams& p, const std::string& local_path, const std::string& remote_name,
                                      OnUpdateStatusFn update_fn, WasCancelledFn cancel_fn, std::string& error)
{
    // O envio mora em FilunaFtps.hpp: prazo em cada etapa e o fechamento que a A1 aceita (ensaiado no emulador).
    FilunaFtps::Envio e;
    {
        std::lock_guard<std::recursive_mutex> lock(m_mutex);
        e.ip    = p.dev_ip.empty() ? m_dev_ip : p.dev_ip;
        e.senha = p.password.empty() ? m_access_code : p.password;
    }
    e.porta         = m_ports.ftps;
    e.tls           = m_ports.tls;
    e.usuario       = p.username.empty() ? std::string("bblp") : p.username;
    e.arquivo_local = local_path;
    e.nome_remoto   = remote_name;
    if (update_fn)
        e.progresso = [&update_fn](int pct) { update_fn(PrintingStageUpload, pct, ""); };
    if (cancel_fn)
        e.cancelado = [&cancel_fn] { return cancel_fn(); };
    e.registro = [](const std::string& etapa) { BOOST_LOG_TRIVIAL(info) << "Filuna Bambu FTPS: " << etapa; };
    error      = FilunaFtps::enviar(e);
    if (error.empty())
        return true;
    error = "falha no envio FTPS: " + error;
    BOOST_LOG_TRIVIAL(error) << "Filuna Bambu FTPS: " << error;
    return false;
}

bool FilunaBambuLanAgent::upload_emmc(const PrintParams& p, const std::string& local_path, const std::string& remote_name,
                                      OnUpdateStatusFn update_fn, WasCancelledFn cancel_fn, std::string& error)
{
    FilunaBambuEmmc::Envio e;
    {
        std::lock_guard<std::recursive_mutex> lock(m_mutex);
        e.ip     = p.dev_ip.empty() ? m_dev_ip : p.dev_ip;
        e.codigo = p.password.empty() ? m_access_code : p.password;
    }
    e.arquivo_local = local_path;
    e.nome_remoto   = remote_name;
    if (update_fn)
        e.progresso = [&update_fn](int pct) { update_fn(PrintingStageUpload, pct, ""); };
    if (cancel_fn)
        e.cancelado = [&cancel_fn] { return cancel_fn(); };
    e.registro = [](const std::string& etapa) { BOOST_LOG_TRIVIAL(info) << "Filuna Bambu memória interna: " << etapa; };
    error      = FilunaBambuEmmc::enviar(e);
    if (error.empty())
        return true;
    error = "falha no envio para a memória interna: " + error;
    BOOST_LOG_TRIVIAL(error) << "Filuna Bambu memória interna: " << error;
    return false;
}

bool FilunaBambuLanAgent::enviar_arquivo(const PrintParams& params, OnUpdateStatusFn update_fn, WasCancelledFn cancel_fn, bool& emmc,
                                         std::string& remote, std::string& nome_emmc, std::string& error)
{
    const std::string local = params.filename;
    remote = sanitize(params.dst_file.empty() ? boost::filesystem::path(local).filename().string() : params.dst_file);
    // Memória interna (porta 6000) só aceita .gcode.3mf. O 3MF do projeto já é; o G-code solto da Farm, da impressão de
    // teste e do envio direto do Filuna é empacotado como a mesa 1 (FilunaGcode3mf), como a P2S do Fernando pediu.
    nome_emmc                = remote;
    std::string local_emmc   = local, embrulho;
    if (boost::iends_with(nome_emmc, ".gcode") || boost::iends_with(nome_emmc, ".gco")) {
        nome_emmc = boost::filesystem::path(nome_emmc).stem().string() + ".gcode.3mf";
        embrulho  = local + ".filuna.3mf";
    } else if (!boost::iends_with(nome_emmc, ".gcode.3mf") && boost::iends_with(nome_emmc, ".3mf"))
        nome_emmc = nome_emmc.substr(0, nome_emmc.size() - 4) + ".gcode.3mf";
    // A1, A1 mini, P1 e X1 não têm memória interna: nelas a porta 6000 não responde e só confundia a mensagem de erro.
    const bool tem_emmc  = !sem_memoria_interna(modelo_pela_serie(params.dev_id));
    bool       pode_emmc = tem_emmc && boost::iends_with(nome_emmc, ".gcode.3mf");
    // Começa pelo que a impressora indicou: sem cartão (try_emmc_print, ou "sdcard": false nas mensagens dela) vai direto
    // para a memória interna; senão o cartão. Se falhar, tenta o outro (a Farm e o teste não sabem se há cartão).
    emmc = pode_emmc && (params.try_emmc_print || m_sem_cartao.load());
    const auto emmc_agora = [&](std::string& erro) {
        if (!embrulho.empty() && local_emmc == local) {
            const std::string falha = FilunaGcode3mf::embrulhar(local, embrulho);
            if (!falha.empty()) {
                erro = falha;
                return false;
            }
            local_emmc = embrulho;
        }
        return upload_emmc(params, local_emmc, nome_emmc, update_fn, cancel_fn, erro);
    };
    std::string outro;
    bool        ok = emmc ? emmc_agora(error) : upload_ftps(params, local, remote, update_fn, cancel_fn, error);
    if (!ok && pode_emmc && !(cancel_fn && cancel_fn())) {
        emmc = !emmc;
        ok   = emmc ? emmc_agora(outro) : upload_ftps(params, local, remote, update_fn, cancel_fn, outro);
        if (!ok)
            error += "; " + outro;
    } else if (!ok && !tem_emmc && !(cancel_fn && cancel_fn())) {
        // Sem memória interna, o cartão é o único caminho: uma queda no meio da transferência ganha mais uma tentativa.
        BOOST_LOG_TRIVIAL(info) << "Filuna Bambu FTPS: nova tentativa depois de " << error;
        ok = upload_ftps(params, local, remote, update_fn, cancel_fn, outro);
        if (!ok)
            error = outro + " (2 tentativas). Confira se o cartão microSD está colocado na impressora e tem espaço livre";
    }
    if (!embrulho.empty()) {
        boost::system::error_code ec;
        boost::filesystem::remove(embrulho, ec);
    }
    if (ok) {
        std::string dev;
        {
            std::lock_guard<std::recursive_mutex> lock(m_mutex);
            dev = params.dev_id.empty() ? m_dev_id : params.dev_id;
            if (!emmc) { // memória interna não entra: só o cartão enche com o que o Filuna manda
                m_apagar_depois  = remote;
                m_viu_imprimindo = false;
            }
        }
        guardar_copia(dev, local, emmc ? nome_emmc : remote);
    }
    BOOST_LOG_TRIVIAL(info) << "Filuna Bambu envio " << (ok ? "ok" : "falhou") << " por " << (emmc ? "memória interna (" + nome_emmc + ")" : "cartão")
                            << (error.empty() ? std::string() : ": " + error);
    return ok;
}

int FilunaBambuLanAgent::start_local_print(PrintParams params, OnUpdateStatusFn update_fn, WasCancelledFn cancel_fn)
{
    if (update_fn)
        update_fn(PrintingStageCreate, 0, "");
    bool        emmc = false;
    std::string remote, nome_emmc, error;
    if (!enviar_arquivo(params, update_fn, cancel_fn, emmc, remote, nome_emmc, error)) {
        if (update_fn)
            update_fn(PrintingStageERROR, BAMBU_NETWORK_ERR_FTP_UPLOAD_FAILED, error);
        return BAMBU_NETWORK_ERR_FTP_UPLOAD_FAILED;
    }
    if (update_fn)
        update_fn(PrintingStageSending, 0, "");
    if (emmc && nome_emmc != remote && !boost::iends_with(remote, ".3mf"))
        params.plate_index = 1; // G-code solto empacotado: é sempre a mesa 1 do arquivo
    const std::string cmd = emmc ? project_file_command(params, nome_emmc, FilunaBambuEmmc::endereco(nome_emmc)) : project_file_command(params, remote);
    const std::string seq = nlohmann::json::parse(cmd, nullptr, false)["print"].value("sequence_id", std::string());
    {
        std::lock_guard<std::mutex> l(m_resposta_mtx);
        m_resposta_seq = seq;
        m_resposta.clear();
    }
    if (send_message_to_printer(params.dev_id, cmd, 0, 0) != BAMBU_NETWORK_SUCCESS) {
        if (update_fn)
            update_fn(PrintingStageERROR, BAMBU_NETWORK_ERR_CONNECT_FAILED, "impressora desconectada");
        return BAMBU_NETWORK_ERR_CONNECT_FAILED;
    }
    // Espera a impressora responder ao pedido (até 15 s). Antes o envio dava certo assim que o pedido saía, mesmo se a
    // impressora recusasse. Sem resposta no tempo (firmware que não responde), segue como antes.
    std::string resposta;
    {
        std::unique_lock<std::mutex> l(m_resposta_mtx);
        m_resposta_cv.wait_for(l, std::chrono::seconds(15), [this] { return !m_resposta.empty(); });
        resposta = m_resposta;
        m_resposta_seq.clear();
    }
    if (!resposta.empty()) {
        const nlohmann::json r = nlohmann::json::parse(resposta, nullptr, false);
        const std::string    resultado = r.is_object() ? boost::to_lower_copy(r.value("result", std::string())) : std::string();
        if (resultado == "fail" || resultado == "failed") {
            const std::string motivo = "a impressora recusou a impressão" + (r.value("reason", std::string()).empty() ? std::string() : ": " + r.value("reason", std::string())) +
                                       (r.contains("err_code") ? " (código " + r["err_code"].dump() + ")" : std::string());
            BOOST_LOG_TRIVIAL(error) << "Filuna Bambu: " << motivo;
            if (update_fn)
                update_fn(PrintingStageERROR, BAMBU_NETWORK_ERR_PRINT_LP_PUBLISH_MSG_FAILED, motivo);
            return BAMBU_NETWORK_ERR_PRINT_LP_PUBLISH_MSG_FAILED;
        }
    } else
        BOOST_LOG_TRIVIAL(warning) << "Filuna Bambu: a impressora não respondeu ao pedido de impressão em 15 s; segue";
    if (update_fn)
        update_fn(PrintingStageFinished, 0, "");
    return BAMBU_NETWORK_SUCCESS;
}

int FilunaBambuLanAgent::start_print(PrintParams params, OnUpdateStatusFn update_fn, WasCancelledFn cancel_fn, OnWaitFn)
{
    return start_local_print(std::move(params), std::move(update_fn), std::move(cancel_fn));
}

int FilunaBambuLanAgent::start_local_print_with_record(PrintParams params, OnUpdateStatusFn update_fn, WasCancelledFn cancel_fn, OnWaitFn)
{
    return start_local_print(std::move(params), std::move(update_fn), std::move(cancel_fn));
}

int FilunaBambuLanAgent::start_send_gcode_to_sdcard(PrintParams params, OnUpdateStatusFn update_fn, WasCancelledFn cancel_fn, OnWaitFn)
{
    // "Só enviar": vai para o cartão ou, sem cartão, para a memória interna (a impressora mostra o arquivo lá).
    bool        emmc = false;
    std::string remote, nome_emmc, error;
    if (!enviar_arquivo(params, update_fn, cancel_fn, emmc, remote, nome_emmc, error)) {
        if (update_fn)
            update_fn(PrintingStageERROR, BAMBU_NETWORK_ERR_FTP_UPLOAD_FAILED, error);
        return BAMBU_NETWORK_ERR_FTP_UPLOAD_FAILED;
    }
    if (update_fn)
        update_fn(PrintingStageFinished, 0, "");
    return BAMBU_NETWORK_SUCCESS;
}

int FilunaBambuLanAgent::start_sdcard_print(PrintParams params, OnUpdateStatusFn update_fn, WasCancelledFn)
{
    const std::string remote = sanitize(params.dst_file.empty() ? params.ftp_file : params.dst_file);
    const int         rc     = send_message_to_printer(params.dev_id, project_file_command(params, remote), 0, 0);
    if (update_fn)
        update_fn(rc == BAMBU_NETWORK_SUCCESS ? PrintingStageFinished : PrintingStageERROR, rc, "");
    return rc;
}

void FilunaBambuLanAgent::dispatch_local_connect(int state, const std::string& dev_id, const std::string& msg)
{
    OnLocalConnectedFn fn;
    QueueOnMainFn      q;
    {
        std::lock_guard<std::recursive_mutex> lock(m_mutex);
        fn = m_on_local_connect;
        q  = m_queue_on_main;
    }
    if (!fn)
        return;
    auto call = [fn, state, dev_id, msg] { fn(state, dev_id, msg); };
    q ? q(call) : call();
}

void FilunaBambuLanAgent::dispatch_message(const std::string& dev_id, const std::string& payload)
{
    // Resposta ao pedido de impressão que está esperando (mesmo sequence_id, comando project_file).
    if (payload.find("\"project_file\"") != std::string::npos) {
        const nlohmann::json j = nlohmann::json::parse(payload, nullptr, false);
        if (j.is_object() && j.contains("print") && j["print"].is_object() && j["print"].value("command", std::string()) == "project_file" &&
            j["print"].contains("result")) {
            std::lock_guard<std::mutex> l(m_resposta_mtx);
            const nlohmann::json& p = j["print"];
            const std::string     s = p.contains("sequence_id") ? (p["sequence_id"].is_string() ? p["sequence_id"].get<std::string>() : p["sequence_id"].dump()) : "";
            if (!m_resposta_seq.empty() && (s.empty() || s == m_resposta_seq)) {
                m_resposta = p.dump();
                m_resposta_cv.notify_all();
            }
        }
    }
    // Raio X: relatório completo (push_status juntos, pois a P1/A1 só manda o que mudou) e versões dos módulos
    if (payload.find("\"push_status\"") != std::string::npos || payload.find("\"get_version\"") != std::string::npos) {
        const nlohmann::json j = nlohmann::json::parse(payload, nullptr, false);
        if (j.is_object() && j.contains("print") && j["print"].is_object() && j["print"].value("command", std::string()) == "push_status") {
            static std::mutex                            mtx;
            static std::map<std::string, nlohmann::json> juntos;
            std::lock_guard<std::mutex>                  l(mtx);
            nlohmann::json&                              r = juntos[dev_id];
            if (!r.is_object())
                r = nlohmann::json::object();
            r.merge_patch(j["print"]);
            Filuna::set_bruto(dev_id, r.dump());
            const std::string estado = r.value("gcode_state", std::string());
            std::string       apagar;
            {
                std::lock_guard<std::recursive_mutex> lock(m_mutex);
                if (!m_apagar_depois.empty()) {
                    if (estado == "RUNNING" || estado == "PREPARE" || estado == "PAUSE")
                        m_viu_imprimindo = true;
                    else if (m_viu_imprimindo && (estado == "FINISH" || estado == "FAILED")) {
                        apagar = m_apagar_depois;
                        m_apagar_depois.clear();
                        m_viu_imprimindo = false;
                    }
                }
            }
            if (!apagar.empty())
                apagar_do_cartao(apagar);
        } else if (j.is_object() && j.contains("info") && j["info"].is_object() && j["info"].value("command", std::string()) == "get_version") {
            nlohmann::json d = nlohmann::json::parse(Filuna::diag(dev_id), nullptr, false);
            if (!d.is_object())
                d = nlohmann::json::object();
            d["versoes"] = j["info"].value("module", nlohmann::json::array());
            d["em"]      = (long long) std::time(nullptr);
            Filuna::set_diag(dev_id, d.dump());
        }
    }
    // A impressora diz se tem cartão: sem ele, o próximo envio já começa pela memória interna (sem esperar o FTPS falhar).
    if (payload.find("\"sdcard\"") != std::string::npos) {
        if (payload.find("\"sdcard\":false") != std::string::npos || payload.find("\"sdcard\": false") != std::string::npos)
            m_sem_cartao = true;
        else if (payload.find("\"sdcard\":true") != std::string::npos || payload.find("\"sdcard\": true") != std::string::npos)
            m_sem_cartao = false;
    }
    // Modo Desenvolvedor e câmera (relatório), e a resposta real de qualquer comando (result/reason/err_code).
    if (payload.find("\"push_status\"") != std::string::npos)
        ler_relatorio(payload);
    const std::string entregue = tratar_resposta(dev_id, payload);
    OnMessageFn   local, cloud;
    QueueOnMainFn q;
    {
        std::lock_guard<std::recursive_mutex> lock(m_mutex);
        local = m_on_local_message;
        cloud = m_on_message;
        q     = m_queue_on_main;
    }
    auto call = [local, cloud, dev_id, payload = entregue] {
        if (local)
            local(dev_id, payload);
        else if (cloud)
            cloud(dev_id, payload);
    };
    q ? q(call) : call();
}

namespace {
std::atomic<bool> s_apagar_apos_imprimir{true};
std::atomic<bool> s_erro_so_no_filuna{false};

std::string texto_json(const nlohmann::json& v)
{
    if (v.is_string())
        return v.get<std::string>();
    if (v.is_number_integer())
        return std::to_string(v.get<long long>());
    if (v.is_number())
        return v.dump();
    return std::string();
}

long long numero_json(const nlohmann::json& v)
{
    if (v.is_number_integer())
        return v.get<long long>();
    if (v.is_number())
        return (long long) v.get<double>();
    if (v.is_string()) {
        const std::string s = v.get<std::string>();
        char*             fim = nullptr;
        const long long   n   = std::strtoll(s.c_str(), &fim, 0); // aceita "0x05024007" e decimal
        return fim != s.c_str() ? n : 0;
    }
    return 0;
}

// Grupos de comando do protocolo (OpenBambuAPI mqtt.md): a resposta volta no mesmo grupo do pedido.
const char* const GRUPOS[] = {"print", "system", "info", "camera", "xcam", "upgrade", "pushing"};
} // namespace

std::string FilunaBambuLanAgent::comando_eixo(const std::string& axis, double unit, double input_val, int speed, bool is_core_xy,
                                              bool supports_mqtt_axis_control, int sequence_id)
{
    if (axis != "X" && axis != "Y" && axis != "Z" && axis != "E")
        return std::string();
    nlohmann::json j;
    // Igual ao Bambu Studio (src/slic3r/GUI/DeviceCore/DevAxisCtrl.cpp, DevAxis::Ctrl_Axis).
    if (supports_mqtt_axis_control) { // como o Bambu Studio: vale também para o E
        int dir = input_val > 0 ? 1 : -1;
        if (!is_core_xy && (axis == "Y" || axis == "Z"))
            dir = -dir;
        j["print"]["command"]     = "xyz_ctrl";
        j["print"]["axis"]        = axis;
        j["print"]["dir"]         = dir;
        j["print"]["mode"]        = std::abs(input_val) >= 10 ? 1 : 0; // 1 = passo de 10 mm, 0 = passo de 1 mm
        j["print"]["sequence_id"] = std::to_string(sequence_id);
        return j.dump();
    }
    double value = input_val;
    if (!is_core_xy && (axis == "Y" || axis == "Z"))
        value = -input_val;
    char cmd[256];
    if (axis == "E")
        std::snprintf(cmd, sizeof(cmd), "M83 \nG0 %s%0.1f F%d\n", axis.c_str(), value * unit, speed);
    else
        std::snprintf(cmd, sizeof(cmd), "M211 S \nM211 X1 Y1 Z1\nM1002 push_ref_mode\nG91 \nG1 %s%0.1f F%d\nM1002 pop_ref_mode\nM211 R\n",
                      axis.c_str(), value * unit, speed);
    j["print"]["command"]     = "gcode_line";
    j["print"]["param"]       = std::string(cmd);
    j["print"]["sequence_id"] = std::to_string(sequence_id);
    return j.dump();
}

int FilunaBambuLanAgent::command_axis_control(std::string dev_id, std::string axis, double unit, double input_val, int speed, bool is_core_xy,
                                              bool supports_mqtt_axis_control, int sequence_id, bool lan_mode)
{
    const std::string cmd = comando_eixo(axis, unit, input_val, speed, is_core_xy, supports_mqtt_axis_control, sequence_id);
    if (cmd.empty())
        return -1;
    return lan_mode ? send_message_to_printer(dev_id, cmd, 0, 0) : send_message(dev_id, cmd, 0, 0);
}

std::string FilunaBambuLanAgent::RespostaComando::texto() const
{
    if (!valida)
        return motivo.empty() ? std::string("A impressora não respondeu ao comando.") : motivo;
    if (ok)
        return "A impressora confirmou o comando.";
    if (precisa_modo_desenvolvedor)
        return "A impressora recusou: ligue o Modo LAN e o Modo Desenvolvedor na tela da impressora para o Filuna comandar.";
    return motivo.empty() ? std::string("A impressora recusou o comando.") : "A impressora recusou o comando: " + motivo;
}

FilunaBambuLanAgent::RespostaComando FilunaBambuLanAgent::ler_resposta(const std::string& payload)
{
    RespostaComando r;
    if (payload.find("\"result\"") == std::string::npos)
        return r;
    const nlohmann::json j = nlohmann::json::parse(payload, nullptr, false);
    if (!j.is_object())
        return r;
    for (const char* g : GRUPOS) {
        if (!j.contains(g) || !j[g].is_object())
            continue;
        const nlohmann::json& p = j[g];
        const std::string     comando = p.contains("command") ? texto_json(p["command"]) : std::string();
        if (comando == "push_status" || !p.contains("result"))
            continue; // relatório não é resposta
        r.valida      = true;
        r.grupo       = g;
        r.comando     = comando;
        r.sequence_id = p.contains("sequence_id") ? texto_json(p["sequence_id"]) : std::string();
        const std::string res = boost::to_lower_copy(texto_json(p["result"]));
        r.ok          = res == "success" || res == "ok";
        r.motivo      = p.contains("reason") ? texto_json(p["reason"]) : std::string();
        r.err_code    = p.contains("err_code") ? numero_json(p["err_code"]) : 0;
        if (r.ok && r.err_code != 0)
            r.ok = false;
        r.precisa_modo_desenvolvedor = !r.ok && (r.err_code == 0x05024007 || r.err_code == 0x05024009 ||
                                                 boost::icontains(r.motivo, "verify failed"));
        return r;
    }
    return r;
}

int FilunaBambuLanAgent::ler_exige_assinatura(const std::string& fun_hex, long long flag3, bool tem_flag3)
{
    std::string hex = fun_hex;
    if (boost::istarts_with(hex, "0x"))
        hex = hex.substr(2);
    if (!hex.empty()) {
        // bit 29 (MQTT_SIGNATURE_REQUIRED, ha-bambulab const.py): dígito hexadecimal 7 a partir do fim, bit 1 dele
        const std::size_t pos = 29 / 4;
        if (hex.size() <= pos)
            return 0;
        const char c = hex[hex.size() - 1 - pos];
        int        v = 0;
        if (c >= '0' && c <= '9')
            v = c - '0';
        else if (c >= 'a' && c <= 'f')
            v = c - 'a' + 10;
        else if (c >= 'A' && c <= 'F')
            v = c - 'A' + 10;
        else
            return -1;
        return (v >> (29 % 4)) & 1;
    }
    if (tem_flag3)
        return (flag3 & 0x10) != 0 ? 1 : 0; // AUTHORIZATION_CONTROL_ENABLED (ha-bambulab const.py)
    return -1;
}

void FilunaBambuLanAgent::ler_relatorio(const std::string& payload)
{
    const nlohmann::json j = nlohmann::json::parse(payload, nullptr, false);
    if (!j.is_object() || !j.contains("print") || !j["print"].is_object())
        return;
    const nlohmann::json& p = j["print"];
    if (p.value("command", std::string()) != "push_status")
        return;
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    if (p.contains("fun") && p["fun"].is_string())
        m_fun = p["fun"].get<std::string>();
    if (p.contains("flag3") && p["flag3"].is_number()) {
        m_flag3     = numero_json(p["flag3"]);
        m_tem_flag3 = true;
    }
    if (p.contains("fun") || p.contains("flag3")) {
        const int antes = m_exige_assinatura.exchange(ler_exige_assinatura(m_fun, m_flag3, m_tem_flag3));
        if (antes != m_exige_assinatura.load())
            BOOST_LOG_TRIVIAL(info) << "Filuna Bambu: Modo Desenvolvedor "
                                    << (m_exige_assinatura.load() == 1 ? "desligado (a impressora só aceita comando assinado)" :
                                        m_exige_assinatura.load() == 0 ? "ligado ou firmware sem trava" : "desconhecido");
    }
    if (p.contains("ipcam") && p["ipcam"].is_object() && p["ipcam"].contains("rtsp_url") && p["ipcam"]["rtsp_url"].is_string())
        m_rtsp_url = p["ipcam"]["rtsp_url"].get<std::string>();
}

std::string FilunaBambuLanAgent::tipo_camera(const std::string& modelo, const std::string& rtsp_url)
{
    // Modelos do catálogo do Filuna. Fontes: OpenBambuAPI video.md; ha-bambulab models.py (CAMERA_RTSP / CAMERA_IMAGE).
    static const char* const jpeg[] = {"N1", "N2S", "N9", "C11", "C12"};                                     // A1 mini, A1, A2L, P1P, P1S
    static const char* const rtsp[] = {"BL-P001", "BL-P002", "C13", "N7", "N6", "N10", "O1C", "O1C2", "O1D", "O1E", "O1S"}; // X1C, X1, X1E, P2S, X2D, H3C, H2C, H2D, H2D Pro, H2S
    for (const char* m : jpeg)
        if (modelo == m)
            return "jpeg_6000";
    for (const char* m : rtsp)
        if (modelo == m)
            return boost::istarts_with(rtsp_url, "rtsps://") || rtsp_url.empty() ? "rtsps_322" : "desligada";
    // Modelo fora da lista: o relatório decide (rtsps:// = RTSPS; o resto não se sabe sem a impressora).
    return boost::istarts_with(rtsp_url, "rtsps://") ? "rtsps_322" : std::string();
}

std::string FilunaBambuLanAgent::tipo_camera() const
{
    std::lock_guard<std::recursive_mutex> lock(const_cast<std::recursive_mutex&>(m_mutex));
    return tipo_camera(modelo_pela_serie(m_dev_id), m_rtsp_url);
}

void FilunaBambuLanAgent::set_on_resposta_fn(OnRespostaFn fn)
{
    std::lock_guard<std::mutex> l(m_cmd_mtx);
    m_on_resposta = std::move(fn);
}

void FilunaBambuLanAgent::set_erro_so_no_filuna(bool ligar) { s_erro_so_no_filuna = ligar; }

bool FilunaBambuLanAgent::resposta_de(const std::string& sequence_id, RespostaComando& r)
{
    std::lock_guard<std::mutex> l(m_cmd_mtx);
    auto                        it = m_respostas.find(sequence_id);
    if (it == m_respostas.end())
        return false;
    r = it->second;
    return true;
}

std::string FilunaBambuLanAgent::tratar_resposta(const std::string& dev_id, const std::string& payload)
{
    const RespostaComando r = ler_resposta(payload);
    if (!r.valida)
        return payload;
    // Registro sem dado da impressora (série, IP): só o comando e o resultado.
    BOOST_LOG_TRIVIAL(info) << "Filuna Bambu resposta: " << r.grupo << "." << r.comando << " " << (r.ok ? "aceito" : "recusado")
                            << (r.motivo.empty() ? std::string() : " (" + r.motivo + ")")
                            << (r.err_code ? " código " + std::to_string(r.err_code) : std::string());
    OnRespostaFn fn;
    {
        std::lock_guard<std::mutex> l(m_cmd_mtx);
        if (!r.sequence_id.empty()) {
            if (m_respostas.find(r.sequence_id) == m_respostas.end())
                m_ordem_respostas.push_back(r.sequence_id);
            m_respostas[r.sequence_id] = r;
            while (m_ordem_respostas.size() > 64) {
                m_respostas.erase(m_ordem_respostas.front());
                m_ordem_respostas.pop_front();
            }
        }
        fn = m_on_resposta;
    }
    m_cmd_cv.notify_all();
    if (fn)
        fn(dev_id, r);
    if (!s_erro_so_no_filuna || r.err_code == 0)
        return payload;
    // A tela do Filuna mostra o erro: tira o err_code do que vai ao DeviceManager (que abriria a janela do Orca).
    nlohmann::json j = nlohmann::json::parse(payload, nullptr, false);
    if (j.is_object() && j.contains(r.grupo) && j[r.grupo].is_object()) {
        j[r.grupo].erase("err_code");
        j[r.grupo].erase("err_index");
        return j.dump();
    }
    return payload;
}

FilunaBambuLanAgent::RespostaComando FilunaBambuLanAgent::enviar_e_esperar(const std::string& dev_id, const std::string& json_cmd, int prazo_ms)
{
    RespostaComando r;
    nlohmann::json  j = nlohmann::json::parse(json_cmd, nullptr, false);
    std::string     grupo;
    if (j.is_object())
        for (const char* g : GRUPOS)
            if (j.contains(g) && j[g].is_object()) {
                grupo = g;
                break;
            }
    if (grupo.empty()) {
        r.motivo = "Comando inválido.";
        return r;
    }
    std::string seq = j[grupo].contains("sequence_id") ? texto_json(j[grupo]["sequence_id"]) : std::string();
    if (seq.empty()) {
        static std::atomic<unsigned> n{unsigned(std::time(nullptr) % 100000) * 10 + 7};
        seq                         = std::to_string(++n);
        j[grupo]["sequence_id"] = seq;
    }
    {
        std::lock_guard<std::mutex> l(m_cmd_mtx);
        m_respostas.erase(seq); // uma resposta velha com o mesmo número não vale para este pedido
    }
    if (send_message_to_printer(dev_id, j.dump(), 0, 0) != BAMBU_NETWORK_SUCCESS) {
        r.motivo = "A impressora está desconectada.";
        return r;
    }
    std::unique_lock<std::mutex> l(m_cmd_mtx);
    m_cmd_cv.wait_for(l, std::chrono::milliseconds(std::max(0, prazo_ms)), [&] { return m_respostas.count(seq) > 0; });
    auto it = m_respostas.find(seq);
    if (it != m_respostas.end())
        return it->second;
    r.sequence_id = seq;
    r.comando     = j[grupo].value("command", std::string());
    r.grupo       = grupo;
    r.motivo      = "A impressora não respondeu ao comando a tempo.";
    return r;
}

void FilunaBambuLanAgent::set_apagar_apos_imprimir(bool ligar) { s_apagar_apos_imprimir = ligar; }

void FilunaBambuLanAgent::apagar_do_cartao(const std::string& nome)
{
    if (!s_apagar_apos_imprimir || nome.empty())
        return;
    FilunaFtps::Envio e;
    {
        std::lock_guard<std::recursive_mutex> lock(m_mutex);
        e.ip    = m_dev_ip;
        e.senha = m_access_code;
    }
    e.porta       = m_ports.ftps;
    e.tls         = m_ports.tls;
    e.nome_remoto = nome;
    e.so_apagar   = true;
    // Fora da linha das mensagens: o FTPS leva alguns segundos. Se falhar, o arquivo só fica no cartão (nada quebra).
    std::thread([e] {
        const std::string erro = FilunaFtps::enviar(e);
        BOOST_LOG_TRIVIAL(info) << "Filuna Bambu cartão: " << e.nome_remoto
                                << (erro.empty() ? " apagado depois da impressão" : " não apagado: " + erro);
    }).detach();
}

std::string FilunaBambuLanAgent::guardar_copia(const std::string& dev_id, const std::string& local, const std::string& nome)
{
    namespace fs = boost::filesystem;
    boost::system::error_code ec;
    const fs::path pasta = fs::path(data_dir()) / "filuna_impressos" / (dev_id.empty() ? std::string("impressora") : dev_id);
    fs::create_directories(pasta, ec);
    const fs::path destino = pasta / fs::path(nome).filename();
    fs::copy_file(local, destino, fs::copy_options::overwrite_existing, ec);
    if (ec) {
        BOOST_LOG_TRIVIAL(warning) << "Filuna: cópia de " << local << " não guardada: " << ec.message();
        return {};
    }
    // Guarda as 30 mais novas de cada impressora.
    std::vector<std::pair<std::time_t, fs::path>> todas;
    for (fs::directory_iterator it(pasta, ec), fim; !ec && it != fim; it.increment(ec))
        if (fs::is_regular_file(it->path(), ec))
            todas.emplace_back(fs::last_write_time(it->path(), ec), it->path());
    std::sort(todas.begin(), todas.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    for (std::size_t i = 30; i < todas.size(); ++i)
        fs::remove(todas[i].second, ec);
    return destino.string();
}

int FilunaBambuLanAgent::set_on_ssdp_msg_fn(OnMsgArrivedFn fn) { std::lock_guard<std::recursive_mutex> l(m_mutex); m_on_ssdp = std::move(fn); return 0; }
int FilunaBambuLanAgent::set_on_printer_connected_fn(OnPrinterConnectedFn fn) { std::lock_guard<std::recursive_mutex> l(m_mutex); m_on_connected = std::move(fn); return 0; }
int FilunaBambuLanAgent::set_on_subscribe_failure_fn(GetSubscribeFailureFn fn) { std::lock_guard<std::recursive_mutex> l(m_mutex); m_on_sub_fail = std::move(fn); return 0; }
int FilunaBambuLanAgent::set_on_message_fn(OnMessageFn fn) { std::lock_guard<std::recursive_mutex> l(m_mutex); m_on_message = std::move(fn); return 0; }
int FilunaBambuLanAgent::set_on_user_message_fn(OnMessageFn fn) { std::lock_guard<std::recursive_mutex> l(m_mutex); m_on_user_message = std::move(fn); return 0; }
int FilunaBambuLanAgent::set_on_local_connect_fn(OnLocalConnectedFn fn) { std::lock_guard<std::recursive_mutex> l(m_mutex); m_on_local_connect = std::move(fn); return 0; }
int FilunaBambuLanAgent::set_on_local_message_fn(OnMessageFn fn) { std::lock_guard<std::recursive_mutex> l(m_mutex); m_on_local_message = std::move(fn); return 0; }
int FilunaBambuLanAgent::set_queue_on_main_fn(QueueOnMainFn fn) { std::lock_guard<std::recursive_mutex> l(m_mutex); m_queue_on_main = std::move(fn); return 0; }

} // namespace Slic3r
