#include "FilunaImpressao.hpp"
#include "FilunaAssistente.hpp"
#include "CAD/DesignPanel.hpp"
#include "FilunaBlender.hpp"
#include "FilunaFilamento.hpp"
#include "FilunaIdioma.hpp"

#include "FilunaPanel.hpp"
#include "FilunaPerfilBobina.hpp"
#include "GLCanvas3D.hpp"
#include "GLToolbar.hpp"
#include "Selection.hpp"
#include "libslic3r/CustomGCode.hpp"
#include "libslic3r/MeshBoolean.hpp"
#include "libslic3r/CutUtils.hpp"
#include "libslic3r/Emboss.hpp"
#include "libslic3r/TextConfiguration.hpp"
#include "libslic3r/TriangleSelector.hpp"
#include "libslic3r/QuadricEdgeCollapse.hpp"
#include "libslic3r/Slicing.hpp"
#include "libslic3r/Utils.hpp"
#include "GUI.hpp"
#include "GUI_App.hpp"
#include "GUI_ObjectList.hpp"
#include "MainFrame.hpp"
#include "PartPlate.hpp"
#include "Plater.hpp"
#include "Tab.hpp"
#include "Jobs/Worker.hpp"

#include "libslic3r/Model.hpp"
#include "libslic3r/Print.hpp"
#include "libslic3r/PresetBundle.hpp"
#include "libslic3r/Format/ProjectStrategy.hpp"

#include "Widgets/WebView.hpp"

#include <map>
#include <boost/algorithm/string/predicate.hpp>
#include <boost/filesystem.hpp>
#include <wx/clipbrd.h>
#include <wx/dialog.h>
#include <wx/dirdlg.h>
#include <wx/sizer.h>
#include <wx/uri.h>
#include <wx/webview.h>
#include <wx/display.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <ctime>
#include <locale>
#include <set>
#include <sstream>
#include <thread>

