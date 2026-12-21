#pragma once

// Filuna — agente LAN nativo da Flashforge (Adventurer 5M/5M Pro, AD5X, Creator 5) pela API local
// HTTP das impressoras (porta 8898), sem a biblioteca fechada FlashNetwork do Orca-Flashforge:
//   descoberta UDP 48899 (mensagem de 20 bytes, resposta com nome em 0x00 e série em 0x92),
//   POST /detail {serialNumber, checkCode}            -> estado, temperaturas, estação de material (IFS)
//   POST /uploadGcode (multipart + cabeçalhos)         -> envio e início (printNow, materialMappings)
//   POST /control {payload:{cmd, args}}                -> controles (ver traduzir() e FILUNA/MARCAS/flashforge.md)
//   POST /gcodeList                                    -> arquivos guardados na impressora
//   TCP 8899 (~M601 S1 ... ~M602)                      -> home/mover/extrudar da 5M e 5M Pro, parada da AD5X
// O estado é traduzido para o "push_status" do DeviceManager; a estação IFS vira unidade "ams".
//
// Controles: só os pedidos da tela do Filuna ({"filuna":{"command":...}}) mexem na impressora. O que a marca não
// tem devolve ORCA_NETWORK_ERR_CMD_NOT_SUPPORTED; os pedidos automáticos no formato da Bambu continuam ignorados em
// silêncio (menos pausar/continuar/parar). O resultado de cada controle (feito / recusado / sem resposta / não existe,
// com o motivo em português simples) fica em resultado_de(dev_id). Número de série e código de verificação nunca vão
// para o registro.

#include <atomic>
#include <chrono>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include <nlohmann/json.hpp>

#include "IPrinterAgent.hpp"
#include "bambu_networking.hpp"

namespace Slic3r {

static constexpr char FILUNA_FLASHFORGE_AGENT_ID[] = "filuna_flashforge_lan";

class FilunaFlashforgeAgent : public IPrinterAgent
{
public:
    explicit FilunaFlashforgeAgent(std::string log_dir);
    ~FilunaFlashforgeAgent() override;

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

    FilamentSyncMode get_filament_sync_mode() const override { return FilamentSyncMode::subscription; }

    struct Ports
    {
        unsigned short http        = 8898;
        unsigned short discovery   = 48899;
        unsigned short listen      = 18007;
        unsigned short tcp         = 8899;  // canal de G-code (~M601 S1)
        int            poll_ms     = 1000;
        int            prazo_ms    = 5000;  // prazo de um pedido de controle
        int            conferir_ms = 10000; // prazo para a impressora mostrar a mudança no /detail
    };
    void set_ports(const Ports& p) { m_ports = p; }

    // Família pelo "pid" do /detail (texto em hexadecimal: "0023" = 35). 35 5M, 36 5M Pro, 38 AD5X, 40/41 Creator 5.
    enum class Modelo { desconhecido, m5, m5pro, ad5x, creator5 };
    static Modelo modelo_de(const nlohmann::json& detail);

    // Resultado do último controle pedido, para a tela dizer a verdade.
    struct Resultado
    {
        std::string pedido;    // "bico", "luz", "pausar"...
        std::string estado;    // feito | aceito | conferindo | recusado | sem_resposta | sem_confirmacao | nao_existe
        std::string motivo;    // português simples, sem dado do cliente
        long long   em = 0;    // segundos unix
    };
    static Resultado resultado_de(const std::string& dev_id);

