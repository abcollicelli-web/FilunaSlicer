#ifndef __CREALITY_PRINT_AGENT_HPP__
#define __CREALITY_PRINT_AGENT_HPP__

#include "IPrinterAgent.hpp"
#include "MoonrakerPrinterAgent.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <functional>
#include <memory>
#include <mutex>
#include <sstream>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

namespace Slic3r {

class PresetCollection;

// Filuna 2.5.120 (agente Creality): regras do comando com resposta real, sem rede e sem tela, para dar para testar sem
// a impressora (tests/slic3rutils/test_filuna_creality_controles.cpp e o laboratório lab-120-creality).
//
// Como um comando anda: Moonraker primeiro (POST /printer/gcode/script, que só responde depois que o Klipper executou;
// recusa volta com a mensagem do Klipper) -> se não existe Moonraker na impressora (Ender-3 V3 KE de fábrica), o canal
// da própria Creality na porta 9999. O canal 9999 NÃO é usado quando o Klipper recusou ou quando o pedido chegou e a
// resposta demorou (o comando pode estar rodando: mandar de novo faria o movimento duas vezes).
namespace creality_regras {

// O que voltou do Moonraker. status 0 = nenhuma resposta HTTP; erro_rede traz o texto do curl ("... [Error 7]").
struct RespostaHttp
{
    unsigned    status = 0;
    std::string corpo;
    std::string erro_rede;
};

struct Resultado
{
    bool        ok         = false;
    bool        confirmado = false; // a impressora confirmou que executou (só o Moonraker confirma; o canal 9999 não)
    std::string motivo;             // português simples para a tela; vazio quando deu certo
    std::string detalhe;            // texto original da impressora ou da rede, só para o registro
    std::string caminho;            // "moonraker", "9999" ou "nenhum"
};

inline std::string maiusculas(std::string s)
{
    for (auto& c : s) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return s;
}

inline std::string minusculas(std::string s)
{
    for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

inline std::string aparar(const std::string& s)
{
    const auto ini = s.find_first_not_of(" \t\r\n");
    if (ini == std::string::npos)
        return {};
    const auto fim = s.find_last_not_of(" \t\r\n");
    return s.substr(ini, fim - ini + 1);
}

// Linhas do script, sem comentário (';') e em maiúsculas, sem as vazias.
inline std::vector<std::string> linhas(const std::string& gcode)
{
    std::vector<std::string> out;
    std::istringstream       in(gcode);
    std::string              l;
    while (std::getline(in, l)) {
        l = aparar(maiusculas(l.substr(0, l.find(';'))));
        if (!l.empty())
            out.push_back(l);
    }
    return out;
}

inline std::vector<std::string> palavras(const std::string& linha)
{
    std::vector<std::string> out;
    std::istringstream       in(linha);
    std::string              p;
    while (in >> p) out.push_back(p);
    return out;
}

inline bool e_movimento(const std::string& primeira) { return primeira == "G0" || primeira == "G1" || primeira == "G00" || primeira == "G01"; }

// Maior quantidade de filamento pedida numa linha G0/G1 (em mm, sem sinal); -1 quando o script não move o extrusor.
inline double maior_extrusao_mm(const std::string& gcode)
{
    double maior = -1;
    for (const auto& l : linhas(gcode)) {
        const auto p = palavras(l);
        if (p.empty() || !e_movimento(p[0]))
            continue;
        for (std::size_t i = 1; i < p.size(); ++i)
            if (p[i].size() > 1 && p[i][0] == 'E') {
                char*        fim = nullptr;
                const double v   = std::strtod(p[i].c_str() + 1, &fim);
                maior            = std::max(maior, (fim != nullptr && *fim == '\0') ? std::fabs(v) : 1e9); // E inválido conta como enorme
            }
    }
    return maior;
}

inline bool tem_extrusao(const std::string& gcode) { return maior_extrusao_mm(gcode) >= 0; }

constexpr double TEMP_MIN_EXTRUSAO = 170.0; // a mesma do Klipper (min_extrude_temp padrão)
constexpr double EXTRUSAO_MAX_MM   = 50.0;  // por comando, pela tela

// Vazio = pode mandar. Só olha extrusão/recuo; o resto passa.
inline std::string recusa_extrusao(const std::string& gcode, bool temp_lida, double temp_bico)
{
    const double mm = maior_extrusao_mm(gcode);
    if (mm < 0)
        return {};
    if (!temp_lida)
        return "Não deu para ler a temperatura do bico; a extrusão não foi enviada.";
    if (temp_bico < TEMP_MIN_EXTRUSAO) {
        std::ostringstream m;
        m << "O bico está a " << static_cast<int>(std::lround(temp_bico)) << " °C. Aqueça até 170 °C ou mais antes de extrudar ou recuar.";
        return m.str();
    }
    if (mm > EXTRUSAO_MAX_MM)
        return "Extrusão grande demais de uma vez (no máximo 50 mm).";
    return {};
}

inline bool e_emergencia(const std::string& gcode)
{
    const auto l = linhas(gcode);
    return l.size() == 1 && l[0] == "M112";
}

// Segundos de espera pela resposta do Moonraker. Ele só responde quando o Klipper termina: home, nivelamento e "aquecer e
// esperar" demoram. Antes era 10 s para tudo, e um home de K1 Max virava "falhou" (e ia de novo pela 9999).
inline int tempo_limite_s(const std::string& gcode)
{
    static const char* longos[] = {"G28", "G29", "BED_MESH_CALIBRATE", "Z_TILT_ADJUST", "QUAD_GANTRY_LEVEL", "PROBE_CALIBRATE",
                                   "M109", "M190", "M191", "TEMPERATURE_WAIT", "PAUSE", "RESUME", "CANCEL_PRINT",
                                   "LOAD_FILAMENT", "UNLOAD_FILAMENT", "G4"};
    if (e_emergencia(gcode))
        return 5;
    for (const auto& l : linhas(gcode)) {
        const auto p = palavras(l);
        if (p.empty())
            continue;
        for (const char* k : longos)
            if (p[0] == k)
                return 180;
        if (p[0].rfind("BOX_", 0) == 0) // macros do CFS
            return 180;
    }
    return 30;
}

// Mensagem que o Moonraker devolveu: {"error":{"message":...}} na recusa, {"result":...} no sucesso.
inline std::string mensagem_do_corpo(const std::string& corpo)
{
    const auto j = nlohmann::json::parse(corpo, nullptr, false);
    if (j.is_object()) {
        if (j.contains("error")) {
            const auto& e = j["error"];
            if (e.is_object() && e.contains("message") && e["message"].is_string())
                return e["message"].get<std::string>();
            if (e.is_string())
                return e.get<std::string>();
        }
        if (j.contains("result") && j["result"].is_string())
            return j["result"].get<std::string>();
    }
    return {};
}

// Recusa do Klipper -> português simples. O texto original fica no registro (Resultado::detalhe).
inline std::string traduzir_klipper(const std::string& mensagem)
{
    const std::string m   = minusculas(mensagem);
    auto              tem = [&m](const char* s) { return m.find(s) != std::string::npos; };
    if (tem("must home"))
        return "Zere os eixos antes (botão Home).";
    if (tem("extrude below minimum temp"))
        return "Aqueça o bico até 170 °C ou mais antes de extrudar ou recuar.";
    if (tem("extrude only move too long"))
        return "Extrusão grande demais de uma vez. Use passos menores.";
    if (tem("move out of range"))
        return "Esse movimento passa do limite da impressora.";
    if (tem("requested temperature") && tem("out of range"))
        return "Essa temperatura passa do limite da impressora.";
    if (tem("not heating at expected rate") || tem("heater") && tem("not heating"))
        return "O aquecimento falhou (não esquentou como devia). Confira na tela da impressora.";
    if (tem("shutdown"))
        return "A impressora está em parada de emergência. Reinicie pela tela dela (Firmware Restart).";
    if (tem("klippy") || tem("not ready"))
        return "O Klipper da impressora ainda não está pronto. Espere um pouco ou reinicie pela tela dela.";
    if (tem("already paused"))
        return "A impressão já está pausada.";
    if (tem("not paused"))
        return "A impressão não está pausada.";
    if (tem("no active print") || tem("not printing") || tem("no print in progress"))
        return "Não há impressão em andamento.";
    if (tem("unknown command"))
        return "A impressora não conhece esse comando.";
    if (tem("malformed") || tem("unable to parse"))
        return "A impressora não entendeu o comando.";
    if (tem("timer too close") || tem("mcu"))
        return "A placa da impressora teve um erro interno. Reinicie pela tela dela.";
    return "A impressora recusou o comando.";
}

// true quando NÃO há Moonraker atendendo (porta fechada, endereço que não responde, servidor sem a API): só aí vale o
// canal 9999 da Creality. Moonraker que respondeu com erro JSON existe, e a recusa é dele.
inline bool moonraker_ausente(const RespostaHttp& r)
{
    if (r.status == 404)
        return true;
    if (r.status == 502 || r.status == 503)
        return mensagem_do_corpo(r.corpo).empty(); // página do nginx sem Moonraker atrás
    if (r.status != 0)
        return false;
    const std::string e = minusculas(r.erro_rede);
    return e.find("couldn't connect") != std::string::npos || e.find("could not connect") != std::string::npos ||
           e.find("couldn't resolve") != std::string::npos || e.find("connection refused") != std::string::npos ||
           e.find("connection timed out") != std::string::npos || e.find("[error 7]") != std::string::npos ||
           e.find("[error 6]") != std::string::npos || e.find("[error 3]") != std::string::npos;
}

inline Resultado classificar(const RespostaHttp& r)
{
    Resultado res;
    res.caminho = "moonraker";
    res.detalhe = r.status != 0 ? mensagem_do_corpo(r.corpo) : r.erro_rede;
    if (res.detalhe.size() > 300)
        res.detalhe.resize(300);
    if (r.status >= 200 && r.status < 300) {
        res.ok = res.confirmado = true;
        return res;
    }
    if (r.status == 401 || r.status == 403)
        res.motivo = "A impressora pediu a chave de acesso do Moonraker. Confira a chave no cartão da impressora.";
    else if (moonraker_ausente(r))
        res.motivo = "O Moonraker não respondeu nesta impressora.";
    else if (r.status == 0)
        res.motivo = "A impressora não respondeu a tempo. Ela pode ainda estar fazendo o comando: confira na tela dela.";
    else if (!res.detalhe.empty())
        res.motivo = traduzir_klipper(res.detalhe);
    else
        res.motivo = "A impressora recusou o comando (código " + std::to_string(r.status) + ").";
    return res;
}

// Temperatura atual do bico na resposta de /printer/objects/query?extruder=temperature.
inline bool temp_bico_do_corpo(const std::string& corpo, double& temp)
{
    const auto j = nlohmann::json::parse(corpo, nullptr, false);
    if (!j.is_object() || !j.contains("result") || !j["result"].is_object())
        return false;
    const auto& st = j["result"].value("status", nlohmann::json());
    if (!st.is_object() || !st.contains("extruder") || !st["extruder"].is_object())
        return false;
    const auto& t = st["extruder"].value("temperature", nlohmann::json());
    if (!t.is_number())
        return false;
    temp = t.get<double>();
    return true;
}

using PostFn   = std::function<RespostaHttp(const std::string& caminho, const std::string& corpo_json, int tempo_s)>;
using GetFn    = std::function<RespostaHttp(const std::string& caminho, int tempo_s)>;
using Canal9999 = std::function<bool(const std::string& gcode, std::string& erro)>;

// Um comando, do começo ao fim: confere a extrusão, manda pelo Moonraker e decide se vale o canal 9999.
inline Resultado executar(const std::string& gcode, const PostFn& post, const GetFn& get, const Canal9999& canal)
{
    Resultado         res;
    const std::string g = aparar(gcode);
    res.caminho         = "nenhum";
    if (g.empty()) {
        res.motivo = "Comando vazio.";
        return res;
    }
    if (tem_extrusao(g)) {
        double     temp = 0;
        const auto r    = get("/printer/objects/query?extruder=temperature", 5);
        const bool lida = r.status == 200 && temp_bico_do_corpo(r.corpo, temp);
        if (const std::string recusa = recusa_extrusao(g, lida, temp); !recusa.empty()) {
            res.motivo  = recusa;
            res.detalhe = lida ? "bico " + std::to_string(temp) : (r.status != 0 ? "HTTP " + std::to_string(r.status) : r.erro_rede);
            return res;
        }
    }
    const bool emergencia = e_emergencia(g);
    const auto r = emergencia ? post("/printer/emergency_stop", std::string(), tempo_limite_s(g))
                              : post("/printer/gcode/script", nlohmann::json{{"script", g}}.dump(), tempo_limite_s(g));
    res = classificar(r);
    if (res.ok || !moonraker_ausente(r) || !canal)
        return res;
    // Sem Moonraker (KE de fábrica): o canal da Creality. Ele não diz se executou; a tela fala "enviado".
    std::string erro;
    if (canal(emergencia ? std::string("M112") : g, erro)) {
        Resultado via;
        via.ok      = true;
        via.caminho = "9999";
        via.detalhe = res.detalhe;
        return via;
    }
    res.caminho = "nenhum";
    res.motivo  = "A impressora não respondeu pela rede (nem pelo Moonraker nem pelo canal da Creality). Confira se ela está "
                  "ligada e na mesma rede.";
    res.detalhe += " | 9999: " + erro;
    return res;
}

// Pedidos da tela que não são um G-code comum ({"filuna": {"command": ...}}). Vazio + recusa preenchida = não faz.
struct Pedido
{
    std::string    gcode;        // vai por executar()
    nlohmann::json params_9999;  // vai direto pelo canal 9999 ({"lightSw": 1}); nulo quando não se aplica
    std::string    recusa;
};

// Pedidos {"filuna": ...} que este agente atende. Os outros (ex.: "diagnostico" do Raio X) seguem para o agente Moonraker.
inline bool pedido_e_do_agente(const nlohmann::json& f)
{
    static const char* meus[] = {"luz", "extrudar", "recuar", "ventilador_caixa", "ventilador_aux"};
    const std::string  tipo   = f.is_object() ? f.value("command", std::string()) : std::string();
    return std::any_of(std::begin(meus), std::end(meus), [&tipo](const char* m) { return tipo == m; });
}

inline Pedido pedido_da_tela(const nlohmann::json& f)
{
    Pedido            p;
    const std::string tipo  = f.is_object() ? f.value("command", std::string()) : std::string();
    auto              valor = [&f](const char* k, double lo, double hi, double padrao) {
        const double v = f.contains(k) && f[k].is_number() ? f[k].get<double>() : padrao;
        return std::max(lo, std::min(hi, v));
    };
    if (tipo == "luz") {
        // canal da Creality (K1/K2/KE/Hi): {"method":"set","params":{"lightSw":0|1}}; o Klipper não tem um nome padrão para a luz
        p.params_9999 = {{"lightSw", f.value("ligar", false) ? 1 : 0}};
    } else if (tipo == "extrudar" || tipo == "recuar") {
        const double mm = valor("distancia", 1, EXTRUSAO_MAX_MM, 10);
        std::ostringstream g;
        g << "M83\nG1 E" << (tipo == "recuar" ? "-" : "") << mm << " F300";
        p.gcode = g.str();
    } else if (tipo == "ventilador_caixa" || tipo == "ventilador_aux") {
        // canais da Creality K: P0 peça, P1 caixa (case), P2 lateral (auxiliar)
        const int pct = static_cast<int>(std::lround(valor("valor", 0, 100, 0)));
        p.gcode       = std::string("M106 P") + (tipo == "ventilador_caixa" ? "1" : "2") + " S" + std::to_string(pct * 255 / 100);
    } else {
        p.recusa = "Este controle ainda não existe para esta impressora.";
    }
    return p;
}

} // namespace creality_regras

// Filament sync for Creality K-series printers with CFS.
//
// Inherits MoonrakerPrinterAgent for all communication / certificates / discovery /
// binding / print-job operations. Overrides fetch_filament_info() to query the
// K-series CFS over its port-9999 WebSocket, convert each loaded slot to an
// AmsTrayData entry, and publish via the base-class build_ams_payload() — the
// same shape used by QidiPrinterAgent and SnapmakerPrinterAgent.
//
// Model detection delegated to CrealityPrint::supports_multi_color_print() (PR #13291).
// For non-CFS K-series boards or when the WS query fails, falls back to the base
// MoonrakerPrinterAgent behaviour.

class CrealityPrintAgent final : public MoonrakerPrinterAgent
{
public:
    struct CFSSlot
    {
        int         box_id  = 0;   // CFS unit index (0 for first box, 1 for chained second box)
        int         slot_id = 0;   // Slot index within the box (0..3)
        std::string color_hex;     // "#RRGGBB"
        std::string filament_type; // "PLA", "ABS", "PETG", ... or "" if the printer cannot name the spool
        std::string brand_name;    // "Hyper PLA", ... or ""
        std::string vendor;        // "Creality", "eSUN", or "" if unknown
    };

