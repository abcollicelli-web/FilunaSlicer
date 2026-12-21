#pragma once

// Filuna — agente LAN aberto para impressoras Bambu Lab, sem o plug-in fechado bambu_networking
// (REGRA-CANONICA-CONECTIVIDADE-OPEN). Fala o mesmo protocolo local que a impressora oferece no
// "modo LAN": MQTT sobre TLS na porta 8883 (usuário "bblp", senha = código de acesso), envio do
// arquivo por FTPS implícito na porta 990, e descoberta pelos anúncios SSDP na porta UDP 2021.
//
// Os relatórios JSON da impressora (push_status, AMS, HMS) passam sem alteração para o
// DeviceManager, que já entende esse formato; os comandos do DeviceManager (pausar, retomar,
// parar, temperaturas, AMS) vão sem alteração para device/<serial>/request.

#include <atomic>
#include <map>
#include <memory>
#include <mutex>
#include <condition_variable>
#include <deque>
#include <functional>
#include <string>
#include <thread>

#include "IPrinterAgent.hpp"
#include "bambu_networking.hpp"

namespace Slic3r {

namespace Filuna { class MqttClient; }

static constexpr char FILUNA_BAMBU_LAN_AGENT_ID[] = "filuna_bambu_lan";

class FilunaBambuLanAgent : public IPrinterAgent
{
public:
    explicit FilunaBambuLanAgent(std::string log_dir);
    ~FilunaBambuLanAgent() override;

    static AgentInfo get_agent_info_static();
    AgentInfo        get_agent_info() override { return get_agent_info_static(); }
    std::string      default_lan_username() const override { return "bblp"; }

    void set_cloud_agent(std::shared_ptr<ICloudServiceAgent> cloud) override { m_cloud = std::move(cloud); }

    int send_message(std::string dev_id, std::string json_str, int qos, int flag) override;
    int connect_printer(const PrinterConnectionParams& params) override;
    int disconnect_printer() override;
    int send_message_to_printer(std::string dev_id, std::string json_str, int qos, int flag) override;

    bool start_discovery(bool start, bool sending) override;

    int bind_detect(std::string dev_ip, std::string sec_link, detectResult& detect) override;
    int set_server_callback(OnServerErrFn fn) override;

    std::string get_user_selected_machine() override;
    int         set_user_selected_machine(std::string dev_id) override;

    int start_print(PrintParams params, OnUpdateStatusFn update_fn, WasCancelledFn cancel_fn, OnWaitFn wait_fn) override;
    int start_local_print_with_record(PrintParams params, OnUpdateStatusFn update_fn, WasCancelledFn cancel_fn, OnWaitFn wait_fn) override;
    int start_send_gcode_to_sdcard(PrintParams params, OnUpdateStatusFn update_fn, WasCancelledFn cancel_fn, OnWaitFn wait_fn) override;
    int start_local_print(PrintParams params, OnUpdateStatusFn update_fn, WasCancelledFn cancel_fn) override;
    int start_sdcard_print(PrintParams params, OnUpdateStatusFn update_fn, WasCancelledFn cancel_fn) override;

    int set_on_ssdp_msg_fn(OnMsgArrivedFn fn) override;
    int set_on_printer_connected_fn(OnPrinterConnectedFn fn) override;
    int set_on_subscribe_failure_fn(GetSubscribeFailureFn fn) override;
    int set_on_message_fn(OnMessageFn fn) override;
    int set_on_user_message_fn(OnMessageFn fn) override;
    int set_on_local_connect_fn(OnLocalConnectedFn fn) override;
    int set_on_local_message_fn(OnMessageFn fn) override;
    int set_queue_on_main_fn(QueueOnMainFn fn) override;

    FilamentSyncMode get_filament_sync_mode() const override { return FilamentSyncMode::subscription; }

    // Mover eixo e extrudar igual ao Bambu Studio (DevAxisCtrl.cpp, AGPL): com o comando "xyz_ctrl" quando a impressora
    // anuncia (fun bit 38) e, senão, o G-code com os limites de curso ligados (M211) e o modo de referência guardado
    // (M1002). O sinal segue o painel da Bambu: em máquina que não é CoreXY (A1, A1 mini, A2L) Y e Z são invertidos,
    // para que a seta mova a peça que anda (mesa em Y, bico em Z) no sentido da seta.
    int command_axis_control(std::string dev_id, std::string axis, double unit, double input_val, int speed, bool is_core_xy,
                             bool supports_mqtt_axis_control, int sequence_id, bool lan_mode) override;
    // O JSON que command_axis_control publica (vazio para eixo inválido). Separado para teste.
    static std::string comando_eixo(const std::string& axis, double unit, double input_val, int speed, bool is_core_xy,
                                    bool supports_mqtt_axis_control, int sequence_id);