    // Tradução de um controle da tela ({"command": tipo, ...}) para a impressora, sem rede (testável).
    struct Traducao
    {
        enum class Via { nao_existe, recusado, http, tcp, leitura, silencioso };
        Via                      via = Via::nao_existe;
        nlohmann::json           payload;  // http: {"cmd":..., "args":...}
        std::vector<std::string> gcode;    // tcp: linhas sem o "~"
        std::string              motivo;   // quando não existe ou foi recusado
        std::string              conferir; // campo do /detail que mostra a mudança ("a.b"); vazio = sem leitura de volta
        nlohmann::json           esperado; // valor (ou lista de valores) esperado em `conferir`
    };
    static Traducao traduzir(const nlohmann::json& filuna_cmd, const nlohmann::json& detail);
    // Controles da tela que existem neste modelo (pelo /detail), na ordem da tela; para o cartão esconder o resto.
    // Ventiladores e velocidade só valem com impressão em andamento (so_imprimindo).
    static std::vector<std::string> controles_existentes(const nlohmann::json& detail);
    static std::vector<std::string> so_imprimindo() { return {"ventilador", "ventilador_caixa", "velocidade"}; }
    static bool     conferiu(const Traducao& t, const nlohmann::json& detail);
    static std::string motivo_da_api(int code, const std::string& message);

    // Mapa de materiais da AD5X no formato da API (5 campos por ferramenta), montado com o que a estação informa.
    // ams_mapping = lista "ferramenta -> entrada" (0-based, -1 = sem uso). erro não vazio = não dá para enviar.
    static nlohmann::json mapa_materiais(const std::string& ams_mapping, const nlohmann::json& detail, std::string& erro);
    static std::string    nome_seguro(const std::string& nome); // nome de arquivo que a impressora grava (ASCII)
    static nlohmann::json sem_dados_pessoais(const nlohmann::json& detail_reply); // /detail sem IP, MAC e registros

    // Uma sessão curta no canal de G-code (8899): M601 S1, as linhas, M602. Não mexe em estado do agente.
    static Resultado canal_gcode(const std::string& ip, unsigned short porta, const std::vector<std::string>& linhas, int prazo_ms);

    static nlohmann::json to_push_status(const nlohmann::json& detail_reply);
    static std::string    action_for(const nlohmann::json& device_manager_command); // "" = sem equivalente
    static bool           parse_discovery(const std::string& datagram, std::string& name, std::string& serial);
    // Pergunta de descoberta mandada DIRETO a um IP (a resposta passa pelo firewall do Windows: é a volta de uma
    // conversa aberta pelo programa). Nome e número de série da impressora; false se ela não respondeu no prazo.
    static bool perguntar(const std::string& ip, std::string& name, std::string& serial, int wait_ms = 2500,
                          unsigned short port = 48899);
    // A mesma pergunta para cada endereço das redes do computador: IP -> (nome, série) das Flashforge que responderam.
    static std::map<std::string, std::pair<std::string, std::string>> perguntar_rede(int wait_ms = 2500, unsigned short port = 48899);

private:
    struct RespostaApi
    {
        bool           ok        = false; // HTTP 200 e code 0
        bool           respondeu = false; // houve resposta HTTP
        int            codigo    = 0;
        nlohmann::json corpo;
        std::string    motivo; // português simples
    };
    RespostaApi api(const std::string& path, nlohmann::json corpo, int prazo_ms);
    int  controle_filuna(const nlohmann::json& f);
    void registrar(const Resultado& r);
    bool upload(const PrintParams& p, bool print_now, OnUpdateStatusFn update_fn, std::string& error);
    void poll_loop();
    void dispatch(const std::string& payload);
    void dispatch_connect(int state, const std::string& msg);

    std::recursive_mutex m_mutex;
    std::string          m_sn, m_ip, m_code, m_selected;
    Ports                m_ports;
    std::map<std::string, std::string> m_seen;
    nlohmann::json       m_detalhe = nlohmann::json::object(); // último /detail (campo "detail")
    std::atomic<bool>    m_polling{false}, m_discovering{false}, m_tcp_ocupado{false};
    std::thread          m_poll, m_discovery, m_tcp;

    struct Pendente
    {
        bool                                  ativo = false;
        Traducao                              t;
        std::string                           pedido;
        std::chrono::steady_clock::time_point limite;
    } m_pendente;

    OnMsgArrivedFn       m_on_ssdp;
    OnPrinterConnectedFn m_on_connected;
    OnMessageFn          m_on_message, m_on_local_message;
    OnLocalConnectedFn   m_on_local_connect;
    QueueOnMainFn        m_queue_on_main;
};

} // namespace Slic3r
