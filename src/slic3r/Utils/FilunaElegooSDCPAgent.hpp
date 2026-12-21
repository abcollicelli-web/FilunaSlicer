#pragma once

// Filuna — agente LAN nativo das Elegoo com SDCP v3 (Centauri Carbon e linha Saturn/Mars de resina
// fora do escopo FDM), protocolo aberto publicado pela CBD (cbd-tech/SDCP) e usado pelo adaptador
// elegoo_fdm_cc do SDK aberto Elegoo-Link: descoberta UDP 3000 ("M99999"), WebSocket 3030
// /websocket com tópicos sdcp/request|response|status/<MainboardID>, envio por HTTP POST
// /uploadFile/upload em pedaços (S-File-MD5, Check, Offset, Uuid, TotalSize, File).
// Comandos: 0 estado, 1 atributos, 128 iniciar, 129 pausar, 130 parar, 131 retomar, 258 arquivos, 320 histórico,
// 386 câmera, 403 ajustes (temperatura, ventiladores, luz, velocidade). Tabela com a prova de cada um em
// FILUNA/MARCAS/elegoo-cc1-sdcp.md. Comando que não tem prova pública NÃO sai: na CC1 um Cmd desconhecido ou com
// formato errado derruba o programa da impressora e mata a impressão em andamento (pycentauri, docs/PROTOCOL.md).
//
// Resposta real: todo pedido leva um RequestID; a impressora responde em sdcp/response/<MainboardID> com o mesmo
// RequestID e Data.Data.Ack (0 = feito). Pedido da tela do Filuna ({"filuna": {...}}) e pausar/continuar/parar esperam
// essa resposta (prazo de 3 s) e devolvem o resultado; comando automático do programa que a marca não tem continua
// ignorado em silêncio (antes isso valia também para os botões da tela, que pareciam funcionar sem fazer nada).

#include <atomic>
#include <condition_variable>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

#include <nlohmann/json.hpp>

#include "IPrinterAgent.hpp"
#include "bambu_networking.hpp"

namespace Slic3r {

static constexpr char FILUNA_ELEGOO_SDCP_AGENT_ID[] = "filuna_elegoo_sdcp";

class FilunaElegooSDCPAgent : public IPrinterAgent
{
public:
    explicit FilunaElegooSDCPAgent(std::string log_dir);
    ~FilunaElegooSDCPAgent() override;

    static AgentInfo get_agent_info_static();
    AgentInfo        get_agent_info() override { return get_agent_info_static(); }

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

    FilamentSyncMode get_filament_sync_mode() const override { return FilamentSyncMode::none; }

    struct Ports
    {
        unsigned short ws = 3030;
        unsigned short http = 3030;
        unsigned short discovery = 3000;
    };
    void set_ports(const Ports& p) { m_ports = p; }

    static nlohmann::json to_push_status(const nlohmann::json& sdcp_status);
    static std::string    discovery_to_json(const std::string& reply, const std::string& ip);

    // --- Controles da tela do Filuna -> SDCP (funções puras, testadas em tests/slic3rutils/test_filuna_sdcp_cc1.cpp) ---
    struct Traducao
    {
        int            cmd = -1;                            // -1 = não existe no protocolo da CC1
        nlohmann::json dados = nlohmann::json::object();    // Data.Data do pedido
        bool           provado = false;                     // há prova pública do formato (senão não sai)
        bool           so_imprimindo = false;               // a impressora só aplica durante uma impressão
    };
    static Traducao       traduzir_controle(const nlohmann::json& filuna);
    static std::string    motivo_ack(int cmd, int ack);                                    // recusa em português simples
    static std::string    camera_do_video(const std::string& video_url, const std::string& ip_impressora);
    static nlohmann::json arquivos_do_258(const nlohmann::json& resposta);                 // -> [{"nome": ...}]
    static nlohmann::json limpar_atributos(const nlohmann::json& atributos);               // sem IP, MainboardID, MAC, série
    static nlohmann::json ajustes_do_status(const nlohmann::json& status);                 // ventiladores e velocidade lidos

    enum class Fim { feito, recusou, sem_resposta, sem_conexao, nao_existe };
    struct Resultado
    {
        Fim            fim = Fim::sem_conexao;
        int            ack = -1;
        nlohmann::json dados = nlohmann::json::object();
        std::string    motivo; // vazio quando feito
    };
    static int codigo_de_retorno(const Resultado& r); // feito -> 0; não existe -> ORCA_NETWORK_ERR_CMD_NOT_SUPPORTED; ...
    // Manda e espera a resposta com o mesmo RequestID (qualquer linha, menos a do leitor do WebSocket).
    Resultado pedir(int cmd, const nlohmann::json& dados, int prazo_ms);
    // Último resultado de um pedido da tela: {"pedido","ok","motivo","em"} (para a tela mostrar o motivo da recusa).
    nlohmann::json ultimo_resultado();
    // O mesmo, por impressora (dev_id = MainboardID), para a tela ler sem ponteiro para o agente. Vazio se não houver.
    static nlohmann::json resultado_de(const std::string& dev_id);
    static constexpr int PRAZO_CONTROLE_MS = 3000;  // controles: a resposta chega em menos de 1 s na rede local
    static constexpr int PRAZO_INICIO_MS   = 30000; // iniciar impressão: o mesmo prazo do ElegooLink do Orca

private:
    struct Ws;
    bool        send_cmd(int cmd, const nlohmann::json& data);
    std::string enviar(int cmd, const nlohmann::json& data, std::string rid = {}); // devolve o RequestID ("" sem conexão)
    void        entregar(const std::string& rid, int cmd, const nlohmann::json& dados); // resposta -> quem espera
    void        guardar_resultado(const std::string& pedido, const Resultado& r);
    Resultado   resultado_da_tela(const std::string& pedido, const nlohmann::json& filuna);
    bool        imprimindo();
    struct Espera
    {
        int            cmd = -1;
        bool           chegou = false;
        nlohmann::json dados;
    };
    std::mutex                    m_espera_mutex;
    std::condition_variable       m_espera_cv;
    std::map<std::string, Espera> m_espera;
    nlohmann::json                m_ultimo = nlohmann::json::object();
    bool upload(const std::string& local, const std::string& remote, OnUpdateStatusFn u, std::string& error);
    void read_loop();
    void dispatch(const std::string& payload);
    void dispatch_connect(int state, const std::string& msg);
    // Conexão viva: a impressora derruba o WebSocket parado ou some da rede por um tempo. O vigia manda batimento
    // (ping do WebSocket a cada 25 s e pedido de estado a cada 60 s) e religa sozinho se a conexão cair.
    int  conectar(const PrinterConnectionParams& p, bool silencioso);
    int  fechar();
    void vigia();
    PrinterConnectionParams m_params;
    std::atomic<bool>       m_quer{false}, m_caiu{false}, m_fim{false};
    std::thread             m_vigia;
    std::mutex              m_conectando;

    std::recursive_mutex m_mutex;
    std::unique_ptr<Ws>  m_ws;
    std::thread          m_reader;
    std::atomic<bool>    m_running{false}, m_discovering{false};
    std::thread          m_discovery;
    std::string          m_ip, m_mainboard, m_selected;
    nlohmann::json       m_status = nlohmann::json::object();
    Ports                m_ports;
    std::map<std::string, std::string> m_seen;

    OnMsgArrivedFn       m_on_ssdp;
    OnPrinterConnectedFn m_on_connected;
    OnMessageFn          m_on_message, m_on_local_message;
    OnLocalConnectedFn   m_on_local_connect;
    QueueOnMainFn        m_queue_on_main;
};

} // namespace Slic3r
