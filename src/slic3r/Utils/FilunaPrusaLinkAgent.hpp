#pragma once

// Filuna — agente LAN nativo da Prusa pela API PrusaLink v1 (MK4/MK4S, MK3.9, CORE One, XL, MINI),
// aberta e documentada pela Prusa: autenticação Digest (usuário "maker" e senha da tela) ou
// X-Api-Key; GET /api/v1/status; PUT /api/v1/files/usb/<arquivo> com Print-After-Upload;
// PUT /api/v1/job/<id>/pause|resume e DELETE /api/v1/job/<id>. O estado vira o "push_status"
// do DeviceManager. A PrusaLink não expõe cores do MMU nem comando de temperatura.
//
// 2.5.120 (agente Prusa): o que a PrusaLink do firmware Buddy aceita, conferido no código da Prusa
// (Prusa-Firmware-Buddy lib/WUI/link_content/prusa_link_api_v1.cpp) e no OpenAPI (Prusa-Link-Web
// spec/openapi.yaml): estado, trabalho (pausar/continuar/parar), arquivos (lista, envio, imprimir) e
// armazenamento. Não há temperatura, eixos, extrusão, luz, ventilador, velocidade, câmera nem parada de
// emergência na API da rede local do Buddy. Pedido da tela do Filuna ({"filuna": {...}}) que não existe
// devolve ORCA_NETWORK_ERR_CMD_NOT_SUPPORTED; comando automático do programa ({"print": ...}) continua
// ignorado em silêncio. Cada pedido real guarda o resultado (código HTTP + motivo em português simples).
// Tabela completa e provas: FILUNA/MARCAS/prusa.md.

#include <atomic>
#include <map>
#include <mutex>
#include <string>
#include <thread>

#include <nlohmann/json.hpp>

#include "IPrinterAgent.hpp"
#include "bambu_networking.hpp"

namespace Slic3r {

static constexpr char FILUNA_PRUSALINK_AGENT_ID[] = "filuna_prusalink";

class FilunaPrusaLinkAgent : public IPrinterAgent
{
public:
    explicit FilunaPrusaLinkAgent(std::string log_dir);
    ~FilunaPrusaLinkAgent() override;

    static AgentInfo get_agent_info_static();
    AgentInfo        get_agent_info() override { return get_agent_info_static(); }
    std::string      default_lan_username() const override { return "maker"; }

    void set_cloud_agent(std::shared_ptr<ICloudServiceAgent>) override {}
    int  send_message(std::string dev_id, std::string json_str, int qos, int flag) override;
    int  connect_printer(const PrinterConnectionParams& params) override;
    int  disconnect_printer() override;
    int  send_message_to_printer(std::string dev_id, std::string json_str, int qos, int flag) override;
    bool start_discovery(bool, bool) override { return true; } // a PrusaLink se anuncia por mDNS (Bonjour do Orca)
    int  bind_detect(std::string dev_ip, std::string sec_link, detectResult& detect) override;
    int  set_server_callback(OnServerErrFn) override { return 0; }
    std::string get_user_selected_machine() override;
    int         set_user_selected_machine(std::string dev_id) override;

    int start_print(PrintParams params, OnUpdateStatusFn update_fn, WasCancelledFn cancel_fn, OnWaitFn wait_fn) override;
    int start_local_print_with_record(PrintParams params, OnUpdateStatusFn update_fn, WasCancelledFn cancel_fn, OnWaitFn wait_fn) override;
    int start_send_gcode_to_sdcard(PrintParams params, OnUpdateStatusFn update_fn, WasCancelledFn cancel_fn, OnWaitFn wait_fn) override;
    int start_local_print(PrintParams params, OnUpdateStatusFn update_fn, WasCancelledFn cancel_fn) override;
    int start_sdcard_print(PrintParams params, OnUpdateStatusFn update_fn, WasCancelledFn cancel_fn) override;

