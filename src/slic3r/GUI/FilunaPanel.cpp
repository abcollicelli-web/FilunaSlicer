#include <boost/asio.hpp> // no Windows o boost precisa vir antes dos cabeçalhos do wxWidgets (repasse da câmera)
#include "FilunaPanel.hpp"
#include "FilunaBlender.hpp"
#include "FilunaPerfilBobina.hpp"
#include "FilunaIdioma.hpp"
#include "GUI_Utils.hpp"
#include "slic3r/Utils/FilunaCameraUrls.hpp"
#include "slic3r/Utils/FilunaCameraRelay.hpp"
#include "slic3r/Utils/FilunaCameraWebrtc.hpp"
#include <ctime>
#include "FilunaAtualizacao.hpp"
#include "slic3r/Filuna/FilunaRecursos.hpp"
#include "slic3r/Filuna/FilunaVersoes.hpp"
#include "FilunaSync.hpp"
#include "FilunaDados.hpp"
#include "FilunaMidia.hpp"
#include "FilunaIALado.hpp"
#ifdef SLIC3R_CAD
#include "CAD/FilunaCadIa.hpp"
#endif
#include "FilunaDispositivos.hpp"
#include "FilunaDiagnostico.hpp"
#include "FilunaCasa.hpp"
#include "FilunaCasaAvisos.hpp"
#include "FilunaManutencao.hpp"
#include "FilunaImpressao.hpp"
#include "FilunaNovidades.hpp"
#include "FilunaPrimeiraAbertura.hpp"
#include "FilunaTresMF.hpp"
#include "FilunaVerificacao.hpp"
#include "FilunaAutoverificacao.hpp"
#include "FilunaDetetive.hpp"
#include "FilunaChaves.hpp"
#include "FilunaEstudio.hpp"
#include "FilunaPerfisFabricante.hpp"
#include "FilunaCameraIA.hpp"
#include "FilunaMensagens.hpp"
#include "FilunaAdmin.hpp"
#include "FilunaProtegido.hpp"
#include "libslic3r/Format/bbs_3mf.hpp"
#include <boost/algorithm/string/predicate.hpp>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <ctime>
#include <stdexcept>
#include <map>
#include <set>
#include <sstream>
#include <thread>
#include <vector>

#include <boost/filesystem/operations.hpp>
#include <boost/filesystem/path.hpp>
#include <boost/log/trivial.hpp>
#include <boost/beast/core/detail/base64.hpp>
#include <wx/weakref.h>
#include "FilunaTerminal.hpp"
#include <boost/nowide/fstream.hpp>

#include <wx/sizer.h>
#include <wx/timer.h>
#include <wx/utils.h>
#include <wx/base64.h>
#include <wx/filedlg.h>
#include <wx/filename.h>
#include <wx/file.h>
#include <wx/clipbrd.h>
#include <wx/dataobj.h>

#include <miniz.h>

#include "libslic3r/AppConfig.hpp"
#include "libslic3r/calib.hpp"
#include "libslic3r/Model.hpp"
#include "libslic3r/PresetBundle.hpp"
#include "libslic3r/SLAPrint.hpp"
#include "libslic3r/PrintConfig.hpp"
#include "libslic3r/TriangleMesh.hpp"
#include "libslic3r/Utils.hpp"
#include "libslic3r/GCode/GCodeProcessor.hpp"
#include "libslic3r/GCode/ThumbnailData.hpp"

#include "GUI.hpp"
#include "GUI_App.hpp"
#include "GLCanvas3D.hpp"
#include "I18N.hpp"
#include "GUI_ObjectList.hpp"
#include "MainFrame.hpp"
#include "PartPlate.hpp"
#include "PhysicalPrinterDialog.hpp"
#include "Plater.hpp"
#include "Tab.hpp"
#include "WebViewDialog.hpp"
#include "FilunaAssistente.hpp"
#include "libslic3r/miniz_extension.hpp"
#include "slic3r/Filuna/FilunaCalculos.hpp"
#include "slic3r/Utils/Http.hpp"
#include <regex>
#include <thread>
#if wxUSE_WEBVIEW_EDGE
#include <wx/msw/webview_edge.h>
#include <WebView2.h>
#endif
#include "Widgets/WebView.hpp"

using json = nlohmann::json;

