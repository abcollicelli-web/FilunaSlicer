// Filuna CAD: the Design tab's mechanical tools — gear, honeycomb, DXF and cut list, strength test, joints moving
// with the exploded view, and comments left on the part for the customer's AI. The windows live here; the maths is
// in libslic3r (CadMecanica, CadForca), and gear and honeycomb run the same control method the AI uses.

#include "slic3r/GUI/CAD/DesignPanel.hpp"
#include "slic3r/GUI/CAD/DesignCanvas.hpp"
#include "slic3r/GUI/CAD/McpControl.hpp"
#include "slic3r/GUI/CAD/CadTestes.hpp"
#include "slic3r/GUI/CAD/FormFiluna.hpp"
#include "slic3r/GUI/FilunaIdioma.hpp"
#include "slic3r/GUI/GUI_App.hpp"
#include "slic3r/GUI/GUI_Utils.hpp"
#include "slic3r/GUI/Plater.hpp"
#include "slic3r/GUI/Widgets/Button.hpp"
#include "slic3r/GUI/Widgets/ComboBox.hpp"
#include "slic3r/GUI/Widgets/Label.hpp"
#include "slic3r/GUI/Widgets/TextInput.hpp"

#include "libslic3r/CAD/CadDocument.hpp"
#include "libslic3r/CAD/CadForca.hpp"
#include "libslic3r/CAD/CadMecanica.hpp"
#include "libslic3r/CAD/GeometryEngine.hpp"
#include "libslic3r/PrintConfig.hpp"

#include <Standard_Failure.hxx>

#include <boost/nowide/fstream.hpp>
#include <nlohmann/json.hpp>

#include <wx/bitmap.h>
#include <wx/choicdlg.h>
#include <wx/filedlg.h>
#include <wx/image.h>
#include <wx/sizer.h>
#include <wx/slider.h>
#include <wx/statbmp.h>
#include <wx/stattext.h>
#include <wx/textctrl.h>
#include <wx/timer.h>
#include <wx/utils.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace Slic3r { namespace GUI {

namespace {

using json = nlohmann::json;

wxString pt(const char* s) { return Filuna::trw(s); }
wxString u8(const std::string& s) { return wxString::FromUTF8(s.c_str(), s.size()); }

wxString nome_do_corpo(const CadDocument& doc, int i)
{
    const CadBody& b = doc.bodies[size_t(i)];
    const std::string& n = b.has_user_name ? b.user_name : b.name;
    return n.empty() ? wxString::Format(pt("Corpo %d"), i + 1) : u8(n);
}

// Runs one control method; the reason of a refusal comes back in `erro`.
bool rodar(const std::string& metodo, const json& params, wxString& erro)
{
    try {
        const json r = json::parse(filuna_cad_rpc(metodo, params.dump()));
        if (r.contains("error")) { erro = u8(r["error"].value("message", std::string("erro"))); return false; }
        const json res = r.value("result", json::object());
        if (!res.value("ok", true)) { erro = u8(res.value("error", std::string("erro"))); return false; }
        return true;
    } catch (const std::exception& ex) {
        erro = u8(ex.what());
        return false;
    }
}

// Joints moving and the exploded view. Modeless, so the customer can turn the part while it moves.
class MovimentoDialog : public DPIDialog
{
public:
    struct Item { int feature; int tipo; wxString nome; };   // tipo kMecanismo: feature = its place in the list of mechanisms
    static constexpr int kMecanismo = 100;
    std::function<void(const CadMecanica::Pose&, int mecanismo, double momento)> ao_mudar;
    std::function<bool()>                         ainda_vale;   // false = the part changed or a tool opened: close
    std::function<void()>                         ao_fechar;

    MovimentoDialog(wxWindow* parent, std::vector<Item> juntas)
        : DPIDialog(parent, wxID_ANY, pt("Movimento e vista explodida"), wxDefaultPosition, wxDefaultSize, wxCAPTION | wxCLOSE_BOX)
        , m_juntas(std::move(juntas)), m_timer(this)
    {
        SetFont(Label::Body_14);
        SetBackgroundColour(*wxWHITE);
        auto* top  = new wxBoxSizer(wxVERTICAL);
        auto* form = new wxFlexGridSizer(2, FromDIP(10), FromDIP(12));
        form->AddGrowableCol(1);
        auto linha = [&](const wxString& r, wxWindow* w) {
            form->Add(new wxStaticText(this, wxID_ANY, r), 0, wxALIGN_CENTER_VERTICAL);
            form->Add(w, 1, wxEXPAND);
        };
        const wxSize tam(FromDIP(260), -1);
        m_explodir = new wxSlider(this, wxID_ANY, 0, 0, 200, wxDefaultPosition, tam);
        linha(pt("Abrir a montagem"), m_explodir);
        if (!m_juntas.empty()) {
            m_junta = new ::ComboBox(this, wxID_ANY, wxEmptyString, wxDefaultPosition, tam, 0, nullptr, wxCB_READONLY);
            for (const Item& j : m_juntas) m_junta->Append(j.nome);
            m_junta->SetSelection(0);
            linha(pt("O que se mexe"), m_junta);
            m_giro = new wxSlider(this, wxID_ANY, 0, -180, 180, wxDefaultPosition, tam);
            linha(pt("Giro"), m_giro);
            m_curso = new wxSlider(this, wxID_ANY, 0, -100, 100, wxDefaultPosition, tam);
            linha(pt("Curso"), m_curso);
            m_momento = new wxSlider(this, wxID_ANY, 0, 0, 1000, wxDefaultPosition, tam);
            linha(pt("Movimento todo"), m_momento);
        }
        top->Add(form, 0, wxEXPAND | wxALL, FromDIP(16));
        m_texto = new wxStaticText(this, wxID_ANY, wxEmptyString);
        top->Add(m_texto, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, FromDIP(16));
        auto* bs = new wxBoxSizer(wxHORIZONTAL);
        bs->AddStretchSpacer();
        if (!m_juntas.empty()) {
            m_play = new Button(this, pt("Animar"));
            m_play->SetStyle(ButtonStyle::Confirm, ButtonType::Choice);
            m_play->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { m_animando = !m_animando; m_play->SetLabel(m_animando ? pt("Parar") : pt("Animar")); });
            bs->Add(m_play, 0, wxRIGHT, FromDIP(10));
        }
        auto* f = new Button(this, pt("Fechar"));
        f->SetStyle(ButtonStyle::Regular, ButtonType::Choice);
        f->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { fechar(); });
        bs->Add(f, 0);
        top->Add(bs, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, FromDIP(16));

