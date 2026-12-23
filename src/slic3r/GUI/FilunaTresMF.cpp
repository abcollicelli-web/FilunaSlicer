#include "FilunaTresMF.hpp"

#include "FilunaAssistente.hpp"
#include "FilunaIdioma.hpp"
#include "FilunaPanel.hpp"
#include "GUI_App.hpp"
#include "MainFrame.hpp"
#include "Plater.hpp"
#include "Tab.hpp"
#include "libslic3r/Preset.hpp"
#include "libslic3r/PresetBundle.hpp"
#include "libslic3r/PrintConfig.hpp"

#include <algorithm>
#include <cmath>
#include <locale>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#include <boost/algorithm/string/predicate.hpp>
#include <boost/filesystem/path.hpp>
#include <boost/log/trivial.hpp>

#include <wx/dialog.h>
#include <wx/sizer.h>

namespace Slic3r { namespace GUI { namespace FilunaTresMF {

namespace {

using json = nlohmann::json;

json        g_dados;          // o que a tela mostra (modo "perguntar" ou "pronto")
json        g_escolha;        // o que o cliente escolheu
wxDialog*   g_janela = nullptr;

// Escolhas do criador que valem em qualquer impressora (o resto vem da impressora do cliente).
const std::vector<std::string>& chaves_do_criador()
{
    static const std::vector<std::string> c{"layer_height", "wall_loops", "sparse_infill_density", "sparse_infill_pattern",
                                            "top_shell_layers", "bottom_shell_layers", "enable_support", "support_type",
                                            "brim_type", "brim_width", "enable_prime_tower", "seam_position"};
    return c;
}

std::string texto_da_opcao(const ConfigOption* o)
{
    if (o == nullptr)
        return std::string();
    return o->serialize();
}

std::string modelo_do_perfil(const Preset& p)
{
    if (const auto* m = p.config.option<ConfigOptionString>("printer_model"); m != nullptr && !m->value.empty())
        return m->value;
    return p.name;
}

// Impressoras do cliente: os perfis de impressora visíveis neste computador, a de agora primeiro, uma por modelo (no máximo 4).
json impressoras_do_cliente(const std::string& do_arquivo)
{
    PresetBundle& pb    = *wxGetApp().preset_bundle;
    json          lista = json::array();
    std::set<std::string> vistos;   // um por modelo (perfis de bicos diferentes da mesma impressora apareciam repetidos)
    const std::string atual = pb.printers.get_selected_preset_name();
    auto por = [&](const Preset& p) {
        const std::string m = modelo_do_perfil(p);
        if (lista.size() >= 4 || vistos.count(m) || p.name == do_arquivo)
            return;
        vistos.insert(m);
        lista.push_back({{"nome", p.name}, {"modelo", modelo_do_perfil(p)}, {"atual", p.name == atual}});
    };
    if (const Preset* p = pb.printers.find_preset(atual, false); p != nullptr && p->is_visible && !p->is_default)
        por(*p);
    for (const Preset& p : pb.printers)
        if (p.is_visible && !p.is_default && !p.is_project_embedded)
            por(p);
    return lista;
}

class Janela : public wxDialog
{
public:
    explicit Janela(wxWindow* pai)
        : wxDialog(pai, wxID_ANY, "Filuna", wxDefaultPosition, pai->FromDIP(wxSize(640, 700)), wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER)
    {
        SetBackgroundColour(wxColour(0xED, 0xEB, 0xF2));
        auto* sizer = new wxBoxSizer(wxVERTICAL);
        sizer->Add(new FilunaPanel(this, "tres-mf.html"), 1, wxEXPAND);
        SetSizer(sizer);
        CentreOnParent();
        g_janela = this;
    }
    ~Janela() override
    {
        if (g_janela == this)
            g_janela = nullptr;
    }
};

void mostrar(wxWindow* pai)
{
    if (pai == nullptr)
        pai = wxGetApp().mainframe;
    if (pai == nullptr)
        return;
    Janela j(pai);
    j.ShowModal();
}

// Filamento do mesmo material compatível com a impressora de agora; prefere o genérico.
std::string filamento_do_tipo(const std::string& tipo)
{
    PresetBundle& pb = *wxGetApp().preset_bundle;
    std::string   achado;
    for (const Preset& p : pb.filaments) {
        if (!p.is_visible || !p.is_compatible || p.is_default)
            continue;
        const auto* t = p.config.option<ConfigOptionStrings>("filament_type");
        if (t == nullptr || t->values.empty() || !boost::iequals(t->values.front(), tipo))
            continue;
        if (boost::icontains(p.name, "Generic") || boost::icontains(p.name, "Genérico"))
            return p.name;
        if (achado.empty())
            achado = p.name;
    }
    return achado;
}

} // namespace

bool cancelou() { return g_escolha.is_object() && g_escolha.value("acao", std::string()) == "cancelar"; }

std::string perguntar(wxWindow* pai, const std::string& arquivo, const std::vector<std::string>& perfis_do_arquivo)
{
    PresetBundle& pb = *wxGetApp().preset_bundle;
    std::string   impressora_do_arquivo;
    for (const std::string& n : perfis_do_arquivo)
        if (pb.printers.find_preset(n, false) == nullptr && impressora_do_arquivo.empty() && pb.filaments.find_preset(n, false) == nullptr)
            impressora_do_arquivo = n;
    g_escolha = json::object();
    json imps = impressoras_do_cliente(std::string());
    if (imps.empty()) {
        g_dados = {{"modo", "sem"}};   // sem impressora do cliente para ajustar: o aviso de sempre
        return std::string();
    }
    g_dados   = {{"modo", "perguntar"},
                 {"arquivo", boost::filesystem::path(arquivo).filename().string()},
                 {"impressora_do_arquivo", impressora_do_arquivo},
                 {"perfis", perfis_do_arquivo},
                 {"impressoras", imps}};
    mostrar(pai);
    BOOST_LOG_TRIVIAL(info) << "Filuna 3MF de outra impressora: " << g_escolha.dump();
    return g_escolha.value("acao", std::string()) == "ajustar" ? g_escolha.value("impressora", std::string()) : std::string();
}

json ajustar(const std::string& impressora)
{
    PresetBundle& pb      = *wxGetApp().preset_bundle;
    json          mudou   = json::array();
    const std::string antes = pb.printers.get_edited_preset().name;

    // 1. o que o criador escolheu (do projeto que acabou de carregar)
    DynamicPrintConfig criador;
    const DynamicPrintConfig& proc = pb.prints.get_edited_preset().config;
    for (const std::string& k : chaves_do_criador())
        if (const ConfigOption* o = proc.option(k))
            criador.set_key_value(k, o->clone());
    std::vector<std::string> tipos, cores;
    const auto* cc = pb.project_config.option<ConfigOptionStrings>("filament_colour");
    for (size_t i = 0; i < pb.filament_presets.size(); ++i) {
        std::string tipo = "PLA";
        if (const Preset* f = pb.filaments.find_preset(pb.filament_presets[i], false))
            if (const auto* t = f->config.option<ConfigOptionStrings>("filament_type"); t != nullptr && !t->values.empty())
                tipo = t->values.front();
        tipos.push_back(tipo);
        cores.push_back(cc != nullptr && i < cc->values.size() ? cc->values[i] : std::string());
    }

    // 2. a impressora do cliente (sem a pergunta de levar ajustes: o Filuna leva só as escolhas do criador, abaixo)
    Tab* tp = wxGetApp().get_tab(Preset::TYPE_PRINTER);
    if (tp == nullptr || pb.printers.find_preset(impressora, false) == nullptr)
        throw std::runtime_error("Impressora não encontrada: " + impressora);
    tp->select_preset(impressora, false, std::string(), true, true);
    mudou.push_back({{"cod", "impressora"}, {"modelo", modelo_do_perfil(pb.printers.get_edited_preset())}, {"antes", antes}});

    // 3. filamentos do mesmo material, compatíveis com ela, com a mesma cor
    int trocados = 0;
    for (size_t i = 0; i < tipos.size() && i < pb.filament_presets.size(); ++i) {
        const std::string nome = filamento_do_tipo(tipos[i]);
        if (nome.empty() || nome == pb.filament_presets[i])
            continue;
        if (wxGetApp().sidebar().filuna_aplicar_filamento(int(i), nome, cores[i]))
            ++trocados;
    }
    if (trocados > 0)
        mudou.push_back({{"cod", "filamentos"}, {"n", trocados}});

    // 4. as escolhas do criador, com a camada dentro do limite do bico
    json valores = json::object();
    double bico  = 0.4;
    if (const auto* n = pb.printers.get_edited_preset().config.option<ConfigOptionFloats>("nozzle_diameter"); n != nullptr && !n->values.empty())
        bico = n->values.front();
    for (const std::string& k : chaves_do_criador()) {
        const ConfigOption* o = criador.option(k);
        const ConfigOption* a = pb.prints.get_edited_preset().config.option(k);
        if (o == nullptr || a == nullptr)
            continue;
        std::string v = texto_da_opcao(o);
        if (k == "layer_height") {
            std::istringstream ler(v);
            ler.imbue(std::locale::classic());
            double h = 0.2;
            ler >> h;
            h = std::clamp(h, std::max(0.04, bico * 0.2), bico * 0.75);
            std::ostringstream es;
            es.imbue(std::locale::classic());
            es << std::round(h * 100.) / 100.;
            v = es.str();
        }
        if (v != texto_da_opcao(a))
            valores[k] = v;
    }
    if (!valores.empty()) {
        try {
            filuna_assistente_acao("processo.ajustar", json{{"valores", valores}});
            mudou.push_back({{"cod", "criador"}, {"n", int(valores.size())}});
        } catch (const std::exception& e) {
            BOOST_LOG_TRIVIAL(warning) << "Filuna 3MF: ajustes do criador: " << e.what();
        }
    }
    mudou.push_back({{"cod", "temperaturas"}});
    BOOST_LOG_TRIVIAL(info) << "Filuna 3MF de outra impressora ajustado para " << impressora << ": " << mudou.dump();

    // 5. uma frase só
    g_dados = {{"modo", "pronto"}, {"impressora", modelo_do_perfil(pb.printers.get_edited_preset())}, {"mudancas", mudou}};
    wxGetApp().CallAfter([] { mostrar(wxGetApp().mainframe); });
    return {{"mudancas", mudou}};
}

std::optional<json> acao(const std::string& nome, const json& dados)
{
    if (nome == "tresmf.dados")
        return g_dados;
    if (nome == "tresmf.escolher") {
        g_escolha = dados.is_object() ? dados : json::object();
        if (g_janela != nullptr)
            g_janela->CallAfter([] {
                if (g_janela != nullptr)
                    g_janela->EndModal(wxID_OK);
            });
        return json{{"ok", true}};
    }
    if (nome == "tresmf.fatiar") {
        if (g_janela != nullptr)
            g_janela->CallAfter([] {
                if (g_janela != nullptr)
                    g_janela->EndModal(wxID_OK);
            });
        wxGetApp().CallAfter([] {
            if (Plater* p = wxGetApp().plater())
                p->reslice();
        });
        return json{{"ok", true}};
    }
    return std::nullopt;
}

}}} // namespace Slic3r::GUI::FilunaTresMF