namespace Slic3r { namespace GUI {

using nlohmann::json;
namespace fs = boost::filesystem;

namespace {

// Ajustes do processo que o assistente pode ler e mudar, com o intervalo aceito para os números. Fora desta lista
// nada muda, venha o pedido da tela ou da IA.
struct Ajuste
{
    const char* chave;
    double      minimo;
    double      maximo; // minimo == maximo: valor de lista (o Orca recusa o que não existir)
};
const Ajuste AJUSTES[] = {
    {"enable_support", 0, 0},          {"support_type", 0, 0},          {"support_threshold_angle", 0, 90},
    {"brim_type", 0, 0},               {"brim_width", 0, 20},           {"wall_loops", 1, 12},
    {"sparse_infill_density", 0, 100}, {"sparse_infill_pattern", 0, 0}, {"layer_height", 0.04, 0.8},
    {"top_shell_layers", 0, 30},       {"bottom_shell_layers", 0, 30},  {"initial_layer_print_height", 0.05, 0.8},
};

const Ajuste* ajuste(const std::string& chave)
{
    for (const Ajuste& a : AJUSTES)
        if (chave == a.chave)
            return &a;
    return nullptr;
}

// o cliente estava na aba Design quando o painel do Assistente abriu (e quando)
std::pair<bool, std::chrono::steady_clock::time_point> g_estava_no_design{false, {}};

Plater& mesa()
{
    Plater* plater = wxGetApp().plater();
    if (plater == nullptr)
        throw std::runtime_error("A Preparação ainda não abriu.");
    return *plater;
}

Tab& aba_processo()
{
    Tab* tab = wxGetApp().get_tab(Preset::TYPE_PRINT);
    if (tab == nullptr || tab->get_config() == nullptr)
        throw std::runtime_error("Os ajustes do processo ainda não abriram.");
    return *tab;
}

json ler_processo()
{
    const DynamicPrintConfig& cfg = *aba_processo().get_config();
    json valores = json::object();
    for (const Ajuste& a : AJUSTES)
        if (const ConfigOption* opt = cfg.option(a.chave))
            valores[a.chave] = opt->serialize();
    return valores;
}

// Ajuste que nunca muda por aqui: o que roda programa ou escreve G-code próprio no computador do cliente.
bool ajuste_travado(const std::string& chave)
{
    return chave.find("gcode") != std::string::npos || chave.find("post_process") != std::string::npos ||
           chave == "filename_format" || chave.find("script") != std::string::npos;
}

// Placa de impressão (curr_bed_type): o mesmo caminho do seletor de placa da tela, e as mesas do projeto que traziam
// placa própria (3MF de outro fatiador) passam a seguir a escolhida — com placa própria, trocar no seletor não mudava
// nada (relato da Priscila, AD5X, 13/12/2026). Aceita o nome do Orca ("Textured PEI Plate") ou o número.
json trocar_placa(const std::string& valor)
{
    const ConfigOptionDef* def = print_config_def.get("curr_bed_type");
    BedType                bt  = btCount;
    if (def != nullptr && def->enum_keys_map != nullptr)
        for (const auto& [nome, v] : *def->enum_keys_map)
            if (boost::iequals(nome, valor) || std::to_string(v) == valor)
                bt = (BedType) v;
    if (bt == btCount || bt == btDefault)
        throw std::runtime_error("Placa desconhecida: \"" + valor + "\". Use, por exemplo, Textured PEI Plate, Cool Plate, Engineering Plate ou High Temp Plate.");
    Plater&             p    = mesa();
    PresetBundle&       pb   = *wxGetApp().preset_bundle;
    DynamicPrintConfig& proj = pb.project_config;
    const BedType       antes = proj.opt_enum<BedType>("curr_bed_type");
    proj.set_key_value("curr_bed_type", new ConfigOptionEnum<BedType>(bt));
    for (PartPlate* placa : p.get_partplate_list().get_plate_list())
        if (placa != nullptr && placa->get_bed_type() != btDefault)
            placa->set_bed_type(btDefault);
    p.sidebar().set_bed_type_accord_combox(bt);
    if (AppConfig* cfg = wxGetApp().app_config) {
        cfg->set("curr_bed_type", std::to_string(int(bt)));
        cfg->set_printer_setting(pb.printers.get_selected_preset_name(), "curr_bed_type", std::to_string(int(bt)));
    }
    p.on_bed_type_change(bt);
    p.update_project_dirty_from_presets();
    p.on_config_change(pb.full_config());
    return {{"curr_bed_type", {{"antes", int(antes)}, {"agora", int(bt)}}}};
}

// Muda os ajustes pedidos de uma vez (como se o cliente tivesse mudado na lateral) e devolve os valores de antes, para o
// Desfazer da tela. Vale qualquer ajuste do Processo ou do Filamento (temperatura, velocidade, ventilador, retração…);
// os da lista AJUSTES ainda têm o intervalo conferido; os outros, o próprio Orca recusa se o valor não servir.
json ajustar_processo(const json& pedidos)
{
    if (!pedidos.is_object() || pedidos.empty())
        throw std::runtime_error("Nenhum ajuste pedido.");
    const auto&        do_processo = Preset::print_options();
    const auto&        do_filamento = Preset::filament_options();
    Tab*               tabs[2]      = {&aba_processo(), wxGetApp().get_tab(Preset::TYPE_FILAMENT)};
    // 2.5.122 (item 27): temperatura, fluxo… vão para o filamento da peça. A aba podia estar no filamento de outra entrada,
    // e o ajuste não chegava à impressão.
    if (std::any_of(pedidos.items().begin(), pedidos.items().end(), [&](const auto& it) {
            return std::find(do_processo.begin(), do_processo.end(), it.key()) == do_processo.end() &&
                   std::find(do_filamento.begin(), do_filamento.end(), it.key()) != do_filamento.end();
        })) {
        PresetBundle& b     = *wxGetApp().preset_bundle;
        const int     usada = filuna_indice_da_peca();
        if (usada >= 0 && usada < int(b.filament_presets.size()) && b.filament_presets[usada] != b.filaments.get_selected_preset_name()) {
            if (b.filaments.current_is_dirty())   // trocar aqui abriria uma pergunta na tela do cliente
                throw std::runtime_error("O filamento \"" + b.filaments.get_selected_preset_name() +
                                         "\" tem mudanças não salvas. Salve ou descarte antes de ajustar o filamento da peça.");
            if (!FilunaFilamento::editar_entrada(usada))
                throw std::runtime_error("Não consegui abrir o filamento da peça.");
        }
    }
    DynamicPrintConfig mudancas[2];
    json               antes = json::object();
    json placa;
    for (const auto& [chave, bruto] : pedidos.items()) {
        if (chave == "curr_bed_type") {   // placa: não é ajuste do Processo nem do Filamento (é do projeto)
            placa = trocar_placa(bruto.is_string() ? bruto.get<std::string>() : bruto.dump());
            continue;
        }
        if (ajuste_travado(chave))
            throw std::runtime_error("Por segurança o assistente não muda \"" + chave + "\".");
        const int qual = std::find(do_processo.begin(), do_processo.end(), chave) != do_processo.end()   ? 0
                         : std::find(do_filamento.begin(), do_filamento.end(), chave) != do_filamento.end() ? 1
                                                                                                        : -1;
        if (qual < 0 || tabs[qual] == nullptr || tabs[qual]->get_config() == nullptr)
            throw std::runtime_error("Ajuste desconhecido no Processo e no Filamento: \"" + chave + "\".");
        std::string valor = bruto.is_string() ? bruto.get<std::string>() : bruto.dump();
        if (bruto.is_boolean())
            valor = bruto.get<bool>() ? "1" : "0";
        if (const Ajuste* a = ajuste(chave); a != nullptr && a->minimo < a->maximo) {
            // número com ponto, sem depender do idioma do Windows (com vírgula decimal, strtod lia "0.24" como 0)
            std::istringstream ler(valor);
            ler.imbue(std::locale::classic());
            double n = 0.;
            ler >> n;
            if (ler.fail() || n < a->minimo || n > a->maximo)
                throw std::runtime_error("Valor fora do aceito para \"" + chave + "\": " + valor);
        }
        const ConfigOption* atual = tabs[qual]->get_config()->option(chave);
        if (atual == nullptr)
            throw std::runtime_error("Ajuste \"" + chave + "\" não existe neste perfil.");
        // listas por extrusora (temperatura, fluxo…): um valor só vale para todas
        if (atual->is_vector() && valor.find(',') == std::string::npos) {
            const size_t n = static_cast<const ConfigOptionVectorBase*>(atual)->size();
            std::string  v = valor;
            for (size_t i = 1; i < n; ++i)
                v += "," + valor;
            valor = v;
        }
        try {
            mudancas[qual].set_deserialize_strict(chave, valor);
        } catch (const std::exception&) {
            throw std::runtime_error("Valor não aceito para \"" + chave + "\": " + valor);
        }
        antes[chave] = atual->serialize();
    }
    for (int i = 0; i < 2; ++i)
        if (!mudancas[i].empty()) {
            tabs[i]->load_config(mudancas[i]);
            mesa().on_config_change(*tabs[i]->get_config());
        }
    json r = {{"antes", antes}, {"valores", ler_processo()}};
    if (!placa.is_null())
        r["placa"] = placa;
    return r;
}

// Depois de trocar a impressora ou o filamento: o processo de antes continua, se ainda serve para a impressora. Se ele não
// serve ou caiu no "Default Setting" (que não é de nenhuma impressora), entra o recomendado dela, ou o primeiro que serve.
// Devolve o nome do processo que ficou.
std::string conferir_processo(const std::string& antes)
{
    PresetBundle& b   = *wxGetApp().preset_bundle;
    Tab*          tab = wxGetApp().get_tab(Preset::TYPE_PRINT);
    auto          agora = [&b]() -> const Preset& { return b.prints.get_edited_preset(); };
    if (tab == nullptr || b.printers.get_edited_preset().printer_technology() != ptFFF)
        return agora().name;
    auto serve = [&b](const std::string& nome) {
        const Preset* p = nome.empty() ? nullptr : b.prints.find_preset(nome, false);
        return p != nullptr && p->name == nome && !p->is_default && p->is_compatible;
    };
    if (agora().name == antes ? !agora().is_default : !serve(antes) && !agora().is_default)
        return agora().name;
    std::string alvo = serve(antes) ? antes : std::string();
    if (alvo.empty()) {
        const auto& impressora = b.printers.get_edited_preset().config;
        if (impressora.has("default_print_profile") && serve(impressora.opt_string("default_print_profile")))
            alvo = impressora.opt_string("default_print_profile");
    }
    if (alvo.empty())
        for (const Preset& p : b.prints)
            if (p.is_visible && serve(p.name)) {
                alvo = p.name;
                break;
            }
    if (!alvo.empty() && tab->select_preset(alvo))
        BOOST_LOG_TRIVIAL(info) << "Filuna Assistente: processo " << antes << " -> " << agora().name;
    return agora().name;
}

// Troca impressora, filamento (o da peça) ou perfil de processo pelo nome do perfil, como na lateral.
json trocar_perfil(const std::string& tipo, const std::string& nome)
{
    const Preset::Type t = tipo == "impressora" ? Preset::TYPE_PRINTER : tipo == "filamento" ? Preset::TYPE_FILAMENT
                         : tipo == "processo"   ? Preset::TYPE_PRINT
                                                : Preset::TYPE_INVALID;
    if (t == Preset::TYPE_INVALID)
        throw std::runtime_error("Tipo de perfil: impressora, filamento ou processo.");
    PresetCollection& col = t == Preset::TYPE_PRINTER ? wxGetApp().preset_bundle->printers
                          : t == Preset::TYPE_FILAMENT ? wxGetApp().preset_bundle->filaments
                                                       : wxGetApp().preset_bundle->prints;
    const Preset* p = col.find_preset(nome, false);
    if (p == nullptr || !p->is_visible)
        throw std::runtime_error("Perfil não encontrado: " + nome);
    Tab* tab = wxGetApp().get_tab(t);
    if (tab == nullptr)
        throw std::runtime_error("Os perfis ainda não abriram.");
    PresetBundle&     b              = *wxGetApp().preset_bundle;
    const std::string processo_antes = b.prints.get_edited_preset().name;
    // projeto com vários filamentos: escolher só na aba não muda o filamento da peça; vai pela lista da lateral
    if (t == Preset::TYPE_FILAMENT && b.filament_presets.size() > 1) {
        if (!p->is_compatible)
            throw std::runtime_error("Este filamento não serve para a impressora atual: " + nome);
        if (!wxGetApp().sidebar().filuna_aplicar_filamento(filuna_indice_da_peca(), nome, std::string()))
            throw std::runtime_error("Não consegui trocar o filamento na Preparação.");
        FilunaPerfilBobina::escolha_manual(filuna_indice_da_peca());
    } else {
        // "ok" só quando a troca aconteceu (o cliente pode ter cancelado o aviso de mudanças não salvas)
        const bool trocou = tab->select_preset(nome);
        if (!trocou || col.get_edited_preset().name != nome)
            throw std::runtime_error("O perfil não foi trocado: " + nome);
    }
    json r = {{"ok", true}, {"tipo", tipo}, {"nome", nome}};
    if (t != Preset::TYPE_PRINT) {
        const std::string processo = conferir_processo(processo_antes);
        r["processo"]              = processo;
        if (processo != processo_antes)
            r["aviso"] = Filuna::tr_valores("O processo \"{0}\" não serve para a impressora atual; ficou \"{1}\".", {processo_antes, processo});
    }
    return r;
}

// Perfis que dá para escolher agora (os compatíveis com a impressora atual), para a IA trocar pelo nome.
json perfis_disponiveis()
{
    PresetBundle& b     = *wxGetApp().preset_bundle;
    auto          lista = [](const PresetCollection& col, bool so_compat) {
        json l = json::array();
        for (const Preset& p : col)
            if (p.is_visible && (!so_compat || p.is_compatible) && l.size() < 60)
                l.push_back(p.name);
        return l;
    };
    return {{"impressora_atual", b.printers.get_edited_preset().name},
            {"filamento_atual", filuna_filamento_da_peca().name},
            {"processo_atual", b.prints.get_edited_preset().name},
            {"impressoras", lista(b.printers, false)},
            {"filamentos", lista(b.filaments, true)},
            {"processos", lista(b.prints, true)}};
}

// Cópias que não estão inteiras dentro de nenhuma mesa, pela regra do fatiador. No projeto cada mesa tem a sua posição.
int copias_fora_das_mesas(PartPlateList& mesas, const ModelObject& obj, int indice)
{
    if (!obj.printable)
        return 0;
    int fora = 0;
    for (int j = 0; j < int(obj.instances.size()); ++j) {
        if (!obj.instances[j]->printable)
            continue;
        BoundingBoxf3 caixa  = obj.instance_convex_hull_bounding_box(j);
        bool          dentro = false;
        for (int m = 0; m < mesas.get_plate_count() && !dentro; ++m)
            dentro = !mesas.get_plate(m)->check_outside(indice, j, &caixa);
        if (!dentro)
            ++fora;
    }
    return fora;
}

// Conferência da peça antes de fatiar: o que dá para ver só pela malha, sem fatiar.
json partes_da_peca(const ModelObject& obj)
{
    json partes = json::array();
    for (const ModelVolume* v : obj.volumes) {
        const char* tipo = v->is_model_part() ? "peca" : v->is_negative_volume() ? "negativo" : v->is_modifier() ? "modificador"
                         : v->is_support_enforcer() ? "forcar_suporte" : v->is_support_blocker() ? "bloquear_suporte" : "outro";
        partes.push_back({{"nome", v->name},
                          {"tipo", tipo},
                          {"entrada", v->config.has("extruder") ? v->config.opt_int("extruder") : 0},
                          {"pintada_cor", v->is_mm_painted()},
                          {"suporte_pintado", v->is_fdm_support_painted()},
                          {"costura_pintada", v->is_seam_painted()}});
    }
    return partes;
}

json analisar_pecas()
{
    Plater&              plater  = mesa();
    PresetBundle&        bundle  = *wxGetApp().preset_bundle;
    const DynamicPrintConfig& impressora = bundle.printers.get_edited_preset().config;
    BoundingBoxf         area;
    if (const auto* pts = impressora.option<ConfigOptionPoints>("printable_area"))
        for (const Vec2d& p : pts->values)
            area.merge(p);
    const double altura_max = impressora.opt_float("printable_height");
    const DynamicPrintConfig& proc = *aba_processo().get_config();
    const bool   com_suporte = proc.opt_bool("enable_support");
    const bool   com_aba     = proc.option("brim_type") != nullptr && proc.option("brim_type")->serialize() != "no_brim";

    json lista = json::array();
    for (int indice = 0; indice < int(plater.model().objects.size()); ++indice) {
        const ModelObject* obj = plater.model().objects[indice];
        if (obj->instances.empty())
            continue;
        TriangleMesh malha = obj->raw_mesh();
        malha.transform(obj->instances.front()->get_matrix());
        const indexed_triangle_set& its = malha.its;
        float z_min = std::numeric_limits<float>::max(), z_max = std::numeric_limits<float>::lowest();
        for (const Vec3f& v : its.vertices) {
            z_min = std::min(z_min, v.z());
            z_max = std::max(z_max, v.z());
        }
        double no_ar = 0., base = 0.;
        for (const Vec3i32& f : its.indices) {
            const Vec3f& a = its.vertices[f[0]];
            const Vec3f& b = its.vertices[f[1]];
            const Vec3f& c = its.vertices[f[2]];
            const Vec3f  n = (b - a).cross(c - a);
            const double area_face = 0.5 * n.norm();
            if (area_face <= 0.)
                continue;
            const double nz    = n.z() / (2. * area_face);
            const float  menor = std::min({a.z(), b.z(), c.z()});
            if (menor < z_min + 0.05f) {
                if (nz < -0.99)
                    base += area_face; // face deitada na mesa
            } else if (nz < -0.7071) {
                no_ar += area_face; // voltada para baixo, mais de 45° fora do prumo, longe da mesa
            }
        }
        const TriangleMeshStats  st      = obj->get_object_stl_stats();
        const BoundingBoxf3      caixa   = obj->instance_bounding_box(0);
        const double             altura  = z_max - z_min;
        const int fora = copias_fora_das_mesas(plater.get_partplate_list(), *obj, indice);
        lista.push_back({{"nome", obj->name},
                         {"indice", indice},
                         {"copias_fora", fora},
                         {"tamanho_mm", {caixa.size().x(), caixa.size().y(), altura}},
                         {"bordas_abertas", st.open_edges},
                         {"reparados", st.repaired_errors.edges_fixed + st.repaired_errors.degenerate_facets + st.repaired_errors.facets_removed +
                                           st.repaired_errors.facets_reversed + st.repaired_errors.backwards_edges},
                         {"cabe_na_mesa", fora == 0},
                         {"area_no_ar_mm2", std::round(no_ar)},
                         {"area_base_mm2", std::round(base)},
                         // alta e de base estreita: tomba ou solta da mesa no meio da impressão
                         {"base_pequena", altura > 15. && altura > 3. * std::sqrt(std::max(base, 1.)) && base < 600.},
                         {"escala_porcento", std::round(obj->instances.front()->get_scaling_factor().x() * 1000.) / 10.},
                         {"copias", obj->instances.size()},
                         {"posicao_mm", {std::round(caixa.center().x() * 10.) / 10., std::round(caixa.center().y() * 10.) / 10.}},
                         {"entrada", obj->config.has("extruder") ? obj->config.opt_int("extruder") : 1},
                         {"partes", partes_da_peca(*obj)},
                         {"pintada_cor", obj->is_mm_painted()},
                         {"camadas_variaveis", !obj->layer_height_profile.empty()}});
    }
    // filamentos (entradas) da Preparação, com a cor e o tipo
    json filamentos = json::array();
    const auto* cores = bundle.project_config.option<ConfigOptionStrings>("filament_colour");
    for (size_t f = 0; f < bundle.filament_presets.size(); ++f) {
        const Preset* fp = bundle.filaments.find_preset(bundle.filament_presets[f]);
        filamentos.push_back({{"entrada", f + 1},
                              {"nome", bundle.filament_presets[f]},
                              {"cor", cores != nullptr && f < cores->values.size() ? cores->values[f] : std::string()},
                              {"tipo", fp != nullptr && fp->config.has("filament_type") ? fp->config.option("filament_type")->serialize() : std::string()}});
    }
    PartPlateList& mesas = plater.get_partplate_list();
    const auto* placa = bundle.project_config.option("curr_bed_type");
    return {{"pecas", lista},
            {"filamentos", filamentos},
            {"mesas", {{"total", mesas.get_plate_count()}, {"atual", mesas.get_curr_plate_index() + 1}}},
            {"placa", placa != nullptr ? placa->serialize() : std::string()},
            {"ferramentas", {"escalar", "escalar_eixos", "girar", "mover", "centralizar", "copias", "espelhar", "orientar", "arrumar",
                             "cortar", "booleana", "separar", "agrupar", "texto", "pintar", "suporte_pintar", "costura_pintar",
                             "simplificar", "camadas_variaveis", "nova_mesa", "mover_para_mesa", "uma_por_mesa", "costura", "blender", "filamento_da_peca", "pausa", "ordem",
                             "remover", "desfazer"}},
            {"mesa_mm", area.defined ? json{area.size().x(), area.size().y(), altura_max} : json()},
            {"impressora", bundle.printers.get_edited_preset().name},
            {"com_suporte", com_suporte},
            {"com_aba", com_aba},
            {"processo", ler_processo()}};
}

// Orienta só a peça pedida ou, sem peça, só as da mesa aberta. O orientar do Orca gira o projeto inteiro quando a seleção
// está vazia, então sem seleção confirmada nada roda.
void orientar_pecas(Plater& plater, int peca)
{
    const ModelObjectPtrs& objetos = plater.model().objects;
    PartPlate*             aberta  = plater.get_partplate_list().get_curr_plate();
    std::vector<int>       alvo;
    for (int i = 0; i < int(objetos.size()); ++i)
        for (int j = 0; j < int(objetos[i]->instances.size()); ++j)
            if (peca >= 0 ? i == peca : aberta->contain_instance(i, j)) {
                alvo.push_back(i);
                break;
            }
    Selection& selecao = plater.canvas3D()->get_selection();
    selecao.remove_all();
    for (const int i : alvo)
        selecao.add_object(unsigned(i), false);
    if (alvo.empty() || selecao.get_content().size() != alvo.size()) {
        BOOST_LOG_TRIVIAL(warning) << "Assistente: orientar sem peça selecionada; nada foi girado";
        return;
    }
    plater.set_prepare_state(Job::JobPrepareState::PREPARE_STATE_DEFAULT);
    plater.orient();
}

// Mexe nas peças da mesa como o cliente mexeria (cada comando vira um passo do Desfazer, Ctrl+Z):
//   escalar  {fator} ou {maior_lado_mm}   girar {eixo: x|y|z, graus}   copias {quantidade: total de cópias}
// "peca" = índice da peça (0 = primeira); ausente ou -1 = todas.
// Pinta faces das partes da peça (cor = entrada N; suporte e costura = forçar) pelo critério pedido, em coordenadas do
// mundo: "tudo", "topo", "base", "lados", "frente", "atras", "acima" (altura_mm) ou "abaixo" (altura_mm).
int pintar_faces(ModelObject& obj, FacetsAnnotation ModelVolume::*campo, EnforcerBlockerType estado, const std::string& onde, double z_corte)
{
    int pintadas = 0;
    const Transform3d inst = obj.instances.front()->get_matrix();
    for (ModelVolume* v : obj.volumes) {
        if (!v->is_model_part())
            continue;
        const Transform3d  t   = inst * v->get_matrix();
        const Matrix3d     rn  = t.linear().inverse().transpose();
        const auto&        its = v->mesh().its;
        TriangleSelector   sel(v->mesh());
        // começa do que já estava pintado nessa camada (pintar não apaga o resto)
        sel.deserialize((v->*campo).get_data(), false);
        for (int f = 0; f < int(its.indices.size()); ++f) {
            const Vec3i32& i = its.indices[f];
            const Vec3d a = t * its.vertices[i[0]].cast<double>(), b = t * its.vertices[i[1]].cast<double>(),
                        c = t * its.vertices[i[2]].cast<double>();
            const Vec3d n  = (rn * (its.vertices[i[1]] - its.vertices[i[0]]).cast<double>()
                                     .cross((its.vertices[i[2]] - its.vertices[i[0]]).cast<double>())).normalized();
            const double zc = (a.z() + b.z() + c.z()) / 3.;
            bool sim = false;
            if (onde == "tudo") sim = true;
            else if (onde == "topo") sim = n.z() > 0.7071;
            else if (onde == "base") sim = n.z() < -0.7071;
            else if (onde == "lados") sim = std::abs(n.z()) <= 0.7071;
            else if (onde == "frente") sim = n.y() < -0.7071;
            else if (onde == "atras") sim = n.y() > 0.7071;
            else if (onde == "acima") sim = zc >= z_corte;
            else if (onde == "abaixo") sim = zc < z_corte;
            else if (onde == "pendurado") sim = n.z() < -std::cos(z_corte * M_PI / 180.) && std::min({a.z(), b.z(), c.z()}) > 0.2;
            else throw std::runtime_error("Pintar: onde = tudo, topo, base, lados, frente, atras, acima, abaixo.");
            if (sim) {
                sel.set_facet(f, estado);
                ++pintadas;
            }
        }
        (v->*campo).set(sel);
    }
    return pintadas;
}

// Texto em relevo (sai da peça) ou gravado (entra nela), na frente ou no topo, centralizado, com a fonte que vem no programa.
void texto_na_peca(Plater& plater, ModelObject& obj, const json& d)
{
    const std::string texto = d.value("texto", std::string());
    if (texto.empty() || texto.size() > 120)
        throw std::runtime_error("Texto: de 1 a 120 letras.");
    const double altura = std::clamp(d.value("altura_mm", 10.), 2., 200.);
    const double prof   = std::clamp(d.value("profundidade_mm", 1.), 0.2, 20.);
    const bool   gravar = d.value("modo", std::string("relevo")) == "gravado";
    const std::string face = d.value("face", std::string("frente"));
    if (face != "frente" && face != "topo" && face != "atras")
        throw std::runtime_error("Texto: face frente, atras ou topo.");
    const std::string fonte = resources_dir() + "/fonts/HarmonyOS_Sans_SC_Bold.ttf";
    Emboss::FontFileWithCache font(Emboss::create_font_file(fonte.c_str()));
    if (!font.has_value())
        throw std::runtime_error("Fonte do texto não encontrada no programa.");
    FontProp fp;
    fp.size_in_mm = float(altura);
    HealedExPolygons formas = Emboss::text2shapes(font, texto.c_str(), fp);
    if (formas.expolygons.empty())
        throw std::runtime_error("Não deu para desenhar esse texto com a fonte do programa.");
    const double escala = Emboss::get_text_shape_scale(fp, *font.font_file);
    Emboss::ProjectTransform proj(std::make_unique<Emboss::ProjectZ>(prof / escala),
                                  Transform3d(Eigen::Scaling(escala)));
    TriangleMesh m(Emboss::polygons2model(formas.expolygons, proj));
    if (m.empty())
        throw std::runtime_error("O texto não virou malha.");
    // o texto nasce deitado (relevo para +Z); vira para a face pedida
    if (face == "frente")
        m.transform(Transform3d(Eigen::AngleAxisd(M_PI / 2., Vec3d::UnitX())));     // relevo para -Y
    else if (face == "atras")
        m.transform(Transform3d(Eigen::AngleAxisd(-M_PI / 2., Vec3d::UnitX()) * Eigen::AngleAxisd(M_PI, Vec3d::UnitZ())));
    const BoundingBoxf3 bp = obj.instance_bounding_box(0);
    BoundingBoxf3       bt = m.bounding_box();
    Vec3d alvo = bp.center() - bt.center();
    const double dentro = gravar ? prof : 0.2;   // gravado entra a profundidade toda; relevo encosta 0,2 mm para colar
    if (face == "topo")
        alvo.z() = bp.max.z() - dentro - bt.min.z();
    else if (face == "frente")
        alvo.y() = bp.min.y() + dentro - bt.max.y();
    else
        alvo.y() = bp.max.y() - dentro - bt.min.y();
    if (face != "topo" && d.contains("altura_centro_mm"))
        alvo.z() = bp.min.z() + d.value("altura_centro_mm", 0.) - bt.center().z();
    m.translate(alvo.cast<float>());
    m.transform(obj.instances.front()->get_matrix().inverse());
    plater.take_snapshot("Assistente: texto na peça");
    ModelVolume* v = obj.add_volume(std::move(m), gravar ? ModelVolumeType::NEGATIVE_VOLUME : ModelVolumeType::MODEL_PART);
    v->name = "Texto: " + texto;
    if (!gravar && d.value("entrada", 0) > 0)
        v->config.set_key_value("extruder", new ConfigOptionInt(d.value("entrada", 0)));
    obj.invalidate_bounding_box();
}

json comando_na_mesa(const json& d)
{
    Plater&            plater = mesa();
    Model&             model  = plater.model();
    const std::string  acao   = d.value("acao", std::string());
    const int          peca   = d.value("peca", -1);
    if (model.objects.empty() && acao != "blender" && acao != "nova_mesa")
        throw std::runtime_error("Coloque um modelo na mesa primeiro.");
    if (peca >= int(model.objects.size()))
        throw std::runtime_error("Essa peça não existe na mesa.");
    std::vector<size_t> alvos;
    for (size_t i = 0; i < model.objects.size(); ++i)
        if (peca < 0 || int(i) == peca)
            alvos.push_back(i);

    if (acao == "escalar") {
        plater.take_snapshot("Assistente: escala");
        for (size_t i : alvos) {
            ModelObject* obj = model.objects[i];
            double       f   = d.value("fator", 0.);
            if (d.contains("maior_lado_mm")) {
                const Vec3d  t     = obj->instance_bounding_box(0).size();
                const double maior = std::max({t.x(), t.y(), t.z()});
                if (maior <= 0.)
                    continue;
                f = d.value("maior_lado_mm", 0.) / maior;
            }
            if (!(f >= 0.05 && f <= 20.))
                throw std::runtime_error("Escala fora do aceito (de 5% a 2000%).");
            for (ModelInstance* inst : obj->instances)
                inst->set_scaling_factor(inst->get_scaling_factor() * f);
            obj->invalidate_bounding_box();
            obj->ensure_on_bed();
        }
        plater.changed_objects(alvos);
    } else if (acao == "girar") {
        const std::string eixo  = d.value("eixo", std::string("z"));
        const double      graus = d.value("graus", 0.);
        if (std::abs(graus) > 360. || (eixo != "x" && eixo != "y" && eixo != "z"))
            throw std::runtime_error("Giro inválido: eixo x, y ou z e até 360 graus.");
        const Vec3d   vetor = eixo == "x" ? Vec3d::UnitX() : eixo == "y" ? Vec3d::UnitY() : Vec3d::UnitZ();
        const Matrix3d rot  = Eigen::AngleAxisd(graus * M_PI / 180., vetor).toRotationMatrix();
        plater.take_snapshot("Assistente: girar");
        for (size_t i : alvos) {
            ModelObject* obj = model.objects[i];
            for (ModelInstance* inst : obj->instances)
                inst->rotate(rot);
            obj->invalidate_bounding_box();
            obj->ensure_on_bed();
        }
        plater.changed_objects(alvos);
    } else if (acao == "copias") {
        const int total = d.value("quantidade", 1);
        if (total < 1 || total > 50)
            throw std::runtime_error("Quantidade de cópias de 1 a 50.");
        for (size_t i : alvos) {
            const int atual = int(model.objects[i]->instances.size());
            if (total == atual)
                continue;
            plater.canvas3D()->get_selection().add_object(unsigned(i), true);
            if (total > atual)
                plater.increase_instances(size_t(total - atual));
            else
                plater.decrease_instances(size_t(atual - total));
        }
    } else if (acao == "espelhar") {
        const std::string eixo = d.value("eixo", std::string("x"));
        if (eixo != "x" && eixo != "y" && eixo != "z")
            throw std::runtime_error("Espelhar: eixo x, y ou z.");
        plater.take_snapshot("Assistente: espelhar");
        for (size_t i : alvos) {
            model.objects[i]->mirror(eixo == "x" ? X : eixo == "y" ? Y : Z);
            model.objects[i]->invalidate_bounding_box();
            model.objects[i]->ensure_on_bed();
        }
        plater.changed_objects(alvos);
    } else if (acao == "mover") {
        // em mm, no plano da mesa (positivo = direita / fundo)
        const double dx = d.value("x", d.value("x_mm", 0.)), dy = d.value("y", d.value("y_mm", 0.));
        if (std::abs(dx) > 1000. || std::abs(dy) > 1000.)
            throw std::runtime_error("Mover: até 1000 mm.");
        plater.take_snapshot("Assistente: mover");
        for (size_t i : alvos)
            for (ModelInstance* inst : model.objects[i]->instances)
                inst->set_offset(inst->get_offset() + Vec3d(dx, dy, 0.));
        plater.changed_objects(alvos);
    } else if (acao == "escalar_eixos") {
        // fator do tamanho atual em cada eixo (1 = igual), como o site manda
        const Vec3d f(d.value("x", 1.), d.value("y", 1.), d.value("z", 1.));
        if (f.minCoeff() < 0.05 || f.maxCoeff() > 20.)
            throw std::runtime_error("Escala por eixo de 5% a 2000%.");
        plater.take_snapshot("Assistente: escala por eixo");
        for (size_t i : alvos) {
            for (ModelInstance* inst : model.objects[i]->instances)
                inst->set_scaling_factor(inst->get_scaling_factor().cwiseProduct(f));
            model.objects[i]->invalidate_bounding_box();
            model.objects[i]->ensure_on_bed();
        }
        plater.changed_objects(alvos);
    } else if (acao == "centralizar") {
        // o conjunto das peças pedidas no centro da mesa (de verdade: pelo centro da área de impressão)
        const BoundingBoxf mesa_bb = plater.build_volume().bounding_volume2d();
        BoundingBoxf3      bb;
        for (size_t i : alvos)
            bb.merge(model.objects[i]->bounding_box_exact());
        if (!bb.defined)
            throw std::runtime_error("Nada para centralizar.");
        const Vec2d desloc = mesa_bb.center() - to_2d(bb.center());
        plater.take_snapshot("Assistente: centralizar");
        for (size_t i : alvos)
            for (ModelInstance* inst : model.objects[i]->instances)
                inst->set_offset(inst->get_offset() + Vec3d(desloc.x(), desloc.y(), 0.));
        plater.changed_objects(alvos);
    } else if (acao == "filamento_da_peca") {
        // cor/filamento por peça: a entrada (extrusora) N, de 1 ao número de filamentos da Preparação
        const int n   = d.value("entrada", 0);
        const int max = int(wxGetApp().preset_bundle->filament_presets.size());
        if (n < 1 || n > max)
            throw std::runtime_error("Entrada de filamento de 1 a " + std::to_string(max) + ".");
        plater.take_snapshot("Assistente: filamento da peça");
        for (size_t i : alvos) {
            model.objects[i]->config.set_key_value("extruder", new ConfigOptionInt(n));
            for (ModelVolume* v : model.objects[i]->volumes)
                if (v->config.has("extruder"))
                    v->config.erase("extruder");   // a peça inteira segue a entrada escolhida
        }
        plater.changed_objects(alvos);
    } else if (acao == "separar") {
        // "objetos": cada parte solta vira uma peça; "partes": partes da mesma peça
        if (peca < 0)
            throw std::runtime_error("Diga qual peça separar (índice).");
        if (d.value("em", std::string("objetos")) == "partes") {
            plater.canvas3D()->get_selection().add_object(unsigned(peca), true);
            plater.split_volume();
        } else {
            // Plater::split_object(int) só está declarado; o público seleciona a peça e separa a seleção
            Selection& sel = plater.canvas3D()->get_selection();
            sel.clear();
            sel.add_object(unsigned(peca), true);
            plater.split_object();
        }
    } else if (acao == "agrupar") {
        // todas as peças pedidas viram uma peça só (com partes), como "Juntar" da lista de objetos
        if (alvos.size() < 2)
            throw std::runtime_error("Agrupar precisa de pelo menos duas peças na mesa.");
        Selection& sel = plater.canvas3D()->get_selection();
        sel.clear();
        for (size_t i : alvos)
            sel.add_object(unsigned(i), false);
        if (wxGetApp().obj_list() == nullptr)
            throw std::runtime_error("Lista de objetos indisponível.");
        wxGetApp().obj_list()->merge(true);
    } else if (acao == "pausa") {
        // pausa (M601/PAUSE da impressora) na altura pedida, na mesa atual: trocar filamento, pôr ímã ou porca
        const double z = d.value("altura_mm", 0.);
        if (!(z > 0. && z < 2000.))
            throw std::runtime_error("Altura da pausa inválida.");
        plater.take_snapshot("Assistente: pausa na altura");
        const int placa = plater.get_partplate_list().get_curr_plate_index();
        CustomGCode::Info& info = model.plates_custom_gcodes[placa];
        CustomGCode::Item  item;
        item.print_z  = z;
        item.type     = CustomGCode::PausePrint;
        item.extruder = 1;
        item.extra    = d.value("mensagem", std::string("Pausa pedida pela Filuna"));
        info.gcodes.push_back(item);
        std::sort(info.gcodes.begin(), info.gcodes.end());
        plater.schedule_background_process();
    } else if (acao == "booleana") {
        // entre duas peças da mesa (unir, subtrair, interseção), pelo mesmo motor da ferramenta Booleana da tela (mcut).
        // A peça do campo "peca" recebe o resultado; a outra some (é a ferramenta do corte/união).
        const int         com = d.value("com_peca", -1);
        const std::string op  = d.value("operacao", std::string());
        if (peca < 0 || com < 0 || com == peca || com >= int(model.objects.size()))
            throw std::runtime_error("Booleana: diga as duas peças (peca e com_peca), diferentes.");
        const char* modo = op == "unir" ? "UNION" : op == "subtrair" ? "A_NOT_B" : op == "intersecao" ? "INTERSECTION" : nullptr;
        if (modo == nullptr)
            throw std::runtime_error("Booleana: operacao unir, subtrair ou intersecao.");
        auto malha_no_mundo = [](const ModelObject* o) {
            TriangleMesh m;
            for (const ModelVolume* v : o->volumes)
                if (v->is_model_part()) {
                    TriangleMesh mv = v->mesh();
                    mv.transform(o->instances.front()->get_matrix() * v->get_matrix());
                    m.merge(mv);
                }
            return m;
        };
        ModelObject* a = model.objects[peca];
        TriangleMesh ma = malha_no_mundo(a), mb = malha_no_mundo(model.objects[com]);
        std::vector<TriangleMesh> res;
        MeshBoolean::mcut::make_boolean(ma, mb, res, modo);
        if (res.empty() || res.front().empty())
            throw std::runtime_error("A booleana não deu resultado (as peças não se tocam ou a malha está aberta).");
        plater.take_snapshot("Assistente: booleana");
        TriangleMesh r = std::move(res.front());
        r.transform(a->instances.front()->get_matrix().inverse());
        while (!a->volumes.empty())
            a->delete_volume(a->volumes.size() - 1);
        ModelVolume* nv = a->add_volume(std::move(r));
        nv->name        = a->name;
        a->invalidate_bounding_box();
        a->ensure_on_bed();
        plater.remove(size_t(com));
        plater.changed_object(com < peca ? peca - 1 : peca);
    } else if (acao == "cortar") {
        // corte reto, como a ferramenta Cortar: eixo z (altura) ou x/y, na posição em % da peça; as duas partes ficam
        // na mesa, a de cima deitada pelo corte (imprime sem suporte)
        if (peca < 0)
            throw std::runtime_error("Diga qual peça cortar (índice).");
        ModelObject*      mo   = model.objects[peca];
        const std::string eixo = d.value("eixo", std::string("z"));
        const double      pos  = std::clamp(d.value("posicao", 50.), 1., 99.) / 100.;
        const BoundingBoxf3 bb = mo->instance_bounding_box(0);
        Vec3d centro = bb.center();
        Transform3d rot = Transform3d::Identity();
        if (eixo == "z")
            centro.z() = bb.min.z() + bb.size().z() * pos;
        else if (eixo == "x") {
            centro.x() = bb.min.x() + bb.size().x() * pos;
            rot = Eigen::AngleAxisd(M_PI / 2., Vec3d::UnitY());
        } else if (eixo == "y") {
            centro.y() = bb.min.y() + bb.size().y() * pos;
            rot = Eigen::AngleAxisd(-M_PI / 2., Vec3d::UnitX());
        } else
            throw std::runtime_error("Cortar: eixo x, y ou z.");
        const Transform3d mcorte = Geometry::translation_transform(centro - mo->instances.front()->get_offset()) * rot;
        plater.take_snapshot("Assistente: cortar");
        Cut corte(mo, 0, mcorte, ModelObjectCutAttribute::KeepUpper | ModelObjectCutAttribute::KeepLower |
                                     ModelObjectCutAttribute::PlaceOnCutUpper | ModelObjectCutAttribute::InvalidateCutInfo);
        const ModelObjectPtrs& partes = corte.perform_with_plane();
        if (partes.size() < 2)
            throw std::runtime_error("O corte não separou a peça nessa posição.");
        const size_t k = partes.size();
        plater.apply_cut_object_to_model(size_t(peca), partes);
        // as partes nascem no mesmo lugar (o arrumar depois do corte está desligado no Orca): cada uma vai para o lado
        // da anterior, para não ficarem sobrepostas na mesa
        const size_t n = model.objects.size();
        double       x_livre = -1e9;
        for (size_t i = n - std::min(k, n); i < n; ++i) {
            ModelObject* o = model.objects[i];
            if (o->instances.empty())
                continue;
            const BoundingBoxf3 b = o->instance_bounding_box(0);
            if (b.min.x() < x_livre) {
                o->translate_instances(Vec3d(x_livre - b.min.x(), 0., 0.));
                plater.changed_object(int(i));
            }
            x_livre = o->instance_bounding_box(0).max.x() + 5.;
        }
    } else if (acao == "texto") {
        if (peca < 0)
            throw std::runtime_error("Diga em qual peça vai o texto (índice).");
        texto_na_peca(plater, *model.objects[peca], d);
        plater.changed_object(peca);
    } else if (acao == "pintar" || acao == "suporte_pintar" || acao == "costura_pintar") {
        // as ferramentas de pintura da barra (cor, suporte, costura), por regra em vez do pincel
        const std::string onde = d.value("onde", std::string(acao == "suporte_pintar" ? "pendurado" : "tudo"));
        const double      z    = d.value("altura_mm", acao == "suporte_pintar" ? 45. : 0.);
        FacetsAnnotation ModelVolume::*campo = &ModelVolume::mmu_segmentation_facets;
        EnforcerBlockerType estado = EnforcerBlockerType::ENFORCER;
        if (acao == "pintar") {
            const int n   = d.value("entrada", 0);
            const int max = std::min(int(wxGetApp().preset_bundle->filament_presets.size()), 16);
            if (n < 1 || n > max)
                throw std::runtime_error("Pintar: entrada de filamento de 1 a " + std::to_string(max) + ".");
            estado = static_cast<EnforcerBlockerType>(int(EnforcerBlockerType::Extruder1) + n - 1);
        } else if (acao == "suporte_pintar") {
            campo = &ModelVolume::supported_facets;
            if (d.value("bloquear", false))
                estado = EnforcerBlockerType::BLOCKER;
        } else
            campo = &ModelVolume::seam_facets;
        plater.take_snapshot("Assistente: pintar");
        int total = 0;
        for (size_t i : alvos)
            total += pintar_faces(*model.objects[i], campo, estado, onde, z);
        if (total == 0)
            throw std::runtime_error("Nenhuma face da peça atende a esse critério de pintura.");
        plater.changed_objects(alvos);
    } else if (acao == "nova_mesa") {
        plater.add_plate();
    } else if (acao == "mover_para_mesa" || acao == "uma_por_mesa") {
        // 2.5.116 (pedido do dono: "separar peças na mesa"): leva a peça para a mesa N (cria as mesas que faltam) ou põe
        // cada peça numa mesa só dela. A posição dentro da mesa fica a mesma; a mesa nova é arrumada no fim.
        PartPlateList& lista = plater.get_partplate_list();
        std::vector<std::pair<size_t, int>> destino; // peça -> mesa (0 = primeira)
        if (acao == "mover_para_mesa") {
            if (peca < 0)
                throw std::runtime_error("Diga qual peça levar para outra mesa (índice).");
            const int n = d.value("mesa", 0) - 1;
            if (n < 0 || n > 35)
                throw std::runtime_error("Mesa de 1 a 36.");
            destino.push_back({size_t(peca), n});
        } else {
            int n = 0;
            for (size_t i : alvos)
                destino.push_back({i, n++});
        }
        plater.take_snapshot("Assistente: separar em mesas");
        for (const auto& [i, n] : destino)
            while (lista.get_plate_count() <= n)
                plater.add_plate();
        for (const auto& [i, n] : destino) {
            ModelObject* o = model.objects[i];
            for (int j = 0; j < int(o->instances.size()); ++j) {
                const int de = lista.find_instance(int(i), j);
                if (de == n)
                    continue;
                const Vec3d origem_de = de >= 0 ? lista.get_plate(de)->get_origin() : Vec3d::Zero();
                o->instances[j]->set_offset(o->instances[j]->get_offset() + lista.get_plate(n)->get_origin() - origem_de);
            }
        }
        std::vector<size_t> mexidas;
        for (const auto& par : destino)
            mexidas.push_back(par.first);
        plater.changed_objects(mexidas);
        for (const auto& [i, n] : destino)
            for (int j = 0; j < int(model.objects[i]->instances.size()); ++j)
                lista.notify_instance_update(int(i), j);
    } else if (acao == "costura") {
        // posição da costura (seam_position): alinhada, mais próxima, atrás ou aleatória
        static const std::map<std::string, std::string> POS{{"alinhada", "aligned"}, {"proxima", "nearest"}, {"mais_proxima", "nearest"},
                                                            {"atras", "back"}, {"aleatoria", "random"}};
        const auto it = POS.find(d.value("posicao", std::string()));
        if (it == POS.end())
            throw std::runtime_error("Costura: alinhada, proxima, atras ou aleatoria.");
        plater.take_snapshot("Assistente: costura");
        DynamicPrintConfig c;
        c.set_deserialize_strict("seam_position", it->second);
        aba_processo().load_config(c);
        plater.on_config_change(*aba_processo().get_config());
    } else if (acao == "simplificar") {
        // ferramenta Simplificar: reduz os triângulos para a % pedida (malha pesada, arquivo grande)
        const double pct = std::clamp(d.value("porcento", 50.), 5., 95.);
        plater.take_snapshot("Assistente: simplificar");
        for (size_t i : alvos) {
            for (ModelVolume* v : model.objects[i]->volumes) {   // como o Simplificar da barra: guarda e repõe a pintura
                indexed_triangle_set its = v->mesh().its;
                its_quadric_edge_collapse(its, uint32_t(its.indices.size() * pct / 100.));
                auto pintura = v->save_painting();
                v->set_mesh(TriangleMesh(std::move(its)));
                v->restore_painting(pintura);
                v->calculate_convex_hull();
                v->invalidate_convex_hull_2d();
                v->set_new_unique_id();
            }
            model.objects[i]->invalidate_bounding_box();
            model.objects[i]->ensure_on_bed();
            plater.changed_mesh(int(i));
        }
    } else if (acao == "camadas_variaveis") {
        // altura de camada variável (adaptativa): fina nas curvas, grossa nas paredes retas; qualidade 0 (rápido) a 1 (fino)
        const float q = float(std::clamp(d.value("qualidade", 0.5), 0., 1.));
        const DynamicPrintConfig full = wxGetApp().preset_bundle->full_config();
        plater.take_snapshot("Assistente: camadas variáveis");
        for (size_t i : alvos) {
            ModelObject& o = *model.objects[i];
            if (d.value("desligar", false)) {
                o.layer_height_profile.clear();
                continue;
            }
            const SlicingParameters sp = PrintObject::slicing_parameters(full, o, float(o.instance_bounding_box(0).max.z()), Vec3d::Ones());
            o.layer_height_profile.set(layer_height_profile_adaptive(sp, o, q));
        }
        plater.changed_objects(alvos);
    } else if (acao == "blender") {
        // módulo Blender (beta): comandos fixos rodam fora da tela; a peça abre onde o cliente escolheu ou onde ele estava
        // quando o pedido chegou (o painel do Assistente leva para a Preparação ao abrir: vale a aba de antes dele)
        json pedido = d;
        if (pedido.value("destino", std::string("onde_estou")) == "onde_estou") {
            DesignPanel* dp = DesignPanel::if_built();
            const bool recente = std::chrono::steady_clock::now() - g_estava_no_design.second < std::chrono::minutes(2);
            if ((dp != nullptr && dp->IsShownOnScreen()) || (recente && g_estava_no_design.first))
                pedido["destino"] = "design";
        }
        std::thread([pedido] {
            try {
                FilunaBlender::executar(pedido);
            } catch (const std::exception& e) {
                const std::string erro = e.what();
                wxGetApp().CallAfter([erro] { FilunaPanel::broadcast("blender.erro", {{"erro", erro}}); });
            }
        }).detach();
    } else if (acao == "ordem") {
        DynamicPrintConfig c;
        c.set_deserialize_strict("print_sequence", d.value("valor", std::string()) == "por_objeto" ? "by object" : "by layer");
        aba_processo().load_config(c);
        plater.on_config_change(*aba_processo().get_config());
    } else if (acao == "remover") {
        if (peca < 0)
            throw std::runtime_error("Diga qual peça remover (índice).");
        plater.remove(size_t(peca));
    } else if (acao == "desfazer") {
        plater.undo();
    } else {
        throw std::runtime_error("Comando desconhecido: " + acao);
    }
    return analisar_pecas();
}

json avisos_do_fatiamento()
{
    json        lista = json::array();
    std::set<std::string> vistos;
    auto juntar = [&](const std::vector<PrintStateBase::Warning>& ws) {
        for (const PrintStateBase::Warning& w : ws)
            if (w.current && !w.message.empty() && vistos.insert(w.message).second && lista.size() < 10)
                lista.push_back({{"texto", w.message}, {"grave", w.level == PrintStateBase::WarningLevel::CRITICAL}});
    };
    // os que a Plater mostra na tela (ex.: "balanço flutuante", que vem do passo de suporte e não ficava na lista)
    for (const std::string& texto : mesa().avisos_do_fatiamento())
        if (vistos.insert(texto).second && lista.size() < 10)
            lista.push_back({{"texto", texto}, {"grave", false}});
    const Print& print = mesa().fff_print();
    for (int s = 0; s < int(psCount); ++s)
        juntar(print.step_state_with_warnings(PrintStep(s)).warnings);
    for (const PrintObject* obj : print.objects())
        for (int s = 0; s < int(posCount); ++s)
            juntar(obj->step_state_with_warnings(PrintObjectStep(s)).warnings);
    return {{"avisos", lista}};
}

// ---- Pasta automática: só arquivos de dentro da pasta que o próprio cliente escolheu.
fs::path pasta_escolhida()
{
    const std::string p = wxGetApp().app_config->get("filuna_pasta_auto");
    if (p.empty() || !fs::is_directory(fs::path(p)))
        throw std::runtime_error("Escolha a pasta automática primeiro.");
    return fs::path(p);
}

fs::path arquivo_da_pasta(const std::string& nome)
{
    if (nome.empty() || nome.find_first_of("/\\:") != std::string::npos || nome == "." || nome == "..")
        throw std::runtime_error("Nome de arquivo inválido.");
    return pasta_escolhida() / fs::path(nome);
}

bool arquivo_de_modelo(const fs::path& p)
{
    const std::string n = p.filename().string();
    for (const char* ext : {".stl", ".3mf", ".obj", ".step", ".stp"})
        if (boost::iends_with(n, ext) && !boost::iends_with(n, ".gcode.3mf"))
            return true;
    return false;
}

json listar_pasta()
{
    const std::string escolhida = wxGetApp().app_config->get("filuna_pasta_auto");
    if (escolhida.empty() || !fs::is_directory(fs::path(escolhida)))
        return {{"pasta", escolhida}, {"arquivos", json::array()}, {"ok", false}};
    const fs::path pasta = escolhida, prontos = pasta / "Prontos";
    json           lista = json::array();
    for (const fs::directory_entry& e : fs::directory_iterator(pasta)) {
        boost::system::error_code ec;
        if (!fs::is_regular_file(e.path(), ec) || !arquivo_de_modelo(e.path()))
            continue;
        const fs::path pronto = prontos / (e.path().stem().string() + ".gcode.3mf");
        lista.push_back({{"nome", e.path().filename().string()},
                         {"bytes", fs::file_size(e.path(), ec)},
                         {"quando", (long long) fs::last_write_time(e.path(), ec)},
                         {"pronto", fs::exists(pronto, ec) && fs::last_write_time(pronto, ec) >= fs::last_write_time(e.path(), ec)}});
    }
    return {{"pasta", escolhida}, {"arquivos", lista}, {"ok", true}};
}

json estado_do_fatiamento()
{
    Plater&    plater = mesa();
    return {{"fatiando", plater.is_background_process_slicing()},
            {"ocupado", !plater.get_ui_job_worker().is_idle()},
            {"fatiado", !filuna_mesas_do_resumo().empty()}, // a mesma regra do resumo (uma mesa ou todas)
            {"objetos", plater.model().objects.size()}};
}

// Sites que a aba "Minha IA" abre e por onde o login deles passa. Outro endereço vai para o navegador do cliente.
bool site_de_ia(const wxString& url)
{
    const wxString host = wxURI(url).GetServer().Lower();
    for (const char* s : {"claude.ai", "claude.com", "anthropic.com", "chatgpt.com", "openai.com", "gemini.google.com", "accounts.google.com",
                          "google.com", "gstatic.com", "filuna3d.com", "appleid.apple.com", "login.live.com", "login.microsoftonline.com"})
        if (host == s || host.EndsWith(wxString(".") + s))
            return true;
    return false;
}

// Navegador comum (Edge), sem a marca do fatiador que o Orca põe no WebView: os sites das IAs tratam como navegador.
const char* NAVEGADOR_COMUM = "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/142.0.0.0 "
                              "Safari/537.36 Edg/142.0.0.0";

FilunaAssistentePainel* g_painel = nullptr;

} // namespace

FilunaAssistentePainel::FilunaAssistentePainel(wxWindow* parent) : wxPanel(parent, wxID_ANY)
{
    SetBackgroundColour(*wxWHITE);
    m_tela   = new FilunaPanel(this, "assistente.html");
    auto* s  = new wxBoxSizer(wxVERTICAL);
    s->Add(m_tela, 1, wxEXPAND);
    SetSizer(s);
    g_painel = this;
}

FilunaAssistentePainel::~FilunaAssistentePainel()
{
    if (g_painel == this)
        g_painel = nullptr;
}

FilunaAssistentePainel* FilunaAssistentePainel::atual() { return g_painel; }

void FilunaAssistentePainel::abrir_ia(const wxString& url)
{
    if (m_ia == nullptr) {
        m_ia = WebView::CreateWebView(this, url);
        if (m_ia == nullptr)
            throw std::runtime_error("O navegador embutido não abriu neste computador. Use o botão de abrir no navegador.");
        filuna_ia_preparar_navegador(m_ia);
        GetSizer()->Add(m_ia, 1, wxEXPAND);
    } else if (!url.empty()) {
        m_ia->LoadURL(url);
    }
    // a tela fica só com as abas e a barra de navegação em cima do site
    GetSizer()->GetItem(m_tela)->SetProportion(0);
    m_tela->SetMinSize(wxSize(-1, FromDIP(96)));
    m_ia->Show();
    m_ia_aberta = true;
    Layout();
}

void FilunaAssistentePainel::fechar_ia()
{
    if (m_ia != nullptr)
        m_ia->Hide();
    GetSizer()->GetItem(m_tela)->SetProportion(1);
    m_tela->SetMinSize(wxSize(-1, -1));
    m_ia_aberta = false;
    Layout();
}

void FilunaAssistentePainel::ia_comando(const std::string& comando)
{
    if (m_ia == nullptr)
        return;
    if (comando == "voltar" && m_ia->CanGoBack())
        m_ia->GoBack();
    else if (comando == "recarregar")
        m_ia->Reload();
    else if (comando == "navegador")
        wxLaunchDefaultBrowser(m_ia->GetCurrentURL());
}

// Janelinha de login (Google, Apple, autorização do conector): abre como janela de verdade, ligada à página que a
// pediu. O login com Google do Claude responde à página de origem por essa ligação; carregar a janelinha no próprio
// painel (como era) perdia a resposta e a tela ficava em branco. O que não for da IA nem da Filuna vai para o navegador
// do cliente.
static void ia_nova_janela(wxWebViewEvent& e)
{
    const wxString url = e.GetURL();
    if (site_de_ia(url) || url.empty() || url == "about:blank")
        return; // segue para wxEVT_WEBVIEW_NEWWINDOW_FEATURES, que cria a janela
    e.Veto();
    wxLaunchDefaultBrowser(url);
}

static void ia_janela_de_login(wxWebViewEvent& e)
{
    wxWebViewWindowFeatures* features = e.GetTargetWindowFeatures();
    if (features == nullptr)
        return;
    auto* janela = new wxDialog(wxGetApp().mainframe, wxID_ANY, Filuna::trw("Entrar na sua IA"), wxDefaultPosition,
                                wxGetApp().mainframe->FromDIP(wxSize(520, 700)), wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER);
    wxWebView* filho = features->GetChildWebView();
    if (filho == nullptr || !filho->Create(janela, wxID_ANY, e.GetURL())) {
        janela->Destroy();
        return;
    }
    filho->SetUserAgent(wxString::FromUTF8(NAVEGADOR_COMUM));
    if (features->GetSize().IsFullySpecified())
        janela->SetClientSize(janela->FromDIP(features->GetSize()));
    auto* s = new wxBoxSizer(wxVERTICAL);
    s->Add(filho, 1, wxEXPAND);
    janela->SetSizer(s);
    // a página fecha a janelinha (window.close) quando o login termina
    filho->Bind(wxEVT_WEBVIEW_WINDOW_CLOSE_REQUESTED, [janela](wxWebViewEvent&) { janela->CallAfter([janela] { janela->Destroy(); }); });
    filho->Bind(wxEVT_WEBVIEW_NEWWINDOW, [filho](wxWebViewEvent& ev) {
        ev.Veto();
        if (site_de_ia(ev.GetURL()))
            filho->LoadURL(ev.GetURL());
        else if (!ev.GetURL().empty())
            wxLaunchDefaultBrowser(ev.GetURL());
    });
    janela->Bind(wxEVT_CLOSE_WINDOW, [janela](wxCloseEvent&) { janela->Destroy(); });
    janela->CentreOnParent();
    // The program may sit on a monitor that is gone, or off the screen: the login must open where the
    // customer can see it, or it reads as a frozen window.
    if (wxDisplay::GetFromWindow(janela) == wxNOT_FOUND)
        janela->CentreOnScreen();
    janela->Show();
    janela->Raise();
}

void filuna_ia_preparar_navegador(wxWebView* web)
{
    web->SetUserAgent(wxString::FromUTF8(NAVEGADOR_COMUM));
    web->Bind(wxEVT_WEBVIEW_NEWWINDOW, &ia_nova_janela);
    web->Bind(wxEVT_WEBVIEW_NEWWINDOW_FEATURES, &ia_janela_de_login);
}

bool filuna_site_de_ia(const wxString& url) { return site_de_ia(url); }

void filuna_assistente_fatiado(bool ok)
{
    wxGetApp().CallAfter([ok] { FilunaPanel::broadcast("fatiado", {{"ok", ok}}); });
}

std::optional<json> filuna_assistente_acao(const std::string& acao, const json& d)
{
    if (acao == "assistente.abrir" || acao == "assistente.fechar") {
        const bool mostrar = acao == "assistente.abrir";
        const int  etapa   = d.value("etapa", 0);
        wxGetApp().CallAfter([mostrar, etapa] {
            // Na Preparação ou na Visualização o painel abre ali mesmo; de outra aba, volta para a Preparação.
            // Guarda se o cliente estava no Design: um pedido do Blender "onde estou" abre lá, não onde o painel abriu.
            if (mostrar) {
                DesignPanel* dp = DesignPanel::if_built();
                g_estava_no_design = {dp != nullptr && dp->IsShownOnScreen(), std::chrono::steady_clock::now()};
            }
            if (mostrar && wxGetApp().mainframe != nullptr && wxGetApp().plater() != nullptr && !wxGetApp().plater()->IsShownOnScreen())
                wxGetApp().mainframe->select_filuna_tab(TAB_ID_PREPARE);
            if (Plater* plater = wxGetApp().plater())
                plater->mostrar_assistente(mostrar);
            FilunaPanel::broadcast("assistente", {{"aberto", mostrar}, {"etapa", etapa}});
        });
        return json::object();
    }
    if (acao == "assistente.avisar") {
        // a tela do assistente conta às outras (rodapé) em que etapa o cliente está
        FilunaPanel::broadcast("assistente.etapas", d);
        return json::object();
    }
    if (acao == "ia.abrir") {
        const wxString url = wxString::FromUTF8(d.value("url", std::string()));
        if (!url.StartsWith("https://") || !site_de_ia(url))
            throw std::runtime_error("Endereço de IA não aceito.");
        FilunaAssistentePainel* p = FilunaAssistentePainel::atual();
        if (p == nullptr)
            throw std::runtime_error("Abra o Assistente primeiro.");
        p->abrir_ia(url);
        return json::object();
    }
    if (acao == "ia.fechar") {
        if (FilunaAssistentePainel* p = FilunaAssistentePainel::atual())
            p->fechar_ia();
        return json::object();
    }
    if (acao == "ia.comando") {
        if (FilunaAssistentePainel* p = FilunaAssistentePainel::atual())
            p->ia_comando(d.value("comando", std::string()));
        return json::object();
    }
    if (acao == "texto.copiar") {
        const std::string texto = d.value("texto", std::string());
        if (texto.size() > 4000)
            throw std::runtime_error("Texto grande demais.");
        if (wxTheClipboard->Open()) {
            wxTheClipboard->SetData(new wxTextDataObject(wxString::FromUTF8(texto)));
            wxTheClipboard->Close();
        }
        return json::object();
    }
    if (acao == "assistente.estado")
        return json{{"aberto", wxGetApp().plater() != nullptr && wxGetApp().plater()->assistente_visivel()},
                    {"ia_aberta", FilunaAssistentePainel::atual() != nullptr && FilunaAssistentePainel::atual()->ia_aberta()}};
    if (acao == "peca.analise")
        return analisar_pecas();
    if (acao == "mesa.comando")
        return comando_na_mesa(d);
    if (acao == "perfil.trocar") {
        // filamento de uma entrada do projeto (seletor da Calibração), por perfil ou pela bobina de um tipo do estoque
        if (d.value("tipo", std::string()) == "filamento" && (d.contains("entrada") || d.contains("bobina_tipo")))
            return FilunaPerfilBobina::trocar(d.value("entrada", filuna_indice_da_peca()), d.value("nome", std::string()),
                                              d.value("bobina_tipo", std::string()));
        return trocar_perfil(d.value("tipo", std::string()), d.value("nome", std::string()));
    }
    if (acao == "perfil.lista")
        return perfis_disponiveis();
    if (acao == "processo.ler")
        return json{{"valores", ler_processo()}};
    if (acao == "processo.ajustar")
        return ajustar_processo(d.contains("valores") ? d["valores"] : json::object());
    if (acao == "peca.orientar" || acao == "peca.arrumar") {
        if (mesa().model().objects.empty())
            throw std::runtime_error("Coloque um modelo na mesa primeiro.");
        const bool orientar = acao == "peca.orientar";
        const int  peca     = d.value("peca", -1);
        if (orientar && (peca < -1 || peca >= int(mesa().model().objects.size())))
            throw std::runtime_error("Essa peça não está mais no projeto.");
        wxGetApp().CallAfter([orientar, peca] {
            if (Plater* plater = wxGetApp().plater()) {
                if (orientar)
                    orientar_pecas(*plater, peca);
                else
                    plater->arrange();
            }
        });
        return json::object();
    }
    if (acao == "fatiamento.estado")
        return estado_do_fatiamento();
    if (acao == "fatiamento.avisos")
        return avisos_do_fatiamento();
    if (acao == "fatiar" || acao == "imprimir") {
        if (mesa().model().objects.empty())
            throw std::runtime_error("Coloque um modelo na mesa primeiro.");
        const bool fatiar = acao == "fatiar";
        if (!fatiar)
            FilunaImpressao::envio_pendente("ia"); // 2.5.109 (item 18): o envio que sair daqui foi pedido pela IA da Filuna
        wxGetApp().CallAfter([fatiar] {
            if (Plater* plater = wxGetApp().plater())
                wxPostEvent(plater, SimpleEvent(fatiar ? EVT_GLTOOLBAR_SLICE_PLATE : EVT_GLTOOLBAR_PRINT_PLATE));
        });
        return json::object();
    }
    if (acao == "pasta.escolher") {
        wxDirDialog dlg(wxGetApp().mainframe, _L("Choose a folder"), from_u8(wxGetApp().app_config->get("filuna_pasta_auto")),
                        wxDD_DEFAULT_STYLE | wxDD_DIR_MUST_EXIST);
        if (dlg.ShowModal() == wxID_OK)
            wxGetApp().app_config->set("filuna_pasta_auto", into_u8(dlg.GetPath()));
        return listar_pasta();
    }
    if (acao == "pasta.listar")
        return listar_pasta();
    if (acao == "pasta.abrir") {
        // Troca a mesa pelo arquivo da pasta. A tela só pede isto depois que o cliente ligou a pasta e confirmou.
        const fs::path arq = arquivo_da_pasta(d.value("nome", std::string()));
        if (!fs::is_regular_file(arq) || !arquivo_de_modelo(arq))
            throw std::runtime_error("Arquivo não encontrado na pasta.");
        Plater& plater = mesa();
        plater.new_project(true, true);
        if (plater.load_files(std::vector<fs::path>{arq}, LoadStrategy::LoadModel).empty())
            throw std::runtime_error("Não consegui abrir " + arq.filename().string() + ".");
        if (ObjectList* list = wxGetApp().obj_list())
            list->fix_all_through_cgal(false);
        return analisar_pecas();
    }
    if (acao == "pasta.salvar") {
        // A mesa fatiada vira <pasta>/Prontos/<nome>.gcode.3mf, que o cliente envia para a impressora quando quiser.
        const fs::path arq = arquivo_da_pasta(d.value("nome", std::string()));
        Plater&        plater = mesa();
        PartPlate*     plate  = plater.get_partplate_list().get_curr_plate();
        if (plate == nullptr || !plate->is_slice_result_valid())
            throw std::runtime_error("Fatie a mesa antes de salvar.");
        const fs::path prontos = arq.parent_path() / "Prontos";
        fs::create_directories(prontos);
        const fs::path saida = prontos / (arq.stem().string() + ".gcode.3mf");
        const SaveStrategy jeito = SaveStrategy::Silence | SaveStrategy::SplitModel | SaveStrategy::WithGcode | SaveStrategy::SkipModel;
        if (plater.export_3mf(saida, jeito, plater.get_partplate_list().get_curr_plate_index()) < 0)
            throw std::runtime_error("Não consegui salvar " + saida.filename().string() + ".");
        return json{{"arquivo", saida.filename().string()}};
    }
    return std::nullopt;
}

}} // namespace Slic3r::GUI
