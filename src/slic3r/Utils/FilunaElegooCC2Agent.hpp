#pragma once

// Filuna — agente LAN nativo da Elegoo Centauri Carbon 2, escrito a partir do protocolo do SDK
// aberto Elegoo-Link (Apache-2.0, adaptador elegoo_fdm_cc2): descoberta UDP 52700 {"method":7000},
// MQTT na porta 1883 (usuário "elegoo", senha = código de acesso), registro em
// elegoo/<sn>/api_register, pedidos em elegoo/<sn>/<cliente>/api_request e respostas/estado em
// .../api_response e elegoo/<sn>/api_status; envio do arquivo por HTTP PUT /upload em pedaços de
// 1 MB com Content-Range, X-File-Name, X-File-MD5 e X-Token.
//
// O estado da CC2 é traduzido para o relatório "push_status" que o DeviceManager entende, e os
// comandos dele (pausar, retomar, parar, pedir tudo) viram os métodos da CC2 (1021/1023/1022/1002).

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>
#include <thread>

#include <nlohmann/json.hpp>

#include "IPrinterAgent.hpp"
#include "bambu_networking.hpp"

namespace Slic3r {

namespace Filuna { class MqttClient; }

static constexpr char FILUNA_ELEGOO_CC2_AGENT_ID[] = "filuna_elegoo_cc2";

class FilunaElegooCC2Agent : public IPrinterAgent
{
public:
    explicit FilunaElegooCC2Agent(std::string log_dir);
    ~FilunaElegooCC2Agent() override;

    static AgentInfo get_agent_info_static();
    AgentInfo        get_agent_info() override { return get_agent_info_static(); }
    std::string      default_lan_username() const override { return "elegoo"; }

    void set_cloud_agent(std::shared_ptr<ICloudServiceAgent>) override {}
    int  send_message(std::string dev_id, std::string json_str, int qos, int flag) override;
    int  connect_printer(const PrinterConnectionParams& params) override;
    int  disconnect_printer() override;
    int  send_message_to_printer(std::string dev_id, std::string json_str, int qos, int flag) override;
    bool start_discovery(bool start, bool sending) override;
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

    FilamentSyncMode get_filament_sync_mode() const override { return FilamentSyncMode::subscription; }

    struct Ports
    {
        unsigned short mqtt = 1883;
        unsigned short http = 80;
        unsigned short discovery = 52700;
    };
    void set_ports(const Ports& p) { m_ports = p; }

    // Tradução de estado e de comandos, expostas para os testes.
    static nlohmann::json to_push_status(const nlohmann::json& cc2_status);
    // Estado com memória (pedido do dono, 15/12/2026): status desconhecido ou leitura parcial no meio de uma impressão
    // NÃO vira "livre"; só vira livre depois de a impressora dizer livre por LIVRE_CONFIRMA_S seguidos.
    // anterior: o gcode_state da última leitura; livre_desde: quando a impressora começou a dizer livre (0 = não diz).
    static nlohmann::json estado_seguro(const nlohmann::json& push, const std::string& anterior, double agora_s, double& livre_desde);
    static constexpr double LIVRE_CONFIRMA_S = 8.0;
    // Nome do problema para o cliente, sem número (o código fica no Raio X).
    static std::string texto_do_erro(const std::vector<long long>& codigos, bool no_meio_da_impressao);
    // Devolve {} se o comando não tem equivalente na CC2.
    static nlohmann::json to_cc2_request(const nlohmann::json& device_manager_command, int request_id);
    // Lê a resposta ao {"method":7000} e devolve o JSON de descoberta do DeviceManager.
    static std::string discovery_reply_to_json(const std::string& reply, const std::string& sender_ip);