        Bind(wxEVT_SLIDER, [this](wxCommandEvent&) { m_mudou = true; });
        if (m_junta != nullptr) m_junta->Bind(wxEVT_COMBOBOX, [this](wxCommandEvent& e) { trocar_junta(); e.Skip(); });
        Bind(wxEVT_CLOSE_WINDOW, [this](wxCloseEvent&) { fechar(); });
        Bind(wxEVT_CHAR_HOOK, [this](wxKeyEvent& e) { if (e.GetKeyCode() == WXK_ESCAPE) fechar(); else e.Skip(); });
        Bind(wxEVT_CHAR_HOOK, [this](wxKeyEvent& e) { if (e.GetKeyCode() == WXK_ESCAPE) fechar(); else e.Skip(); });
        Bind(wxEVT_TIMER, [this](wxTimerEvent&) { quadro(); });
        SetSizerAndFit(top);
        if (parent != nullptr) {   // out of the middle, where the part is
            const wxRect r = parent->GetScreenRect();
            SetPosition(wxPoint(std::max(r.GetLeft(), r.GetRight() - GetSize().x - FromDIP(90)), r.GetTop() + FromDIP(90)));
        }
        wxGetApp().UpdateDlgDarkUI(this);
        trocar_junta();
        m_timer.Start(66);
    }

    void fechar()
    {
        if (m_fechado) return;
        m_fechado = true;
        m_timer.Stop();
        if (ao_fechar) ao_fechar();
        Destroy();
    }

protected:
    void on_dpi_changed(const wxRect&) override { GetSizer()->SetSizeHints(this); Refresh(); }

private:
    const Item* junta() const
    {
        const int s = m_junta != nullptr ? m_junta->GetSelection() : -1;
        return s >= 0 && s < int(m_juntas.size()) ? &m_juntas[size_t(s)] : nullptr;
    }
    void trocar_junta()
    {
        if (m_giro != nullptr) {
            const Item* j = junta();
            m_giro->SetValue(0);
            m_curso->SetValue(0);
            m_giro->Enable(j != nullptr && (j->tipo == 2 || j->tipo == 4));
            m_curso->Enable(j != nullptr && (j->tipo == 3 || j->tipo == 4));
            m_momento->SetValue(0);
            m_momento->Enable(j != nullptr && j->tipo == kMecanismo);
        }
        m_fase  = 0;
        m_mudou = true;
    }
    void quadro()
    {
        if (DesignPanel::documento_em_uso()) return;   // a rebuild runs our timer from its own loop: wait for it
        if (ainda_vale && !ainda_vale()) { fechar(); return; }
        if (m_animando) {
            m_fase += 0.05;
            if (m_momento->IsEnabled()) m_momento->SetValue(int(std::lround(500 - 500 * std::cos(m_fase / 2))));   // there and back
            if (m_giro->IsEnabled()) m_giro->SetValue(int(std::lround(180 * std::sin(m_fase))));
            if (m_curso->IsEnabled()) m_curso->SetValue(int(std::lround(30 * std::sin(m_fase))));
            m_mudou = true;
        }
        if (!m_mudou) return;
        m_mudou = false;
        CadMecanica::Pose p;
        p.explodir = m_explodir->GetValue() / 100.0;
        int    mec     = -1;
        double momento = 0;
        const Item* j  = junta();
        if (j != nullptr && j->tipo == kMecanismo) {
            mec     = j->feature;
            momento = m_momento->GetValue() / 1000.0;
        } else if (j != nullptr) {
            p.junta = j->feature;
            if (m_giro->IsEnabled()) p.giro = m_giro->GetValue();
            if (m_curso->IsEnabled()) p.curso = m_curso->GetValue();
        }
        wxString t = m_juntas.empty() ? pt("Só para ver: a peça não muda. Para ver movimento, crie uma junta em Transformar > Encaixar.")
                     : mec >= 0      ? wxString::Format(pt("Movimento em %d%%. Só para ver: a peça não muda."), int(std::lround(momento * 100)))
                                      : wxString::Format(pt("Giro %d°, curso %d mm. Só para ver: a peça não muda."), int(p.giro), int(p.curso));
        if (t != m_texto->GetLabel()) m_texto->SetLabel(t);
        if (ao_mudar) ao_mudar(p, mec, momento);
    }

    std::vector<Item> m_juntas;
    wxTimer           m_timer;
    wxSlider*         m_explodir{nullptr};
    wxSlider*         m_giro{nullptr};
    wxSlider*         m_curso{nullptr};
    wxSlider*         m_momento{nullptr};
    ::ComboBox*       m_junta{nullptr};
    wxStaticText*     m_texto{nullptr};
    Button*           m_play{nullptr};
    double            m_fase{0};
    bool              m_animando{false}, m_mudou{true}, m_fechado{false};
};

} // namespace

