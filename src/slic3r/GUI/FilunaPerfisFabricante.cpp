#include "FilunaPerfisFabricante.hpp"

#include "FilunaChaves.hpp"
#include "FilunaFilamento.hpp"
#include "FilunaIdioma.hpp"
#include "FilunaPanel.hpp"
#include "GUI_App.hpp"
#include "MainFrame.hpp"
#include "Plater.hpp"
#include "Tab.hpp"
#include "libslic3r/AppConfig.hpp"
#include "libslic3r/PresetBundle.hpp"
#include "libslic3r/Semver.hpp"
#include "libslic3r/Utils.hpp"
#include "slic3r/Filuna/FilunaRecursos.hpp"
#include "slic3r/Utils/Http.hpp"

#include <wx/dialog.h>
#include <wx/sizer.h>

#include <boost/filesystem.hpp>
#include <boost/log/trivial.hpp>
#include <boost/nowide/fstream.hpp>

#include <atomic>
#include <cctype>
#include <map>
#include <set>
#include <tuple>
#include <utility>
#include <vector>
#include <cmath>
#include <mutex>
#include <sstream>
#include <stdexcept>
#include <thread>

namespace Slic3r { namespace GUI { namespace FilunaPerfisFabricante {

using nlohmann::json;
namespace fs = boost::filesystem;

namespace {

// A mesma chave pública das correções de perfis (camada 1, PresetUpdater.cpp): o servidor assina com a mesma chave.
constexpr const char* CHAVE_PERFIS = "54e050b44876dfb8738a9913aa323f89b4df4cc20813ba8d7aa8e223706a43b1";
constexpr const char* TIPO         = "perfis_fabricante";

std::mutex        g_trava;
json              g_catalogo; // cache do catálogo em uso
std::atomic<bool> g_perguntando{false};
int               g_entrada = -1;
wxDialog*         g_janela  = nullptr;

json ler_json(const fs::path& p)
{
    boost::nowide::ifstream f(p.string());
    if (!f)
        return json();
    std::stringstream ss;
    ss << f.rdbuf();
    return json::parse(ss.str(), nullptr, false);
}

std::string ler_texto(const fs::path& p)
{
    boost::nowide::ifstream f(p.string(), std::ios::binary);
    if (!f)
        return std::string();
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

fs::path arquivo_servidor() { return fs::path(data_dir()) / "filuna" / "perfis-fabricante.assinado.json"; }

bool valido(const json& doc) { return doc.is_object() && doc.value("tipo", std::string()) == TIPO && doc.contains("itens") && doc["itens"].is_array(); }

// Documento do servidor conferido: {documento (texto exato), assinatura}. Devolve o catálogo ou nulo.
json conferir(const json& pacote)
{
    if (!pacote.is_object() || !pacote.contains("documento") || !pacote["documento"].is_string() || !pacote.contains("assinatura") ||
        !pacote["assinatura"].is_string())
        return json();
    const std::string doc_txt = pacote["documento"].get<std::string>();
    if (!Slic3r::Filuna::Recursos::verificar_ed25519(doc_txt, pacote["assinatura"].get<std::string>(), CHAVE_PERFIS)) {
        BOOST_LOG_TRIVIAL(warning) << "Filuna perfis do fabricante: assinatura inválida, fica a cópia do programa";
        return json();
    }
    const json doc = json::parse(doc_txt, nullptr, false);
    return valido(doc) && Semver::parse(doc.value("versao", std::string())) ? doc : json();
}

json embutido()
{
    const json doc = ler_json(fs::path(resources_dir()) / "filuna" / "perfis-fabricante.json");
    return valido(doc) ? doc : json({{"tipo", TIPO}, {"versao", "0.0.0"}, {"itens", json::array()}});
}

bool mais_novo(const json& a, const json& b)
{
    const auto va = Semver::parse(a.value("versao", std::string())), vb = Semver::parse(b.value("versao", std::string()));
    return va && (!vb || *va > *vb);
}

json carregar()
{
    json base = embutido();
    base["origem"] = "programa";
    json srv       = conferir(ler_json(arquivo_servidor()));
    if (!srv.is_null() && mais_novo(srv, base)) {
        srv["origem"] = "servidor";
        return srv;
    }
    return base;
}

const json* item_por_id(const json& cat, const std::string& id)
{
    for (const json& i : cat["itens"])
        if (i.value("id", std::string()) == id)
            return &i;
    return nullptr;
}

std::string primeiro(const DynamicPrintConfig& c, const char* chave)
{
    if (const auto* s = c.option<ConfigOptionStrings>(chave))
        return s->values.empty() ? std::string() : s->values.front();
    return std::string();
}

// Genérico do material para a impressora em uso: o "Generic <material>" compatível, senão qualquer perfil de sistema
// compatível do mesmo material.
const Preset* base_do_material(const std::string& material)
{
    const PresetCollection& col = wxGetApp().preset_bundle->filaments;
    const Preset*           alt = nullptr;
    for (const Preset& p : col.get_presets()) {
        if (p.is_default || !p.is_system || !p.is_compatible || primeiro(p.config, "filament_type") != material)
            continue;
        if (primeiro(p.config, "filament_vendor") == "Generic" && p.label(false).rfind("Generic " + material, 0) == 0)
            return &p;
        if (alt == nullptr && primeiro(p.config, "filament_vendor") == "Generic")
            alt = &p;
    }
    if (alt == nullptr)
        for (const Preset& p : col.get_presets())
            if (!p.is_default && p.is_system && p.is_compatible && primeiro(p.config, "filament_type") == material)
                return &p;
    return alt;
}

void por_int(DynamicPrintConfig& c, const char* chave, int v)
{
    if (auto* o = c.option<ConfigOptionInts>(chave))
        for (int& x : o->values)
            x = v;
}

// Mesa: 0 no perfil genérico quer dizer "este filamento não vai nesta placa". Só troca as placas que o genérico aceita.
void por_int_se_aceita(DynamicPrintConfig& c, const char* chave, int v)
{
    if (auto* o = c.option<ConfigOptionInts>(chave))
        for (int& x : o->values)
            if (x > 0)
                x = v;
}

void por_float(DynamicPrintConfig& c, const char* chave, double v)
{
    if (auto* o = c.option<ConfigOptionFloats>(chave))
        for (double& x : o->values)
            x = v;
    else
        por_int(c, chave, int(std::lround(v)));
}

bool faixa_ok(const json& f) { return f.is_array() && f.size() == 2 && f[0].is_number() && f[1].is_number(); }

std::string faixa_txt(const json& f)
{
    if (!f.is_array() || f.size() != 2)
        return std::string();
    const std::string a = f[0].is_number() ? std::to_string(f[0].get<int>()) : std::string();
    const std::string b = f[1].is_number() ? std::to_string(f[1].get<int>()) : std::string();
    return a.empty() ? "até " + b : (a == b ? a : a + "–" + b);
}

// Números do fabricante no perfil e a nota que diz de onde vieram (o que é do fabricante e o que ficou genérico).
void preencher(DynamicPrintConfig& cfg, const json& item, const std::string& titulo)
{
    const json* it = &item;
    const std::string marca = it->value("marca", std::string()), produto = it->value("produto", std::string());
    std::vector<std::string> do_fabricante, genericos;
    const json bico = it->value("bico", json());
    if (bico.is_object() && bico.value("valor", json()).is_number()) {
        const int v = bico["valor"].get<int>();
        por_int(cfg, "nozzle_temperature", v);
        por_int(cfg, "nozzle_temperature_initial_layer", v);
        if (faixa_ok(bico.value("faixa", json()))) {
            por_int(cfg, "nozzle_temperature_range_low", bico["faixa"][0].get<int>());
            por_int(cfg, "nozzle_temperature_range_high", bico["faixa"][1].get<int>());
        }
        do_fabricante.push_back("bico " + std::to_string(v) + " °C (fabricante: " + faixa_txt(bico.value("faixa", json())) + " °C)");
    } else
        genericos.push_back("bico");
    const json mesa = it->value("mesa", json());
    if (mesa.is_object() && mesa.value("valor", json()).is_number()) {
        const int v = mesa["valor"].get<int>();
        for (const char* c : {"hot_plate_temp", "hot_plate_temp_initial_layer", "textured_plate_temp", "textured_plate_temp_initial_layer",
                              "eng_plate_temp", "eng_plate_temp_initial_layer"})
            por_int_se_aceita(cfg, c, v);
        do_fabricante.push_back("mesa " + std::to_string(v) + " °C (fabricante: " + faixa_txt(mesa.value("faixa", json())) + " °C)");
    } else
        genericos.push_back("mesa");
    const json fan = it->value("ventoinha", json());
    if (fan.is_object() && faixa_ok(fan.value("faixa", json()))) {
        por_float(cfg, "fan_min_speed", fan["faixa"][0].get<int>());
        por_float(cfg, "fan_max_speed", fan["faixa"][1].get<int>());
        do_fabricante.push_back("ventoinha " + faixa_txt(fan["faixa"]) + "%");
    } else
        genericos.push_back("ventoinha");
    genericos.push_back("fluxo, retração e velocidade máxima");
    if (it->value("densidade", json()).is_number())
        por_float(cfg, "filament_density", (*it)["densidade"].get<double>());
    if (marca != "Generic")
        cfg.option<ConfigOptionStrings>("filament_vendor", true)->values = {marca};
    std::string nota = titulo + marca + " " + produto + ". Fonte: " + it->value("fonte", std::string()) +
                       ". Do fabricante: ";
    for (size_t i = 0; i < do_fabricante.size(); ++i)
        nota += (i ? ", " : "") + do_fabricante[i];
    nota += ". Valor genérico: ";
    for (size_t i = 0; i < genericos.size(); ++i)
        nota += (i ? ", " : "") + genericos[i];
    nota += ".";
    if (auto* n = cfg.option<ConfigOptionStrings>("filament_notes", true)) {
        if (n->values.empty())
            n->values.push_back(nota);
        else
            for (std::string& x : n->values)
                x = nota;
    }
}

json usar(const std::string& id)
{
    if (!FilunaChaves::ligada("perfis_fabricante"))
        throw std::runtime_error(Filuna::tr("Função ainda não liberada."));
    const json  cat = catalogo();
    const json* it  = item_por_id(cat, id);
    if (it == nullptr)
        throw std::runtime_error(Filuna::tr("Perfil não encontrado."));
    GUI_App&          app = wxGetApp();
    PresetBundle&     pb  = *app.preset_bundle;
    PresetCollection& col = pb.filaments;
    Tab*              tab = app.get_tab(Preset::TYPE_FILAMENT);
    const int         k   = g_entrada;
    if (tab == nullptr || k < 0 || k >= int(pb.filament_presets.size()))
        throw std::runtime_error(Filuna::tr("Escolha a entrada de filamento de novo."));
    if (col.current_is_dirty())
        throw std::runtime_error(Filuna::tr("O perfil de filamento aberto tem mudanças não salvas. Salve ou descarte e tente de novo."));
    const std::string material = it->value("material", std::string());
    const Preset*     base     = base_do_material(material);
    if (base == nullptr)
        throw std::runtime_error(Filuna::tr_valores("Esta impressora não tem perfil de {0} para servir de base.", {material}));
    const std::string marca = it->value("marca", std::string()), produto = it->value("produto", std::string());
    const std::string alvo  = marca + " " + produto + " (fabricante) @" + pb.printers.get_selected_preset_base().name;
    const std::string nome_base = base->name;
    const std::vector<std::string> antes = pb.filament_presets;

    // parte do genérico do material (o perfil novo herda dele: o Orca guarda só o que muda)
    if (!app.sidebar().filuna_aplicar_filamento(k, nome_base, std::string()) || !FilunaFilamento::editar_entrada(k))
        throw std::runtime_error(Filuna::tr("Não consegui trocar o filamento na Preparação."));
    DynamicPrintConfig cfg = *tab->get_config();
    preencher(cfg, *it, "Perfil do fabricante (Filuna): ");
    tab->load_config(cfg);
    if (!tab->save_preset(alvo))
        throw std::runtime_error(Filuna::tr("Não consegui salvar o perfil do filamento."));
    // salvar com nome novo troca todos os filamentos que usavam o mesmo perfil: os outros voltam para o deles
    for (int j = 0; j < int(antes.size()) && j < int(pb.filament_presets.size()); ++j)
        if (j != k && pb.filament_presets[j] != antes[j])
            app.sidebar().filuna_aplicar_filamento(j, antes[j], std::string());
    if (pb.filament_presets[k] != alvo)
        app.sidebar().filuna_aplicar_filamento(k, alvo, std::string());
    BOOST_LOG_TRIVIAL(info) << "Filuna perfis do fabricante: " << alvo << " (de " << nome_base << ") na entrada " << k + 1;
    return {{"ok", true}, {"perfil", alvo}, {"base", nome_base}};
}

} // namespace

json catalogo()
{
    std::lock_guard<std::mutex> l(g_trava);
    if (g_catalogo.is_null())
        g_catalogo = carregar();
    return g_catalogo;
}

void atualizar()
{
    if (!FilunaChaves::ligada("perfis_fabricante") || g_perguntando.exchange(true))
        return;
    const std::string base  = filuna_site_base();
    AppConfig*        cfg   = wxGetApp().app_config;
    const std::string token = cfg != nullptr ? cfg->get("filuna_token") : std::string();
    const json        atual = catalogo();
    std::thread([base, token, atual] {
        json pacote;
        Http http = Http::get(base + "/api/slicer/v1/perfis-fabricante");
        http.tls_verify(true);
        http.timeout_connect(8);
        http.timeout_max(30);
        if (!token.empty())
            http.header("Authorization", "Bearer " + token);
        http.on_complete([&](std::string corpo, unsigned status) {
                if (status == 200)
                    pacote = json::parse(corpo, nullptr, false);
            })
            .on_error([](std::string, std::string erro, unsigned status) {
                BOOST_LOG_TRIVIAL(info) << "Filuna perfis do fabricante: sem catálogo novo no servidor (" << status << ") " << erro;
            })
            .perform_sync();
        const json doc = conferir(pacote);
        if (!doc.is_null() && mais_novo(doc, atual)) {
            boost::system::error_code ec;
            fs::create_directories(arquivo_servidor().parent_path(), ec);
            const fs::path tmp = arquivo_servidor().string() + ".tmp";
            {
                boost::nowide::ofstream f(tmp.string(), std::ios::binary | std::ios::trunc);
                f << json({{"documento", pacote["documento"]}, {"assinatura", pacote["assinatura"]}}).dump();
            }
            fs::rename(tmp, arquivo_servidor(), ec);
            BOOST_LOG_TRIVIAL(info) << "Filuna perfis do fabricante: catálogo " << doc.value("versao", std::string()) << " do servidor";
        }
        wxGetApp().CallAfter([] {
            {
                std::lock_guard<std::mutex> l(g_trava);
                g_catalogo = json();
            }
            g_perguntando = false;
        });
    }).detach();
}

bool abrir(int entrada)
{
    if (!FilunaChaves::ligada("perfis_fabricante") || g_janela != nullptr)
        return false;
    g_entrada = entrada;
    atualizar();
    wxDialog dlg(wxGetApp().mainframe, wxID_ANY, wxString::FromUTF8("Perfis dos fabricantes"), wxDefaultPosition,
                 wxGetApp().mainframe->FromDIP(wxSize(760, 760)), wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER);
    dlg.SetBackgroundColour(wxColour(0xF6, 0xF2, 0xEB));
    auto* sizer = new wxBoxSizer(wxVERTICAL);
    sizer->Add(new FilunaPanel(&dlg, "fabricantes.html"), 1, wxEXPAND);
    dlg.SetSizer(sizer);
    dlg.CentreOnParent();
    g_janela   = &dlg;
    const int r = dlg.ShowModal();
    g_janela   = nullptr;
    g_entrada  = -1;
    return r == wxID_OK;
}

std::optional<json> acao(const std::string& nome, const json& d)
{
    if (nome == "fabricante.catalogo") {
        if (!FilunaChaves::ligada("perfis_fabricante"))
            return json{{"ligada", false}, {"itens", json::array()}};
        json r       = catalogo();
        r["ligada"]  = true;
        r["entrada"] = g_entrada + 1;
        return r;
    }
    if (nome == "fabricante.usar") {
        json r = usar(d.value("id", std::string()));
        if (g_janela != nullptr) {
            wxDialog* j = g_janela;
            wxGetApp().CallAfter([j] {
                if (g_janela == j)
                    j->EndModal(wxID_OK);
            });
        }
        return r;
    }
    if (nome == "fabricante.fechar") {
        if (g_janela != nullptr) {
            wxDialog* j = g_janela;
            wxGetApp().CallAfter([j] {
                if (g_janela == j)
                    j->EndModal(wxID_CANCEL);
            });
        }
        return json{{"ok", true}};
    }
    return std::nullopt;
}

namespace {

// Só as letras acentuadas do português e do espanhol (o resto passa igual).
std::string sem_acento(const std::string& texto)
{
    static const std::vector<std::pair<std::string, char>> TROCA = {
        {"á", 'a'}, {"à", 'a'}, {"â", 'a'}, {"ã", 'a'}, {"é", 'e'}, {"ê", 'e'}, {"í", 'i'}, {"ó", 'o'}, {"ô", 'o'}, {"õ", 'o'}, {"ú", 'u'},
        {"ü", 'u'}, {"ç", 'c'}, {"ñ", 'n'}, {"Á", 'A'}, {"À", 'A'}, {"Â", 'A'}, {"Ã", 'A'}, {"É", 'E'}, {"Ê", 'E'}, {"Í", 'I'}, {"Ó", 'O'},
        {"Ô", 'O'}, {"Õ", 'O'}, {"Ú", 'U'}, {"Ç", 'C'}, {"Ñ", 'N'}};
    std::string r = texto;
    for (const auto& [de, para] : TROCA)
        for (size_t p = r.find(de); p != std::string::npos; p = r.find(de, p + 1))
            r.replace(p, de.size(), 1, para);
    return r;
}

// Letras e números em maiúsculas, sem acento ("Voolt 3D" e "voolt3d" viram VOOLT3D).
std::string chave(const std::string& texto)
{
    std::string r;
    const std::string s = sem_acento(texto);
    for (unsigned char c : s)
        if (std::isalnum(c))
            r += char(std::toupper(c));
        else if (c == '+')
            r += '+';
    return r;
}

std::string marca_oficial(const std::string& marca)
{
    static const std::map<std::string, std::string> APELIDOS = {
        {"VOOLT", "VOOLT3D"}, {"VOLT", "VOOLT3D"}, {"VOLTZ", "VOOLT3D"}, {"VOOLT3D", "VOOLT3D"}, {"GTMAX", "GTMAX3D"}, {"NATIONAL", "NATIONAL3D"},
        {"3DLAB", "3DLAB"}, {"3DFILA", "3DFILA"}, {"ESUN3D", "ESUN"}, {"BAMBU", "BAMBULAB"}, {"SUNLU", "SUNLU"}};
    std::string k = chave(marca);
    while (!k.empty() && k.back() == '+')
        k.pop_back();
    const auto a = APELIDOS.find(k);
    return a != APELIDOS.end() ? a->second : k;
}

std::string maiusculas(const std::string& texto)
{
    std::string s = " " + sem_acento(texto) + " ";
    for (char& c : s)
        c = std::isalnum(static_cast<unsigned char>(c)) || c == '+' ? char(std::toupper(static_cast<unsigned char>(c))) : ' ';
    return s;
}

// Acabamento da linha: o que muda o perfil. Velocidade ("High Speed", "Hyper", "Fast") não conta: as marcas usam o
// nome no PLA comum delas.
std::set<std::string> acabamentos(const std::string& texto)
{
    static const std::vector<std::pair<std::string, std::vector<std::string>>> SINAIS = {
        {"SILK", {" SILK ", " VSILK ", " V SILK ", " SEDA "}}, {"MATTE", {" MATTE ", " FOSCO ", " VELVET ", " MACARON "}},
        {"MARBLE", {" MARBLE ", " MARMORE ", " ROCK "}},    {"CETIM", {" CETIM ", " ACETINADO "}},
        {"PLUS", {"+", " PLUS "}},                          {"HF", {" HF ", " HIGH FLUIDITY "}},
        {"TRITAN", {" TRITAN "}},                           {"HT", {" HT "}},
        {"EVO", {" EVO "}},                                 {"DUO", {" DUO ", " DUAL ", " TRI "}},
        {"XT", {" XT "}},                                   {"WP", {" WP "}},
        {"CF", {" CF ", " CARBON ", " CARBONO "}},          {"WOOD", {" WOOD ", " MADEIRA "}},
        {"METAL", {" METAL "}},                             {"BRILHO", {" LUMINOUS ", " GLOW "}},
        {"RAINBOW", {" RAINBOW ", " ARCO "}},               {"TRANSL", {" TRANSL", " TRANSPARENT"}}};
    const std::string    s = maiusculas(texto);
    std::set<std::string> r;
    for (const auto& [nome, sinais] : SINAIS)
        for (const std::string& x : sinais)
            if (s.find(x) != std::string::npos)
                r.insert(nome);
    return r;
}

std::string material_base(const std::string& material)
{
    const std::string s = maiusculas(material);
    for (const char* m : {"PETG", "PCTG", "PLA", "ABS", "ASA", "TPU", "PA", "PC", "HIPS", "PVA"})
        if (s.find(std::string(" ") + m) != std::string::npos)
            return m;
    return {};
}

bool velocidade(const std::string& texto)
{
    const std::string s = maiusculas(texto);
    for (const char* x : {" SPEED ", " HYPER ", " FAST ", " RAPID ", " HS "})
        if (s.find(x) != std::string::npos)
            return true;
    return false;
}

} // namespace

std::optional<json> procurar(const std::string& marca, const std::string& material, const std::string& produto)
{
    const std::string m = marca_oficial(marca), base = material_base(material);
    if (m.empty() || base.empty())
        return std::nullopt;
    const std::string           linha = material + " " + produto;
    const std::set<std::string> quer  = acabamentos(linha);
    const bool                  rapido = velocidade(linha);
    const json                  itens  = catalogo().value("itens", json::array()); // guardado: o achado aponta para dentro dele
    const json*                 achado = nullptr;
    std::tuple<int, int, size_t> nota_achado;
    for (const json& i : itens) {
        if (marca_oficial(i.value("marca", std::string())) != m || i.value("material", std::string()) != base)
            continue;
        const std::string p = i.value("produto", std::string());
        // o mesmo acabamento, nem mais nem menos ("PLA Speed+" é o PLA+ da marca e bate com o PLA+ do estoque). O "+" só
        // desempata: o Silk PLA+ da SUNLU é o Silk dela, e o PLA comum fica com o PLA, não com o PLA+.
        std::set<std::string> tem = acabamentos(p), sem_mais = quer;
        const bool mais_igual = tem.count("PLUS") == quer.count("PLUS");
        tem.erase("PLUS");
        sem_mais.erase("PLUS");
        if (tem != sem_mais)
            continue;
        const std::tuple<int, int, size_t> nota{mais_igual ? 0 : 1, velocidade(p) == rapido ? 0 : 1, p.size()};
        if (achado == nullptr || nota < nota_achado) {
            achado      = &i;
            nota_achado = nota;
        }
    }
    if (achado == nullptr)
        return std::nullopt;
    return std::optional<json>(std::in_place, *achado);
}

json resumo(const json& item)
{
    auto valor = [&item](const char* campo) -> json {
        const json v = item.value(campo, json());
        return v.is_object() && v.value("valor", json()).is_number() ? v["valor"] : json();
    };
    return {{"id", item.value("id", std::string())},       {"marca", item.value("marca", std::string())},
            {"produto", item.value("produto", std::string())}, {"bico", valor("bico")},
            {"mesa", valor("mesa")},                         {"fonte", item.value("fonte", std::string())}};
}

void aplicar(DynamicPrintConfig& cfg, const json& item) { preencher(cfg, item, "Perfil validado Filuna: "); }

bool validado(const DynamicPrintConfig& cfg)
{
    if (const auto* n = cfg.option<ConfigOptionStrings>("filament_notes"))
        for (const std::string& x : n->values)
            if (x.rfind("Perfil validado Filuna: ", 0) == 0 || x.rfind("Perfil do fabricante (Filuna): ", 0) == 0)
                return true;
    return false;
}

}}} // namespace Slic3r::GUI::FilunaPerfisFabricante
