#include <boost/asio.hpp> // no Windows o boost precisa vir antes dos cabeçalhos do wxWidgets
#include "FilunaDispositivos.hpp"

#include <wx/sound.h>
#include <regex>
#include <nlohmann/json.hpp>
#include <string>
#include "FilunaIdioma.hpp"
#include "FilunaCasa.hpp"
#include "FilunaCasaAvisos.hpp"
#include "FilunaAoVivo.hpp"

#include "FilunaAtualizacao.hpp"
#include "FilunaDados.hpp"
#include "FilunaPanel.hpp"
#include "FilunaDetetive.hpp"
#include "FilunaImpressao.hpp"
#include "FilunaPerfilBobina.hpp"
#include "FilunaChaves.hpp"
#include "slic3r/Utils/FilunaControles.hpp"
#include "GUI_App.hpp"
#include "HMS.hpp"
#include "MainFrame.hpp"
#include "Plater.hpp"
#include "Tab.hpp"
#include "DeviceManager.hpp"
#include "DeviceCore/DevManager.h"
#include "DeviceCore/DevBed.h"
#include "DeviceCore/DevExtruderSystem.h"
#include "DeviceCore/DevFilaSystem.h"
#include "DeviceCore/DevFan.h"
#include "DeviceCore/DevLamp.h"
#include "DeviceCore/DevHMS.h"
#include "DeviceCore/DevDefs.h"
#include "libslic3r/AppConfig.hpp"
#include "libslic3r/PresetBundle.hpp"
#include "libslic3r/Utils.hpp"
#include "slic3r/Filuna/FilunaDb.hpp"
#include "slic3r/Utils/Http.hpp"
#include "slic3r/Utils/NetworkAgent.hpp"
#include "slic3r/Utils/NetworkAgentFactory.hpp"
#include "slic3r/Utils/FilunaCameraUrls.hpp"
#include "slic3r/Utils/FilunaCameraRelay.hpp"
#include "libslic3r/Time.hpp"
#include "slic3r/Utils/FilunaRede.hpp"
#include "slic3r/Utils/FilunaIp.hpp"
#include "slic3r/Utils/FilunaMqttClient.hpp"
#include "slic3r/Utils/FilunaFlashforgeAgent.hpp"
#include "slic3r/Utils/FilunaElegooCC2Agent.hpp"
#include "slic3r/Utils/FilunaElegooSDCPAgent.hpp"
#include "slic3r/Utils/FilunaBambuLanAgent.hpp"
#include "slic3r/Utils/FilunaPrusaLinkAgent.hpp"
#include "slic3r/Utils/MoonrakerPrinterAgent.hpp"
#include "slic3r/Utils/CrealityPrintAgent.hpp"
#include "slic3r/Utils/QidiPrinterAgent.hpp"
#include "slic3r/Utils/FilunaTelaRegras.hpp"
#include "slic3r/Utils/FilunaParaOSite.hpp"

#include <boost/algorithm/string.hpp>
#include <wx/utils.h>
#include <ctime>
#include <iomanip>
#include <wx/notifmsg.h>
#include <wx/timer.h>
#include "NotificationManager.hpp"
#include <boost/filesystem.hpp>
#include <boost/log/trivial.hpp>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdlib>
#include <cmath>
#include <chrono>
#include <map>
#include <mutex>
#include <set>
#include <sstream>
#include <stdexcept>
#include <thread>
#include <vector>


// Alerta para o cliente sem número (pedido do dono, 15/12/2026): "texto (código X)" vira só o texto na tela e o
// número vai em "codigo_erro" (site, Raio X e suporte). Sem texto conhecido, diz o que fazer em vez de um código.
static void separar_codigo(nlohmann::json& c, const std::string& err)
{
    static const std::regex fim(R"(\s*\((?:código|code)\s+([^)]*)\)\s*$)");
    std::smatch m;
    std::string texto = err;
    if (std::regex_search(err, m, fim)) {
        c["codigo_erro"] = m[1].str();
        texto = err.substr(0, size_t(m.position(0)));
    }
    if (texto.empty() || texto == "A impressora informou um erro" || texto == "A impressora informou uma falha")
        texto = "A impressora parou e avisou um problema. Olhe a tela da impressora para ver o que ela pede";
    c["erro"] = texto;
}

