#include "FilunaPerfilBobina.hpp"
#include "FilunaPerfisFabricante.hpp"

#include "FilunaDados.hpp"
#include "FilunaDispositivos.hpp"
#include "FilunaFilamento.hpp"
#include "FilunaIdioma.hpp"
#include "FilunaImpressao.hpp"
#include "GUI_App.hpp"
#include "MainFrame.hpp"
#include "MsgDialog.hpp"
#include "Plater.hpp"
#include "Tab.hpp"
#include "DeviceManager.hpp"
#include "DeviceCore/DevFilaSystem.h"
#include "DeviceCore/DevManager.h"
#include "libslic3r/AppConfig.hpp"
#include "libslic3r/PresetBundle.hpp"
#include "slic3r/Filuna/FilunaDb.hpp"
#include "slic3r/Utils/NetworkAgent.hpp"

#include <boost/log/trivial.hpp>
#include <wx/choicdlg.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <functional>
#include <optional>
#include <set>
#include <tuple>
#include <vector>

namespace Slic3r { namespace GUI { namespace FilunaPerfilBobina {

using nlohmann::json;
namespace F = Slic3r::Filuna;

namespace {

// ------------------------------------------------------------------------------------------------ nomes

// Maiúsculas sem acento, só letras, números e '+', com um espaço entre as palavras: "PLA Silk" e "pla-silk" ficam
// iguais, e "PETG Translúcido" vira "PETG TRANSLUCIDO".
std::string normalizar(const std::string& s)
{
    std::string out;
    auto por = [&out](char c) {
        if (c == ' ') {
            if (!out.empty() && out.back() != ' ')
                out += ' ';
        } else
            out += c;
    };
    for (size_t i = 0; i < s.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        if (c == 0xC3 && i + 1 < s.size()) { // letras acentuadas do português (UTF-8)
            const unsigned char d = static_cast<unsigned char>(s[++i]) | 0x20;
            char                l = ' ';
            if (d >= 0xA0 && d <= 0xA5) l = 'A';
            else if (d == 0xA7) l = 'C';
            else if (d >= 0xA8 && d <= 0xAB) l = 'E';
            else if (d >= 0xAC && d <= 0xAF) l = 'I';
            else if (d == 0xB1) l = 'N';
            else if (d >= 0xB2 && d <= 0xB6) l = 'O';
            else if (d >= 0xB9 && d <= 0xBC) l = 'U';
            por(l);
        } else if (std::isalnum(c) || c == '+')
            por(char(std::toupper(c)));
        else
            por(' ');
    }
    while (!out.empty() && out.back() == ' ')
        out.pop_back();
    return out;
}

// "PLA SILK", "PLA+" e "PLA CF" são PLA; a impressora quase sempre só diz o material base.
std::string material_base(const std::string& normalizado)
{
    size_t n = 0;
    while (n < normalizado.size() && std::isalpha(static_cast<unsigned char>(normalizado[n])))
        ++n;
    const std::string b = normalizado.substr(0, n);
    return b == "NYLON" ? std::string("PA") : b;
}

std::string primeira_palavra(const std::string& s) { return s.substr(0, s.find(' ')); }

// O nome do perfil sem a impressora: "Bambu PLA Silk @BBL A1" -> "BAMBU PLA SILK".
std::string apelido(const std::string& nome) { return normalizar(nome.substr(0, nome.find(" @"))); }

std::string valor(const DynamicPrintConfig& c, const std::string& chave)
{
    if (const auto* o = c.option<ConfigOptionStrings>(chave); o != nullptr && !o->values.empty())
        return o->values.front();
    return {};
}

// Os jeitos de o nome do perfil terminar para o material da bobina ("PLA" também é "PLA Basic"; "PLA Fast" também é
// "PLA High Speed").
std::vector<std::string> caudas(const std::string& mat, const std::string& base)
{
    std::vector<std::string> v{mat};
    auto troca = [&](const std::string& de, const std::string& para) {
        const size_t p = mat.find(de);
        if (p != std::string::npos)
            v.push_back(mat.substr(0, p) + para + mat.substr(p + de.size()));
    };
    if (mat == base)
        v.push_back(base + " BASIC");
    if (mat == base + "+")
        v.push_back(base + " PLUS");
    troca("FAST", "HIGH SPEED");
    troca("FAST", "HS");
    troca("TRANSLUCIDO", "TRANSLUCENT");
    troca("SEDA", "SILK");
    troca("FOSCO", "MATTE");
    return v;
}

bool termina_com(const std::string& nome, const std::string& cauda)
{
    if (nome == cauda)
        return true;
    return nome.size() > cauda.size() + 1 && nome.compare(nome.size() - cauda.size(), cauda.size(), cauda) == 0 &&
           nome[nome.size() - cauda.size() - 1] == ' ';
}

bool marca_generica(const std::string& m) { return m.empty() || m == "GENERIC" || m == "GENERICO"; }

// O nome que a bobina mostra na Preparação: "Voolt PLA Silk" (marca + material).
std::string nome_da_bobina(const F::FilunaDb::TipoCadastrado& t)
{
    std::string marca = t.marca;
    if (marca_generica(normalizar(marca)))
        marca.clear();
    const std::string bruto = marca.empty() ? t.material : marca + " " + t.material;
    // Sem os caracteres que o Orca não aceita em nome de perfil (SavePresetDialog) e sem "@", que separa a impressora.
    static const std::string PROIBIDOS = "<>[]:/\\|?*\"";
    std::string n;
    for (const char c : bruto) {
        const char d = PROIBIDOS.find(c) != std::string::npos ? '-' : c == '@' ? ' ' : c;
        if (d == ' ' && (n.empty() || n.back() == ' '))
            continue;
        n += d;
    }
    while (!n.empty() && n.back() == ' ')
        n.pop_back();
    return n.empty() ? std::string("PLA") : n;
}

// A impressora da Preparação como o Orca a usa nos perfis do usuário (a de sistema que ela herda).
std::string impressora_base()
{
    const PresetCollection& imp = wxGetApp().preset_bundle->printers;
    return imp.get_selected_preset_base().name;
}

bool cor_valida(const std::string& c)
{
    if (c.size() != 7 || c[0] != '#')
        return false;
    return std::all_of(c.begin() + 1, c.end(), [](unsigned char ch) { return std::isxdigit(ch) != 0; });
}

std::string cor_maiuscula(std::string c)
{
    std::transform(c.begin(), c.end(), c.begin(), [](unsigned char ch) { return char(std::toupper(ch)); });
    return c.substr(0, 7);
}

std::string cor_do_projeto(int k)
{
    const auto* cores = wxGetApp().preset_bundle->project_config.option<ConfigOptionStrings>("filament_colour");
    return cores != nullptr && k >= 0 && k < int(cores->values.size()) ? cor_maiuscula(cores->values[k]) : std::string();
}

// ------------------------------------------------------------------------------------------------ escolher o perfil

struct Resolucao
{
    const Preset* direto{nullptr}; // usar como está
    const Preset* base{nullptr};   // semelhante para o perfil do usuário com o nome da bobina
    std::string   nome_novo;       // "<marca> <material> @<impressora>"
};

Resolucao resolver(const F::FilunaDb::TipoCadastrado& t)
{
    PresetBundle&     pb  = *wxGetApp().preset_bundle;
    PresetCollection& col = pb.filaments;
    Resolucao         r;
    // (a) o perfil já ligado ao tipo
    if (!t.preset_orca.empty())
        if (const Preset* p = col.find_preset(t.preset_orca, false); p != nullptr && p->name == t.preset_orca && p->is_compatible && !p->is_default) {
            r.direto = p;
            return r;
        }
    std::string marca = normalizar(t.marca);
    if (marca_generica(marca))
        marca.clear();
    const std::string        mat  = normalizar(t.material.empty() ? std::string("PLA") : t.material);
    const std::string        base = material_base(mat);
    const std::vector<std::string> tipos = caudas(mat, base);
    const VendorProfile*     vend   = pb.printers.get_edited_preset_with_vendor_profile().vendor;
    const std::string        vend_n = vend != nullptr ? primeira_palavra(normalizar(vend->name)) : std::string();
    auto mesmo_tipo = [&tipos](const std::string& a) { return std::any_of(tipos.begin(), tipos.end(), [&a](const std::string& c) { return termina_com(a, c); }); };
    // Entre os que passam, o mais próximo da impressora: do mesmo pacote de perfis dela, da marca dela, de sistema e o
    // nome mais curto (o básico da linha).
    auto melhor = [&](const std::function<bool(const Preset&)>& passa) -> const Preset* {
        const Preset* achado = nullptr;
        std::tuple<int, int, int, size_t, std::string> nota_achado;
        for (const Preset& p : col.get_presets()) {
            if (p.is_default || !p.is_compatible || !passa(p))
                continue;
            const auto nota = std::make_tuple(p.vendor == vend ? 0 : 1, !vend_n.empty() && primeira_palavra(normalizar(valor(p.config, "filament_vendor"))) == vend_n ? 0 : 1,
                                              p.is_system ? 0 : 1, p.name.size(), p.name);
            if (achado == nullptr || nota < nota_achado) {
                achado      = &p;
                nota_achado = nota;
            }
        }
        return achado;
    };
    auto generico = [](const Preset& p) { return marca_generica(normalizar(valor(p.config, "filament_vendor"))) || primeira_palavra(apelido(p.name)) == "GENERIC"; };

    // (b) perfil da marca com o mesmo tipo (de sistema ou um do usuário com o nome da bobina, como o que este módulo cria)
    if (!marca.empty()) {
        r.direto = melhor([&](const Preset& p) {
            const std::string a = apelido(p.name);
            const bool        da_marca = a.rfind(marca + " ", 0) == 0 || normalizar(valor(p.config, "filament_vendor")) == marca;
            return da_marca && mesmo_tipo(a);
        });
        if (r.direto != nullptr)
            return r;
    }
    // (c) semelhante de sistema: o mesmo tipo de outra marca, o genérico do tipo, o genérico do material, qualquer um do
    // material. Bobina sem marca começa pelo genérico do tipo.
    auto outra_marca = [&](const Preset& p) { return p.is_system && !generico(p) && mesmo_tipo(apelido(p.name)); };
    auto generico_do_tipo = [&](const Preset& p) { return p.is_system && generico(p) && mesmo_tipo(apelido(p.name)); };
    const Preset* sem = melhor(marca.empty() ? std::function<bool(const Preset&)>(generico_do_tipo) : outra_marca);
    if (sem == nullptr)
        sem = melhor(marca.empty() ? std::function<bool(const Preset&)>(outra_marca) : generico_do_tipo);
    if (sem == nullptr)
        sem = melhor([&](const Preset& p) {
            const std::string a = apelido(p.name);
            return p.is_system && generico(p) && (a == "GENERIC " + base || a == "GENERIC " + base + " BASIC");
        });
    if (sem == nullptr)
        sem = melhor([&](const Preset& p) { return p.is_system && normalizar(valor(p.config, "filament_type")) == base; });
    if (sem == nullptr)
        return r;
    // Sem marca e o semelhante já diz o tipo ("Generic PLA Silk"): é ele mesmo.
    if (marca.empty() && mesmo_tipo(apelido(sem->name))) {
        r.direto = sem;
        return r;
    }
    r.base      = sem;
    r.nome_novo = nome_da_bobina(t) + " @" + impressora_base();
    if (const Preset* ja = col.find_preset(r.nome_novo, false); ja != nullptr && ja->name == r.nome_novo && ja->is_compatible)
        r.direto = ja;
    return r;
}

// Perfil do usuário com o nome da bobina, herdando do semelhante (o Orca guarda só o que difere dele), com a marca da
// bobina e só para esta impressora (como o Orca faz ao salvar um perfil de sistema).
// Com o item do catálogo dos fabricantes (a linha exata da bobina), o perfil sai com os números publicados e a nota
// "Perfil validado Filuna" (o selo nas telas).
const Preset* criar_derivado(const std::string& nome, const Preset& base, const std::string& marca, const std::optional<nlohmann::json>& item = std::nullopt)
{
    GUI_App&          app = wxGetApp();
    PresetBundle&     pb  = *app.preset_bundle;
    PresetCollection& col = pb.filaments;
    if (col.current_is_dirty()) {
        // trocar o perfil aberto agora perderia o que o cliente mudou e não salvou; tenta de novo na próxima vez
        BOOST_LOG_TRIVIAL(info) << "Filuna perfil da bobina: perfil aberto com mudanças não salvas; " << nome << " fica para depois";
        return nullptr;
    }
    const std::string nome_base = base.name; // save_current_preset insere na lista: a referência base deixa de valer
    Preset            copia     = base;
    copia.config.option<ConfigOptionStrings>("filament_vendor", true)->values = {marca_generica(normalizar(marca)) ? std::string("Generic") : marca};
    copia.config.option<ConfigOptionStrings>("compatible_printers", true)->values = {impressora_base()};
    if (auto* cond = copia.config.option<ConfigOptionString>("compatible_printers_condition"))
        cond->value.clear();
    if (item)
        FilunaPerfisFabricante::aplicar(copia.config, *item);
    const std::string antes = col.get_selected_preset_name();
    try {
        col.save_current_preset(nome, false, false, &copia);
    } catch (const std::exception& e) {
        BOOST_LOG_TRIVIAL(error) << "Filuna perfil da bobina: criar " << nome << ": " << e.what();
        col.select_preset_by_name(antes, true);
        return nullptr;
    }
    if (Preset* novo = col.find_preset(nome, false, true); novo != nullptr && novo->name == nome) {
        novo->sync_info = "create"; // sobe para a conta como os perfis salvos pela aba
        if (app.is_user_login() && app.getAgent() != nullptr)
            novo->user_id = app.getAgent()->get_user_id();
        novo->save_info();
    }
    col.select_preset_by_name(antes, true);
    pb.update_compatible(PresetSelectCompatibleType::Never);
    if (Tab* tab = app.get_tab(Preset::TYPE_FILAMENT))
        tab->update_tab_ui();
    BOOST_LOG_TRIVIAL(info) << "Filuna perfil da bobina: criado " << nome << " herdando de " << nome_base
                            << (item ? " (perfil validado: " + item->value("id", std::string()) + ")" : std::string());
    const Preset* p = col.find_preset(nome, false);
    return p != nullptr && p->name == nome ? p : nullptr;
}

// Perfil de sistema que o cliente escondeu da lista: volta a aparecer (como a sincronização com a impressora faz).
void tornar_visivel(const std::string& nome)
{
    PresetBundle& pb = *wxGetApp().preset_bundle;
    if (Preset* p = pb.filaments.find_preset(nome, false, true); p != nullptr && p->is_system && !p->is_visible) {
        p->is_visible = true;
        wxGetApp().app_config->set(AppConfig::SECTION_FILAMENTS, p->name, "true");
    }
}

// Perfil escolhido para a bobina. provisorio: o perfil com o nome da bobina ainda não existe (não deu para criar agora,
// ex.: perfil aberto com mudanças não salvas) e veio o semelhante; não vai para o banco e se tenta de novo depois.
struct Escolhido
{
    std::string nome;
    bool        provisorio{false};
};

Escolhido resolver_nome(const F::FilunaDb::TipoCadastrado& t, bool criar)
{
    const Resolucao r = resolver(t);
    if (r.direto != nullptr) {
        tornar_visivel(r.direto->name);
        return {r.direto->name, false};
    }
    if (r.base == nullptr)
        return {};
    if (criar)
        if (const Preset* p = criar_derivado(r.nome_novo, *r.base, t.marca, FilunaPerfisFabricante::procurar(t.marca, t.material, t.nome_produto)))
            return {p->name, false};
    tornar_visivel(r.base->name); // sem criar (ou não deu agora): o semelhante, que já diz o tipo
    return {r.base->name, true};
}

// Aplicação forçada em que o perfil com o nome da bobina ficou para depois: o vigia a refaz quando der (bobina = a
// que foi ligada, ou vazio para todas).
struct Pendente
{
    bool        ativo{false};
    std::string bobina;
};
Pendente& pendente()
{
    static Pendente p;
    return p;
}

// ------------------------------------------------------------------------------------------------ impressora e entradas

// O que se lembra de cada filamento do projeto: a bobina, o tipo do estoque e o perfil que o automático (ou o seletor
// da Calibração, pela bobina) pôs nele, e se o cliente escolheu à mão depois.
struct Lembranca
{
    std::string bobina, tipo, perfil;
    bool        manual{false};
};
std::map<int, Lembranca>& lembrancas()
{
    static std::map<int, Lembranca> m;
    return m;
}
// Entradas de cada filamento na última sincronização, por impressora (com o número de filamentos de então).
struct Mapa
{
    size_t             n{0};
    std::map<int, int> entradas;
};
std::map<std::string, Mapa>& mapas()
{
    static std::map<std::string, Mapa> m;
    return m;
}
// filament_id que o Filuna gravou em cada entrada da Bambu ("dev|entrada"): é dele, não do cliente na impressora.
std::map<std::string, std::string>& gravados()
{
    static std::map<std::string, std::string> m;
    return m;
}

// Projeto com outro número de filamentos: o que se lembrava dos filamentos não vale mais.
void conferir_projeto()
{
    static size_t n = 0;
    const size_t  agora = wxGetApp().preset_bundle->filament_presets.size();
    if (agora != n) {
        n = agora;
        lembrancas().clear();
        mapas().clear();
    }
}

// Material base do perfil em uso no filamento N do projeto ("PLA", "PETG"…).
std::string material_do_filamento(int k)
{
    const PresetBundle& pb = *wxGetApp().preset_bundle;
    if (k < 0 || k >= int(pb.filament_presets.size()))
        return {};
    const Preset* p = pb.filaments.find_preset(pb.filament_presets[k], false);
    return p != nullptr ? material_base(normalizar(valor(p->config, "filament_type"))) : std::string();
}

MachineObject* selecionada()
{
    DeviceManager* dm = wxGetApp().getDeviceManager();
    MachineObject* o  = dm != nullptr ? dm->get_selected_machine() : nullptr;
    return o != nullptr && o->is_connected() ? o : nullptr;
}

// A impressora conectada é o modelo da Preparação (o mesmo critério do Raio X do fatiador).
bool combina(MachineObject* o)
{
    PresetBundle&     pb     = *wxGetApp().preset_bundle;
    Preset&           pr     = pb.printers.get_edited_preset();
    const std::string modelo = pr.config.has("printer_model") ? pr.config.opt_string("printer_model") : std::string();
    const std::string codigo = pr.get_printer_type(&pb);
    return !o->printer_type.empty() && (o->printer_type == codigo || o->printer_type == modelo);
}

// Entradas do sistema de cores (1.. = unidade*4 + slot + 1), na ordem em que a sincronização as põe no projeto.
std::map<int, DevAmsTray*> bandejas_de(MachineObject* o)
{
    std::map<int, DevAmsTray*> v;
    auto fila = o->GetFilaSystem();
    if (!fila)
        return v;
    for (auto& [ams_id, ams] : fila->GetAmsList()) {
        if (ams == nullptr)
            continue;
        int u = -1;
        try {
            u = std::stoi(ams_id);
        } catch (...) {}
        if (u < 0 || u >= 64)
            continue; // bobina externa e caixas especiais: o estoque não liga bobina a elas
        for (auto& [slot, tray] : ams->GetTrays())
            try {
                if (tray != nullptr)
                    v[u * 4 + std::stoi(slot) + 1] = tray;
            } catch (...) {}
    }
    return v;
}

// Filamento do projeto -> entrada da impressora. Marcas que imprimem o filamento N pela entrada N: direto. Senão o
// que a última sincronização disse ou, só quando o cliente acabou de ligar a bobina (pela_ordem) e há o mesmo número
// de filamentos e de entradas carregadas, na ordem.
std::map<int, int> entradas_do_projeto(const std::string& dev, const std::map<int, DevAmsTray*>& bandejas, bool pela_ordem)
{
    const size_t       n = wxGetApp().preset_bundle->filament_presets.size();
    std::map<int, int> m;
    if (FilunaImpressao::agente_entrada_fixa()) {
        for (size_t k = 0; k < n; ++k)
            m[int(k)] = int(k) + 1;
        return m;
    }
    if (const auto it = mapas().find(dev); it != mapas().end() && it->second.n == n)
        return it->second.entradas;
    if (!pela_ordem)
        return m;
    std::vector<int> carregadas;
    for (const auto& [e, tr] : bandejas)
        if (!tr->m_fila_type.empty() || tr->is_slot_placeholder)
            carregadas.push_back(e);
    if (carregadas.size() == n)
        for (size_t k = 0; k < n; ++k)
            m[int(k)] = carregadas[k];
    return m;
}

// Bobina ligada a cada entrada desta impressora ("impressora:<cadastro ou dev_id>:slot:N").
std::map<int, F::FilunaDb::Bobina> bobinas_da_impressora(F::FilunaDb& db, const std::string& cad, const std::string& dev)
{
    std::map<int, F::FilunaDb::Bobina> m;
    for (const auto& b : db.bobinas())
        for (const std::string& chave : {cad, dev}) {
            const std::string pre = "impressora:" + chave + ":slot:";
            if (chave.empty() || b.local.rfind(pre, 0) != 0)
                continue;
            try {
                m[std::stoi(b.local.substr(pre.size()))] = b;
            } catch (...) {}
        }
    return m;
}

// A impressora diz um perfil de verdade para a entrada (ex.: bobina Bambu com etiqueta, ou o cliente escolheu "Bambu
// PLA Basic" na tela dela): fica o dela. "Generic PLA", vazio ou o perfil que o próprio Filuna gravou não contam.
bool impressora_informa_perfil(const std::string& dev, int entrada, const DevAmsTray& tr, const std::string& nosso)
{
    const std::string& id = tr.setting_id;
    if (id.empty() || id.rfind("FILUNA-", 0) == 0)
        return false;
    if (const auto g = gravados().find(dev + "|" + std::to_string(entrada)); g != gravados().end() && g->second == id)
        return false; // gravado pelo Filuna (ex.: antes de o cliente editar a bobina)
    PresetBundle& pb = *wxGetApp().preset_bundle;
    if (const Preset* p = pb.filaments.find_preset(nosso, false); p != nullptr && p->filament_id == id)
        return false;
    const auto info = pb.get_filament_by_filament_id(id);
    return info.has_value() && !marca_generica(normalizar(info->vendor));
}

// Bambu: grava na entrada o perfil e a cor da bobina, como a janela do AMS do Orca faz (tray_info_idx e temperaturas
// do perfil). Só bobina sem etiqueta da Bambu e com a impressora parada.
void gravar_na_entrada(MachineObject* o, int entrada, const std::string& perfil, const std::string& cor, const DevAmsTray& tr)
{
    if (o->printer_agent_id != "filuna_bambu_lan" && o->printer_agent_id != "bbl")
        return;
    if (DevFilaSystem::IsBBL_Filament(tr.tag_uid) || o->is_in_printing() || entrada < 1)
        return; // bobina com etiqueta da Bambu: a impressora não aceita outro perfil nela
    const Preset* p = wxGetApp().preset_bundle->filaments.find_preset(perfil, false);
    if (p == nullptr || p->filament_id.empty() || !cor_valida(cor))
        return;
    const auto* lo = p->config.option<ConfigOptionInts>("nozzle_temperature_range_low");
    const auto* hi = p->config.option<ConfigOptionInts>("nozzle_temperature_range_high");
    const int   tmin = lo != nullptr && !lo->values.empty() ? lo->values.front() : 0, tmax = hi != nullptr && !hi->values.empty() ? hi->values.front() : 0;
    const std::string tipo = valor(p->config, "filament_type");
    if (tmin <= 0 || tmax <= 0 || tipo.empty())
        return;
    const std::string rgba = cor.substr(1, 6) + "FF";
    if (tr.setting_id == p->filament_id && cor_maiuscula(tr.color).substr(0, 6) == cor_maiuscula(rgba).substr(0, 6))
        return; // a impressora já tem isso
    const int unidade = (entrada - 1) / 4, slot = (entrada - 1) % 4;
    const int r = o->command_ams_filament_settings(unidade, slot, p->filament_id, p->setting_id, cor_maiuscula(rgba.substr(0, 6)) + "FF", tipo, tmin, tmax);
    if (r == 0)
        gravados()[o->get_dev_id() + "|" + std::to_string(entrada)] = p->filament_id;
    BOOST_LOG_TRIVIAL(info) << "Filuna perfil da bobina: entrada " << entrada << " da impressora gravada com " << perfil << " (" << p->filament_id
                            << ", " << cor << "), resposta " << r;
}

// Aplica nos filamentos do projeto os perfis das bobinas ligadas às entradas da impressora selecionada.
// forcar: depois de sincronizar ou de ligar uma bobina (passa por cima do que o automático já tinha feito e da escolha à
// mão); so_bobina: só a entrada desta bobina (e grava na entrada da impressora, quando dá). false quando ficou para
// depois (janela aberta ou perfil com mudanças não salvas).
bool aplicar(bool forcar, const std::string& so_bobina = {})
{
    GUI_App& app = wxGetApp();
    if (app.preset_bundle == nullptr || app.plater() == nullptr || app.preset_bundle->printers.get_edited_preset().printer_technology() != ptFFF)
        return true;
    MachineObject* o = selecionada();
    if (o == nullptr)
        return true;
    if (!combina(o)) {
        BOOST_LOG_TRIVIAL(info) << "Filuna perfil da bobina: a impressora conectada não é a da Preparação; nada a aplicar";
        return true;
    }
    // sozinho (vigia): não mexe com uma janela aberta nem com mudanças não salvas no perfil aberto
    if (!forcar && (app.preset_bundle->filaments.current_is_dirty() || (app.mainframe != nullptr && !app.mainframe->IsEnabled())))
        return false;
    conferir_projeto();
    bool adiado = false;
    try {
        F::FilunaDb&      db  = filuna_db();
        const std::string dev = o->get_dev_id();
        const auto        bobinas = bobinas_da_impressora(db, FilunaDispositivos::cadastro_de(dev), dev);
        if (bobinas.empty())
            return true;
        const auto bandejas = bandejas_de(o);
        // sozinho só com o mapa da sincronização; ao ligar a bobina vale também a ordem das entradas
        const auto mapa = entradas_do_projeto(dev, bandejas, !so_bobina.empty());
        if (mapa.empty()) {
            BOOST_LOG_TRIVIAL(info) << "Filuna perfil da bobina: filamentos do projeto ainda sem entrada (sincronize com a impressora)";
            return true;
        }
        std::map<std::string, F::FilunaDb::TipoCadastrado> tipos;
        for (const auto& t : db.tipos())
            tipos[t.id] = t;
        bool gravou = false;
        for (const auto& [k, entrada] : mapa) {
            const auto b = bobinas.find(entrada);
            const auto tr = bandejas.find(entrada);
            if (b == bobinas.end() || tr == bandejas.end() || tr->second->m_fila_type.empty())
                continue;
            if (!so_bobina.empty() && b->second.id != so_bobina)
                continue;
            auto t = tipos.find(b->second.filamento_tipo_id);
            if (t == tipos.end())
                continue;
            // material diferente do que a impressora lê: a bobina ligada é de antes (a tela Dispositivo pergunta)
            if (material_base(normalizar(tr->second->m_fila_type)) != material_base(normalizar(t->second.material)))
                continue;
            Lembranca& l = lembrancas()[k];
            if (!forcar && (l.manual || l.bobina == b->second.id))
                continue;
            // sozinho, só troca o filamento do projeto que já é do mesmo material da bobina
            if (!forcar && material_do_filamento(k) != material_base(normalizar(t->second.material)))
                continue;
            const Escolhido e = resolver_nome(t->second, true);
            const std::string& nome = e.nome;
            if (nome.empty()) {
                BOOST_LOG_TRIVIAL(info) << "Filuna perfil da bobina: nenhum perfil compatível para " << nome_da_bobina(t->second);
                continue;
            }
            // a bobina que o cliente acabou de ligar ou editar passa por cima do que a impressora diz
            if (so_bobina.empty() && impressora_informa_perfil(dev, entrada, *tr->second, nome)) {
                l = {b->second.id, std::string(), app.preset_bundle->filament_presets[k], false};
                continue;
            }
            std::string cor = cor_maiuscula(t->second.cor_hex);
            if (!cor_valida(cor) && tr->second->color.size() >= 6)
                cor = "#" + cor_maiuscula(tr->second->color.substr(0, 6));
            if (!cor_valida(cor))
                cor.clear();
            const bool igual = app.preset_bundle->filament_presets[k] == nome && (cor.empty() || cor_do_projeto(k) == cor);
            if (!igual && !app.sidebar().filuna_aplicar_filamento(k, nome, cor)) {
                BOOST_LOG_TRIVIAL(warning) << "Filuna perfil da bobina: não consegui pôr " << nome << " no filamento " << k + 1;
                continue;
            }
            if (e.provisorio) {
                // o semelhante fica por enquanto; o perfil com o nome da bobina é criado na próxima leitura
                l      = {std::string(), t->first, nome, false};
                adiado = true;
                continue;
            }
            l = {b->second.id, t->first, nome, false};
            if (t->second.preset_orca.empty()) {
                db.definir_preset_orca(t->first, nome);
                t->second.preset_orca = nome;
                gravou                = true;
            }
            BOOST_LOG_TRIVIAL(info) << "Filuna perfil da bobina: filamento " << k + 1 << " (entrada " << entrada << ") = " << nome << " " << cor;
            if (!so_bobina.empty())
                gravar_na_entrada(o, entrada, nome, cor, *tr->second);
        }
        if (gravou)
            filuna_sync_avisar();
    } catch (const std::exception& e) {
        BOOST_LOG_TRIVIAL(error) << "Filuna perfil da bobina: " << e.what();
    }
    if (forcar)
        pendente() = {adiado, so_bobina};
    return !adiado;
}

// Tipo do estoque do filamento N do projeto, para a calibração ir para o perfil e o tipo certos: o tipo que pôs o perfil
// que ele usa agora (o automático ou o seletor, pela bobina) ou o tipo já ligado a esse perfil. Sempre do mesmo material
// do perfil; depois de uma escolha à mão de outro perfil, nenhum.
std::optional<F::FilunaDb::TipoCadastrado> tipo_do_filamento(F::FilunaDb& db, int k)
{
    const auto& presets = wxGetApp().preset_bundle->filament_presets;
    if (k < 0 || k >= int(presets.size()))
        return std::nullopt;
    const std::string atual = presets[k], material = material_do_filamento(k);
    auto mesmo_material = [&material](const F::FilunaDb::TipoCadastrado& t) { return material_base(normalizar(t.material)) == material; };
    if (const auto l = lembrancas().find(k); l != lembrancas().end() && !l->second.tipo.empty() && l->second.perfil == atual)
        if (auto t = db.tipo(l->second.tipo); t && mesmo_material(*t))
            return t;
    for (const auto& t : db.tipos())
        if (!t.preset_orca.empty() && t.preset_orca == atual && mesmo_material(t))
            return t;
    return std::nullopt;
}

} // namespace

// ================================================================================================ API

std::string perfil_do_tipo(const std::string& tipo_id, bool criar)
{
    try {
        if (const auto t = filuna_db().tipo(tipo_id))
            return resolver_nome(*t, criar).nome;
    } catch (const std::exception& e) {
        BOOST_LOG_TRIVIAL(error) << "Filuna perfil da bobina: " << e.what();
    }
    return {};
}

void preencher_tipo(const std::string& tipo_id, const std::string& dev_id)
{
    if (wxGetApp().preset_bundle == nullptr || wxGetApp().preset_bundle->printers.get_edited_preset().printer_technology() != ptFFF)
        return;
    if (!dev_id.empty()) {
        MachineObject* o = selecionada();
        if (o == nullptr || o->get_dev_id() != dev_id || !combina(o))
            return; // os perfis compatíveis são os da Preparação: grava quando ela for esta impressora
    }
    try {
        F::FilunaDb& db = filuna_db();
        const auto   t  = db.tipo(tipo_id);
        if (!t || !t->preset_orca.empty())
            return;
        const Escolhido e = resolver_nome(*t, true);
        if (e.nome.empty() || e.provisorio)
            return; // sem o perfil com o nome da bobina agora: a ligação da bobina à entrada refaz depois
        const std::string& nome = e.nome;
        db.definir_preset_orca(tipo_id, nome);
        filuna_sync_avisar();
        BOOST_LOG_TRIVIAL(info) << "Filuna perfil da bobina: tipo " << nome_da_bobina(*t) << " ligado a " << nome;
    } catch (const std::exception& e) {
        BOOST_LOG_TRIVIAL(error) << "Filuna perfil da bobina: " << e.what();
    }
}

void apos_sincronizar(const std::map<int, int>& entrada_por_filamento)
{
    MachineObject* o = selecionada();
    if (o == nullptr)
        return;
    conferir_projeto();
    Mapa& m    = mapas()[o->get_dev_id()];
    m.n        = wxGetApp().preset_bundle->filament_presets.size();
    m.entradas = entrada_por_filamento;
    lembrancas().clear(); // a sincronização refez a lista: vale o que a impressora e as bobinas dizem agora
    wxGetApp().CallAfter([] { aplicar(true); });
}

void bobina_ligada(const std::string& bobina_id, const std::string& local)
{
    if (bobina_id.empty() || local.rfind("impressora:", 0) != 0)
        return;
    wxGetApp().CallAfter([bobina_id] { aplicar(true, bobina_id); });
}

void tipo_mudou(const std::string& bobina_id)
{
    if (bobina_id.empty())
        return;
    wxGetApp().CallAfter([bobina_id] { aplicar(true, bobina_id); });
}

void vigiar()
{
    MachineObject* o = selecionada();
    if (o == nullptr || wxGetApp().preset_bundle == nullptr)
        return;
    // Assinatura do que decide o perfil: impressora das duas pontas, entradas lidas e bobinas ligadas.
    std::string sig = o->get_dev_id() + "|" + wxGetApp().preset_bundle->printers.get_edited_preset().name + "|" +
                      std::to_string(wxGetApp().preset_bundle->filament_presets.size());
    for (const auto& [e, tr] : bandejas_de(o))
        sig += "|" + std::to_string(e) + ":" + tr->m_fila_type + ":" + tr->color + ":" + tr->setting_id;
    try {
        const std::string dev = o->get_dev_id();
        for (const auto& [e, b] : bobinas_da_impressora(filuna_db(), FilunaDispositivos::cadastro_de(dev), dev))
            sig += "|b" + std::to_string(e) + ":" + b.id + ":" + b.filamento_tipo_id;
    } catch (const std::exception&) {
        return;
    }
    if (pendente().ativo) { // refaz a aplicação que ficou para depois, quando o perfil aberto já foi salvo
        if (!wxGetApp().preset_bundle->filaments.current_is_dirty() && (wxGetApp().mainframe == nullptr || wxGetApp().mainframe->IsEnabled()))
            aplicar(true, pendente().bobina);
        return;
    }
    static std::string antes;
    if (sig == antes)
        return;
    if (aplicar(false))
        antes = sig; // adiado (janela aberta, perfil sem salvar): tenta de novo na próxima leitura
}

void escolha_manual(int filamento)
{
    const auto& presets = wxGetApp().preset_bundle->filament_presets;
    if (filamento < 0 || filamento >= int(presets.size()))
        return;
    conferir_projeto();
    // o perfil agora é do cliente: o tipo da bobina não vale mais para a calibração deste filamento
    lembrancas()[filamento] = {std::string(), std::string(), presets[filamento], true};
}

void projeto_novo()
{
    lembrancas().clear();
    mapas().clear();
    pendente() = {};
}

json opcoes(int filamento)
{
    PresetBundle& pb = *wxGetApp().preset_bundle;
    const int     n  = int(pb.filament_presets.size());
    if (filamento < 0 || filamento >= n)
        filamento = 0;
    json r = {{"indice", filamento}, {"bobinas", json::array()}, {"perfis", json::array()}};
    if (n == 0)
        return r;
    r["atual"] = pb.filament_presets[filamento];
    r["cor"]   = cor_do_projeto(filamento);
    if (MachineObject* o = selecionada()) {
        try {
            F::FilunaDb&      db  = filuna_db();
            const std::string dev = o->get_dev_id();
            for (const auto& [entrada, b] : bobinas_da_impressora(db, FilunaDispositivos::cadastro_de(dev), dev)) {
                const auto t = db.tipo(b.filamento_tipo_id);
                if (!t)
                    continue;
                json j = {{"tipo_id", t->id},      {"entrada", entrada},          {"nome", nome_da_bobina(*t)},
                          {"codigo", b.codigo},
                          {"cor", t->cor_hex},     {"cor_nome", t->cor_nome},     {"restante_g", std::lround(b.restante_g)},
                          {"perfil", t->preset_orca}};
                r["bobinas"].push_back(j);
            }
        } catch (const std::exception& e) {
            BOOST_LOG_TRIVIAL(warning) << "Filuna perfil da bobina: opções: " << e.what();
        }
    }
    std::vector<std::pair<std::string, std::string>> perfis;
    for (const Preset& p : pb.filaments.get_presets())
        if (!p.is_default && p.is_compatible && p.is_visible)
            perfis.emplace_back(p.label(false), p.name);
    std::sort(perfis.begin(), perfis.end());
    for (const auto& [rotulo, nome] : perfis)
        r["perfis"].push_back({{"nome", nome}, {"rotulo", rotulo}});
    return r;
}

json trocar(int filamento, const std::string& nome, const std::string& tipo_id)
{
    PresetBundle& pb = *wxGetApp().preset_bundle;
    if (filamento < 0 || filamento >= int(pb.filament_presets.size()))
        throw std::runtime_error(Filuna::tr("Esse filamento não está no projeto."));
    std::string perfil = nome, cor;
    if (!tipo_id.empty()) {
        const auto t = filuna_db().tipo(tipo_id);
        if (!t)
            throw std::runtime_error(Filuna::tr("Bobina não encontrada no estoque."));
        const Escolhido e = resolver_nome(*t, true);
        perfil            = e.nome;
        if (perfil.empty())
            throw std::runtime_error(Filuna::tr("Não há perfil de filamento desse material para esta impressora."));
        cor = cor_maiuscula(t->cor_hex);
        if (!cor_valida(cor))
            cor.clear();
        if (t->preset_orca.empty() && !e.provisorio) {
            filuna_db().definir_preset_orca(t->id, perfil);
            filuna_sync_avisar();
        }
    } else {
        const Preset* p = pb.filaments.find_preset(perfil, false);
        if (p == nullptr || p->name != perfil || !p->is_compatible)
            throw std::runtime_error(Filuna::tr("Perfil não encontrado para esta impressora."));
    }
    if (!wxGetApp().sidebar().filuna_aplicar_filamento(filamento, perfil, cor))
        throw std::runtime_error(Filuna::tr("Não consegui trocar o filamento na Preparação."));
    conferir_projeto();
    // escolha do cliente: o automático não troca mais; pela bobina, o tipo dela vale para a calibração
    lembrancas()[filamento] = {std::string(), tipo_id, perfil, true};
    const Preset* p = pb.filaments.find_preset(perfil, false);
    return {{"ok", true}, {"nome", perfil}, {"filamento", p != nullptr ? p->label(false) : perfil}};
}

json gravar_calibracao(int k, const std::string& opcao, double novo)
{
    GUI_App&          app = wxGetApp();
    PresetBundle&     pb  = *app.preset_bundle;
    PresetCollection& col = pb.filaments;
    Tab*              tab = app.get_tab(Preset::TYPE_FILAMENT);
    if (tab == nullptr || k < 0 || k >= int(pb.filament_presets.size()))
        throw std::runtime_error(Filuna::tr("Perfil indisponível."));
    F::FilunaDb& db   = filuna_db();
    const auto   tipo = tipo_do_filamento(db, k);
    std::string  atual = pb.filament_presets[k];
    const Preset* p    = col.find_preset(atual, false);
    if (p == nullptr)
        throw std::runtime_error(Filuna::tr("Perfil indisponível."));
    // Perfil de sistema não se muda: a calibração vai para um perfil do usuário derivado dele (com o nome da bobina,
    // quando o filamento é de uma bobina do estoque), como o Orca faz ao salvar.
    std::string alvo = atual;
    if (!p->is_user())
        alvo = (tipo ? nome_da_bobina(*tipo) : atual.substr(0, atual.find(" @"))) + " @" + impressora_base();
    if (alvo != atual)
        if (const Preset* ja = col.find_preset(alvo, false); ja != nullptr && ja->name == alvo && ja->is_user()) {
            // já existe (ex.: o da bobina): a calibração vai nele
            if (!app.sidebar().filuna_aplicar_filamento(k, alvo, std::string()))
                throw std::runtime_error(Filuna::tr("Não consegui trocar o filamento na Preparação."));
            atual = alvo;
        }
    if (!FilunaFilamento::editar_entrada(k))
        throw std::runtime_error(Filuna::tr("Não consegui abrir o perfil do filamento."));
    DynamicPrintConfig cfg = *tab->get_config();
    if (auto* f = cfg.option<ConfigOptionFloats>(opcao)) {
        for (double& v : f->values)
            v = novo;
    } else if (auto* i = cfg.option<ConfigOptionInts>(opcao)) {
        for (int& v : i->values)
            v = int(std::lround(novo));
        if (opcao == "nozzle_temperature")
            if (auto* primeira = cfg.option<ConfigOptionInts>("nozzle_temperature_initial_layer"))
                for (int& v : primeira->values)
                    v = int(std::lround(novo));
    } else {
        throw std::runtime_error(Filuna::tr("Este perfil não tem esse ajuste."));
    }
    if (alvo != atual && tipo && !marca_generica(normalizar(tipo->marca)))
        cfg.option<ConfigOptionStrings>("filament_vendor", true)->values = {tipo->marca};
    const std::vector<std::string> antes = pb.filament_presets;
    tab->load_config(cfg);
    if (!tab->save_preset(alvo))
        throw std::runtime_error(Filuna::tr("Não consegui salvar o perfil do filamento."));
    // salvar com nome novo troca todos os filamentos que usavam o perfil antigo: os outros voltam para o deles
    for (int j = 0; j < int(antes.size()) && j < int(pb.filament_presets.size()); ++j)
        if (j != k && antes[j] == atual && pb.filament_presets[j] == alvo)
            app.sidebar().filuna_aplicar_filamento(j, atual, std::string());
    if (tipo) { // o tipo pôs este filamento (ou já estava ligado ao perfil): a próxima impressão com a bobina sai calibrada
        db.definir_preset_orca(tipo->id, alvo);
        filuna_sync_avisar();
    }
    Lembranca& l = lembrancas()[k];
    l.perfil     = alvo;
    if (tipo)
        l.tipo = tipo->id;
    const Preset* salvo = col.find_preset(alvo, false);
    BOOST_LOG_TRIVIAL(info) << "Filuna calibração: " << opcao << " = " << novo << " salvo em " << alvo << (tipo ? " (tipo " + tipo->id + ")" : std::string());
    return {{"filamento", salvo != nullptr ? salvo->label(false) : alvo}, {"perfil", alvo}, {"bobina", tipo ? nome_da_bobina(*tipo) : std::string()}};
}


namespace {

int canal(const std::string& hex, size_t p)
{
    try {
        return std::stoi(hex.substr(p, 2), nullptr, 16);
    } catch (...) {
        return -1;
    }
}
// "#7C4B00FF", "7C4B00" -> "7C4B00" (vazio se não for cor)
std::string so_rgb(std::string c)
{
    if (!c.empty() && c.front() == '#')
        c.erase(0, 1);
    if (c.size() < 6)
        return {};
    c.resize(6);
    for (char ch : c)
        if (!std::isxdigit(static_cast<unsigned char>(ch)))
            return {};
    return c;
}
long distancia_cor(const std::string& a, const std::string& b)
{
    const std::string x = so_rgb(a), y = so_rgb(b);
    if (x.empty() || y.empty())
        return 1L << 30;
    long d = 0;
    for (size_t p : {0u, 2u, 4u}) {
        const long k = canal(x, p) - canal(y, p);
        d += k * k;
    }
    return d;
}
// nome simples da cor para a pergunta ("PLA verde")
std::string nome_da_cor(const std::string& cor)
{
    static const std::pair<const char*, const char*> tabela[] = {
        {"161616", "preto"}, {"000000", "preto"}, {"FFFFFF", "branco"}, {"808080", "cinza"}, {"C0C0C0", "prata"},
        {"FF0000", "vermelho"}, {"D32F2F", "vermelho"}, {"FF7F00", "laranja"}, {"FFFF00", "amarelo"}, {"FEF043", "amarelo"},
        {"00A000", "verde"}, {"2E8B57", "verde"}, {"0000FF", "azul"}, {"1565C0", "azul"}, {"87CEEB", "azul-claro"},
        {"800080", "roxo"}, {"FF69B4", "rosa"}, {"7C4B00", "marrom"}, {"8B4513", "marrom"}, {"F5DEB3", "bege"}, {"D4AF37", "dourado"}};
    long        melhor = 1L << 30;
    std::string nome;
    for (const auto& [hex, n] : tabela)
        if (const long d = distancia_cor(cor, hex); d < melhor)
            melhor = d, nome = n;
    return nome;
}

struct Candidata
{
    F::FilunaDb::Bobina         bobina;
    F::FilunaDb::TipoCadastrado tipo;
};

// Todas as bobinas que podem ser a desta entrada: o mesmo material e cor parecida (ou o mesmo tipo da mais parecida), menos
// as que já estão em outra entrada desta impressora. Pela ordem do número.
std::vector<Candidata> candidatas_da_entrada(F::FilunaDb& db, const std::vector<F::FilunaDb::Bobina>& todas, const std::set<std::string>& usadas,
                                             const std::string& material, const std::string& cor, const std::string& tipo_mais_parecido)
{
    std::vector<Candidata> v;
    for (const auto& b : todas) {
        if (usadas.count(b.id))
            continue;
        const auto t = db.tipo(b.filamento_tipo_id);
        if (!t || (!material.empty() && material_base(normalizar(t->material)) != material))
            continue;
        if (b.filamento_tipo_id == tipo_mais_parecido || distancia_cor(cor, t->cor_hex) < 60L * 60)
            v.push_back({b, *t});
    }
    std::sort(v.begin(), v.end(), [](const Candidata& x, const Candidata& y) { return x.bobina.codigo < y.bobina.codigo; });
    return v;
}

// Pergunta qual é a bobina, pelo número. Devolve o id, ou vazio se o cliente não escolheu nenhuma.
std::string escolher_pelo_numero(const std::vector<Candidata>& candidatas, const std::map<std::string, std::string>& nome_imp, int entrada,
                                 const std::string& impressora, const std::string& filamento)
{
    wxArrayString linhas;
    for (const auto& c : candidatas) {
        const std::string pre  = "impressora:";
        std::string       onde = Filuna::tr("guardada");
        if (c.bobina.local.rfind(pre, 0) == 0) {
            const std::string resto = c.bobina.local.substr(pre.size());
            const auto        n     = nome_imp.find(resto.substr(0, resto.find(':')));
            onde = n != nome_imp.end() ? n->second : Filuna::tr("em outra impressora");
        }
        linhas.Add(wxString::FromUTF8(c.bobina.codigo + "  ·  " + nome_da_bobina(c.tipo) + " " + c.tipo.cor_nome + "  ·  " +
                                      std::to_string(std::lround(c.bobina.restante_g)) + " g  ·  " + onde));
    }
    wxSingleChoiceDialog dlg(wxGetApp().mainframe,
                             Filuna::trw_valores("Na entrada {0} da {1} tem um {2}. No seu estoque, {3} bobinas podem ser ela. Qual é?",
                                                 {std::to_string(entrada), impressora, filamento, std::to_string(candidatas.size())}) +
                                 "\n" + Filuna::trw("O número está na etiqueta da bobina e em Meu espaço › Estoque."),
                             Filuna::trw("Qual é a bobina?"), linhas);
    if (dlg.ShowModal() != wxID_OK || dlg.GetSelection() < 0 || dlg.GetSelection() >= int(candidatas.size()))
        return {};
    return candidatas[size_t(dlg.GetSelection())].bobina.id;
}

} // namespace

std::map<int, BobinaNaEntrada> bobinas_nas_entradas(const std::string& dev_id)
{
    std::map<int, BobinaNaEntrada> r;
    std::string                    dev = dev_id;
    if (dev.empty()) {
        MachineObject* o = selecionada();
        if (o == nullptr)
            return r;
        dev = o->get_dev_id();
    }
    try {
        for (const auto& [entrada, b] : bobinas_da_impressora(filuna_db(), FilunaDispositivos::cadastro_de(dev), dev))
            r[entrada] = {b.codigo, b.restante_g};
    } catch (const std::exception& e) {
        BOOST_LOG_TRIVIAL(warning) << "Filuna número da bobina: " << e.what();
    }
    return r;
}

std::map<int, BobinaNaEntrada> bobinas_do_projeto()
{
    std::map<int, BobinaNaEntrada> r;
    MachineObject*                 o = selecionada();
    if (o == nullptr || wxGetApp().preset_bundle == nullptr || !combina(o))
        return r;
    try {
        F::FilunaDb&      db      = filuna_db();
        const std::string dev     = o->get_dev_id();
        const auto        bobinas = bobinas_da_impressora(db, FilunaDispositivos::cadastro_de(dev), dev);
        if (bobinas.empty())
            return r;
        for (const auto& [k, entrada] : entradas_do_projeto(dev, bandejas_de(o), false)) {
            const auto b = bobinas.find(entrada);
            if (b == bobinas.end())
                continue;
            // o cliente pode ter trocado o filamento do projeto depois: o número só aparece se ainda é o mesmo material
            const auto t = db.tipo(b->second.filamento_tipo_id);
            if (t && material_base(normalizar(t->material)) == material_do_filamento(k))
                r[k] = {b->second.codigo, b->second.restante_g};
        }
    } catch (const std::exception& e) {
        BOOST_LOG_TRIVIAL(warning) << "Filuna número da bobina: " << e.what();
    }
    return r;
}

std::string material_para_entrada(int entrada, const std::string& cor)
{
    try {
        F::FilunaDb& db = filuna_db();
        if (MachineObject* o = selecionada()) {
            const std::string dev = o->get_dev_id();
            const auto        lig = bobinas_da_impressora(db, FilunaDispositivos::cadastro_de(dev), dev);
            if (const auto it = lig.find(entrada); it != lig.end())
                if (const auto t = db.tipo(it->second.filamento_tipo_id); t && !material_base(normalizar(t->material)).empty())
                    return material_base(normalizar(t->material));
        }
        long        melhor = 3L * 60 * 60;
        std::string material;
        for (const auto& b : db.bobinas())
            if (const auto t = db.tipo(b.filamento_tipo_id))
                if (const long d = distancia_cor(cor, t->cor_hex); d < melhor && !material_base(normalizar(t->material)).empty())
                    melhor = d, material = material_base(normalizar(t->material));
        if (!material.empty())
            return material;
    } catch (const std::exception& e) {
        BOOST_LOG_TRIVIAL(warning) << "Filuna material da entrada: " << e.what();
    }
    return "PLA";
}

void conferir_entradas_com_estoque()
{
    MachineObject* o = selecionada();
    if (o == nullptr)
        return;
    try {
        F::FilunaDb&      db   = filuna_db();
        const std::string dev  = o->get_dev_id();
        const std::string cad  = FilunaDispositivos::cadastro_de(dev);
        const auto        lig  = bobinas_da_impressora(db, cad, dev);
        std::set<std::string> usadas;
        for (const auto& [e, b] : lig)
            usadas.insert(b.id);
        std::map<std::string, std::string> nome_imp;
        for (const auto& i : db.impressoras())
            nome_imp[i.id] = i.nome;
        const auto todas = db.bobinas();
        for (const auto& [entrada, tr] : bandejas_de(o)) {
            if (tr == nullptr || lig.count(entrada) || so_rgb(tr->color).empty())
                continue;
            const std::string mat = material_base(normalizar(tr->m_fila_type));
            const F::FilunaDb::Bobina* melhor = nullptr;
            std::optional<F::FilunaDb::TipoCadastrado> tipo_melhor;
            long d_melhor = 3L * 60 * 60;
            for (const auto& b : todas) {
                if (usadas.count(b.id))
                    continue;
                const auto t = db.tipo(b.filamento_tipo_id);
                if (!t || (!mat.empty() && material_base(normalizar(t->material)) != mat))
                    continue;
                if (const long d = distancia_cor(tr->color, t->cor_hex); d < d_melhor)
                    d_melhor = d, melhor = &b, tipo_melhor = t;
            }
            if (melhor == nullptr)
                continue;
            // histórico: em que impressora ela estava e os últimos dias em que imprimiu com ela
            std::string hist;
            const std::string pre = "impressora:";
            if (melhor->local.rfind(pre, 0) == 0) {
                const std::string resto = melhor->local.substr(pre.size()), chave = resto.substr(0, resto.find(':'));
                const auto n = nome_imp.find(chave);
                if (n != nome_imp.end() && chave != cad)
                    hist += Filuna::tr_valores("Ela estava na impressora {0}.", {n->second}) + " ";
            }
            std::set<std::string> dias;
            for (const auto& ev : db.eventos_da_bobina(melhor->id))
                if (ev.tipo == "consumo" && ev.criado_em.size() >= 10)
                    dias.insert(ev.criado_em.substr(8, 2) + "/" + ev.criado_em.substr(5, 2));
            if (!dias.empty()) {
                std::string lista;
                int         k = 0;
                for (auto it = dias.rbegin(); it != dias.rend() && k < 3; ++it, ++k)
                    lista += (lista.empty() ? "" : ", ") + *it;
                hist += Filuna::tr_valores("Você imprimiu com ela nos dias {0}.", {lista});
            }
            // 2.5.122: com mais de uma bobina parecida no estoque, perguntar por uma só não ajuda (o cliente dizia "não" e a
            // certa nunca aparecia): a lista mostra todas, com o número, quanto resta e onde cada uma está.
            const std::string cor_lida = tr->color; // a leitura pode mudar enquanto a janela está aberta
            if (const auto podem_ser = candidatas_da_entrada(db, todas, usadas, mat, cor_lida, melhor->filamento_tipo_id); podem_ser.size() > 1) {
                const std::string qual_e = escolher_pelo_numero(podem_ser, nome_imp, entrada, o->get_dev_name(),
                                                                (mat.empty() ? material_base(normalizar(tipo_melhor->material)) : mat) + " " +
                                                                    Filuna::tr(nome_da_cor(cor_lida)));
                if (qual_e.empty()) {
                    // a mesma lembrança do "não" que a sincronização automática consulta
                    wxGetApp().app_config->set("filuna_bobinas_recusadas", dev + ":" + std::to_string(entrada), so_rgb(cor_lida) + "|" + melhor->id);
                    continue;
                }
                const std::string onde_fica = "impressora:" + (cad.empty() ? dev : cad) + ":slot:" + std::to_string(entrada);
                db.definir_local(qual_e, onde_fica);
                usadas.insert(qual_e);
                bobina_ligada(qual_e, onde_fica);
                continue;
            }
            const std::string material_txt = mat.empty() ? material_base(normalizar(tipo_melhor->material)) : mat;
            const std::string bobina_txt   = tipo_melhor->marca + " " + tipo_melhor->material + " " + tipo_melhor->cor_nome +
                                             (melhor->codigo.empty() ? std::string() : " (" + melhor->codigo + ")");
            MessageDialog dlg(wxGetApp().mainframe,
                              Filuna::trw_valores("Identificamos que na entrada {0} da {1} tem um {2} {3}.\n\nConfirma que é a bobina {4} do seu estoque?",
                                                  {std::to_string(entrada), o->get_dev_name(), material_txt, nome_da_cor(tr->color), bobina_txt}) +
                                  (hist.empty() ? wxString() : wxString::FromUTF8("\n\n" + hist)),
                              Filuna::trw("Filamento da impressora"), wxYES_NO | wxICON_QUESTION);
            if (dlg.ShowModal() != wxID_YES)
                continue;
            const std::string local = "impressora:" + (cad.empty() ? dev : cad) + ":slot:" + std::to_string(entrada);
            db.definir_local(melhor->id, local);
            usadas.insert(melhor->id);
            bobina_ligada(melhor->id, local);
        }
    } catch (const std::exception& e) {
        BOOST_LOG_TRIVIAL(error) << "Filuna conferir entradas com o estoque: " << e.what();
    }
}

}}} // namespace Slic3r::GUI::FilunaPerfilBobina