// The picked flat face as parameters of a control method; false = no flat face is picked.
bool DesignPanel::filuna_face_escolhida(nlohmann::json& params) const
{
    SketchPlane pl;
    if (m_sel_solid_body < 0 || m_sel_solid_face < 0 || m_sel_solid_edge >= 0 || !m_doc.plane_of_face(m_sel_solid_body, m_sel_solid_face, pl))
        return false;
    params["body"]       = m_sel_solid_body;
    params["face"]       = m_sel_solid_face;
    params["generation"] = m_doc.topo_generation;
    return true;
}

void DesignPanel::filuna_engrenagem()
{
    json       params    = json::object();
    const bool na_face   = filuna_face_escolhida(params);
    FormFiluna dlg(this, pt("Engrenagem"));
    ::ComboBox*  tipo    = dlg.escolha(pt("Tipo"), {pt("Externa"), pt("Interna (coroa)"), pt("Cremalheira")}, 0);
    ::TextInput* modulo  = dlg.numero(pt("Módulo (tamanho do dente)"), 2);
    ::TextInput* dentes  = dlg.numero(pt("Dentes"), 20, "");
    ::TextInput* altura  = dlg.numero(pt("Espessura"), 8);
    ::TextInput* furo    = dlg.numero(pt("Furo do eixo"), 5);
    ::TextInput* folga   = dlg.numero(pt("Folga para girar solta"), 0.15);
    ::TextInput* par     = dlg.numero(pt("Dentes da segunda engrenagem (0 = só uma)"), 0, "");
    wxStaticText* medida = dlg.nota(" ");
    dlg.nota(na_face ? pt("Ela nasce no centro da face escolhida.") : pt("Ela nasce no centro da mesa. Para pôr numa peça, escolha antes uma face plana."));

    auto ler = [&](json& p) {
        double m, d, h, f, g, s;
        if (!FormFiluna::ler(modulo, m, 0.3, 50) || !FormFiluna::ler(dentes, d, 1, 400) || !FormFiluna::ler(altura, h, 0.4, 500) ||
            !FormFiluna::ler(furo, f, 0, 1000) || !FormFiluna::ler(folga, g, 0, 2) || !FormFiluna::ler(par, s, 0, 400))
            return false;
        const int t = tipo->GetSelection();
        p["tipo"]      = t == 1 ? "interna" : t == 2 ? "cremalheira" : "externa";
        p["modulo"]    = m;
        p["dentes"]    = int(std::lround(d));
        p["espessura"] = h;
        p["furo"]      = t == 0 ? f : 0.0;
        p["folga"]     = g;
        if (t != 2 && s > 0) { p["dentes_do_par"] = int(std::lround(s)); p["furo_do_par"] = f; }
        return true;
    };
    auto medir = [&] {
        double m, d, s;
        wxString s1 = modulo->GetTextCtrl()->GetValue(), s2 = dentes->GetTextCtrl()->GetValue(), s3 = par->GetTextCtrl()->GetValue();
        for (wxString* x : {&s1, &s2, &s3}) x->Replace(",", ".");
        if (!s1.ToCDouble(&m) || !s2.ToCDouble(&d) || !s3.ToCDouble(&s)) return;
        const int t = tipo->GetSelection();
        wxString  l = t == 2 ? wxString::Format(pt("Comprimento: %s mm"), numero_curto(M_PI * m * d))
                             : wxString::Format(pt("Diâmetro dos dentes: %s mm"), numero_curto(t == 1 ? m * d : m * (d + 2)));
        if (t != 2 && s > 0)
            l += "   " + wxString::Format(pt("Distância entre eixos: %s mm"), numero_curto(CadMecanica::distancia_entre_eixos(m, int(d), int(s), t == 1), 2));
        medida->SetLabel(l);
    };
    for (::TextInput* t : {modulo, dentes, par}) t->Bind(wxEVT_TEXT, [&medir](wxCommandEvent& e) { medir(); e.Skip(); });
    tipo->Bind(wxEVT_COMBOBOX, [&medir](wxCommandEvent& e) { medir(); e.Skip(); });
    dlg.botoes(pt("Criar"), pt("Cancelar"), [&] {
        json p = params;
        if (!ler(p)) { dlg.mudar_nota(medida, pt("Confira o número marcado.")); return false; }
        wxString erro;
        if (rodar("engrenagem", p, erro)) return true;
        dlg.mudar_nota(medida, erro);
        return false;
    });
    dlg.pronto();
    medir();
    if (dlg.ShowModal() == wxID_OK) set_status(StatusKind::Ok, pt("Engrenagem criada"));
}