    // ---- Resposta real dos controles (etapa E3, FILUNA/MOTOR-ORCA-SEGUNDO-PLANO.md seção 4) ----
    // Cada controle da tela vai com um número de pedido; a CC2 responde em api_response com o mesmo id e
    // {"error_code": N}. Nada aqui espera na linha da tela: o pedido fica "esperando" e vira "feito", "recusou",
    // "incerto" (respondeu sem dizer se fez) ou "sem_resposta" (passou do prazo) — este último é calculado na
    // leitura, sem linha extra. Fonte dos códigos e prazos: FILUNA/MARCAS/elegoo-cc2.md.
    // Prazo de espera de cada controle, em ms (15 s; mais onde o aplicativo da Elegoo espera mais).
    static int prazo_ms(const std::string& controle);
    // Motivo da recusa em português simples, sem número (o número fica em "codigo", só para o registro).
    static std::string motivo_da_recusa(int error_code);
    // Lê o "result" da resposta: {"estado": "feito"|"recusou"|"incerto", "motivo": ..., "codigo": N}.
    static nlohmann::json ler_resposta(const nlohmann::json& result);
    // Guarda dos resultados por impressora (os 8 últimos). agora_s = relógio steady em segundos.
    static void registrar_pedido(const std::string& dev_id, int pedido, const std::string& controle, int prazo_ms, double agora_s);
    // true se o id era de um controle esperando (a resposta foi guardada).
    static bool registrar_resposta(const std::string& dev_id, int pedido, const nlohmann::json& result);
    static void registrar_sem_conexao(const std::string& dev_id, int pedido);
    // Lista do mais novo para o mais velho: [{"pedido","controle","estado","motivo","codigo"}]. Lida pela tela sem esperar.
    static nlohmann::json resultados(const std::string& dev_id, double agora_s);
    static nlohmann::json resultados(const std::string& dev_id);
    static double         agora_s();
    // 2.5.122 (FILUNA/MARCAS/elegoo-cc2.md seção 9): a CC2 está ocupada (ou não disse o que faz) SEM impressão em
    // andamento? O cartão da impressora ativa mostra "ocupada" em vez de "imprimindo". Lido pela tela sem esperar.
    static bool ocupada_sem_impressao(const std::string& dev_id);
    static void marcar_ocupada(const std::string& dev_id, bool ocupada);
    // Série achada por qualquer agente da CC2 neste programa (IP -> série): o agente seguinte não procura de novo.
    static void        lembrar_serie(const std::string& ip, const std::string& serie);
    static std::string serie_lembrada(const std::string& ip);
    // Só para o laboratório: prazo fixo para todos os controles (0 = tabela de prazo_ms).
    void set_prazo_fixo_ms(int ms) { m_prazo_fixo_ms = ms; }

private:
    // Publica o controle já registrado como "esperando". false = sem conexão (o resultado vira "sem_conexao").
    bool pedir_com_resposta(const std::string& controle, int method, const nlohmann::json& params);
    int  m_prazo_fixo_ms = 0;
    bool upload_http(const std::string& local_path, const std::string& remote_name, OnUpdateStatusFn update_fn,
                     WasCancelledFn cancel_fn, std::string& error);
    bool request(int method, const nlohmann::json& params);
    // Série da impressora no IP, perguntada só a ela (descoberta {"method":7000} direto para esse IP). Vazio se não responder.
    std::string serie_pelo_ip(const std::string& ip);
    // Envia e espera a resposta da impressora (api_response com o mesmo id). false = sem conexão ou sem resposta.
    bool request_wait(int method, const nlohmann::json& params, int timeout_ms, nlohmann::json& result);
    void on_mqtt(const std::string& topic, const std::string& payload);
    void dispatch(const std::string& payload);
    void dispatch_connect(int state, const std::string& msg);

    std::recursive_mutex                m_mutex;
    std::unique_ptr<Filuna::MqttClient> m_mqtt;
    std::string                         m_sn, m_ip, m_code, m_client_id, m_selected;
    // Número de série nos tópicos MQTT (elegoo/<série>/...). Igual a m_sn, menos na impressora cadastrada pelo IP: o programa
    // a conhece por "ip-<endereço>" (m_sn, usado no estado e na tela) e a série vem da própria impressora.
    std::string                         m_topico;
    int                                 m_next_id = 1;
    std::atomic<bool>                   m_pediu_arquivos{false};
    std::chrono::steady_clock::time_point m_pediu_camera{};
    std::chrono::steady_clock::time_point m_pediu_estado{}; // 2.5.122: último pedido 1002 (estado) enquanto falta machine_status
    std::chrono::steady_clock::time_point m_ultimo_ping{};
    std::mutex                          m_wait_mutex; // respostas esperadas por request_wait
    std::condition_variable             m_wait_cv;
    std::map<int, nlohmann::json>       m_wait;       // id -> resposta (null enquanto não chega)
    nlohmann::json                      m_status = nlohmann::json::object(); // estado completo, mesclado
    std::string                         m_gs_anterior;      // último gcode_state mandado à tela (estado_seguro)
    double                              m_livre_desde = 0;  // quando a CC2 começou a dizer livre depois de imprimir
    std::string                         m_ultimo_ocupada;   // 2.5.122: código que levou ao "ocupada" (registro, 1 vez por mudança)
    Ports                               m_ports;
    std::map<std::string, std::string>  m_seen;
    std::atomic<bool>                   m_discovering{false};
    std::thread                         m_discovery;

    OnMsgArrivedFn       m_on_ssdp;
    OnPrinterConnectedFn m_on_connected;
    OnMessageFn          m_on_message, m_on_local_message;
    OnLocalConnectedFn   m_on_local_connect;
    QueueOnMainFn        m_queue_on_main;
};

} // namespace Slic3r
