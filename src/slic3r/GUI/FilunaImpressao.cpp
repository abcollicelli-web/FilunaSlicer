#include "FilunaImpressao.hpp"
#include "FilunaIdioma.hpp"
#include "libslic3r/miniz_extension.hpp"
#include "FilunaAoVivo.hpp"
#include "FilunaDados.hpp"
#include "FilunaDispositivos.hpp"
#include <regex>

#include "FilunaManutencao.hpp"
#include "slic3r/Filuna/FilunaAnalise.hpp"
#include "slic3r/Filuna/FilunaDb.hpp"
#include "FilunaCameraIA.hpp"
#include "slic3r/Filuna/FilunaAjuste.hpp"
#include "slic3r/Filuna/FilunaEnvioOpcoes.hpp"
#include "GUI_App.hpp"
#include "MainFrame.hpp"
#include "MsgDialog.hpp"
#include "FilunaEnvio.hpp"
#include "PartPlate.hpp"
#include "Plater.hpp"
#include "libslic3r/Model.hpp"
#include "DeviceManager.hpp"
#include "DeviceCore/DevManager.h"
#include "DeviceCore/DevFilaSystem.h"
#include "DeviceCore/DevBed.h"
#include "DeviceCore/DevExtruderSystem.h"
#include "DeviceCore/DevFan.h"
#include "DeviceCore/DevPrintOptions.h"
#include "libslic3r/AppConfig.hpp"
#include "libslic3r/PresetBundle.hpp"
#include "slic3r/Utils/NetworkAgent.hpp"
#include "slic3r/Utils/FilunaCameraUrls.hpp"
#include "slic3r/Utils/FilunaTelaRegras.hpp"
#include "slic3r/Utils/FilunaGcodeFerramentas.hpp"
#include "slic3r/Utils/FilunaGCodeSafety.hpp"
#include "FilunaChaves.hpp"
#include <ctime>
#include "slic3r/Utils/bambu_networking.hpp"
#include "slic3r/Utils/Http.hpp"
#include "slic3r/Utils/ASCIIFolding.hpp"
#include "NotificationManager.hpp"
#include "libslic3r/Utils.hpp"
#include "libslic3r_version.h"
#include <boost/filesystem/fstream.hpp>
#include <boost/nowide/convert.hpp>
#include "FilunaPanel.hpp"
#include <cmath>
#include <map>
#include <wx/stdpaths.h>
#include <wx/mstream.h>
#include <wx/statbmp.h>
#include <wx/utils.h>
#include <wx/filedlg.h>
#include <chrono>
#include <future>
#include <sstream>
#ifdef _WIN32
#include <windows.h>
#endif

#include <boost/algorithm/string.hpp>
#include <boost/filesystem.hpp>
#include <boost/log/trivial.hpp>
#include <nlohmann/json.hpp>

#include <wx/button.h>
#include <wx/checkbox.h>
#include <wx/choice.h>
#include <wx/dialog.h>
#include <wx/panel.h>
#include <wx/progdlg.h>
#include <wx/sizer.h>
#include <wx/stattext.h>
#include <wx/utils.h>

#include <algorithm>
#include <cctype>
#include <set>
#include <atomic>
#include <wx/notifmsg.h>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

namespace Slic3r { namespace GUI { namespace FilunaImpressao {

using json = nlohmann::json;

namespace {

// Imprimir com a mesa ainda não fatiada: o Filuna fatia e imprime sozinho (2.5.117, caso Fernando: "Fatie a mesa
// antes de imprimir" com a mesa que ele via fatiada). -2 = ninguém esperando.
int  g_imprimir_apos_fatiar = -2;
bool g_voltando_do_fatiamento = false;

// "K2-48A7 (192.168.1.3)" e "Creality K2 0.4 nozzle" comparam só letras e números, sem marca e sem bico
std::string so_letras(const std::string& s)
{
    std::string r;
    for (unsigned char c : s)
        if (c < 0x80 && std::isalnum(c))
            r += char(std::tolower(c));
    return r;
}
std::string familia_do_perfil(std::string s)
{
    static const std::regex bico(R"(\b\d+(\.\d+)?\s*(mm\s*)?nozzle\b)", std::regex::icase);
    static const std::regex marca(R"(^(creality|bambu lab|elegoo|anycubic|flashforge|qidi|snapmaker|prusa|sovol|voron)\s+)", std::regex::icase);
    s = std::regex_replace(s, bico, "");
    s = std::regex_replace(s, marca, "");
    return so_letras(s);
}

// O perfil de Preparar é de outra impressora? Só diz que sim quando o modelo da impressora é conhecido (com modelo
// desconhecido o programa usa o nome dela, e aí não dá para comparar: aviso falso no caso Jeff, 20/12).
bool perfil_de_outra_impressora(MachineObject* o, std::string* perfil = nullptr)
{
    PresetBundle* b = wxGetApp().preset_bundle;
    if (o == nullptr || b == nullptr)
        return false;
    const std::string tipo = o->printer_type, nome_imp = o->get_dev_name();
    if (tipo.empty() || boost::iequals(tipo, "Desconhecido") || boost::iequals(tipo, "Unknown") || tipo == nome_imp)
        return false;
    Preset&           pr     = b->printers.get_edited_preset();
    const std::string modelo = pr.config.has("printer_model") ? pr.config.opt_string("printer_model") : std::string();
    if (perfil != nullptr)
        *perfil = pr.name;
    const std::string codigo = pr.get_printer_type(b);
    if (tipo == codigo || tipo == modelo)
        return false;
    const std::string a = so_letras(tipo), m = so_letras(modelo), n = so_letras(pr.name), fa = familia_do_perfil(tipo),
                      fn = familia_do_perfil(pr.name);
    const auto contem = [](const std::string& x, const std::string& y) { return !x.empty() && !y.empty() && (x.find(y) != std::string::npos || y.find(x) != std::string::npos); };
    if (contem(a, m) || contem(a, n) || (!fn.empty() && fa.rfind(fn, 0) == 0) || (!fa.empty() && fn.rfind(fa, 0) == 0))
        return false;
    // Bambu: o tipo é o código (N2S); o nome de exibição ("Bambu Lab A1") é o que bate com o perfil
    const std::string exib = so_letras(std::string(o->get_printer_type_display_str().ToUTF8().data()));
    return !(contem(exib, m) || contem(exib, n));
}

std::string agente_ativo()
{
    PresetBundle* bundle = wxGetApp().preset_bundle;
    if (bundle == nullptr)
        return {};
    return wxGetApp().resolve_printer_agent_id(bundle->printers.get_edited_preset().config.opt_string("printer_agent"));
}

struct Entrada // uma entrada do sistema de cores da impressora
{
    int         global{0}; // unidade*4 + slot (o que os agentes esperam em ams_mapping)
    std::string tipo;      // PLA, PETG…
    std::string cor;       // RRGGBB
};

struct Filamento // um filamento do projeto usado nesta mesa
{
    int         indice{0}; // 0 = primeiro filamento do projeto
    std::string tipo;
    std::string cor; // RRGGBB
};

std::string so_rgb(std::string c)
{
    if (!c.empty() && c[0] == '#')
        c.erase(0, 1);
    if (c.size() > 6)
        c.resize(6);
    return boost::to_upper_copy(c);
}

wxColour cor_wx(const std::string& rgb)
{
    if (rgb.size() != 6)
        return wxColour(206, 206, 206);
    const long v = std::strtol(rgb.c_str(), nullptr, 16);
    return wxColour((v >> 16) & 0xFF, (v >> 8) & 0xFF, v & 0xFF);
}

int distancia(const std::string& a, const std::string& b)
{
    if (a.size() != 6 || b.size() != 6)
        return 3 * 255 * 255;
    const long x = std::strtol(a.c_str(), nullptr, 16), y = std::strtol(b.c_str(), nullptr, 16);
    const int  dr = int((x >> 16) & 0xFF) - int((y >> 16) & 0xFF), dg = int((x >> 8) & 0xFF) - int((y >> 8) & 0xFF),
               db = int(x & 0xFF) - int(y & 0xFF);
    return dr * dr + dg * dg + db * db;
}

std::vector<Entrada> entradas_de(MachineObject* o)
{
    std::vector<Entrada> es;
    auto                 fila = o->GetFilaSystem();
    if (!fila)
        return es;
    for (auto& [ams_id, ams] : fila->GetAmsList()) {
        if (ams == nullptr)
            continue;
        for (auto& [tray_id, tray] : ams->GetTrays()) {
            if (tray == nullptr || (tray->color.empty() && tray->m_fila_type.empty()))
                continue; // entrada vazia
            int a = 0, s = 0;
            try {
                a = std::stoi(ams_id), s = std::stoi(tray_id);
            } catch (...) {
                continue;
            }
            // A Kobra X informa a caixa de cores interna com id -1 (o ACE Pro usa 0). Sem isto as entradas viravam
            // -4..-1, nenhuma batia com o filamento do projeto e o envio parava em "a entrada está vazia".
            if (a < 0)
                a = 0;
            es.push_back({a * 4 + s, tray->m_fila_type, so_rgb(tray->color)});
        }
    }
    return es;
}

std::vector<Filamento> filamentos_da_mesa(PartPlate* plate)
{
    std::vector<Filamento> fs;
    PresetBundle*          bundle = wxGetApp().preset_bundle;
    const auto*            cores  = bundle->project_config.option<ConfigOptionStrings>("filament_colour");
    std::vector<int>       usados = plate->get_extruders(true);
    std::sort(usados.begin(), usados.end());
    usados.erase(std::unique(usados.begin(), usados.end()), usados.end());
    for (int e : usados) {
        const int i = e - 1;
        if (i < 0 || i >= int(bundle->filament_presets.size()))
            continue;
        Filamento f;
        f.indice = i;
        if (const Preset* p = bundle->filaments.find_preset(bundle->filament_presets[i]))
            f.tipo = p->config.opt_string("filament_type", 0u);
        if (cores != nullptr && i < int(cores->values.size()))
            f.cor = so_rgb(cores->values[i]);
        fs.push_back(f);
    }
    return fs;
}

// melhor entrada para um filamento: mesmo material primeiro, depois a cor mais próxima
int melhor_entrada(const Filamento& f, const std::vector<Entrada>& es)
{
    int melhor = -1, nota = 0;
    for (std::size_t k = 0; k < es.size(); ++k) {
        int n = distancia(f.cor, es[k].cor);
        if (!f.tipo.empty() && !boost::iequals(f.tipo, es[k].tipo))
            n += 4 * 255 * 255; // material diferente perde para qualquer cor do material certo
        if (melhor < 0 || n < nota)
            melhor = int(k), nota = n;
    }
    return melhor;
}

std::string nome_arquivo()
{
    std::string nome;
    if (Plater* pl = wxGetApp().plater())
        nome = std::string(pl->get_export_gcode_filename(".gcode", true).ToUTF8().data());
    for (const char* ext : {".gcode", ".3mf"})
        if (boost::iends_with(nome, ext))
            nome.resize(nome.size() - std::strlen(ext));
    // sem acento ("Eucarístico" vira "Eucaristico") e só ASCII: o isalnum de um byte acima de 127 depende do idioma
    // do Windows e cortava a letra acentuada pela metade (nome quebrado na impressora)
    nome = fold_utf8_to_ascii(nome);
    std::string limpo;
    for (unsigned char c : nome)
        limpo += ((c < 0x80 && std::isalnum(c)) || c == '-' || c == '_' || c == '.') ? char(c) : '_';
    while (!limpo.empty() && (limpo.front() == '_' || limpo.front() == '.'))
        limpo.erase(0, 1);
    if (limpo.size() > 60)
        limpo.resize(60);
    if (limpo.empty())
        limpo = "filuna";
    return limpo + ".gcode";
}

void avisar(const wxString& texto, long estilo = wxOK | wxICON_INFORMATION)
{
    MessageDialog dlg(wxGetApp().mainframe, texto, Filuna::trw("Imprimir"), estilo);
    dlg.ShowModal();
}

// Agentes cujo protocolo imprime o filamento N do projeto pela entrada N (sem remapeamento).
// Anycubic Modo LAN: a referência só registra mapeamento idêntico, e na Kobra 3 V2 a impressora usou a entrada
// do número do filamento mesmo com outra escolhida.
bool entrada_fixa(const std::string& agente) { return agente == "filuna_anycubic_lan"; }

struct Escolha
{
    bool             imprimir{true}; // false = só enviar
    bool             nivelar{true};
    bool             timelapse{false}; // 2.5.121: só true quando o cliente marca "Gravar timelapse"
    std::vector<int> entrada;        // por filamento usado: índice em entradas, -1 = nenhuma
};

class Janela : public wxDialog
{
public:
    Janela(wxWindow* pai, const std::string& impressora, const std::string& arquivo, const std::vector<Filamento>& fs,
           const std::vector<Entrada>& es, bool fixa = false)
        : wxDialog(pai, wxID_ANY, Filuna::trw("Imprimir"), wxDefaultPosition, wxDefaultSize, wxDEFAULT_DIALOG_STYLE), m_es(es)
    {
        SetBackgroundColour(*wxWHITE);
        auto* v = new wxBoxSizer(wxVERTICAL);

        auto* titulo = new wxStaticText(this, wxID_ANY, Filuna::trw_valores("Imprimir em {0}", {impressora}));
        wxFont ft    = titulo->GetFont();
        ft.SetWeight(wxFONTWEIGHT_BOLD);
        ft.SetPointSize(ft.GetPointSize() + 2);
        titulo->SetFont(ft);
        v->Add(titulo, 0, wxLEFT | wxRIGHT | wxTOP, FromDIP(18));
        v->Add(new wxStaticText(this, wxID_ANY, Filuna::trw_valores("Arquivo: {0}", {arquivo})), 0, wxLEFT | wxRIGHT | wxTOP, FromDIP(18));

        if (!es.empty() && !fs.empty()) {
            v->Add(new wxStaticText(this, wxID_ANY, Filuna::trw("Entrada usada por cada filamento do projeto")), 0,
                   wxLEFT | wxRIGHT | wxTOP, FromDIP(18));
            auto* g = new wxFlexGridSizer(4, FromDIP(8), FromDIP(10));
            wxArrayString nomes;
            for (const Entrada& e : es)
                nomes.Add(Filuna::trw_valores("Entrada {0}{1}", {std::to_string(e.global + 1), (e.tipo.empty() ? "" : " · " + e.tipo)}));
            for (const Filamento& f : fs) {
                auto* amostra = new wxPanel(this, wxID_ANY, wxDefaultPosition, FromDIP(wxSize(18, 18)), wxBORDER_SIMPLE);
                amostra->SetBackgroundColour(cor_wx(f.cor));
                g->Add(amostra, 0, wxALIGN_CENTER_VERTICAL);
                g->Add(new wxStaticText(this, wxID_ANY,
                                        Filuna::trw_valores("Filamento {0}{1}", {std::to_string(f.indice + 1), (f.tipo.empty() ? "" : " · " + f.tipo)})),
                       0, wxALIGN_CENTER_VERTICAL);
                auto* escolha = new wxChoice(this, wxID_ANY, wxDefaultPosition, wxDefaultSize, nomes);
                int k = melhor_entrada(f, es);
                if (fixa) { // o protocolo imprime o filamento N pela entrada N: não há o que escolher
                    for (std::size_t q = 0; q < es.size(); ++q)
                        if (es[q].global == f.indice)
                            k = int(q);
                    escolha->Disable();
                }
                escolha->SetSelection(k < 0 ? 0 : k);
                auto* destino = new wxPanel(this, wxID_ANY, wxDefaultPosition, FromDIP(wxSize(18, 18)), wxBORDER_SIMPLE);
                destino->SetBackgroundColour(cor_wx(es[k < 0 ? 0 : k].cor));
                escolha->Bind(wxEVT_CHOICE, [this, escolha, destino](wxCommandEvent&) {
                    const int s = escolha->GetSelection();
                    if (s >= 0 && s < int(m_es.size())) {
                        destino->SetBackgroundColour(cor_wx(m_es[s].cor));
                        destino->Refresh();
                    }
                });
                g->Add(escolha, 0, wxALIGN_CENTER_VERTICAL);
                g->Add(destino, 0, wxALIGN_CENTER_VERTICAL);
                m_escolhas.push_back(escolha);
            }
            v->Add(g, 0, wxLEFT | wxRIGHT | wxTOP, FromDIP(18));
            if (fixa)
                v->Add(new wxStaticText(this, wxID_ANY,
                                        Filuna::trw("Nesta impressora o filamento 1 do projeto sai da Entrada 1, o 2 da Entrada 2, e assim por diante.\nPara mudar, use \"Usar no projeto\" no cartão da impressora.")),
                       0, wxLEFT | wxRIGHT | wxTOP, FromDIP(18));
        } else if (es.empty()) {
            v->Add(new wxStaticText(this, wxID_ANY,
                                    Filuna::trw("A impressora não informou um sistema de cores.\nSerá usado o filamento que já está carregado nela.")),
                   0, wxLEFT | wxRIGHT | wxTOP, FromDIP(18));
        }

        m_nivelar = new wxCheckBox(this, wxID_ANY, Filuna::trw("Nivelar a mesa antes de imprimir"));
        m_nivelar->SetValue(wxGetApp().app_config->get("filuna_imprimir_nivelar") != "0");
        v->Add(m_nivelar, 0, wxLEFT | wxRIGHT | wxTOP, FromDIP(18));

        auto* b      = new wxBoxSizer(wxHORIZONTAL);
        auto* cancel = new wxButton(this, wxID_CANCEL, Filuna::trw("Cancelar"));
        auto* enviar = new wxButton(this, wxID_APPLY, Filuna::trw("Só enviar o arquivo"));
        auto* ok     = new wxButton(this, wxID_OK, Filuna::trw("Imprimir"));
        ok->SetDefault();
        enviar->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { EndModal(wxID_APPLY); });
        b->AddStretchSpacer(1);
        b->Add(cancel, 0, wxRIGHT, FromDIP(8));
        b->Add(enviar, 0, wxRIGHT, FromDIP(8));
        b->Add(ok, 0);
        v->Add(b, 0, wxEXPAND | wxALL, FromDIP(18));

        SetSizerAndFit(v);
        SetMinSize(wxSize(FromDIP(420), -1));
        Fit();
        CentreOnParent();
        wxGetApp().UpdateDlgDarkUI(this);
    }