namespace Slic3r { namespace GUI {

namespace {

// Every Filuna page alive, so one page can notify the others (e.g. preferences changed).
std::set<FilunaPanel*>& panels()
{
    static std::set<FilunaPanel*> all;
    return all;
}

// Section asked for by aba.abrir, kept until the page reads it with "secao.pendente".
std::string& pending_section()
{
    static std::string section;
    return section;
}

// Filuna works without internet: the pages keep their last data and the changes not sent yet in small JSON files
// under <data_dir>/filuna/local/, one per key (letters, digits, '.', '-' and '_' only).
boost::filesystem::path local_store_path(const std::string& key)
{
    if (key.empty() || key.size() > 120)
        throw std::runtime_error("Chave local inválida.");
    for (char c : key)
        if (!(std::isalnum(static_cast<unsigned char>(c)) || c == '.' || c == '-' || c == '_'))
            throw std::runtime_error("Chave local inválida.");
    const boost::filesystem::path dir = boost::filesystem::path(data_dir()) / "filuna" / "local";
    boost::filesystem::create_directories(dir);
    return dir / (key + ".json");
}

// Only these app_config keys are reachable from the pages.
bool allowed_config_key(const std::string& key)
{
    // filuna_pais: país escolhido na primeira abertura ou nas Configurações (as telas leem para o formato do dinheiro).
    return key == "filuna_token" || key == "filuna_ultima_aba" || key == "filuna_moeda" || key == "filuna_pais" ||
           key.rfind("filuna_pref_", 0) == 0;
}

template <class T> double first_value(const DynamicPrintConfig& cfg, const char* key)
{
    if (const auto* opt = cfg.option<T>(key); opt != nullptr && !opt->values.empty())
        return double(opt->values.front());
    return 0.;
}

std::string first_string(const DynamicPrintConfig& cfg, const char* key)
{
    if (const auto* opt = cfg.option<ConfigOptionStrings>(key); opt != nullptr && !opt->values.empty())
        return opt->values.front();
    return {};
}

json printer_info()
{
    json r = json::object();
    PresetBundle* bundle = wxGetApp().preset_bundle;
    if (bundle == nullptr)
        return r;
    const Preset& printer = bundle->printers.get_edited_preset();
    r["impressora"] = printer.label(false);
    r["tecnologia"] = printer.printer_technology() == ptSLA ? "resina" : "filamento";
    if (printer.printer_technology() == ptSLA && printer.config.has("sla_archive_format"))
        r["arquivo"] = printer.config.opt_string("sla_archive_format");
    if (const auto* model = printer.config.option<ConfigOptionString>("printer_model"))
        r["modelo"] = model->value;
    r["bico"] = first_value<ConfigOptionFloats>(printer.config, "nozzle_diameter");
    return r;
}

} // namespace

// O filamento que a peça usa de verdade: o da extrusora da primeira peça da mesa atual (cada entrada da lista de
// filamentos da lateral é uma extrusora). Antes o Assistente mostrava o perfil aberto para edição na aba de
// filamento, que com AMS (vários filamentos) é o último clicado: a peça em PLA aparecia como PETG.
std::string filuna_site_base()
{
    static const std::string base = [] {
        const char* v = std::getenv("FILUNA_SITE_TESTE");
        std::string s = v != nullptr ? v : "";
        while (!s.empty() && s.back() == '/') s.pop_back();
        static const std::regex aceito("^(http://(127\\.0\\.0\\.1|localhost)(:[0-9]{1,5})?|https://([a-z0-9-]+\\.)+filuna3d\\.com)$");
        if (!s.empty() && std::regex_match(s, aceito)) {
            BOOST_LOG_TRIVIAL(warning) << "Filuna: API do Slicer em " << s << " (FILUNA_SITE_TESTE)";
            return s;
        }
        return std::string("https://filuna3d.com");
    }();
    return base;
}

int filuna_indice_da_peca()
{
    int usada = -1;
    if (Plater* plater = wxGetApp().plater()) {
        PartPlate* mesa = plater->get_partplate_list().get_curr_plate();
        const auto& objetos = plater->model().objects;
        for (int i = 0; usada < 0 && i < int(objetos.size()); ++i) {
            const ModelObject* o = objetos[i];
            if (o == nullptr || !o->printable || o->instances.empty() || (mesa != nullptr && !mesa->contain_instance(i, 0)))
                continue;
            for (const ModelVolume* v : o->volumes)
                if (v->is_model_part()) {
                    usada = std::max(1, v->extruder_id()) - 1;
                    break;
                }
        }
    }
    return usada < 0 ? 0 : usada;
}

std::vector<PartPlate*> filuna_mesas_do_resumo(int* com_peca)
{
    std::vector<PartPlate*> lista;
    if (com_peca != nullptr)
        *com_peca = 0;
    Plater* plater = wxGetApp().plater();
    if (plater == nullptr)
        return lista;
    PartPlateList& mesas  = plater->get_partplate_list();
    PartPlate*     aberta = mesas.get_curr_plate();
    GLCanvas3D*    visao  = plater->get_preview_canvas3D();
    const std::vector<PartPlate*> cheias = mesas.get_nonempty_plate_list();
    const bool todas = visao != nullptr && visao->is_all_plates_selected() && cheias.size() > 1;
    // A mesa aberta precisa valer (é ela que perde o fatiamento quando algo muda). A exceção é a mesa vazia: o "Fatiar
    // tudo" pode terminar numa.
    if (aberta != nullptr && !aberta->is_slice_result_valid() && !(todas && aberta->empty()))
        return lista;
    if (!todas) {
        if (aberta != nullptr)
            lista.push_back(aberta);
        return lista;
    }
    if (com_peca != nullptr)
        *com_peca = int(cheias.size());
    for (PartPlate* mesa : cheias)
        if (mesa->is_slice_result_valid())
            lista.push_back(mesa);
    return lista;
}

const Preset& filuna_filamento_da_peca()
{
    PresetBundle& b     = *wxGetApp().preset_bundle;
    const int     usada = filuna_indice_da_peca();
    if (usada < int(b.filament_presets.size())) {
        const std::string& nome = b.filament_presets[usada];
        if (b.filaments.get_selected_preset_name() == nome)
            return b.filaments.get_edited_preset(); // com os ajustes ainda não salvos
        if (const Preset* p = b.filaments.find_preset(nome))
            return *p;
    }
    return b.filaments.get_edited_preset();
}

namespace {

json filament_info()
{
    json r = printer_info();
    PresetBundle* bundle = wxGetApp().preset_bundle;
    if (bundle == nullptr)
        return r;
    const Preset& filament = filuna_filamento_da_peca();
    const DynamicPrintConfig& f = filament.config;
    r["filamento"]                     = filament.label(false);
    r["indice"]                        = filuna_indice_da_peca(); // o filamento do projeto que a peça usa
    if (const auto* cores = bundle->project_config.option<ConfigOptionStrings>("filament_colour");
        cores != nullptr && filuna_indice_da_peca() < int(cores->values.size()))
        r["cor"] = cores->values[filuna_indice_da_peca()];
    r["material"]                      = first_string(f, "filament_type");
    r["pressure_advance"]              = first_value<ConfigOptionFloats>(f, "pressure_advance");
    r["filament_flow_ratio"]           = first_value<ConfigOptionFloats>(f, "filament_flow_ratio");
    r["nozzle_temperature"]            = first_value<ConfigOptionInts>(f, "nozzle_temperature");
    r["filament_max_volumetric_speed"] = first_value<ConfigOptionFloats>(f, "filament_max_volumetric_speed");
    r["filament_density"]              = first_value<ConfigOptionFloats>(f, "filament_density");
    r["retraction_length"] = first_value<ConfigOptionFloats>(bundle->printers.get_edited_preset().config, "retraction_length");
    // selo "Perfil validado": o perfil saiu com os números publicados pelo fabricante da linha
    if (FilunaPerfisFabricante::validado(f)) {
        int mesa = 0;
        for (const char* c : {"textured_plate_temp", "hot_plate_temp", "eng_plate_temp"})
            if (const auto* o = f.option<ConfigOptionInts>(c); o != nullptr && !o->values.empty() && o->values.front() > 0) {
                mesa = o->values.front();
                break;
            }
        r["validado"] = {{"marca", first_string(f, "filament_vendor")}, {"produto", filament.label(false)},
                         {"bico", r["nozzle_temperature"]}, {"mesa", mesa > 0 ? json(mesa) : json()}};
    }
    return r;
}

// Resina: o fatiamento fica no SLAPrint do Plater (a mesa só guarda o do filamento). Volumes em mm³, como os do
// filamento, para a conta de preço do servidor ser a mesma; o tempo é o mesmo que vai no .cxdlpv4.
json resin_slice_summary(json r)
{
    const SLAPrint& sla = wxGetApp().plater()->sla_print();
    if (!sla.finished())
        return r;
    const SLAPrintStatistics& stats = sla.print_statistics();
    const double peca = stats.objects_used_material, suporte = stats.support_used_material;
    if (peca + suporte <= 0.)
        return r;
    const DynamicPrintConfig& resina = wxGetApp().preset_bundle->sla_materials.get_edited_preset().config;
    const auto* dens = resina.option<ConfigOptionFloat>("material_density");
    const double densidade = dens != nullptr && dens->value > 0 ? dens->value : 1.1; // g/ml
    r["fatiado"]  = true;
    r["tempo_s"]  = std::isfinite(stats.estimated_print_time) ? stats.estimated_print_time : 0.;
    r["camadas"]  = sla.print_layers().size();
    r["volumes"]  = {{"peca", peca}, {"suporte", suporte}, {"torre", 0.}, {"purga", 0.}};
    r["material"] = "RESINA";
    r["gramas_estimadas"] = (peca + suporte) * densidade / 1000.;
    r["trocas_filamento"] = 0;
    return r;
}

json slice_summary()
{
    json r = {{"fatiado", false}, {"objetos", 0}};
    Plater* plater = wxGetApp().plater();
    if (plater == nullptr)
        return r;
    r["objetos"] = plater->model().objects.size();
    if (wxGetApp().preset_bundle->printers.get_edited_preset().printer_technology() == ptSLA)
        return resin_slice_summary(r);
    auto sum = [](const std::map<size_t, double>& m) {
        double s = 0.;
        for (const auto& [id, v] : m)
            s += v;
        return s;
    };
    // 2.5.122: com "Todas as placas" escolhido, soma as mesas. Antes vinha só a mesa aberta, que
    // depois do "Fatiar tudo" é a última, e o painel mostrava o tempo, o peso e o preço dela como se fossem do projeto.
    // "placas" leva cada mesa separada: a conta de preço do servidor cobra a mão de obra por mesa.
    int    com_peca = 0, trocas = 0;
    double model = 0., support = 0., tower = 0., flush = 0., tempo = 0.;
    json   placas = json::array();
    for (PartPlate* plate : filuna_mesas_do_resumo(&com_peca)) {
        if (plate->get_slice_result() == nullptr)
            continue;
        const auto&  stats = plate->get_slice_result()->print_statistics;
        const double m = sum(stats.model_volumes_per_extruder), s = sum(stats.support_volumes_per_extruder),
                     t = sum(stats.wipe_tower_volumes_per_extruder), f = sum(stats.flush_per_filament);
        if (m + s + t <= 0.)
            continue;
        const double segundos = stats.modes[static_cast<size_t>(PrintEstimatedStatistics::ETimeMode::Normal)].time;
        placas.push_back({{"tempo_s", segundos}, {"volumes", {{"peca", m}, {"suporte", s}, {"torre", t}, {"purga", f}}}});
        model += m;
        support += s;
        tower += t;
        flush += f;
        tempo += segundos;
        trocas += int(stats.total_filament_changes);
    }
    if (placas.empty())
        return r;
    const json fil = filament_info();
    const double density = fil.value("filament_density", 1.24) > 0 ? fil.value("filament_density", 1.24) : 1.24;
    r["fatiado"]  = true;
    // 2.5.110: fatiou mas o envio está bloqueado (placa x filamento, fora da mesa...): o suporte remoto vê o motivo
    if (MainFrame* mf = wxGetApp().mainframe)
        if (const std::string b = mf->filuna_motivo_bloqueio(); !b.empty())
            r["bloqueio"] = b;
    r["placas"]   = placas;
    if (com_peca > 1) { // total de várias mesas: a tela diz quantas entraram na soma
        r["mesas"]       = placas.size();
        r["mesas_total"] = com_peca;
    }
    r["tempo_s"]  = tempo;
    r["volumes"]  = {{"peca", model}, {"suporte", support}, {"torre", tower}, {"purga", flush}};
    r["material"] = fil.value("material", std::string("PLA"));
    r["gramas_estimadas"] = (model + support + tower + flush) * density / 1000.;
    r["trocas_filamento"] = trocas;
    return r;
}

// Miniatura do projeto para o Meu espaço: a que o 3MF guarda (a mesma da página inicial do Orca) ou, no projeto
// protegido, a do cabeçalho. Fica guardada pela data do arquivo: a tela pede a lista a cada visita.
std::string miniatura_do_projeto(const std::string& caminho, std::time_t quando)
{
    static std::map<std::string, std::pair<std::time_t, std::string>> guardadas;
    if (const auto it = guardadas.find(caminho); it != guardadas.end() && it->second.first == quando)
        return it->second.second;
    std::string png;
    const boost::filesystem::path p(caminho);
    if (boost::iequals(p.extension().string(), ".3mf"))
        png = FilunaProtegido::cifrado(p) ? FilunaProtegido::miniatura(p) : bbs_3mf_get_thumbnail(caminho.c_str());
    std::string url = png.empty() ? std::string() : "data:image/png;base64," + std::string(wxBase64Encode(png.data(), png.size()).ToUTF8());
    guardadas[caminho] = {quando, url};
    return url;
}

json recent_projects()
{
    json list = json::array();
    for (const std::string& path : wxGetApp().app_config->get_recent_projects()) {
        boost::system::error_code ec;
        const boost::filesystem::path p(path);
        if (!boost::filesystem::exists(p, ec))
            continue;
        json item = {{"caminho", path}, {"nome", p.stem().string()}};
        const std::time_t t = boost::filesystem::last_write_time(p, ec);
        if (!ec) {
            char buf[32];
            std::strftime(buf, sizeof(buf), "%d/%m/%Y %H:%M", std::localtime(&t));
            item["quando"] = buf;
        }
        if (const std::string img = miniatura_do_projeto(path, ec ? 0 : t); !img.empty())
            item["imagem"] = img;
        list.push_back(item);
    }
    std::reverse(list.begin(), list.end());   // newest first
    return {{"projetos", list}};
}

json model_objects()
{
    json list = json::array();
    if (Plater* plater = wxGetApp().plater()) {
        for (const ModelObject* obj : plater->model().objects) {
            const TriangleMeshStats s = obj->get_object_stl_stats();
            const RepairedMeshErrors& e = s.repaired_errors;
            list.push_back({{"nome", obj->name},
                            {"faces", s.number_of_facets},
                            {"bordas_abertas", s.open_edges},
                            {"reparados", e.edges_fixed + e.degenerate_facets + e.facets_removed + e.facets_reversed + e.backwards_edges}});
        }
    }
    return {{"objetos", list}};
}

double num(const json& d, const char* key, double fallback)
{
    if (!d.contains(key))
        return fallback;
    const json& v = d.at(key);
    if (v.is_number())
        return v.get<double>();
    if (v.is_string()) {
        try { return std::stod(v.get<std::string>()); } catch (...) {}
    }
    return fallback;
}

void start_calibration(const std::string& type, const json& p)
{
    Plater* plater = wxGetApp().plater();
    if (plater == nullptr)
        throw std::runtime_error("Preparação indisponível.");
    Calib_Params params;
    params.start = num(p, "inicio", 0.);
    params.end   = num(p, "fim", 0.);
    params.step  = num(p, "passo", 0.);
    if (type == "fluxo") {
        const int pass = num(p, "passe", 1.) >= 2. ? 2 : 1;
        plater->calib_flowrate(false, pass, num(p, "padrao", 0.) >= 1. ? ipMonotonic : ipArchimedeanChords);
        return;
    }
    if (params.step <= 0.)
        throw std::runtime_error("O passo precisa ser maior que zero.");
    if (type == "pa") {
        const int mode = int(num(p, "modo", 1.));
        params.mode          = mode == 3 ? CalibMode::Calib_PA_Tower : mode == 2 ? CalibMode::Calib_PA_Pattern : CalibMode::Calib_PA_Line;
        params.print_numbers = true;
        plater->calib_pa(params);
    } else if (type == "temperatura") {
        params.mode = CalibMode::Calib_Temp_Tower;
        plater->calib_temp(params);
    } else if (type == "vazao_max") {
        params.mode = CalibMode::Calib_Vol_speed_Tower;
        plater->calib_max_vol_speed(params);
    } else if (type == "retracao") {
        params.mode = CalibMode::Calib_Retraction_tower;
        plater->calib_retraction(params);
    } else {
        throw std::runtime_error("Calibração desconhecida.");
    }
}

json apply_calibration(const std::string& option, double value)
{
    // Retraction lives in the printer preset; the rest in the filament preset.
    const bool printer_opt = option == "retraction_length";
    if (option != "pressure_advance" && option != "filament_flow_ratio" && option != "nozzle_temperature" &&
        option != "filament_max_volumetric_speed" && !printer_opt)
        throw std::runtime_error("Ajuste desconhecido.");
    // Filamento: grava no perfil do filamento da peça (perfil do usuário derivado, ligado ao tipo da bobina).
    if (!printer_opt)
        return FilunaPerfilBobina::gravar_calibracao(filuna_indice_da_peca(), option, value);
    Tab* tab = wxGetApp().get_tab(Preset::TYPE_PRINTER);
    if (tab == nullptr || tab->get_config() == nullptr)
        throw std::runtime_error("Perfil indisponível.");
    DynamicPrintConfig cfg = *tab->get_config();
    auto*              f   = cfg.option<ConfigOptionFloats>(option);
    if (f == nullptr)
        throw std::runtime_error("Este perfil não tem esse ajuste.");
    for (double& v : f->values)
        v = value;
    tab->load_config(cfg);
    tab->update_dirty();
    return {{"filamento", wxGetApp().preset_bundle->printers.get_edited_preset().label(false)}};
}

std::string ai_context()
{
    const json f = filament_info();
    const json s = slice_summary();
    std::ostringstream out;
    out << "Impressora: " << f.value("impressora", std::string()) << " (bico " << f.value("bico", 0.4) << " mm)\n";
    out << "Filamento: " << f.value("filamento", std::string()) << ", material " << f.value("material", std::string())
        << ", bico " << f.value("nozzle_temperature", 0.) << " °C, fluxo " << f.value("filament_flow_ratio", 1.)
        << ", pressure advance " << f.value("pressure_advance", 0.) << "\n";
    if (s.contains("mesas"))
        out << "Fatiamento, total de " << s.value("mesas", 0) << " de " << s.value("mesas_total", 0) << " mesas: ";
    else if (s.value("fatiado", false))
        out << "Fatiamento: ";
    if (s.value("fatiado", false))
        out << int(s.value("tempo_s", 0.) / 60) << " min, cerca de " << int(s.value("gramas_estimadas", 0.))
            << " g, " << s.value("trocas_filamento", 0) << " trocas de filamento\n";
    else
        out << "Mesa ainda não fatiada; " << s.value("objetos", 0) << " objeto(s) na mesa.\n";
    return out.str();
}

// The current plate rendered as a PNG data URL, for product photos in the catalog.
json plate_image()
{
    Plater* plater = wxGetApp().plater();
    if (plater == nullptr || plater->model().objects.empty())
        throw std::runtime_error("Coloque um modelo na mesa primeiro.");
    PartPlateList& plates = plater->get_partplate_list();
    plater->update_plate_thumbnails(plates.get_curr_plate_index(), true);
    PartPlate* plate = plates.get_curr_plate();
    const ThumbnailData& data = plate->thumbnail_data;
    if (!data.is_valid())
        throw std::runtime_error("Não consegui gerar a imagem da mesa.");
    size_t size = 0;
    void* png = tdefl_write_image_to_png_file_in_memory_ex(data.pixels.data(), data.width, data.height, 4, &size, MZ_DEFAULT_LEVEL, 1);
    if (png == nullptr)
        throw std::runtime_error("Não consegui gerar a imagem da mesa.");
    const wxString b64 = wxBase64Encode(png, size);
    mz_free(png);
    return {{"imagem", "data:image/png;base64," + std::string(b64.ToUTF8())}};
}

// Photos picked on the computer, returned as data URLs (the page uploads them to the catalog).
json pick_images(wxWindow* parent)
{
    wxFileDialog dlg(parent, _L("Choose photos"), wxEmptyString, wxEmptyString, "JPG, PNG, WEBP (*.jpg;*.jpeg;*.png;*.webp)|*.jpg;*.jpeg;*.png;*.webp",
                     wxFD_OPEN | wxFD_FILE_MUST_EXIST | wxFD_MULTIPLE);
    json list = json::array();
    if (dlg.ShowModal() != wxID_OK)
        return {{"imagens", list}};
    wxArrayString paths;
    dlg.GetPaths(paths);
    for (const wxString& path : paths) {
        wxFile file(path);
        if (!file.IsOpened() || file.Length() <= 0 || file.Length() > 8 * 1024 * 1024)
            continue;
        std::vector<char> buf(size_t(file.Length()));
        if (static_cast<size_t>(file.Read(buf.data(), buf.size())) != buf.size())
            continue;
        const wxString ext = wxFileName(path).GetExt().Lower();
        const std::string mime = ext == "png" ? "image/png" : ext == "webp" ? "image/webp" : "image/jpeg";
        list.push_back({{"nome", std::string(wxFileName(path).GetFullName().ToUTF8())},
                        {"imagem", "data:" + mime + ";base64," + std::string(wxBase64Encode(buf.data(), buf.size()).ToUTF8())}});
        if (list.size() >= 12)
            break;
    }
    return {{"imagens", list}};
}

// Paramétricos: cada modelo é um pacote HTML+JS do servidor (/api/slicer/v1/recursos), instalado em
// <data_dir>/filuna/parametricos/<id>/<versão>/ e aberto nesta mesma janela. O roteiro abaixo entra em toda página
// do pacote: põe o botão de voltar e troca o "baixar STL" do gerador por "colocar na mesa da Preparação".
// Na versão da Microsoft Store fica na LocalState do pacote: em %APPDATA% o Windows esconde os arquivos do WebView2.
boost::filesystem::path pasta_parametricos()
{
    const std::string pacote = pasta_local_do_pacote();
    return boost::filesystem::path(pacote.empty() ? data_dir() : pacote) / "filuna" / "parametricos";
}

// Cor de cada extrusora escolhida no paramétrico, gravada no 3MF em Metadata/filuna_filamentos.json:
// {"versao":1,"filamentos":[{"extrusora":1,"cor":"#RRGGBB"}, ...]}. Sem o arquivo, devolve vazio.
std::map<int, std::string> cores_do_parametrico(const wxMemoryBuffer& bin)
{
    std::map<int, std::string> cores;
    mz_zip_archive             zip;
    mz_zip_zero_struct(&zip);
    if (!mz_zip_reader_init_mem(&zip, bin.GetData(), bin.GetDataLen(), 0))
        return cores;
    size_t tam   = 0;
    void*  dados = mz_zip_reader_extract_file_to_heap(&zip, "Metadata/filuna_filamentos.json", &tam, 0);
    mz_zip_reader_end(&zip);
    if (dados == nullptr)
        return cores;
    const json j = json::parse(std::string(static_cast<const char*>(dados), tam), nullptr, false);
    mz_free(dados);
    if (!j.is_object() || !j.contains("filamentos") || !j["filamentos"].is_array())
        return cores;
    static const std::regex hex("^#[0-9A-Fa-f]{6}$");
    for (const json& f : j["filamentos"]) {
        if (!f.is_object() || !f.contains("extrusora") || !f["extrusora"].is_number_integer() || !f.contains("cor") || !f["cor"].is_string())
            continue;
        const int   n   = f["extrusora"].get<int>();
        std::string cor = f["cor"].get<std::string>();
        if (n < 1 || n > int(MAXIMUM_EXTRUDER_NUMBER) || !std::regex_match(cor, hex))
            continue;
        for (char& c : cor)
            c = char(std::toupper((unsigned char) c));
        cores.emplace(n, cor);
    }
    return cores;
}

// Põe nos filamentos da Preparação as cores do paramétrico, criando os filamentos que faltam, para a peça aparecer
// e ser mapeada na impressora com as cores que o cliente escolheu. Roda antes de carregar a peça: assim nenhuma
// parte cai numa extrusora que ainda não existe.
void aplicar_cores_parametrico(const std::map<int, std::string>& cores)
{
    PresetBundle* bundle = wxGetApp().preset_bundle;
    Plater*       plater = wxGetApp().plater();
    if (bundle == nullptr || plater == nullptr || cores.empty())
        return;
    const size_t precisa = size_t(cores.rbegin()->first);
    while (bundle->num_physical_filaments() < precisa && bundle->filament_presets.size() < MAXIMUM_EXTRUDER_NUMBER) {
        const size_t antes = bundle->num_physical_filaments();
        const auto   cor   = cores.find(int(antes + 1));
        plater->sidebar().add_custom_filament(wxColour(wxString::FromUTF8(cor != cores.end() ? cor->second : std::string("#FFFFFF"))));
        if (bundle->num_physical_filaments() == antes)
            break;
    }
    DynamicPrintConfig* cfg   = &bundle->project_config;
    auto*               cor   = static_cast<ConfigOptionStrings*>(cfg->option("filament_colour")->clone());
    auto*               multi = static_cast<ConfigOptionStrings*>(cfg->option("filament_multi_colour")->clone());
    auto*               tipo  = static_cast<ConfigOptionStrings*>(cfg->option("filament_colour_type")->clone());
    const size_t        total = bundle->num_physical_filaments();
    for (const auto& [n, hex] : cores) {
        const size_t i = size_t(n - 1);
        if (i >= total)
            continue;
        for (ConfigOptionStrings* opt : {cor, multi, tipo})
            if (opt->values.size() <= i)
                opt->values.resize(i + 1);
        cor->values[i]   = hex;
        multi->values[i] = hex;
        tipo->values[i]  = "1";
    }
    DynamicPrintConfig novo = *cfg;
    novo.set_key_value("filament_colour", cor);
    novo.set_key_value("filament_multi_colour", multi);
    novo.set_key_value("filament_colour_type", tipo);
    cfg->apply(novo);
    plater->update_project_dirty_from_presets();
    bundle->export_selections(*wxGetApp().app_config);
    plater->sidebar().update_all_preset_comboboxes();
    plater->on_config_change(novo);
}

const char* const ROTEIRO_PARAMETRICO = R"JS((function () {
  if (location.hostname !== "parametricos.filuna.local" && !/\/filuna\/parametricos\//.test(decodeURIComponent(location.href).replace(/\\/g, "/"))) return;
  function env(acao, d) { try { window.wx.postMessage(JSON.stringify({ filuna: 1, id: "pm" + Date.now(), acao: acao, dados: d || {} })); } catch (e) {} }
  // FilunaSlicer.impressora(): o paramétrico pergunta impressora, bico e camada do programa e gera a peça certa
  // (ex.: livro com bico 0,2 sai com camada 0,1). Promessa; dá null se o programa não responder em 3 s.
  var esperando = {}, F = window.Filuna = window.Filuna || {}, respAntiga = F._resposta;
  F._resposta = function (id, ok, d) {
    var f = esperando[id]; if (f) { delete esperando[id]; f(ok ? d : null); return; }
    if (respAntiga) return respAntiga.apply(this, arguments);
  };
  window.FilunaSlicer = { impressora: function () {
    return new Promise(function (res) {
      var id = "pi" + Date.now() + Math.random().toString(36).slice(2);
      esperando[id] = res;
      setTimeout(function () { if (esperando[id]) { delete esperando[id]; res(null); } }, 3000);
      try { window.wx.postMessage(JSON.stringify({ filuna: 1, id: id, acao: "parametrico.impressora", dados: {} })); }
      catch (e) { delete esperando[id]; res(null); }
    });
  } };
  function aviso(t) {
    var a = document.getElementById("flAviso"); if (!a) return;
    a.textContent = t; a.style.display = "block"; clearTimeout(a._t); a._t = setTimeout(function () { a.style.display = "none"; }, 5000);
  }
  // Botão Voltar (pedido do dono, 09/12/2026: o antigo "← Paramétricos" pequeno à direita não era achado). Fica no alto
  // à esquerda, grande, no mesmo estilo do FilunaVoltar das telas; Esc e o botão "voltar" do mouse também voltam.
  document.addEventListener("DOMContentLoaded", function () {
    var st = document.createElement("style");
    st.textContent = "#flVoltar{position:fixed;top:12px;left:12px;z-index:2147483647;display:inline-flex;align-items:center;gap:9px;height:42px;" +
      "padding:0 18px 0 12px;border-radius:999px;border:1px solid #E4E7EE;background:rgba(255,255,255,.96);color:#141824;" +
      "font:700 15px Inter,'Segoe UI',system-ui,sans-serif;cursor:pointer;box-shadow:0 4px 14px rgba(20,24,36,.14);backdrop-filter:blur(6px);" +
      "transition:border-color .15s,color .15s,transform .15s}" +
      "#flVoltar svg{width:20px;height:20px;fill:none;stroke:#FF2E8A;stroke-width:2.6;stroke-linecap:round;stroke-linejoin:round;transition:transform .15s}" +
      "#flVoltar:hover{border-color:#FF2E8A;color:#C2185B}#flVoltar:hover svg{transform:translateX(-2px)}" +
      "#flVoltar:focus-visible{outline:3px solid rgba(255,46,138,.35);outline-offset:2px}" +
      "#flAviso{position:fixed;top:14px;right:14px;z-index:2147483647;display:none;background:#1F8F5F;color:#fff;border-radius:10px;" +
      "padding:9px 14px;font:600 13.5px Inter,'Segoe UI',sans-serif;box-shadow:0 4px 14px rgba(20,24,36,.18)}";
    document.head.appendChild(st);
    var b = document.createElement("button");
    b.id = "flVoltar"; b.type = "button"; b.title = "Voltar à lista (Esc)";
    b.innerHTML = '<svg viewBox="0 0 24 24" aria-hidden="true"><path d="M19 12H5"/><path d="M11 6l-6 6 6 6"/></svg><span>Voltar</span>';
    b.onclick = function () { env("parametrico.voltar"); };
    var a = document.createElement("span"); a.id = "flAviso";
    document.body.appendChild(b); document.body.appendChild(a);
    document.addEventListener("keydown", function (e) {
      var el = document.activeElement;
      if (e.key != "Escape" || e.defaultPrevented || (el && (/^(INPUT|TEXTAREA|SELECT)$/.test(el.tagName) || el.isContentEditable))) return;
      if (document.querySelector("dialog[open],[aria-modal=true]")) return;
      e.preventDefault(); env("parametrico.voltar");
    });
    document.addEventListener("mouseup", function (e) { if (e.button == 3) { e.preventDefault(); env("parametrico.voltar"); } }, true);
  });
  function mandar(href, nome) {
    fetch(href).then(function (r) { return r.arrayBuffer(); }).then(function (ab) {
      var u = new Uint8Array(ab), s = "";
      for (var k = 0; k < u.length; k += 0x8000) s += String.fromCharCode.apply(null, u.subarray(k, k + 0x8000));
      env("parametrico.mesa", { nome: nome, dados: btoa(s) });
      aviso("Peça enviada para a mesa da Preparação");
    }).catch(function () { aviso("Não deu para pegar a peça gerada"); });
  }
  function peca(a) { return a && a.download && /\.(stl|3mf|obj)$/i.test(a.download) && /^(blob:|data:)/.test(a.href || ""); }
  var clicar = HTMLAnchorElement.prototype.click;
  HTMLAnchorElement.prototype.click = function () { if (peca(this)) { mandar(this.href, this.download); return; } return clicar.apply(this, arguments); };
  document.addEventListener("click", function (ev) {
    var a = ev.target && ev.target.closest ? ev.target.closest("a[download]") : null;
    if (peca(a)) { ev.preventDefault(); ev.stopPropagation(); mandar(a.href, a.download); }
  }, true);
})();)JS";

const char* const HOST_PARAMETRICOS = "parametricos.filuna.local";

bool url_de_parametrico(const wxString& url)
{
    wxString u = url.Lower();
    u.Replace("\\", "/");
    u.Replace("%5c", "/");
    return u.StartsWith(wxString("https://") + HOST_PARAMETRICOS + "/") || u.Contains("/filuna/parametricos/");
}

// Pacote com módulos JS (three.js etc.) não roda de file:// (o navegador bloqueia módulos sem origem). No Windows a
// pasta dos paramétricos vira https://parametricos.filuna.local/ dentro do próprio WebView2, sem servidor nenhum.
bool mapear_parametricos(wxWebView* b)
{
#if wxUSE_WEBVIEW_EDGE
    ICoreWebView2* wv = b != nullptr ? (ICoreWebView2*) b->GetNativeBackend() : nullptr;
    if (wv == nullptr)
        return false;
    ICoreWebView2_3* wv3 = nullptr;
    if (wv->QueryInterface(&wv3) != S_OK || wv3 == nullptr)
        return false;
    const std::wstring pasta = pasta_parametricos().wstring();
    const HRESULT      hr    = wv3->SetVirtualHostNameToFolderMapping(wxString(HOST_PARAMETRICOS).wc_str(), pasta.c_str(),
                                                                       COREWEBVIEW2_HOST_RESOURCE_ACCESS_KIND_ALLOW);
    wv3->Release();
    return hr == S_OK;
#else
    (void) b;
    return false;
#endif
}

// Item 7 (IA da câmera): a pasta ia/ das telas vira https://ia.filuna.local/ neste WebView2, para o ONNX Runtime da
// web carregar o módulo e o WebAssembly (de file:// o navegador bloqueia). Só a pasta ia/, só leitura.
bool mapear_ia(wxWebView* b)
{
#if wxUSE_WEBVIEW_EDGE
    ICoreWebView2* wv = b != nullptr ? (ICoreWebView2*) b->GetNativeBackend() : nullptr;
    if (wv == nullptr)
        return false;
    ICoreWebView2_3* wv3 = nullptr;
    if (wv->QueryInterface(&wv3) != S_OK || wv3 == nullptr)
        return false;
    const std::wstring pasta = (boost::filesystem::path(resources_dir()) / "web" / "filuna" / "ia").wstring();
    const HRESULT      hr    = wv3->SetVirtualHostNameToFolderMapping(wxString(FilunaCameraIA::HOST).wc_str(), pasta.c_str(),
                                                                       COREWEBVIEW2_HOST_RESOURCE_ACCESS_KIND_ALLOW);
    wv3->Release();
    return hr == S_OK;
#else
    (void) b;
    return false;
#endif
}

} // namespace