    int set_on_ssdp_msg_fn(OnMsgArrivedFn fn) override;
    int set_on_printer_connected_fn(OnPrinterConnectedFn fn) override;
    int set_on_subscribe_failure_fn(GetSubscribeFailureFn) override { return 0; }
    int set_on_message_fn(OnMessageFn fn) override;
    int set_on_user_message_fn(OnMessageFn) override { return 0; }
    int set_on_local_connect_fn(OnLocalConnectedFn fn) override;
    int set_on_local_message_fn(OnMessageFn fn) override;
    int set_queue_on_main_fn(QueueOnMainFn fn) override;

    FilamentSyncMode get_filament_sync_mode() const override { return FilamentSyncMode::none; }

    void set_poll_ms(int ms) { m_poll_ms = ms; }

    // O que um pedido que chega em send_message_to_printer quer dizer (sem rede; testável).
    enum class Pedido { Automatico, Diagnostico, Pausar, Continuar, Parar, Arquivos, NaoExiste };
    // tipo = nome do controle pedido pela tela (para o motivo); vazio nos automáticos.
    static Pedido classificar(const nlohmann::json& cmd, std::string& tipo);

    // Resultado do último pedido real à impressora: o que foi, código HTTP (0 = sem resposta,
    // -1 = nada foi enviado) e o motivo em português simples, sem senha nem endereço.
    struct Resultado
    {
        std::string acao;
        int         http = -1;
        bool        ok   = false;
        std::string motivo;
    };
    Resultado ultimo_resultado();
    // Texto simples para o código HTTP de cada ação (pausar, continuar, parar, enviar, imprimir, arquivos).
    static std::string motivo_http(int http, const std::string& acao);
    // Armazenamento gravável e disponível em /api/v1/storage ("usb" no Buddy; "local" na PrusaLink do Raspberry).
    static std::string escolher_armazenamento(const nlohmann::json& storage);
    // Lista de /api/v1/files/<armazenamento>/ -> [{"nome","impresso_em","vezes","tempo_s"}] (8 mais recentes).
    static nlohmann::json arquivos_de(const nlohmann::json& pasta);
    // Prazo de cada pedido de controle, em segundos (a chamada é feita na linha da tela).
    static constexpr int PRAZO_CONTROLE_S = 10;

    static nlohmann::json to_push_status(const nlohmann::json& status);
    // Cabeçalho Authorization: Digest para o desafio WWW-Authenticate recebido (RFC 2617, qop=auth).
    static std::string digest_header(const std::string& challenge, const std::string& user, const std::string& password,
                                     const std::string& method, const std::string& uri, const std::string& cnonce, int nc);

private:
    // Requisição com Digest/X-Api-Key; devolve o código HTTP (0 = falha de rede)
    int  call(const std::string& method, const std::string& path, const std::string& body, std::string& reply,
              const std::map<std::string, std::string>& headers = {}, int prazo_s = 300);
    int  upload(const PrintParams& p, bool print, OnUpdateStatusFn u, std::string& error);
    int  comando_trabalho(Pedido p);
    int  pedir_arquivos();
    int  job_atual(int* http = nullptr); // GET /api/v1/job: número do trabalho em andamento (0 = nenhum)
    std::string armazenamento();
    void guardar(const std::string& acao, int http, bool ok, const std::string& motivo);
    void poll_loop();
    void dispatch(const std::string& payload);
    void dispatch_connect(int state, const std::string& msg);

    std::recursive_mutex m_mutex;
    std::string          m_ip, m_port = "80", m_user, m_password, m_api_key, m_dev_id, m_selected, m_challenge, m_storage;
    Resultado            m_resultado;
    int                  m_nc = 0, m_poll_ms = 1000, m_job_id = 0;
    std::atomic<bool>    m_polling{false};
    std::thread          m_poll;

    OnMsgArrivedFn       m_on_ssdp;
    OnPrinterConnectedFn m_on_connected;
    OnMessageFn          m_on_message, m_on_local_message;
    OnLocalConnectedFn   m_on_local_connect;
    QueueOnMainFn        m_queue_on_main;
};

} // namespace Slic3r