void DesignPanel::filuna_colmeia()
{
    json params = json::object();
    if (!filuna_face_escolhida(params)) {
        set_status(StatusKind::Info, pt("Escolha antes a face plana que vai receber a colmeia"));
        return;
    }
    FormFiluna dlg(this, pt("Colmeia"));
    ::TextInput* celula = dlg.numero(pt("Tamanho do hexágono"), 8);
    ::TextInput* parede = dlg.numero(pt("Parede entre eles"), 2);
    ::TextInput* borda  = dlg.numero(pt("Distância da borda"), 4);
    ::TextInput* fundo  = dlg.numero(pt("Profundidade (0 = atravessa)"), 0);
    wxStaticText* aviso = dlg.nota(pt("Abre furos em colmeia para aliviar peso e filamento, sem encostar na borda nem nos furos que já existem."));
    dlg.botoes(pt("Criar"), pt("Cancelar"), [&] {
        double c, p, b, f;
        if (!FormFiluna::ler(celula, c, 1, 200) || !FormFiluna::ler(parede, p, 0.4, 100) || !FormFiluna::ler(borda, b, 0, 200) || !FormFiluna::ler(fundo, f, 0, 1000)) {
            dlg.mudar_nota(aviso, pt("Confira o número marcado."));
            return false;
        }
        params["celula"] = c; params["parede"] = p; params["borda"] = b; params["profundidade"] = f;
        wxString erro;
        if (rodar("colmeia", params, erro)) return true;
        dlg.mudar_nota(aviso, erro);
        return false;
    });
    dlg.pronto();
    if (dlg.ShowModal() == wxID_OK) set_status(StatusKind::Ok, pt("Colmeia criada"));
}

// --- laser and CNC -------------------------------------------------------------------------------------------

std::vector<CadMecanica::ItemDeCorte> DesignPanel::filuna_chapas(std::vector<std::pair<int, std::string>>& fora)
{
    sync_body_visible();
    std::vector<TopoDS_Shape> formas;
    std::vector<int>          qual;
    for (int i = 0; i < int(m_doc.bodies.size()); ++i)
        if (m_body_visible[size_t(i)]) { formas.push_back(m_doc.bodies[size_t(i)].shape); qual.push_back(i); }
    std::vector<CadMecanica::ItemDeCorte> itens;
    fora_da_tela([&] { itens = CadMecanica::lista_de_corte(formas, &fora); });
    for (auto& it : itens)
        for (int& c : it.corpos) c = qual[size_t(c)];
    for (auto& f : fora) f.first = qual[size_t(f.first)];
    return itens;
}

void DesignPanel::filuna_export_dxf()
{
    if (m_active != Tool::None) confirm_tool();
    if (m_doc.bodies.empty()) {
        set_status(StatusKind::Info, pt("Nada para exportar: crie ou abra um corpo primeiro"));
        return;
    }
    if (filuna_exportar_barrado()) return;
    try {
        std::vector<std::pair<int, std::string>>    fora;
        const std::vector<CadMecanica::ItemDeCorte> itens = filuna_chapas(fora);
        if (itens.empty()) {
            set_status(StatusKind::Info, pt("Nenhum corpo à vista é uma chapa: o DXF serve para peças planas de espessura única"));
            return;
        }
        wxFileDialog dlg(this, pt("Exportar DXF para laser"), wxEmptyString, "corte.dxf", pt("DXF (*.dxf)|*.dxf"), wxFD_SAVE | wxFD_OVERWRITE_PROMPT);
        if (dlg.ShowModal() != wxID_OK) return;
        std::vector<CadMecanica::PecaDxf> pecas;
        for (const auto& it : itens) pecas.push_back({it.chapa, int(it.corpos.size()), std::string(nome_do_corpo(m_doc, it.corpos.front()).ToUTF8())});
        const std::string texto = CadMecanica::dxf_das_chapas(pecas);
        boost::nowide::ofstream f(std::string(dlg.GetPath().ToUTF8()), std::ios::binary);
        f << texto;
        f.close();
        if (!f) set_status(StatusKind::Error, pt("Não foi possível gravar o DXF"));
        else if (fora.empty()) set_status(StatusKind::Ok, pt("DXF exportado, em milímetros"));
        else set_status(StatusKind::Ok, wxString::Format(pt("DXF exportado, em milímetros. Ficaram de fora %d corpos que não são chapa"), int(fora.size())));
    } catch (const Standard_Failure& ex) {
        set_status(StatusKind::Error, u8(ex.what()));
    } catch (const std::exception& ex) {
        set_status(StatusKind::Error, u8(ex.what()));
    }
}

void DesignPanel::filuna_lista_de_corte()
{
    if (m_doc.bodies.empty()) {
        set_status(StatusKind::Info, pt("Crie ou abra um corpo primeiro"));
        return;
    }
    wxString t;
    try {
        std::vector<std::pair<int, std::string>> fora;
        for (const auto& it : filuna_chapas(fora)) {
            wxString nomes;
            for (int c : it.corpos) nomes += (nomes.empty() ? "" : ", ") + nome_do_corpo(m_doc, c);
            t += wxString::Format(wxString::FromUTF8("%d× %s\n   "), int(it.corpos.size()), nomes) +
                 wxString::Format(pt("espessura %s mm, tamanho %s × %s mm, corte %s mm"), numero_curto(it.chapa.espessura, 2),
                                  numero_curto(it.chapa.largura), numero_curto(it.chapa.altura), numero_curto(it.chapa.corte, 0)) + "\n\n";
        }
        if (!fora.empty()) t += pt("Não são chapa:") + "\n";
        for (const auto& [c, motivo] : fora) t += "   " + nome_do_corpo(m_doc, c) + ": " + pt(motivo.c_str()) + "\n";
    } catch (const Standard_Failure& ex) {
        set_status(StatusKind::Error, u8(ex.what()));
        return;
    } catch (const std::exception& ex) {
        set_status(StatusKind::Error, u8(ex.what()));
        return;
    }
    FormFiluna dlg(this, pt("Lista de corte"));
    auto* campo = new wxTextCtrl(&dlg, wxID_ANY, t, wxDefaultPosition, wxSize(dlg.FromDIP(440), dlg.FromDIP(260)), wxTE_MULTILINE | wxTE_READONLY);
    dlg.corpo()->Add(campo, 1, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, dlg.FromDIP(16));
    dlg.nota(pt("Medidas da peça pronta: a largura do corte do laser não está descontada."));
    dlg.botoes(pt("Exportar DXF"), pt("Fechar"), [] { return true; });
    dlg.pronto();
    if (dlg.ShowModal() == wxID_OK) filuna_export_dxf();
}