    // Resposta da impressora a um comando: o mesmo sequence_id volta no report com "result" (success/fail) e, na recusa,
    // "reason" e "err_code" (OpenBambuAPI mqtt.md, "Report structure"). O relatório (push_status) nunca é resposta.
    struct RespostaComando
    {
        bool        valida = false; // veio uma resposta com "result"
        std::string grupo;          // print, system, info, camera, xcam...
        std::string comando;        // gcode_line, skip_objects, set_extrusion_length...
        std::string sequence_id;
        bool        ok = false;     // result == success (sem diferença de maiúsculas)
        std::string motivo;         // reason, como a impressora mandou
        long long   err_code = 0;
        // Recusa por falta de assinatura (firmware com controle de autorização e Modo Desenvolvedor desligado):
        // reason "mqtt message verify failed", err_code 0x05024007 ou 0x05024009 (OpenBambuAPI cloud-x509-auth.md).
        bool        precisa_modo_desenvolvedor = false;
        // Frase em português simples para a tela (sem código; o código fica em err_code para o registro).
        std::string texto() const;
    };
    static RespostaComando ler_resposta(const std::string& payload);
    // A impressora exige mensagem assinada (Modo Desenvolvedor desligado)? 1 sim, 0 não, -1 ainda não sabe. Lê o
    // relatório como o ha-bambulab: fun bit 29; sem "fun", flag3 bit 4. Só informa: o Filuna não contorna a trava.
    int        exige_assinatura() const { return m_exige_assinatura.load(); }
    static int ler_exige_assinatura(const std::string& fun_hex, long long flag3, bool tem_flag3);

    using OnRespostaFn = std::function<void(const std::string& dev_id, const RespostaComando&)>;
    // Cada resposta a comando chega aqui (fora da linha da tela). Não muda o que vai ao DeviceManager.
    void set_on_resposta_fn(OnRespostaFn fn);
    // Publica o comando e espera a resposta com o mesmo sequence_id (o comando sem sequence_id ganha um). Sem
    // resposta no prazo, valida=false e motivo diz por quê. Não chamar da linha das mensagens MQTT.
    RespostaComando enviar_e_esperar(const std::string& dev_id, const std::string& json_cmd, int prazo_ms = 5000);
    // Resposta já recebida para um sequence_id (guarda as 64 mais recentes).
    bool resposta_de(const std::string& sequence_id, RespostaComando& r);
    // Ligado: o err_code das respostas a comando não segue para o DeviceManager (lá ele abre a janela de erro do
    // Orca, DeviceManager.cpp "add_command_error_code_dlg"); a resposta continua chegando por set_on_resposta_fn e
    // resposta_de. Desligado por padrão: nada muda até a tela do Filuna mostrar o erro.
    static void set_erro_so_no_filuna(bool ligar);

    // Câmera da impressora no Modo LAN, sem o plug-in fechado: "jpeg_6000" (A1, A1 mini, A2L, P1P, P1S: JPEG por TLS
    // na porta 6000), "rtsps_322" (X1, X1 Carbon, X1E, P2S, X2D, H2*, H3C: rtsps://<ip>:322/streaming/live/1),
    // "desligada" (modelo RTSPS com rtsp_url "disable": ligar "LAN Only Liveview" na tela da impressora) ou vazio
    // (modelo desconhecido). modelo = código do cadastro (N2S, C12, O1D...).
    static std::string tipo_camera(const std::string& modelo, const std::string& rtsp_url);
    // Tipo da câmera da impressora conectada, pelo modelo do número de série e pelo ipcam.rtsp_url do relatório.
    std::string tipo_camera() const;

    // Portas do protocolo; os testes apontam para emuladores locais.
    struct Ports
    {
        unsigned short mqtt = 8883;
        unsigned short ftps = 990;
        unsigned short ssdp = 2021;
        bool           tls  = true;
    };
    void set_ports(const Ports& p) { m_ports = p; }