// Cores do paramétrico (Metadata/filuna_filamentos.json) para quem abre a peça por outro caminho (envio da IA /
// catálogo, FilunaImpressao.cpp): antes esse caminho não aplicava as cores e a peça abria de uma cor só.
bool filuna_aplicar_cores_do_arquivo(const std::string& caminho)
{
    boost::nowide::ifstream f(caminho, std::ios::binary);
    if (!f)
        return false;
    std::string dados((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    wxMemoryBuffer bin;
    bin.AppendData(dados.data(), dados.size());
    const std::map<int, std::string> cores = cores_do_parametrico(bin);
    if (cores.empty())
        return false;
    aplicar_cores_parametrico(cores);
    return true;
}

// Filuna Slicer Admin (item 6): admin.* só responde à admin.html do próprio programa que está aberta agora; se a aba
// navegar para outra página, o pedido não passa.
bool FilunaPanel::tela_admin_aberta() const
{
    if (m_browser == nullptr || !m_url.EndsWith("admin.html"))
        return false;
    wxString u = m_browser->GetCurrentURL().Lower();
    u.Replace("\\", "/");
    const size_t corte = u.find_first_of("?#");
    if (corte != wxString::npos)
        u = u.substr(0, corte);
    return u.StartsWith("file:") && u.EndsWith("/admin.html");
}

FilunaPanel::FilunaPanel(wxWindow* parent, const std::string& page) : wxPanel(parent, wxID_ANY)
{
    SetBackgroundColour(wxColour(0xED, 0xEB, 0xE7));
    FilunaDispositivos::monitor_iniciar(); // vigia das impressoras: avisos e estado para a conta, com qualquer aba aberta
    // Câmera WebRTC das Creality (K2, K1C novo, Hi): o repasse local avisa a tela (camera-webrtc.js) para abrir a
    // câmera ("pedir"), desligar ("parar") ou pedir um quadro inteiro ("chave"). O aviso sai de outra linha de
    // execução; vai para as telas pela linha da tela.
    static bool aviso_webrtc = false;
    if (!aviso_webrtc) {
        aviso_webrtc = true;
        Filuna::CameraRelay::set_webrtc_aviso([](const std::string& evento, const std::string& dev_id) {
            if (wxTheApp == nullptr) // o programa está fechando
                return;
            wxGetApp().CallAfter([evento, dev_id] { FilunaPanel::broadcast("camera.webrtc." + evento, {{"dev_id", dev_id}}); });
        });
    }
    // Fase 7: correção de páginas vinda do servidor (recurso "telas" da geração deste programa, no catálogo assinado)
    // vale sobre as embutidas quando é mais nova.
    boost::filesystem::path base = boost::filesystem::path(resources_dir()) / "web" / "filuna";
    const std::string atualizadas =
        Filuna::Recursos::dir_da_correcao((boost::filesystem::path(data_dir()) / "filuna" / "recursos").string(), "telas",
                                          Filuna::versao_embutida("telas"));
    if (!atualizadas.empty() && boost::filesystem::exists(boost::filesystem::path(atualizadas) / page)) {
        base = atualizadas;
        BOOST_LOG_TRIVIAL(info) << "Filuna: tela " << page << " vem da correção do servidor: " << atualizadas;
    }
    m_url = file_url_from_path(boost::filesystem::path(caminho_fora_do_pacote((base / page).string())));
    auto* sizer = new wxBoxSizer(wxVERTICAL);
    SetSizer(sizer);
    create_browser();
    m_reset_on_show = WebView::NeedsRecreateOnShow();
    panels().insert(this);
    Bind(wxEVT_DESTROY, [this](wxWindowDestroyEvent& e) {
        if (e.GetEventObject() == this)
            panels().erase(this);
        e.Skip();
    });
}

void FilunaPanel::create_browser()
{
    m_browser = WebView::CreateWebView(this, wxEmptyString);
    if (m_browser == nullptr)
        return;
    m_browser->Bind(wxEVT_WEBVIEW_SCRIPT_MESSAGE_RECEIVED, &FilunaPanel::on_script_message, this, m_browser->GetId());
    // Idioma das telas (e, em inglês, o dicionário e o tradutor) antes da página carregar: a tela já nasce traduzida.
    m_browser->AddUserScript(wxString::FromUTF8(Filuna::roteiro_telas()));
    if (m_url.EndsWith("parametricos.html"))
        m_browser->AddUserScript(wxString::FromUTF8(ROTEIRO_PARAMETRICO));
    GetSizer()->Insert(0, m_browser, wxSizerFlags().Expand().Proportion(1));
    WebView::LoadUrl(m_browser, m_url);
    Layout();
}

bool FilunaPanel::Show(bool show)
{
    if (show && m_reset_on_show && m_browser != nullptr) {
        m_reset_on_show = false;
        m_browser->Destroy();
        create_browser();
    }
    const bool changed = wxPanel::Show(show);
    if (show)
        send_event("mostrar");
    else {
        send_event("esconder"); // a tela para o que só serve com ela na frente (câmeras dos cartões do Dispositivo)
        if (m_estado_timer)
            m_estado_timer->Stop();
    }
    return changed;
}

void FilunaPanel::send_event(const std::string& name, const json& data)
{
    if (m_browser == nullptr)
        return;
    WebView::RunScript(m_browser, wxString::FromUTF8("window.Filuna && Filuna._evento(" + json(name).dump() + "," + data.dump() + ");"));
}

void FilunaPanel::reply(const std::string& id, bool ok, const json& data)
{
    if (m_browser == nullptr)
        return;
    WebView::RunScript(m_browser, wxString::FromUTF8("window.Filuna && Filuna._resposta(" + json(id).dump() + "," + (ok ? "true" : "false") + "," +
                                                     data.dump() + ");"));
}

void FilunaPanel::open_tab(const std::string& tab, const std::string& section)
{
    MainFrame* frame = wxGetApp().mainframe;
    if (frame == nullptr)
        return;
    if (tab == "novidades") { // "O que há de novo" (Início e telas Filuna): cartão das novidades da versão
        FilunaNovidades::mostrar();
        return;
    }
    pending_section() = section;
    frame->select_filuna_tab(tab);
    if (!section.empty())
        for (FilunaPanel* p : panels())
            p->send_event("secao", {{"secao", section}});
}

void FilunaPanel::broadcast(const std::string& name, const json& data)
{
    for (FilunaPanel* p : panels())
        p->send_event(name, data);
}

void FilunaPanel::account_changed(const std::string& token, const FilunaPanel* source)
{
    FilunaSync::instancia().avisar(token); // entrou ou saiu da conta: sincroniza (ou para) com a conta nova
    FilunaAtualizacao::instancia().avisar(token); // e confere se há recursos ou módulos novos
    FilunaManutencao::conta(token);               // e se há versão nova do programa
    FilunaMensagens::conta_mudou();               // e se há mensagens da Filuna para esta conta
    FilunaChaves::atualizar();                    // e quais funções novas estão ligadas para esta conta
    for (FilunaPanel* p : panels())
        if (p != source)
            p->send_event("conta", {{"token", token}});
    if (source != nullptr)
        if (WebViewPanel* home = WebViewPanel::if_built()) {
            const std::string js = "if (window.FlTokenDeFora) FlTokenDeFora(" + json(token).dump() + ");";
            home->RunScript(wxString::FromUTF8(js));
        }
}

void FilunaPanel::on_script_message(wxWebViewEvent& evt)
{
    json msg;
    try {
        msg = json::parse(evt.GetString().ToUTF8().data());
    } catch (...) {
        return;
    }
    if (!msg.is_object() || msg.value("filuna", 0) != 1)
        return;
    // Só as telas do próprio programa (file://) falam com o Slicer. Página da internet aberta aqui dentro (a Farm do
    // site) não chega aos comandos de impressora, arquivos e conta.
    if (m_browser == nullptr)
        return;
    const wxString atual = m_browser->GetCurrentURL();
    const bool     param = url_de_parametrico(atual);
    if (!atual.Lower().StartsWith("file:") && !param)
        return;
    const std::string id     = msg.value("id", std::string());
    const std::string action = msg.value("acao", std::string());
    // Página de um paramétrico (pacote do servidor): só pode pôr a peça na mesa, voltar à lista e saber qual impressora,
    // bico e camada estão escolhidos (para gerar a peça já certa para eles, sem o cliente mexer em nada).
    // Pode também usar a IA ao lado (FilunaIALado.cpp): a geração sai na conta do cliente, na janela dela.
    if (param && action != "parametrico.mesa" && action != "parametrico.voltar" && action != "parametrico.impressora" &&
        action.rfind("ia.lado.", 0) != 0)
        return;
    const json data          = msg.contains("dados") && msg["dados"].is_object() ? msg["dados"] : json::object();
    // Rede (assistência remota): testar portas e procurar na rede levam segundos; rodam fora da linha da tela, para o
    // programa do cliente não congelar, e respondem quando terminam (se esta tela ainda estiver aberta).
    // Raio X do equipamento: leitura e testes esperam a impressora (e leem o estado pela linha da tela), então também
    // rodam fora dela. teste.estado, parar e presenca respondem na hora (mais abaixo).
    // 2.5.107, item 4a (chave "diagnosticar"): o que o programa sabe da impressora é lido aqui, na linha da tela; a rede, a
    // porta da marca e a hora do servidor são testadas fora dela, e a resposta volta quando termina.
    if (action == "diagnosticar.rodar") {
        if (!FilunaChaves::ligada("diagnosticar")) {
            reply(id, false, {{"erro", "Função ainda não liberada."}});
            return;
        }
        const json dados = FilunaDispositivos::diagnosticar_dados(data.value("dev_id", std::string()));
        if (dados.contains("erro")) {
            reply(id, false, dados);
            return;
        }
        FilunaPanel* eu = this;
        std::thread([eu, id, dados] {
            json r;
            bool ok = true;
            try {
                r = FilunaDispositivos::diagnosticar_rede(dados);
            } catch (const std::exception& e) {
                ok = false;
                r  = {{"erro", "Não deu para terminar o diagnóstico agora. Tente de novo."}};
                BOOST_LOG_TRIVIAL(error) << "Filuna Diagnosticar: " << e.what();
            }
            wxGetApp().CallAfter([eu, id, ok, r] {
                if (panels().count(eu))
                    eu->reply(id, ok, r);
            });
        }).detach();
        return;
    }
    // Filuna Slicer Admin (item 6): a tela admin.html pede os dados do painel pela API do app Filuna Admin; o pedido
    // vai pela rede fora da tela e o token não sai do C++. Só na instalação do administrador.
    if (action == "admin.api" && tela_admin_aberta() && FilunaAdmin::instalacao_admin()) {
        FilunaPanel* eu = this;
        std::thread([eu, id, data] {
            json r;
            bool ok = true;
            try {
                r = FilunaAdmin::api(data.value("metodo", std::string("GET")), data.value("rota", std::string()),
                                     data.contains("corpo") ? data["corpo"] : json::object());
            } catch (const std::exception& e) {
                ok = false;
                r  = {{"erro", e.what()}};
            }
            wxGetApp().CallAfter([eu, id, ok, r] {
                if (panels().count(eu))
                    eu->reply(id, ok, r);
            });
        }).detach();
        return;
    }
    // Módulo Blender (beta): ler o tamanho do download e rodar o Blender demoram; fora da linha da tela (FilunaBlender.cpp)
    if (action == "blender.estado" || action == "blender.executar") {
        FilunaPanel* eu = this;
        std::thread([eu, id, action, data] {
            json r;
            bool ok = true;
            try {
                r = *FilunaBlender::acao(action, data);
            } catch (const std::exception& e) {
                ok = false;
                r  = {{"erro", e.what()}};
            }
            wxGetApp().CallAfter([eu, id, ok, r] {
                if (panels().count(eu))
                    eu->reply(id, ok, r);
            });
        }).detach();
        return;
    }
    if (action == "rede.diagnostico" || action == "rede.procurar" || action == "diagnostico.ler" || action == "diagnostico.testes" ||
        action == "diagnostico.testar") {
        FilunaPanel* eu = this;
        std::thread([eu, id, action, data] {
            json r;
            bool ok = true;
            try {
                if (action == "diagnostico.ler")
                    r = FilunaDiagnostico::ler(data.value("dev_id", std::string()), data.value("origem", std::string("cliente")));
                else if (action == "diagnostico.testes")
                    r = FilunaDiagnostico::testes(data.value("dev_id", std::string()));
                else if (action == "diagnostico.testar")
                    r = FilunaDiagnostico::testar(data);
                else
                r = action == "rede.procurar" ? FilunaDispositivos::rede_procurar()
                                              : FilunaDispositivos::rede_diagnostico(data.value("ip", std::string()), data.value("fabricante", std::string()));
            } catch (const std::exception& e) {
                ok = false;
                r  = {{"erro", e.what()}};
            }
            wxGetApp().CallAfter([eu, id, ok, r, action]() mutable {
                if (action == "rede.procurar")
                    r["descobertas"] = FilunaDispositivos::descobertas(); // impressoras que a busca da marca já achou
                if (panels().count(eu))
                    eu->reply(id, ok, r);
            });
        }).detach();
        return;
    }
    // Câmera WebRTC das Creality: a tela camera-webrtc.js pergunta a porta e o código do repasse local (só as telas
    // do próprio programa chegam aqui) e pede para levar o pedido de vídeo dela até a impressora. A conversa com a
    // impressora espera a rede, então roda fora da linha da tela. O pedido (SDP) não vai para o diagnóstico do servidor.
    if (action == "camera.webrtc.info") {
        reply(id, true, {{"porta", Filuna::CameraRelay::porta()}, {"k", Filuna::CameraRelay::token()}});
        return;
    }
    if (action == "camera.webrtc.negociar") {
        FilunaPanel* eu = this;
        std::thread([eu, id, data] {
            json r;
            bool ok = true;
            try {
                r = Filuna::webrtc_negociar(data.value("dev_id", std::string()), data.value("sdp", std::string()));
            } catch (const std::runtime_error& e) {
                ok = false;
                r  = {{"erro", e.what()}};
            } catch (const std::exception&) {
                ok = false;
                r  = {{"erro", "Não deu para abrir a câmera da impressora agora. Tente de novo."}};
            }
            // fora do try: não pode lançar (linha solta sem quem pegue a exceção) — dev_id que não é texto vira vazio
            const std::string dev_id = data.is_object() && data.contains("dev_id") && data["dev_id"].is_string()
                                           ? data["dev_id"].get<std::string>()
                                           : std::string();
            wxGetApp().CallAfter([eu, id, ok, r, dev_id] {
                // Detetive (2.5.118): a câmera não abriu; ele descobre o motivo e explica no cartão (só enfileira)
                if (!ok && !wxGetApp().is_closing())
                    FilunaDetetive::camera_falhou(dev_id, r.value("erro", std::string()));
                if (panels().count(eu))
                    eu->reply(id, ok, r);
            });
        }).detach();
        return;
    }
    try {
        json r;
        if (!FilunaManutencao::acao(action, data, r))
            r = handle(action, data);
        // Diagnóstico: resposta com "erro" também vai para o servidor (o dono vê em /admin/diagnostico)
        if (r.is_object() && r.contains("erro") && r["erro"].is_string()) {
            // a recusa do "Investigar" não é defeito e os dados dela levam o endereço que o cliente digitou: não vai ao servidor
            if (action != "detetive.investigar")
                FilunaManutencao::diagnostico(action, r["erro"].get<std::string>(), {{"dados", data}});
            FilunaDetetive::acao_falhou(action, data); // conexão ou comando da impressora com erro: o Detetive olha (só enfileira)
        }
        reply(id, true, r);
    } catch (const std::exception& e) {
        BOOST_LOG_TRIVIAL(warning) << "Filuna bridge " << action << ": " << e.what();
        // erros de rotina de conta/sincronia sem internet não são defeito do programa
        if (action.rfind("dispositivos.", 0) == 0 || action.rfind("atualizacao.", 0) == 0 || action.rfind("camera.", 0) == 0 ||
            action.rfind("fatiar", 0) == 0 || action.rfind("imprimir", 0) == 0)
            FilunaManutencao::diagnostico(action, e.what(), {{"dados", data}});
        FilunaDetetive::acao_falhou(action, data); // só as ações de conexão e comando da impressora interessam ao Detetive
        reply(id, false, {{"erro", e.what()}});
    }
}

json FilunaPanel::handle(const std::string& action, const json& d)
{
    // Banco local (estoque, histórico, painel, manutenção): FilunaDados.cpp.
    if (auto dados = filuna_dados_acao(action, d))
        return *dados;
    // Assistente de impressão (etapas, conferência da peça, ajustes, pasta automática): FilunaAssistente.cpp.
    if (auto assistente = filuna_assistente_acao(action, d))
        return *assistente;
    // Post nas redes sociais (só com a ferramenta liberada para a conta): FilunaMidia.cpp.
    if (auto ia = filuna_ia_lado_acao(action, d))
        return *ia;
    if (auto midia = filuna_midia_acao(action, d))
        return *midia;
    if (auto estudio = FilunaEstudio::acao(action, d)) // estúdio fotográfico da peça: FilunaEstudio.cpp
        return *estudio;
    if (auto novidades = FilunaNovidades::acao(action, d)) // cartão das novidades da versão: FilunaNovidades.cpp
        return *novidades;
    if (auto primeira = FilunaPrimeiraAbertura::acao(action, d)) // país e idioma na instalação nova: FilunaPrimeiraAbertura.cpp
        return *primeira;
    if (auto tresmf = FilunaTresMF::acao(action, d)) // 3MF feito para outra impressora: FilunaTresMF.cpp
        return *tresmf;
    if (auto verif = FilunaVerificacao::acao(action, d)) // impressoras conferidas ao abrir: FilunaVerificacao.cpp
        return *verif;
    if (auto auto_v = FilunaAutoverificacao::acao(action, d)) // autoverificação da impressora: FilunaAutoverificacao.cpp
        return *auto_v;
    if (auto det = FilunaDetetive::acao(action, d)) // Detetive das conexões da impressora (2.5.118): FilunaDetetive.cpp
        return *det;
    if (auto blender = FilunaBlender::acao(action, d)) // módulo Blender (beta), baixado só quando o cliente pede
        return *blender;
    if (auto chaves = FilunaChaves::acao(action, d)) // funções novas ligadas pelo servidor: FilunaChaves.cpp
        return *chaves;
    if (auto fabricante = FilunaPerfisFabricante::acao(action, d)) // perfis dos fabricantes (item 5): FilunaPerfisFabricante.cpp
        return *fabricante;
    if (action == "ia.preparar") { // item 7: a página da IA da câmera em https://ia.filuna.local/ (módulos e wasm não rodam de file://)
        // 2.5.108 olhava só a chave da equipe: para os clientes (camera_ia_beta) a página da IA nunca abria e a vigia
        // dizia "não está ativa" (8 avisos de clientes em 16/12, contagem do beta)
        if (!FilunaCameraIA::liberada())
            return json{{"ligada", false}};
        const bool mapeou = mapear_ia(m_browser);
        return json{{"ligada", true}, {"url", mapeou ? std::string("https://") + FilunaCameraIA::HOST + "/vigia.html" : std::string()}};
    }
    if (auto ia = FilunaCameraIA::acao(action, d)) // IA da câmera (item 7): FilunaCameraIA.cpp
        return *ia;
    if (auto mensagens = FilunaMensagens::acao(action, d)) // caixa de mensagens no canto: FilunaMensagens.cpp
        return *mensagens;
    // Filuna Slicer Admin (item 6): só a tela admin.html, e só na instalação do administrador (FilunaAdmin.cpp).
    // Em qualquer outra tela ou na versão da loja, admin.* não existe e cai no "ação desconhecida" de sempre.
    if (action.rfind("admin.", 0) == 0 && tela_admin_aberta())
        if (auto admin = FilunaAdmin::acao(action, d))
            return *admin;
#ifdef SLIC3R_CAD
    // Filuna CAD com a IA do cliente (Modelar com IA): CAD/DesignPanelFiluna.cpp.
    if (auto cad = filuna_cad_acao(action, d))
        return *cad;
#endif
    AppConfig* cfg = wxGetApp().app_config;
    if (action == "site.base")   // where Filuna.api goes (FILUNA_SITE_TESTE for tests)
        return json{{"base", filuna_site_base()}};
    if (action == "config.ler") {
        const std::string key = d.value("chave", std::string());
        if (!allowed_config_key(key))
            throw std::runtime_error("Chave não permitida.");
        return {{"valor", cfg->get(key)}};
    }
    if (action == "config.gravar") {
        const std::string key = d.value("chave", std::string());
        if (!allowed_config_key(key))
            throw std::runtime_error("Chave não permitida.");
        const std::string value = d.value("valor", std::string());
        const bool account = key == "filuna_token" && cfg->get(key) != value;
        cfg->set(key, value);
        cfg->save();
        if (account)
            account_changed(value, this);
        return json::object();
    }
    if (action == "aba.abrir") {
        const std::string tab = d.value("aba", std::string()), section = d.value("secao", std::string());
        CallAfter([tab, section] { open_tab(tab, section); });
        return json::object();
    }
    if (action == "farm.destravar") { // reparo pelo suporte remoto
        FilunaImpressao::farm_destravar();
        return json{{"ok", true}};
    }
    if (action.rfind("farm.", 0) == 0 || action.rfind("modelo3d.", 0) == 0) {   // Farm local: abrir, analisar, medir e salvar o projeto (respostas longas por evento)
        FilunaPanel* eu = this;
        return FilunaImpressao::farm_acao(action, d, [eu](const std::string& nome, const json& dados) {
            wxGetApp().CallAfter([eu, nome, dados] {
                if (panels().count(eu))
                    eu->send_event(nome, dados);
            });
        });
    }
    if (action == "parametrico.abrir") {
        const std::string pid = d.value("id", std::string()), ver = d.value("versao", std::string()), sha = d.value("sha256", std::string()),
                          url = d.value("url", std::string()), entrada = d.value("entrada", std::string("index.html"));
        if (!std::regex_match(pid, std::regex("^[a-z0-9][a-z0-9-]{1,59}$")) || !std::regex_match(ver, std::regex("^\\d+\\.\\d+\\.\\d+$")) ||
            !std::regex_match(sha, std::regex("^[0-9a-f]{64}$")) || url.rfind("/api/slicer/v1/recursos/", 0) != 0 ||
            !std::regex_match(entrada, std::regex("^[A-Za-z0-9_./-]{1,80}$")) || entrada.find("..") != std::string::npos)
            throw std::runtime_error("Modelo paramétrico inválido.");
        const boost::filesystem::path pasta = pasta_parametricos() / pid / ver, pagina = pasta / entrada;
        const std::string token = wxGetApp().app_config->get("filuna_token");
        FilunaPanel* eu = this;
        const std::string rel = pid + "/" + ver + "/" + entrada;
        std::thread([eu, pasta, pagina, url, sha, token, rel] {
            std::string erro;
            boost::system::error_code ec;
            if (!boost::filesystem::exists(pasta / ".pronto", ec)) {
                boost::filesystem::remove_all(pasta, ec);
                boost::filesystem::create_directories(pasta, ec);
                std::string corpo;
                unsigned    status = 0;
                Http        http   = Http::get(filuna_site_base() + url);
                http.tls_verify(true);
                http.timeout_connect(15);
                http.timeout_max(300);
                http.header("Authorization", "Bearer " + token)
                    .on_complete([&](std::string b, unsigned st) { corpo = std::move(b), status = st; })
                    .on_error([&](std::string, std::string e, unsigned st) { status = st, erro = e; })
                    .perform_sync();
                const boost::filesystem::path zip = pasta / "pacote.zip";
                if (status == 200) {
                    boost::nowide::ofstream o(zip.string(), std::ios::binary | std::ios::trunc);
                    o.write(corpo.data(), std::streamsize(corpo.size()));
                }
                if (status != 200)
                    erro = "o servidor não entregou o modelo (" + (erro.empty() ? std::to_string(status) : erro) + ")";
                else if (Slic3r::Filuna::sha256_de_arquivo(zip.string()) != sha)
                    erro = "o pacote do modelo chegou diferente do esperado";
                else if (!extract_archive_confined(zip.string(), pasta.string()))
                    erro = "não abriu o pacote do modelo";
                else {
                    boost::filesystem::remove(zip, ec);
                    boost::nowide::ofstream(( pasta / ".pronto").string()) << "1";
                }
            }
            if (erro.empty() && !boost::filesystem::exists(pagina, ec))
                erro = "o pacote não tem a página do modelo";
            wxGetApp().CallAfter([eu, pagina, erro, rel] {
                if (panels().count(eu) == 0 || eu->m_browser == nullptr)
                    return;
                if (!erro.empty()) {
                    eu->send_event("parametrico.erro", {{"erro", erro}});
                    return;
                }
                if (mapear_parametricos(eu->m_browser))
                    eu->m_browser->LoadURL(wxString("https://") + HOST_PARAMETRICOS + "/" + wxString::FromUTF8(rel));
                else
                    WebView::LoadUrl(eu->m_browser, file_url_from_path(pagina));
            });
        }).detach();
        return json::object();
    }
    // Chat flutuante da Filuna (pedido do dono, 09/12/2026): fechar esconde a janela; a conversa continua guardada.
    if (action == "chat.fechar") {
        CallAfter([this] {
            if (wxWindow* top = wxGetTopLevelParent(this); top != nullptr && top != wxGetApp().mainframe)
                top->Hide();
        });
        return json::object();
    }
    // Arrastar o chat pelo cabeçalho (a janela não tem barra de título do Windows).
    if (action == "chat.arrastar") {
#ifdef __WXMSW__
        if (wxWindow* top = wxGetTopLevelParent(this); top != nullptr && top != wxGetApp().mainframe) {
            ::ReleaseCapture();
            ::PostMessage((HWND) top->GetHWND(), WM_NCLBUTTONDOWN, HTCAPTION, 0);
        }
#endif
        return json::object();
    }
    // O chat (e a busca da barra) abre um paramétrico, uma ferramenta ou um modelo 3D direto na tela certa.
    if (action == "catalogo.abrir") {
        const std::string tipo = d.value("tipo", std::string()), id = d.value("id", std::string());
        if (!std::regex_match(id, std::regex("^[a-z0-9][a-z0-9-]{1,79}$")))
            throw std::runtime_error("Item inválido.");
        if (tipo == "modelo")
            CallAfter([id] { open_tab(TAB_ID_FILUNA_MODELOS, "modelo:" + id); });
        else if (tipo == "parametrico" || tipo == "ferramenta")
            CallAfter([id] {
                // a tela pode estar com outro paramétrico aberto: volta à lista, que lê o pedido ao carregar
                for (FilunaPanel* p : panels())
                    if (p->m_browser != nullptr && p->m_url.EndsWith("parametricos.html") && url_de_parametrico(p->m_browser->GetCurrentURL()))
                        WebView::LoadUrl(p->m_browser, p->m_url);
                open_tab(TAB_ID_FILUNA_PARAM, "abrir:" + id);
            });
        else
            throw std::runtime_error("Item inválido.");
        if (MainFrame* f = wxGetApp().mainframe) {
            f->Raise();
            f->SetFocus();
        }
        return json::object();
    }
    if (action == "parametrico.impressora") {
        // Só o que a peça precisa: impressora, bico e as camadas do processo escolhido (nada da conta).
        json r = printer_info();
        if (PresetBundle* bundle = wxGetApp().preset_bundle) {
            const DynamicPrintConfig& proc = bundle->prints.get_edited_preset().config;
            if (const auto* o = proc.option<ConfigOptionFloat>("layer_height"))
                r["camada"] = o->value;
            if (const auto* o = proc.option<ConfigOptionFloat>("initial_layer_print_height"))
                r["camada_inicial"] = o->value;
        }
        return r;
    }
    if (action == "parametrico.voltar") {
        CallAfter([this] { WebView::LoadUrl(m_browser, m_url); });
        return json::object();
    }
    if (action == "parametrico.mesa") {
        std::string nome = d.value("nome", std::string("parametrico.stl"));
        for (char& c : nome)
            if (!(std::isalnum((unsigned char) c) || c == '-' || c == '_' || c == '.'))
                c = '_';
        if (nome.size() > 80 || !std::regex_match(nome, std::regex("^[A-Za-z0-9_.-]+\\.(stl|STL|3mf|3MF|obj|OBJ)$")))
            nome = "parametrico.stl";
        const std::string b64 = d.value("dados", std::string());
        if (b64.empty() || b64.size() > 200u * 1024u * 1024u)
            throw std::runtime_error("Peça gerada vazia ou grande demais.");
        const wxMemoryBuffer bin = wxBase64Decode(b64.data(), b64.size());
        if (bin.GetDataLen() < 84)
            throw std::runtime_error("Peça gerada inválida.");
        const boost::filesystem::path gerados = pasta_parametricos() / "gerados";
        boost::system::error_code ec;
        boost::filesystem::create_directories(gerados, ec);
        // O nome do arquivo já leva a marca de modelo da Filuna ("filuna-protegido--", FilunaImpressao.cpp): com um
        // projeto aberto, o programa põe a peça numa aba nova da coluna de arquivos, depois desta função, e a marca
        // aplicada só na mesa atual se perdia. Pelo nome ela vale em qualquer aba e vai para o 3MF salvo.
        const boost::filesystem::path arq = gerados / ("filuna-protegido--" + nome);
        {
            boost::nowide::ofstream o(arq.string(), std::ios::binary | std::ios::trunc);
            o.write(static_cast<const char*>(bin.GetData()), std::streamsize(bin.GetDataLen()));
            if (!o.good())
                throw std::runtime_error("Não gravou a peça gerada.");
        }
        std::map<int, std::string> cores = cores_do_parametrico(bin);
        CallAfter([arq, cores] {
            Plater* plater = wxGetApp().plater();
            if (plater == nullptr)
                return;
            if (MainFrame* frame = wxGetApp().mainframe)
                frame->select_filuna_tab(TAB_ID_PREPARE);
            aplicar_cores_parametrico(cores);
            // peça gerada pela Filuna (paramétrico ou ferramenta): só imprimir
            const size_t antes = plater->model().objects.size();
            plater->load_files(std::vector<boost::filesystem::path>{arq}, LoadStrategy::LoadModel);
            FilunaImpressao::proteger_desde(antes);
        });
        return json::object();
    }
    if (action == "secao.pendente") {
        const std::string section = pending_section();
        pending_section().clear();
        return {{"secao", section}};
    }
    if (action == "perfis.salvos") {
        // The user's own process presets (the ones made with "Salvar" in Preparação), for Meu espaço.
        // "em_uso" is the process preset selected in Preparação, even when it is a system preset.
        json        list = json::array();
        std::string current;
        if (PresetBundle* bundle = wxGetApp().preset_bundle) {
            current = bundle->prints.get_selected_preset_name();
            for (const Preset& preset : bundle->prints)
                if (preset.is_user() && preset.is_visible)
                    list.push_back({{"nome", preset.name}, {"base", preset.inherits()}, {"atual", preset.name == current}});
        }
        return {{"perfis", list}, {"em_uso", current}};
    }
    if (action == "perfil.usar") {
        const std::string name = d.value("nome", std::string());
        CallAfter([name] {
            if (MainFrame* frame = wxGetApp().mainframe)
                frame->select_filuna_tab(TAB_ID_PREPARE);
            if (Tab* tab = wxGetApp().get_tab(Preset::TYPE_PRINT))
                tab->select_preset(name);
        });
        return json::object();
    }
    if (action == "armazem.ler") {
        const boost::filesystem::path file = local_store_path(d.value("chave", std::string()));
        if (!boost::filesystem::exists(file))
            return {{"valor", nullptr}};
        boost::nowide::ifstream in(file.string());
        json value = json::parse(in, nullptr, false);
        return {{"valor", value.is_discarded() ? json() : value}};
    }
    if (action == "armazem.gravar") {
        const boost::filesystem::path file = local_store_path(d.value("chave", std::string()));
        const std::string text = d.contains("valor") ? d["valor"].dump() : std::string("null");
        if (text.size() > 8u * 1024u * 1024u)
            throw std::runtime_error("Dados grandes demais para guardar no computador.");
        const boost::filesystem::path tmp = file.string() + ".tmp";
        {
            boost::nowide::ofstream out(tmp.string(), std::ios::binary | std::ios::trunc);
            out << text;
            if (!out)
                throw std::runtime_error("Não foi possível gravar no computador.");
        }
        boost::filesystem::rename(tmp, file); // atomic replace: a crash never leaves half a file
        return json::object();
    }
    if (action == "impressoras.registradas") {
        // Printers registered in this Filuna Slicer (Preparação › Impressora › conexão); available without internet.
        json list = json::array();
        if (PresetBundle* bundle = wxGetApp().preset_bundle)
            for (const PhysicalPrinter& printer : bundle->physical_printers) {
                json presets = json::array();
                for (const std::string& name : printer.preset_names)
                    presets.push_back(name);
                const std::string host = printer.config.has("print_host") ? printer.config.opt_string("print_host") : std::string();
                // filamento ou resina, pela tecnologia do primeiro perfil (a tela Dispositivo separa as duas)
                std::string tecnologia = "filamento";
                for (const std::string& name : printer.preset_names)
                    if (const Preset* p = bundle->printers.find_preset(name)) {
                        tecnologia = p->printer_technology() == ptSLA ? "resina" : "filamento";
                        break;
                    }
                list.push_back({{"nome", printer.name}, {"perfis", presets}, {"endereco", host}, {"tecnologia", tecnologia}});
            }
        return {{"impressoras", list}};
    }
    if (action == "impressora.adicionar_ip") {
        // 2.5.107, item 3 (chave rede_modulo_marca): marca sem módulo Filuna. Abre a mesma janela de conexão de
        // "impressora.adicionar" com o IP já copiado, para o cliente colar no campo do endereço.
        if (!FilunaChaves::ligada("rede_modulo_marca"))
            throw std::runtime_error("Função ainda não liberada.");
        const std::string ip = d.value("ip", std::string());
        if (!std::regex_match(ip, std::regex("^[0-9]{1,3}(\\.[0-9]{1,3}){3}$")))
            throw std::runtime_error("Endereço inválido.");
        CallAfter([ip] {
            if (wxTheClipboard->Open()) {
                wxTheClipboard->SetData(new wxTextDataObject(wxString::FromUTF8(ip)));
                wxTheClipboard->Close();
            }
            MainFrame* frame = wxGetApp().mainframe;
            if (frame == nullptr)
                return;
            PhysicalPrinterDialog dlg(wxGetApp().plater());
            dlg.ShowModal();
            for (FilunaPanel* p : panels())
                p->send_event("impressoras");
        });
        return json::object();
    }
    if (action == "impressora.adicionar") {
        CallAfter([] {
            MainFrame* frame = wxGetApp().mainframe;
            if (frame == nullptr)
                return;
            PresetBundle* bundle = wxGetApp().preset_bundle;
            if (bundle != nullptr && bundle->is_bbl_vendor()) {
                // Bambu printers are found and bound in Orca's own device page.
                frame->select_filuna_tab(TAB_ID_MONITOR);
                return;
            }
            PhysicalPrinterDialog dlg(wxGetApp().plater()); // same parent as the Preparação connection button
            dlg.ShowModal();
            for (FilunaPanel* p : panels())
                p->send_event("impressoras");
        });
        return json::object();
    }
    if (action == "preferencias.abrir") {
        // Filuna options are part of the program settings (gear of the navigation bar).
        CallAfter([] { wxGetApp().open_preferences(); });
        return json::object();
    }
    if (action == "app.idioma") {
        // Idioma das telas: "en" em inglês, "es" em espanhol, senão "pt"; "auto" = escolhido sozinho, a conta ainda pode decidir.
        return {{"idioma", Filuna::idioma()}, {"programa", wxGetApp().app_config->get("language")},
                {"auto", Filuna::idioma_automatico()}};
    }
    if (action == "app.dicionario") {
        json dic = json::parse(Filuna::dicionario_json(), nullptr, false);
        return dic.is_discarded() ? json::object() : dic;
    }
    if (action == "app.regiao") {
        Filuna::regiao_da_conta(d.value("regiao", std::string()), d.value("moeda", std::string()));
        return json::object();
    }
    if (action == "app.metricas") {
        // The Filuna pages use the width of the Preparação side panel, so every screen has the same left column.
        int side = 0;
        if (wxGetApp().plater() != nullptr)
            side = wxGetApp().sidebar().ToDIP(wxGetApp().sidebar().GetSize()).GetWidth();
        return {{"lateral", side >= 280 && side <= 560 ? side : 390}};
    }
    if (action == "impressora.atual")
        return printer_info();
    if (action == "filamento.atual")
        return filament_info();
    if (action == "fatiamento.resumo")
        return slice_summary();
    if (action == "contexto.ia")
        return {{"texto", ai_context()}};
    if (action == "calibracao.gerar") {
        const std::string type = d.value("tipo", std::string());
        const json params      = d.contains("parametros") ? d["parametros"] : json::object();
        // Validate now so the page can show the error; the test itself is built after this reply.
        if (type != "fluxo" && num(params, "passo", 0.) <= 0.)
            throw std::runtime_error("O passo precisa ser maior que zero.");
        CallAfter([type, params] {
            try {
                if (MainFrame* frame = wxGetApp().mainframe)
                    frame->select_filuna_tab(TAB_ID_PREPARE);
                start_calibration(type, params);
            } catch (const std::exception& e) {
                BOOST_LOG_TRIVIAL(error) << "Filuna calibration: " << e.what();
            }
        });
        return json::object();
    }
    if (action == "calibracao.filamentos") // seletor do quadro "Agora na Preparação"
        return FilunaPerfilBobina::opcoes(d.value("indice", filuna_indice_da_peca()));
    if (action == "calibracao.aplicar")
        return apply_calibration(d.value("opcao", std::string()), num(d, "valor", 0.));
    // ---- Dispositivos (fluxo V2 §6): fabricante → modelos homologados → complemento → LAN → card ----
    namespace FD = FilunaDispositivos;
    if (action == "dispositivos.fabricantes")
        return FD::fabricantes();
    if (action == "dispositivos.modelos")
        return FD::modelos(d.value("fabricante", std::string()));
    if (action == "dispositivos.complemento")
        return FD::complemento(d.value("fabricante", std::string()));
    if (action == "dispositivos.complemento.baixar") {
        // "Baixar complemento": update interno do módulo da marca, com progresso para a tela de carregamento
        const std::string id = d.value("fabricante", std::string());
        FilunaAtualizacao::instancia().instalar_modulo(id, [id](const json& p) {
            json ev = p;
            ev["fabricante"] = id;
            if (!p.value("ok", true) && p.contains("erro"))
                FilunaManutencao::diagnostico("dispositivos.complemento.baixar", p.value("erro", std::string()), {{"fabricante", id}});
            wxGetApp().CallAfter([ev] { FilunaPanel::broadcast("complemento.progresso", ev); });
        });
        return json::object();
    }
    if (action == "dispositivos.preparar")
        return FD::preparar(d.value("fabricante", std::string()), d.value("modelo", std::string()));
    if (action == "dispositivos.descobertas")
        return FD::descobertas();
    // ---- Filuna Home (Dispositivo › Casa): aparelhos da rede da casa ----
    if (action == "casa.procurar")
        return FilunaCasa::procurar();
    if (action == "casa.resultado")
        return FilunaCasa::resultado();
    if (action == "casa.acao")
        return FilunaCasa::acao(d);
    // motor de avisos: regras de cada aparelho, teste de conexão e histórico
    // Raio X do equipamento: andamento do teste, interromper e a confirmação de presença (só a tela do programa pede)
    if (action == "diagnostico.teste.estado")
        return FilunaDiagnostico::teste_estado();
    if (action == "diagnostico.parar")
        return FilunaDiagnostico::parar();
    if (action == "diagnostico.presenca")
        return FilunaDiagnostico::presenca(d.value("dev_id", std::string()));
    if (action == "casa.regras")
        return FilunaCasaAvisos::regras();
    if (action == "casa.regra.salvar")
        return FilunaCasaAvisos::salvar_regra(d);
    if (action == "casa.testar")
        return FilunaCasaAvisos::testar(d);
    if (action == "casa.historico")
        return FilunaCasaAvisos::historico();
    if (action == "casa.evento") { // aviso montado na tela (prévia de um evento real, sem esperar a impressora)
        FilunaCasaAvisos::evento(d.value("evento", std::string("mensagem")), d.value("dados", json::object()));
        return {{"ok", true}};
    }
    if (action == "dispositivos.conectar")
        return FD::conectar(d.value("dev_id", std::string()), d.value("codigo", std::string()));
    if (action == "dispositivos.endereco") // "Trocar endereço" do cartão (17/12/2026)
        return FilunaDispositivos::atualizar_endereco(d.value("dev_id", std::string()), d.value("ip", std::string()));
    if (action == "dispositivos.conectar_ip")
        return FD::conectar_ip(d.value("fabricante", std::string()), d.value("modelo", std::string()), d.value("ip", std::string()),
                               d.value("codigo", std::string()), d.value("nome", std::string()), d.value("serie", std::string()));
    // ---- Assistência remota (suporte, lista fechada): fatiador e impressão de teste ----
    if (action == "fatiador.estado")
        return FD::fatiador_estado();
    if (action == "fatiador.ajustar_impressora")
        return FD::fatiador_ajustar(d.value("dev_id", std::string()));
    if (action == "impressao.teste")
        return FilunaImpressao::impressao_teste(d.value("dev_id", std::string()), d.value("material", std::string("PLA")),
                                                d.contains("posicao") && d["posicao"].is_number_integer() ? d["posicao"].get<int>() : 1);
    if (action == "impressao.teste.estado")
        return FilunaImpressao::impressao_teste_estado();
    if (action == "dispositivos.ponte")
        return FD::ponte_instrucoes(d.value("fabricante", std::string()));
    if (action == "dispositivos.registrar")
        return FD::registrar(d.value("nome", std::string()), d.value("fabricante", std::string()), d.value("modelo", std::string()),
                             d.value("dev_id", std::string()));
    if (action == "dispositivos.estado") {
        json e = FD::estado();
        FD::sincronizar_estado(e, cfg->get("filuna_token")); // conta → servidor → app Android (no máximo a cada 25 s)
        return e;
    }
    if (action == "dispositivos.controle")
        return FD::controle(d.value("dev_id", std::string()), d);
    // 2.5.120 (plano seção 13.3): a tela pergunta o resultado de um controle (só leitura, nada vai à impressora)
    if (action == "dispositivos.resultado")
        return FD::resultado(d.value("dev_id", std::string()), d.value("pedido", std::string()), d.value("tipo", std::string()));
    if (action == "dispositivos.comando")
        return FD::comando(d.value("dev_id", std::string()), d.value("cmd", std::string()));
    if (action == "dispositivos.selecionar")
        return FD::selecionar(d.value("dev_id", std::string()));
    if (action == "dispositivos.excluir")
        return FD::excluir(d.value("dev_id", std::string()), d.value("cadastro_id", std::string()));
    if (action == "dispositivos.esquecer") // reparo pelo suporte remoto
        return FD::esquecer(d.value("dev_id", std::string()));
    if (action == "diagnosticar.corrigir") {
        // 2.5.107, item 4a: só a lista fechada e só por clique do cliente (ou proposta da equipe que ele aceitou)
        if (!FilunaChaves::ligada("diagnosticar"))
            throw std::runtime_error("Função ainda não liberada.");
        const std::string dev_id = d.value("dev_id", std::string()), corr = d.value("correcao", std::string());
        if (!FD::correcao_valida(corr))
            throw std::runtime_error("Correção fora da lista.");
        BOOST_LOG_TRIVIAL(info) << "Filuna Diagnosticar: correção " << corr << " pedida pelo cliente em " << dev_id;
        return FD::corrigir(dev_id, corr, [dev_id](const json& p) {
            json ev = p;
            ev["dev_id"] = dev_id;
            wxGetApp().CallAfter([ev] { FilunaPanel::broadcast("diagnosticar.progresso", ev); });
        });
    }
    if (action == "dispositivos.reconectar") // reparo pelo suporte remoto: refaz a conexão com o código guardado
        return FD::conectar(d.value("dev_id", std::string()), std::string());
    if (action == "dispositivos.troca_vista")
        return FD::troca_vista(d.value("dev_id", std::string()));
    if (action == "dispositivos.mesa_veredito") {
        // resultado da conferência da mesa pela câmera; a janela de impressão consulta antes de enviar
        Filuna::set_mesa(d.value("dev_id", std::string()),
                         json{{"livre", d.value("livre", true)}, {"motivo", d.value("motivo", std::string())}, {"em", (long long) std::time(nullptr)}}.dump());
        return json{{"ok", true}};
    }
    if (action == "dispositivos.filamentos_projeto") {
        // mesma sincronização do botão da Preparação, pedida do cartão da impressora
        wxGetApp().CallAfter([] {
            if (wxGetApp().plater() != nullptr)
                wxGetApp().sidebar().sync_ams_list();
        });
        return json{{"ok", true}};
    }
    if (action == "dispositivos.observar") {
        // a tela pede estado ao vivo enquanto está aberta; para quando sai
        const bool ligar = d.value("ligado", false);
        if (ligar) {
            if (!m_estado_timer) {
                m_estado_timer = std::make_unique<wxTimer>();
                m_estado_timer->Bind(wxEVT_TIMER, [this](wxTimerEvent&) {
                    json e = FD::estado();
                    FD::sincronizar_estado(e, wxGetApp().app_config->get("filuna_token"));
                    send_event("dispositivos.estado", e);
                });
            }
            m_estado_timer->Start(3000);
        } else if (m_estado_timer) {
            m_estado_timer->Stop();
        }
        return json::object();
    }
    if (action == "camera.abrir") {
        // câmera da impressora selecionada: a janela do Orca (Dispositivo/monitor) já faz o vídeo
        CallAfter([] {
            if (MainFrame* frame = wxGetApp().mainframe)
                frame->select_filuna_tab(TAB_ID_MONITOR);
        });
        return json::object();
    }
    // Terminal do servidor (servidor.html; só o dono: o site responde 404 para as outras contas). O ssh do Windows roda
    // num console invisível; a saída chega à tela pelo evento "terminal.saida" (base64) e o fim por "terminal.fim".
    if (action == "terminal.preparar") {
        const FilunaTerminal::Info i = FilunaTerminal::preparar();
        return json{{"pronto", i.pronto}, {"tem_chave", i.tem_chave}, {"chave_publica", i.chave_publica}, {"erro", i.erro},
                    {"aparelho", wxGetHostName().ToUTF8().data()}};
    }
    if (action == "terminal.abrir") {
        wxWeakRef<FilunaPanel> self(this);
        auto saida = [self](int id, const std::string& bytes) {
            std::string b64(boost::beast::detail::base64::encoded_size(bytes.size()), '\0');
            b64.resize(boost::beast::detail::base64::encode(b64.data(), bytes.data(), bytes.size()));
            wxGetApp().CallAfter([self, id, b64] {
                if (self)
                    self->send_event("terminal.saida", json{{"id", id}, {"b64", b64}});
            });
        };
        auto fim = [self](int id, int codigo) {
            wxGetApp().CallAfter([self, id, codigo] {
                if (self)
                    self->send_event("terminal.fim", json{{"id", id}, {"codigo", codigo}});
            });
        };
        std::string erro;
        const int id = FilunaTerminal::abrir(d.value("modo", std::string("ssh")), d.value("colunas", 100), d.value("linhas", 30), saida, fim, erro);
        if (id == 0)
            throw std::runtime_error(erro);
        return json{{"id", id}};
    }
    if (action == "terminal.escrever") {
        FilunaTerminal::escrever(d.value("id", 0), d.value("texto", std::string()));
        return json::object();
    }
    if (action == "terminal.tamanho") {
        FilunaTerminal::tamanho(d.value("id", 0), d.value("colunas", 100), d.value("linhas", 30));
        return json::object();
    }
    if (action == "terminal.fechar") {
        FilunaTerminal::fechar(d.value("id", 0));
        return json::object();
    }
    if (action == "url.abrir") {
        const std::string url = d.value("url", std::string());
        if (url.rfind("https://", 0) != 0)
            throw std::runtime_error("Endereço inválido.");
        wxLaunchDefaultBrowser(wxString::FromUTF8(url));
        return json::object();
    }
    if (action == "projetos.recentes")
        return recent_projects();
    if (action == "projeto.abrir") {
        const std::string path = d.value("caminho", std::string());
        CallAfter([path] {
            Plater* plater = wxGetApp().plater();
            if (plater == nullptr)
                return;
            if (MainFrame* frame = wxGetApp().mainframe)
                frame->select_filuna_tab(TAB_ID_PREPARE);
            const wxString file = wxString::FromUTF8(path);
            if (file.Lower().EndsWith(".3mf"))
                plater->load_project(file);
            else
                plater->load_files(wxArrayString(1, &file));
        });
        return json::object();
    }
    if (action == "projeto.importar") {
        CallAfter([] {
            if (MainFrame* frame = wxGetApp().mainframe)
                frame->select_filuna_tab(TAB_ID_PREPARE);
            if (Plater* plater = wxGetApp().plater())
                plater->add_file();
        });
        return json::object();
    }
    if (action == "mesa.imagem")
        return plate_image();
    if (action == "imagens.escolher")
        return pick_images(this);
    if (action == "modelo.objetos")
        return model_objects();
    if (action == "modelo.reparar") {
        if (ObjectList* list = wxGetApp().obj_list())
            list->fix_all_through_cgal(false);
        return model_objects();
    }
    if (action == "preferencias.mudou") {
        const json values = d.contains("valores") ? d["valores"] : json::object();
        for (FilunaPanel* p : panels())
            if (p != this)
                p->send_event("preferencias", {{"valores", values}});
        return json::object();
    }
    throw std::runtime_error("Ação desconhecida: " + action);
}

}} // namespace Slic3r::GUI