// --- strength test ---------------------------------------------------------------------------------------------

void DesignPanel::filuna_prender_face()
{
    if (m_sel_solid_body < 0 || m_sel_solid_face < 0) {
        set_status(StatusKind::Info, pt("Escolha uma face da peça para marcar como presa"));
        return;
    }
    if (m_presas_gen != m_doc.topo_generation || m_presas_corpo != m_sel_solid_body) m_presas.clear();   // other part, other faces
    m_presas_gen   = m_doc.topo_generation;
    m_presas_corpo = m_sel_solid_body;
    const auto it  = std::find(m_presas.begin(), m_presas.end(), m_sel_solid_face);
    if (it != m_presas.end()) m_presas.erase(it);
    else                      m_presas.push_back(m_sel_solid_face);
    set_status(StatusKind::Info, wxString::Format(pt("Faces presas no teste de força: %d. Agora escolha onde empurrar e abra o Teste de força"), int(m_presas.size())));
}

void DesignPanel::filuna_teste_de_forca()
{
    if (m_doc.bodies.empty()) {
        set_status(StatusKind::Info, pt("Crie ou abra um corpo primeiro"));
        return;
    }
    const int corpo = m_sel_solid_body >= 0 && m_sel_solid_body < int(m_doc.bodies.size()) ? m_sel_solid_body : 0;
    if (m_sel_solid_body < 0 && m_doc.bodies.size() > 1) {
        set_status(StatusKind::Info, pt("Escolha antes o corpo que vai ser testado"));
        return;
    }
    static const char* const lados[]    = {"base", "topo", "esquerda", "direita", "frente", "tras"};
    static const char* const direcoes[] = {"para_dentro", "baixo", "cima", "direita", "esquerda", "frente", "tras"};
    const std::vector<wxString> nomes{pt("Base"), pt("Topo"), pt("Lado esquerdo"), pt("Lado direito"), pt("Frente"), pt("Trás")};
    const bool tem_presas = !m_presas.empty() && m_presas_gen == m_doc.topo_generation && m_presas_corpo == corpo;
    const bool tem_face   = m_sel_solid_face >= 0;
    const int  face       = m_sel_solid_face;

    FormFiluna dlg(this, wxString::Format(pt("Teste de força: %s"), nome_do_corpo(m_doc, corpo)));
    std::vector<wxString> onde_presa = nomes, onde_forca = nomes;
    if (tem_presas) onde_presa.insert(onde_presa.begin(), wxString::Format(pt("Faces marcadas (%d)"), int(m_presas.size())));
    if (tem_face) onde_forca.insert(onde_forca.begin(), pt("Face escolhida"));
    ::ComboBox*  presa   = dlg.escolha(pt("Onde a peça fica presa"), onde_presa, 0);
    ::ComboBox*  forca   = dlg.escolha(pt("Onde a força empurra"), onde_forca, tem_face ? 0 : 1);
    ::ComboBox*  direcao = dlg.escolha(pt("Direção da força"), {pt("Para dentro da face"), pt("Para baixo"), pt("Para cima"), pt("Para a direita"),
                                                                pt("Para a esquerda"), pt("Para a frente"), pt("Para trás")}, 0);
    ::TextInput* peso    = dlg.numero(pt("Força"), 5, "kg");
    std::vector<wxString> mats;
    std::string           filamento;
    if (const Plater* pl = wxGetApp().plater())
        if (const DynamicPrintConfig* cfg = pl->config())
            if (const auto* t = cfg->opt<ConfigOptionStrings>("filament_type"); t != nullptr && !t->values.empty()) filamento = t->values[0];
    int               sel  = 0;
    const std::string base = CadForca::material_de(filamento).id;
    for (const CadForca::Material& m : CadForca::materiais()) {
        if (base == m.id) sel = int(mats.size());
        mats.push_back(u8(m.nome));
    }
    ::ComboBox* material = dlg.escolha(pt("Material"), mats, sel);
    auto* figura = new wxStaticBitmap(&dlg, wxID_ANY, wxNullBitmap);
    figura->Hide();
    dlg.corpo()->Add(figura, 0, wxALIGN_CENTER_HORIZONTAL | wxLEFT | wxRIGHT | wxBOTTOM, dlg.FromDIP(12));
    wxStaticText* texto = dlg.nota(pt("Para escolher faces exatas: clique na face, use Ferramentas > Prender face, clique na face que recebe a força e abra o teste."));
    dlg.nota(pt("Conta de peça maciça, com valores típicos do material: serve para comparar e reforçar. Não vale para o que segura pessoas."));

    dlg.botoes(pt("Calcular"), pt("Fechar"), [&] {
        double kg = 0;
        if (!FormFiluna::ler(peso, kg, 0.001, 100000)) { dlg.mudar_nota(texto, pt("Confira o número marcado.")); return false; }
        CadForca::Pedido p;
        int s = presa->GetSelection();
        if (tem_presas && s == 0) p.presa.faces = m_presas;
        else                      p.presa.lado = lados[std::clamp(s - (tem_presas ? 1 : 0), 0, 5)];
        s = forca->GetSelection();
        if (tem_face && s == 0) p.forca_em.faces = {face};
        else                    p.forca_em.lado = lados[std::clamp(s - (tem_face ? 1 : 0), 0, 5)];
        p.material = CadForca::materiais()[size_t(std::clamp(material->GetSelection(), 0, int(mats.size()) - 1))].id;
        p.forca_n  = kg * 9.80665;
        dlg.mudar_nota(texto, pt("Calculando… pode levar até um minuto."));
        dlg.Update();
        CadForca::Resultado r;
        try {
            p.direcao = filuna_direcao_da_forca(direcoes[std::clamp(direcao->GetSelection(), 0, 6)]);
            r         = filuna_testar_forca(this, corpo, p);
        } catch (const Standard_Failure& ex) {
            r.ok = false; r.erro = ex.what();
        } catch (const std::exception& ex) {
            r.ok = false; r.erro = ex.what();
        }
        if (!r.ok) {
            figura->Hide();
            dlg.mudar_nota(texto, pt(r.erro.c_str()));
            return false;
        }
        int                        w = 0, h = 0;
        const std::vector<uint8_t> rgb = filuna_imagem_da_forca(r, dlg.FromDIP(320), w, h);
        if (w > 0 && h > 0 && rgb.size() >= size_t(w) * size_t(h) * 3) {
            wxImage im(w, h, false);
            std::memcpy(im.GetData(), rgb.data(), size_t(w) * size_t(h) * 3);
            figura->SetBitmap(wxBitmap(im));
            figura->Show();
        }
        wxString t = r.veredito == "aguenta" ? pt("Aguenta com sobra.") : r.veredito == "no_limite" ? pt("Está no limite: reforce antes de usar.") : pt("Deve quebrar com essa força.");
        t += "\n" + wxString::Format(pt("Entorta até %s mm. Fator de segurança %s (o bom é %s ou mais). Força máxima recomendada: %s kg."),
                                     numero_curto(r.desloc_max_mm, 2), numero_curto(r.fator), numero_curto(r.fator_pedido, 0), numero_curto(r.forca_maxima_n / 9.80665));
        t += "\n" + pt("Vermelho = onde quebra primeiro; azul = folgado. O desenho exagera a deformação.");
        for (const std::string& a : r.avisos) t += "\n• " + pt(a.c_str());
        dlg.mudar_nota(texto, t);
        return false;   // stays open: change something and compare
    });
    dlg.pronto();
    dlg.ShowModal();
}