    // Monta o comando "project_file" que inicia a impressão do 3MF já enviado (url vazia: o do cartão, file:///sdcard/).
    static std::string project_file_command(const PrintParams& params, const std::string& remote_name, const std::string& url = std::string());
    // Lê um anúncio SSDP da Bambu e devolve o JSON de descoberta do DeviceManager (vazio se não for Bambu).
    static std::string ssdp_to_discovery_json(const std::string& datagram, const std::string& sender_ip);

private:
    bool upload_ftps(const PrintParams& params, const std::string& local_path, const std::string& remote_name,
                     OnUpdateStatusFn update_fn, WasCancelledFn cancel_fn, std::string& error);
    // Memória interna (P2S, H2D... sem cartão): porta 6000, FilunaBambuEmmc.hpp.
    bool upload_emmc(const PrintParams& params, const std::string& local_path, const std::string& remote_name,
                     OnUpdateStatusFn update_fn, WasCancelledFn cancel_fn, std::string& error);
    // Envia para o cartão ou para a memória interna, o que a impressora aceitar. O G-code solto (Farm, impressão de
    // teste, envio direto do Filuna) vira .gcode.3mf para a memória interna. Devolve se foi pela memória interna e,
    // em nome_emmc, o nome com que o arquivo ficou lá.
    bool enviar_arquivo(const PrintParams& params, OnUpdateStatusFn update_fn, WasCancelledFn cancel_fn, bool& emmc,
                        std::string& remote, std::string& nome_emmc, std::string& error);
    void dispatch_local_connect(int state, const std::string& dev_id, const std::string& msg);
    void dispatch_message(const std::string& dev_id, const std::string& payload);
    void discovery_loop();
    // Sem o anúncio SSDP (firewall do Windows, ou o Bambu Studio aberto ocupando a porta 2021): procura quem atende
    // na porta 8883 da rede e lê o número de série no certificado da impressora.
    void varrer_rede();
    void anunciar(const std::string& js);
public:
    // Código do modelo pelo começo do número de série (030 = A1 mini, 039 = A1...); vazio se não conhecido.
    static std::string modelo_pela_serie(const std::string& serie);
private:

    std::shared_ptr<ICloudServiceAgent> m_cloud;
    std::recursive_mutex                m_mutex;
    std::unique_ptr<Filuna::MqttClient> m_mqtt;
    std::string                         m_dev_id, m_dev_ip, m_access_code, m_selected;
    Ports                               m_ports;

    OnMsgArrivedFn        m_on_ssdp;
    OnPrinterConnectedFn  m_on_connected;
    GetSubscribeFailureFn m_on_sub_fail;
    OnMessageFn           m_on_message, m_on_user_message, m_on_local_message;
    OnLocalConnectedFn    m_on_local_connect;
    QueueOnMainFn         m_queue_on_main;
    OnServerErrFn         m_on_server_err;

    std::atomic<bool> m_discovering{false};
    std::atomic<bool> m_varrer_agora{false}; // start_discovery com a busca já rodando: varre na próxima volta
    std::thread       m_discovery;
    std::map<std::string, std::string> m_seen; // serial -> último JSON de descoberta
    // A impressora avisou que está sem cartão ("sdcard": false): o envio já começa pela memória interna.
    std::atomic<bool> m_sem_cartao{false};
    // Arquivo que o Filuna mandou ao cartão e ainda está lá: sai do cartão quando a impressão termina ou falha (não
    // durante: a A1 lê o arquivo do cartão enquanto imprime). Só o que o Filuna enviou; os arquivos do cliente ficam.
    std::string       m_apagar_depois;
    bool              m_viu_imprimindo = false;
    void              apagar_do_cartao(const std::string& nome);
public:
    // Desliga a limpeza do cartão (preferência do cliente). Ligada por padrão.
    static void set_apagar_apos_imprimir(bool ligar);
    // Cópia do que foi enviado, guardada no Filuna (pasta de dados do programa), para imprimir de novo sem a impressora.
    static std::string guardar_copia(const std::string& dev_id, const std::string& local, const std::string& nome);
private:
    // Resposta da impressora ao pedido de impressão (project_file) que start_local_print espera.
    std::mutex              m_resposta_mtx;
    std::condition_variable m_resposta_cv;
    std::string             m_resposta_seq, m_resposta;

    // Respostas a comandos (qualquer um), por sequence_id.
    std::mutex                              m_cmd_mtx;
    std::condition_variable                 m_cmd_cv;
    std::map<std::string, RespostaComando>  m_respostas;
    std::deque<std::string>                 m_ordem_respostas;
    OnRespostaFn                            m_on_resposta;
    std::atomic<int>                        m_exige_assinatura{-1};
    std::string                             m_fun; // último "fun" do relatório (a P1/A1 só manda o que mudou)
    long long                               m_flag3 = 0;
    bool                                    m_tem_flag3 = false;
    std::string                             m_rtsp_url; // ipcam.rtsp_url do relatório (sem o IP no registro)
    // Trata a resposta (guarda, avisa) e devolve o payload que segue para o DeviceManager.
    std::string tratar_resposta(const std::string& dev_id, const std::string& payload);
    void        ler_relatorio(const std::string& payload);
};

} // namespace Slic3r