    Escolha escolha() const
    {
        Escolha e;
        e.nivelar = m_nivelar->GetValue();
        for (wxChoice* c : m_escolhas)
            e.entrada.push_back(c->GetSelection());
        return e;
    }

private:
    std::vector<Entrada>   m_es;
    std::vector<wxChoice*> m_escolhas;
    wxCheckBox*            m_nivelar{nullptr};
};


// Tempo, peso, custo, altura da camada e nome da mesa, tirados do fatiamento que está na tela: são os mesmos
// números do rodapé da Preparação, para a tela de conferir não contar diferente do resto do programa.
ResumoMesa resumo_da_mesa(const std::string& arquivo)
{
    ResumoMesa r;
    r.arquivo = arquivo;

    Plater*       plater = wxGetApp().plater();
    PresetBundle* bundle = wxGetApp().preset_bundle;
    if (plater == nullptr || bundle == nullptr)
        return r;

    if (const auto* o = bundle->prints.get_edited_preset().config.option<ConfigOptionFloat>("layer_height"))
        r.altura_camada = o->value;
    if (const auto* o = bundle->project_config.option<ConfigOptionEnum<BedType>>("curr_bed_type"))
        r.mesa = bed_type_to_gcode_string(o->value);

    PartPlate* plate = plater->get_partplate_list().get_curr_plate();
    if (plate == nullptr || !plate->is_slice_result_valid() || plate->get_slice_result() == nullptr)
        return r;

    const auto& stats = plate->get_slice_result()->print_statistics;
    std::map<size_t, double> volumes;
    for (const auto* m : {&stats.model_volumes_per_extruder, &stats.support_volumes_per_extruder, &stats.wipe_tower_volumes_per_extruder})
        for (const auto& [id, v] : *m)
            volumes[id] += v;
    for (const auto& [id, v] : volumes) {
        if (v <= 0.)
            continue;
        double densidade = 1.24, preco_kg = 0.;
        if (id < bundle->filament_presets.size())
            if (const Preset* p = bundle->filaments.find_preset(bundle->filament_presets[id])) {
                if (const auto* o = p->config.option<ConfigOptionFloats>("filament_density"); o && !o->values.empty() && o->values.front() > 0.)
                    densidade = o->values.front();
                if (const auto* o = p->config.option<ConfigOptionFloats>("filament_cost"); o && !o->values.empty())
                    preco_kg = o->values.front();
            }
        const double g = v * densidade / 1000.;
        r.gramas += g;
        r.custo += g * preco_kg / 1000.;
    }
    // moeda da conta Filuna (gravada pelas telas quando a conta carrega); sem moeda = real. Moedas novas: símbolo do país.
    r.codigo_moeda = Filuna::moeda_da_conta();
    r.pais         = Filuna::pais_escolhido();
    r.moeda        = Filuna::simbolo_da_conta();
    const float t = stats.modes[static_cast<size_t>(PrintEstimatedStatistics::ETimeMode::Normal)].time;
    if (t > 0.f)
        r.tempo_s = static_cast<long long>(std::llround(t));
    return r;
}

struct Andamento
{
    std::mutex        m;
    int               etapa{PrintingStageCreate};
    int               pct{0};
    std::string       msg;
    int               rc{-1};
    std::atomic<bool> fim{false};
    std::atomic<bool> cancelar{false};
};

} // namespace

// 2.5.110: perfil sem "host de impressão" (Klipper/Moonraker, U1...) mas com a impressora conectada no Dispositivo:
// o Imprimir usa o endereço dela (antes o botão ficava apagado, sem explicação). Vazio = não há como usar.
std::string host_da_conectada()
{
    if (wxGetApp().preset_bundle == nullptr)
        return {};
    // 2.5.120 (plano seção 13.8): o print_host do perfil só vence a impressora conectada quando é de verdade — não o IP
    // de exemplo da Creality (172.23.209.71, perfis Hi e Ender-3 V3/V3 Plus 0.8) nem o de um perfil de sistema que o
    // cliente não editou. Antes o envio ia para o IP de exemplo e falhava por tempo.
    const auto&  colecao = wxGetApp().preset_bundle->printers;
    const Preset& perfil = colecao.get_edited_preset();
    const auto*   ph     = perfil.config.option<ConfigOptionString>("print_host");
    if (ph != nullptr && ::Slic3r::Filuna::Tela::print_host_vale(ph->value, perfil.is_system, colecao.current_is_dirty()))
        return {};
    DeviceManager* dev = wxGetApp().getDeviceManager();
    MachineObject* o   = dev != nullptr ? dev->get_selected_machine() : nullptr;
    // só a família Klipper/Moonraker (o envio usa a API do Moonraker); as outras marcas têm o próprio caminho
    static const std::set<std::string> moonraker{"moonraker", "snapmaker", "qidi", "crealityprint"};
    if (o == nullptr || !o->is_online() || o->get_dev_ip().empty() || moonraker.count(o->printer_agent_id) == 0)
        return {};
    return o->get_dev_ip();
}

bool agente_filuna()
{
    if (wxGetApp().preset_bundle == nullptr)
        return false;
    // Conectou pelo Filuna (agente da marca)? Então imprime pelas telas do Filuna, seja qual for a marca —
    // inclusive Bambu. Sem isso o cliente via a janela do Orca numa marca e a do Filuna na outra.
    return boost::starts_with(agente_ativo(), "filuna_");
}

bool agente_entrada_fixa() { return entrada_fixa(agente_ativo()); }

std::string filamento_id_do_tipo(const std::string& tipo, const std::string& marca)
{
    PresetBundle* bundle = wxGetApp().preset_bundle;
    if (bundle == nullptr || tipo.empty())
        return {};
    const Preset&     impressora = bundle->printers.get_edited_preset();
    const std::string da_impressora = impressora.vendor != nullptr ? boost::to_lower_copy(impressora.vendor->id) : std::string();
    // palavras da marca lida do carretel: a primeira é o fabricante ("elegoo"), as demais a linha ("pla+", "silk"…)
    std::vector<std::string> palavras;
    {
        std::string m = boost::to_lower_copy(marca);
        boost::split(palavras, m, boost::is_any_of(" \t_-/"), boost::token_compress_on);
        palavras.erase(std::remove_if(palavras.begin(), palavras.end(), [](const std::string& w) { return w.size() < 2; }), palavras.end());
    }
    std::string melhor;
    int         nota_melhor = -1;
    for (const Preset& f : bundle->filaments) {
        if (!f.is_compatible || f.filament_id.empty() || bundle->filaments.get_preset_base(f) != &f)
            continue;
        if (!boost::iequals(f.config.opt_string("filament_type", 0u), tipo))
            continue;
        const std::string nome = boost::to_lower_copy(f.name);
        int               nota = 0;
        if (!palavras.empty() && nome.find(palavras.front()) != std::string::npos) {
            nota += 100; // perfil da marca do filamento
            for (std::size_t k = 1; k < palavras.size(); ++k)
                if (nome.find(palavras[k]) != std::string::npos)
                    nota += 10; // e da mesma linha
        }
        if (!da_impressora.empty() && boost::starts_with(nome, da_impressora))
            nota += 5;
        if (boost::starts_with(nome, "generic"))
            nota += 2;
        if (nota > nota_melhor)
            nota_melhor = nota, melhor = f.filament_id;
    }
    return melhor;
}

void apos_fatiar(bool sucesso)
{
    if (g_imprimir_apos_fatiar == -2)
        return;
    const int mesa = g_imprimir_apos_fatiar;
    g_imprimir_apos_fatiar = -2;
    if (!sucesso) {
        avisar(Filuna::trw("Não consegui fatiar esta mesa. Veja o aviso no Preparar, corrija e toque em Imprimir de novo."), wxOK | wxICON_WARNING);
        return;
    }
    wxGetApp().CallAfter([mesa] {
        g_voltando_do_fatiamento = true;
        imprimir(mesa);
        g_voltando_do_fatiamento = false;
    });
}

void imprimir(int plate_idx)
{
    namespace fs = boost::filesystem;
    Plater*        plater = wxGetApp().plater();
    DeviceManager* dev    = wxGetApp().getDeviceManager();
    NetworkAgent*  net    = wxGetApp().getAgent();
    if (plater == nullptr || dev == nullptr || net == nullptr)
        return;

    const std::string agente = agente_ativo();
    MachineObject*    o      = dev->get_selected_machine();
    if (o == nullptr || o->printer_agent_id != agente) {
        avisar(Filuna::trw("Nenhuma impressora deste modelo está conectada.\n\nAbra a aba Dispositivo, clique na impressora e volte para imprimir."),
               wxOK | wxICON_WARNING);
        return;
    }
    if (!o->is_online()) {
        avisar(Filuna::trw_valores("A impressora {0} está desligada ou fora da rede.", {o->get_dev_name()}), wxOK | wxICON_WARNING);
        return;
    }
    if (o->is_in_printing()) {
        avisar(Filuna::trw_valores("A impressora {0} já está imprimindo.", {o->get_dev_name()}), wxOK | wxICON_WARNING);
        return;
    }

    // Conferência da mesa pela câmera (IA): se a última, de até 15 minutos atrás, viu a mesa ocupada, pergunta
    // antes de enviar. Vale para qualquer marca com câmera.
    {
        const json v = json::parse(Filuna::mesa(o->get_dev_id()), nullptr, false);
        if (v.is_object() && !v.value("livre", true) && (long long) std::time(nullptr) - v.value("em", 0LL) < 15 * 60) {
            MessageDialog dlg(wxGetApp().mainframe,
                              Filuna::trw_valores("A câmera mostrou a mesa ocupada: {0}.\n\nRetire as peças e limpe a mesa. Imprimir assim mesmo?", {v.value("motivo", std::string(Filuna::tr("há algo na mesa")))}),
                              Filuna::trw("Mesa ocupada"), wxYES_NO | wxICON_WARNING);
            if (dlg.ShowModal() != wxID_YES)
                return;
        }
    }

    // Perfil de outra impressora: troca sozinho para o da impressora escolhida e fatia de novo antes de mandar.
    // Se nem assim bater, pergunta (nunca trava quem já imprimia).
    bool perfil_trocado = false;
    {
        std::string perfil;
        if (perfil_de_outra_impressora(o, &perfil)) {
            FilunaDispositivos::fatiador_ajustar(o->get_dev_id());
            std::string agora;
            if (perfil_de_outra_impressora(o, &agora)) {
                MessageDialog dlg(wxGetApp().mainframe,
                                  Filuna::trw_valores("O perfil do Preparar ({0}) parece ser de outra impressora, não da {1}.\n\nO arquivo pode sair errado para ela. Imprimir assim mesmo?",
                                                      {agora, o->get_dev_name()}),
                                  Filuna::trw("Perfil de outra impressora"), wxYES_NO | wxNO_DEFAULT | wxICON_WARNING);
                if (dlg.ShowModal() != wxID_YES)
                    return;
            } else {
                perfil_trocado = agora != perfil;
                if (auto* nm = plater->get_notification_manager())
                    nm->push_notification(Filuna::tr_valores("Troquei o perfil para o da impressora {0} ({1}). O Filuna fatia de novo e manda imprimir.",
                                                             {o->get_dev_name(), agora}));
            }
        }
    }

    PartPlateList& mesas = plater->get_partplate_list();
    PartPlate*     mesa  = plate_idx >= 0 ? mesas.get_plate(plate_idx) : mesas.get_curr_plate();
    if (mesa == nullptr)
        mesa = mesas.get_curr_plate();
    if (mesa == nullptr || !mesa->is_slice_result_valid() || perfil_trocado) {
        // Mesa ainda não fatiada (ou perfil acabou de trocar): fatia e imprime sozinho quando terminar.
        // Uma vez só: se voltou do fatiamento e ainda não vale, explica em vez de fatiar sem fim.
        if (g_voltando_do_fatiamento || mesa == nullptr) {
            avisar(Filuna::trw("Não consegui fatiar esta mesa. Veja o aviso no Preparar, corrija e toque em Imprimir de novo."), wxOK | wxICON_WARNING);
            return;
        }
        if (mesa != mesas.get_curr_plate())
            plater->select_plate(mesa->get_index());
        g_imprimir_apos_fatiar = mesa->get_index();
        if (auto* nm = plater->get_notification_manager())
            nm->push_notification(Filuna::tr("Fatiando a mesa. Quando terminar, o Filuna manda imprimir."));
        plater->reslice();
        return;
    }
    const fs::path origem(mesa->get_tmp_gcode_path());
    boost::system::error_code ec;
    if (!fs::exists(origem, ec)) {
        FilunaManutencao::diagnostico("impressao", "G-code da mesa não encontrado", json{{"caminho", origem.string()}, {"agente", agente}});
        avisar(Filuna::trw("O G-code desta mesa não foi encontrado. Fatie de novo e tente outra vez."), wxOK | wxICON_ERROR);
        return;
    }

    const std::vector<Entrada>   es   = entradas_de(o);
    const std::vector<Filamento> fila = filamentos_da_mesa(mesa);
    const std::string            nome = nome_arquivo();

    // Anycubic (modo LAN): a impressora imprime o filamento N pela entrada N e não segue a escolha mandada junto.
    // Até 18/12/2026 a escolha ficava travada e o envio parava se a entrada N estivesse vazia (caso Caio, Kobra X com a
    // entrada 1 vazia). Agora o cliente escolhe a entrada e o Filuna grava a escolha no arquivo (troca T0, T1... pelas
    // entradas escolhidas, FilunaGcodeFerramentas), então a peça sai da entrada certa seja qual for o firmware.
    const bool fixa = entrada_fixa(agente) && !es.empty();

    // Primeira tela: conferir arquivo, tempo, peso, custo, mesa e para qual entrada vai cada filamento.
    std::vector<ItemFilamento> itens_fil;
    for (const Filamento& f : fila) {
        ItemFilamento it{f.indice, f.tipo, "#" + f.cor, 0.};
        // entrada N com o mesmo material e cor parecida continua sendo a sugerida (o que já funcionava); se não,
        // a de cor e material mais parecidos
        int mesma = -1;
        for (std::size_t q = 0; q < es.size(); ++q)
            if (es[q].global == f.indice)
                mesma = int(q);
        const bool mesma_serve = mesma >= 0 && (f.tipo.empty() || es[mesma].tipo.empty() || boost::iequals(f.tipo, es[mesma].tipo)) &&
                                 distancia(f.cor, es[mesma].cor) <= 3 * 60 * 60;
        it.sugerida = mesma_serve ? mesma : melhor_entrada(f, es);
        itens_fil.push_back(it);
    }
    std::vector<ItemEntrada> itens_ent;
    for (const Entrada& e : es)
        itens_ent.push_back({e.global, e.tipo, "#" + e.cor});

    const bool      mostra_timelapse = Filuna::Envio::agente_grava_timelapse(agente);
    JanelaConfirmar confirmar(wxGetApp().mainframe, wxString::FromUTF8(o->get_dev_name()), resumo_da_mesa(nome), itens_fil, itens_ent,
                              fixa, mostra_timelapse);
    const int resposta = confirmar.ShowModal();
    if (resposta != wxID_OK && resposta != wxID_APPLY)
        return;
    Escolha esc;
    esc.nivelar           = confirmar.nivelar();
    esc.entrada           = confirmar.entradas_escolhidas();
    const bool so_envio   = resposta == wxID_APPLY;
    wxGetApp().app_config->set("filuna_imprimir_nivelar", esc.nivelar ? "1" : "0");
    // 2.5.121: "Gravar timelapse" vem desmarcada; true só quando o cliente marca (e a marca sabe pedir).
    esc.timelapse = Filuna::Envio::pedir_timelapse(agente, confirmar.timelapse());
    if (mostra_timelapse)
        wxGetApp().app_config->set("filuna_imprimir_timelapse", confirmar.timelapse() ? "1" : "0");
    for (std::size_t k = 0; k < fila.size() && k < esc.entrada.size(); ++k) {
        const int s = esc.entrada[k];
        if (s < 0 || s >= int(es.size()))
            continue;
        if (!fila[k].tipo.empty() && !es[s].tipo.empty() && !boost::iequals(fila[k].tipo, es[s].tipo)) {
            MessageDialog dlg(wxGetApp().mainframe,
                              Filuna::trw_valores("O filamento {0} do projeto é {1}, mas a Entrada {2} da impressora tem {3}.\n\nImprimir assim mesmo?",
                                                  {std::to_string(fila[k].indice + 1), fila[k].tipo, std::to_string(es[s].global + 1), es[s].tipo}),
                              Filuna::trw("Material diferente"), wxYES_NO | wxICON_WARNING);
            if (dlg.ShowModal() != wxID_YES)
                return;
        }
    }

    // cópia com o nome que a impressora vai mostrar (o arquivo da mesa é temporário e tem nome interno)
    const fs::path pasta = fs::temp_directory_path(ec) / "filuna-envio";
    fs::create_directories(pasta, ec);
    const fs::path envio = pasta / nome;
    fs::copy_file(origem, envio, fs::copy_options::overwrite_existing, ec);
    if (ec) {
        FilunaManutencao::diagnostico("impressao", "não copiou o G-code para envio: " + ec.message(),
                                      json{{"de", origem.string()}, {"para", envio.string()}});
        avisar(Filuna::trw_valores("Não foi possível preparar o arquivo para envio: {0}", {ec.message()}), wxOK | wxICON_ERROR);
        return;
    }

    // posição = filamento do projeto; valor = entrada global; -1 = não usado nesta mesa
    json mapa = json::array();
    if (!es.empty() && !fila.empty()) {
        const std::size_t total = wxGetApp().preset_bundle->filament_presets.size();
        for (std::size_t i = 0; i < total; ++i)
            mapa.push_back(-1);
        for (std::size_t k = 0; k < fila.size() && k < esc.entrada.size(); ++k) {
            const int s = esc.entrada[k];
            if (s >= 0 && s < int(es.size()) && fila[k].indice < int(mapa.size()))
                mapa[fila[k].indice] = es[s].global;
        }
    }

    // Anycubic: grava a entrada escolhida no próprio arquivo e manda o mapa já na entrada (ferramenta = entrada).
    json mapa_envio = mapa;
    if (fixa && mapa.is_array()) {
        std::map<int, int>                  troca;
        std::vector<Filuna::PinturaEntrada> pinturas;
        bool                                muda = false;
        for (std::size_t k = 0; k < fila.size() && k < esc.entrada.size(); ++k) {
            const int s = esc.entrada[k];
            if (s < 0 || s >= int(es.size()))
                continue;
            troca[fila[k].indice] = es[s].global;
            pinturas.push_back({es[s].global, fila[k].tipo.empty() ? es[s].tipo : fila[k].tipo, fila[k].cor});
            muda = muda || es[s].global != fila[k].indice;
        }
        if (muda) {
            const fs::path trocado = pasta / ("t-" + nome);
            std::string    erro_t;
            int            n_trocas = 0;
            const bool     gravou   = Filuna::remapear_ferramentas(envio.string(), trocado.string(), troca, pinturas, erro_t, &n_trocas);
            if (gravou)
                fs::rename(trocado, envio, ec);
            if (!gravou || ec) {
                FilunaManutencao::diagnostico("impressao", "não gravou as entradas no G-code: " + (gravou ? ec.message() : erro_t),
                                              json{{"agente", agente}});
                avisar(Filuna::trw("Não foi possível gravar no arquivo as entradas escolhidas. Nada foi enviado. Tente de novo."), wxOK | wxICON_ERROR);
                fs::remove(trocado, ec);
                fs::remove(envio, ec);
                return;
            }
            // agora a ferramenta T já é a entrada: o mapa vai "entrada -> ela mesma"
            int maior = -1;
            for (const auto& te : troca)
                maior = std::max(maior, te.second);
            mapa_envio = json::array();
            for (int q = 0; q <= maior; ++q)
                mapa_envio.push_back(-1);
            for (const auto& te : troca)
                mapa_envio[te.second] = te.second;
            BOOST_LOG_TRIVIAL(info) << "Filuna: entradas gravadas no G-code (" << n_trocas << " trocas de ferramenta), mapa " << mapa_envio.dump();
        }
    }

    PrintParams p;
    p.dev_id                      = o->get_dev_id();
    p.dev_ip                      = o->get_dev_ip();
    p.dev_name                    = o->get_dev_name();
    p.password                    = o->get_access_code();
    p.connection_type             = "lan";
    p.filename                    = envio.string();
    p.project_name                = envio.stem().string();
    p.task_name                   = p.project_name;
    p.plate_index                 = 1;
    p.ams_mapping                 = mapa_envio.empty() ? std::string() : mapa_envio.dump();
    p.use_ssl_for_ftp             = false;
    p.use_ssl_for_mqtt            = false;
    p.task_bed_leveling           = esc.nivelar;
    p.task_flow_cali              = false;
    p.task_vibration_cali         = false;
    p.task_layer_inspect          = false;
    p.task_record_timelapse       = esc.timelapse; // false, a não ser que o cliente marque
    p.task_timelapse_use_internal = false;
    p.task_use_ams                = !mapa_envio.empty();
    p.task_ext_change_assist      = false;
    p.try_emmc_print              = false;

    auto and_ = std::make_shared<Andamento>();
    std::thread tarefa([and_, p, net, so_envio]() {
        auto atualiza = [and_](int etapa, int codigo, std::string msg) {
            std::lock_guard<std::mutex> l(and_->m);
            and_->etapa = etapa;
            if (etapa == PrintingStageUpload)
                and_->pct = codigo;
            if (etapa == PrintingStageERROR && !msg.empty())
                and_->msg = msg;
        };
        auto cancelou = [and_]() { return and_->cancelar.load(); };
        int  rc       = -1;
        try {
            rc = so_envio ? net->start_send_gcode_to_sdcard(p, atualiza, cancelou, nullptr) : net->start_local_print(p, atualiza, cancelou);
        } catch (const std::exception& e) {
            std::lock_guard<std::mutex> l(and_->m);
            and_->msg = e.what();
        } catch (...) {
            std::lock_guard<std::mutex> l(and_->m);
            and_->msg = "erro inesperado no envio";
        }
        {
            std::lock_guard<std::mutex> l(and_->m);
            and_->rc = rc;
        }
        and_->fim = true;
    });

    // A janela do Filuna: os passos à esquerda, a impressora desenhada à direita com o bico e a mesa esquentando.
    auto* jenvio = new JanelaEnvio(wxGetApp().mainframe, o->get_dev_id(), wxString::FromUTF8(o->get_dev_name()),
                                   wxString::FromUTF8(nome));
    jenvio->Show();
    jenvio->passo(JanelaEnvio::Passo::PREPARANDO);
    {
        int ultimo = -2;
        while (!and_->fim) {
            wxMilliSleep(60);
            wxYield(); // a janela precisa continuar desenhando e respondendo ao cliente
            int etapa, pct;
            {
                std::lock_guard<std::mutex> l(and_->m);
                etapa = and_->etapa, pct = and_->pct;
            }
            if (etapa == PrintingStageUpload)
                jenvio->passo(JanelaEnvio::Passo::ENVIANDO, std::max(0, std::min(pct, 99)));
            else if (etapa == PrintingStageSending && ultimo != etapa)
                jenvio->passo(JanelaEnvio::Passo::FALANDO);
            else if (ultimo != etapa)
                jenvio->passo(JanelaEnvio::Passo::PREPARANDO);
            ultimo = etapa;
            if (jenvio->cancelou())
                and_->cancelar = true;
        }
    }
    tarefa.join();
    jenvio->passo(JanelaEnvio::Passo::CONFERINDO);
    fs::remove(envio, ec);

    int         rc;
    std::string msg;
    {
        std::lock_guard<std::mutex> l(and_->m);
        rc = and_->rc, msg = and_->msg;
    }
    if (rc == BAMBU_NETWORK_SUCCESS) {
        envio_marcar(o->get_dev_id(), o->get_dev_ip(), p.task_name.empty() ? nome : p.task_name); // origem: IA, site ou o botão
        // Estoque com baixa automática (18/12/2026): esta janela do Filuna não registrava o envio (só a janela de
        // envio do Orca registrava), então nenhum trabalho abria e a baixa no fim da impressão nunca acontecia.
        // Filamento do projeto -> entrada 1.. (a mesma conta da tela Dispositivo: entrada global + 1).
        if (!so_envio) {
            std::map<int, int> entradas;
            for (std::size_t i = 0; i < mapa.size(); ++i)
                if (mapa[i].is_number_integer() && mapa[i].get<int>() >= 0)
                    entradas[int(i)] = mapa[i].get<int>() + 1;
            const std::string dev = o->get_dev_id();
            wxGetApp().CallAfter([dev, entradas] { filuna_estoque_envio(dev, entradas); });
        }
        if (!so_envio)
#ifdef _WIN32
            analise_comecar(o->get_dev_id(), boost::nowide::narrow(origem.wstring()), nome, o->get_dev_name());
#else
            analise_comecar(o->get_dev_id(), origem.string(), nome, o->get_dev_name());
#endif
        BOOST_LOG_TRIVIAL(info) << "FilunaImpressao: " << (so_envio ? "arquivo enviado" : "impressão pedida") << " agente=" << agente
                                << " arquivo=" << nome << " mapa=" << p.ams_mapping;
        jenvio->passo(so_envio ? JanelaEnvio::Passo::CONFERINDO : JanelaEnvio::Passo::AQUECENDO);
        jenvio->concluir(true, Filuna::trw(so_envio ? "O arquivo está na impressora." : std::string()));
        return;
    }
    if (and_->cancelar) {
        jenvio->concluir(false, Filuna::trw("Envio cancelado por você."));
        return;
    }
    FilunaManutencao::diagnostico("impressao", msg.empty() ? "falha ao enviar/imprimir (código " + std::to_string(rc) + ")" : msg,
                                  json{{"agente", agente}, {"codigo", rc}, {"so_envio", so_envio}, {"arquivo", nome},
                                       {"mapa", p.ams_mapping}, {"ip", p.dev_ip}});
    jenvio->concluir(false, Filuna::trw_valores("Não foi possível {0}. {1}\nO erro foi enviado ao suporte da Filuna.", {std::string(so_envio ? Filuna::tr("enviar o arquivo") : Filuna::tr("iniciar a impressão")), (msg.empty() ? Filuna::tr("Código ") + std::to_string(rc) : msg)}));
}

// ============================================================================================================
// Filuna Farm: o Slicer imprime as mesas da fila do site (docs/farm.md e docs/farm-wizard.md do site).
// A cada 20 s pede a fila; a primeira mesa liberada (pode_iniciar) da impressora conectada aqui é baixada,
// fatiada com os perfis da impressora (o próprio programa sem tela, como o site faz) e enviada para imprimir.
// O andamento volta para o site (fatiado, enviado, imprimindo, concluído ou falhou), que dá a baixa no estoque e
// pede a mesa limpa antes da próxima. Pausar, retomar e cancelar pedidos no site/app chegam por /comandos.
// ============================================================================================================
namespace {
namespace fsf = boost::filesystem;
// API do Slicer no site; segue FILUNA_SITE_TESTE (só localhost ou *.filuna3d.com) para a homologação no servidor de teste
std::string farm_api() { return filuna_site_base() + "/api/slicer/v1"; }

// Caminhos em UTF-8 nos argumentos (pasta do usuário com acento no Windows não pode quebrar o fatiamento)
std::string utf8_de(const fsf::path& p)
{
#ifdef _WIN32
    return boost::nowide::narrow(p.wstring());
#else
    return p.string();
#endif
}
fsf::path caminho_de(const std::string& utf8)
{
#ifdef _WIN32
    return fsf::path(boost::nowide::widen(utf8));
#else
    return fsf::path(utf8);
#endif
}

struct FarmResp
{
    unsigned    status{0};
    json        corpo;
    std::string erro;
};

int inteiro(const json& j, const char* k, int padrao)
{
    if (!j.is_object() || !j.contains(k))
        return padrao;
    const json& v = j[k];
    return v.is_number() ? int(v.get<double>()) : padrao;
}

std::string texto_de(const json& j, const char* k, const std::string& padrao = std::string())
{
    return j.is_object() && j.contains(k) && j[k].is_string() ? j[k].get<std::string>() : padrao;
}

FarmResp farm_http(const std::string& metodo, const std::string& rota, const json& corpo, const std::string& token,
                   const fsf::path& salvar = fsf::path())
{
    FarmResp    r;
    std::string texto;
    Http        http = metodo == "POST" ? Http::post(farm_api() + rota) : Http::get(farm_api() + rota);
    http.tls_verify(true);
    http.timeout_connect(15);
    http.timeout_max(salvar.empty() ? 60 : 1800);
    http.header("Authorization", "Bearer " + token);
    if (metodo == "POST") {
        http.header("Content-Type", "application/json");
        http.set_post_body(corpo.dump());
    }
    http.on_complete([&](std::string b, unsigned st) { texto = std::move(b), r.status = st; })
        .on_error([&](std::string b, std::string e, unsigned st) { texto = std::move(b), r.status = st, r.erro = e.empty() ? "HTTP " + std::to_string(st) : e; })
        .perform_sync();
    if (!salvar.empty() && r.status == 200) {
        fsf::ofstream o(salvar, std::ios::binary | std::ios::trunc);
        o.write(texto.data(), std::streamsize(texto.size()));
        if (!o.good())
            r.status = 0, r.erro = "não gravou o arquivo da mesa";
        return r;
    }
    r.corpo = json::parse(texto, nullptr, false);
    if (r.status != 200 && r.erro.empty())
        r.erro = r.corpo.is_object() ? r.corpo.value("erro", std::string("HTTP ") + std::to_string(r.status)) : "HTTP " + std::to_string(r.status);
    return r;
}

// Roda uma função na linha da janela e espera o resultado (com limite, para não travar ao fechar o programa).
template<class T> bool na_janela(std::function<T()> fn, T& saida, int segundos = 20)
{
    auto prom = std::make_shared<std::promise<T>>();
    auto fut  = prom->get_future();
    wxGetApp().CallAfter([fn, prom] {
        try {
            prom->set_value(fn());
        } catch (...) {
            try { prom->set_exception(std::current_exception()); } catch (...) {}
        }
    });
    if (fut.wait_for(std::chrono::seconds(segundos)) != std::future_status::ready)
        return false;
    try {
        saida = fut.get();
        return true;
    } catch (...) {
        return false;
    }
}

// Impressora que a Farm pode usar: a selecionada no programa ou uma das acompanhadas ao vivo (FilunaAoVivo), cada
// uma pela própria conexão.
struct FarmMaquina
{
    bool        ok{false};
    bool        ao_vivo{false}; // true = acompanhada em segundo plano (não é a selecionada no programa)
    std::string dev_id, ref, agente, status, erro, ip;
    bool        online{false}, imprimindo{false}, pausada{false};
    int         progresso{0}, resta_s{0};
    json        cores = json::array();
};

FarmMaquina farm_maquina()
{
    FarmMaquina m;
    DeviceManager* dev = wxGetApp().getDeviceManager();
    MachineObject* o   = dev != nullptr ? dev->get_selected_machine() : nullptr;
    if (o == nullptr)
        return m;
    m.ok         = true;
    m.dev_id     = o->get_dev_id();
    m.ref        = wxGetApp().app_config->get("filuna_dispositivo_" + m.dev_id);
    m.agente     = o->printer_agent_id;
    m.ip         = o->get_dev_ip();
    m.status     = o->print_status;
    m.online     = o->is_online();
    m.imprimindo = o->is_in_printing();
    m.pausada    = o->is_in_printing_pause();
    m.progresso  = o->mc_print_percent;
    m.resta_s    = o->mc_left_time;
    for (const Entrada& e : entradas_de(o))
        m.cores.push_back({{"global", e.global}, {"tipo", e.tipo}, {"cor", e.cor}});
    return m;
}

// Impressoras ao vivo para a Farm: a selecionada (como antes) e as acompanhadas em segundo plano. Linha da tela.
std::vector<FarmMaquina> farm_maquinas()
{
    std::vector<FarmMaquina> v;
    FarmMaquina              sel = farm_maquina();
    if (sel.ok)
        v.push_back(sel);
    for (const FilunaAoVivo::Ligada& l : FilunaAoVivo::ligadas()) {
        if (sel.ok && l.dev_id == sel.dev_id)
            continue;
        FarmMaquina m;
        const json& p     = l.relatorio;
        const std::string gs = p.value("gcode_state", std::string());
        m.ok         = true;
        m.ao_vivo    = true;
        m.dev_id     = l.dev_id;
        m.ref        = wxGetApp().app_config->get("filuna_dispositivo_" + l.dev_id);
        m.agente     = l.agente;
        m.ip         = FilunaAoVivo::ip_de(l.dev_id);
        m.status     = gs;
        m.online     = true;
        m.imprimindo = gs == "RUNNING" || gs == "PREPARE" || gs == "SLICING" || gs == "PAUSE";
        m.pausada    = gs == "PAUSE";
        m.progresso  = p.contains("mc_percent") && p["mc_percent"].is_number() ? p["mc_percent"].get<int>() : 0;
        m.resta_s    = p.contains("mc_remaining_time") && p["mc_remaining_time"].is_number() ? p["mc_remaining_time"].get<int>() * 60 : 0;
        if (p.contains("ams") && p["ams"].is_object() && p["ams"].contains("ams") && p["ams"]["ams"].is_array())
            for (const auto& u : p["ams"]["ams"]) {
                if (!u.is_object() || !u.contains("tray") || !u["tray"].is_array())
                    continue;
                int a = 0;
                try {
                    a = u.contains("id") ? (u["id"].is_string() ? std::stoi(u["id"].get<std::string>()) : u["id"].get<int>()) : 0;
                } catch (...) {
                    continue;
                }
                if (a < 0)
                    a = 0; // caixa interna da Kobra X (id -1): mesmas entradas que o envio usa
                for (const auto& t : u["tray"]) {
                    if (!t.is_object())
                        continue;
                    const std::string cor = t.value("tray_color", std::string()), tipo = t.value("tray_type", std::string());
                    if (cor.empty() && tipo.empty())
                        continue; // entrada vazia
                    int sl = 0;
                    try {
                        sl = t.contains("id") ? (t["id"].is_string() ? std::stoi(t["id"].get<std::string>()) : t["id"].get<int>()) : 0;
                    } catch (...) {
                        continue;
                    }
                    m.cores.push_back({{"global", a * 4 + sl}, {"tipo", tipo}, {"cor", so_rgb(cor)}});
                }
            }
        v.push_back(m);
    }
    return v;
}

// Perfis da impressora, do processo e do filamento para o fatiamento sem tela (arquivos JSON completos, sem herança).
struct FarmPerfis
{
    bool        ok{false};
    std::string erro, maquina, processo, filamento, agente;
    double      altura{0.2};
    PrintParams base;
};

bool gravar_perfil(const DynamicPrintConfig& cfg, const std::string& tipo, const std::string& nome, const fsf::path& arq)
{
    std::ostringstream os;
    cfg.save_to_json(os, nome, "User", SLIC3R_VERSION);
    json j = json::parse(os.str(), nullptr, false);
    if (!j.is_object())
        return false;
    j["type"] = tipo, j["from"] = "User", j["inherits"] = "", j["name"] = nome;
    fsf::ofstream o(arq, std::ios::binary | std::ios::trunc);
    o << j.dump();
    return o.good();
}

// Perfil de filamento do material para a impressora: entre os compatíveis, o do tipo pedido (PLA, PETG...),
// preferindo o mesmo filament_id que o programa escolheria, depois o de sistema, o "Basic" da marca e o genérico.
// Antes só valia o filament_id da impressora da Preparação, e a P2S ficava sem PETG quando a Preparação era outra.
const Preset* filamento_do_material(const std::string& material, const std::function<bool(const Preset&)>& compativel)
{
    PresetBundle* b = wxGetApp().preset_bundle;
    if (b == nullptr || material.empty())
        return nullptr;
    const std::string fid = filamento_id_do_tipo(material);
    const Preset*     melhor = nullptr;
    int               nota   = -1;
    for (const Preset& f : b->filaments) {
        if (!f.is_visible || !compativel(f))
            continue;
        const auto* tipo = f.config.option<ConfigOptionStrings>("filament_type");
        const bool  mesmo_id = !fid.empty() && f.filament_id == fid;
        if (!mesmo_id && (tipo == nullptr || tipo->values.empty() || !boost::iequals(tipo->values.front(), material)))
            continue;
        const int n = (mesmo_id ? 100 : 0) + (f.is_system ? 20 : 0) + (f.name.find("Basic") != std::string::npos ? 6 : 0) +
                      (boost::istarts_with(f.name, "Generic") ? 5 : 0) + (f.name.find("Support") != std::string::npos ? -30 : 0);
        if (n > nota)
            nota = n, melhor = &f;
    }
    return melhor;
}

// Quantos filamentos o projeto 3MF usa (Metadata/project_settings.config). A Farm imprime a mesa numa cor só: o
// filamento dela vai em todos, senão o fatiador sem tela mistura o da Farm (PETG) com os do projeto (PLA) e recusa
// pela diferença de temperatura (código -62).
int filamentos_do_3mf(const fsf::path& arquivo)
{
    mz_zip_archive zip;
    mz_zip_zero_struct(&zip);
    if (!open_zip_reader(&zip, utf8_de(arquivo)))
        return 0;
    int        n   = 0;
    const int  idx = mz_zip_reader_locate_file(&zip, "Metadata/project_settings.config", nullptr, 0);
    size_t     tam = 0;
    void*      p   = idx >= 0 ? mz_zip_reader_extract_to_heap(&zip, mz_uint(idx), &tam, 0) : nullptr;
    if (p != nullptr) {
        const json j = json::parse(std::string(static_cast<const char*>(p), tam), nullptr, false);
        for (const char* k : {"filament_settings_id", "filament_type", "filament_colour"})
            if (j.is_object() && j.contains(k) && j[k].is_array())
                n = std::max(n, int(j[k].size()));
        mz_free(p);
    }
    close_zip_reader(&zip);
    return std::min(n, 32);
}

FarmPerfis farm_perfis(const std::string& material, const fsf::path& pasta)
{
    FarmPerfis      r;
    PresetBundle*   b   = wxGetApp().preset_bundle;
    DeviceManager*  dev = wxGetApp().getDeviceManager();
    MachineObject*  o   = dev != nullptr ? dev->get_selected_machine() : nullptr;
    if (b == nullptr || o == nullptr) {
        r.erro = "sem impressora conectada";
        return r;
    }
    r.agente = agente_ativo();
    if (o->printer_agent_id != r.agente) {
        r.erro = "a impressora escolhida na Preparação não é a conectada";
        return r;
    }
    const Preset* fil = filamento_do_material(material, [](const Preset& f) { return f.is_compatible; });
    if (fil == nullptr) {
        r.erro = "não há perfil de " + material + " para esta impressora";
        return r;
    }
    r.maquina   = utf8_de(pasta / "maquina.json");
    r.processo  = utf8_de(pasta / "processo.json");
    r.filamento = utf8_de(pasta / "filamento.json");
    r.altura    = b->prints.get_edited_preset().config.opt_float("layer_height");
    if (!gravar_perfil(b->printers.get_edited_preset().config, "machine", "Filuna Farm maquina", pasta / "maquina.json") ||
        !gravar_perfil(b->prints.get_edited_preset().config, "process", "Filuna Farm processo", pasta / "processo.json") ||
        !gravar_perfil(fil->config, "filament", "Filuna Farm " + material, pasta / "filamento.json")) {
        r.erro = "não gravou os perfis para o fatiamento";
        return r;
    }
    r.base.dev_id          = o->get_dev_id();
    r.base.dev_ip          = o->get_dev_ip();
    r.base.dev_name        = o->get_dev_name();
    r.base.password        = o->get_access_code();
    r.base.connection_type = "lan";
    r.ok                   = true;
    return r;
}

// Perfis para uma impressora ao vivo que não é a da Preparação: o perfil de sistema do modelo dela, com processo e
// filamento compatíveis (sem trocar a impressora escolhida na Preparação). Linha da tela.
// O bico de cada extrusora do perfil não é igual (perfil de cabeças com bicos diferentes)
static bool perfil_bicos_misturados(const Preset& p)
{
    const auto* d = p.config.option<ConfigOptionFloats>("nozzle_diameter");
    if (d == nullptr)
        return false;
    for (double v : d->values)
        if (std::abs(v - d->values.front()) > 1e-6)
            return true;
    return false;
}

// Perfil de fábrica do modelo (pelo nome do modelo ou pelo código): o de bico 0,4 com todos os bicos iguais primeiro
static const Preset* farm_perfil_do_modelo(PresetBundle& b, const std::string& modelo)
{
    if (modelo.empty())
        return nullptr;
    const Preset* melhor = nullptr;
    int           nota   = -1;
    for (const Preset& x : b.printers) {
        if (!x.is_system || !x.config.has("printer_model"))
            continue;
        if (x.config.opt_string("printer_model") != modelo && const_cast<Preset&>(x).get_printer_type(&b) != modelo)
            continue;
        const auto* d = x.config.option<ConfigOptionFloats>("nozzle_diameter");
        const bool  b04 = d != nullptr && !d->values.empty() && std::abs(d->values.front() - 0.4) < 1e-6;
        const int   n   = (b04 ? 2 : 0) + (perfil_bicos_misturados(x) ? 0 : 1);
        if (n > nota)
            nota = n, melhor = &x;
    }
    return melhor;
}

FarmPerfis farm_perfis_ao_vivo(const std::string& material, const fsf::path& pasta, const FarmMaquina& m)
{
    FarmPerfis     r;
    PresetBundle*  b   = wxGetApp().preset_bundle;
    DeviceManager* dev = wxGetApp().getDeviceManager();
    MachineObject* o   = dev != nullptr ? dev->get_local_machine(m.dev_id) : nullptr;
    if (b == nullptr || o == nullptr) {
        r.erro = "a impressora não está na lista do programa";
        return r;
    }
    // 2.5.110: Klipper/Moonraker e outras marcas não dizem o modelo — o objeto guarda o modelo do perfil que estava aberto
    // na hora de conectar (a Ender-3 V3 KE fatiava como Snapmaker U1 e a mesa falhava). Para essas, vale o modelo do
    // cadastro da impressora; a Bambu continua pelo modelo que ela mesma informa.
    const Preset* pr = nullptr;
    if (o->printer_agent_id.rfind("filuna_bambu", 0) != 0 && o->printer_agent_id != "bbl") {
        std::string modelo_cad;
        const std::string cad = FilunaDispositivos::cadastro_de(o->get_dev_id());
        if (!cad.empty())
            try {
                for (const auto& imp : filuna_db().impressoras())
                    if (imp.id == cad)
                        modelo_cad = imp.modelo;
            } catch (const std::exception&) {}
        if (!modelo_cad.empty())
            pr = farm_perfil_do_modelo(*b, modelo_cad);
    }
    if (pr == nullptr)
        pr = get_printer_preset(o);
    // perfil com bicos misturados (ex.: "Snapmaker U1 (0.4+0.6 nozzle)") não fatia a mesa: troca pelo de bico 0,4
    if (pr != nullptr && pr->config.has("printer_model"))
        if (const Preset* simples = farm_perfil_do_modelo(*b, pr->config.opt_string("printer_model")); simples != nullptr && perfil_bicos_misturados(*pr))
            pr = simples;
    if (pr == nullptr)
        pr = farm_perfil_do_modelo(*b, o->printer_type);
    if (pr == nullptr) {
        r.erro = "não há perfil instalado para o modelo desta impressora (" + o->printer_type + ")";
        return r;
    }
    BOOST_LOG_TRIVIAL(info) << "Filuna Farm: perfis de " << m.dev_id << " (" << o->get_dev_name() << ", tipo " << o->printer_type << " / "
                            << o->get_show_printer_type() << ") -> " << pr->name;
    const PresetWithVendorProfile pv = b->printers.get_preset_with_vendor_profile(*pr);
    const Preset*                 proc = nullptr;
    double                        dif  = 1e9;
    for (const Preset& x : b->prints) {
        if (!x.is_system || !is_compatible_with_printer(b->prints.get_preset_with_vendor_profile(x), pv))
            continue;
        const double d = std::abs(x.config.opt_float("layer_height") - 0.2) + (x.name.find("Standard") != std::string::npos ? 0 : 0.001);
        if (d < dif)
            dif = d, proc = &x;
    }
    const Preset* fil = filamento_do_material(material, [b, &pv](const Preset& f) {
        return f.is_system && is_compatible_with_printer(b->filaments.get_preset_with_vendor_profile(f), pv);
    });
    if (proc == nullptr || fil == nullptr) {
        r.erro = proc == nullptr ? "não há perfil de impressão para " + pr->name : "não há perfil de " + material + " para " + pr->name;
        return r;
    }
    r.agente    = m.agente;
    r.maquina   = utf8_de(pasta / "maquina.json");
    r.processo  = utf8_de(pasta / "processo.json");
    r.filamento = utf8_de(pasta / "filamento.json");
    r.altura    = proc->config.opt_float("layer_height");
    if (!gravar_perfil(pr->config, "machine", "Filuna Farm maquina", pasta / "maquina.json") ||
        !gravar_perfil(proc->config, "process", "Filuna Farm processo", pasta / "processo.json") ||
        !gravar_perfil(fil->config, "filament", "Filuna Farm " + material, pasta / "filamento.json")) {
        r.erro = "não gravou os perfis para o fatiamento";
        return r;
    }
    r.base.dev_id          = o->get_dev_id();
    r.base.dev_ip          = o->get_dev_ip();
    r.base.dev_name        = o->get_dev_name();
    r.base.password        = o->get_access_code();
    r.base.connection_type = "lan";
    r.ok                   = true;
    return r;
}

// Roda um programa e espera (sem janela). O fatiamento sem tela é o próprio Filuna Slicer; a análise do arquivo é o
// Python que vem com ele (python/python.exe), com o mesmo farm_arquivos.py do site.
int rodar_programa(const std::string& exe, const std::vector<std::string>& args, int limite_s)
{
#ifdef _WIN32
    std::wstring linha = L"\"" + boost::nowide::widen(exe) + L"\"";
    for (const std::string& a : args)
        linha += L" \"" + boost::nowide::widen(a) + L"\"";
    STARTUPINFOW        si{};
    PROCESS_INFORMATION pi{};
    si.cb = sizeof(si);
    std::vector<wchar_t> buf(linha.begin(), linha.end());
    buf.push_back(0);
    if (!::CreateProcessW(nullptr, buf.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW | BELOW_NORMAL_PRIORITY_CLASS, nullptr, nullptr, &si, &pi))
        return -1;
    const DWORD w = ::WaitForSingleObject(pi.hProcess, DWORD(limite_s) * 1000u);
    DWORD       codigo = 1;
    if (w == WAIT_TIMEOUT)
        ::TerminateProcess(pi.hProcess, 2), codigo = 2;
    else
        ::GetExitCodeProcess(pi.hProcess, &codigo);
    ::CloseHandle(pi.hThread);
    ::CloseHandle(pi.hProcess);
    return int(codigo);
#else
    std::string linha = "\"" + exe + "\"";
    for (const std::string& a : args)
        linha += " \"" + a + "\"";
    (void) limite_s;
    return std::system(linha.c_str());
#endif
}

std::string exe_do_programa() { return std::string(wxStandardPaths::Get().GetExecutablePath().ToUTF8().data()); }

int rodar_fatiamento(const std::vector<std::string>& args, int limite_s) { return rodar_programa(exe_do_programa(), args, limite_s); }

std::string python_do_programa()
{
    const fsf::path pasta = fsf::path(exe_do_programa()).parent_path();
    boost::system::error_code ec;
    for (const fsf::path& p : {pasta / "python" / "python.exe", pasta / "python" / "bin" / "python3"})
        if (fsf::exists(p, ec))
            return p.string();
    return "python3";
}

fsf::path pasta_farm_py()
{
    // páginas atualizadas pelo servidor (recurso "telas") valem sobre as do instalador, como nas telas Filuna
    const fsf::path base = fsf::path(resources_dir()) / "web" / "filuna" / "farm-py";
    return base;
}

struct FarmAtivo // a mesa da Farm que esta impressora está fazendo (sobrevive a fechar e abrir o programa)
{
    std::string id, dev_id;
    long long   desde{0};
    double      gramas{0};
    int         posicao{1};
    bool        viu_imprimindo{false};
};

std::atomic<bool> g_farm_iniciada{false};
std::atomic<bool> g_farm_agora{false};
std::atomic<bool> g_farm_destravar{false}; // suporte remoto: esquecer as mesas em andamento   // projeto salvo agora: a volta não espera os 20 s
std::mutex        g_farm_indice_trava;

fsf::path farm_indice() { return fsf::path(data_dir()) / "filuna" / "farm" / "locais.json"; }

json farm_indice_ler()
{
    fsf::ifstream i(farm_indice(), std::ios::binary);
    const json    j = json::parse(std::string(std::istreambuf_iterator<char>(i), std::istreambuf_iterator<char>()), nullptr, false);
    return j.is_object() ? j : json::object();
}

std::string farm_arquivo_local(const std::string& tid)
{
    std::lock_guard<std::mutex> g(g_farm_indice_trava);
    const json j = farm_indice_ler();
    return j.contains(tid) && j[tid].is_string() ? j[tid].get<std::string>() : std::string();
}
std::atomic<int>  g_farm_qtd{0};          // impressoras vistas na última volta da Farm
std::atomic<bool> g_farm_escondida{false}; // janela escondida perto do relógio (Modo Farm)
std::map<std::string, long long> g_farm_recusadas; // mesa -> quando foi recusada (tenta de novo depois de 10 min)
std::string       g_farm_ultimo_aviso;

void farm_avisar(const std::string& texto)
{
    if (texto == g_farm_ultimo_aviso)
        return;
    g_farm_ultimo_aviso = texto;
    BOOST_LOG_TRIVIAL(warning) << "Filuna Farm: " << texto;
    wxGetApp().CallAfter([texto] {
        if (Plater* pl = wxGetApp().plater())
            if (auto* nm = pl->get_notification_manager())
                nm->push_notification("Farm: " + Filuna::tr(texto));
        // Modo Farm: com a janela escondida, o aviso aparece no canto da tela (notificação do Windows)
        if (wxGetApp().mainframe != nullptr && !wxGetApp().mainframe->IsShown()) {
            wxNotificationMessage aviso(Filuna::trw("Filuna Farm"), wxString::FromUTF8(Filuna::tr(texto)), wxGetApp().mainframe);
            aviso.Show(wxNotificationMessage::Timeout_Auto);
        }
    });
}

using FarmAtivos = std::map<std::string, FarmAtivo>; // impressora (dev_id) -> mesa que ela está fazendo

json farm_ativo_json(const FarmAtivo& a)
{
    return {{"id", a.id}, {"dev_id", a.dev_id}, {"desde", a.desde}, {"gramas", a.gramas}, {"posicao", a.posicao}, {"viu", a.viu_imprimindo}};
}

FarmAtivo farm_ativo_de(const json& j)
{
    FarmAtivo a;
    if (j.is_object()) {
        a.id = j.value("id", std::string()), a.dev_id = j.value("dev_id", std::string()), a.desde = j.value("desde", 0LL);
        a.gramas = j.value("gramas", 0.0), a.posicao = j.value("posicao", 1), a.viu_imprimindo = j.value("viu", false);
    }
    return a;
}

void farm_gravar_ativos(const FarmAtivos& as)
{
    json j = json::object();
    for (const auto& [dev, a] : as)
        if (!a.id.empty())
            j[dev] = farm_ativo_json(a);
    wxGetApp().CallAfter([t = j.empty() ? std::string() : j.dump()] {
        wxGetApp().app_config->set("filuna_farm_ativos", t);
        wxGetApp().app_config->set("filuna_farm_ativo", ""); // formato antigo (uma impressora só)
    });
}

// Lê as mesas em andamento; aceita o formato antigo, de uma mesa só ("filuna_farm_ativo").
FarmAtivos farm_ler_ativos(const std::string& novo, const std::string& antigo)
{
    FarmAtivos as;
    const json j = json::parse(novo, nullptr, false);
    if (j.is_object())
        for (auto it = j.begin(); it != j.end(); ++it) {
            FarmAtivo a = farm_ativo_de(it.value());
            if (!a.id.empty())
                as[a.dev_id.empty() ? it.key() : a.dev_id] = a;
        }
    const FarmAtivo velho = farm_ativo_de(json::parse(antigo, nullptr, false));
    if (!velho.id.empty() && !velho.dev_id.empty() && !as.count(velho.dev_id))
        as[velho.dev_id] = velho;
    return as;
}

// Mesma regra do site (farm_plano.cor_perto): cores "iguais" a até 60 de distância RGB.
bool cor_perto(std::string a, std::string b)
{
    auto rgb = [](std::string h, int& r, int& g, int& bl) {
        if (!h.empty() && h[0] == '#')
            h = h.substr(1);
        if (h.size() < 6)
            return false;
        try {
            r = std::stoi(h.substr(0, 2), nullptr, 16), g = std::stoi(h.substr(2, 2), nullptr, 16), bl = std::stoi(h.substr(4, 2), nullptr, 16);
        } catch (...) {
            return false;
        }
        return true;
    };
    int r1, g1, b1, r2, g2, b2;
    if (!rgb(a, r1, g1, b1) || !rgb(b, r2, g2, b2))
        return false;
    return std::sqrt(double((r1 - r2) * (r1 - r2) + (g1 - g2) * (g1 - g2) + (b1 - b2) * (b1 - b2))) <= 60.0;
}

// A posição que vem do site conta todas as entradas do sistema de cores, as vazias também (a lista do Dispositivo:
// unidade × 4 + espaço, de 1 em diante). m.cores só tem as ocupadas: procura pelo número global, não pela ordem.
// Antes a A4 de uma impressora com A2 e A3 vazias virava "a mesa pede a entrada 4, e a impressora tem 2".
const json* entrada_da_posicao(const FarmMaquina& m, int posicao)
{
    for (const json& e : m.cores)
        if (e.value("global", -1) == posicao - 1)
            return &e;
    return nullptr;
}

// Conferência antes de imprimir uma mesa que veio do site/app: a impressora conectada tem, na entrada indicada, o
// material e a cor da mesa? Vazio = pode imprimir; senão, o motivo (a mesa não é enviada).
std::string farm_conferir(const json& t, const FarmMaquina& m)
{
    const std::string material = texto_de(t, "material"), cor = texto_de(t, "cor"), cor_nome = texto_de(t, "cor_nome");
    const int         posicao  = std::max(1, inteiro(t, "posicao", 1));
    if (m.cores.empty())
        return {}; // impressora sem sistema de cores: usa o filamento que está nela (o site já conferiu pela telemetria)
    const json* achada = entrada_da_posicao(m, posicao);
    if (achada == nullptr)
        return "a entrada " + std::to_string(posicao) + " está vazia; a mesa pede " + material + " " + cor_nome;
    const json&       e    = *achada;
    const std::string tipo = texto_de(e, "tipo"), tem = texto_de(e, "cor");
    if (tipo.empty())
        return "a entrada " + std::to_string(posicao) + " está vazia; a mesa pede " + material + " " + cor_nome;
    if (!material.empty() && !boost::iequals(tipo, material))
        return "a entrada " + std::to_string(posicao) + " tem " + tipo + " e a mesa pede " + material + " " + cor_nome;
    if (!cor.empty() && !tem.empty() && !cor_perto(cor, tem))
        return "a cor da entrada " + std::to_string(posicao) + " não é " + cor_nome + " (troque a bobina ou registre a troca)";
    return {};
}

// Filuna U1 (2.5.120, etapa "Trava"): o que a Farm precisa para a conferência, lido na linha da tela.
struct FarmTrava
{
    std::string modelo;          // modelo do cadastro da impressora (vazio = sem cadastro)
    bool        conferir{true};  // opção do cliente "Conferir a geometria do G-code antes de enviar"
};

FarmTrava farm_trava(const std::string& dev_id)
{
    FarmTrava         r;
    const std::string cad = FilunaDispositivos::cadastro_de(dev_id);
    if (!cad.empty())
        try {
            for (const auto& imp : filuna_db().impressoras())
                if (imp.id == cad)
                    r.modelo = imp.modelo;
        } catch (const std::exception&) {}
    r.conferir = wxGetApp().app_config->get("filuna_u1_conferencia") != "0";
    return r;
}

// Uma mesa: baixa, fatia, envia. Devolve vazio se deu certo ou o motivo.
std::string farm_imprimir_mesa(const json& t, const std::string& token, const FarmMaquina& m, FarmAtivo& ativo)
{
    const std::string tid = texto_de(t, "id"), material = texto_de(t, "material", "PLA");
    if (tid.empty() || tid.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-") != std::string::npos)
        return "trabalho com identificador inválido";
    const int posicao = std::max(1, inteiro(t, "posicao", 1)), qtd = std::max(1, std::min(200, inteiro(t, "quantidade", 1)));
    {
        const std::string confere = farm_conferir(t, m);
        if (!confere.empty())
            return Filuna::tr_valores("mesa {0} de {1} não foi enviada: {2}", {std::to_string(inteiro(t, "mesa", 1)), texto_de(t, "descricao", "Farm"), confere});
    }
    const fsf::path pasta = fsf::path(data_dir()) / "filuna" / "farm" / tid;
    boost::system::error_code ec;
    fsf::remove_all(pasta, ec);
    fsf::create_directories(pasta / "saida", ec);
    const std::string arquivo = texto_de(t, "arquivo", "modelo.stl");
    const std::string ext     = boost::iends_with(arquivo, ".3mf") ? ".3mf" : boost::iends_with(arquivo, ".obj") ? ".obj" : ".stl";
    const fsf::path   modelo  = pasta / ("modelo" + ext);
    // projeto feito no Slicer: o modelo já está no computador (não vai ao servidor para voltar)
    bool local = false;
    {
        const std::string guardado = farm_arquivo_local(tid);
        if (!guardado.empty() && fsf::exists(caminho_de(guardado), ec)) {
            fsf::copy_file(caminho_de(guardado), modelo, fsf::copy_options::overwrite_existing, ec);
            local = !ec;
        }
    }
    if (!local) {
        FarmResp d = farm_http("GET", "/trabalhos/" + tid + "/arquivo", json(), token, modelo);
        if (d.status != 200)
            return "não baixou o modelo da mesa (" + d.erro + ")";
    }
    FarmPerfis perf;
    if (!na_janela<FarmPerfis>([material, pasta, m] { return m.ao_vivo ? farm_perfis_ao_vivo(material, pasta, m) : farm_perfis(material, pasta); }, perf) ||
        !perf.ok)
        return perf.erro.empty() ? "não leu os perfis da impressora" : perf.erro;
    const fsf::path saida = pasta / "saida";
    // Marcas que imprimem o filamento N pela entrada N (Anycubic: a impressora segue a ferramenta do G-code e ignora a
    // entrada escolhida): a peça é fatiada como filamento N, o da entrada onde está a cor (entrada global + 1).
    const json* entrada_cor = entrada_da_posicao(m, posicao);
    const int   global_cor  = entrada_cor != nullptr ? entrada_cor->value("global", 0) : 0;
    const int filamento_n = entrada_fixa(m.agente) ? std::max(1, std::min(16, global_cor + 1)) : 1;
    const bool projeto_3mf = ext == ".3mf"; // o fatiador sem tela não clona nem troca o filamento de um projeto 3MF
    if (projeto_3mf && filamento_n > 1)
        return "este projeto 3MF imprime pela Entrada 1 nesta impressora: coloque o " + material + " " + texto_de(t, "cor_nome") +
               " na Entrada 1 ou mande o modelo em STL";
    const int   copias     = projeto_3mf ? std::max(1, filamentos_do_3mf(modelo)) : filamento_n;
    std::string filamentos = perf.filamento;
    for (int k = 1; k < copias; ++k)
        filamentos += ";" + perf.filamento;
    std::vector<std::string> args{"--datadir", utf8_de(pasta / "dados"), "--load-settings", perf.maquina + ";" + perf.processo,
                                  "--load-filaments", filamentos};
    if (!projeto_3mf) {
        args.insert(args.end(), {"--clone-objects", std::to_string(qtd)});
        if (filamento_n > 1)
            args.insert(args.end(), {"--load-filament-ids", std::to_string(filamento_n)});
    }
    args.insert(args.end(), {"--arrange", "1", "--ensure-on-bed", "--allow-newer-file", "--slice", "0", "--export-statistics",
                             "--outputdir", utf8_de(saida), utf8_de(modelo)});
    const int rc = rodar_fatiamento(args, 30 * 60);
    const fsf::path gcode = saida / "plate_1.gcode";
    if (rc != 0 || !fsf::exists(gcode, ec)) {
        BOOST_LOG_TRIVIAL(warning) << "Filuna: fatiamento da mesa terminou com código " << rc;
        std::string motivo = "o fatiamento da mesa falhou";
        fsf::ifstream rj(saida / "result.json");
        const json    rr = json::parse(std::string(std::istreambuf_iterator<char>(rj), std::istreambuf_iterator<char>()), nullptr, false);
        if (rr.is_object() && !rr.value("error_string", std::string()).empty())
            motivo += ": " + rr.value("error_string", std::string());
        return motivo;
    }
    double tempo = 0, gramas = 0;
    {
        fsf::ifstream sj(saida / "plate_1.statistics.json");
        const json    st = json::parse(std::string(std::istreambuf_iterator<char>(sj), std::istreambuf_iterator<char>()), nullptr, false);
        if (st.is_object() && st.contains("summary")) {
            tempo = st["summary"].value("time", 0.0);
            for (const auto& f : st["summary"].value("filaments", json::array()))
                gramas += f.value("weight", 0.0);
        }
    }
    farm_http("POST", "/trabalhos/" + tid, {{"estado", "fatiado"}, {"tempo_s", int(tempo)}, {"gramas", gramas}}, token);
    // nome que a impressora mostra: pedido + mesa
    std::string nome = texto_de(t, "descricao", "Farm");
    for (char& c : nome)
        if (std::string("\\/:*?\"<>|").find(c) != std::string::npos)
            c = '-';
    nome = nome.substr(0, 60) + " - mesa " + std::to_string(inteiro(t, "mesa", 1)) + ".gcode";
    const fsf::path envio = pasta / nome;
    fsf::copy_file(gcode, envio, fsf::copy_options::overwrite_existing, ec);
    // posição da cor na impressora (1 = primeira entrada informada) -> entrada global do sistema de cores
    // (na Anycubic a cor está no filamento N: as posições antes dele ficam sem entrada)
    json mapa = json::array();
    if (entrada_cor != nullptr) {
        for (int k = 1; k < filamento_n; ++k)
            mapa.push_back(-1);
        mapa.push_back(global_cor);
        // projeto 3MF com vários filamentos, todos trocados pelo da Farm: todos saem da mesma entrada
        for (int k = 1; projeto_3mf && k < copias; ++k)
            mapa.push_back(global_cor);
    }
    PrintParams p                 = perf.base;
    p.filename                    = utf8_de(envio);
    p.project_name                = envio.stem().string();
    p.task_name                   = p.project_name;
    p.plate_index                 = 1;
    p.ams_mapping                 = mapa.empty() ? std::string() : mapa.dump();
    p.task_use_ams                = !mapa.empty();
    p.task_bed_leveling           = wxGetApp().app_config->get("filuna_imprimir_nivelar") != "0";
    p.task_flow_cali = p.task_vibration_cali = p.task_layer_inspect = p.task_record_timelapse = false;
    p.task_timelapse_use_internal = p.task_ext_change_assist = p.try_emmc_print = false;
    p.use_ssl_for_ftp = p.use_ssl_for_mqtt = false;
    // Filuna U1 (2.5.120, etapa "Trava", FILUNA/MOTOR-ORCA-SEGUNDO-PLANO.md seção 14): a mesma conferência do Imprimir
    // antes de mandar para a impressora (selecionada ou ao vivo). Modelo do cadastro, não do perfil aberto; sem cadastro,
    // o do perfil usado para fatiar esta mesa. A conferência roda aqui, fora da linha da tela.
    FarmTrava trava;
    if (!na_janela<FarmTrava>([dev_id = m.dev_id] { return farm_trava(dev_id); }, trava))
        trava = FarmTrava{}; // sem resposta da tela: confere (padrão), com o modelo do perfil
    if (trava.modelo.empty()) {
        fsf::ifstream mj(fsf::path(perf.maquina));
        const json    mq = json::parse(std::string(std::istreambuf_iterator<char>(mj), std::istreambuf_iterator<char>()), nullptr, false);
        if (mq.is_object() && mq.contains("printer_model") && mq["printer_model"].is_string())
            trava.modelo = mq["printer_model"].get<std::string>();
    }
    const Slic3r::Filuna::Safety::Regra regra = FilunaChaves::u1_regra_nova() ? Slic3r::Filuna::Safety::Regra::Nova :
                                                                                  Slic3r::Filuna::Safety::Regra::Antiga;
    std::string msg_envio;
    int         rc_envio    = -1;
    bool        sem_conexao = false;
    const Slic3r::Filuna::Safety::Conferencia conf = Slic3r::Filuna::Safety::enviar_conferido(
        trava.modelo, p.filename, trava.conferir, false, regra,
        [&] {
            if (m.ao_vivo)
                rc_envio = FilunaAoVivo::imprimir(m.dev_id, p, msg_envio);
            else {
                NetworkAgent* net = wxGetApp().getAgent();
                if (net == nullptr) {
                    sem_conexao = true;
                    return;
                }
                try {
                    rc_envio = net->start_local_print(p, [&msg_envio](int etapa, int, std::string msg) { if (etapa == PrintingStageERROR) msg_envio = msg; },
                                                      [] { return false; });
                } catch (const std::exception& e) {
                    msg_envio = e.what();
                }
            }
        },
        1, Slic3r::Filuna::Safety::leitor_do_programa());
    if (conf.conferido)
        BOOST_LOG_TRIVIAL(info) << "Filuna Farm: conferência da U1 (regra " << (regra == Slic3r::Filuna::Safety::Regra::Nova ? "nova" : "antiga")
                                << "): " << conf.codigo << ", deslocamentos conferidos " << conf.relatorio.checked_travels;
    else if (Slic3r::Filuna::Safety::eh_u1(trava.modelo))
        BOOST_LOG_TRIVIAL(warning) << "Filuna Farm: conferência da U1 desligada pelo cliente; envio sem conferir";
    if (!conf.liberado()) {
        fsf::remove(modelo, ec);
        return conf.texto; // nada foi para a impressora
    }
    if (sem_conexao)
        return "sem conexão com a impressora";
    if (rc_envio != 0)
        return msg_envio.empty() ? "a impressora recusou a mesa: confira se ela está ligada, livre e com a mesa limpa"
                                 : "a impressora recusou a mesa (" + msg_envio + ")";
    farm_http("POST", "/trabalhos/" + tid, {{"estado", "enviado"}}, token);
    envio_marcar(m.dev_id, m.ip, p.task_name, tid.rfind("teste-", 0) == 0 ? "teste" : "farm");
    analise_comecar(m.dev_id, utf8_de(envio), texto_de(t, "descricao").empty() ? envio.stem().string() : texto_de(t, "descricao"),
                    t.is_object() && t.contains("impressora") ? texto_de(t["impressora"], "nome") : std::string(), tid);
    ativo.id = tid, ativo.dev_id = m.dev_id, ativo.desde = (long long) std::time(nullptr), ativo.gramas = gramas, ativo.posicao = posicao;
    ativo.viu_imprimindo = false;
    fsf::remove(modelo, ec);
    return {};
}

// Pausar, retomar e cancelar pedidos no site/app: cada comando vai para a impressora dele (a selecionada ou uma ao vivo).
void farm_comandos(const std::string& token, const std::vector<FarmMaquina>& ms)
{
    FarmResp r = farm_http("GET", "/comandos", json(), token);
    if (r.status != 200 || !r.corpo.is_object())
        return;
    for (const auto& c : r.corpo.value("comandos", json::array())) {
        const std::string cid = texto_de(c, "id"), cmd = texto_de(c, "comando");
        const std::string ref = c.is_object() && c.contains("impressora") ? texto_de(c["impressora"], "ref") : std::string();
        const auto        m   = std::find_if(ms.begin(), ms.end(), [&ref](const FarmMaquina& x) { return !ref.empty() && x.ref == ref; });
        if (cid.empty() || m == ms.end())
            continue;
        int rc = -1;
        if (m->ao_vivo)
            rc = FilunaAoVivo::comando(m->dev_id, cmd);
        else
            na_janela<int>([cmd, dev_id = m->dev_id]() -> int {
                DeviceManager* dev = wxGetApp().getDeviceManager();
                MachineObject* o   = dev != nullptr ? dev->get_selected_machine() : nullptr;
                if (o == nullptr || o->get_dev_id() != dev_id)
                    return -1;
                return cmd == "pausar" ? o->command_task_pause() : cmd == "retomar" ? o->command_task_resume() : cmd == "cancelar" ? o->command_task_abort() : -1;
            }, rc);
        farm_http("POST", "/comandos/" + cid, {{"estado", rc == 0 ? "feito" : "falhou"}}, token);
    }
}

// ---- Farm fácil (2.5.109): as peças da mesa e o pular peça -------------------------------------------------------
// Klipper (Moonraker: Snapmaker U1, Creality K, Qidi e Klipper em geral): o objeto exclude_object diz as peças da
// mesa (nome e contorno, das etiquetas que o fatiador põe no G-code), qual está sendo feita e quais foram puladas;
// pular é "EXCLUDE_OBJECT NAME=...". As outras marcas ainda não deixam pular pela rede: a Farm diz que não dá.
bool farm_klipper(const std::string& agente) { return agente == "snapmaker" || agente == "qidi" || agente == "crealityprint" || agente == "moonraker"; }

json farm_moonraker_get(const std::string& ip, const std::string& caminho)
{
    if (ip.empty())
        return json();
    std::vector<std::string> bases;
    if (ip.find(':') != std::string::npos)
        bases.push_back("http://" + ip);
    else {
        bases.push_back("http://" + ip + ":7125");
        bases.push_back("http://" + ip);
    }
    for (const std::string& b : bases) {
        json   r;
        bool   ok = false;
        Http::get(b + caminho)
            .timeout_connect(3)
            .timeout_max(6)
            .on_complete([&](std::string body, unsigned st) {
                if (st != 200)
                    return;
                r  = json::parse(body, nullptr, false);
                ok = !r.is_discarded();
            })
            .perform_sync();
        if (ok)
            return r;
    }
    return json();
}

// As peças da mesa de uma impressora Klipper: [{id, nome, estado, caixa [xmin,ymin,xmax,ymax]}]
json farm_objetos_klipper(const std::string& ip)
{
    const json r = farm_moonraker_get(ip, "/printer/objects/query?exclude_object");
    json       out = json::array();
    if (!r.is_object() || !r.contains("result"))
        return out;
    const json eo = r["result"].value("status", json::object()).value("exclude_object", json::object());
    std::set<std::string> puladas;
    for (const auto& n : eo.value("excluded_objects", json::array()))
        if (n.is_string())
            puladas.insert(n.get<std::string>());
    const std::string atual = eo.contains("current_object") && eo["current_object"].is_string() ? eo["current_object"].get<std::string>() : std::string();
    for (const auto& o : eo.value("objects", json::array())) {
        if (!o.is_object() || !o.contains("name") || !o["name"].is_string())
            continue;
        const std::string nome = o["name"].get<std::string>();
        // R5 (pular peça): torre de purga, saia e aba não são peças da mesa
        if (boost::icontains(nome, "wipe_tower") || boost::icontains(nome, "wipetower") || boost::icontains(nome, "skirt") ||
            boost::icontains(nome, "brim") || boost::icontains(nome, "purge") || boost::icontains(nome, "prime_tower"))
            continue;
        // o Orca escreve "<peça>_id_<n>_copy_<n>": para o cliente vale o nome da peça
        const auto        corte = nome.find("_id_");
        const std::string legivel = corte != std::string::npos && corte > 0 ? nome.substr(0, corte) : nome;
        json item{{"id", nome}, {"nome", legivel}, {"estado", puladas.count(nome) ? "pulada" : nome == atual ? "agora" : "espera"}};
        double x0 = 1e9, y0 = 1e9, x1 = -1e9, y1 = -1e9;
        for (const auto& pt : o.value("polygon", json::array()))
            if (pt.is_array() && pt.size() >= 2 && pt[0].is_number() && pt[1].is_number()) {
                x0 = std::min(x0, pt[0].get<double>()); y0 = std::min(y0, pt[1].get<double>());
                x1 = std::max(x1, pt[0].get<double>()); y1 = std::max(y1, pt[1].get<double>());
            }
        if (x1 > x0 && y1 > y0)
            item["caixa"] = json::array({x0, y0, x1, y1});
        out.push_back(item);
    }
    return out;
}

std::mutex                  g_pular_trava;
std::map<std::string, bool> g_pular_visto; // impressora Klipper com as peças da mesa conhecidas (dá para pular)
void envio_pular_visto(const std::string& dev_id, bool ok)
{
    std::lock_guard<std::mutex> g(g_pular_trava);
    g_pular_visto[dev_id] = ok;
}

// Uma volta: manda ao site as peças das mesas que estão imprimindo e executa os pedidos de pular peça.
void farm_pecas_e_pulos(const std::string& token, const std::vector<FarmMaquina>& ms)
{
    json lista = json::array();
    for (const FarmMaquina& m : ms) {
        if (!m.imprimindo || m.ref.empty())
            continue;
        const bool klipper = farm_klipper(m.agente);
        const json ob      = klipper ? farm_objetos_klipper(m.ip) : json::array();
        lista.push_back({{"ref", m.ref}, {"objetos", ob}, {"pular_suportado", klipper && !ob.empty()}});
        envio_pular_visto(m.dev_id, klipper && !ob.empty());
    }
    if (!lista.empty())
        farm_http("POST", "/farm-ao-vivo", {{"impressoras", lista}}, token);
    FarmResp r = farm_http("GET", "/pulos", json(), token);
    if (r.status != 200 || !r.corpo.is_object())
        return;
    for (const auto& pq : r.corpo.value("pulos", json::array())) {
        const std::string pid = texto_de(pq, "id"), objeto = texto_de(pq, "objeto");
        const std::string ref = pq.is_object() && pq.contains("impressora") ? texto_de(pq["impressora"], "ref") : std::string();
        const auto        m   = std::find_if(ms.begin(), ms.end(), [&ref](const FarmMaquina& x) { return !ref.empty() && x.ref == ref; });
        // só nome de etiqueta comum (letras, números, _ - . e espaço): nada que vire outro comando no G-code
        const bool seguro = !objeto.empty() && objeto.size() < 120 &&
                            std::all_of(objeto.begin(), objeto.end(), [](char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '-' || c == '.'; });
        int rc = -1;
        // R3: nunca a última peça que resta (isso é cancelar a impressão)
        bool ultima = false;
        if (m != ms.end() && seguro && farm_klipper(m->agente)) {
            int restam = 0;
            bool existe = false;
            for (const auto& ob : farm_objetos_klipper(m->ip))
                if (ob.value("estado", std::string()) != "pulada") {
                    ++restam;
                    existe = existe || ob.value("id", std::string()) == objeto;
                }
            ultima = existe && restam <= 1;
        }
        if (m != ms.end() && seguro && !ultima && farm_klipper(m->agente)) {
            const std::string g = "EXCLUDE_OBJECT NAME=" + objeto;
            if (m->ao_vivo)
                rc = FilunaAoVivo::comando(m->dev_id, "gcode:" + g);
            else
                na_janela<int>([g, dev_id = m->dev_id]() -> int {
                    DeviceManager* dev = wxGetApp().getDeviceManager();
                    MachineObject* o   = dev != nullptr ? dev->get_selected_machine() : nullptr;
                    if (o == nullptr || o->get_dev_id() != dev_id)
                        return -1;
                    return o->publish_json(json{{"print", {{"command", "gcode_line"}, {"param", g + "\n"}, {"sequence_id", "0"}}}}, 1);
                }, rc);
        }
        // R4: só conta como pulada depois que a impressora devolve a peça na lista de puladas (até ~10 s)
        bool confirmou = false;
        if (rc == 0)
            for (int t = 0; t < 10 && !confirmou; ++t) {
                std::this_thread::sleep_for(std::chrono::seconds(1));
                for (const auto& ob : farm_objetos_klipper(m->ip))
                    if (ob.value("id", std::string()) == objeto && ob.value("estado", std::string()) == "pulada")
                        confirmou = true;
            }
        farm_http("POST", "/pulos/" + pid, {{"estado", confirmou ? "feito" : rc == 0 ? "nao_confirmado" : ultima ? "ultima" : "falhou"}}, token);
        if (confirmou)
            farm_avisar(Filuna::tr_valores("peça {0} pulada na mesa", {objeto}));
    }
}

// Acompanha a mesa que uma impressora está fazendo. true = a mesa saiu desta impressora (concluída ou falhou).
bool farm_acompanhar(FarmAtivo& ativo, const FarmMaquina& m, const std::string& token)
{
    const long long passou = (long long) std::time(nullptr) - ativo.desde;
    if (m.imprimindo || m.status == "RUNNING" || m.status == "PREPARE" || m.status == "PAUSE") {
        ativo.viu_imprimindo = true;
        farm_http("POST", "/trabalhos/" + ativo.id,
                  {{"estado", "imprimindo"}, {"progresso", m.progresso}, {"resta_s", m.resta_s}, {"pausada", m.pausada}}, token);
        return false;
    }
    if (ativo.viu_imprimindo && m.status == "FINISH") {
        farm_http("POST", "/trabalhos/" + ativo.id,
                  {{"estado", "concluido"}, {"tempo_s", passou}, {"filamentos", json::array({{{"posicao", ativo.posicao}, {"gramas", ativo.gramas}}})}}, token);
        return true;
    }
    if ((ativo.viu_imprimindo && (m.status == "FAILED" || m.status == "IDLE")) || (!ativo.viu_imprimindo && passou > 15 * 60)) {
        farm_http("POST", "/trabalhos/" + ativo.id, {{"estado", "falhou"}}, token);
        farm_avisar(Filuna::tr_valores("a mesa não terminou na impressora ({0}); veja no painel da Farm", {m.status.empty() ? Filuna::tr("sem resposta") : m.status}));
        return true;
    }
    return false;
}

// Uma volta da Farm: acompanha a mesa de cada impressora ao vivo e manda a próxima mesa da fila para uma impressora
// livre (uma mesa nova por volta, para não fatiar várias ao mesmo tempo). Mesa de impressora que saiu do ar espera ela
// voltar.
void farm_volta(FarmAtivos& ativos)
{
    if (g_farm_destravar.exchange(false)) {
        BOOST_LOG_TRIVIAL(warning) << "Filuna Farm: " << ativos.size() << " mesa(s) em andamento esquecidas pelo suporte";
        ativos.clear();
        farm_gravar_ativos(ativos);
    }
    const std::string token = wxGetApp().app_config->get("filuna_token");
    if (token.empty() || wxGetApp().app_config->get("filuna_farm_auto") == "0")
        return;
    std::vector<FarmMaquina> ms;
    if (!na_janela<std::vector<FarmMaquina>>([] { return farm_maquinas(); }, ms))
        return;
    ms.erase(std::remove_if(ms.begin(), ms.end(), [](const FarmMaquina& m) { return !m.ok || m.ref.empty(); }), ms.end());
    g_farm_qtd = (int) ms.size();
    if (ms.empty())
        return;
    farm_comandos(token, ms);
    farm_pecas_e_pulos(token, ms);
    bool mudou = false;
    for (const FarmMaquina& m : ms) {
        auto it = ativos.find(m.dev_id);
        if (it == ativos.end())
            continue;
        const bool viu = it->second.viu_imprimindo;
        if (farm_acompanhar(it->second, m, token)) {
            ativos.erase(it);
            mudou = true;
        } else if (it->second.viu_imprimindo != viu)
            mudou = true;
    }
    if (mudou)
        farm_gravar_ativos(ativos);
    std::vector<const FarmMaquina*> livres;
    for (const FarmMaquina& m : ms)
        if (m.online && !m.imprimindo && !ativos.count(m.dev_id))
            livres.push_back(&m);
    if (livres.empty())
        return;
    FarmResp f = farm_http("GET", "/fila", json(), token);
    if (f.status != 200 || !f.corpo.is_object())
        return;
    for (const FarmMaquina* m : livres)
        for (const auto& t : f.corpo.value("trabalhos", json::array())) {
            const std::string ref = t.is_object() && t.contains("impressora") ? texto_de(t["impressora"], "ref") : std::string();
            if (ref != m->ref || !(t.contains("pode_iniciar") && t["pode_iniciar"].is_boolean() && t["pode_iniciar"].get<bool>()) ||
                texto_de(t, "estado") != "aguardando")
                continue;
            const auto rec = g_farm_recusadas.find(texto_de(t, "id"));
            if (rec != g_farm_recusadas.end() && (long long) std::time(nullptr) - rec->second < 10 * 60)
                continue; // recusada há pouco: não fatia de novo a cada volta
            FarmAtivo         novo;
            const std::string motivo = farm_imprimir_mesa(t, token, *m, novo);
            if (!motivo.empty()) {
                g_farm_recusadas[texto_de(t, "id")] = (long long) std::time(nullptr);
                farm_avisar(motivo);
                FilunaManutencao::diagnostico("farm", motivo, json{{"trabalho", texto_de(t, "id")}, {"agente", m->agente}});
            } else {
                g_farm_ultimo_aviso.clear();
                ativos[m->dev_id] = novo;
                farm_gravar_ativos(ativos);
            }
            return; // uma mesa por volta
        }
}
} // namespace

// ---------------- Farm local: ações da tela (abrir, analisar, medir, salvar) ----------------
namespace {
bool id_seguro(const std::string& s)
{
    return !s.empty() && s.size() <= 64 && s.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789-_") == std::string::npos;
}
bool nome_seguro(const std::string& s)
{
    return !s.empty() && s.size() <= 200 && s.find("..") == std::string::npos && s.find(':') == std::string::npos && s[0] != '/' && s[0] != '\\';
}
fsf::path pasta_projeto(const std::string& id) { return fsf::path(data_dir()) / "filuna" / "farm" / "projetos" / id; }

json ler_json(const fsf::path& p)
{
    fsf::ifstream i(p, std::ios::binary);
    return json::parse(std::string(std::istreambuf_iterator<char>(i), std::istreambuf_iterator<char>()), nullptr, false);
}
} // namespace

json farm_acao(const std::string& acao, const json& d, std::function<void(const std::string&, const json&)> evento)
{
    if (acao == "farm.estado") // 2.5.110: botão "Pausar a farm" do painel
        return json{{"ligada", farm_ligada()}, {"impressoras", farm_impressoras()}};
    if (acao == "farm.ligar") {
        farm_ligar(d.value("ligar", true));
        return json{{"ligada", farm_ligada()}, {"impressoras", farm_impressoras()}};
    }
    if (acao == "farm.escolher") {
        wxFileDialog dlg(wxGetApp().mainframe, Filuna::trw("Escolha o projeto para a Farm"), wxEmptyString, wxEmptyString,
                         wxString::FromUTF8("Modelos 3D (*.stl;*.3mf;*.zip)|*.stl;*.3mf;*.zip;*.STL;*.3MF;*.ZIP"), wxFD_OPEN | wxFD_FILE_MUST_EXIST);
        if (dlg.ShowModal() != wxID_OK)
            return json::object();
        const std::string c = dlg.GetPath().ToUTF8().data();
        boost::system::error_code ec;
        return {{"caminho", c}, {"nome", utf8_de(caminho_de(c).filename())}, {"tamanho", (long long) fsf::file_size(caminho_de(c), ec)}};
    }
    if (acao == "farm.projeto_atual") {   // "Enviar à Farm": o projeto aberto na Preparação vira o arquivo do projeto
        Plater* plater = wxGetApp().plater();
        if (plater == nullptr || plater->model().objects.empty())
            throw std::runtime_error("Não há nada na Preparação. Abra ou monte o projeto lá e volte aqui.");
        if (modelo_protegido())
            throw std::runtime_error("Modelos do catálogo Filuna são impressos pela Preparação e não vão para a Farm.");
        boost::system::error_code ec;
        const fsf::path pasta = fsf::path(data_dir()) / "filuna" / "farm";
        fsf::create_directories(pasta, ec);
        const fsf::path arq = pasta / ("preparacao-" + std::to_string((long long) std::time(nullptr)) + ".3mf");
        if (plater->export_3mf(arq, SaveStrategy::Silence) < 0 || !fsf::exists(arq, ec))
            throw std::runtime_error("Não foi possível preparar o projeto da Preparação.");
        std::string nome = std::string(plater->get_project_name().ToUTF8().data());
        if (nome.empty())
            nome = "Projeto da Preparação";
        return {{"caminho", utf8_de(arq)}, {"nome", nome + ".3mf"}, {"tamanho", (long long) fsf::file_size(arq, ec)}};
    }
    if (acao == "farm.analisar") {
        const std::string caminho = texto_de(d, "caminho");
        boost::system::error_code ec;
        if (caminho.empty() || !fsf::exists(caminho_de(caminho), ec))
            throw std::runtime_error("Arquivo não encontrado.");
        const std::string id    = std::to_string((long long) std::time(nullptr)) + "-" + std::to_string(std::rand() % 100000);
        const fsf::path   pasta = pasta_projeto(id);
        fsf::create_directories(pasta, ec);
        std::thread([id, pasta, caminho, evento] {
            const int rc = rodar_programa(python_do_programa(), {"-I", "-B", utf8_de(pasta_farm_py() / "analisar.py"), caminho, utf8_de(pasta)}, 300);
            json      r  = ler_json(pasta / "analise.json");
            if (!r.is_object())
                r = {{"ok", false}, {"erro", "Não foi possível ler esse arquivo (análise " + std::to_string(rc) + ")."}};
            r["projeto"] = id;
            evento("farm.analise", r);
        }).detach();
        return {{"projeto", id}};
    }
    if (acao == "farm.medir") {
        const std::string id = texto_de(d, "projeto"), material = texto_de(d, "material", "PLA");
        if (!id_seguro(id) || material.empty() || material.size() > 12 ||
            material.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789+-") != std::string::npos)
            throw std::runtime_error("Projeto inválido.");
        std::vector<std::string> arquivos;
        for (const auto& a : d.value("arquivos", json::array()))
            if (a.is_string() && nome_seguro(a.get<std::string>()))
                arquivos.push_back(a.get<std::string>());
        std::thread([id, material, arquivos, evento] {
            const fsf::path pasta = pasta_projeto(id), base = pasta / ("medida-" + material);
            boost::system::error_code ec;
            fsf::create_directories(base, ec);
            FarmPerfis perf;
            json       saida = {{"projeto", id}, {"material", material}, {"arquivos", json::object()}, {"erros", json::object()}};
            if (!na_janela<FarmPerfis>([material, base] { return farm_perfis(material, base); }, perf) || !perf.ok) {
                saida["erro"] = perf.erro.empty() ? std::string("não leu os perfis da impressora") : perf.erro;
                evento("farm.medida", saida);
                return;
            }
            int n = 0;
            for (const std::string& a : arquivos) {
                const fsf::path out = base / ("saida-" + std::to_string(++n));
                fsf::remove_all(out, ec);
                fsf::create_directories(out, ec);
                const int rc = rodar_fatiamento({"--datadir", utf8_de(pasta / "dados"), "--load-settings", perf.maquina + ";" + perf.processo,
                                                 "--load-filaments", perf.filamento, "--arrange", "1", "--ensure-on-bed", "--allow-newer-file",
                                                 "--slice", "0", "--export-statistics", "--outputdir", utf8_de(out),
                                                 utf8_de(pasta / "modelos" / caminho_de(a))},
                                                30 * 60);
                double tempo = 0, gramas = 0;
                for (fsf::directory_iterator it(out, ec), fim; !ec && it != fim; it.increment(ec)) {
                    const std::string nome = it->path().filename().string();
                    if (!boost::ends_with(nome, ".statistics.json"))
                        continue;
                    const json st = ler_json(it->path());
                    if (st.is_object() && st.contains("summary")) {
                        tempo += st["summary"].value("time", 0.0);
                        for (const auto& f : st["summary"].value("filaments", json::array()))
                            gramas += f.value("weight", 0.0);
                    }
                }
                if (rc != 0 || tempo <= 0) {
                    const json rr = ler_json(out / "result.json");
                    saida["erros"][a] = rr.is_object() && !texto_de(rr, "error_string").empty() ? texto_de(rr, "error_string")
                                                                                             : "não foi possível fatiar (" + std::to_string(rc) + ")";
                } else
                    saida["arquivos"][a] = {{"tempo_s", tempo}, {"gramas", gramas}, {"altura_camada", perf.altura}};
            }
            evento("farm.medida", saida);
        }).detach();
        return json::object();
    }
    if (acao == "farm.salvar") {
        const std::string id = texto_de(d, "projeto");
        if (!id_seguro(id) || !d.contains("dados") || !d["dados"].is_object())
            throw std::runtime_error("Projeto inválido.");
        const json        dados = d["dados"];
        const std::string token = wxGetApp().app_config->get("filuna_token");
        std::thread([id, dados, token, evento] {
            FarmResp r = farm_http("POST", "/farm-projetos", dados, token);
            if (r.status != 200 || !r.corpo.is_object()) {
                evento("farm.salvo", {{"erro", r.erro.empty() ? std::string("o servidor não guardou o projeto") : r.erro}});
                return;
            }
            // as mesas deste projeto imprimem com o arquivo que já está no computador
            const json ts = r.corpo.value("trabalhos", json::array()), ms = dados.value("mesas", json::array());
            {
                std::lock_guard<std::mutex> g(g_farm_indice_trava);
                json ind = farm_indice_ler();
                for (std::size_t i = 0; i < ts.size() && i < ms.size(); ++i) {
                    const std::string tid = texto_de(ts[i], "id"), arq = texto_de(ms[i], "arquivo");
                    if (!tid.empty() && nome_seguro(arq))
                        ind[tid] = utf8_de(pasta_projeto(id) / "modelos" / caminho_de(arq));
                }
                boost::system::error_code ec;
                fsf::create_directories(farm_indice().parent_path(), ec);
                fsf::ofstream o(farm_indice(), std::ios::binary | std::ios::trunc);
                o << ind.dump();
            }
            g_farm_agora = true;
            evento("farm.salvo", {{"pid", texto_de(r.corpo, "pid")}, {"numero", inteiro(r.corpo, "numero", 0)}});
        }).detach();
        return json::object();
    }
    if (acao == "modelo3d.imprimir" || acao == "modelo3d.abrir") {
        // Modelo do catálogo Filuna: o 3MF original vem só por rota autenticada, abre num projeto novo e fica travado
        // para salvar/exportar (só imprimir). "imprimir" pede o envio ao site; "abrir" abre um envio feito no site/app.
        const std::string slug = texto_de(d, "slug"), envio = texto_de(d, "id"), titulo = texto_de(d, "titulo", "Modelo Filuna");
        if ((acao == "modelo3d.imprimir" && !id_seguro(slug)) || (acao == "modelo3d.abrir" && !id_seguro(envio)))
            throw std::runtime_error("Modelo inválido.");
        const std::string token = wxGetApp().app_config->get("filuna_token");
        std::thread([acao, slug, envio, titulo, token, evento] {
            std::string eid = envio;
            if (acao == "modelo3d.imprimir") {
                FarmResp r = farm_http("POST", "/modelos3d/" + slug + "/imprimir", json::object(), token);
                if (r.status != 200 || !r.corpo.is_object() || texto_de(r.corpo, "id").empty()) {
                    evento("modelo3d.erro", {{"erro", r.erro.empty() ? std::string("o site não liberou este modelo") : r.erro}});
                    return;
                }
                eid = texto_de(r.corpo, "id");
            }
            boost::system::error_code ec;
            const fsf::path pasta = fsf::path(data_dir()) / "filuna" / "catalogo";
            fsf::create_directories(pasta, ec);
            const fsf::path arq = pasta / (eid + ".3mf");
            FarmResp d = farm_http("GET", "/modelos3d/envios/" + eid + "/arquivo", json(), token, arq);
            if (d.status != 200) {
                fsf::remove(arq, ec);
                evento("modelo3d.erro", {{"erro", d.erro.empty() ? std::string("o modelo não foi baixado") : d.erro}});
                return;
            }
            wxGetApp().CallAfter([acao, arq, eid, titulo, token, evento] {
                boost::system::error_code ec2;
                Plater* plater = wxGetApp().plater();
                if (plater == nullptr || plater->new_project() == wxID_CANCEL) {
                    fsf::remove(arq, ec2);
                    evento("modelo3d.erro", {{"erro", "abertura cancelada"}});
                    return;
                }
                if (MainFrame* frame = wxGetApp().mainframe)
                    frame->select_filuna_tab(TAB_ID_PREPARE);
                // cores do paramétrico (envio da IA): antes de carregar, como na geração dentro do programa — sem isso a
                // peça abria de uma cor só. Nunca gravar project_settings parcial no 3MF (derruba o programa).
                const bool parametrico = filuna_aplicar_cores_do_arquivo(arq.string());
                // paramétrico: só o modelo (as cores já estão nos filamentos); modelo do catálogo: como sempre, com a config
                plater->load_files(std::vector<fsf::path>{arq}, parametrico ? LoadStrategy::LoadModel : LoadStrategy::LoadModel | LoadStrategy::LoadConfig);
                proteger_modelo(true); // projeto novo: tudo na mesa é o modelo do catálogo
                if (acao == "modelo3d.abrir")
                    envio_pendente("site", 30 * 60); // 2.5.109 (item 18): mandado pelo site ou app; a impressão sai por aqui
                fsf::remove(arq, ec2); // o arquivo original não fica no computador
                if (auto* nm = plater->get_notification_manager())
                    nm->push_notification(Filuna::tr_valores("{0}: modelo do catálogo Filuna aberto para imprimir (não pode ser exportado; o projeto se salva protegido).", {titulo}));
                std::thread([eid, token] { farm_http("POST", "/modelos3d/envios/" + eid, {{"estado", "aberto"}}, token); }).detach();
                evento("modelo3d.aberto", {{"id", eid}});
            });
        }).detach();
        return json::object();
    }
    throw std::runtime_error("Ação da Farm desconhecida.");
}

// ---------------- Modelos da Filuna: só imprimir ----------------
// A trava vale para os OBJETOS da Filuna (catálogo, paramétricos, ferramentas, CAD com IA), não para o programa.
// Cada volume leva a marca no nome do arquivo de origem (source.input_file), que o 3MF grava e lê de volta: o projeto
// protegido reaberto continua travado. Modelos do próprio cliente salvam e exportam normalmente; se ele apagar o
// modelo da Filuna da mesa, a trava sai junto.
namespace {
const std::string MARCA_CATALOGO = "filuna-catalogo:";   // marca antiga, só no ModelObject (não ia para o 3MF)
const std::string MARCA_VOLUME   = "filuna-protegido--";

bool volume_marcado(const ModelVolume& v) { return fsf::path(v.source.input_file).filename().string().rfind(MARCA_VOLUME, 0) == 0; }

void marcar(ModelObject& o)
{
    for (ModelVolume* v : o.volumes) {
        if (v == nullptr || volume_marcado(*v))
            continue;
        std::string nome = v->source.input_file.empty() ? o.name : fsf::path(v->source.input_file).filename().string();
        for (char& c : nome)
            if (c == ':' || c == '/' || c == '\\')
                c = '_';
        v->source.input_file = MARCA_VOLUME + (nome.empty() ? std::string("modelo") : nome);
    }
}
} // namespace

bool objeto_protegido(const ModelObject& o)
{
    if (o.input_file.rfind(MARCA_CATALOGO, 0) == 0)
        return true;
    return std::any_of(o.volumes.begin(), o.volumes.end(), [](const ModelVolume* v) { return v != nullptr && volume_marcado(*v); });
}
bool modelo_protegido()
{
    Plater* plater = wxGetApp().plater();
    if (plater == nullptr)
        return false;
    for (const ModelObject* o : plater->model().objects)
        if (o != nullptr && objeto_protegido(*o))
            return true;
    return false;
}
void proteger_desde(size_t primeiro)
{
    // Por posição, não pelo que load_files devolve: dividir em objetos ao abrir troca os índices.
    Plater* plater = wxGetApp().plater();
    if (plater == nullptr)
        return;
    ModelObjectPtrs& objetos = plater->model().objects;
    for (size_t i = primeiro; i < objetos.size(); ++i)
        if (objetos[i] != nullptr)
            marcar(*objetos[i]);
}
void proteger_modelo(bool ligar)
{
    // desligar: nada a fazer — projeto novo ou outro projeto trazem as marcas que tiverem.
    if (!ligar)
        return;
    if (Plater* plater = wxGetApp().plater())
        for (ModelObject* o : plater->model().objects)
            if (o != nullptr)
                marcar(*o);
}
bool saida_barrada()
{
    if (!modelo_protegido())
        return false;
    MessageDialog dlg(wxGetApp().mainframe,
                      Filuna::trw("Este projeto tem um modelo da Filuna (catálogo, paramétrico, ferramenta ou modelado com IA). Ele pode ser impresso nas suas impressoras, mas não pode ser exportado (3MF, STL, OBJ, G-code ou arquivo fatiado).\n\nVocê pode imprimir e salvar o projeto protegido em Salvar projeto: ele abre só no Filuna, neste computador. Para exportar os seus próprios modelos, tire o modelo da Filuna da mesa ou comece um projeto novo."),
                      Filuna::trw("Modelo da Filuna"), wxOK | wxICON_INFORMATION);
    dlg.ShowModal();
    return true;
}

void farm_destravar()
{
    g_farm_destravar = true;
    g_farm_agora     = true;
}

// ---- Assistência remota: impressão de teste ----
namespace {
std::mutex g_teste_trava;
json       g_teste = {{"estado", "nenhum"}};

void teste_estado(json j)
{
    j["hora"] = (long long) std::time(nullptr);
    std::lock_guard<std::mutex> l(g_teste_trava);
    g_teste = std::move(j);
}

// Placa de 40 × 40 × 0,6 mm em STL binário: testa a primeira camada e o envio gastando quase nada.
bool gravar_placa_teste(const fsf::path& arq)
{
    const float    a = 40.f, h = 0.6f;
    const float    v[8][3] = {{0, 0, 0}, {a, 0, 0}, {a, a, 0}, {0, a, 0}, {0, 0, h}, {a, 0, h}, {a, a, h}, {0, a, h}};
    const int      f[12][3] = {{0, 2, 1}, {0, 3, 2}, {4, 5, 6}, {4, 6, 7}, {0, 1, 5}, {0, 5, 4},
                               {1, 2, 6}, {1, 6, 5}, {2, 3, 7}, {2, 7, 6}, {3, 0, 4}, {3, 4, 7}};
    fsf::ofstream  o(arq, std::ios::binary | std::ios::trunc);
    char           cabecalho[80] = "Filuna - placa de teste";
    const uint32_t n             = 12;
    const float    normal[3]     = {0, 0, 0};
    const uint16_t atributo      = 0;
    o.write(cabecalho, sizeof(cabecalho));
    o.write(reinterpret_cast<const char*>(&n), sizeof(n));
    for (const auto& t : f) {
        o.write(reinterpret_cast<const char*>(normal), sizeof(normal));
        for (int k = 0; k < 3; ++k)
            o.write(reinterpret_cast<const char*>(v[t[k]]), sizeof(v[0]));
        o.write(reinterpret_cast<const char*>(&atributo), sizeof(atributo));
    }
    return o.good();
}
} // namespace

json impressao_teste(const std::string& dev_id, const std::string& material, int posicao)
{
    {
        std::lock_guard<std::mutex> l(g_teste_trava);
        if (g_teste.value("estado", std::string()) == "andamento")
            return {{"erro", "Já há uma impressão de teste sendo preparada."}};
    }
    // a impressora pedida (ou a aberta no programa), entre as conectadas: a mesma lista que a Farm usa
    FarmMaquina maq;
    for (const FarmMaquina& m : farm_maquinas())
        if (dev_id.empty() ? !m.ao_vivo : m.dev_id == dev_id) {
            maq = m;
            break;
        }
    if (!maq.ok)
        return {{"erro", "A impressora não está conectada no programa: conecte antes de mandar o teste."}};
    if (maq.imprimindo)
        return {{"erro", "A impressora está imprimindo agora."}};
    const std::string tid   = "teste-" + std::to_string((long long) std::time(nullptr));
    const fsf::path   pasta = fsf::path(data_dir()) / "filuna" / "teste";
    boost::system::error_code ec;
    fsf::create_directories(pasta, ec);
    const fsf::path stl = pasta / (tid + ".stl");
    if (!gravar_placa_teste(stl))
        return {{"erro", "Não consegui gravar a peça de teste."}};
    {
        // o caminho da Farm pega do índice local o modelo de um projeto feito aqui (não baixa do servidor)
        std::lock_guard<std::mutex> g(g_farm_indice_trava);
        json j = farm_indice_ler();
        j[tid] = utf8_de(stl);
        fsf::create_directories(farm_indice().parent_path(), ec);
        fsf::ofstream o(farm_indice(), std::ios::binary | std::ios::trunc);
        o << j.dump();
    }
    const std::string token = wxGetApp().app_config->get("filuna_token");
    const json        t     = {{"id", tid},           {"material", material.empty() ? std::string("PLA") : material},
                               {"posicao", std::max(1, posicao)}, {"quantidade", 1}, {"arquivo", "teste.stl"}, {"descricao", "Teste Filuna"}};
    teste_estado({{"estado", "andamento"}, {"dev_id", maq.dev_id}, {"etapa", "fatiando e enviando"}});
    std::thread([t, token, maq, tid, stl] {
        std::string erro;
        try {
            FarmAtivo ativo;
            erro = farm_imprimir_mesa(t, token, maq, ativo);
        } catch (const std::exception& e) {
            erro = e.what();
        }
        {
            std::lock_guard<std::mutex> g(g_farm_indice_trava);
            json j = farm_indice_ler();
            j.erase(tid);
            fsf::ofstream o(farm_indice(), std::ios::binary | std::ios::trunc);
            o << j.dump();
        }
        boost::system::error_code e2;
        fsf::remove(stl, e2);
        BOOST_LOG_TRIVIAL(info) << "Filuna: impressão de teste do suporte em " << maq.dev_id << ": " << (erro.empty() ? "enviada" : erro);
        teste_estado(erro.empty() ? json{{"estado", "enviado"}, {"dev_id", maq.dev_id}}
                                  : json{{"estado", "falhou"}, {"dev_id", maq.dev_id}, {"erro", erro}});
    }).detach();
    return {{"ok", true}, {"teste", tid}, {"impressora", maq.dev_id}};
}

json impressao_teste_estado()
{
    std::lock_guard<std::mutex> l(g_teste_trava);
    return g_teste;
}

// ---------------- Origem das impressões (item 18) ----------------
namespace {
struct Envio
{
    std::string dev_id, ip, arquivo, origem;
    long long   em{0};
};
std::mutex         g_envios_trava;
std::vector<Envio> g_envios;
bool               g_envios_lidos{false};
std::string        g_pendente;
long long          g_pendente_ate{0};

fsf::path envios_arquivo() { return fsf::path(data_dir()) / "filuna" / "envios.json"; }

void envios_ler()
{
    if (g_envios_lidos)
        return;
    g_envios_lidos = true;
    fsf::ifstream i(envios_arquivo(), std::ios::binary);
    const json    j = json::parse(std::string(std::istreambuf_iterator<char>(i), std::istreambuf_iterator<char>()), nullptr, false);
    if (!j.is_array())
        return;
    for (const auto& e : j)
        if (e.is_object())
            g_envios.push_back({e.value("dev_id", std::string()), e.value("ip", std::string()), e.value("arquivo", std::string()),
                                e.value("origem", std::string()), e.value("em", 0LL)});
}

void envios_gravar()
{
    json j = json::array();
    for (const Envio& e : g_envios)
        j.push_back({{"dev_id", e.dev_id}, {"ip", e.ip}, {"arquivo", e.arquivo}, {"origem", e.origem}, {"em", e.em}});
    boost::system::error_code ec;
    fsf::create_directories(envios_arquivo().parent_path(), ec);
    fsf::ofstream o(envios_arquivo(), std::ios::binary | std::ios::trunc);
    o << j.dump();
}

// nome comparável: sem pasta, sem extensões de impressão, só letras e números, minúsculo
std::string nome_comparavel(std::string s)
{
    const auto barra = s.find_last_of("/\\");
    if (barra != std::string::npos)
        s = s.substr(barra + 1);
    for (const char* ext : {".gcode.3mf", ".3mf", ".gcode", ".bgcode", ".gco", ".g"})
        if (boost::iends_with(s, ext)) {
            s.resize(s.size() - std::strlen(ext));
            break;
        }
    std::string r;
    for (unsigned char c : s)
        if (std::isalnum(c) || c >= 0x80)
            r += (char) std::tolower(c);
    return r;
}

// "http://192.168.2.175:7125/x" -> "192.168.2.175"
std::string so_o_host(std::string h)
{
    const auto esq = h.find("://");
    if (esq != std::string::npos)
        h = h.substr(esq + 3);
    const auto fim = h.find_first_of(":/?");
    if (fim != std::string::npos)
        h.resize(fim);
    boost::algorithm::to_lower(h);
    return h;
}

const char* nome_da_origem(const std::string& o)
{
    if (o == "ia")
        return "IA da Filuna";
    if (o == "site")
        return "site do Filuna";
    if (o == "farm")
        return "Farm do Filuna";
    if (o == "teste")
        return "impressão de teste do suporte";
    return "botão Imprimir do Filuna Slicer";
}
} // namespace

void envio_pendente(const std::string& origem, int segundos)
{
    std::lock_guard<std::mutex> g(g_envios_trava);
    g_pendente     = origem;
    g_pendente_ate = (long long) std::time(nullptr) + std::max(10, segundos);
}

void envio_marcar(const std::string& dev_id, const std::string& ip, const std::string& arquivo, const std::string& origem)
{
    if (dev_id.empty() && ip.empty())
        return;
    try {
        std::lock_guard<std::mutex> g(g_envios_trava);
        envios_ler();
        const long long agora = (long long) std::time(nullptr);
        std::string     o     = origem;
        if (o.empty() && !g_pendente.empty() && agora <= g_pendente_ate) {
            o = g_pendente;
            g_pendente.clear();
        }
        if (o.empty())
            o = "fatiador";
        g_envios.push_back({dev_id, so_o_host(ip), arquivo, o, agora});
        g_envios.erase(std::remove_if(g_envios.begin(), g_envios.end(), [agora](const Envio& e) { return agora - e.em > 7 * 86400; }),
                       g_envios.end());
        if (g_envios.size() > 200)
            g_envios.erase(g_envios.begin(), g_envios.end() - 200);
        envios_gravar();
        BOOST_LOG_TRIVIAL(info) << "Filuna envio: " << arquivo << " -> " << (dev_id.empty() ? ip : dev_id) << " pelo " << o;
        // 2.5.110 (item 5): último passo do envio — as telas oferecem ligar a vigia (o teste de impressão não pergunta)
        if (o != "teste") {
            const json v = {{"dev_id", dev_id}, {"ip", so_o_host(ip)}, {"peca", arquivo}, {"origem", o}};
            wxGetApp().CallAfter([v] { FilunaPanel::broadcast("vigia.passo_final", v); });
        }
    } catch (const std::exception& e) {
        BOOST_LOG_TRIVIAL(warning) << "Filuna envio: não marcado: " << e.what();
    }
}

json envio_origem(const std::string& dev_id, const std::string& ip, const std::string& peca, bool imprimindo, bool camera, bool pular)
{
    json r = {{"camera", camera}, {"vigia", camera && FilunaCameraIA::vigiando(dev_id)}, {"pausa_auto", camera && FilunaCameraIA::pausa_automatica()}};
    {
        std::lock_guard<std::mutex> g(g_pular_trava);
        const auto                  it = g_pular_visto.find(dev_id);
        r["pular"] = pular || (it != g_pular_visto.end() && it->second);
    }
    r["acompanhando"] = false;
    if (!imprimindo)
        return r;
    // a análise só conta quando a impressão em andamento é a que saiu pelo Filuna (um plano antigo não vale)
    const bool analise = wxGetApp().app_config != nullptr && wxGetApp().app_config->get("filuna_analise") != "0" &&
                         Filuna::Monitor::get().plano(dev_id).has_value();
    std::lock_guard<std::mutex> g(g_envios_trava);
    envios_ler();
    const long long   agora = (long long) std::time(nullptr);
    const std::string alvo  = nome_comparavel(peca), host = so_o_host(ip);
    for (auto it = g_envios.rbegin(); it != g_envios.rend(); ++it) {
        if (!((!dev_id.empty() && it->dev_id == dev_id) || (!host.empty() && it->ip == host)) || agora - it->em > 3 * 86400)
            continue;
        const std::string meu = nome_comparavel(it->arquivo);
        bool              bate;
        if (!alvo.empty() && meu.size() >= 3)
            bate = alvo.find(meu) != std::string::npos || meu.find(alvo) != std::string::npos;
        else
            bate = agora - it->em < 2 * 3600; // a impressora não diz o nome: vale o envio recente
        if (!bate)
            continue;
        r["enviado_filuna"] = true;
        r["acompanhando"]   = analise;
        r["por"]            = it->origem;
        r["por_nome"]       = nome_da_origem(it->origem);
        r["enviado_em"]     = it->em;
        r["arquivo"]        = it->arquivo;
        return r;
    }
    if (alvo.empty()) {
        r["enviado_filuna"] = nullptr; // a impressora não diz o nome do arquivo: não dá para saber
        r["sem_nome"]       = true;
    } else
        r["enviado_filuna"] = false; // imprimindo algo que não saiu por este computador
    return r;
}

bool farm_ligada()
{
    AppConfig* cfg = wxGetApp().app_config;
    return cfg != nullptr && !cfg->get("filuna_token").empty() && cfg->get("filuna_farm_auto") != "0";
}

void farm_ligar(bool ligar)
{
    if (AppConfig* cfg = wxGetApp().app_config) {
        cfg->set("filuna_farm_auto", ligar ? "1" : "0");
        cfg->save();
    }
    if (ligar)
        g_farm_agora = true;
}

int farm_impressoras() { return g_farm_qtd.load(); }

void farm_marcar_escondida(bool escondida) { g_farm_escondida = escondida; }

namespace {
// Pulso da Farm: o site sabe que este computador está rodando a Farm. Se parar de chegar por 5 min com mesas na fila,
// o celular recebe "A Farm parou". Só manda com a Farm ligada; não leva nada do cliente além da versão e do modo.
void farm_pulso()
{
    if (!farm_ligada())
        return;
    const std::string token = wxGetApp().app_config->get("filuna_token");
    farm_http("POST", "/farm-pulso",
              json{{"versao", std::string(SLIC3R_VERSION)}, {"modo", g_farm_escondida ? "bandeja" : "janela"}, {"impressoras", g_farm_qtd.load()}},
              token);
}
} // namespace

void farm_iniciar()
{
    if (g_farm_iniciada.exchange(true))
        return;
    analise_monitor();
    const std::string salvos = wxGetApp().app_config->get("filuna_farm_ativos"), salvo = wxGetApp().app_config->get("filuna_farm_ativo");
    std::thread([salvos, salvo] {
        FarmAtivos ativos = farm_ler_ativos(salvos, salvo);
        std::this_thread::sleep_for(std::chrono::seconds(40));
        long long ultimo_pulso = 0;
        for (;;) {
            try {
                farm_volta(ativos);
            } catch (const std::exception& e) {
                BOOST_LOG_TRIVIAL(warning) << "Filuna Farm: " << e.what();
            } catch (...) {
            }
            const long long agora = (long long) std::time(nullptr);
            if (agora - ultimo_pulso >= 60) {
                ultimo_pulso = agora;
                try {
                    farm_pulso();
                } catch (...) {
                }
            }
            for (int k = 0; k < 20 && !g_farm_agora.exchange(false); ++k)
                std::this_thread::sleep_for(std::chrono::seconds(1));
        }
    }).detach();
}

// ============================================================================================================
// Análise da impressão: amostras de todas as impressoras a cada 5 s para o Filuna::Monitor; o relatório final vai
// para a conta do cliente no site (POST /analises) e fica uma cópia na pasta de dados (filuna/analise/relatorios).
// ============================================================================================================
namespace {

std::atomic<bool> g_analise_iniciada{false};

bool analise_ligada() { return wxGetApp().app_config != nullptr && wxGetApp().app_config->get("filuna_analise") != "0"; }

struct AmostraDe
{
    std::string     dev_id, nome;
    Filuna::Amostra amostra;
};

// Linha da tela: a impressora selecionada (pelo MachineObject) e as acompanhadas em segundo plano (relatório ao vivo).
std::vector<AmostraDe> analise_amostras()
{
    std::vector<AmostraDe> v;
    const double   agora = double(std::time(nullptr));
    DeviceManager* dev   = wxGetApp().getDeviceManager();
    if (dev == nullptr)
        return v;
    std::map<std::string, MachineObject*> todas = dev->get_my_machine_list();
    for (auto& [id, o] : dev->get_local_machinelist())
        todas.emplace(id, o);
    MachineObject* sel = dev->get_selected_machine();
    if (sel != nullptr) {
        json rel = {{"gcode_state", sel->print_status}, {"layer_num", sel->curr_layer}, {"total_layer_num", sel->total_layers},
                    {"mc_percent", sel->mc_print_percent}, {"stg_cur", sel->stage_curr}, {"print_error", sel->print_error},
                    {"mc_remaining_time", sel->mc_left_time > 0 ? sel->mc_left_time / 60 : -1}};
        if (DevExtderSystem* ext = sel->GetExtderSystem()) {
            rel["nozzle_temper"]        = ext->GetNozzleTempCurrent(0);
            rel["nozzle_target_temper"] = ext->GetNozzleTempTarget(0);
        }
        if (DevBed* bed = sel->GetBed()) {
            rel["bed_temper"]        = bed->GetBedTemp();
            rel["bed_target_temper"] = bed->GetBedTempTarget();
        }
        if (DevFan* fan = sel->GetFan())
            rel["cooling_fan_speed"] = std::to_string(fan->GetCoolingFanSpeed());
        if (DevPrintOptions* op = sel->GetPrintOptions())
            rel["spd_lvl"] = int(op->GetPrintingSpeedLevel());
        AmostraDe a{sel->get_dev_id(), sel->get_dev_name(), Filuna::amostra_do_relatorio_bambu(rel, agora)};
        if (!sel->is_online())
            a.amostra.estado = "desligada";
        v.push_back(std::move(a));
    }
    for (const FilunaAoVivo::Ligada& l : FilunaAoVivo::ligadas()) {
        if (sel != nullptr && l.dev_id == sel->get_dev_id())
            continue;
        auto        it   = todas.find(l.dev_id);
        std::string nome = it != todas.end() && it->second != nullptr ? it->second->get_dev_name() : l.dev_id;
        v.push_back({l.dev_id, nome, Filuna::amostra_do_relatorio_bambu(l.relatorio, agora)});
    }
    return v;
}

// Resposta da janela ao site, fora da linha da tela; `depois` roda na linha da tela com o corpo da resposta.
void analise_responder(const std::string& rota, const json& corpo, std::function<void(const json&)> depois)
{
    const std::string token = wxGetApp().app_config->get("filuna_token");
    std::thread([rota, corpo, token, depois] {
        FarmResp r = farm_http("POST", rota, corpo, token);
        const json j = r.status == 200 && r.corpo.is_object() ? r.corpo : json{{"ok", false}};
        wxGetApp().CallAfter([j, depois] { depois(j); });
    }).detach();
}

// Janela do alerta: a mensagem, a foto da mesa (quando a câmera mandou uma recente) e "Como está a impressão?".
// Não trava o programa.
void analise_janela(const std::string& titulo, const std::string& mensagem, const std::string& jpeg, const std::string& link,
                    const std::string& aid)
{
    wxDialog* d = new wxDialog(wxGetApp().mainframe, wxID_ANY, wxString::FromUTF8(titulo), wxDefaultPosition, wxDefaultSize,
                               wxDEFAULT_DIALOG_STYLE | wxSTAY_ON_TOP);
    auto* col = new wxBoxSizer(wxVERTICAL);
    if (!jpeg.empty()) {
        wxMemoryInputStream in(jpeg.data(), jpeg.size());
        wxImage             img;
        if (img.LoadFile(in, wxBITMAP_TYPE_JPEG) && img.IsOk()) {
            const int larg = std::min(560, img.GetWidth());
            img.Rescale(larg, std::max(1, img.GetHeight() * larg / std::max(1, img.GetWidth())), wxIMAGE_QUALITY_HIGH);
            col->Add(new wxStaticBitmap(d, wxID_ANY, wxBitmap(img)), 0, wxALL | wxALIGN_CENTER_HORIZONTAL, 12);
        }
    }
    auto* txt = new wxStaticText(d, wxID_ANY, wxString::FromUTF8(mensagem));
    txt->Wrap(540);
    col->Add(txt, 0, wxLEFT | wxRIGHT | wxBOTTOM, 14);
    if (!aid.empty()) {
        // Como está a impressão? Boa / Ruim. Com Ruim (e a opção ligada na conta) vem a oferta do ajuste de 3 min.
        auto* pergunta = new wxStaticText(d, wxID_ANY, Filuna::trw("Como está a impressão?"));
        pergunta->SetFont(pergunta->GetFont().Bold());
        auto* linha = new wxBoxSizer(wxHORIZONTAL);
        auto* boa   = new wxButton(d, wxID_ANY, Filuna::trw("Boa"));
        auto* ruim  = new wxButton(d, wxID_ANY, Filuna::trw("Ruim"));
        linha->Add(boa, 0, wxRIGHT, 8);
        linha->Add(ruim);
        col->Add(pergunta, 0, wxLEFT | wxRIGHT, 14);
        col->Add(linha, 0, wxALL, 10);
        wxWeakRef<wxDialog> ref(d);
        auto responder = [ref, pergunta, boa, ruim, linha, aid](const std::string& resposta) {
            boa->Disable();
            ruim->Disable();
            analise_responder("/analises/alertas/" + aid + "/resposta", json{{"resposta", resposta}}, [ref, pergunta, boa, ruim, linha, aid, resposta](const json& r) {
                if (!ref)
                    return;
                wxDialog* dd = ref.get();
                boa->Hide();
                ruim->Hide();
                if (!r.value("ok", false)) {
                    pergunta->SetLabel(Filuna::trw("Não foi possível mandar a resposta. Responda pelo site."));
                } else if (r.value("oferecer_ajuste", false)) {
                    pergunta->SetLabel(Filuna::trw("Quer que a Filuna ajuste e acompanhe a impressão por 3 minutos? Ela pode mudar a temperatura do bico e da mesa, a velocidade e a ventoinha, dentro da faixa segura do material, e no fim manda o resumo com a opção de desfazer. Só aceite se você estiver junto da impressora, verificando a impressão."));
                    pergunta->Wrap(540);
                    auto* sim = new wxButton(dd, wxID_ANY, Filuna::trw("Sim, estou junto da impressora"));
                    auto* nao = new wxButton(dd, wxID_ANY, Filuna::trw("Não"));
                    linha->Add(sim, 0, wxRIGHT, 8);
                    linha->Add(nao);
                    auto decidir = [ref, pergunta, sim, nao, aid](const std::string& acao) {
                        sim->Disable();
                        nao->Disable();
                        // "Sim, estou junto da impressora": o clique é a confirmação de presença que o site exige
                        analise_responder("/analises/alertas/" + aid + "/ajuste", json{{"acao", acao}, {"presente", acao == "sim"}},
                                          [ref, pergunta, sim, nao, acao](const json& r2) {
                            if (!ref)
                                return;
                            sim->Hide();
                            nao->Hide();
                            pergunta->SetLabel(Filuna::trw(!r2.value("ok", false) ? "Não foi possível mandar. Responda pelo site."
                                                                  : acao == "sim" ? "A Filuna vai ajustar e acompanhar por 3 minutos. O resumo chega no fim."
                                                                                  : "Tudo bem: a Filuna não vai mexer na impressora."));
                            pergunta->Wrap(540);
                            ref->Layout();
                            ref->Fit();
                        });
                    };
                    sim->Bind(wxEVT_BUTTON, [decidir](wxCommandEvent&) { decidir("sim"); });
                    nao->Bind(wxEVT_BUTTON, [decidir](wxCommandEvent&) { decidir("nao"); });
                } else if (resposta == "boa") {
                    pergunta->SetLabel(Filuna::trw("Obrigado! A Filuna segue acompanhando."));
                } else {
                    pergunta->SetLabel(Filuna::trw(r.value("pode_ligar", false)
                                                              ? "Obrigado. Para a Filuna poder ajustar a impressora numa próxima vez, ligue "
                                                                "\"Deixar a Filuna ajustar minha impressora\" em filuna3d.com › Relatórios."
                                                              : "Obrigado. Confira a peça e decida se segue a impressão."));
                    pergunta->Wrap(540);
                }
                dd->Layout();
                dd->Fit();
            });
        };
        boa->Bind(wxEVT_BUTTON, [responder](wxCommandEvent&) { responder("boa"); });
        ruim->Bind(wxEVT_BUTTON, [responder](wxCommandEvent&) { responder("ruim"); });
    }
    auto* botoes = new wxBoxSizer(wxHORIZONTAL);
    if (!link.empty()) {
        auto* ver = new wxButton(d, wxID_ANY, Filuna::trw("Ver no site"));
        ver->Bind(wxEVT_BUTTON, [link](wxCommandEvent&) { wxLaunchDefaultBrowser(wxString::FromUTF8(link)); });
        botoes->Add(ver, 0, wxRIGHT, 8);
    }
    auto* fechar = new wxButton(d, wxID_OK, Filuna::trw("Fechar"));
    fechar->Bind(wxEVT_BUTTON, [d](wxCommandEvent&) { d->Destroy(); });
    botoes->Add(fechar);
    col->Add(botoes, 0, wxALL | wxALIGN_RIGHT, 12);
    d->Bind(wxEVT_CLOSE_WINDOW, [d](wxCloseEvent&) { d->Destroy(); });
    d->SetSizerAndFit(col);
    d->CentreOnParent();
    d->Show();
    if (wxGetApp().mainframe != nullptr)
        wxGetApp().mainframe->RequestUserAttention();
}

// Alerta da análise: o site junta a foto da mesa (a última da câmera desta impressora), avisa no app, no site e por
// e-mail; aqui a janela mostra o mesmo, com a foto.
void analise_alertar(json alerta, const std::string& ref)
{
    BOOST_LOG_TRIVIAL(warning) << "Filuna análise: alerta (" << alerta.value("tipo", std::string()) << ") " << alerta.value("mensagem", std::string());
    alerta["cadastro_id"] = ref;
    const std::string token = wxGetApp().app_config->get("filuna_token");
    std::string       jpeg, link, aid;
    if (!token.empty()) {
        FarmResp resp = farm_http("POST", "/analises/alertas", alerta, token);
        if (resp.status == 200 && resp.corpo.is_object()) {
            link = resp.corpo.value("link", std::string());
            aid  = resp.corpo.value("id", std::string());
            const std::string foto = resp.corpo.value("foto_url", std::string());
            if (!foto.empty())
                Http::get(foto).timeout_connect(10).timeout_max(30).on_complete([&jpeg](std::string b, unsigned st) {
                    if (st == 200 && b.size() > 3 && (unsigned char) b[0] == 0xFF && (unsigned char) b[1] == 0xD8)
                        jpeg = std::move(b);
                }).perform_sync();
        } else
            BOOST_LOG_TRIVIAL(warning) << "Filuna análise: o site não recebeu o alerta (" << resp.erro << ")";
    }
    const std::string titulo = alerta.value("titulo", Filuna::tr("Impressão fora do previsto")), msg = alerta.value("mensagem", std::string());
    wxGetApp().CallAfter([titulo, msg, jpeg, link, aid] { analise_janela(titulo, msg, jpeg, link, aid); });
}

struct AjusteAtivo
{
    std::string                              dev_id;
    std::unique_ptr<Filuna::AjusteAssistido> ajuste;
    bool                                     terminado{false};
    long long                                fim{0};
};
std::map<std::string, AjusteAtivo> g_ajustes; // por alerta; só a linha do monitor mexe

// Manda os comandos do ajuste para a impressora: a selecionada pelo programa, as outras pelo acompanhamento ao vivo.
bool analise_executar(const std::string& dev_id, const std::vector<Filuna::ComandoImpressora>& cmds)
{
    if (cmds.empty())
        return true;
    int sel = -2;
    na_janela<int>([dev_id, cmds]() -> int {
        DeviceManager* dev = wxGetApp().getDeviceManager();
        MachineObject* o   = dev != nullptr ? dev->get_selected_machine() : nullptr;
        if (o == nullptr || o->get_dev_id() != dev_id)
            return -2; // não é a selecionada
        int rc = 0;
        for (const Filuna::ComandoImpressora& c : cmds) {
            const std::string t = c.texto();
            if (t.rfind("gcode:", 0) == 0)
                rc |= o->publish_gcode(t.substr(6) + "\n");
            else
                rc |= o->command_set_printing_speed(DevPrintingSpeedLevel(c.valor));
        }
        return rc;
    }, sel);
    if (sel != -2)
        return sel == 0;
    bool ok = true;
    for (const Filuna::ComandoImpressora& c : cmds)
        ok = FilunaAoVivo::comando(dev_id, c.texto()) == 0 && ok;
    return ok;
}

// Pedidos do site: começar, parar ou desfazer o ajuste de um alerta (só os das impressoras deste computador).
void analise_pedidos(const std::vector<AmostraDe>& aqui, const std::string& token)
{
    FarmResp r = farm_http("GET", "/analises/ajustes", json(), token);
    if (r.status != 200 || !r.corpo.is_object())
        return;
    for (const auto& p : r.corpo.value("ajustes", json::array())) {
        const std::string aid = texto_de(p, "id"), dev = texto_de(p, "dev_id"), acao = texto_de(p, "acao");
        const bool        meu = std::any_of(aqui.begin(), aqui.end(), [&dev](const AmostraDe& a) { return a.dev_id == dev; });
        if (aid.empty() || !meu)
            continue;
        auto it = g_ajustes.find(aid);
        if (acao == "iniciar" && it == g_ajustes.end()) {
            std::optional<Filuna::PlanoImpressao> plano = Filuna::Monitor::get().plano(dev);
            AjusteAtivo a;
            a.dev_id = dev;
            a.ajuste = std::make_unique<Filuna::AjusteAssistido>(plano ? *plano : Filuna::PlanoImpressao(), texto_de(p, "tipo"),
                                                                 p.value("conferencia", json::object()));
            g_ajustes.emplace(aid, std::move(a));
            farm_http("POST", "/analises/ajustes/" + aid, {{"estado", "em_andamento"}}, token);
            BOOST_LOG_TRIVIAL(warning) << "Filuna ajuste: começou em " << dev << " (alerta " << aid << ")";
        } else if (acao == "parar" && it != g_ajustes.end() && !it->second.terminado) {
            it->second.ajuste->parar(double(std::time(nullptr)));
        } else if (acao == "desfazer" && it != g_ajustes.end() && it->second.terminado) {
            const bool ok = analise_executar(dev, it->second.ajuste->desfazer());
            farm_http("POST", "/analises/ajustes/" + aid, {{"estado", ok ? "desfeito" : "falhou"}}, token);
            g_ajustes.erase(it);
        } else if (acao == "desfazer" && it == g_ajustes.end()) {
            farm_http("POST", "/analises/ajustes/" + aid, {{"estado", "falhou"}}, token); // o programa foi fechado: não sabe o que desfazer
        }
    }
}

// Uma volta dos ajustes em andamento: comandos da rodada e, no fim dos 3 min, o resumo para o site.
void analise_ajustes(const std::vector<AmostraDe>& aqui, const std::string& token)
{
    const long long agora = (long long) std::time(nullptr);
    for (auto it = g_ajustes.begin(); it != g_ajustes.end();) {
        AjusteAtivo& a = it->second;
        if (a.terminado) { // guarda 24 h para o desfazer
            it = agora - a.fim > 86400 ? g_ajustes.erase(it) : std::next(it);
            continue;
        }
        auto am = std::find_if(aqui.begin(), aqui.end(), [&a](const AmostraDe& x) { return x.dev_id == a.dev_id; });
        if (am != aqui.end()) {
            const std::vector<Filuna::ComandoImpressora> cmds = a.ajuste->passo(am->amostra);
            if (!analise_executar(a.dev_id, cmds)) {
                farm_http("POST", "/analises/ajustes/" + it->first, {{"estado", "falhou"}}, token);
                it = g_ajustes.erase(it);
                continue;
            }
            for (const Filuna::ComandoImpressora& c : cmds)
                BOOST_LOG_TRIVIAL(warning) << "Filuna ajuste: " << a.dev_id << " " << c.texto();
        }
        if (a.ajuste->terminou()) {
            const json r = a.ajuste->resumo();
            farm_http("POST", "/analises/ajustes/" + it->first, {{"estado", r.value("estado", std::string("feito"))}, {"resumo", r}}, token);
            a.terminado = true;
            a.fim       = agora;
        }
        ++it;
    }
}

void analise_enviar(const json& r)
{
    const std::string token = wxGetApp().app_config->get("filuna_token");
    BOOST_LOG_TRIVIAL(info) << "Filuna análise: relatório de " << r.value("nome", std::string()) << " nota " << r.value("nota", 0) << " ("
                            << r["ocorrencias"].size() << " ocorrências)";
    if (token.empty())
        return; // sem conta ligada: fica só a cópia no computador
    FarmResp resp = farm_http("POST", "/analises", r, token);
    if (resp.status != 200)
        BOOST_LOG_TRIVIAL(warning) << "Filuna análise: o site não recebeu o relatório (" << resp.erro << ")";
}

} // namespace

void analise_monitor()
{
    if (g_analise_iniciada.exchange(true))
        return;
    Filuna::Monitor::get().pasta(utf8_de(fsf::path(data_dir()) / "filuna" / "analise"));
    std::thread([] {
        std::this_thread::sleep_for(std::chrono::seconds(15));
        unsigned volta = 0;
        for (;;) {
            try {
                std::vector<AmostraDe> v;
                if (analise_ligada() && na_janela<std::vector<AmostraDe>>([] { return analise_amostras(); }, v, 10)) {
                    const std::string token = wxGetApp().app_config->get("filuna_token");
                    if (!token.empty()) {
                        if (++volta % 2 == 0) // pedidos do site a cada 10 s
                            analise_pedidos(v, token);
                        analise_ajustes(v, token);
                    }
                    for (const AmostraDe& a : v) {
                        Filuna::Monitor::Resultado r = Filuna::Monitor::get().amostra(a.dev_id, a.nome, a.amostra);
                        for (json& alerta : r.alertas)
                            analise_alertar(std::move(alerta), wxGetApp().app_config->get("filuna_dispositivo_" + a.dev_id));
                        if (r.relatorio)
                            analise_enviar(*r.relatorio);
                    }
                }
            } catch (const std::exception& e) {
                BOOST_LOG_TRIVIAL(warning) << "Filuna análise: " << e.what();
            } catch (...) {
            }
            std::this_thread::sleep_for(std::chrono::seconds(5));
        }
    }).detach();
}

void analise_comecar(const std::string& dev_id, const std::string& gcode_utf8, const std::string& nome, const std::string& impressora,
                     const std::string& trabalho_id)
{
    if (!analise_ligada() || dev_id.empty())
        return;
    analise_monitor();
    std::thread([=] { // G-code grande leva alguns segundos para ler: fora da linha da tela
        try {
            Filuna::PlanoImpressao plano = Filuna::plano_do_gcode(gcode_utf8);
            BOOST_LOG_TRIVIAL(info) << "Filuna análise: plano de " << nome << " com " << plano.camadas.size() << " camadas";
            Filuna::Monitor::get().comecar(dev_id, plano, nome, impressora, trabalho_id);
        } catch (const std::exception& e) {
            BOOST_LOG_TRIVIAL(warning) << "Filuna análise: plano não lido: " << e.what();
        }
    }).detach();
}


}}} // namespace Slic3r::GUI::FilunaImpressao