// --- joints moving and the exploded view: only what the screen shows ----------------------------------------------

// Points the picking at what is on screen: the bodies where they stand, or the pose being looked at.
void DesignPanel::point_solid_pick()
{
    if (m_viewport == nullptr) return;
    const bool pose = filuna_em_pose();
    m_viewport->set_solid_pick(&m_doc.bodies, pose ? &m_vista_pick : &m_disp_pick_mesh, &m_doc.display_tri_face, &m_doc.display_tri_body,
                               &m_body_visible, pose ? &m_vista_xform : &m_body_xform);
}

bool DesignPanel::filuna_em_pose() const { return m_pose_ativa && m_pose_gen == m_doc.topo_generation && m_vista_meshes.size() == m_doc.display_body_meshes.size(); }

void DesignPanel::filuna_ver_pose(const std::vector<Transform3d>* xf)
{
    if (m_viewport == nullptr) return;
    if (xf == nullptr) {
        if (!m_pose_ativa) return;
        m_pose_ativa = false;
        point_solid_pick();   // back to the real place, before the meshes of the pose go away
        feed_bodies();
        m_vista_meshes.clear();
        m_vista_xform.clear();
        m_vista_pick = TriangleMesh{};
        m_viewport->request_repaint();
        return;
    }
    sync_body_visible();
    sync_body_xform();
    const bool antes = filuna_em_pose();
    m_vista_xform    = *xf;
    m_vista_meshes = m_doc.display_body_meshes;
    m_vista_pick   = TriangleMesh{};
    for (size_t b = 0; b < m_vista_meshes.size(); ++b) {
        if (b < m_vista_xform.size()) m_vista_meshes[b].transform(m_vista_xform[b]);
        m_vista_pick.merge(m_vista_meshes[b]);   // same order as the document's: the per-triangle ids stay aligned
    }
    m_pose_ativa = true;
    m_pose_gen   = m_doc.topo_generation;
    if (!antes) point_solid_pick();
    m_viewport->set_bodies(&m_vista_meshes, m_body_visible);
    m_viewport->request_repaint();
}