    explicit CrealityPrintAgent(std::string log_dir);
    ~CrealityPrintAgent() override = default;

    static AgentInfo get_agent_info_static();
    AgentInfo        get_agent_info() override { return get_agent_info_static(); }

    bool fetch_filament_info(std::string dev_id, FilamentSyncMode sync_mode = FilamentSyncMode::pull) override;

    // Parse the boxsInfo JSON returned by CrealityPrint::query_boxes_info() into
    // a flat list of loaded slots, plus the count of CFS boxes the printer reports.
    static bool parse_cfs_response(const std::string&    response,
                                   std::vector<CFSSlot>& slots,
                                   int&                  box_count,
                                   std::string&          error);

    // Strip PLA/PETG/... subtype suffixes ("PLA Silk", "PLA+", "ABS Pro") to base
    // type so the preset_bundle->filaments.filament_id_by_type() lookup succeeds.
    static std::string normalize_filament_type(const std::string& filament_type);

    // Score visible compatible filament presets against the CFS spool metadata and
    // return the best-matching filament_id. See implementation for scoring details.
    static std::string match_filament_preset(const PresetCollection& filaments,
                                             const std::string&      vendor,
                                             const std::string&      brand_name,
                                             const std::string&      base_type);

    // Filuna 2.5.120: pedidos {"filuna": {"command": "luz" | "extrudar" | "recuar" | "ventilador_caixa" | "ventilador_aux"}}
    // da tela; o resto segue para o agente Moonraker. Responde na hora; o resultado real fica em ultimo_resultado().
    int send_message(std::string dev_id, std::string json_str, int qos, int flag) override;
    int send_message_to_printer(std::string dev_id, std::string json_str, int qos, int flag) override;

