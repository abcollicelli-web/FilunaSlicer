#include "FilunaEstudio.hpp"

#include "FilunaIdioma.hpp"
#include "FilunaPanel.hpp"
#include "GUI.hpp"
#include "I18N.hpp"
#include "GUI_App.hpp"
#include "MainFrame.hpp"
#include "PartPlate.hpp"
#include "Plater.hpp"
#include "libslic3r/Model.hpp"
#include "libslic3r/Preset.hpp"
#include "libslic3r/PresetBundle.hpp"
#include "libslic3r/TriangleMesh.hpp"

#include <boost/filesystem.hpp>
#include <boost/log/trivial.hpp>
#include <boost/nowide/fstream.hpp>

#include <wx/base64.h>
#include <wx/clipbrd.h>
#include <wx/dataobj.h>
#include <wx/dialog.h>
#include <wx/dirdlg.h>
#include <wx/display.h>
#include <wx/sizer.h>

#include <algorithm>
#include <iterator>
#include <stdexcept>
#include <string>

namespace Slic3r { namespace GUI { namespace FilunaEstudio {

using nlohmann::json;
namespace fs = boost::filesystem;

namespace {

wxDialog* g_janela = nullptr;
constexpr std::size_t MAX_STL = 35u * 1024u * 1024u; // o servidor aceita até 40 MB (base64 cresce 1/3)

std::string primeiro_texto(const DynamicPrintConfig& c, const char* chave)
{
    if (const auto* s = c.option<ConfigOptionStrings>(chave))
        return s->values.empty() ? std::string() : s->values.front();
    return {};
}

// Peças da mesa atual (com as cópias, na posição da mesa) numa malha só, em STL binário.
std::string stl_da_mesa(std::string& nome)
{
    Plater* plater = wxGetApp().plater();
    if (plater == nullptr)
        throw std::runtime_error(Filuna::tr("Abra a Preparação com a peça na mesa."));
    Model&     model = plater->model();
    PartPlate* mesa  = plater->get_partplate_list().get_curr_plate();
    TriangleMesh tudo;
    if (mesa != nullptr)
        for (int o = 0; o < int(model.objects.size()); ++o) {
            ModelObject* obj = model.objects[o];
            for (int i = 0; i < int(obj->instances.size()); ++i) {
                if (!mesa->contain_instance(o, i))
                    continue;
                TriangleMesh m = obj->raw_mesh();
                m.transform(obj->instances[i]->get_matrix());
                tudo.merge(m);
                if (nome.empty())
                    nome = obj->name;
            }
        }
    if (tudo.empty())
        throw std::runtime_error(Filuna::tr("A mesa está vazia. Coloque a peça na mesa e fatie."));
    const fs::path tmp = fs::temp_directory_path() / fs::unique_path("filuna-estudio-%%%%%%%%.stl");
    if (!its_write_stl_binary(tmp.string().c_str(), "Filuna", tudo.its))
        throw std::runtime_error(Filuna::tr("Não consegui preparar a peça para o estúdio."));
    std::string bytes;
    {
        boost::nowide::ifstream f(tmp.string(), std::ios::binary);
        bytes.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
    }
    boost::system::error_code ec;
    fs::remove(tmp, ec);
    if (bytes.size() > MAX_STL)
        throw std::runtime_error(Filuna::tr("A peça é detalhada demais para o estúdio. Tente com uma peça só na mesa."));
    return bytes;
}

json dados_da_peca()
{
    std::string nome;
    const std::string stl = stl_da_mesa(nome);
    PresetBundle&     pb  = *wxGetApp().preset_bundle;
    const std::string projeto = into_u8(wxGetApp().plater()->get_project_name());
    if (!projeto.empty() && projeto != "Untitled" && projeto != into_u8(_L("Untitled")))
        nome = projeto;
    // o nome do arquivo vira nome de peça: sem extensão e sem sublinhados
    for (const char* ext : {".stl", ".3mf", ".obj", ".step", ".STL", ".3MF"})
        if (nome.size() > 4 && nome.compare(nome.size() - std::string(ext).size(), std::string::npos, ext) == 0)
            nome.resize(nome.size() - std::string(ext).size());
    for (char& c : nome)
        if (c == '_')
            c = ' ';
    std::string cor = "#E8E2D8";
    const int   k   = filuna_indice_da_peca();
    if (const auto* cores = pb.project_config.option<ConfigOptionStrings>("filament_colour"); cores != nullptr && k >= 0 &&
        k < int(cores->values.size()) && !cores->values[k].empty())
        cor = cores->values[k];
    const Preset& fil     = filuna_filamento_da_peca();
    double        camada  = 0.2;
    if (const auto* lh = pb.prints.get_edited_preset().config.option<ConfigOptionFloat>("layer_height"))
        camada = lh->value;
    const wxString b64 = wxBase64Encode(stl.data(), stl.size());
    return {{"stl", b64.ToStdString()}, {"nome", nome}, {"cor", cor}, {"material", primeiro_texto(fil.config, "filament_type")},
            {"camada", camada}, {"fatiada", true}};
}

// "data:image/jpeg;base64,...." -> bytes
std::string bytes_de(const std::string& data_url)
{
    const auto v = data_url.find(',');
    if (v == std::string::npos)
        return {};
    wxMemoryBuffer b = wxBase64Decode(wxString::FromUTF8(data_url.substr(v + 1)));
    return std::string(static_cast<const char*>(b.GetData()), b.GetDataLen());
}

std::string nome_de_arquivo(std::string n)
{
    std::string r;
    for (char c : n)
        r += (std::isalnum(static_cast<unsigned char>(c)) || c == ' ' || c == '-' || static_cast<unsigned char>(c) >= 0x80) ? c : ' ';
    while (!r.empty() && r.back() == ' ')
        r.pop_back();
    return r.empty() ? std::string("Peca Filuna") : r.substr(0, 60);
}

json salvar(const json& d)
{
    wxDirDialog dlg(g_janela != nullptr ? static_cast<wxWindow*>(g_janela) : wxGetApp().mainframe,
                    wxString::FromUTF8(Filuna::tr("Escolha a pasta para as fotos")), wxGetHomeDir(), wxDD_DEFAULT_STYLE | wxDD_DIR_MUST_EXIST);
    if (dlg.ShowModal() != wxID_OK)
        return {{"ok", false}};
    const fs::path    pasta = fs::path(into_u8(dlg.GetPath()));
    const std::string base  = nome_de_arquivo(d.value("nome", std::string()));
    int               n     = 0;
    const json fotos = d.value("fotos", json::object()); // guardado: items() de um temporário aponta para memória já solta
    for (const auto& [formato, url] : fotos.items()) {
        if (!url.is_string())
            continue;
        const std::string bytes = bytes_de(url.get<std::string>());
        if (bytes.size() < 4)
            continue;
        boost::nowide::ofstream f((pasta / (base + " - " + formato + ".jpg")).string(), std::ios::binary);
        f.write(bytes.data(), std::streamsize(bytes.size()));
        ++n;
    }
    const std::string texto = d.value("texto", std::string());
    if (!texto.empty()) {
        boost::nowide::ofstream f((pasta / (base + " - texto.txt")).string(), std::ios::binary);
        f << texto;
    }
    BOOST_LOG_TRIVIAL(info) << "Filuna estúdio: " << n << " foto(s) salvas em " << pasta.string();
    return {{"ok", true}, {"fotos", n}, {"pasta", pasta.string()}};
}

} // namespace

void abrir()
{
    if (g_janela != nullptr) {
        g_janela->Raise();
        return;
    }
    // 1240 x 800, sem passar de 92% da tela (notebook com tela pequena)
    wxSize tam = wxGetApp().mainframe->FromDIP(wxSize(1240, 800));
    const wxRect area = wxDisplay(wxDisplay::GetFromWindow(wxGetApp().mainframe) == wxNOT_FOUND ? 0u
                                                                                                  : unsigned(wxDisplay::GetFromWindow(wxGetApp().mainframe)))
                            .GetClientArea();
    tam.x = std::min(tam.x, int(area.width * 0.92));
    tam.y = std::min(tam.y, int(area.height * 0.92));
    wxDialog dlg(wxGetApp().mainframe, wxID_ANY, wxString::FromUTF8(Filuna::tr("Estúdio fotográfico da Filuna")), wxDefaultPosition, tam,
                 wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER);
    dlg.SetBackgroundColour(wxColour(0xF6, 0xF4, 0xF8));
    auto* sizer = new wxBoxSizer(wxVERTICAL);
    sizer->Add(new FilunaPanel(&dlg, "estudio.html"), 1, wxEXPAND);
    dlg.SetSizer(sizer);
    dlg.CentreOnParent();
    g_janela = &dlg;
    dlg.ShowModal();
    g_janela = nullptr;
}

std::optional<json> acao(const std::string& nome, const json& d)
{
    if (nome.rfind("estudio.", 0) != 0)
        return std::nullopt;
    if (nome == "estudio.abrir") {
        wxGetApp().CallAfter([] { abrir(); });
        return json{{"ok", true}};
    }
    if (nome == "estudio.peca")
        return dados_da_peca();
    if (nome == "estudio.salvar") {
        // A janela de escolher pasta não pode abrir dentro da resposta à página (o WebKit cai): abre logo depois e a
        // página recebe o resultado pelo aviso "estudio.salvo".
        wxGetApp().CallAfter([d] {
            json r;
            try {
                r = salvar(d);
            } catch (const std::exception& e) {
                r = {{"ok", false}, {"erro", e.what()}};
            }
            FilunaPanel::broadcast("estudio.salvo", r);
        });
        return json{{"pendente", true}};
    }
    if (nome == "estudio.copiar") {
        if (wxTheClipboard->Open()) {
            wxTheClipboard->SetData(new wxTextDataObject(wxString::FromUTF8(d.value("texto", std::string()))));
            wxTheClipboard->Close();
            return json{{"ok", true}};
        }
        throw std::runtime_error(Filuna::tr("Não consegui copiar o texto."));
    }
    if (nome == "estudio.fechar") {
        if (g_janela != nullptr) {
            wxDialog* j = g_janela;
            wxGetApp().CallAfter([j] {
                if (g_janela == j)
                    j->EndModal(wxID_CANCEL);
            });
        }
        return json{{"ok", true}};
    }
    throw std::runtime_error("Ação desconhecida: " + nome);
}

}}} // namespace Slic3r::GUI::FilunaEstudio