void DesignPanel::filuna_movimento()
{
    if (m_mov_dlg != nullptr) { m_mov_dlg->Raise(); return; }
    std::string why;
    if (mcp_busy(false, why) || body_move_pending()) {
        set_status(StatusKind::Info, pt("Conclua ou cancele a ferramenta aberta primeiro"));
        return;
    }
    if (m_doc.bodies.empty()) {
        set_status(StatusKind::Info, pt("Crie ou abra um corpo primeiro"));
        return;
    }
    std::vector<MovimentoDialog::Item> juntas;
    try {
        for (const CadMecanica::Junta& j : CadMecanica::juntas_do_documento(m_doc, m_body_xform)) {
            if (j.tipo != 2 && j.tipo != 3 && j.tipo != 4) continue;   // fixed and planar mates do not move
            const std::string& n = m_doc.features[size_t(j.feature)].name;
            juntas.push_back({j.feature, j.tipo, (n.empty() ? pt("Junta") : u8(n)) + " (" + nome_do_corpo(m_doc, j.corpo_movel) + ")"});
        }
    } catch (const std::exception& ex) {
        set_status(StatusKind::Error, u8(ex.what()));
        return;
    }
    std::vector<std::vector<CadMundo::Mexe>> mecs;
    if (const json& notas = filuna_notas(); notas.contains("mecanismos"))
        for (const json& mec : notas["mecanismos"])
            try {
                mecs.push_back(filuna_movimentos_do(this, mec));
                juntas.insert(juntas.begin() + long(mecs.size()) - 1, {int(mecs.size()) - 1, MovimentoDialog::kMecanismo, u8(mec.value("nome", std::string()))});
            } catch (const std::exception&) {   // made for a part that is no longer there: left out
            }
    if (juntas.empty() && m_doc.bodies.size() < 2) {
        set_status(StatusKind::Info, pt("Precisa de duas peças ou mais no Design para abrir a montagem"));
        return;
    }
    auto*          dlg = new MovimentoDialog(this, std::move(juntas));
    const uint64_t gen = m_doc.topo_generation;
    m_mov_dlg          = dlg;
    dlg->ao_mudar      = [this, mecs](const CadMecanica::Pose& p, int mec, double momento) {
        try {
            sync_body_xform();
            std::vector<Transform3d> xf = CadMecanica::poses_de_vista(m_doc, m_body_xform, p);
            if (mec >= 0 && size_t(mec) < mecs.size()) {   // the parts move where they stand, then the assembly opens
                const std::vector<Transform3d> m = CadMundo::poses_em(xf.size(), mecs[size_t(mec)], momento);
                for (size_t b = 0; b < xf.size(); ++b) {
                    const Transform3d base = b < m_body_xform.size() ? m_body_xform[b] : Transform3d::Identity();
                    xf[b] = xf[b] * base.inverse() * m[b] * base;
                }
            }
            filuna_ver_pose(&xf);
        } catch (const std::exception& ex) {
            set_status(StatusKind::Error, u8(ex.what()));
        }
    };
    dlg->ainda_vale    = [this, gen] {
        std::string w;
        return m_doc.topo_generation == gen && !mcp_busy(false, w) && !body_move_pending() && IsShownOnScreen();
    };
    dlg->ao_fechar = [this] { m_mov_dlg = nullptr; filuna_ver_pose(nullptr); };
    dlg->Show();
}

// --- comments for the AI --------------------------------------------------------------------------------------------

void DesignPanel::filuna_comentar()
{
    if (m_sel_solid_body < 0 || m_sel_solid_body >= int(m_doc.bodies.size())) {
        set_status(StatusKind::Info, pt("Clique antes no ponto da peça que você quer comentar"));
        return;
    }
    ComentarioIa c;
    c.corpo      = m_sel_solid_body;
    c.face       = m_sel_solid_face;
    c.aresta     = m_sel_solid_edge;
    c.generation = m_doc.topo_generation;
    c.ponto      = m_viewport != nullptr ? m_viewport->solid_pick_point() : Vec3d(Vec3d::Zero());
    sync_body_xform();
    const std::vector<Transform3d>& xf = filuna_em_pose() ? m_vista_xform : m_body_xform;
    if (size_t(c.corpo) < xf.size()) c.ponto = xf[size_t(c.corpo)].inverse() * c.ponto;   // in the part's own frame, as query_topology reports
    if (c.face < 0 && c.aresta < 0 && !m_sel_solid_vertex && size_t(c.corpo) < m_doc.display_body_meshes.size())
        c.ponto = m_doc.display_body_meshes[size_t(c.corpo)].bounding_box().center();   // the whole body: it may come from the list, with no click

    FormFiluna   dlg(this, pt("Comentar para a IA"));
    ::TextInput* campo = dlg.texto(pt("O que mudar aqui?"), wxEmptyString, wxEmptyString, 360);
    dlg.nota(pt("Exemplo: \"faça um furo de 5 mm aqui\". A sua IA vê o comentário e o ponto exato da peça."));
    dlg.botoes(pt("Guardar"), pt("Cancelar"), [&] {
        wxString t = campo->GetTextCtrl()->GetValue();
        c.texto    = std::string(t.Trim(true).Trim(false).Left(500).ToUTF8());
        return !c.texto.empty();
    });
    dlg.pronto();
    if (dlg.ShowModal() != wxID_OK) return;
    c.id = ++m_comentario_id;
    m_comentarios.push_back(c);
    filuna_guardar_notas();
    set_status(StatusKind::Ok, wxString::Format(pt("Comentário %d guardado. Em Modelar com IA, peça: veja meus comentários na peça"), c.id));
}

