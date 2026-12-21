#ifndef __QIDI_PRINTER_AGENT_HPP__
#define __QIDI_PRINTER_AGENT_HPP__

#include "IPrinterAgent.hpp"
#include "MoonrakerPrinterAgent.hpp"
#include "bambu_networking.hpp"

#include <algorithm>
#include <cctype>
#include <map>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

namespace Slic3r {

// Filuna: controles próprios da Qidi, sem rede e sem wx (testáveis sozinhos). Nada aqui fala com a impressora: só diz
// o que cada modelo tem e qual G-code a própria Qidi usa. Fontes (detalhes em FILUNA/MARCAS/qidi.md):
//  - comandos LAN do aplicativo da fábrica: QIDIStudio src/slic3r/GUI/PrinterTaskDispatcher.cpp (build_local_task);
//  - macros do firmware: config/printer.cfg e gcode_macro.cfg dos repositórios QIDI_Q1_Pro, QIDI_PLUS4, QIDI_Q2,
//    QIDI_MAX4 (M106 P2/P3, M141 com limite, output_pin caselight);
//  - o que cada modelo tem: perfis de máquina do QIDIStudio (auxiliary_fan, support_chamber_temp_control,
//    is_support_multi_box).
namespace FilunaQidi {

// Os 10 modelos Qidi liberados no catálogo do Filuna. Qualquer outro fica "desconhecido" e não ganha controle próprio.
enum class Modelo { desconhecido, q1_pro, q2, q2c, x_max_3, x_max_4, x_plus_3, x_plus_4, x_plus_5, x_smart_3, x_smart_5 };

struct Capacidades
{
    bool luz              = false; // SET_PIN PIN=caselight
    bool ventilador_aux   = false; // M106 P2 (ventilador lateral)
    bool ventilador_caixa = false; // M106 P3 (circulação/exaustão da câmara)
    int  camara_max       = 0;     // aquecedor da câmara (M141); 0 = não tem ou não confirmado
    bool qidi_box         = false; // aceita a caixa de filamento Qidi Box
};

// "Qidi X-Plus 4", "X-Plus 4 0.4 nozzle", "xplus4" -> Modelo. Só letras e números contam; Q2C é testado antes do Q2.
inline Modelo modelo_de(const std::string& texto)
{
    std::string k;
    for (unsigned char c : texto)
        if (std::isalnum(c))
            k.push_back(char(std::tolower(c)));
    static const std::vector<std::pair<const char*, Modelo>> nomes = {
        {"q1pro", Modelo::q1_pro},     {"q2c", Modelo::q2c},           {"q2", Modelo::q2},
        {"xmax3", Modelo::x_max_3},    {"xmax4", Modelo::x_max_4},     {"xplus3", Modelo::x_plus_3},
        {"xplus4", Modelo::x_plus_4},  {"xplus5", Modelo::x_plus_5},   {"xsmart3", Modelo::x_smart_3},
        {"xsmart5", Modelo::x_smart_5},
    };
    for (const auto& [nome, m] : nomes)
        if (k.find(nome) != std::string::npos)
            return m;
    return Modelo::desconhecido;
}

// O que cada modelo tem. Aquecedor da câmara só onde a macro M141 foi lida no firmware publicado (Q1 Pro 60 °C,
// X-Plus 4/Q2 65 °C, X-Max 4 sensor até 68 °C) ou o perfil da fábrica liga a câmara (X-Plus 5). Série X-3: o
// aquecedor tem outro nome ("hot") e não foi conferido, então fica fora até teste na impressora real.
inline Capacidades capacidades(Modelo m)
{
    switch (m) {
    case Modelo::q1_pro: return {true, true, true, 60, false};
    case Modelo::q2: return {true, true, true, 65, true};
    case Modelo::q2c: return {true, true, true, 0, true};
    case Modelo::x_max_3: return {true, true, true, 0, false};
    case Modelo::x_max_4: return {true, true, true, 65, true};
    case Modelo::x_plus_3: return {true, true, true, 0, false};
    case Modelo::x_plus_4: return {true, true, true, 65, true};
    case Modelo::x_plus_5: return {true, true, true, 65, true};
    case Modelo::x_smart_3: return {true, false, true, 0, false};
    case Modelo::x_smart_5: return {true, false, true, 0, true};
    default: return {};
    }
}

// Controles próprios da Qidi que a tela pode mostrar para o modelo, além dos comuns do Klipper (bico, mesa, home,
// mover, ventilador, velocidade, emergência). Carregar/descarregar pela Qidi Box ficam FORA da lista até o teste na
// impressora real (o firmware que executa LOAD_FILAMENT_CONTROL não é público).
inline std::vector<std::string> controles_proprios(Modelo m)
{
    const Capacidades c = capacidades(m);
    std::vector<std::string> r;
    if (c.luz)
        r.push_back("luz");
    if (c.ventilador_aux)
        r.push_back("ventilador_aux");
    if (c.ventilador_caixa)
        r.push_back("ventilador_caixa");
    if (c.camara_max > 0)
        r.push_back("camara");
    return r;
}

struct Traducao
{
    std::string gcode;          // vazio quando não há comando
    std::string erro;           // motivo em português simples, para a tela
    bool        existe = true;  // false = o modelo não tem este controle
};

// {"command": "luz", "ligar": true} / {"command": "ventilador_aux"|"ventilador_caixa", "valor": 0..100} /
// {"command": "camara", "valor": °C, "confirmado": true} /
// {"command": "carregar"|"descarregar", "unidade": 0..3, "slot": 0..3, "confirmado": true}
// Aquecer e mexer no filamento exigem "confirmado": a tela pergunta ao cliente antes; sem isso nada sai.
inline Traducao traduzir(Modelo m, const nlohmann::json& f)
{
    const Capacidades c    = capacidades(m);
    const std::string tipo = f.is_object() ? f.value("command", std::string()) : std::string();
    // Leitura sem exceção: valor de tipo errado vira "inválido" em vez de derrubar o pedido
    const auto inteiro = [&](const char* chave, int padrao, bool& ok) {
        ok = true;
        if (!f.is_object() || !f.contains(chave))
            return padrao;
        const double d = f[chave].is_number() ? f[chave].get<double>() : -1e9;
        if (d < -1e6 || d > 1e6) {
            ok = false;
            return padrao;
        }
        return int(d);
    };
    const auto booleano = [&](const char* chave) {
        return f.is_object() && f.contains(chave) && f[chave].is_boolean() && f[chave].get<bool>();
    };
    const bool confirmado = booleano("confirmado");
    bool       ok         = true;
    if (tipo == "luz") {
        if (!c.luz)
            return {"", "Não existe nesta impressora.", false};
        return {std::string("SET_PIN PIN=caselight VALUE=") + (booleano("ligar") ? "1" : "0"), ""};
    }
    if (tipo == "ventilador_aux" || tipo == "ventilador_caixa") {
        const bool aux = tipo == "ventilador_aux";
        if (aux ? !c.ventilador_aux : !c.ventilador_caixa)
            return {"", "Não existe nesta impressora.", false};
        const int v = inteiro("valor", 0, ok);
        if (!ok || v < 0 || v > 100)
            return {"", "Velocidade do ventilador fora da faixa (0 a 100%)."};
        return {std::string("M106 P") + (aux ? "2" : "3") + " S" + std::to_string((v * 255 + 50) / 100), ""};
    }
    if (tipo == "camara") {
        if (c.camara_max <= 0)
            return {"", "Esta impressora não tem aquecedor de câmara.", false};
        const int v = inteiro("valor", 0, ok);
        if (!ok || v < 0)
            return {"", "Temperatura da câmara inválida."};
        if (v > c.camara_max)
            return {"", "A câmara desta impressora vai até " + std::to_string(c.camara_max) + " °C."};
        if (v > 0 && !confirmado)
            return {"", "Confirme antes de aquecer a câmara."};
        return {"M141 S" + std::to_string(v), ""};
    }
    if (tipo == "carregar" || tipo == "descarregar") {
        if (!c.qidi_box)
            return {"", "Esta impressora não usa a Qidi Box.", false};
        const int u = inteiro("unidade", 0, ok);
        bool      ok2 = true;
        const int s = inteiro("slot", 0, ok2);
        if (!ok || !ok2 || u < 0 || u > 3 || s < 0 || s > 3)
            return {"", "Escolha um espaço da Qidi Box (caixa 1 a 4, espaço 1 a 4)."};
        if (!confirmado)
            return {"", "Confirme antes de mexer no filamento."};
        return {std::string(tipo == "carregar" ? "LOAD" : "UNLOAD") + "_FILAMENT_CONTROL SLOT=" + std::to_string(u * 4 + s), ""};
    }
    return {"", "", false};
}

// Câmera da Qidi quando o Moonraker não lista nenhuma: o servidor web da impressora (porta 80) repassa o
// ustreamer/mjpg-streamer em /webcam/ (o QIDIStudio usa <impressora>/webcam/?action=snapshot).
inline std::string camera_padrao(const std::string& base_url)
{
    const std::size_t ini  = base_url.find("://");
    std::string       host = ini == std::string::npos ? base_url : base_url.substr(ini + 3);
    host                   = host.substr(0, host.find('/'));
    if (!host.empty() && host[0] == '[')
        host = host.substr(0, host.find(']') + 1); // IPv6 entre colchetes
    else
        host = host.substr(0, host.find(':'));
    if (host.empty())
        return {};
    return "http://" + host + "/webcam/?action=stream";
}

} // namespace FilunaQidi

class QidiPrinterAgent final : public MoonrakerPrinterAgent
{
public:
    explicit QidiPrinterAgent(std::string log_dir);
    ~QidiPrinterAgent() override = default;