namespace Slic3r { namespace GUI { namespace FilunaDispositivos {

namespace {

// segue FILUNA_SITE_TESTE (homologação), como o resto da API do Slicer
std::string site() { return filuna_site_base(); }

// módulo do catálogo -> fabricante dos perfis do Orca (resources/profiles/<Vendor>.json)
const std::map<std::string, std::string> VENDOR = {
    {"anycubic", "Anycubic"}, {"bambu", "BBL"},   {"creality", "Creality"},   {"elegoo", "Elegoo"},
    {"flashforge", "Flashforge"}, {"qidi", "Qidi"}, {"prusa", "Prusa"},     {"snapmaker", "Snapmaker"},
};

// módulo -> agente de rede da marca (ids em NetworkAgentFactory::register_all_agents). 2.5.120: a tabela mora em
// Utils/FilunaTelaRegras.hpp (testada); a Elegoo é decidida pelo modelo (agente_da_marca, plano seção 13.1).
const std::map<std::string, std::string>& AGENTE = ::Slic3r::Filuna::Tela::AGENTE_DA_MARCA();

// Controles por agente, G-code do Klipper e os "só imprimindo": moram em Utils/FilunaControles.hpp (sem wx, testados em
// tests/slic3rutils/test_filuna_controles.cpp). Plano FILUNA/MOTOR-ORCA-SEGUNDO-PLANO.md, etapas E0 e E1.
using ::Slic3r::Filuna::Controles::CONTROLES;
using ::Slic3r::Filuna::Controles::CONTROLES_HONESTOS;
using ::Slic3r::Filuna::Controles::SO_IMPRIMINDO;
using ::Slic3r::Filuna::Controles::gcode_moonraker;

// 2.5.121 (defeito 8): a impressora do cartão aberto continua lembrada quando cai e volta sozinha quando ela volta.
// Regra em Utils/FilunaTelaRegras.hpp (SelecaoLembrada, testada); documento FILUNA/CORRECAO-2.5.121-BAMBU-RESPOSTA-E-SELECAO.md.
// Só na linha da tela (estado, selecionar, conectar, controle, comando, excluir, esquecer).
::Slic3r::Filuna::Tela::SelecaoLembrada& selecao_lembrada()
{
    static ::Slic3r::Filuna::Tela::SelecaoLembrada s;
    return s;
}
void religar_lembrada(const std::string& dev_id); // abaixo de selecionar()

std::string minusculas(std::string s)
{
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return std::tolower(c); });
    return s;
}

// "Anycubic Kobra 3 V2 0.4 nozzle" -> começa por "Anycubic Kobra 3 V2"
bool nome_cobre_modelo(const std::string& nome_perfil, const std::string& modelo)
{
    return nome_perfil == modelo || nome_perfil.rfind(modelo + " ", 0) == 0;
}

// Catálogo e base de perfis nem sempre escrevem a marca igual ("Q1 Pro 0.4 nozzle" × "Qidi Q1 Pro",
// "Original Prusa MINI" × "Prusa MINI"): compara sem o prefixo da marca e sem diferença de maiúsculas.
std::string sem_marca(std::string s)
{
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    for (const char* p : {"original prusa ", "prusa ", "qidi ", "original "})
        if (s.rfind(p, 0) == 0) {
            s.erase(0, std::string(p).size());
            break;
        }
    return s;
}

bool casa_modelo(const std::string& nome_perfil, const std::string& modelo)
{
    return nome_cobre_modelo(nome_perfil, modelo) || nome_cobre_modelo(sem_marca(nome_perfil), sem_marca(modelo));
}

const json* modulo_do_catalogo(const json& cat, const std::string& id, json& guarda)
{
    for (const auto& m : cat.value("modulos", json::array()))
        if (m.value("id", std::string()) == id) {
            guarda = m;
            return &guarda;
        }
    return nullptr;
}

// Modelos homologados do módulo: pela política (Anycubic em modo Orca) ou pelos perfis do pacote.
std::vector<std::string> homologados(const json& mod)
{
    std::vector<std::string> out;
    if (mod.contains("politica_motor"))
        for (const auto& n : mod["politica_motor"].value("impressoras_disponiveis", json::array()))
            if (n.is_string())
                out.push_back(n.get<std::string>());
    for (const auto& c : mod.value("componentes", json::array()))
        for (const auto& n : c.value("impressoras", json::array()))
            if (n.is_string())
                out.push_back(n.get<std::string>());
    return out;
}

std::vector<std::string> indisponiveis(const json& mod)
{
    std::vector<std::string> out;
    if (mod.contains("politica_motor"))
        for (const auto& n : mod["politica_motor"].value("impressoras_indisponiveis", json::array()))
            if (n.is_string())
                out.push_back(n.get<std::string>());
    return out;
}

std::string mensagem_indisponivel(const json& mod)
{
    if (mod.contains("politica_motor"))
        return mod["politica_motor"].value("mensagem_indisponivel",
                                           std::string("Impressora não disponível: este modelo ainda não tem perfil homologado no Filuna."));
    return "Impressora não disponível: este modelo ainda não foi homologado no Filuna.";
}

const VendorProfile* vendor_profile(const std::string& vendor_id)
{
    PresetBundle* bundle = wxGetApp().preset_bundle;
    if (bundle == nullptr)
        return nullptr;
    auto it = bundle->vendors.find(vendor_id);
    return it == bundle->vendors.end() ? nullptr : &it->second;
}

// Modelos da base de perfis (resources/profiles/<Vendor>.json), presentes em TODA instalação.
// bundle->vendors só tem fabricantes já instalados pelo usuário — num Filuna recém-instalado está
// vazio e o assistente mostrava "0 modelo(s)" para tudo (beta 14/11). A base é a fonte da lista.
struct ModeloBase
{
    std::string              id, nome, familia;
    std::vector<std::string> bicos;
};

std::vector<ModeloBase> modelos_da_base(const std::string& vendor_id)
{
    std::vector<ModeloBase> out;
    const boost::filesystem::path dir = boost::filesystem::path(resources_dir()) / "profiles";
    boost::filesystem::ifstream   f(dir / (vendor_id + ".json"), std::ios::binary);
    if (!f.good())
        return out;
    json v = json::parse(f, nullptr, false);
    if (v.is_discarded())
        return out;
    for (const auto& e : v.value("machine_model_list", json::array())) {
        ModeloBase m;
        m.nome = e.value("name", std::string());
        if (m.nome.empty())
            continue;
        const std::string sub = e.value("sub_path", std::string());
        if (!sub.empty()) {
            boost::filesystem::ifstream fs(dir / vendor_id / sub, std::ios::binary);
            if (fs.good()) {
                json d = json::parse(fs, nullptr, false);
                if (!d.is_discarded()) {
                    m.id      = d.value("model_id", std::string());
                    m.familia = d.value("family", vendor_id);
                    std::string       nd = d.value("nozzle_diameter", std::string());
                    std::stringstream ss(nd);
                    std::string       b;
                    while (std::getline(ss, b, ';'))
                        if (!b.empty())
                            m.bicos.push_back(b);
                }
            }
        }
        out.push_back(std::move(m));
    }
    return out;
}

// Caminho relativo à página (resources/web/filuna/) para a foto oficial do modelo (cover do Orca).
std::string cover(const std::string& vendor_id, const std::string& model_id, const std::string& nome = std::string())
{
    // Cada marca nomeia a foto de um jeito: pelo model_id (Anycubic, Bambu…) ou pelo nome do modelo (Elegoo:
    // "Elegoo Centauri Carbon 2_cover.png", model_id "Elegoo-CC2"). Tenta os dois, para todas as marcas.
    for (const std::string& base : {model_id, nome}) {
        if (base.empty())
            continue;
        const boost::filesystem::path p = boost::filesystem::path(resources_dir()) / "profiles" / vendor_id / (base + "_cover.png");
        if (boost::filesystem::exists(p)) {
            std::string rel = "../../profiles/" + vendor_id + "/" + base + "_cover.png";
            boost::replace_all(rel, " ", "%20");
            return rel;
        }
    }
    return std::string();
}

// Preset de máquina do sistema para o modelo (bico padrão 0.4 quando houver).
const Preset* preset_do_modelo(const std::string& vendor_id, const std::string& modelo)
{
    PresetBundle* bundle = wxGetApp().preset_bundle;
    if (bundle == nullptr)
        return nullptr;
    const Preset* melhor = nullptr;
    for (const Preset& p : bundle->printers) {
        if (!p.is_system || p.vendor == nullptr || p.vendor->id != vendor_id)
            continue;
        const std::string pm = p.config.has("printer_model") ? p.config.opt_string("printer_model") : std::string();
        if (pm != modelo && !nome_cobre_modelo(p.name, modelo))
            continue;
        if (melhor == nullptr || p.name.find("0.4") != std::string::npos)
            melhor = &p;
        if (p.name.find("0.4") != std::string::npos)
            break;
    }
    return melhor;
}

std::string estado_legivel(MachineObject* o)
{
    if (o == nullptr)
        return "desligada";
    if (!o->is_online())
        return "desligada";
    if (o->print_status == "FAILED")
        return "falhou";
    if (o->is_in_printing_pause())
        return "pausada";
    // 2.5.122 (FILUNA/MARCAS/elegoo-cc2.md seção 9): na CC2, PREPARE só sai de estado_seguro quando ela está ocupada
    // ou não disse o que faz SEM impressão em andamento (no meio de uma impressão o agente mantém RUNNING/PAUSE)
    if (o->printer_agent_id == "filuna_elegoo_cc2" && o->print_status == "PREPARE")
        return "ocupada";
    if (o->is_in_printing())
        return "imprimindo";
    if (o->print_status == "FINISH")
        return "concluida";
    return "livre";
}

// Entradas em que o filamento foi trocado depois de conectar (dev_id -> {"unidade:slot"}). Fica até o cliente
// responder a pergunta do estoque na tela de Dispositivos ("dispositivos.troca_vista").
std::map<std::string, std::set<std::string>>& trocados()
{
    static std::map<std::string, std::set<std::string>> t;
    return t;
}

json cores_de(MachineObject* o)
{
    json cores = json::array();
    auto fila = o->GetFilaSystem();
    if (!fila)
        return cores;
    for (auto& [ams_id, ams] : fila->GetAmsList()) {
        if (ams == nullptr)
            continue;
        for (auto& [tray_id, tray] : ams->GetTrays()) {
            if (tray == nullptr)
                continue;
            cores.push_back({{"unidade", ams_id}, {"slot", tray_id}, {"cor", tray->color}, {"material", tray->m_fila_type}, {"marca", tray->sub_brands},
                             {"vazio", tray->color.empty()}});
        }
    }
    return cores;
}

// Raio X do equipamento: tudo o que a impressora informa além do básico, para o histórico e o diagnóstico.
// Junta o que o agente da marca mediu (Filuna::extra: potência, rotação, placas no Klipper) com o que o relatório
// já traz no MachineObject (câmara, alvo da mesa, Wi-Fi, coolers, caixas de filamento, HMS, firmware).
json extra_de(MachineObject* o)
{
    json ex = json::parse(Filuna::extra(o->get_dev_id()), nullptr, false);
    if (!ex.is_object())
        ex = json::object();
    if (DevBed* bed = o->GetBed())
        ex["mesa_alvo"] = bed->GetBedTempTarget();
    if (o->chamber_temp > -100.0f && o->chamber_temp != 0.0f)
        ex["camara"] = std::round(o->chamber_temp * 10.0f) / 10.0f;
    if (!o->wifi_signal.empty())
        ex["wifi"] = o->wifi_signal;
    const std::string& ag = o->printer_agent_id;
    if ((ag == "filuna_bambu_lan" || ag == "bbl") && o->GetFan() != nullptr) {
        DevFan* f = o->GetFan();
        ex["coolers"] = {{"peca", f->GetCoolingFanSpeed()}, {"hotend", f->GetHeatBreakFanSpeed()}, {"auxiliar", f->GetBigFan1Speed()},
                         {"camara", f->GetBigFan2Speed()}};
    }
    if (auto fila = o->GetFilaSystem()) {
        json caixas = json::array();
        for (auto& [ams_id, ams] : fila->GetAmsList()) {
            if (ams == nullptr)
                continue;
            json cx = {{"unidade", ams_id}};
            if (ams->GetCurrentTemperature() > -100.0f && ams->GetCurrentTemperature() < 200.0f)
                cx["temperatura"] = std::round(ams->GetCurrentTemperature() * 10.0f) / 10.0f;
            if (ams->GetHumidityPercent() >= 0)
                cx["umidade"] = ams->GetHumidityPercent();
            else if (o->is_support_ams_humidity)
                cx["umidade_nivel"] = ams->GetHumidityLevel(); // 1 (seco) a 5 (úmido) no AMS da Bambu
            if (cx.size() > 1)
                caixas.push_back(cx);
        }
        if (!caixas.empty())
            ex["caixas"] = caixas;
    }
    if (DevHMS* hms = o->GetHMS()) {
        json lista = json::array();
        for (const auto& it : hms->GetHMSItems())
            lista.push_back({{"codigo", it.get_long_error_code()}, {"nivel", int(it.get_level())}});
        if (!lista.empty())
            ex["hms"] = lista;
    }
    const std::string fw = o->get_ota_version();
    if (!fw.empty())
        ex["firmware"] = fw;
    return ex;
}

// Câmera ao vivo que o agente da marca descobriu (Filuna::set_camera_url). Vídeo em HTTP-FLV (Anycubic e outras): a
// tela lê pelo repasse local, que acrescenta a permissão que a impressora não manda; câmera pelo repasse local também
// para as demais (permite à tela tirar uma foto para a IA conferir a mesa e mostrar o quadro nos cartões).
void camera_do_agente(json& c, const std::string& dev_id)
{
    const std::string cam = Filuna::camera_url(dev_id);
    if (cam.empty())
        return;
    // Creality com câmera WebRTC (K2, K1C novo, Hi): o agente só marca "webrtc://<ip>:8000/...". Quem recebe o vídeo é
    // o navegador embutido (tela camera-webrtc.js) e o repasse local entrega como FLV, igual à Bambu por RTSP. O
    // endereço leva o código desta execução ("k"): vale só neste computador e nunca é mandado ao site.
    const std::string marca_webrtc = "webrtc://";
    if (cam.compare(0, marca_webrtc.size(), marca_webrtc) == 0) {
        std::string host = cam.substr(marca_webrtc.size());
        host             = host.substr(0, host.find('/'));
        host             = host.substr(0, host.find(':'));
        const int porta  = Filuna::CameraRelay::porta();
        std::string h, pt, cm;
        if (host.empty() || porta <= 0 || !Filuna::CameraRelay::destino_valido("http://" + host + "/", h, pt, cm))
            return;
        Filuna::CameraRelay::set_webrtc(dev_id, host);
        c["camera"]        = true;
        c["camera_url"]    = "creality-webrtc/flv";
        c["camera_webrtc"] = true;
        c["camera_flv"]    = "http://127.0.0.1:" + std::to_string(porta) + "/webrtc?d=" + Http::url_encode(dev_id) + "&k=" +
                             Filuna::CameraRelay::token() + "&m=ver";
        return;
    }
    c["camera_url"] = cam;
    std::string h, pt, cm;
    const int   porta = cam.size() > 4 && Filuna::CameraRelay::destino_valido(cam, h, pt, cm) ? Filuna::CameraRelay::porta() : 0;
    if (porta <= 0)
        return;
    const std::string repasse = "http://127.0.0.1:" + std::to_string(porta) + "/cam?u=" + Http::url_encode(cam);
    c["camera_repasse"]       = repasse;
    if (!FilunaChaves::motor_unico()) {
        if (cam.find("/flv") != std::string::npos)
            c["camera_flv"] = repasse;
        return;
    }
    // 2.5.120 (seção 13.5, pedido A da Anycubic): tipo verificado pelo agente pelos primeiros bytes
    // (ajustes.camera_tipo). A Kobra X entrega FLV em /live/<código>, sem "/flv" no endereço.
    const json        ajc  = json::parse(Filuna::ajustes(dev_id), nullptr, false);
    const std::string tipo = ajc.is_object() ? ajc.value("camera_tipo", std::string()) : std::string();
    if (tipo == "flv" || (tipo.empty() && cam.find("/flv") != std::string::npos))
        c["camera_flv"] = repasse;
    if (!tipo.empty())
        c["camera_tipo"] = tipo;
}

// Filuna 2.5.117 (caso K2 do Jeff): Creality pela rede não diz o modelo ao Orca, e a tela mostrava o nome do aparelho
// ("K2-48A7") como modelo, com o aviso falso de perfil de outra impressora. O nome de fábrica começa pelo modelo.
std::string modelo_creality_pelo_nome(const std::string& nome)
{
    std::string n;
    for (char ch : nome)
        if (std::isalnum(static_cast<unsigned char>(ch)))
            n += static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
    static const std::vector<std::pair<std::string, std::string>> tabela = {
        {"K2PLUS", "Creality K2 Plus"}, {"K2PRO", "Creality K2 Pro"}, {"K2SE", "Creality K2 SE"}, {"K2", "Creality K2"},
        {"K1MAX", "Creality K1 Max"},   {"K1SE", "Creality K1 SE"},   {"K1C", "Creality K1C"},    {"K1", "Creality K1"}};
    for (const auto& [prefixo, modelo] : tabela)
        if (n.rfind(prefixo, 0) == 0)
            return modelo;
    return {};
}

// 2.5.120 (plano seção 13.2): o agente Klipper/Qidi/Snapmaker/Creality da impressora aberta agora. O agente de rede do
// programa é um só; o que depende dele (capacidades lidas da configuração do Klipper) só vale para a impressora ativa.
std::shared_ptr<MoonrakerPrinterAgent> klipper_conectado(MachineObject* o)
{
    DeviceManager* dev = wxGetApp().getDeviceManager();
    if (o == nullptr || dev == nullptr || dev->get_selected_machine() != o || o->get_agent() == nullptr)
        return nullptr;
    return std::dynamic_pointer_cast<MoonrakerPrinterAgent>(o->get_agent()->get_printer_agent());
}

// O que a impressora conectada tem além da tabela (só com a chave motor_unico): Flashforge pela leitura do /detail
// (a lista do agente substitui a tabela), Qidi pelo modelo (FilunaQidi::controles_proprios) e Klipper pelas capacidades.
::Slic3r::Filuna::Controles::Extras extras_do_cartao(MachineObject* o, const std::string& modelo)
{
    ::Slic3r::Filuna::Controles::Extras ex;
    const std::string& ag = o->printer_agent_id;
    if (ag == "filuna_flashforge_lan") {
        const json detail = json::parse(Filuna::bruto(o->get_dev_id()), nullptr, false);
        if (detail.is_object() && !detail.empty()) {
            ex.substitui = true;
            ex.lista         = FilunaFlashforgeAgent::controles_existentes(detail); // "camera": a preparação liga o vídeo
            ex.so_imprimindo = FilunaFlashforgeAgent::so_imprimindo();
        }
        return ex;
    }
    if (ag == "qidi")
        ex.lista = FilunaQidi::controles_proprios(FilunaQidi::modelo_de(modelo));
    if (ag == "qidi" || ag == "snapmaker" || ag == "moonraker")
        if (auto k = klipper_conectado(o))
            for (const std::string& x : ::Slic3r::Filuna::Controles::extras_do_klipper(k->capacidades_filuna()))
                if (std::find(ex.lista.begin(), ex.lista.end(), x) == ex.lista.end())
                    ex.lista.push_back(x);
    return ex;
}

json card(MachineObject* o)
{
    json c = {{"dev_id", o->get_dev_id()}, {"nome", o->get_dev_name()}, {"ip", o->get_dev_ip()}, {"modelo", o->printer_type},
              {"modelo_nome", std::string(o->get_printer_type_display_str().ToUTF8().data())},
              {"ligada", o->is_online()},      {"estado", estado_legivel(o)},
              {"conexao", o->dev_connection_type}, {"agente", o->printer_agent_id},
              {"progresso", o->mc_print_percent}, {"restante_s", o->mc_left_time}, {"etapa", o->stage_curr},
              {"camera", o->has_ipcam},          {"cores", cores_de(o)},
              {"sinc_filamentos", true}}; // a tela pode pedir "dispositivos.filamentos_projeto"
    if (o->printer_agent_id == "crealityprint" || o->printer_agent_id == "moonraker") {
        const std::string mn = c.value("modelo_nome", std::string());
        if (mn.empty() || mn == "Desconhecido" || mn == "Unknown" || mn == o->get_dev_name())
            if (const std::string m = modelo_creality_pelo_nome(o->get_dev_name()); !m.empty())
                c["modelo_nome"] = m;
    }
    // 2.5.110: Bambu em modo LAN — o cartão mostra "Trocar código de acesso" e pede o código quando a impressora o recusou
    // 17/12/2026: todas as impressoras pela rede local têm "Trocar endereço"; as que usam código ou chave têm também
    // "Trocar código de acesso" (antes só a Bambu)
    if (o->dev_connection_type == "lan" || o->is_local())
        c["troca_endereco"] = true;
    if (o->printer_agent_id == "filuna_flashforge_lan" || o->printer_agent_id == "filuna_elegoo_cc2" ||
        o->printer_agent_id == "filuna_prusalink")
        c["troca_codigo"] = true;
    if (o->printer_agent_id == "filuna_bambu_lan") {
        c["troca_codigo"]    = true;
        // recusado pela impressora, ou nem há código guardado (caso Rudney, 16/12: chegou em branco e o cartão só dizia
        // "desligada"; sem código o agente nem tenta conectar, então a impressora não chega a recusar)
        const std::string cod = o->get_access_code();
        c["codigo_vazio"]    = cod.empty() || cod == "lan";
        c["codigo_recusado"] = Filuna::MqttClient::codigo_recusado(o->get_dev_ip()) || c["codigo_vazio"].get<bool>();
    }
    if (DevBed* bed = o->GetBed())
        c["mesa"] = {{"atual", bed->GetBedTemp()}};
    if (DevExtderSystem* ext = o->GetExtderSystem()) {
        c["bico"] = {{"atual", ext->GetNozzleTempCurrent(0)}, {"alvo", ext->GetNozzleTempTarget(0)}};
        // Raio X da Impressora: qual filamento estava passando quando deu o erro
        if (const auto atual = ext->GetCurrentExtder(); atual && !atual->GetSlotNow().slot_id.empty())
            c["slot_ativo"] = {{"unidade", atual->GetSlotNow().ams_id}, {"slot", atual->GetSlotNow().slot_id}};
    }
    // Raio X da Impressora: em que camada e com que código o erro aconteceu
    c["camada"]  = o->curr_layer;
    c["camadas"] = o->total_layers;
    c["peca"]    = o->subtask_name; // Filuna Home: o aviso diz qual peça terminou
    c["pular_ok"] = o->is_support_partskip; // Bambu: a impressora deixa pular peça da mesa
    if (o->print_error != 0 && unsigned(o->print_error) != 0x0300400Cu && unsigned(o->print_error) != 0x0500400Eu)
        c["codigo_erro"] = o->get_print_error_str();
    // Regra da lista em Utils/FilunaControles.hpp (lista_do_cartao). Chave motor_unico (E1): botões honestos e a linha
    // "Não existe nesta impressora"; desligada, a lista é a da 2.5.119 e o campo controles_nao_existem não é gravado.
    json controles = json::array(), espera = json::array();
    {
        const bool honesto = FilunaChaves::motor_unico();
        // 2.5.120 (seção 13.2): com a chave, a lista é a de cada marca mais o que a impressora conectada tem (Extras)
        const std::string modelo = c.value("modelo_nome", std::string()) + " " + o->printer_type;
        const ::Slic3r::Filuna::Controles::Extras ex = honesto ? extras_do_cartao(o, modelo) : ::Slic3r::Filuna::Controles::Extras{};
        const ::Slic3r::Filuna::Controles::Lista l =
            ::Slic3r::Filuna::Controles::lista_do_cartao(o->printer_agent_id, !cores_de(o).empty(), o->is_in_printing(), honesto, ex);
        for (const std::string& k : l.controles)
            if (k != "camera") // Flashforge: a câmera não é botão; a preparação da tela liga o vídeo (seção 13.5)
                controles.push_back(k);
        for (const std::string& k : l.controles_impressao)
            espera.push_back(k);
        json nao_existem = json::array();
        for (const std::string& k : l.nao_existem)
            nao_existem.push_back(k);
        if (honesto) { // chave desligada: o cartão sai igual ao da 2.5.119, sem os campos novos
            c["controles_nao_existem"] = nao_existem; // E1: a tela diz "Não existe nesta impressora: ..."
            // Qidi X-Max 4: o ventilador da câmara desliga o aquecedor da câmara (FILUNA/MARCAS/qidi.md)
            if (const std::string aviso = ::Slic3r::Filuna::Tela::aviso_controles(o->printer_agent_id, modelo); !aviso.empty())
                c["aviso_controles"] = aviso;
            // Bambu com xyz_ctrl (fun bit 38): a impressora só anda 1 ou 10 mm por pedido (seção 13.4)
            if ((o->printer_agent_id == "filuna_bambu_lan" || o->printer_agent_id == "bbl") && o->m_support_mqtt_axis_control)
                c["passos_mover"] = json::array({1, 10});
        }
    }
    // estado real da luz, para as marcas cujo protocolo informa (a tela usa no lugar do "último comando enviado")
    {
        const std::string& ag = o->printer_agent_id;
        if ((ag == "filuna_anycubic_lan" || ag == "filuna_elegoo_cc2" || ag == "filuna_bambu_lan" || ag == "bbl") && o->GetLamp() != nullptr)
            c["luz"] = o->GetLamp()->IsChamberLightOn();
    }
    c["controles"]           = controles;
    c["controles_impressao"] = espera; // existem, mas só durante uma impressão
    // Bambu em modo LAN: A1, A1 mini, P1 e A2 mandam JPEG pela porta 6000 (rtsp_url "disable"); P2S, X1 e H2 usam
    // RTSPS (rtsp_url "rtsps://..."), que este repasse ainda não converte.
    if (o->printer_agent_id == "filuna_bambu_lan" && !o->get_access_code().empty() && !o->get_dev_ip().empty() &&
        !boost::algorithm::starts_with(o->local_rtsp_url, "rtsp")) {
        Filuna::CameraRelay::set_bambu(o->get_dev_id(), o->get_dev_ip(), o->get_access_code());
        if (const int porta = Filuna::CameraRelay::porta(); porta > 0) {
            c["camera"]         = true;
            c["camera_url"]     = "bambu-lan";
            c["camera_repasse"] = "http://127.0.0.1:" + std::to_string(porta) + "/bambu?d=" + Http::url_encode(o->get_dev_id());
        }
    } else if (o->printer_agent_id == "filuna_bambu_lan" && boost::algorithm::starts_with(o->local_rtsp_url, "rtsps://") &&
               !o->get_access_code().empty()) {
        // P2S, X1, H2: H.264 por RTSPS, convertido para FLV no repasse (tocador mpegts.js da tela)
        Filuna::CameraRelay::set_bambu(o->get_dev_id(), o->get_dev_ip(), o->get_access_code());
        Filuna::CameraRelay::set_bambu_rtsp(o->get_dev_id(), o->local_rtsp_url);
        if (const int porta = Filuna::CameraRelay::porta(); porta > 0) {
            c["camera"]     = true;
            c["camera_url"] = "bambu-rtsp/flv";
            c["camera_flv"] = "http://127.0.0.1:" + std::to_string(porta) + "/bambu-rtsp?d=" + Http::url_encode(o->get_dev_id());
        }
    }
    camera_do_agente(c, o->get_dev_id());
    // 2.5.120 (seção 13.5): Flashforge 5M/5M Pro com câmera informa http://<ip>:8080/?action=stream (MJPEG) em
    // ipcam.rtsp_url; a tela mostra pelo repasse local, como imagem. Só com a chave.
    if (FilunaChaves::motor_unico() && o->printer_agent_id == "filuna_flashforge_lan" && !c.contains("camera_repasse") &&
        boost::algorithm::starts_with(o->local_rtsp_url, "http://")) {
        std::string h, pt, cm;
        if (const int porta = Filuna::CameraRelay::porta();
            porta > 0 && Filuna::CameraRelay::destino_valido(o->local_rtsp_url, h, pt, cm)) {
            c["camera"]         = true;
            c["camera_url"]     = o->local_rtsp_url;
            c["camera_repasse"] = "http://127.0.0.1:" + std::to_string(porta) + "/cam?u=" + Http::url_encode(o->local_rtsp_url);
            c["camera_tipo"]    = "mjpeg";
        }
    }
    // Detetive (2.5.118): sem câmera no cartão, o motivo em palavras simples (quando o Detetive sabe)
    if (!c.value("camera", false))
        if (const std::string aviso = FilunaDetetive::camera_aviso(o->get_dev_id()); !aviso.empty())
            c["camera_aviso"] = aviso;
    std::string err = Filuna::erro(o->get_dev_id());
    // Bambu: o erro vem no próprio relatório (print_error), com o texto oficial da Bambu quando conhecido
    // Cancelada pelo cliente (0300-400C): não é erro da impressora, nem para o site nem para o Raio X.
    const bool cancelada = unsigned(o->print_error) == 0x0300400Cu || unsigned(o->print_error) == 0x0500400Eu;
    if (err.empty() && o->print_error != 0 && !cancelada && o->printer_agent_id == "filuna_bambu_lan") {
        wxString txt;
        if (HMSQuery* q = wxGetApp().get_hms_query())
            txt = q->query_print_error_msg(o, o->print_error);
        err = (txt.empty() ? std::string("A impressora informou um erro") : std::string(txt.ToUTF8().data())) + " (código " + o->get_print_error_str() + ")";
    }
    if (!err.empty())
        separar_codigo(c, err); // último erro informado pela impressora: nome do problema na tela, número só no registro
    {
        auto tr = trocados().find(o->get_dev_id());
        if (tr != trocados().end() && !tr->second.empty())
            c["trocados"] = json(tr->second); // entradas com filamento trocado, à espera do cadastro no estoque
    }
    const json ajs = json::parse(Filuna::ajustes(o->get_dev_id()), nullptr, false);
    if (ajs.is_object() && !ajs.empty())
        c["ajustes"] = ajs; // ventiladores e velocidade como a impressora informa
    const json arqs = json::parse(Filuna::arquivos(o->get_dev_id()), nullptr, false);
    if (arqs.is_array() && !arqs.empty())
        c["arquivos"] = arqs; // últimos arquivos guardados na impressora
    c["extra"] = extra_de(o);
    return c;
}

// dev_id -> id da impressora cadastrada no banco local (vínculo guardado no app_config)
std::string chave_vinculo(const std::string& dev_id) { return "filuna_dispositivo_" + dev_id; }

// Agentes que falam com o Moonraker (Klipper). Eles não procuram a impressora na rede: só anunciam o IP gravado no
// perfil (MoonrakerPrinterAgent::start_discovery). Para estas marcas o Filuna faz a busca na rede local.
bool agente_moonraker(const std::string& ag)
{
    return ag == "snapmaker" || ag == "qidi" || ag == "crealityprint" || ag == "moonraker";
}

// O endereço responde como Moonraker? Devolve o nome da máquina (hostname) quando houver.
bool moonraker_responde(const std::string& host, std::string& nome)
{
    bool ok = false;
    Http::get("http://" + host + "/printer/info")
        .timeout_connect(2)
        .timeout_max(4)
        .on_complete([&ok, &nome](std::string body, unsigned status) {
            if (status != 200)
                return;
            const json j = json::parse(body, nullptr, false);
            if (j.is_object() && j.contains("result") && j["result"].is_object()) {
                ok   = true;
                nome = j["result"].value("hostname", std::string());
            }
        })
        .on_error([&host](std::string, std::string erro, unsigned) {
            BOOST_LOG_TRIVIAL(info) << "Filuna: " << host << " não é Moonraker: " << erro;
        })
        .perform_sync();
    return ok;
}

// Som do fim da impressão (resources/filuna/sons/fim-impressao.wav, feito para o Filuna). Toca sem travar a tela.
void tocar_som_fim()
{
#if wxUSE_SOUND
    if (AppConfig* c = wxGetApp().app_config)
        if (c->get("filuna_pref_som_fim") == "false")
            return;
    static wxSound som;
    if (!som.IsOk()) {
        const boost::filesystem::path arq = boost::filesystem::path(resources_dir()) / "filuna" / "sons" / "fim-impressao.wav";
        if (!boost::filesystem::exists(arq) || !som.Create(wxString::FromUTF8(arq.string())))
            return;
    }
    som.Play(wxSOUND_ASYNC);
#endif
}

// Resultado da última busca Klipper, para o diagnóstico da tela ("busca terminou sem achar").
std::mutex& busca_mutex()
{
    static std::mutex m;
    return m;
}
json& busca_info()
{
    static json j = json::object();
    return j;
}

// Procura na rede local impressoras Moonraker (portas 7125 e 80) e as põe na lista da rede do programa com o
// agente da marca escolhida no assistente. Roda numa linha separada; o resultado entra pela linha da tela.
void procurar_moonraker(const std::string& agente, const std::string& modelo, const std::string& printer_type)
{
    static std::atomic<bool> rodando{false};
    if (rodando.exchange(true))
        return;
    std::thread([agente, modelo, printer_type] {
        std::vector<std::string> ips;
        const std::vector<std::string> redes = Filuna::redes_locais();
        {
            std::lock_guard<std::mutex> l(busca_mutex());
            busca_info() = {{"redes", redes}, {"rodando", true}};
        }
        for (const auto& prefixo : redes)
            for (int i = 1; i < 255; ++i)
                ips.push_back(prefixo + std::to_string(i));
        std::vector<std::pair<std::string, std::string>> achadas; // endereço (ip ou ip:porta), nome
        std::set<std::string> vistos;
        for (const unsigned short porta : {static_cast<unsigned short>(7125), static_cast<unsigned short>(80)}) // Moonraker direto, depois atrás do nginx
            for (const auto& ip : Filuna::portas_abertas(ips, porta, std::chrono::milliseconds(900))) {
                if (vistos.count(ip))
                    continue;
                const std::string host = porta == 80 ? ip : ip + ":" + std::to_string(porta);
                std::string nome;
                if (moonraker_responde(host, nome)) {
                    vistos.insert(ip);
                    achadas.emplace_back(host, nome);
                }
            }
        BOOST_LOG_TRIVIAL(info) << "Filuna: busca Moonraker (" << agente << ") achou " << achadas.size() << " em " << ips.size() << " endereços";
        {
            std::lock_guard<std::mutex> l(busca_mutex());
            busca_info()["rodando"]   = false;
            busca_info()["enderecos"] = ips.size();
            busca_info()["achadas"]   = achadas.size();
        }
        wxGetApp().CallAfter([achadas, agente, modelo, printer_type] {
            DeviceManager* dev = wxGetApp().getDeviceManager();
            if (dev == nullptr)
                return;
            for (const auto& [host, nome] : achadas) {
                const std::string ip = host.substr(0, host.find(':'));
                BBLocalMachine m;
                m.dev_name         = (nome.empty() ? modelo : nome) + " (" + ip + ")";
                m.dev_ip           = host;
                m.dev_id           = "ip-" + ip;
                m.printer_type     = printer_type.empty() ? modelo : printer_type;
                m.printer_agent_id = agente;
                m.access_code      = "lan";
                dev->insert_local_device(m, "lan", "free", "", "lan");
            }
        });
        rodando = false;
    }).detach();
}

} // namespace

std::string vendor_orca(const std::string& modulo_id)
{
    auto it = VENDOR.find(minusculas(modulo_id));
    return it == VENDOR.end() ? std::string() : it->second;
}

// Elegoo pelo modelo: Centauri 2 e Centauri Carbon 2 = CC2; outra Centauri = SDCP; Neptune 4 e OrangeStorm Giga =
// Klipper/Moonraker; Neptune Marlin = sem rede (plano seção 13.1; regra testada em test_filuna_tela.cpp).
std::string agente_da_marca(const std::string& modulo_id, const std::string& modelo)
{
    return ::Slic3r::Filuna::Tela::agente_da_marca(modulo_id, modelo);
}

// Vínculo do agente por modelo (plano seção 13.1): GUI_App::resolve_printer_agent_id lê primeiro
// "filuna_agente_<Fabricante>_<printer_model>" e, sem ele, "filuna_agente_<Fabricante>" (o de antes). Uma Centauri Carbon
// e uma Neptune 4 do mesmo cliente deixam de dividir um agente só.
void gravar_vinculo(AppConfig* cfg, const std::string& vid, const std::string& model_id, const std::string& agente)
{
    if (cfg == nullptr || vid.empty())
        return;
    cfg->set("filuna_agente_" + vid, agente);
    if (!model_id.empty())
        cfg->set("filuna_agente_" + vid + "_" + model_id, agente);
}

json fabricantes()
{
    FilunaAtualizacao& atual = FilunaAtualizacao::instancia();
    const json cat = atual.catalogo();
    json lista = json::array();
    for (const auto& m : cat.value("modulos", json::array())) {
        const std::string id = m.value("id", std::string());
        if (id.empty() || !VENDOR.count(id))
            continue;
        const std::string vid = vendor_orca(id);
        const auto base = modelos_da_base(vid);
        const auto ok = homologados(m);
        int disponiveis = 0;
        for (const auto& pm : base)
            if (std::any_of(ok.begin(), ok.end(), [&](const std::string& n) { return casa_modelo(n, pm.nome) || (!pm.id.empty() && n == pm.id); }))
                ++disponiveis;
        lista.push_back({{"id", id}, {"nome", m.value("nome", vid)}, {"versao", m.value("versao", std::string())},
                         {"estado", m.value("estado", std::string())},
                         {"logo", site() + "/api/slicer/v1/modulos/logos/" + id},
                         {"modelos_disponiveis", disponiveis},
                         {"modo_motor", m.contains("politica_motor") ? m["politica_motor"].value("modo", std::string()) : std::string("OFICIAL")},
                         {"nota", m.contains("politica_motor") ? m["politica_motor"].value("nota_catalogo", std::string()) : std::string()},
                         {"complemento_instalado", atual.modulo_atualizado(id)}});
    }
    return {{"fabricantes", lista}, {"conta", !atual.visiveis().empty()}};
}

json modelos(const std::string& modulo_id)
{
    const json cat = FilunaAtualizacao::instancia().catalogo();
    json guarda;
    const json* m = modulo_do_catalogo(cat, modulo_id, guarda);
    if (m == nullptr)
        return {{"erro", "Fabricante fora do catálogo desta conta."}};
    const std::string vid = vendor_orca(modulo_id);
    const auto base = modelos_da_base(vid);
    if (base.empty())
        return {{"erro", "Perfis do fabricante não estão nesta versão do Filuna."}};
    const auto ok = homologados(*m);
    const auto fora = indisponiveis(*m);
    json lista = json::array();
    for (const auto& pm : base) {
        const bool disponivel = std::any_of(ok.begin(), ok.end(), [&](const std::string& n) { return casa_modelo(n, pm.nome) || (!pm.id.empty() && n == pm.id); }) &&
                                std::none_of(fora.begin(), fora.end(), [&](const std::string& n) { return n == pm.nome; });
        json bicos = json::array();
        for (const auto& v : pm.bicos)
            bicos.push_back(v);
        lista.push_back({{"id", pm.id}, {"nome", pm.nome}, {"familia", pm.familia}, {"foto", cover(vid, pm.id, pm.nome)},
                         {"bicos", bicos}, {"disponivel", disponivel},
                         {"mensagem", disponivel ? std::string() : mensagem_indisponivel(*m)}});
    }
    // modelos citados no catálogo que não têm perfil nesta base (ex.: lista oficial maior que a do Orca)
    for (const auto& n : fora)
        if (std::none_of(base.begin(), base.end(), [&](const ModeloBase& pm) { return pm.nome == n; }))
            lista.push_back({{"id", n}, {"nome", n}, {"foto", std::string()}, {"disponivel", false}, {"mensagem", mensagem_indisponivel(*m)}});
    std::sort(lista.begin(), lista.end(), [](const json& a, const json& b) {
        if (a["disponivel"] != b["disponivel"])
            return a["disponivel"].get<bool>();
        return a["nome"].get<std::string>() < b["nome"].get<std::string>();
    });
    return {{"fabricante", modulo_id}, {"nome", m->value("nome", vid)}, {"modelos", lista}};
}

json complemento(const std::string& modulo_id)
{
    FilunaAtualizacao& atual = FilunaAtualizacao::instancia();
    const json cat = atual.catalogo();
    json guarda;
    const json* m = modulo_do_catalogo(cat, modulo_id, guarda);
    if (m == nullptr)
        return {{"erro", "Fabricante fora do catálogo desta conta."}};
    std::uint64_t bytes = 0;
    json itens = json::array();
    for (const auto& c : m->value("componentes", json::array())) {
        bytes += c.value("bytes", std::uint64_t(0));
        itens.push_back(c.value("tipo", std::string()));
    }
    return {{"fabricante", modulo_id}, {"versao", m->value("versao", std::string())}, {"bytes", bytes}, {"itens", itens},
            {"instalado", atual.modulo_atualizado(modulo_id)}, {"instalada_versao", atual.versao_instalada(modulo_id)},
            {"libera", json::array({"rede", "impressão", "controle", "câmera", "cores"})}};
}

// Perfil de máquina do modelo; se o fabricante/modelo ainda não estiver instalado neste computador, instala como o
// assistente do Orca faz (PresetBundle::apply_vendor_config) e procura de novo.
const Preset* preset_instalando(const std::string& vid, const std::string& modelo)
{
    AppConfig* cfg = wxGetApp().app_config;
    PresetBundle* bundle = wxGetApp().preset_bundle;
    const Preset* p = preset_do_modelo(vid, modelo);
    if (p == nullptr && cfg != nullptr && bundle != nullptr) {
        // Fabricante ainda não instalado neste computador (bundle->printers só tem os instalados):
        // instala o modelo como o assistente do Orca faz (PresetBundle::apply_vendor_config) e procura de novo.
        std::set<std::string> bicos;
        for (const auto& pm : modelos_da_base(vid))
            if (pm.nome == modelo)
                bicos.insert(pm.bicos.begin(), pm.bicos.end());
        if (bicos.empty())
            bicos.insert("0.4");
        const std::map<std::string, std::map<std::string, std::set<std::string>>> novos{{vid, {{modelo, bicos}}}};
        try {
            if (bundle->apply_vendor_config(novos, std::map<std::string, std::string>(), cfg, false)) {
                cfg->save();
                wxGetApp().load_current_presets();
            }
        } catch (const std::exception& e) {
            BOOST_LOG_TRIVIAL(error) << "Filuna: instalar perfis de " << vid << ": " << e.what();
        }
        p = preset_do_modelo(vid, modelo);
    }
    return p;
}

json preparar(const std::string& modulo_id, const std::string& modelo)
{
    const std::string vid = vendor_orca(modulo_id);
    AppConfig* cfg = wxGetApp().app_config;
    PresetBundle* bundle = wxGetApp().preset_bundle;
    const Preset* p = preset_instalando(vid, modelo);
    if (p == nullptr)
        return {{"erro", "Não há perfil de máquina para " + modelo + " nesta versão do Filuna."}};
    const std::string model_id = p->config.has("printer_model") ? p->config.opt_string("printer_model") : std::string();
    const std::string variant  = p->config.has("printer_variant") ? p->config.opt_string("printer_variant") : std::string();
    // Instala o modelo (como no assistente do Orca) e seleciona o perfil em Preparar.
    if (cfg != nullptr && !model_id.empty()) {
        cfg->set_variant(vid, model_id, variant, true);
        bundle->load_installed_printers(*cfg);
    }
    const std::string agente = agente_da_marca(modulo_id, modelo);
    gravar_vinculo(cfg, vid, model_id, agente); // GUI_App::resolve_printer_agent_id respeita este vínculo
    Tab* tab = wxGetApp().get_tab(Preset::TYPE_PRINTER);
    if (tab != nullptr)
        tab->select_preset(p->name);
    // Trocar para impressora que não é Bambu faz o Orca inserir a aba dele ("Printer panel", página de exemplo
    // com imagem) logo depois da aba Dispositivo do Filuna, e a tela passava a mostrar essa página no meio do
    // assistente (beta 14/11: os cliques do dono caíram na imagem). Volta para o Dispositivo do Filuna.
    wxGetApp().CallAfter([] { FilunaPanel::open_tab("filuna.dispositivo", std::string()); });
    // Agente da marca ao vivo (GUI_App::switch_printer_agent lê o vínculo acima) + busca na LAN
    if (!NetworkAgentFactory::is_printer_agent_registered(agente))
        return {{"erro", "Agente de rede da marca não está disponível (" + agente + ")."}, {"perfil", p->name}};
    wxGetApp().switch_printer_agent();
    NetworkAgent* net = wxGetApp().getAgent();
    std::string ativo;
    if (net != nullptr) {
        if (auto ag = net->get_printer_agent())
            ativo = ag->get_agent_info().id;
        net->start_discovery(true, true);
    }
    if (agente_moonraker(agente))
        procurar_moonraker(agente, modelo, model_id);
    return {{"perfil", p->name}, {"agente", agente}, {"agente_ativo", ativo}, {"modelo_id", model_id}};
}

json descobertas()
{
    json lista = json::array();
    DeviceManager* dev = wxGetApp().getDeviceManager();
    if (dev == nullptr)
        return {{"impressoras", lista}};
    for (auto& [id, o] : dev->get_local_machinelist())
        if (o != nullptr)
            lista.push_back({{"dev_id", o->get_dev_id()}, {"nome", o->get_dev_name()}, {"ip", o->get_dev_ip()}, {"modelo", o->printer_type},
                             {"modelo_nome", std::string(o->get_printer_type_display_str().ToUTF8().data())},
                             {"livre", o->bind_state != "occupied"}, {"ligada", o->is_online()},
                             {"precisa_codigo", o->get_access_code().empty() && !o->has_access_right()}});
    json busca;
    {
        std::lock_guard<std::mutex> l(busca_mutex());
        busca = busca_info();
    }
    return {{"impressoras", lista}, {"agente", dev->get_current_printer_agent_id()}, {"busca_klipper", busca}};
}

// O programa só trata como "acessível" a impressora de rede que tem um código gravado (herança do modo LAN da
// Bambu). Marcas que conectam sem código precisam de um valor: a Centauri Carbon 2 usa 123456 de fábrica; no
// Modo LAN da Anycubic e no SDCP da Elegoo a senha não é usada (as credenciais vêm do aperto de mão).
void garantir_codigo(MachineObject* o)
{
    if (o == nullptr || !o->get_access_code().empty())
        return;
    const std::string ag = o->printer_agent_id;
    if (ag == "filuna_elegoo_cc2")
        o->set_access_code("123456", false);
    else if ((ag.rfind("filuna_", 0) == 0 && ag != "filuna_bambu_lan") || agente_moonraker(ag))
        // Regra única para as marcas do Filuna: o DeviceManager só deixa selecionar impressora local com
        // código preenchido. Onde a marca não usa código (credenciais vêm do aperto de mão), vai um valor
        // neutro; onde usa, o agente da marca devolve o erro de acesso com a própria mensagem.
        o->set_access_code("lan", false);
}

// Torna a marca desta impressora a ativa do programa (agente de rede e perfil do modelo em Preparar). Sem isso,
// conectar uma Bambu depois de procurar uma Snapmaker falhava: a impressora não estava na lista do agente atual.
void ativar_marca_de(MachineObject* o)
{
    // perfil de máquina do modelo em Preparar (se o fabricante for conhecido pelo agente)
    const std::string agente = o->printer_agent_id;
    // o "moonraker" é da Elegoo quando o modelo é uma Neptune 4/OrangeStorm (código ou nome do modelo)
    const std::string modulo = ::Slic3r::Filuna::Tela::modulo_do_agente(
        agente, o->printer_type + " " + std::string(o->get_printer_type_display_str().ToUTF8().data()));
    for (const auto& [mid, ag] : AGENTE)
        if (mid == modulo) {
            const std::string vid = vendor_orca(mid);
            // a impressora diz "Centauri Carbon 2"; o perfil chama "Elegoo Centauri Carbon 2"
            const Preset* p = preset_do_modelo(vid, o->printer_type);
            if (p == nullptr)
                p = preset_do_modelo(vid, vid + " " + o->printer_type);
            if (p == nullptr) {
                // Bambu: printer_type é o código (N7 = P2S); o nome do modelo vem da tabela da marca. Se o modelo
                // ainda não estiver instalado (o cliente só tinha a A1), instala o perfil dele agora.
                const wxString nome = o->get_printer_type_display_str();
                p = preset_instalando(vid, std::string(nome.ToUTF8().data()));
            }
            // O programa mantém UMA impressora ativa: abrir o cartão dela traz de volta o agente de rede e o
            // perfil da marca dela (antes ficava no da última marca usada e ela aparecia desconectada).
            gravar_vinculo(wxGetApp().app_config, vid,
                           p != nullptr && p->config.has("printer_model") ? p->config.opt_string("printer_model") : std::string(), agente);
            if (p != nullptr)
                if (Tab* tab = wxGetApp().get_tab(Preset::TYPE_PRINTER))
                    tab->select_preset(p->name);
            wxGetApp().switch_printer_agent();
            break;
        }
}

// Mensagem de falha de conexão por marca. O texto da Bambu (Modo LAN, Modo desenvolvedor e Código de acesso) aparecia
// para todas as marcas e fazia o cliente de uma Flashforge procurar na impressora um modo que ela não tem.
static std::string falha_conexao(const MachineObject* o)
{
    const std::string ag = o != nullptr ? o->printer_agent_id : std::string();
    if (ag == "filuna_bambu_lan")
        return "Não foi possível conectar. Confira o código de acesso. Na impressora: Configurações › Rede (WLAN), ligue o Modo LAN e o "
               "Modo desenvolvedor e copie o Código de acesso.";
    const std::string suporte = " Se continuar, o suporte Filuna pode testar a conexão por você (Suporte remoto, na tela Início).";
    if (ag == "filuna_flashforge_lan")
        return "Não foi possível conectar à Flashforge. Confira se ela está ligada e na mesma rede do computador, e o código de "
               "verificação: na impressora, Configurações › Rede, com o modo somente LAN ligado." + suporte;
    return "Não foi possível conectar à impressora. Confira se ela está ligada, na mesma rede do computador e com o modo LAN da "
           "marca ativo." + suporte;
}

void salvar_conexao(MachineObject* o);

json conectar(const std::string& dev_id, const std::string& codigo)
{
    DeviceManager* dev = wxGetApp().getDeviceManager();
    if (dev == nullptr)
        return {{"erro", "Gerenciador de dispositivos indisponível."}};
    MachineObject* o = dev->get_local_machine(dev_id);
    if (o == nullptr)
        o = dev->get_my_machine(dev_id);
    if (o == nullptr)
        return {{"erro", "Impressora não está mais na rede."}};
    if (o->printer_agent_id != dev->get_current_printer_agent_id())
        ativar_marca_de(o);
    if (!codigo.empty())
        o->set_access_code(codigo, false);
    else
        garantir_codigo(o);
    FilunaAoVivo::ativa(dev_id); // libera a conexão em segundo plano antes de o programa conectar
    if (!dev->set_selected_machine(dev_id))
        return {{"erro", falha_conexao(o)}, {"precisa_codigo", true}};
    dev->set_local_selected_machine(dev_id);
    if (NetworkAgent* net = wxGetApp().getAgent())
        net->set_user_selected_machine(dev_id);
    selecao_lembrada().escolhida(dev_id); // 2.5.121: se ela cair, continua a do cartão aberto
    salvar_conexao(o); // endereço e código novos vão para a conta (sem cadastro ainda, o registrar() salva)
    return {{"ok", true}, {"impressora", card(o)}};
}

// IP de impressora na rede de casa: quatro números de 0 a 255 sem zero à esquerda (a versão do firmware, como
// "01.09.00.00", parece um IP e passava) e numa faixa de rede local (192.168, 10, 172.16-31, 169.254).
bool ip_da_rede_local(const std::string& ip)
{
    std::vector<int> n;
    std::string parte;
    for (size_t i = 0; i <= ip.size(); ++i) {
        if (i == ip.size() || ip[i] == '.') {
            if (parte.empty() || parte.size() > 3 || (parte.size() > 1 && parte[0] == '0'))
                return false;
            const int v = std::stoi(parte);
            if (v > 255)
                return false;
            n.push_back(v);
            parte.clear();
        } else if (ip[i] >= '0' && ip[i] <= '9')
            parte += ip[i];
        else
            return false;
    }
    if (n.size() != 4)
        return false;
    return n[0] == 10 || (n[0] == 192 && n[1] == 168) || (n[0] == 172 && n[1] >= 16 && n[1] <= 31) || (n[0] == 169 && n[1] == 254);
}

std::string cadastro_de(const std::string& dev_id);

// Anycubic no Modo LAN: o número de série (cn) vem em GET http://<ip>:18910/info. Vazio se ela não respondeu.
std::string serie_anycubic(const std::string& ip)
{
    std::string serie;
    Http::get("http://" + ip + ":18910/info")
        .timeout_connect(4)
        .timeout_max(8)
        .on_complete([&serie](std::string corpo, unsigned) {
            const json j = json::parse(corpo, nullptr, false);
            if (j.is_object() && j.contains("cn") && j["cn"].is_string())
                serie = j["cn"].get<std::string>();
        })
        .perform_sync();
    return serie.size() >= 6 && serie.size() <= 64 ? serie : std::string();
}

json conectar_ip(const std::string& modulo_id, const std::string& modelo, const std::string& ip_digitado, const std::string& codigo,
                 const std::string& nome, const std::string& serie_informada)
{
    // "10.0.0.43." (Luara, 19/11), "192168100114" sem pontos (beta 164), vírgulas, espaços: arruma antes de conferir
    std::string ip = Filuna::ip_arrumado(ip_digitado, Filuna::redes_locais());
    DeviceManager* dev = wxGetApp().getDeviceManager();
    if (dev == nullptr)
        return {{"erro", "Gerenciador de dispositivos indisponível."}};
    if (ip.empty())
        return {{"erro", "Informe o endereço IP da impressora."}};
    if (!ip_da_rede_local(ip))
        return {{"erro", "\"" + ip + "\" não é um endereço da sua rede (exemplo: 192.168.0.50). Ele aparece na tela da impressora, "
                          "em Configurações › Rede (WLAN) › IP — não confunda com a versão do firmware."}};
    const std::string vid = vendor_orca(modulo_id);
    const Preset* p = preset_do_modelo(vid, modelo);
    BBLocalMachine m;
    m.dev_name         = nome.empty() ? modelo + " (" + ip + ")" : nome;
    m.dev_ip           = ip;
    m.dev_id           = "ip-" + ip;
    if (modulo_id == "bambu") {
        // A Bambu precisa do número de série (é o tópico do MQTT); ele está no certificado da porta 8883.
        const std::string serie = Filuna::cn_do_certificado(ip, 8883);
        if (serie.size() < 10)
            return {{"erro", "Não achei uma Bambu Lab no IP " + ip + ". Confira o IP e se o Modo LAN (Somente LAN) está ligado na impressora."}};
        m.dev_id = serie;
    } else if (modulo_id == "anycubic") {
        // Pelo número de série, e não pelo IP: se o roteador trocar o IP, a mesma Kobra continua com o mesmo cadastro
        // (antes ficava "ip-10.0.0.151" e a Kobra X da Luara não respondia mais nesse endereço). Cadastro antigo pelo IP
        // do mesmo modelo, único: passa a ser o desta série.
        const std::string serie = serie_anycubic(ip);
        if (!serie.empty()) {
            m.dev_id = serie;
            AppConfig* cfg = wxGetApp().app_config;
            if (cfg != nullptr && cadastro_de(serie).empty()) {
                std::vector<std::string> mesmos;
                for (const auto& imp : filuna_db().impressoras())
                    if (boost::iequals(imp.fabricante, "anycubic") && boost::iequals(imp.modelo, modelo))
                        mesmos.push_back(imp.id);
                if (mesmos.size() == 1)
                    cfg->set(chave_vinculo(serie), mesmos.front());
            }
        }
    } else if (modulo_id == "flashforge") {
        // A API local da Flashforge só responde com o número de série + código de verificação. Antes o cadastro pelo
        // IP usava "ip-<ip>" no lugar da série e a impressora recusava sempre. A série vem da pergunta direta ao IP.
        std::string nome_ff, serie = serie_informada;
        if (serie.empty() && !FilunaFlashforgeAgent::perguntar(ip, nome_ff, serie))
            return {{"erro", "A Flashforge no IP " + ip + " não respondeu. Confira se ela está ligada e na mesma rede do computador "
                              "(Configurações › Rede, modo somente LAN), ou informe o número de série (Configurações › Sobre)."},
                    {"precisa_serie", true}};
        if (codigo.empty())
            return {{"erro", "Informe o código de verificação da Flashforge (Configurações › Rede, com o modo somente LAN ligado)."},
                    {"precisa_codigo", true}, {"serie", serie}};
        m.dev_id = serie;
        if (nome.empty() && !nome_ff.empty())
            m.dev_name = nome_ff + " (" + ip + ")";
    }
    m.printer_type     = (p != nullptr && p->config.has("printer_model")) ? [&] { const std::string n = p->config.opt_string("printer_model"); if (modulo_id == "bambu" && p->vendor != nullptr) for (const auto& vm : p->vendor->models) if (vm.name == n && !vm.model_id.empty()) return vm.model_id; return n; }() : modelo; // Bambu: o código do modelo (N7 = P2S), como a busca grava; o nome fazia a tela de envio dizer "incompatível"
    m.printer_agent_id = agente_da_marca(modulo_id, modelo);
    m.access_code      = codigo;
    MachineObject* o = dev->insert_local_device(m, "lan", "free", "", codigo);
    if (o == nullptr)
        return {{"erro", "Não foi possível registrar o endereço."}};
    return conectar(o->get_dev_id(), codigo);
}

// ---- Assistência remota: rede do cliente e fatiador ----

namespace {

// Portas das marcas no IP da impressora (e a página web, que quase todas têm).
const std::vector<std::pair<unsigned short, std::string>> PORTAS_MARCAS = {
    {8883, "Bambu Lab (MQTT)"},  {990, "Bambu Lab (arquivos)"},  {8898, "Flashforge (API local)"}, {8899, "Flashforge (G-code)"},
    {7125, "Klipper/Moonraker (Creality, Qidi, Snapmaker)"},      {1883, "Elegoo Centauri Carbon 2 (MQTT)"},
    {18910, "Anycubic (Modo LAN)"}, {9999, "Creality (Creality Print)"}, {4408, "Creality (Fluidd)"}, {80, "página web da impressora"}};

// Portas abertas num IP, todas testadas ao mesmo tempo.
std::set<unsigned short> portas_do_ip(const std::string& ip, std::chrono::milliseconds espera)
{
    std::vector<std::thread> ts;
    std::mutex               mx;
    std::set<unsigned short> abertas;
    for (const auto& pm : PORTAS_MARCAS) {
        const unsigned short porta = pm.first;
        ts.emplace_back([&ip, &mx, &abertas, porta, espera] {
            if (!Filuna::portas_abertas({ip}, porta, espera).empty()) {
                std::lock_guard<std::mutex> l(mx);
                abertas.insert(porta);
            }
        });
    }
    for (auto& t : ts)
        t.join();
    return abertas;
}

// Endereço deste computador por onde o tráfego sai até o IP ("connect" em UDP não manda nada).
std::string saida_para(const std::string& ip)
{
    namespace net = boost::asio;
    boost::system::error_code ec;
    net::io_context           io;
    net::ip::udp::socket      s(io);
    s.open(net::ip::udp::v4(), ec);
    if (!ec)
        s.connect({net::ip::make_address_v4(ip, ec), 9}, ec);
    if (ec)
        return std::string();
    const auto ep = s.local_endpoint(ec);
    return ec ? std::string() : ep.address().to_string();
}

std::string lista_de(const std::set<unsigned short>& portas)
{
    std::string s;
    for (unsigned short p : portas)
        s += (s.empty() ? "" : ", ") + std::to_string(p);
    return s;
}

} // namespace

json rede_diagnostico(const std::string& ip, const std::string& modulo_id)
{
    const std::vector<std::string> redes = Filuna::redes_locais();
    json r = {{"redes_do_computador", redes}};
    if (ip.empty())
        return r;
    if (!ip_da_rede_local(ip))
        return {{"erro", "\"" + ip + "\" não é um endereço de rede local (exemplo: 192.168.0.50)."}, {"redes_do_computador", redes}};
    const std::string prefixo = ip.substr(0, ip.rfind('.') + 1);
    const bool        mesma   = std::find(redes.begin(), redes.end(), prefixo) != redes.end();
    r["ip"]                   = ip;
    r["saida_do_computador"]  = saida_para(ip);
    r["mesma_rede"]           = mesma;
    const std::set<unsigned short> abertas = portas_do_ip(ip, std::chrono::milliseconds(1500));
    json portas = json::array();
    for (const auto& [porta, uso] : PORTAS_MARCAS)
        portas.push_back({{"porta", porta}, {"uso", uso}, {"aberta", abertas.count(porta) > 0}});
    r["portas"] = portas;
    std::string nome, serie;
    const bool  ff = (modulo_id.empty() || modulo_id == "flashforge") && FilunaFlashforgeAgent::perguntar(ip, nome, serie, 2000);
    if (ff)
        r["flashforge"] = {{"nome", nome}, {"serie", serie}};
    if (abertas.count(8883))
        r["bambu_serie"] = Filuna::cn_do_certificado(ip, 8883);
    if (!mesma)
        r["resumo"] = "O computador não está na rede " + prefixo + "x (ele está em " + boost::algorithm::join(redes, ", ") +
                      "). Computador e impressora precisam estar no mesmo roteador, fora do Wi-Fi de visitante.";
    else if (abertas.empty() && !ff)
        r["resumo"] = "Nada respondeu em " + ip + ": a impressora está desligada, em repouso, com outro IP, ou com o modo LAN "
                      "desligado.";
    else if (ff)
        r["resumo"] = "A Flashforge respondeu (" + nome + ", série " + serie + "): dá para cadastrar pelo IP com o código de "
                      "verificação dela.";
    else
        r["resumo"] = "A impressora responde em " + ip + " (portas " + lista_de(abertas) + ").";
    return r;
}

// ---- Verificação das impressoras ao abrir (17/12/2026, desenho aprovado pelo dono) ----
// Cada impressora salva (conta ou este computador) é testada no endereço gravado. A que não responde é procurada na
// rede pela identidade dela (número de série no certificado da Bambu, /info da Anycubic, pergunta da Flashforge;
// Klipper sem série: a única impressora da mesma família ainda não cadastrada). Código recusado vira pedido do código.
namespace {

unsigned short porta_do_agente(const std::string& ag)
{
    if (ag == "filuna_bambu_lan" || ag == "bbl")
        return 8883;
    if (agente_moonraker(ag))
        return 7125;
    if (ag == "filuna_anycubic_lan")
        return 18910;
    if (ag == "filuna_flashforge_lan")
        return 8898;
    if (ag == "filuna_elegoo_cc2")
        return 1883;
    if (ag == "filuna_elegoo_sdcp")
        return 3030;
    return 80;
}

std::string so_ip(const std::string& host) { return host.substr(0, host.find(':')); }

// Identidade da impressora no endereço (vazio = não deu para saber): série para Bambu, Anycubic e Flashforge.
std::string identidade(const std::string& ag, const std::string& ip)
{
    if (ag == "filuna_bambu_lan" || ag == "bbl")
        return Filuna::cn_do_certificado(ip, 8883);
    if (ag == "filuna_anycubic_lan")
        return serie_anycubic(ip);
    if (ag == "filuna_flashforge_lan") {
        std::string nome, serie;
        return FilunaFlashforgeAgent::perguntar(ip, nome, serie) ? serie : std::string();
    }
    return {};
}

std::mutex& verif_mutex()
{
    static std::mutex m;
    return m;
}
json& verif_ultima()
{
    static json j = json::object();
    return j;
}

} // namespace

// Impressoras que pedem código de acesso na conexão local. A regra da verificação é a mesma para todas as marcas
// (endereço, identidade e acesso); só as desta lista têm o passo do código.
bool pede_codigo(const std::string& agente) { return agente == "filuna_bambu_lan" || agente == "bbl"; }

// O código guardado entra na impressora? Faz um login curto, sem assinar nada, e fecha. Só falha de verdade quando a
// impressora recusa o código (CONNACK 4/5); falta de rede ou demora não culpam o código.
bool codigo_aceito(const std::string& ip, const std::string& dev_id, const std::string& codigo)
{
    Filuna::MqttClient          teste;
    Filuna::MqttClient::Options o;
    o.host            = ip;
    o.port            = 8883;
    o.tls             = true;
    o.client_id       = "filuna-verificacao-" + dev_id;
    o.username        = "bblp";
    o.password        = codigo;
    o.connect_timeout = std::chrono::seconds(6);
    std::string erro;
    const bool  ok = teste.connect(o, {}, nullptr, nullptr, erro);
    teste.close();
    return ok || !Filuna::MqttClient::codigo_recusado(ip);
}

json acesso_agora()
{
    json r = json::object();
    if (DeviceManager* dev = wxGetApp().getDeviceManager(); dev != nullptr)
        for (const auto& [id, o] : dev->get_local_machinelist())
            if (o != nullptr)
                r[id] = {{"conectada", o->is_connected()}, {"codigo", o->get_access_code()}};
    return r;
}

json verificar_conexoes() { return verificar_conexoes(json::object()); }

json verificar_conexoes(const json& agora)
{
    struct Alvo
    {
        std::string dev_id, nome, host, agente, cadastro, codigo;
    };
    std::vector<Alvo> alvos;
    std::set<std::string> vistos;
    // código guardado neste computador (o da conta pode estar vazio)
    std::map<std::string, std::string> codigo_local;
    AppConfig* cfg = wxGetApp().app_config;
    std::map<std::string, BBLocalMachine> locais;
    if (cfg != nullptr)
        locais = cfg->get_local_machines();
    for (const auto& [id, m] : locais)
        if (!m.access_code.empty() && m.access_code != "lan")
            codigo_local[m.dev_id] = m.access_code;
    for (auto it = agora.begin(); it != agora.end(); ++it)
        if (const std::string c = it->value("codigo", std::string()); !c.empty() && c != "lan")
            codigo_local[it.key()] = c;
    try {
        for (const auto& c : filuna_db().conexoes())
            if (!c.dev_id.empty() && !c.ip.empty() && vistos.insert(c.dev_id).second)
                alvos.push_back({c.dev_id, c.nome_rede.empty() ? c.printer_type : c.nome_rede, c.ip, c.agente, c.impressora_id,
                                 c.codigo.empty() ? codigo_local[c.dev_id] : c.codigo});
    } catch (...) {
    }
    // impressora que este computador já usou (guardada no programa), mesmo sem cadastro na conta: o código dela também
    // se perde quando a impressora reinicia ou muda de IP
    for (const auto& [id, m] : locais)
        if (!m.dev_ip.empty() && !m.printer_agent_id.empty() && vistos.insert(m.dev_id).second)
            alvos.push_back({m.dev_id, m.dev_name, m.dev_ip, m.printer_agent_id, cadastro_de(m.dev_id), codigo_local[m.dev_id]});
    std::set<std::string> ips_cadastrados;
    for (const auto& a : alvos)
        ips_cadastrados.insert(so_ip(a.host));

    json lista = json::array();
    bool  procurar = false;
    for (const auto& a : alvos) {
        const std::string ip = so_ip(a.host);
        const bool responde = !Filuna::portas_abertas({ip}, porta_do_agente(a.agente), std::chrono::milliseconds(1500)).empty();
        std::string estado = responde ? "ok" : "procurar";
        // 1. endereço que responde, mas é outra impressora (o roteador deu o IP dela para outra)
        if (responde) {
            const std::string id = identidade(a.agente, ip);
            if (!id.empty() && a.dev_id.rfind("ip-", 0) != 0 && id != a.dev_id)
                estado = "procurar";
        }
        // 2. acesso, nas marcas que pedem código: sem código guardado ("lan" é só a marca de impressora sem código) =
        // código perdido; código que a impressora recusou agora (na conexão do programa ou no login curto) = pede o
        // novo. Conexão viva já prova o código.
        bool sem_codigo = false;
        const bool conectada = agora.contains(a.dev_id) && agora[a.dev_id].value("conectada", false);
        if (estado == "ok" && pede_codigo(a.agente) && !conectada) {
            if (a.codigo.empty() || a.codigo == "lan") {
                estado     = "codigo";
                sem_codigo = true;
            } else if (Filuna::MqttClient::codigo_recusado(ip) || !codigo_aceito(ip, a.dev_id, a.codigo))
                estado = "codigo";
        }
        procurar = procurar || estado == "procurar";
        lista.push_back({{"dev_id", a.dev_id}, {"nome", a.nome}, {"ip", a.host}, {"agente", a.agente}, {"cadastro", a.cadastro},
                         {"estado", estado}, {"sem_codigo", sem_codigo}});
    }
    if (procurar) {
        const json rede = rede_procurar();
        for (auto& it : lista) {
            if (it["estado"] != "procurar")
                continue;
            const std::string ag = it["agente"], dev = it["dev_id"], antigo = so_ip(it["ip"].get<std::string>());
            const unsigned short porta = porta_do_agente(ag);
            std::vector<std::string> candidatos;
            for (const auto& ap : rede.value("aparelhos", json::array())) {
                const std::string ip = ap.value("ip", std::string());
                bool tem = false;
                for (const auto& p : ap.value("portas", json::array()))
                    tem = tem || (p.is_number() && p.get<int>() == porta);
                if (ap.contains("flashforge") && ag == "filuna_flashforge_lan")
                    tem = true;
                if (tem && ip != antigo)
                    candidatos.push_back(ip);
            }
            std::string novo;
            bool        provavel = false;
            if (dev.rfind("ip-", 0) != 0) {
                for (const auto& ip : candidatos)
                    if (identidade(ag, ip) == dev) {
                        novo = ip;
                        break;
                    }
            } else {
                // sem número de série (Klipper e outras pelo IP): só a única da mesma família que ainda não é de ninguém
                std::vector<std::string> livres;
                for (const auto& ip : candidatos)
                    if (!ips_cadastrados.count(ip)) {
                        std::string nome;
                        if (!agente_moonraker(ag) || moonraker_responde(ip + ":7125", nome) || moonraker_responde(ip, nome))
                            livres.push_back(ip);
                    }
                if (livres.size() == 1) {
                    novo     = livres.front();
                    provavel = true;
                }
            }
            if (!novo.empty()) {
                const std::string host_antigo = it["ip"];
                const auto        dois_pontos = host_antigo.find(':');
                it["estado"]   = "mudou";
                it["novo_ip"]  = novo + (dois_pontos == std::string::npos ? std::string() : host_antigo.substr(dois_pontos));
                it["provavel"] = provavel;
            } else
                it["estado"] = "sumiu";
        }
    }
    json r = {{"impressoras", lista}, {"em", static_cast<long long>(Utils::get_current_time_utc())}};
    std::lock_guard<std::mutex> l(verif_mutex());
    verif_ultima() = r;
    return r;
}

json verificacao_ultima()
{
    std::lock_guard<std::mutex> l(verif_mutex());
    return verif_ultima();
}

json atualizar_endereco(const std::string& dev_id, const std::string& novo_host)
{
    DeviceManager* dev = wxGetApp().getDeviceManager();
    if (dev == nullptr)
        return {{"erro", "Gerenciador de dispositivos indisponível."}};
    if (!ip_da_rede_local(so_ip(novo_host)))
        return {{"erro", "Endereço inválido."}};
    MachineObject* o = dev->get_local_machine(dev_id);
    if (o == nullptr)
        return {{"erro", "Impressora não encontrada neste computador."}};
    o->set_dev_ip(novo_host);
    dev->update_local_machine(*o);
    BOOST_LOG_TRIVIAL(info) << "Filuna Dispositivos: " << dev_id << " mudou de endereço para " << novo_host;
    salvar_conexao(o);
    // a impressora aberta no programa reconecta no endereço novo
    if (MachineObject* sel = dev->get_selected_machine(); sel != nullptr && sel->get_dev_id() == dev_id)
        return conectar(dev_id, std::string());
    return {{"ok", true}, {"impressora", card(o)}};
}

json rede_procurar()
{
    const std::vector<std::string> redes = Filuna::redes_locais(), ips = Filuna::enderecos_locais();
    std::map<std::string, std::set<unsigned short>> portas;
    // uma porta por vez (todos os endereços ao mesmo tempo): poucos milhares de conexões abertas no máximo
    for (const auto& pm : PORTAS_MARCAS)
        for (const auto& ip : Filuna::portas_abertas(ips, pm.first, std::chrono::milliseconds(1200)))
            portas[ip].insert(pm.first);
    const auto ff = FilunaFlashforgeAgent::perguntar_rede(2500);
    std::set<std::string> todos;
    for (const auto& [ip, _] : portas)
        todos.insert(ip);
    for (const auto& [ip, _] : ff)
        todos.insert(ip);
    json lista = json::array();
    for (const auto& ip : todos) {
        json marcas = json::array(), abertas = json::array();
        if (portas.count(ip))
            for (unsigned short p : portas[ip]) {
                abertas.push_back(p);
                for (const auto& [porta, uso] : PORTAS_MARCAS)
                    if (porta == p && p != 80)
                        marcas.push_back(uso);
            }
        json a = {{"ip", ip}, {"portas", abertas}, {"marcas", marcas}};
        if (ff.count(ip))
            a["flashforge"] = {{"nome", ff.at(ip).first}, {"serie", ff.at(ip).second}};
        lista.push_back(a);
    }
    return {{"redes_do_computador", redes}, {"aparelhos", lista}};
}

json fatiador_estado()
{
    PresetBundle* b = wxGetApp().preset_bundle;
    if (b == nullptr)
        return {{"erro", "Predefinições indisponíveis."}};
    Preset&           pr     = b->printers.get_edited_preset();
    const std::string modelo = pr.config.has("printer_model") ? pr.config.opt_string("printer_model") : std::string();
    const std::string codigo = pr.get_printer_type(b);
    json filamentos = json::array();
    for (const auto& f : b->filament_presets)
        filamentos.push_back(f);
    json r = {{"impressora", pr.name}, {"processo", b->prints.get_edited_preset().name}, {"filamentos", filamentos},
              {"modelo_do_perfil", modelo}, {"codigo_do_modelo", codigo}};
    DeviceManager* dev = wxGetApp().getDeviceManager();
    if (MachineObject* o = dev != nullptr ? dev->get_selected_machine() : nullptr) {
        r["impressora_conectada"] = {{"dev_id", o->get_dev_id()}, {"nome", o->get_dev_name()}, {"modelo", o->printer_type},
                                     {"agente", o->printer_agent_id}};
        r["combina"] = o->printer_type == codigo || o->printer_type == modelo;
    }
    return r;
}

json fatiador_ajustar(const std::string& dev_id)
{
    DeviceManager* dev = wxGetApp().getDeviceManager();
    if (dev == nullptr)
        return {{"erro", "Gerenciador de dispositivos indisponível."}};
    MachineObject* o = dev_id.empty() ? dev->get_selected_machine() : dev->get_local_machine(dev_id);
    if (o == nullptr && !dev_id.empty())
        o = dev->get_my_machine(dev_id);
    if (o == nullptr)
        return {{"erro", "Impressora não encontrada no programa."}};
    ativar_marca_de(o);
    return fatiador_estado();
}

json ponte_instrucoes(const std::string& modulo_id)
{
    try {
        boost::filesystem::ifstream in(boost::filesystem::path(resources_dir()) / "filuna" / "ponte-lan.json", std::ios::binary);
        if (in) {
            json todos = json::parse(in);
            if (todos.contains(modulo_id))
                return todos[modulo_id];
            if (todos.contains("padrao"))
                return todos["padrao"];
        }
    } catch (const std::exception& e) {
        BOOST_LOG_TRIVIAL(warning) << "Filuna: ponte-lan.json: " << e.what();
    }
    return {{"titulo", "Ligar o modo LAN na impressora"},
            {"passos", json::array({"Na tela da impressora, abra Configurações › Rede.", "Ative o modo LAN (rede local).",
                                    "Anote o endereço IP e o código de acesso, se houver.", "Volte aqui e toque em Procurar de novo."})}};
}

// Cadastro da impressora com este dev_id: o do vínculo, se ainda existe, ou o de mesmo número de série (refaz o
// vínculo). Uma impressora tem um cadastro só, mesmo que o cliente troque o código LAN, o IP ou o nome.
std::string cadastro_de(const std::string& dev_id)
{
    if (dev_id.empty())
        return {};
    Filuna::FilunaDb& db  = filuna_db();
    AppConfig*        cfg = wxGetApp().app_config;
    const std::string v   = cfg != nullptr ? cfg->get(chave_vinculo(dev_id)) : std::string();
    if (db.impressora_ativa(v))
        return v;
    const std::string id = db.impressora_por_serie(dev_id);
    if (cfg != nullptr && !id.empty())
        cfg->set(chave_vinculo(dev_id), id);
    return id;
}

// Conexão da impressora na conta (17/12/2026): endereço, código e agente vão para a conta com o cadastro, e o Filuna
// reinstalado (ou outro computador da mesma conta) traz a impressora de volta sem o cliente configurar de novo.
void salvar_conexao(MachineObject* o)
{
    if (o == nullptr)
        return;
    const std::string cad = cadastro_de(o->get_dev_id());
    if (cad.empty())
        return;
    Filuna::FilunaDb::ConexaoImpressora c;
    c.impressora_id = cad;
    c.dev_id        = o->get_dev_id();
    c.nome_rede     = o->get_dev_name();
    c.ip            = o->get_dev_ip();
    c.agente        = o->printer_agent_id;
    c.printer_type  = o->printer_type;
    const std::string cod = o->get_access_code();
    if (!cod.empty() && cod != "lan")
        c.codigo = cod;
    try {
        filuna_db().gravar_conexao(c);
        filuna_sync_avisar();
    } catch (const std::exception& e) {
        BOOST_LOG_TRIVIAL(warning) << "Filuna Dispositivos: conexão não foi salva na conta: " << e.what();
    }
}

json salvar_autoconfig(const std::string& dev_id, const json& extra)
{
    const std::string cad = cadastro_de(dev_id);
    if (cad.empty())
        return {{"erro", "Impressora sem cadastro no Filuna."}};
    try {
        Filuna::FilunaDb::ConexaoImpressora c;
        for (const auto& x : filuna_db().conexoes())
            if (x.dev_id == dev_id)
                c = x;
        json atual = json::parse(c.conexao_json.empty() ? std::string("{}") : c.conexao_json, nullptr, false);
        if (!atual.is_object())
            atual = json::object();
        for (auto it = extra.begin(); it != extra.end(); ++it)
            atual[it.key()] = it.value();
        DeviceManager* dev = wxGetApp().getDeviceManager();
        MachineObject* o   = dev != nullptr ? dev->get_local_machine(dev_id) : nullptr;
        if (o == nullptr && dev != nullptr)
            o = dev->get_my_machine(dev_id);
        c.impressora_id = cad;
        c.dev_id        = dev_id;
        if (o != nullptr) {
            c.nome_rede    = o->get_dev_name();
            c.ip           = o->get_dev_ip();
            c.agente       = o->printer_agent_id;
            c.printer_type = o->printer_type;
            const std::string cod = o->get_access_code();
            if (!cod.empty() && cod != "lan")
                c.codigo = cod;
        }
        // 2.5.120 (seção 13.7, decisão do dono): a conta continua com IP, código e conexão; só o token do vídeo da Kobra X
        // (/live/<código>) não é guardado. Neste computador a câmera segue com o endereço completo (abaixo).
        c.conexao_json = ::Slic3r::Filuna::para_a_conta(atual).dump();
        filuna_db().gravar_conexao(c);
        filuna_sync_avisar();
        if (atual.contains("camera_url") && atual["camera_url"].is_string() && Filuna::camera_url(dev_id).empty())
            Filuna::set_camera_url(dev_id, atual["camera_url"].get<std::string>());
        return {{"ok", true}};
    } catch (const std::exception& e) {
        return {{"erro", e.what()}};
    }
}

int restaurar_conexoes()
{
    DeviceManager* dev = wxGetApp().getDeviceManager();
    if (dev == nullptr)
        return 0;
    std::vector<Filuna::FilunaDb::ConexaoImpressora> lista;
    try {
        lista = filuna_db().conexoes();
    } catch (const std::exception& e) {
        BOOST_LOG_TRIVIAL(warning) << "Filuna Dispositivos: conexões da conta não foram lidas: " << e.what();
        return 0;
    }
    int n = 0;
    for (const auto& c : lista) {
        if (c.dev_id.empty() || c.ip.empty() || dev->get_local_machine(c.dev_id) != nullptr || dev->get_my_machine(c.dev_id) != nullptr)
            continue;
        BBLocalMachine m;
        m.dev_name         = c.nome_rede.empty() ? c.printer_type : c.nome_rede;
        m.dev_ip           = c.ip;
        m.dev_id           = c.dev_id;
        m.printer_type     = c.printer_type;
        m.printer_agent_id = c.agente;
        m.access_code      = c.codigo.empty() ? std::string("lan") : c.codigo;
        // câmera que a autoverificação achou (porta alternativa): volta junto
        const json cfgc = json::parse(c.conexao_json.empty() ? std::string("{}") : c.conexao_json, nullptr, false);
        if (cfgc.is_object() && cfgc.contains("camera_url") && cfgc["camera_url"].is_string() && Filuna::camera_url(c.dev_id).empty())
            Filuna::set_camera_url(c.dev_id, cfgc["camera_url"].get<std::string>());
        if (dev->insert_local_device(m, "lan", "free", "", m.access_code) != nullptr) {
            if (AppConfig* cfg = wxGetApp().app_config; cfg != nullptr)
                cfg->set(chave_vinculo(c.dev_id), c.impressora_id);
            ++n;
            BOOST_LOG_TRIVIAL(info) << "Filuna Dispositivos: impressora " << m.dev_name << " voltou da conta (" << c.ip << ")";
        }
    }
    return n;
}

json registrar(const std::string& nome, const std::string& modulo_id, const std::string& modelo, const std::string& dev_id)
{
    Filuna::FilunaDb& db = filuna_db();
    // Já cadastrada (ex.: o cliente trocou o código LAN e passou de novo pelo assistente): só atualiza.
    std::string id = cadastro_de(dev_id);
    if (!id.empty())
        db.atualizar_impressora(id, nome, modulo_id, modelo, dev_id, modulo_id);
    else
        id = db.criar_impressora(nome, modulo_id, modelo, dev_id, modulo_id);
    // recadastro (ex.: reconectar depois de "esquecer"): as bobinas que estavam nesta impressora voltam a ela
    if (const int n = db.religar_bobinas_de_cadastros_excluidos(); n > 0)
        BOOST_LOG_TRIVIAL(info) << "Filuna Dispositivos: " << n << " bobina(s) religadas ao cadastro " << id;
    if (AppConfig* cfg = wxGetApp().app_config; cfg != nullptr && !dev_id.empty())
        cfg->set(chave_vinculo(dev_id), id);
    filuna_sync_avisar(); // cadastro sobe para a conta (servidor → app Android) em segundos
    if (DeviceManager* dev = wxGetApp().getDeviceManager(); dev != nullptr && !dev_id.empty()) {
        MachineObject* o = dev->get_local_machine(dev_id);
        salvar_conexao(o != nullptr ? o : dev->get_my_machine(dev_id));
    }
    return {{"id", id}, {"nome", nome}};
}

json estado()
{
    json lista = json::array();
    DeviceManager* dev = wxGetApp().getDeviceManager();
    if (dev == nullptr)
        return {{"impressoras", lista}};
    AppConfig* cfg = wxGetApp().app_config;
    std::map<std::string, MachineObject*> todas = dev->get_my_machine_list();
    for (auto& [id, o] : dev->get_local_machinelist())
        todas.emplace(id, o);
    MachineObject* sel = dev->get_selected_machine();
    const std::string sel_id = sel != nullptr ? sel->get_dev_id() : std::string();
    FilunaAoVivo::ativa(sel_id);
    // 2.5.121 (defeito 8): a seleção vazia é a queda, não o cliente saindo da impressora. Enquanto ela está fora, o
    // acompanhamento em segundo plano tenta a cada minuto; quando a vê ligada, o programa liga de novo a do cartão.
    selecao_lembrada().viu_selecionada(sel_id);
    if (selecao_lembrada().caiu(sel_id)) {
        const std::string lembrada = selecao_lembrada().dev();
        if (selecao_lembrada().religar_agora(sel_id, FilunaAoVivo::estado_de(lembrada).value("ligada", false), (long long) std::time(nullptr)))
            wxGetApp().CallAfter([lembrada] { religar_lembrada(lembrada); });
    }
    // Cadastros repetidos de versões antigas (o assistente criava um novo a cada passagem): junta uma vez por sessão.
    static bool juntou = false;
    if (!juntou) {
        juntou = true;
        for (const auto& [velho, fica] : filuna_db().juntar_impressoras_repetidas())
            BOOST_LOG_TRIVIAL(info) << "Filuna Dispositivos: cadastro repetido " << velho << " juntado em " << fica;
        if (const int n = filuna_db().religar_bobinas_de_cadastros_excluidos(); n > 0)
            BOOST_LOG_TRIVIAL(info) << "Filuna Dispositivos: " << n << " bobina(s) religadas ao cadastro ativo da impressora";
    }
    // A mesma impressora entra duas vezes: pelo IP ("ip-192.168.1.42", conectar pelo IP) e pelo número de série
    // (achada na busca). Com o mesmo endereço, fica só a do número de série; o cadastro feito pelo IP passa a usar o
    // número de série verdadeiro e a junção de repetidos leva horas, trabalhos e bobinas para um cadastro só.
    // Caso: conta do dono com 2 impressoras conectadas aparecendo várias vezes (CC2 e Anycubic, 06/12).
    std::map<std::string, std::string> serie_no_ip;
    for (auto& [id, o] : todas)
        if (o != nullptr && !o->get_dev_ip().empty() && o->get_dev_id().rfind("ip-", 0) != 0)
            serie_no_ip.emplace(o->get_dev_ip(), o->get_dev_id());
    bool adotou = false;
    for (auto& [id, o] : todas) {
        if (o == nullptr || o->get_dev_id().rfind("ip-", 0) != 0)
            continue;
        const auto achou = serie_no_ip.find(o->get_dev_id().substr(3));
        if (achou == serie_no_ip.end())
            continue;
        const std::string pelo_ip = cadastro_de(o->get_dev_id());
        if (!pelo_ip.empty() && cadastro_de(achou->second).empty()) {
            filuna_db().atualizar_impressora(pelo_ip, "", "", "", achou->second, "");
            if (cfg != nullptr)
                cfg->set(chave_vinculo(achou->second), pelo_ip);
            adotou = true;
        }
    }
    if (adotou)
        for (const auto& [velho, fica] : filuna_db().juntar_impressoras_repetidas())
            BOOST_LOG_TRIVIAL(info) << "Filuna Dispositivos: cadastro pelo IP " << velho << " juntado em " << fica;
    std::map<std::string, std::string> modelo_do_cadastro;
    for (const auto& imp : filuna_db().impressoras())
        modelo_do_cadastro[imp.id] = imp.modelo;
    for (auto& [id, o] : todas) {
        if (o == nullptr)
            continue;
        if (o->get_dev_id().rfind("ip-", 0) == 0 && serie_no_ip.count(o->get_dev_id().substr(3)))
            continue; // a mesma impressora já aparece pelo número de série
        json c = card(o);
        // não selecionada: o estado vem do acompanhamento em segundo plano (várias impressoras ao vivo)
        if (sel == nullptr || sel->get_dev_id() != o->get_dev_id()) {
            const json av = FilunaAoVivo::estado_de(o->get_dev_id()); // guardado: items() aponta para ele
            for (auto& [k, v] : av.items())
                c[k] = v;
        }
        c["selecionada"] = (sel != nullptr && sel->get_dev_id() == o->get_dev_id());
        // 2.5.121: a do cartão aberto que caiu; a tela pode dizer "volta sozinha" em vez de pedir para abrir o cartão
        if (selecao_lembrada().caiu(sel_id) && selecao_lembrada().dev() == o->get_dev_id())
            c["religando"] = true;
        c["cadastro_id"] = cadastro_de(o->get_dev_id());
        // CC2 achada pela busca vinha como "Desconhecido": usa o modelo do cadastro
        if (const auto m = modelo_do_cadastro.find(c["cadastro_id"].get<std::string>());
            m != modelo_do_cadastro.end() && !m->second.empty() &&
            (c.value("modelo_nome", std::string()).empty() || c.value("modelo_nome", std::string()) == "Desconhecido" ||
             c.value("modelo_nome", std::string()) == "Unknown"))
            c["modelo_nome"] = m->second;
        // Conectada de verdade e ainda sem cadastro (ex.: aberta pelo cartão, sem passar pelo assistente): cadastra
        // uma vez, para aparecer no site e no app como as do assistente.
        if (c["selecionada"].get<bool>() && o->is_connected())
            FilunaAoVivo::lembrar(o); // guarda IP, agente e código para acompanhar em segundo plano depois
        // Também a acompanhada em segundo plano e ligada (a A1 e a A2L do Fernando sumiram do site e da Farm porque só a
        // aberta era recadastrada). Excluir e esquecer param o acompanhamento, então a excluída não volta por aqui.
        const bool ligada_ao_fundo = !c["selecionada"].get<bool>() && c.value("ao_vivo", false) && c.value("ligada", false);
        if (cfg != nullptr && c["cadastro_id"].get<std::string>().empty() &&
            ((c["selecionada"].get<bool>() && o->is_connected()) || ligada_ao_fundo)) {
            const std::string modelo = std::string(o->get_printer_type_display_str().ToUTF8().data());
            const std::string modulo = ::Slic3r::Filuna::Tela::modulo_do_agente(o->printer_agent_id, modelo);
            if (!modulo.empty()) {
                c["cadastro_id"] = registrar(o->get_dev_name(), modulo, modelo, o->get_dev_id()).value("id", std::string());
            }
        }
        lista.push_back(c);
    }
    // cadastradas no banco local que não estão na rede agora: aparecem desligadas
    for (const auto& imp : filuna_db().impressoras()) {
        const bool vista = std::any_of(lista.begin(), lista.end(), [&](const json& c) { return c.value("cadastro_id", std::string()) == imp.id; });
        if (!vista) {
            json c = {{"dev_id", std::string()}, {"cadastro_id", imp.id}, {"nome", imp.nome}, {"modelo_nome", imp.modelo},
                      {"fabricante", imp.fabricante}, {"ligada", false}, {"estado", "desligada"}, {"cores", json::array()},
                      {"camera", false}, {"selecionada", false}};
            // fora da lista da rede do programa (outra marca ativa), mas acompanhada em segundo plano: estado ao vivo
            for (const std::string& d : FilunaAoVivo::acompanhadas())
                if (cfg != nullptr && cfg->get(chave_vinculo(d)) == imp.id) {
                    c["dev_id"]   = d;
                    const json av = FilunaAoVivo::estado_de(d);
                    for (auto& [k, v] : av.items())
                        c[k] = v;
                    // câmera do agente em segundo plano (Anycubic, Elegoo, Klipper): o cartão da lista mostra o quadro
                    if (c.value("ligada", false)) {
                        camera_do_agente(c, d);
                        if (c.contains("camera_url"))
                            c["camera"] = true;
                        // Detetive (2.5.118): sem câmera no cartão, o motivo em palavras simples
                        if (!c.value("camera", false))
                            if (const std::string aviso = FilunaDetetive::camera_aviso(d); !aviso.empty())
                                c["camera_aviso"] = aviso;
                    }
                    break;
                }
            lista.push_back(c);
        }
    }
    return {{"impressoras", lista}, {"agente", dev->get_current_printer_agent_id()}};
}

json esquecer(const std::string& dev_id)
{
    DeviceManager* dev = wxGetApp().getDeviceManager();
    AppConfig*     cfg = wxGetApp().app_config;
    if (dev == nullptr || cfg == nullptr || dev_id.empty())
        return {{"erro", "Informe a impressora (dev_id)."}};
    if (MachineObject* s = dev->get_selected_machine(); s != nullptr && s->get_dev_id() == dev_id)
        return {{"erro", "É a impressora aberta no programa: abra outra impressora antes de esquecer esta."}};
    selecao_lembrada().removida(dev_id); // 2.5.121: esquecida não volta sozinha
    FilunaAoVivo::esquecer(dev_id);
    dev->erase_local_machine(dev_id);
    cfg->erase_local_machine(dev_id);
    cfg->erase("app", "filuna_dispositivo_" + dev_id);
    cfg->save();
    BOOST_LOG_TRIVIAL(info) << "Filuna Dispositivos: impressora esquecida pelo suporte: " << dev_id;
    return {{"ok", true}, {"esquecida", dev_id}};
}

json excluir(const std::string& dev_id, const std::string& cadastro_id)
{
    DeviceManager* dev = wxGetApp().getDeviceManager();
    AppConfig*     cfg = wxGetApp().app_config;
    if (dev_id.empty() && cadastro_id.empty())
        return {{"erro", "Informe a impressora."}};
    std::string cadastro = cadastro_id;
    if (!dev_id.empty()) {
        if (cadastro.empty() && cfg != nullptr)
            cadastro = cfg->get(chave_vinculo(dev_id));
        if (dev != nullptr) {
            // a aberta no programa: desconecta antes (id vazio desconecta e tira a seleção)
            if (MachineObject* s = dev->get_selected_machine(); s != nullptr && s->get_dev_id() == dev_id)
                dev->set_selected_machine("");
            dev->erase_local_machine(dev_id);
        }
        selecao_lembrada().removida(dev_id); // 2.5.121: só o cliente removendo apaga a lembrada
        FilunaAoVivo::esquecer(dev_id);
        if (cfg != nullptr) {
            cfg->erase_local_machine(dev_id);
            cfg->erase("app", "filuna_dispositivo_" + dev_id);
            cfg->erase("app", chave_vinculo(dev_id));
        }
    }
    if (!cadastro.empty())
        filuna_db().excluir_impressora(cadastro);
    if (cfg != nullptr)
        cfg->save();
    filuna_sync_avisar(); // a exclusão sobe para a conta: some do site e do app
    BOOST_LOG_TRIVIAL(info) << "Filuna Dispositivos: impressora excluída pelo cliente: " << dev_id << " " << cadastro;
    return {{"ok", true}};
}

bool temperaturas(const std::string& dev_id, double& bico, double& bico_alvo, double& mesa, double& mesa_alvo)
{
    bico = bico_alvo = mesa = mesa_alvo = 0.;
    DeviceManager* dev = wxGetApp().getDeviceManager();
    if (dev == nullptr || dev_id.empty())
        return false;
    MachineObject* o = dev->get_local_machine(dev_id);
    if (o == nullptr)
        o = dev->get_my_machine(dev_id);
    if (o == nullptr)
        return false;
    bool achou = false;
    if (DevExtderSystem* ext = o->GetExtderSystem()) {
        bico     = ext->GetNozzleTempCurrent(0);
        bico_alvo = ext->GetNozzleTempTarget(0);
        achou    = true;
    }
    if (DevBed* bed = o->GetBed()) {
        mesa  = bed->GetBedTemp();
        achou = true;
    }
    return achou;
}

json selecionar(const std::string& dev_id)
{
    DeviceManager* dev = wxGetApp().getDeviceManager();
    if (dev == nullptr)
        return {{"erro", "Gerenciador de dispositivos indisponível."}};
    MachineObject* o = dev->get_my_machine(dev_id);
    if (o == nullptr)
        o = dev->get_local_machine(dev_id);
    if (o == nullptr)
        return {{"erro", "Impressora não encontrada."}};
    ativar_marca_de(o);
    garantir_codigo(o);
    FilunaAoVivo::ativa(dev_id); // libera a conexão em segundo plano antes de o programa conectar
    // A Bambu só conecta com o código de acesso da tela dela: sem ele, pedir o código em vez de falhar calado.
    if (o->printer_agent_id == "filuna_bambu_lan" && o->get_access_code().empty() && !o->has_access_right())
        return {{"erro", "Esta impressora pede o código de acesso. " "Na impressora: Configurações › Rede (WLAN), ligue o Modo LAN e o Modo desenvolvedor e copie o Código de acesso."}, {"precisa_codigo", true}};
    if (!dev->set_selected_machine(dev_id))
        return {{"erro", falha_conexao(o)}, {"precisa_codigo", true}};
    dev->set_local_selected_machine(dev_id);
    if (NetworkAgent* net = wxGetApp().getAgent())
        net->set_user_selected_machine(dev_id);
    selecao_lembrada().escolhida(dev_id); // 2.5.121: se ela cair, continua a do cartão aberto
    return {{"ok", true}, {"impressora", card(o)}};
}

namespace {

// 2.5.121 (defeito 8): liga de novo a impressora lembrada que caiu e já voltou (o acompanhamento em segundo plano a vê
// ligada). Igual a selecionar(), mas sem trocar marca nem perfil da Preparação: se o cliente passou para outra marca
// enquanto ela estava fora, não religa (a do Orca volta quando ele voltar para a marca dela). Linha da tela.
void religar_lembrada(const std::string& dev_id)
{
    DeviceManager* dev = wxGetApp().getDeviceManager();
    if (dev == nullptr || dev_id.empty() || dev_id != selecao_lembrada().dev() || dev->get_selected_machine() != nullptr)
        return;
    MachineObject* o = dev->get_local_machine(dev_id);
    if (o == nullptr)
        o = dev->get_my_machine(dev_id);
    if (o == nullptr || o->printer_agent_id != dev->get_current_printer_agent_id())
        return;
    garantir_codigo(o);
    if (o->printer_agent_id == "filuna_bambu_lan" && o->get_access_code().empty() && !o->has_access_right())
        return; // sem código (o cliente saiu da impressora pelo Orca): não religa
    FilunaAoVivo::ativa(dev_id); // solta a conexão em segundo plano antes de o programa conectar
    BOOST_LOG_TRIVIAL(info) << "Filuna Dispositivos: a impressora do cartão aberto voltou; ligando de novo: " << dev_id;
    if (!dev->set_selected_machine(dev_id)) {
        FilunaAoVivo::ativa(std::string()); // não deu: o acompanhamento volta a olhar por ela
        return;
    }
    dev->set_local_selected_machine(dev_id);
    if (NetworkAgent* net = wxGetApp().getAgent())
        net->set_user_selected_machine(dev_id);
}

// Erro de controle()/comando() quando o programa está sem a impressora pedida selecionada.
json erro_sem_selecao(const std::string& dev_id)
{
    // Outra impressora aberta agora (talvez pelas telas do Orca, antes do próximo estado()): ela passa a ser a lembrada
    // e a pedida não "caiu" (a resposta continua "Abra o cartão…").
    DeviceManager*    dev    = wxGetApp().getDeviceManager();
    MachineObject*    s      = dev != nullptr ? dev->get_selected_machine() : nullptr;
    const std::string sel_id = s != nullptr ? s->get_dev_id() : std::string();
    selecao_lembrada().viu_selecionada(sel_id);
    const std::string lembrada = selecao_lembrada().dev();
    const bool        e_ela    = selecao_lembrada().caiu(sel_id) && (dev_id.empty() || dev_id == lembrada);
    const bool        voltou   = e_ela && FilunaAoVivo::estado_de(lembrada).value("ligada", false);
    json              r        = {{"erro", ::Slic3r::Filuna::Tela::texto_sem_selecao(e_ela, voltou)}};
    if (e_ela)
        r["sem_conexao"] = true;
    return r;
}

} // namespace

// Pausar, retomar ou parar a impressão da impressora ATIVA (a do cartão aberto).
json comando(const std::string& dev_id, const std::string& cmd)
{
    DeviceManager* dev = wxGetApp().getDeviceManager();
    if (dev == nullptr)
        return {{"erro", "Gerenciador de dispositivos indisponível."}};
    MachineObject* o = dev->get_selected_machine();
    if (o == nullptr || (!dev_id.empty() && o->get_dev_id() != dev_id))
        return erro_sem_selecao(dev_id); // 2.5.121: a do cartão aberto que caiu não é "abra o cartão"
    int r = -1;
    if (cmd == "pausar")
        r = o->command_task_pause();
    else if (cmd == "retomar")
        r = o->command_task_resume();
    else if (cmd == "cancelar" || cmd == "parar")
        r = o->command_task_abort();
    else
        return {{"erro", "Comando desconhecido."}};
    if (r != 0)
        return {{"erro", "A impressora não aceitou o comando (" + std::to_string(r) + ")."}};
    return {{"ok", true}};
}

// Controle direto da impressora ATIVA: temperatura, eixos, luz, ventiladores, velocidade, carregar/descarregar.
// O pedido vai como {"filuna": {"command": tipo, ...}} para o motor de rede da marca, que traduz para o protocolo dela.
// ---------------------------------------------------------------------------------------------------------------------
// 2.5.120 "juntar a tela" (plano seção 13.3): controle com resposta real, só com a chave motor_unico. Sem a chave,
// controle() segue o caminho da 2.5.119 sem mudança.
namespace {

namespace Tela = ::Slic3r::Filuna::Tela;

// Pedido da tela à espera da resposta da impressora (dispositivos.resultado lê por aqui).
struct PedidoTela
{
    std::string dev;
    std::string agente;
    std::string tipo;
    std::string via;   // klipper | creality | cc2 | flashforge | bambu
    std::string chave; // Klipper: o pedido; Creality: o comando que o agente guarda (G-code ou tipo)
    long long   ref    = -1; // CC2: número do pedido no agente
    long long   inicio = 0;  // segundos unix
    int         prazo_s = 0;
    // Bambu LAN (2.5.121, E3): os sequence_id que o MachineObject usou (de seq_de até seq_ate-1) e o agente que guarda
    // as respostas (resposta_de). weak_ptr: trocar de impressora ou de marca solta o agente sem prender aqui.
    std::weak_ptr<FilunaBambuLanAgent> bambu;
    int                                seq_de = 0, seq_ate = 0;
};

std::mutex& pedidos_mutex()
{
    static std::mutex m;
    return m;
}

std::map<std::string, PedidoTela>& pedidos_tela()
{
    static std::map<std::string, PedidoTela> m;
    return m;
}

void guardar_pedido(const std::string& id, const PedidoTela& p)
{
    std::lock_guard<std::mutex> g(pedidos_mutex());
    auto& m = pedidos_tela();
    // guarda só os recentes (a tela pergunta por no máximo alguns minutos)
    for (auto it = m.begin(); it != m.end();)
        it = (p.inicio - it->second.inicio > 600) ? m.erase(it) : std::next(it);
    m[id] = p;
}

std::string novo_pedido()
{
    static std::atomic<unsigned> n{0};
    return "fil" + std::to_string(++n) + "-" + std::to_string((long long) std::time(nullptr));
}

long long agora_s() { return (long long) std::time(nullptr); }

// Resultado atual de um pedido guardado, na forma da tela ({"estado","texto","fim"}).
json ler_resultado(const PedidoTela& p)
{
    json r;
    if (p.via == "klipper")
        r = Tela::resultado_klipper(MoonrakerPrinterAgent::resultado_do_pedido(p.dev, p.chave));
    else if (p.via == "cc2")
        r = Tela::resultado_cc2(FilunaElegooCC2Agent::resultados(p.dev), p.ref);
    else if (p.via == "flashforge") {
        const FilunaFlashforgeAgent::Resultado f = FilunaFlashforgeAgent::resultado_de(p.dev);
        r = (f.pedido == p.tipo && f.em >= p.inicio) ? Tela::resultado_flashforge(f.estado, f.motivo) : Tela::resultado("esperando");
    } else if (p.via == "creality") {
        r = Tela::resultado("esperando");
        DeviceManager* dev = wxGetApp().getDeviceManager();
        MachineObject* o   = dev != nullptr ? dev->get_selected_machine() : nullptr;
        if (o != nullptr && o->get_dev_id() == p.dev && o->get_agent() != nullptr)
            if (auto c = std::dynamic_pointer_cast<CrealityPrintAgent>(o->get_agent()->get_printer_agent())) {
                const CrealityPrintAgent::UltimoComando u = c->ultimo_resultado();
                if (u.comando == p.chave)
                    r = Tela::resultado_creality(u.pronto, u.resultado.ok, u.resultado.confirmado, u.resultado.motivo);
            }
    } else if (p.via == "bambu") {
        // a impressora devolve o mesmo sequence_id com result success/fail (FILUNA/MARCAS/bambu.md, seção 5)
        if (auto ag = p.bambu.lock()) {
            int         respondidas = 0, aceitas = 0;
            std::string motivo;
            for (int s = p.seq_de; s < p.seq_ate; ++s) {
                FilunaBambuLanAgent::RespostaComando x;
                if (!ag->resposta_de(std::to_string(s), x) || !x.valida)
                    continue;
                ++respondidas;
                if (x.ok)
                    ++aceitas;
                else if (motivo.empty())
                    motivo = x.texto(); // português simples, sem código (o código fica no registro do agente)
            }
            r = Tela::resultado_bambu(p.seq_ate - p.seq_de, respondidas, aceitas, motivo, Tela::bambu_confirma_fim(p.tipo));
        } else
            r = Tela::resultado("sem_conexao");
    } else
        r = Tela::resultado("sem_resposta");
    // passou do prazo sem resposta final: a tela para de esperar
    if (!r.value("fim", false) && agora_s() > p.inicio + p.prazo_s)
        r = Tela::resultado("sem_resposta");
    return r;
}

// Resposta de controle(): final já agora, ou "esperando" com o número do pedido e o prazo da tela.
json responder(const std::string& id, const PedidoTela& p)
{
    const json r = ler_resultado(p);
    if (r.value("fim", false)) {
        if (r.value("estado", std::string()) == "nao_existe")
            return {{"erro", r["texto"]}, {"nao_existe", true}};
        if (r.value("estado", std::string()) == "feito" || r.value("estado", std::string()) == "enviado")
            return {{"ok", true}, {"estado", r["estado"]}, {"texto", r["texto"]}};
        return {{"erro", r["texto"]}, {"estado", r["estado"]}};
    }
    guardar_pedido(id, p);
    return {{"ok", true}, {"pedido", id}, {"esperando", true}, {"prazo_s", p.prazo_s}, {"texto", r["texto"]}};
}

json controle_honesto(MachineObject* o, const json& d)
{
    namespace FC          = ::Slic3r::Filuna::Controles;
    const std::string tipo = d.value("tipo", std::string());
    const std::string ag   = o->printer_agent_id;
    const std::string dev  = o->get_dev_id();
    const std::string modelo = std::string(o->get_printer_type_display_str().ToUTF8().data()) + " " + o->printer_type;
    const FC::Extras  ex     = extras_do_cartao(o, modelo);
    bool              padrao = false;
    if (!FC::controle_permitido(ag, tipo, true, ex, padrao))
        return {{"erro", "Este controle não existe nesta impressora."}, {"nao_existe", true}};
    auto limitar = [&](const char* k, double lo, double hi, double pad) {
        double v = d.contains(k) && d[k].is_number() ? d[k].get<double>() : pad;
        return std::max(lo, std::min(hi, v));
    };
    json f = {{"command", tipo}};
    if (tipo == "bico")
        f["valor"] = int(limitar("valor", 0, 320, 0));
    else if (tipo == "mesa")
        f["valor"] = int(limitar("valor", 0, 120, 0));
    else if (tipo == "camara")
        f["valor"] = int(limitar("valor", 0, 65, 0));
    else if (tipo == "ventilador" || tipo == "ventilador_aux" || tipo == "ventilador_caixa")
        f["valor"] = int(limitar("valor", 0, 100, 0));
    else if (tipo == "velocidade")
        f["valor"] = int(limitar("valor", 0, 3, 1));
    else if (tipo == "luz" || tipo == "camera")
        f["ligar"] = d.value("ligar", false);
    else if (tipo == "home") {
        std::string e = minusculas(d.value("eixos", std::string("xyz")));
        if (e.empty() || e.find_first_not_of("xyz") != std::string::npos)
            e = "xyz";
        f["eixos"] = e;
    } else if (tipo == "mover") {
        const std::string e = minusculas(d.value("eixo", std::string()));
        if (e != "x" && e != "y" && e != "z")
            return {{"erro", "Eixo inválido."}};
        f["eixo"]      = e;
        f["distancia"] = limitar("distancia", -100, 100, 0);
    } else if (tipo == "extrudar" || tipo == "recuar") {
        const double mm = limitar("distancia", 1, 50, 10);
        f["distancia"]  = mm; // Flashforge e Creality
        f["mm"]         = mm; // Klipper (MoonrakerPrinterAgent::handle_filuna)
    } else if (tipo == "carregar" || tipo == "descarregar") {
        f["unidade"] = int(limitar("unidade", 0, 15, 0));
        f["slot"]    = int(limitar("slot", 0, 15, 0));
    } else if (tipo == "secar") {
        f["ligar"]       = d.value("ligar", false);
        f["unidade"]     = int(limitar("unidade", 0, 15, 0));
        f["temperatura"] = int(limitar("temperatura", 35, 65, 45));
        f["minutos"]     = int(limitar("minutos", 30, 1440, 240));
    }
    // extrudar, recuar e aquecer a câmara: só com o sim do cliente (a tela pergunta e manda "confirmado")
    if (Tela::precisa_confirmar(tipo, f.value("valor", 0)) && !d.value("confirmado", false))
        return {{"erro", "Confirme antes: este comando mexe no filamento ou aquece a câmara."}, {"precisa_confirmar", true}};
    if (d.value("confirmado", false))
        f["confirmado"] = true;
    if (!o->is_in_printing() && FC::so_imprimindo(ag, tipo, true, ex))
        return {{"erro", "Esta impressora só aceita este ajuste durante uma impressão."}, {"so_imprimindo", true}};

    if (padrao) {
        // Bambu e o resto: comandos padrão do programa (mesmos do painel nativo). 2.5.121 (E3): na Bambu LAN do Filuna,
        // os sequence_id que o comando usou (MachineObject::m_sequence_id) viram um pedido e a tela mostra a resposta
        // real da impressora (feito, recusou e por quê, sem resposta). No plug-in fechado (bbl) segue "Comando enviado".
        const int seq_antes = MachineObject::m_sequence_id;
        int r = 0;
        if (tipo == "bico")
            r = o->command_set_nozzle(f.value("valor", 0));
        else if (tipo == "mesa")
            r = o->command_set_bed(f.value("valor", 0));
        else if (tipo == "home")
            r = o->command_go_home();
        else if (tipo == "mover") {
            // seção 13.4: a tela usa a coordenada da máquina ("Z +" sobe o bico); o agente da Bambu inverte Y/Z nas i3
            // como o painel da Bambu, então aqui se desfaz. [CONFERIR COM IMPRESSORA REAL] numa A1/A1 mini.
            const std::string e = f.value("eixo", std::string("x"));
            double            dist = f.value("distancia", 0.0);
            if (ag == "filuna_bambu_lan" || ag == "bbl") {
                dist = Tela::distancia_bambu(e, dist, o->is_core_xy());
                if (o->m_support_mqtt_axis_control) // xyz_ctrl: só 1 ou 10 mm
                    dist = std::abs(dist) >= 10 ? (dist < 0 ? -10.0 : 10.0) : (dist < 0 ? -1.0 : 1.0);
            }
            r = o->command_axis_control(boost::to_upper_copy(e), 1.0, dist, e == "z" ? 900 : 3000);
        } else if (tipo == "luz") {
            if (o->GetLamp() == nullptr)
                r = -1;
            else
                o->GetLamp()->CtrlSetChamberLight(f.value("ligar", false) ? DevLamp::LIGHT_EFFECT_ON : DevLamp::LIGHT_EFFECT_OFF);
        } else if (tipo == "ventilador" || tipo == "ventilador_aux" || tipo == "ventilador_caixa")
            r = o->GetFan() != nullptr ? o->GetFan()->command_control_fan(tipo == "ventilador" ? 1 : tipo == "ventilador_aux" ? 2 : 3,
                                                                          f.value("valor", 0) * 255 / 100) : -1;
        else if (tipo == "velocidade")
            r = o->command_set_printing_speed(DevPrintingSpeedLevel(std::max(1, std::min(4, f.value("valor", 2) + 1))));
        else if (tipo == "carregar" || tipo == "descarregar")
            r = o->command_ams_change_filament(tipo == "carregar", std::to_string(f.value("unidade", 0)), std::to_string(f.value("slot", 0)));
        else
            return {{"erro", "Este controle não existe nesta impressora."}, {"nao_existe", true}};
        if (r != 0) {
            BOOST_LOG_TRIVIAL(warning) << "Filuna controle " << tipo << " (" << ag << "): retorno " << r; // número só no registro
            return Tela::erro_do_retorno(r);
        }
        const int seq_depois = MachineObject::m_sequence_id;
        std::shared_ptr<FilunaBambuLanAgent> bambu;
        if (ag == "filuna_bambu_lan" && o->get_agent() != nullptr)
            bambu = std::dynamic_pointer_cast<FilunaBambuLanAgent>(o->get_agent()->get_printer_agent());
        // nada saiu com número (ex.: luz que não publicou) ou mais de 4 mensagens (não é um comando só): como antes
        if (!bambu || seq_depois <= seq_antes || seq_depois - seq_antes > 4)
            return {{"ok", true}};
        const std::string id = novo_pedido();
        PedidoTela        p;
        p.dev     = dev;
        p.agente  = ag;
        p.tipo    = tipo;
        p.via     = "bambu";
        p.inicio  = agora_s();
        p.prazo_s = (tipo == "carregar" || tipo == "descarregar") ? 22 : 12; // a resposta da Bambu vem em menos de 1 s
        p.bambu   = bambu;
        p.seq_de  = seq_antes;
        p.seq_ate = seq_depois;
        return responder(id, p);
    }

    NetworkAgent* rede = o->get_agent();
    if (rede == nullptr)
        return Tela::erro_do_retorno(-2);
    const std::string id = novo_pedido();
    PedidoTela        p;
    p.dev    = dev;
    p.agente = ag;
    p.tipo   = tipo;
    p.inicio = agora_s();
    f["pedido"] = id;

    if (agente_moonraker(ag)) {
        // Klipper (Snapmaker, Qidi, Creality, Moonraker): G-code comum por gcode_line com o pedido no sequence_id; os
        // controles que dependem da configuração (luz, ventiladores extras, extrudar, câmara) pelo {"filuna": ...}.
        const bool        pelo_filuna = tipo == "extrudar" || tipo == "recuar" || tipo == "luz" || tipo == "ventilador_aux" ||
                                 tipo == "ventilador_caixa" || tipo == "camara";
        const std::string g           = pelo_filuna ? std::string() : gcode_moonraker(f);
        if (!pelo_filuna && g.empty())
            return {{"erro", "Este controle não existe nesta impressora."}, {"nao_existe", true}};
        const json msg = pelo_filuna ? json{{"filuna", f}}
                                     : json{{"print", {{"command", "gcode_line"}, {"param", g}, {"sequence_id", id}}}};
        // Creality: os controles próprios (luz, extrudar, ventiladores) e o G-code ficam no resultado do agente da
        // Creality (com "confirmado": só o Moonraker confirma; o canal 9999 não)
        if (ag == "crealityprint") {
            p.via   = "creality";
            p.chave = pelo_filuna ? tipo : g;
        } else {
            p.via   = "klipper";
            p.chave = id;
        }
        const long prazo = pelo_filuna ? (tipo == "extrudar" || tipo == "recuar" ? 60 : 30) : MoonrakerPrinterAgent::prazo_do_gcode(g);
        p.prazo_s        = int(std::max(10L, ag == "crealityprint" && g.rfind("G28", 0) == 0 ? 180L : prazo)) + 2;
        const int r      = rede->send_message(dev, msg.dump(), 1, 0);
        if (r != 0) {
            BOOST_LOG_TRIVIAL(warning) << "Filuna controle " << tipo << " (" << ag << "): retorno " << r;
            const json lido = ler_resultado(p); // o agente pode ter guardado o motivo da recusa
            if (lido.value("fim", false) && lido.value("estado", std::string()) != "sem_resposta")
                return responder(id, p);
            return Tela::erro_do_retorno(r);
        }
        return responder(id, p);
    }

    if (ag == "filuna_elegoo_cc2") {
        // o agente numera o pedido (pedir_com_resposta) e guarda o resultado em resultados(dev), o mais novo primeiro
        const json antes = FilunaElegooCC2Agent::resultados(dev);
        const long long ultimo = antes.is_array() && !antes.empty() ? antes[0].value("pedido", -1LL) : -1LL;
        const int r = rede->send_message(dev, json{{"filuna", f}}.dump(), 1, 0);
        const json depois = FilunaElegooCC2Agent::resultados(dev);
        if (depois.is_array())
            for (const auto& x : depois)
                if (x.value("pedido", -1LL) > ultimo) {
                    p.ref = x.value("pedido", -1LL);
                    break;
                }
        if (p.ref < 0) {
            BOOST_LOG_TRIVIAL(warning) << "Filuna controle " << tipo << " (CC2): retorno " << r;
            return r == 0 ? json{{"ok", true}} : Tela::erro_do_retorno(r);
        }
        p.via     = "cc2";
        p.prazo_s = FilunaElegooCC2Agent::prazo_ms(tipo) / 1000 + 2;
        return responder(id, p);
    }

    if (ag == "filuna_flashforge_lan") {
        p.via     = "flashforge";
        p.prazo_s = 47; // 12 s pela API HTTP; 45 s pela porta 8899 (FILUNA/MARCAS/flashforge.md)
        const int r = rede->send_message(dev, json{{"filuna", f}}.dump(), 1, 0);
        const FilunaFlashforgeAgent::Resultado fr = FilunaFlashforgeAgent::resultado_de(dev);
        if (r != 0 && !(fr.pedido == tipo && fr.em >= p.inicio)) {
            BOOST_LOG_TRIVIAL(warning) << "Filuna controle " << tipo << " (Flashforge): retorno " << r;
            return Tela::erro_do_retorno(r);
        }
        return responder(id, p);
    }

    if (ag == "filuna_elegoo_sdcp") {
        // o agente já esperou a resposta (até 3 s) antes de voltar
        const int  r = rede->send_message(dev, json{{"filuna", f}}.dump(), 1, 0);
        const json u = FilunaElegooSDCPAgent::resultado_de(dev);
        const json t = Tela::resultado_sdcp(u.is_object() && u.value("pedido", std::string()) == tipo ? u : json::object(), r);
        if (r != 0)
            BOOST_LOG_TRIVIAL(warning) << "Filuna controle " << tipo << " (SDCP): retorno " << r;
        if (t.value("estado", std::string()) == "feito" || t.value("estado", std::string()) == "enviado")
            return {{"ok", true}, {"estado", t["estado"]}, {"texto", t["texto"]}};
        if (t.value("estado", std::string()) == "nao_existe")
            return {{"erro", t["texto"]}, {"nao_existe", true}};
        return {{"erro", t["texto"]}, {"estado", t["estado"]}};
    }

    if (ag == "filuna_prusalink") {
        const int r = rede->send_message(dev, json{{"filuna", f}}.dump(), 1, 0);
        if (auto pl = std::dynamic_pointer_cast<FilunaPrusaLinkAgent>(rede->get_printer_agent())) {
            const FilunaPrusaLinkAgent::Resultado u = pl->ultimo_resultado();
            if (u.http != -1 || r == 0) {
                const json t = Tela::resultado_prusa(u.ok || (r == 0 && u.http == -1), u.http, u.motivo);
                if (t.value("estado", std::string()) == "feito")
                    return {{"ok", true}, {"estado", "feito"}, {"texto", t["texto"]}};
                return {{"erro", t["texto"]}, {"estado", t["estado"]}};
            }
        }
        return r == 0 ? json{{"ok", true}} : Tela::erro_do_retorno(r);
    }

    // Anycubic e outros agentes da Filuna: o pedido vai ao agente; sem resultado guardado, a tela diz "Comando enviado"
    const int r = rede->send_message(dev, json{{"filuna", f}}.dump(), 1, 0);
    if (r != 0) {
        BOOST_LOG_TRIVIAL(warning) << "Filuna controle " << tipo << " (" << ag << "): retorno " << r;
        return Tela::erro_do_retorno(r);
    }
    return {{"ok", true}};
}

} // namespace

// Ação "dispositivos.resultado" (só leitura): o resultado atual de um pedido feito por controle().
json resultado(const std::string& dev_id, const std::string& pedido, const std::string& /*tipo*/)
{
    PedidoTela p;
    {
        std::lock_guard<std::mutex> g(pedidos_mutex());
        auto it = pedidos_tela().find(pedido);
        if (it == pedidos_tela().end() || (!dev_id.empty() && it->second.dev != dev_id))
            return {{"estado", "sem_resposta"}, {"texto", Tela::texto_do_estado("sem_resposta", "")}, {"fim", true}};
        p = it->second;
    }
    json r = ler_resultado(p);
    if (r.value("fim", false)) {
        std::lock_guard<std::mutex> g(pedidos_mutex());
        pedidos_tela().erase(pedido);
    }
    return r;
}

json controle(const std::string& dev_id, const json& d)
{
    DeviceManager* dev = wxGetApp().getDeviceManager();
    if (dev == nullptr)
        return {{"erro", "Gerenciador de dispositivos indisponível."}};
    MachineObject* o = dev->get_selected_machine();
    if (o == nullptr || (!dev_id.empty() && o->get_dev_id() != dev_id))
        return erro_sem_selecao(dev_id); // 2.5.121: a do cartão aberto que caiu não é "abra o cartão"
    // 2.5.120 (seção 13.3): com a chave, pedido com número, resposta real e confirmação; sem ela, o caminho da 2.5.119
    if (FilunaChaves::motor_unico())
        return controle_honesto(o, d);
    const std::string tipo = d.value("tipo", std::string());
    // E1 (chave motor_unico): tabela honesta; o que a marca não faz é recusado com "nao_existe" em vez de um
    // "Comando enviado" falso. Desligada, a tabela e o texto são os da 2.5.119.
    const bool honesto = FilunaChaves::motor_unico();
    const auto& tabela = honesto ? CONTROLES_HONESTOS : CONTROLES;
    auto ctl = tabela.find(o->printer_agent_id);
    const bool padrao = ctl == tabela.end();
    if (!padrao && std::find(ctl->second.begin(), ctl->second.end(), tipo) == ctl->second.end()) {
        if (honesto)
            return {{"erro", "Este controle não existe nesta impressora."}, {"nao_existe", true}};
        return {{"erro", "Este controle ainda não existe para esta impressora."}};
    }
    auto limitar = [&](const char* k, double lo, double hi) {
        double v = d.contains(k) && d[k].is_number() ? d[k].get<double>() : 0.0;
        return std::max(lo, std::min(hi, v));
    };
    json f = {{"command", tipo}};
    if (tipo == "bico")
        f["valor"] = int(limitar("valor", 0, 320));
    else if (tipo == "mesa")
        f["valor"] = int(limitar("valor", 0, 120));
    else if (tipo == "ventilador" || tipo == "ventilador_aux" || tipo == "ventilador_caixa")
        f["valor"] = int(limitar("valor", 0, 100));
    else if (tipo == "velocidade")
        f["valor"] = int(limitar("valor", 0, 3));
    else if (tipo == "luz")
        f["ligar"] = d.value("ligar", false);
    else if (tipo == "home") {
        std::string e = minusculas(d.value("eixos", std::string("xyz")));
        if (e.empty() || e.find_first_not_of("xyz") != std::string::npos)
            e = "xyz";
        f["eixos"] = e;
    } else if (tipo == "mover") {
        const std::string e = minusculas(d.value("eixo", std::string()));
        if (e != "x" && e != "y" && e != "z")
            return {{"erro", "Eixo inválido."}};
        f["eixo"]      = e;
        f["distancia"] = limitar("distancia", -100, 100);
    } else if (tipo == "carregar" || tipo == "descarregar") {
        f["unidade"] = int(limitar("unidade", 0, 15));
        f["slot"]    = int(limitar("slot", 0, 15));
    } else if (tipo == "secar") {
        // secagem do filamento na unidade de cores (ACE Pro e equivalentes)
        f["ligar"]       = d.value("ligar", false);
        f["unidade"]     = int(limitar("unidade", 0, 15));
        f["temperatura"] = int(d.contains("temperatura") ? limitar("temperatura", 35, 65) : 45);
        f["minutos"]     = int(d.contains("minutos") ? limitar("minutos", 30, 1440) : 240);
    }
    if (o->is_in_printing() == false) {
        auto so = SO_IMPRIMINDO.find(o->printer_agent_id);
        if (so != SO_IMPRIMINDO.end() && std::find(so->second.begin(), so->second.end(), tipo) != so->second.end())
            return {{"erro", "Esta impressora só aceita este ajuste durante uma impressão."}};
    }
    int r = 0;
    if (padrao) {
        // comandos padrão do programa (mesmos do painel nativo)
        if (tipo == "bico")
            r = o->command_set_nozzle(f.value("valor", 0));
        else if (tipo == "mesa")
            r = o->command_set_bed(f.value("valor", 0));
        else if (tipo == "home")
            r = o->command_go_home();
        else if (tipo == "mover")
            r = o->command_axis_control(boost::to_upper_copy(f.value("eixo", std::string("x"))), 1.0, f.value("distancia", 0.0),
                                        f.value("eixo", std::string()) == "z" ? 900 : 3000);
        else if (tipo == "luz")
{
            if (o->GetLamp() == nullptr)
                r = -1;
            else
                o->GetLamp()->CtrlSetChamberLight(f.value("ligar", false) ? DevLamp::LIGHT_EFFECT_ON : DevLamp::LIGHT_EFFECT_OFF);
        }
        else if (tipo == "ventilador" || tipo == "ventilador_aux" || tipo == "ventilador_caixa")
            r = o->GetFan() != nullptr ? o->GetFan()->command_control_fan(tipo == "ventilador" ? 1 : tipo == "ventilador_aux" ? 2 : 3,
                                                                          f.value("valor", 0) * 255 / 100) : -1;
        else if (tipo == "velocidade")
            r = o->command_set_printing_speed(DevPrintingSpeedLevel(std::max(1, std::min(4, f.value("valor", 2) + 1))));
        else if (tipo == "carregar" || tipo == "descarregar")
            r = o->command_ams_change_filament(tipo == "carregar", std::to_string(f.value("unidade", 0)), std::to_string(f.value("slot", 0)));
        else
            return {{"erro", "Este controle ainda não existe para esta impressora."}};
    } else if (agente_moonraker(o->printer_agent_id)) {
        const std::string g = gcode_moonraker(f);
        if (g.empty())
            return {{"erro", "Este controle ainda não existe para esta impressora."}};
        r = o->publish_json(json{{"print", {{"command", "gcode_line"}, {"param", g}, {"sequence_id", "0"}}}}, 1);
    } else
        r = o->publish_json(json{{"filuna", f}}, 1);
    if (r != 0)
        return {{"erro", "A impressora não aceitou o comando (" + std::to_string(r) + ")."}};
    return {{"ok", true}};
}

void sincronizar_estado(const json& estado, const std::string& token);

// Vigia das impressoras, ligado uma vez e independente da aba aberta: a cada 10 s lê o estado, avisa quando
// uma impressão termina (aviso dentro do programa e do Windows) e manda o estado para a conta a cada 30 s —
// é daí que o site, o app e os alertas (WhatsApp/Telegram) ficam sabendo. Antes isso só rodava com a tela
// Dispositivo aberta, então fora dela ninguém era avisado. Vale para qualquer marca.
json troca_vista(const std::string& dev_id)
{
    trocados().erase(dev_id);
    return json{{"ok", true}};
}

// ---------------------------------------------------------------------------------------------------------------
// Câmera ao vivo no site e no app (pedido do dono, 06/12/2026). O site marca quando alguém abre a câmera; este
// computador pergunta a cada 3 s (GET /camera/pedidos) e, para cada câmera pedida, lê o vídeo do repasse local (o
// mesmo que a tela Dispositivos toca) e manda em pedaços ao site: FLV a cada meio segundo, ou até 5 fotos por segundo
// quando a câmera manda JPEG (Bambu A1). Ninguém assistindo: para sozinho. Nada é gravado aqui nem no servidor.
namespace camsite {

std::string camera_base() { return filuna_site_base() + "/api/slicer/v1/camera/"; }

std::mutex& mtx()
{
    static std::mutex m;
    return m;
}
std::set<std::string>& pedidas()
{
    static std::set<std::string> s;
    return s;
}
std::set<std::string>& ativas()
{
    static std::set<std::string> s;
    return s;
}
std::string& token()
{
    static std::string t;
    return t;
}

bool enviar(const std::string& tk, const std::string& chave, const std::string& tipo, const std::string& dados, bool inicio, bool& assistindo)
{
    bool ok    = false;
    assistindo = false;
    Http::post(camera_base() + Http::url_encode(chave) + "/fluxo" + (inicio ? "?inicio=1" : ""))
        .header("Authorization", "Bearer " + tk)
        .header("X-Tipo", tipo)
        .header("Content-Type", "application/octet-stream")
        .set_post_body(dados)
        .timeout_connect(5)
        .timeout_max(15)
        .on_complete([&](std::string b, unsigned) {
            ok           = true;
            const json r = json::parse(b, nullptr, false);
            assistindo   = r.is_object() && r.value("assistindo", false);
        })
        .perform_sync();
    return ok;
}

// Lê o repasse local ("http://127.0.0.1:<porta>/...") e manda ao site enquanto alguém assiste.
void transmitir(const std::string tk, const std::string chave, const std::string url)
{
    namespace asio = boost::asio;
    using tcp      = asio::ip::tcp;
    using relogio  = std::chrono::steady_clock;
    try {
        const std::size_t p0    = url.find("//");
        const std::size_t barra = p0 == std::string::npos ? std::string::npos : url.find('/', p0 + 2);
        if (barra == std::string::npos)
            throw std::runtime_error("endereço do repasse");
        const std::string hp      = url.substr(p0 + 2, barra - p0 - 2);
        const std::string caminho = url.substr(barra);
        const std::size_t dp      = hp.find(':');
        const std::string host    = hp.substr(0, dp);
        const std::string porta   = dp == std::string::npos ? "80" : hp.substr(dp + 1);
        if (host != "127.0.0.1") // só o repasse deste computador
            throw std::runtime_error("repasse fora do computador");
        asio::io_context io;
        tcp::socket      s(io);
        tcp::resolver    r(io);
        asio::connect(s, r.resolve(host, porta));
        const std::string pedido = "GET " + caminho + " HTTP/1.0\r\nHost: " + hp + "\r\n\r\n";
        asio::write(s, asio::buffer(pedido));
        std::string               buf;
        char                      tmp[65536];
        boost::system::error_code ec;
        // leitura com tempo limite de 20 s: repasse que parou de mandar não segura esta linha para sempre
        const auto prazo_leitura = std::chrono::seconds(20);
        while (buf.find("\r\n\r\n") == std::string::npos) {
            const std::size_t n = Filuna::CameraRelay::ler_com_prazo(s, asio::buffer(tmp), prazo_leitura, ec);
            if (ec || buf.size() > 65536)
                throw std::runtime_error("cabeçalho do repasse");
            buf.append(tmp, n);
        }
        const std::size_t fim_cab = buf.find("\r\n\r\n");
        std::string       cab     = buf.substr(0, fim_cab);
        buf.erase(0, fim_cab + 4);
        std::transform(cab.begin(), cab.end(), cab.begin(), [](unsigned char c) { return char(std::tolower(c)); });
        const bool jpeg = cab.find("multipart") != std::string::npos || cab.find("image/jpeg") != std::string::npos;
        if (!jpeg && cab.find("x-flv") == std::string::npos)
            throw std::runtime_error("o repasse não mandou vídeo");
        const auto comeco = relogio::now();
        auto       envio  = relogio::now();
        auto       quadro = relogio::time_point{};
        bool       inicio = true, parar = false;
        int        falhas = 0;
        while (!parar) {
            const std::size_t n = Filuna::CameraRelay::ler_com_prazo(s, asio::buffer(tmp), prazo_leitura, ec);
            if (ec)
                break;
            buf.append(tmp, n);
            const auto agora      = relogio::now();
            bool       assistindo = true;
            if (!jpeg) {
                if (agora - envio >= std::chrono::milliseconds(500) || buf.size() >= 512 * 1024) {
                    if (enviar(tk, chave, "flv", buf, inicio, assistindo))
                        falhas = 0;
                    else if (++falhas >= 3)
                        parar = true;
                    inicio = false;
                    buf.clear();
                    envio = agora;
                }
            } else {
                for (;;) { // um JPEG inteiro: do início (FF D8) ao fim (FF D9)
                    const std::size_t a = buf.find("\xff\xd8");
                    if (a == std::string::npos) {
                        if (buf.size() > 4 * 1024 * 1024)
                            buf.clear();
                        break;
                    }
                    const std::size_t b = buf.find("\xff\xd9", a + 2);
                    if (b == std::string::npos) {
                        buf.erase(0, a);
                        break;
                    }
                    const std::string foto = buf.substr(a, b + 2 - a);
                    buf.erase(0, b + 2);
                    if (agora - quadro < std::chrono::milliseconds(200))
                        continue;
                    quadro = agora;
                    if (enviar(tk, chave, "jpeg", foto, false, assistindo))
                        falhas = 0;
                    else if (++falhas >= 3)
                        parar = true;
                }
            }
            // o site diz quando ninguém está mais assistindo (folga de 10 s no começo)
            if (!assistindo && agora - comeco > std::chrono::seconds(10))
                parar = true;
            if (agora - comeco > std::chrono::minutes(16))
                parar = true;
        }
    } catch (const std::exception& e) {
        BOOST_LOG_TRIVIAL(warning) << "Filuna câmera no site (" << chave << "): " << e.what();
    }
    std::lock_guard<std::mutex> l(mtx());
    ativas().erase(chave);
}

void iniciar()
{
    static wxTimer* relogio_tela = nullptr;
    if (relogio_tela != nullptr)
        return;
    // pergunta ao site em segundo plano (a internet nunca trava a tela)
    std::thread([] {
        for (;;) {
            std::this_thread::sleep_for(std::chrono::seconds(3));
            std::string tk;
            {
                std::lock_guard<std::mutex> l(mtx());
                tk = token();
            }
            if (tk.empty())
                continue;
            std::set<std::string> lista;
            Http::get(camera_base() + "pedidos")
                .header("Authorization", "Bearer " + tk)
                .timeout_connect(5)
                .timeout_max(10)
                .on_complete([&](std::string b, unsigned) {
                    const json r = json::parse(b, nullptr, false);
                    if (r.is_object() && r.contains("cameras") && r["cameras"].is_array())
                        for (const auto& c : r["cameras"])
                            if (c.is_string())
                                lista.insert(c.get<std::string>());
                })
                .perform_sync();
            std::lock_guard<std::mutex> l(mtx());
            pedidas() = lista;
        }
    }).detach();
    // na linha da tela: guarda o token e, para câmera pedida que ainda não está indo, pega o endereço e começa
    relogio_tela = new wxTimer();
    relogio_tela->Bind(wxEVT_TIMER, [](wxTimerEvent&) {
        AppConfig*        cfg = wxGetApp().app_config;
        const std::string tk  = cfg != nullptr ? cfg->get("filuna_token") : std::string();
        std::set<std::string> novas;
        {
            std::lock_guard<std::mutex> l(mtx());
            token() = tk;
            for (const auto& c : pedidas())
                if (!ativas().count(c))
                    novas.insert(c);
        }
        if (novas.empty() || tk.empty())
            return;
        json e;
        try {
            e = estado();
        } catch (const std::exception&) {
            return;
        }
        for (const auto& i : e.value("impressoras", json::array())) {
            const std::string dev = i.value("dev_id", std::string());
            if (dev.empty() || !novas.count(dev))
                continue;
            std::string url = i.value("camera_flv", std::string());
            if (url.empty())
                url = i.value("camera_repasse", std::string());
            if (url.empty())
                continue;
            {
                std::lock_guard<std::mutex> l(mtx());
                if (!ativas().insert(dev).second)
                    continue;
            }
            std::thread(transmitir, tk, dev, url).detach();
        }
    });
    relogio_tela->Start(2000);
}

} // namespace camsite

void monitor_iniciar()
{
    static wxTimer* vigia = nullptr;
    if (vigia != nullptr)
        return;
    FilunaAoVivo::iniciar();
    camsite::iniciar(); // câmera ao vivo no site e no app, só quando alguém assiste
    if (const int n = restaurar_conexoes(); n > 0) // Filuna reinstalado: as impressoras da conta voltam sozinhas
        BOOST_LOG_TRIVIAL(info) << "Filuna Dispositivos: " << n << " impressora(s) restaurada(s) da conta";
    vigia = new wxTimer();
    vigia->Bind(wxEVT_TIMER, [](wxTimerEvent&) {
        static std::map<std::string, std::string> antes;
        static int                                volta = 0;
        json e;
        try {
            e = estado();
        } catch (const std::exception&) {
            return;
        }
        // perfil da bobina do estoque nos filamentos do projeto (impressora conectada, entradas ou bobinas mudaram)
        FilunaPerfilBobina::vigiar();
        for (const auto& i : e.value("impressoras", json::array())) {
            const std::string dev = i.value("dev_id", std::string()), est = i.value("estado", std::string());
            if (dev.empty() || !(i.value("selecionada", false) || i.value("ao_vivo", false)))
                continue; // leitura ao vivo: a impressora ativa e as acompanhadas em segundo plano
            const std::string a = antes[dev];
            {
                // Filuna Home: o motor de avisos decide quais aparelhos da casa avisam (TV, luz, popup, plugins…)
                json dados = {{"impressora", i.value("nome", std::string())}, {"peca", i.value("peca", std::string())},
                              {"progresso", i.value("progresso", 0)}, {"erro", i.value("erro", std::string())}};
                if ((a == "imprimindo" || a == "pausada") && (est == "concluida" || est == "livre"))
                    FilunaCasaAvisos::evento("concluida", dados);
                else if (a == "imprimindo" && est == "pausada" && i.value("erro", std::string()).empty())
                    FilunaCasaAvisos::evento("pausada", dados);
            }
            {
                // Filuna estoque: no fim da impressão o trabalho aberto desta impressora fecha sozinho e as bobinas
                // recebem a baixa (antes só pelo botão "Terminou" do Histórico). Livre depois de quase 100% conta como
                // concluída; parada antes disso desconta pelo progresso.
                static std::map<std::string, double> progresso_antes;
                const double prog = i.value("progresso", 0.0);
                if (est == "imprimindo" || est == "pausada")
                    progresso_antes[dev] = prog;
                if ((a == "imprimindo" || a == "pausada") && (est == "concluida" || est == "livre")) {
                    const double ultimo = std::max(prog, progresso_antes[dev]);
                    filuna_estoque_fim(dev, est == "concluida" || ultimo >= 98.0, ultimo);
                    progresso_antes.erase(dev);
                }
            }
            if ((a == "imprimindo" || a == "pausada") && (est == "concluida" || est == "livre")) {
                const wxString texto = Filuna::trw_valores("Impressão concluída na {0}. Retire a peça e limpe a mesa.", {i.value("nome", std::string(Filuna::tr("impressora")))});
                if (Plater* pl = wxGetApp().plater())
                    if (auto* nm = pl->get_notification_manager())
                        nm->push_notification(std::string(texto.ToUTF8().data()));
                wxNotificationMessage aviso(Filuna::trw("Filuna Slicer"), texto, wxGetApp().mainframe);
                aviso.Show();
                // 2.5.116 (pedido do dono): som curto e elegante no fim da impressão, como a Bambu faz na impressora.
                // Só quando terminou de verdade (não quando foi cancelada); desliga nas Preferências.
                if (est == "concluida" || i.value("progresso", 0.0) >= 98.0)
                    tocar_som_fim();
            }
            {
                // Troca de filamento (qualquer marca): a entrada passou a ter um carretel, ou mudou de material/cor,
                // depois da primeira leitura. Só vale quando a leitura nova se repete (20 s), para não avisar no
                // meio de um carregamento. Avisa e deixa marcado para a tela perguntar do estoque.
                static std::map<std::string, std::map<std::string, std::string>> fil_antes, fil_cand;
                std::map<std::string, std::string> agora_f;
                for (const auto& cr : i.value("cores", json::array())) {
                    if (!cr.is_object())
                        continue;
                    const auto txt = [&cr](const char* k) {
                        return cr.contains(k) ? (cr[k].is_string() ? cr[k].get<std::string>() : cr[k].dump()) : std::string();
                    };
                    // cor sem "#" e sem o alfa, em maiúsculas: "ff6a14ff" e "#FF6A14" são a mesma bobina
                    std::string cor = txt("cor");
                    cor.erase(std::remove(cor.begin(), cor.end(), '#'), cor.end());
                    std::transform(cor.begin(), cor.end(), cor.begin(), [](unsigned char ch) { return char(std::toupper(ch)); });
                    std::string mat = txt("material");
                    std::transform(mat.begin(), mat.end(), mat.begin(), [](unsigned char ch) { return char(std::toupper(ch)); });
                    agora_f[txt("unidade") + ":" + txt("slot")] = cr.value("vazio", false) ? std::string() : mat + "|" + cor.substr(0, 6);
                }
                // Durante a impressão a impressora alterna as entradas (troca de cor) e algumas, como a CC2, mudam a
                // leitura da entrada em uso: isso não é bobina trocada. Na impressão e logo depois dela a leitura vira
                // a nova referência, sem perguntar do estoque.
                static std::map<std::string, bool> imprimia;
                const bool em_impressao = est == "imprimindo" || est == "pausada";
                const bool religar      = em_impressao || imprimia[dev];
                imprimia[dev]           = em_impressao;
                const bool primeira = fil_antes.find(dev) == fil_antes.end();
                auto&      ant      = fil_antes[dev];
                auto&      cand     = fil_cand[dev];
                std::string novas;
                for (const auto& [k, sig] : agora_f) {
                    if (primeira || religar) {
                        ant[k] = sig;
                        cand.erase(k);
                        continue;
                    }
                    if (ant[k] == sig) {
                        cand.erase(k);
                        continue;
                    }
                    if (cand[k] != sig) { // primeira vez que aparece assim: espera a próxima leitura confirmar
                        cand[k] = sig;
                        continue;
                    }
                    ant[k] = sig;
                    cand.erase(k);
                    if (sig.empty())
                        continue; // carretel retirado: nada a cadastrar
                    const auto pt = k.find(':');
                    int        n  = 0, entrada = 0;
                    try {
                        n       = std::stoi(k.substr(pt + 1)) + 1;
                        entrada = std::stoi(k.substr(0, pt)) * 4 + n;
                    } catch (...) {}
                    // a mesma bobina tirada e recolocada (mesmo material, cor parecida) não é troca
                    if (entrada > 0 && filuna_entrada_tem_mesma_bobina(dev, entrada, sig.substr(0, sig.find('|')), sig.substr(sig.find('|') + 1)))
                        continue;
                    trocados()[dev].insert(k);
                    // sem material informado pela bandeja ficava "entrada 1 ()": só o número
                    const std::string material = sig.substr(0, sig.find('|'));
                    novas += (novas.empty() ? "" : ", ") + std::to_string(n) + (material.empty() ? std::string() : " (" + material + ")");
                }
                if (!novas.empty()) {
                    FilunaCasaAvisos::evento("filamento", {{"impressora", i.value("nome", std::string())},
                                                           {"texto", "filamento trocado na entrada " + novas + "."}});
                    const wxString texto = Filuna::trw_valores("Filamento trocado na {0}: entrada {1}. Abra Dispositivo para cadastrar no estoque.", {i.value("nome", std::string(Filuna::tr("impressora"))), novas});
                    if (Plater* pl = wxGetApp().plater())
                        if (auto* nm = pl->get_notification_manager())
                            nm->push_notification(std::string(texto.ToUTF8().data()));
                    wxNotificationMessage aviso(Filuna::trw("Filuna Slicer — filamento trocado"), texto, wxGetApp().mainframe);
                    aviso.Show();
                }
            }
            {
                // Troca de cor na impressão: a impressora passou a puxar outra entrada. Avisa no Filuna (no máximo um
                // aviso por minuto, para impressão com muitas trocas não encher a tela).
                static std::map<std::string, int>                                   entrada_antes;
                static std::map<std::string, std::chrono::steady_clock::time_point> aviso_cor;
                int entrada = 0;
                const json sa = i.value("slot_ativo", json::object());
                if (est == "imprimindo" && sa.is_object()) {
                    const auto n = [&sa](const char* k) {
                        if (!sa.contains(k)) return -1;
                        try { return sa[k].is_number() ? sa[k].get<int>() : std::stoi(sa[k].get<std::string>()); } catch (...) { return -1; }
                    };
                    const int u = n("unidade"), sl = n("slot");
                    if (u >= 0 && u < 64 && sl >= 0 && sl < 16)
                        entrada = u * 4 + sl + 1;
                }
                const int  ant_e = entrada_antes[dev];
                const auto agora = std::chrono::steady_clock::now();
                if (entrada > 0 && ant_e > 0 && entrada != ant_e && agora - aviso_cor[dev] > std::chrono::seconds(60)) {
                    aviso_cor[dev] = agora;
                    const wxString texto = Filuna::trw_valores("{0}: troca de cor, agora puxando a entrada {1} (antes {2}).", {i.value("nome", std::string(Filuna::tr("Impressora"))), std::to_string(entrada), std::to_string(ant_e)});
                    if (Plater* pl = wxGetApp().plater())
                        if (auto* nm = pl->get_notification_manager())
                            nm->push_notification(std::string(texto.ToUTF8().data()));
                }
                entrada_antes[dev] = entrada;
            }
            const std::string err = i.value("erro", std::string());
            static std::map<std::string, std::string> erro_antes;
            if (!err.empty() && erro_antes[dev] != err) // Filuna Home: erro novo vai para os aparelhos da casa
                FilunaCasaAvisos::evento("erro", {{"impressora", i.value("nome", std::string())}, {"peca", i.value("peca", std::string())}, {"erro", err}});
            if (!err.empty() && erro_antes[dev] != err) { // erro novo da impressora (filamento rompido, falha…)
                const wxString texto = wxString::FromUTF8(i.value("nome", std::string("Impressora")) + ": " + err + ".");
                if (Plater* pl = wxGetApp().plater())
                    if (auto* nm = pl->get_notification_manager())
                        nm->push_notification(std::string(texto.ToUTF8().data()));
                wxNotificationMessage aviso(Filuna::trw("Filuna Slicer — impressão com problema"), texto, wxGetApp().mainframe, wxICON_WARNING);
                aviso.Show();
            }
            erro_antes[dev] = err;
            // Detetive (2.5.118): voltou a ficar online ou apareceu ligada pela primeira vez (só enfileira, não bloqueia)
            FilunaDetetive::vigia(i, a, est);
            antes[dev] = est;
        }
        if (++volta % 3 == 0) {
            if (AppConfig* cfg = wxGetApp().app_config)
                sincronizar_estado(e, cfg->get("filuna_token"));
            FilunaCasa::publicar_home_assistant(e); // Filuna Home: impressoras no Home Assistant, se ligado
        }
        if (AppConfig* cfg = wxGetApp().app_config) // tomadas esperando o bico esfriar e avisos do site (vendas, API)
            FilunaCasaAvisos::vigiar(e, cfg->get("filuna_token"));
    });
    vigia->Start(10000);
}

void sincronizar_estado(const json& estado, const std::string& token)
{
    if (token.empty())
        return;
    static std::mutex trava;
    static std::chrono::steady_clock::time_point ultima;
    {
        std::lock_guard<std::mutex> g(trava);
        const auto agora = std::chrono::steady_clock::now();
        if (agora - ultima < std::chrono::seconds(25))
            return;
        ultima = agora;
    }
    json corpo = json::array();
    for (const auto& c : estado.value("impressoras", json::array()))
        corpo.push_back({{"cadastro_id", c.value("cadastro_id", std::string())}, {"dev_id", c.value("dev_id", std::string())},
                         {"nome", c.value("nome", std::string())}, {"modelo", c.value("modelo_nome", std::string())},
                         {"estado", c.value("estado", std::string())}, {"ligada", c.value("ligada", false)},
                         {"erro", c.value("erro", std::string())},
                         {"progresso", c.value("progresso", 0)}, {"restante_s", c.value("restante_s", 0)},
                         {"etapa", c.value("etapa", -1)}, // etapa da impressora: o site avisa aquecendo, troca de filamento e paradas
                         {"cores", c.value("cores", json::array())}, {"camera", c.value("camera", false)},
                         {"bico", c.value("bico", json::object())}, {"mesa", c.value("mesa", json::object())},
                         // Raio X da Impressora: camada, filamento em uso e código do erro
                         {"camada", c.value("camada", 0)}, {"camadas", c.value("camadas", 0)},
                         {"slot_ativo", c.value("slot_ativo", json::object())}, {"codigo_erro", c.value("codigo_erro", std::string())},
                         // Raio X do equipamento: coolers/velocidade como a impressora informa e as medidas extras
                         // (câmara, alvo da mesa, umidade das caixas, HMS, firmware, potência e rotação no Klipper)
                         {"ajustes", c.value("ajustes", json::object())}, {"extra", c.value("extra", json::object())},
                         {"agente", c.value("agente", std::string())},
                         // 2.5.109 (item 18): de onde saiu a impressão e o que o Filuna faz por ela
                         {"peca", c.value("peca", std::string())},
                         {"filuna", FilunaImpressao::envio_origem(c.value("dev_id", std::string()), c.value("ip", std::string()),
                                                                  c.value("peca", std::string()),
                                                                  c.value("estado", std::string()) == "imprimindo" ||
                                                                      c.value("estado", std::string()) == "pausada",
                                                                  c.value("camera", false) || !c.value("camera_url", std::string()).empty(),
                                                                  c.value("pular_ok", false))}});
    std::thread([corpo, token] {
        Http http = Http::post(site() + "/api/slicer/v1/dispositivos/estado");
        http.header("Authorization", "Bearer " + token).header("Content-Type", "application/json")
            .set_post_body(json({{"impressoras", corpo}}).dump())
            .timeout_connect(5).timeout_max(15)
            .on_error([](std::string, std::string erro, unsigned) { BOOST_LOG_TRIVIAL(debug) << "Filuna: dispositivos/estado: " << erro; })
            .on_complete([](std::string corpo, unsigned) {
                // 2.5.109 (item 18): o suporte ligou ou desligou a vigia de uma impressora pelo admin
                const json r = json::parse(corpo, nullptr, false);
                if (r.is_object() && r.contains("vigia_remota") && r["vigia_remota"].is_object() && !r["vigia_remota"].empty()) {
                    const json v = r["vigia_remota"];
                    wxGetApp().CallAfter([v] { FilunaPanel::broadcast("camera_ia.remoto", v); });
                }
            })
            .perform_sync();
    }).detach();
}

// ---------------------------------------------------------------------------------------------------------------
// 2.5.107, item 4a: Diagnosticar. Só lê; corrige apenas pela lista fechada abaixo e só quando o cliente clica.
namespace {

// 2.5.120 (seção 13.1): regra única em Utils/FilunaTelaRegras.hpp (o "moonraker" é da Elegoo na Neptune 4/OrangeStorm)
std::string modulo_do_agente(const std::string& agente, const std::string& modelo = std::string())
{
    return ::Slic3r::Filuna::Tela::modulo_do_agente(agente, modelo);
}

// Portas que a marca usa para conversar com o programa (as mesmas da busca na rede).
std::vector<unsigned short> portas_da_marca(const std::string& modulo)
{
    if (modulo == "bambu")
        return {8883, 990};
    if (modulo == "flashforge")
        return {8898, 8899};
    if (modulo == "elegoo")
        return {1883, 80};
    if (modulo == "anycubic")
        return {18910};
    if (modulo == "prusa")
        return {80};
    if (modulo == "creality" || modulo == "qidi" || modulo == "snapmaker")
        return {7125, 80};
    return {};
}

json diag_item(const std::string& id, const std::string& titulo, const json& ok, const std::string& detalhe,
          const std::string& correcao = {})
{
    return {{"id", id}, {"titulo", titulo}, {"ok", ok}, {"detalhe", detalhe}, {"correcao", correcao}};
}

// Hora do servidor pelo cabeçalho Date (RFC 1123, sempre GMT). 0 quando não deu para saber.
std::time_t hora_do_servidor(const std::string& base)
{
    std::string data;
    Http http = Http::get(base + "/api/slicer/v1/novidades");
    http.timeout_connect(6);
    http.timeout_max(12);
    http.on_header_callback([&data](std::string linha) {
            if (boost::istarts_with(linha, "date:"))
                data = boost::trim_copy(linha.substr(5));
        })
        .on_complete([](std::string, unsigned) {})
        .on_error([](std::string, std::string, unsigned) {})
        .perform_sync();
    if (data.empty())
        return 0;
    std::tm tm{};
    std::istringstream in(data);
    in.imbue(std::locale::classic());
    in >> std::get_time(&tm, "%a, %d %b %Y %H:%M:%S");
    if (in.fail())
        return 0;
#ifdef _WIN32
    return _mkgmtime(&tm);
#else
    return timegm(&tm);
#endif
}

} // namespace

bool correcao_valida(const std::string& c) { return c == "perfil" || c == "reconectar" || c == "relogio" || c == "modulo"; }

json diagnosticar_dados(const std::string& dev_id)
{
    json d = {{"dev_id", dev_id}};
    DeviceManager* dev = wxGetApp().getDeviceManager();
    MachineObject* o   = dev == nullptr || dev_id.empty() ? nullptr : dev->get_local_machine(dev_id);
    if (o == nullptr && dev != nullptr && !dev_id.empty())
        o = dev->get_my_machine(dev_id);
    if (o == nullptr)
        return {{"erro", "Esta impressora não está aberta no programa agora. Abra o cartão dela e tente de novo."}};
    d["nome"]       = o->get_dev_name();
    d["ip"]         = o->get_dev_ip();
    d["agente"]     = o->printer_agent_id;
    d["modulo"]     = modulo_do_agente(o->printer_agent_id, o->printer_type + " " + std::string(o->get_printer_type_display_str().ToUTF8().data()));
    d["conectada"]  = o->is_connected() || o->is_online();
    d["firmware"]   = o->get_ota_version();
    d["modelo"]     = std::string(o->get_printer_type_display_str().ToUTF8().data());
    d["codigo"]     = o->printer_type;
    // perfil de Preparar contra o modelo que a impressora disse
    if (PresetBundle* b = wxGetApp().preset_bundle) {
        Preset&           pr     = b->printers.get_edited_preset();
        const std::string modelo = pr.config.has("printer_model") ? pr.config.opt_string("printer_model") : std::string();
        const std::string codigo = pr.get_printer_type(b);
        d["perfil"]       = pr.name;
        d["perfil_combina"] = o->printer_type.empty() ? json() : json(o->printer_type == codigo || o->printer_type == modelo ||
                                                                    boost::icontains(pr.name, d["modelo"].get<std::string>()));
    }
    // módulo da marca neste computador
    const std::string mod = d["modulo"];
    if (!mod.empty()) {
        FilunaAtualizacao& atual  = FilunaAtualizacao::instancia();
        d["modulo_versao"]         = atual.versao_instalada(mod);
        d["modulo_atualizado"]     = atual.modulo_atualizado(mod);
    }
    // espaço livre na pasta de dados do programa
    try {
        const auto sp = boost::filesystem::space(boost::filesystem::path(data_dir()));
        d["disco_livre_mb"] = (long long) (sp.available / (1024ull * 1024ull));
    } catch (...) {
    }
    d["site"] = filuna_site_base();
    return d;
}

json diagnosticar_rede(const json& d)
{
    json itens = json::array();
    const std::string ip = d.value("ip", std::string()), mod = d.value("modulo", std::string());
    // 1) rede e porta da marca
    json rede;
    if (ip.empty())
        itens.push_back(diag_item("rede", "Rede", nullptr, "Esta impressora não tem endereço na rede deste computador (ela fala pela nuvem)."));
    else {
        rede = rede_diagnostico(ip, mod);
        if (rede.contains("erro"))
            itens.push_back(diag_item("rede", "Rede", false, rede.value("erro", std::string())));
        else {
            const bool mesma = rede.value("mesma_rede", false);
            std::set<unsigned short> abertas;
            for (const auto& p : rede.value("portas", json::array()))
                if (p.value("aberta", false))
                    abertas.insert(p.value("porta", 0));
            const bool ff = rede.contains("flashforge");
            if (!mesma)
                itens.push_back(diag_item("rede", "Rede", false, rede.value("resumo", std::string())));
            else if (abertas.empty() && !ff)
                itens.push_back(diag_item("rede", "Rede", false, rede.value("resumo", std::string())));
            else
                itens.push_back(diag_item("rede", "Rede", true, "A impressora responde em " + ip + "."));
            const auto esperadas = portas_da_marca(mod);
            if (!esperadas.empty() && (mesma && (!abertas.empty() || ff))) {
                const bool alguma = ff || std::any_of(esperadas.begin(), esperadas.end(), [&](unsigned short p) { return abertas.count(p) > 0; });
                std::string lista;
                for (unsigned short p : esperadas)
                    lista += (lista.empty() ? "" : ", ") + std::to_string(p);
                itens.push_back(alguma ? diag_item("porta", "Porta da marca", true, "A porta da marca está aberta (" + lista + ").")
                                       : diag_item("porta", "Porta da marca", false,
                                              "A impressora responde, mas a porta da marca (" + lista + ") está fechada. Em geral é o modo LAN "
                                              "desligado na impressora ou a conexão ficou presa.", "reconectar"));
            }
        }
    }
    // 2) conexão do programa
    if (!d.value("conectada", false))
        itens.push_back(diag_item("conexao", "Conexão", false, "O Filuna não está conversando com a impressora agora.", "reconectar"));
    else
        itens.push_back(diag_item("conexao", "Conexão", true, "O Filuna está conversando com a impressora."));
    // 3) firmware (a impressora diz; sem tabela de versões mínimas nesta versão, só informa)
    const std::string fw = d.value("firmware", std::string());
    itens.push_back(diag_item("firmware", "Firmware", nullptr, fw.empty() ? "A impressora não informou a versão do firmware." : "Versão " + fw + "."));
    // 4) perfil escolhido contra o modelo detectado
    if (d.contains("perfil_combina") && d["perfil_combina"].is_boolean()) {
        if (d["perfil_combina"].get<bool>())
            itens.push_back(diag_item("perfil", "Perfil", true, "O perfil em Preparar é da " + d.value("modelo", std::string()) + "."));
        else
            itens.push_back(diag_item("perfil", "Perfil", false,
                                 "O perfil em Preparar (" + d.value("perfil", std::string()) + ") não é do modelo da impressora (" +
                                     d.value("modelo", std::string()) + "). O fatiado pode sair errado para ela.", "perfil"));
    }
    // 5) relógio do computador (com o relógio errado a conexão segura com o servidor e com algumas impressoras falha)
    const std::time_t srv = hora_do_servidor(d.value("site", std::string()));
    if (srv == 0)
        itens.push_back(diag_item("relogio", "Relógio do computador", nullptr, "Não deu para comparar com a hora do servidor agora (sem internet?)."));
    else {
        const long long dif = (long long) std::llabs((long long) (std::time(nullptr) - srv));
        if (dif > 300)
            itens.push_back(diag_item("relogio", "Relógio do computador", false,
                                 "O relógio do computador está " + std::to_string(dif / 60) + " minutos fora da hora certa. Isso faz conexões seguras falharem.",
                                 "relogio"));
        else
            itens.push_back(diag_item("relogio", "Relógio do computador", true, "Certo."));
    }
    // 6) espaço em disco
    if (d.contains("disco_livre_mb")) {
        const long long mb = d.value("disco_livre_mb", 0LL);
        if (mb < 1024)
            itens.push_back(diag_item("disco", "Espaço no computador", false,
                                 "Só " + std::to_string(mb) + " MB livres. Libere pelo menos 1 GB: o fatiado e os módulos precisam de espaço."));
        else
            itens.push_back(diag_item("disco", "Espaço no computador", true, std::to_string(mb / 1024) + " GB livres."));
    }
    // 7) módulo da marca
    if (!mod.empty()) {
        const std::string v = d.value("modulo_versao", std::string());
        if (v.empty())
            itens.push_back(diag_item("modulo", "Módulo da marca", false, "O módulo da marca não está neste computador.", "modulo"));
        else if (!d.value("modulo_atualizado", false))
            itens.push_back(diag_item("modulo", "Módulo da marca", false, "Há uma versão mais nova do módulo da marca (está a " + v + ").", "modulo"));
        else
            itens.push_back(diag_item("modulo", "Módulo da marca", true, "Versão " + v + ", a mais nova."));
    }
    // causa provável: o primeiro problema na ordem acima (rede antes de conexão, conexão antes de perfil...)
    json causa;
    for (const auto& i : itens)
        if (i["ok"].is_boolean() && !i["ok"].get<bool>()) {
            causa = i;
            break;
        }
    json r = {{"itens", itens}, {"nome", d.value("nome", std::string())}, {"dev_id", d.value("dev_id", std::string())},
              {"quando", (long long) std::time(nullptr)}};
    r["causa"] = causa.is_null() ? json({{"titulo", "Tudo certo"}, {"detalhe", "Não achei problema na rede, na conexão, no perfil, no relógio, no disco nem no módulo."}})
                                 : causa;
    return r;
}

json corrigir(const std::string& dev_id, const std::string& c, std::function<void(const json&)> progresso_modulo)
{
    if (!correcao_valida(c))
        return {{"erro", "Correção fora da lista."}};
    if (c == "perfil")
        return fatiador_ajustar(dev_id);
    if (c == "reconectar")
        return conectar(dev_id, std::string());
    if (c == "relogio") {
#ifdef _WIN32
        wxExecute("explorer.exe ms-settings:dateandtime", wxEXEC_ASYNC);
        return {{"ok", true}, {"aviso", "Abri o ajuste de data e hora do Windows. Ligue \"Definir horário automaticamente\" e tente de novo."}};
#else
        return {{"ok", true}, {"aviso", "Acerte a data e a hora do computador e tente de novo."}};
#endif
    }
    // "modulo": limpa a versão em uso deste computador e baixa de novo; se o download falhar, volta a que estava
    const json d = diagnosticar_dados(dev_id);
    const std::string mod = d.value("modulo", std::string());
    if (mod.empty())
        return {{"erro", "Não sei qual é o módulo desta impressora."}};
    const boost::filesystem::path raiz = boost::filesystem::path(data_dir()) / "filuna" / "recursos" / mod;
    const boost::filesystem::path atual = raiz / "atual", guardado = raiz / "atual.antes-diagnostico";
    boost::system::error_code ec;
    if (boost::filesystem::exists(atual, ec))
        boost::filesystem::rename(atual, guardado, ec);
    FilunaAtualizacao::instancia().instalar_modulo(mod, [atual, guardado, progresso_modulo](const json& p) {
        boost::system::error_code e2;
        if (p.contains("erro") || (p.contains("ok") && !p.value("ok", true))) {
            if (!boost::filesystem::exists(atual, e2) && boost::filesystem::exists(guardado, e2))
                boost::filesystem::rename(guardado, atual, e2); // nada pela metade: volta o módulo de antes
        } else if (p.value("ok", false))
            boost::filesystem::remove(guardado, e2);
        if (progresso_modulo)
            progresso_modulo(p);
    });
    return {{"ok", true}, {"andamento", true}};
}

}}} // namespace Slic3r::GUI::FilunaDispositivos