void DesignPanel::filuna_ver_comentarios()
{
    if (m_comentarios.empty()) {
        set_status(StatusKind::Info, pt("Nenhum comentário para a IA. Clique num ponto da peça e use Comentar para a IA"));
        return;
    }
    wxArrayString itens;
    for (const ComentarioIa& c : m_comentarios)
        itens.Add(wxString::Format("%d. ", c.id) + (c.corpo < int(m_doc.bodies.size()) ? nome_do_corpo(m_doc, c.corpo) + ": " : wxString()) + u8(c.texto));
    wxMultiChoiceDialog dlg(this, pt("Marque os que quer apagar."), pt("Comentários para a IA"), itens);
    if (dlg.ShowModal() != wxID_OK) return;
    const wxArrayInt sel = dlg.GetSelections();
    for (int i = int(sel.size()) - 1; i >= 0; --i)
        if (sel[size_t(i)] >= 0 && sel[size_t(i)] < int(m_comentarios.size())) m_comentarios.erase(m_comentarios.begin() + sel[size_t(i)]);
    if (sel.empty()) return;
    filuna_guardar_notas();
    set_status(StatusKind::Ok, pt("Comentários apagados"));
}

nlohmann::json DesignPanel::filuna_comentarios_json() const
{
    json out = json::array();
    auto r3  = [](double v) { return std::round(v * 1000) / 1000; };
    for (const ComentarioIa& c : m_comentarios) {
        json j{{"id", c.id}, {"texto", c.texto}, {"corpo", c.corpo}, {"ponto", json::array({r3(c.ponto.x()), r3(c.ponto.y()), r3(c.ponto.z())})}};
        if (c.corpo < int(m_doc.bodies.size())) j["nome"] = std::string(nome_do_corpo(m_doc, c.corpo).ToUTF8());
        // The ids only mean something while the part has not changed; after that, the point is what is left.
        if (c.generation == m_doc.topo_generation) {
            if (c.face >= 0) j["face"] = c.face;
            if (c.aresta >= 0) j["aresta"] = c.aresta;
            j["generation"] = c.generation;
        } else
            j["aviso"] = "a peça mudou ou o projeto foi reaberto depois do comentário: ache a face pela posição de 'ponto'";
        out.push_back(std::move(j));
    }
    return out;
}

bool DesignPanel::filuna_comentario_feito(int id)
{
    const auto it = std::find_if(m_comentarios.begin(), m_comentarios.end(), [id](const ComentarioIa& c) { return c.id == id; });
    if (it == m_comentarios.end()) return false;
    m_comentarios.erase(it);
    filuna_guardar_notas();
    return true;
}

// --- notes of the project ---------------------------------------------------------------------------------------------

nlohmann::json& DesignPanel::filuna_notas()
{
    if (!m_notas.is_object()) m_notas = json::object();
    return m_notas;
}

void DesignPanel::filuna_ler_notas()
{
    m_comentarios.clear();
    m_comentario_id = 0;
    m_notas         = json::parse(m_doc.notas, nullptr, false);
    if (!m_notas.is_object()) m_notas = json::object();
    // Written by any program that saved the project: whatever is not in shape is left out.
    if (const json cs = m_notas.value("comentarios", json::array()); cs.is_array())
        for (const json& j : cs)
            try {
                ComentarioIa c;
                c.id    = j.at("id").get<int>();
                c.corpo = j.at("corpo").get<int>();
                c.texto = j.at("texto").get<std::string>();
                const json& p = j.at("ponto");
                c.ponto = Vec3d(p.at(0).get<double>(), p.at(1).get<double>(), p.at(2).get<double>());
                m_comentario_id = std::max(m_comentario_id, c.id);   // generation 0: the face ids of another session are not trusted
                m_comentarios.push_back(std::move(c));
            } catch (const std::exception&) {
            }
    m_notas.erase("comentarios");
    auto lista_de = [](const json& j, const char* k) { return j.is_object() && j.contains(k) && j[k].is_array(); };
    if (json limpos = json::array(); m_notas.contains("mecanismos")) {
        if (m_notas["mecanismos"].is_array())
            for (const json& m : m_notas["mecanismos"]) if (lista_de(m, "movimentos") && m.contains("nome") && m["nome"].is_string()) limpos.push_back(m);
        m_notas["mecanismos"] = limpos;
    }
    if (m_notas.contains("guia")) {
        const json& g  = m_notas["guia"];
        bool        ok = lista_de(g, "passos") && lista_de(g, "compras") && lista_de(g, "ferramentas");
        auto textos = [&ok](const json& o, std::initializer_list<const char*> ks) { if (!o.is_object()) { ok = false; return; } for (const char* k : ks) ok = ok && (!o.contains(k) || o[k].is_string()); };
        if (ok) {
            textos(g, {"titulo", "resumo"});
            for (const json& c : g["compras"]) textos(c, {"item", "quantidade", "para_que"});
            for (const json& t : g["ferramentas"]) ok = ok && t.is_string();
            for (const json& s : g["passos"]) {
                textos(s, {"titulo", "texto", "cuidado"});
                ok = ok && lista_de(s, "corpos");
                if (ok) for (const json& b : s["corpos"]) ok = ok && b.is_number_integer() && b.get<int>() >= 0;
            }
        }
        if (!ok) m_notas.erase("guia");
    }
}

void DesignPanel::filuna_guardar_notas()
{
    json n = filuna_notas();
    if (!m_comentarios.empty()) {
        n["comentarios"] = json::array();
        for (const ComentarioIa& c : m_comentarios)
            n["comentarios"].push_back(json{{"id", c.id}, {"corpo", c.corpo}, {"texto", c.texto}, {"ponto", json::array({c.ponto.x(), c.ponto.y(), c.ponto.z()})}});
    }
    m_doc.notas = n.empty() ? std::string() : n.dump(-1, ' ', false, json::error_handler_t::replace);
    if (!m_doc.features.empty()) sync_recipe_to_model();
}

}} // namespace Slic3r::GUI