    // Resultado real do último comando (G-code, pausar/continuar/parar, temperatura, controle da tela): feito, recusado
    // e por quê, em português simples. Para a tela mostrar (pedido no FILUNA/MARCAS/creality.md).
    struct UltimoComando
    {
        std::string                 comando; // o G-code ou o pedido (nunca a chave de acesso)
        creality_regras::Resultado  resultado;
        bool                        pronto = false; // false enquanto espera a impressora
    };
    UltimoComando ultimo_resultado() const;

protected:
    // Factory-firmware Creality boards (Ender-3 V3 KE and siblings) ship no Moonraker, so the base
    // class upload has nothing to talk to. These fall back to the vendor's own LAN transport, the
    // one the "Send to printer" dialog already uses: HTTP upload on port 80, start over the
    // port-9999 WebSocket. The base path is tried first and is left untouched when it works.
    bool upload_gcode(const std::string& local_path, const std::string& filename,
                      const std::string& base_url, const std::string& api_key,
                      OnUpdateStatusFn update_fn, WasCancelledFn cancel_fn) override;
    bool print_uploaded_file(const PrintParams& params, const std::string& filename) override;
    // Filuna: caminhos de câmera em paralelo para K2/K1 quando o Moonraker não lista a câmera.
    std::string camera_padrao(const std::string& base_url) const override;
    // Factory firmware without Moonraker: when /printer/gcode/script fails, the same line goes over the
    // port-9999 WebSocket (heater targets as nozzleTempControl / bedTempControl, the rest as gcodeCmd).
    void send_gcode_async(const std::string& dev_id, const std::string& gcode,
                          std::function<void(bool)> on_result = {}) const override;

private:
    // Set by upload_gcode when the vendor transport sent the file, which also starts the print.
    bool m_sent_over_lan_transport = false;
    // Filuna 2.5.117: o último arquivo enviado, para a segunda tentativa quando o Moonraker recusa começar.
    std::string m_ultimo_arquivo;
    std::string m_ultimo_nome;
    std::string m_ultima_chave;
    // Guarda do último resultado, compartilhada com as linhas que esperam a impressora (sobrevive ao agente).
    struct GuardaResultado
    {
        std::mutex    mtx;
        UltimoComando ultimo;
    };
    std::shared_ptr<GuardaResultado> m_resultado = std::make_shared<GuardaResultado>();
    // Executa um comando numa linha separada (Moonraker -> canal 9999 só se não houver Moonraker) e grava o resultado.
    // true quando o pedido era da tela do Filuna e já foi atendido aqui
    bool atender_pedido_filuna(const std::string& json_str);
    void executar_async(const std::string& comando, const std::string& gcode, const nlohmann::json& params_9999,
                        std::function<void(bool)> on_result) const;
    bool send_over_lan_transport(const std::string& local_path, const std::string& filename, const std::string& api_key,
                                 OnUpdateStatusFn update_fn, WasCancelledFn cancel_fn);
};

} // namespace Slic3r

#endif