    static AgentInfo get_agent_info_static();
    AgentInfo        get_agent_info() override { return get_agent_info_static(); }

    // Override filament sync (Qidi-specific implementation)
    bool fetch_filament_info(std::string dev_id, FilamentSyncMode sync_mode = FilamentSyncMode::pull) override;

    // Builds the SAVE_VARIABLE lines that make each T<n> macro load the Box slot picked for filament n
    static std::string build_tool_slot_script(const std::string& ams_mapping);
    // Builds the body of Moonraker's print start for an uploaded file, naming the plate to print when it is a 3MF
    static nlohmann::json print_start_request(const PrintParams& params, const std::string& filename);

    // Filuna: pedidos {"filuna": {...}} de controles próprios da Qidi (luz, ventiladores aux/caixa, câmara, Qidi Box)
    // viram o G-code da fábrica e seguem pelo mesmo caminho do "gcode_line"; o resto vai para o agente Moonraker.
    int send_message(std::string dev_id, std::string json_str, int qos, int flag) override;
    int send_message_to_printer(std::string dev_id, std::string json_str, int qos, int flag) override;

protected:
    // Saves the Box slot picked for each filament in the print dialog, then starts the print through Moonraker
    bool print_uploaded_file(const PrintParams& params, const std::string& filename) override;
    std::string ams_unit_name(int ams_id) const override { return "Qidi Box " + std::to_string(ams_id + 1); }
    // Filuna: /webcam/?action=stream na porta 80 quando o Moonraker não lista câmera
    std::string camera_padrao(const std::string& base_url) const override { return FilunaQidi::camera_padrao(base_url); }

private:
    struct QidiFilamentDict
    {
        std::map<int, std::string> colors;
        std::map<int, std::string> filaments;
    };

    // Filuna: troca um pedido {"filuna": {...}} próprio da Qidi por "gcode_line". Devolve false quando o pedido não é
    // da Qidi (segue para o Moonraker como veio); true com `resultado` preenchido quando foi tratado aqui.
    bool pedido_qidi(const std::string& json_str, std::string& gcode_line, int& resultado) const;

    // Qidi-specific methods
    bool fetch_slot_info(const std::string&        base_url,
                         const std::string&        api_key,
                         const QidiFilamentDict&   dict,
                         const std::string&        series_id,
                         std::vector<AmsTrayData>& trays,
                         int&                      box_count,
                         std::string&              error);
    bool fetch_filament_dict(const std::string& base_url, const std::string& api_key, QidiFilamentDict& dict, std::string& error) const;
    std::string normalize_filament_type(const std::string& filament_type);
    std::string infer_series_id(const std::string& model_id, const std::string& dev_name);
    std::string normalize_model_key(std::string value);

    // Static helpers
    static void parse_ini_section(const std::string& content, const std::string& section_name, std::map<int, std::string>& result);
    static void parse_filament_sections(const std::string& content, std::map<int, std::string>& result);
    static std::string map_filament_type_to_setting_id(const std::string& filament_type);
};

} // namespace Slic3r

#endif
