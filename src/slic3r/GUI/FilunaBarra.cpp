#include "FilunaBarra.hpp"

#include "FilunaIdioma.hpp"
#include "FilunaMensagens.hpp"
#include "FilunaPanel.hpp"
#include "FilunaSync.hpp"
#include "GUI_App.hpp"
#include "MainFrame.hpp"
#include "Plater.hpp"
#include "WebViewDialog.hpp"
#include "Widgets/Label.hpp"
#include "libslic3r/AppConfig.hpp"
#include "libslic3r/Utils.hpp"
#include "slic3r/Utils/Http.hpp"

#include <algorithm>
#include <memory>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <boost/filesystem/path.hpp>
#include <nlohmann/json.hpp>

#include <wx/dcbuffer.h>
#include <wx/graphics.h>
#include <wx/image.h>
#include <wx/listbox.h>
#include <wx/popupwin.h>
#include <wx/sizer.h>
#include <wx/stattext.h>
#include <wx/textctrl.h>
#include <wx/time.h>
#include <wx/timer.h>
#include <wx/utils.h>

namespace Slic3r { namespace GUI {

namespace {

wxString u(const char* s) { return wxString::FromUTF8(s); }

MainFrame* janela() { return wxGetApp().mainframe; }

void ir_para(const std::string& aba)
{
    if (janela() != nullptr)
        FilunaPanel::open_tab(aba);
}

// ---------------------------------------------------------------- Conversar com o suporte / Ajuda da IA
void abrir_suporte() { wxLaunchDefaultBrowser(wxString::FromUTF8(filuna_site_base() + "/conta/suporte")); }

void abrir_ajuda_ia()
{
    if (janela() == nullptr)
        return;
    janela()->select_tab(wxString(TAB_ID_PREPARE));
    if (Plater* plater = wxGetApp().plater()) {
        plater->mostrar_assistente(true);
        FilunaPanel::broadcast("assistente.aba", nlohmann::json{{"aba", "filuna"}});
    }
}

// Suporte remoto: a autorização (o que liberar e por quanto tempo) continua na tela Início, onde sempre esteve.
void abrir_suporte_remoto()
{
    ir_para(TAB_ID_HOME);
    if (janela() == nullptr)
        return;
    janela()->CallAfter([] {
        if (WebViewPanel* inicio = WebViewPanel::if_built())
            inicio->RunScript("if (window.jQuery && document.getElementById('FlSup')) { jQuery('#FlSup').show(); FlSupCarregar(); }");
    });
}

// Mesma troca da caixa "modo escuro" das Preferências.
void alternar_tema()
{
    AppConfig* cfg = wxGetApp().app_config;
    if (cfg == nullptr)
        return;
    cfg->set("dark_color_mode", cfg->get("dark_color_mode") == "1" ? "0" : "1");
    cfg->save();
    wxGetApp().Update_dark_mode_flag();
#ifdef _MSW_DARK_MODE
    wxGetApp().force_colors_update();
    wxGetApp().update_ui_from_settings();
#endif
    if (wxGetApp().plater() != nullptr)
        wxPostEvent(wxGetApp().plater(), SimpleEvent(EVT_GLCANVAS_COLOR_MODE_CHANGED));
}

// ---------------------------------------------------------------- janelinhas que abrem sob um botão
class Caixinha : public wxPopupTransientWindow
{
public:
    explicit Caixinha(wxWindow* parent) : wxPopupTransientWindow(parent, wxBORDER_NONE | wxPU_CONTAINS_CONTROLS)
    {
        SetBackgroundColour(FilunaCor::caixa());
    }
    void abrir_sob(wxWindow* dono)
    {
        const wxPoint canto = dono->ClientToScreen(wxPoint(0, 0));
        const int     x     = canto.x + dono->GetSize().x - GetSize().x;
        Position(wxPoint(std::max(0, x), canto.y + dono->GetSize().y + FromDIP(6)), wxSize(0, 0));
        Popup();
    }

protected:
    void OnDismiss() override
    {
        if (!wxPendingDelete.Member(this)) {
            Hide();
            wxPendingDelete.Append(this);
        }
    }
};

void abrir_ajuda(wxWindow* dono)
{
    auto* caixa = new Caixinha(dono);
    auto* coluna = new wxBoxSizer(wxVERTICAL);
    auto* titulo = new wxStaticText(caixa, wxID_ANY, Filuna::trw("Como a Filuna pode ajudar?"));
    titulo->SetFont(Label::Head_14);
    titulo->SetForegroundColour(FilunaCor::texto());
    coluna->Add(titulo, 0, wxALL, caixa->FromDIP(12));
    auto opcao = [&](const char* nome, const char* sobre, void (*acao)()) {
        auto* b = new FilunaBotaoBarra(caixa, FilunaBotaoBarra::Icone::Nenhum,
                                       Filuna::trw(nome) + u("  ·  ") + Filuna::trw(sobre), wxEmptyString);
        b->definir_cores(FilunaCor::grupo(), FilunaCor::borda(), FilunaCor::texto());
        b->SetMinSize(caixa->FromDIP(wxSize(320, 46)));
        b->ao_clicar([caixa, acao] {
            caixa->Dismiss();
            wxPendingDelete.Append(caixa);
            wxGetApp().CallAfter([acao] { acao(); });
        });
        coluna->Add(b, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, caixa->FromDIP(8));
    };
    opcao("Conversar com o suporte", "equipe Filuna", &abrir_suporte);
    opcao("Ajuda da IA", "resposta na hora", &abrir_ajuda_ia);
    caixa->SetSizerAndFit(coluna);
    caixa->abrir_sob(dono);
}

// Busca da barra: leva às telas do programa.
void abrir_busca(wxWindow* dono)
{
    static const std::vector<std::pair<const char*, const char*>> telas = {
        {"Início", TAB_ID_HOME}, {"Design", TAB_ID_DESIGN}, {"Preparar", TAB_ID_PREPARE}, {"Visualizar", TAB_ID_PREVIEW},
        {"Dispositivo", TAB_ID_FILUNA_DEVICE}, {"Projeto", TAB_ID_PROJECT}, {"Calibração", TAB_ID_FILUNA_CALIB},
        {"Meu espaço", TAB_ID_FILUNA_SPACE}, {"Farm", TAB_ID_FILUNA_FARM}, {"Paramétricos e ferramentas", TAB_ID_FILUNA_PARAM},
        {"Modelos 3D", TAB_ID_FILUNA_MODELOS}, {"MakerWorld", TAB_ID_FILUNA_MAKERWORLD}, {"Minha loja", TAB_ID_FILUNA_STORE},
        {"Novidades", "novidades"}};
    auto* caixa  = new Caixinha(dono);
    auto* coluna = new wxBoxSizer(wxVERTICAL);
    auto* campo  = new wxTextCtrl(caixa, wxID_ANY, wxEmptyString, wxDefaultPosition, caixa->FromDIP(wxSize(360, -1)),
                                  wxTE_PROCESS_ENTER);
    campo->SetHint(Filuna::trw("Buscar tela"));
    auto* lista = new wxListBox(caixa, wxID_ANY, wxDefaultPosition, caixa->FromDIP(wxSize(360, 260)));
    lista->SetBackgroundColour(FilunaCor::caixa());
    lista->SetForegroundColour(FilunaCor::texto());
    auto achadas = std::make_shared<std::vector<std::string>>();
    auto filtrar = [campo, lista, achadas] {
        const wxString q = campo->GetValue().Lower();
        lista->Clear();
        achadas->clear();
        for (const auto& t : telas) {
            const wxString nome = Filuna::trw(t.first);
            if (q.empty() || nome.Lower().Contains(q)) {
                lista->Append(nome);
                achadas->push_back(t.second);
            }
        }
        if (!achadas->empty())
            lista->SetSelection(0);
    };
    auto escolher = [caixa, lista, achadas] {
        const int i = lista->GetSelection();
        if (i < 0 || i >= int(achadas->size()))
            return;
        const std::string aba = (*achadas)[i];
        caixa->Dismiss();
        wxPendingDelete.Append(caixa);
        wxGetApp().CallAfter([aba] { ir_para(aba); });
    };
    campo->Bind(wxEVT_TEXT, [filtrar](wxCommandEvent&) { filtrar(); });
    campo->Bind(wxEVT_TEXT_ENTER, [escolher](wxCommandEvent&) { escolher(); });
    lista->Bind(wxEVT_LISTBOX, [escolher](wxCommandEvent&) { escolher(); });
    coluna->Add(campo, 0, wxEXPAND | wxALL, caixa->FromDIP(8));
    coluna->Add(lista, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, caixa->FromDIP(8));
    caixa->SetSizerAndFit(coluna);
    filtrar();
    caixa->abrir_sob(dono);
    campo->SetFocus();
}

// ---------------------------------------------------------------- painéis
// Quando um texto da barra muda sozinho (conta, conexão), a barra principal mede de novo o que cabe.
void medir_de_novo(wxWindow* painel)
{
    if (painel->GetParent() != nullptr && painel->GetParent()->GetParent() != nullptr)
        painel->GetParent()->GetParent()->SendSizeEvent();
}

class Centro : public wxPanel
{
public:
    explicit Centro(wxWindow* parent) : wxPanel(parent), m_relogio(this)
    {
        SetBackgroundColour(FilunaCor::barra());
        auto* linha = new wxBoxSizer(wxHORIZONTAL);
        m_conta     = new FilunaBotaoBarra(this, FilunaBotaoBarra::Icone::Nenhum, wxEmptyString, Filuna::trw("Meu espaço"));
        m_conta->ao_clicar([] { ir_para(TAB_ID_FILUNA_SPACE); });
        auto* lupa = new FilunaBotaoBarra(this, FilunaBotaoBarra::Icone::Lupa, wxEmptyString, Filuna::trw("Buscar"));
        lupa->ao_clicar([lupa] { abrir_busca(lupa); });
        linha->Add(m_conta, 0, wxALIGN_CENTER_VERTICAL);
        linha->Add(lupa, 0, wxALIGN_CENTER_VERTICAL | wxLEFT, FromDIP(8));
        SetSizer(linha);
        Bind(wxEVT_TIMER, [this](wxTimerEvent&) {
            const wxSize antes = GetBestSize();
            atualizar();
            if (GetBestSize() != antes)
                medir_de_novo(this);
        });
        atualizar();
        m_relogio.Start(3000);
    }
    void apertar(bool curto)
    {
        m_curto = curto;
        atualizar();
    }

private:
    void atualizar()
    {
        const FilunaSync::Estado e  = FilunaSync::instancia().estado();
        const bool               ok = e.ligado && e.ultimo_erro.empty();
        m_conta->definir_texto(m_curto ? u("●") : Filuna::trw(ok ? "Filuna conectado" : "Filuna desconectado"));
        if (ok)
            m_conta->definir_cores(wxColour(15, 46, 34), wxColour(20, 83, 45), wxColour(74, 222, 128));
        else
            m_conta->definir_cores(wxColour(58, 20, 20), wxColour(127, 29, 29), wxColour(254, 202, 202));
    }

    FilunaBotaoBarra* m_conta{nullptr};
    wxTimer           m_relogio;
    bool              m_curto{false};
};

class Direita : public wxPanel
{
public:
    explicit Direita(wxWindow* parent) : wxPanel(parent), m_relogio(this)
    {
        SetBackgroundColour(FilunaCor::barra());
        auto* linha = new wxBoxSizer(wxHORIZONTAL);
        auto  por   = [&](wxWindow* w) { linha->Add(w, 0, wxALIGN_CENTER_VERTICAL | wxLEFT, FromDIP(6)); };
        m_sino      = new FilunaBotaoBarra(this, FilunaBotaoBarra::Icone::Sino, wxEmptyString, wxString::FromUTF8(FilunaMensagens::rotulo_menu()));
        m_sino->ao_clicar([] { FilunaMensagens::abrir_caixa(); });
        auto* filuna = new FilunaBotaoBarra(this, FilunaBotaoBarra::Icone::Avatar, wxEmptyString, Filuna::trw("Falar com a Filuna"));
        filuna->ao_clicar([filuna] { abrir_ajuda(filuna); });
        auto* remoto = new FilunaBotaoBarra(this, FilunaBotaoBarra::Icone::Remoto, wxEmptyString, Filuna::trw("Suporte remoto"));
        remoto->ao_clicar([] { abrir_suporte_remoto(); });
        m_tema = new FilunaBotaoBarra(this, FilunaBotaoBarra::Icone::Lua, wxEmptyString, Filuna::trw("Tema claro ou escuro"));
        m_tema->ao_clicar([] { wxGetApp().CallAfter([] { alternar_tema(); }); });
        m_hora = new wxStaticText(this, wxID_ANY, wxDateTime::Now().Format("%H:%M"));
        m_hora->SetFont(Label::Head_13);
        m_hora->SetForegroundColour(FilunaCor::texto());
        m_conta = new FilunaBotaoBarra(this, FilunaBotaoBarra::Icone::Nenhum, Filuna::trw("Entrar"), Filuna::trw("Meu espaço"));
        m_conta->ao_clicar([] { ir_para(TAB_ID_FILUNA_SPACE); });
        por(m_sino);
        por(filuna);
        por(remoto);
        por(m_tema);
        por(m_hora);
        por(m_conta);
        SetSizer(linha);
        Bind(wxEVT_TIMER, [this](wxTimerEvent&) { atualizar(); });
        m_relogio.Start(3000);
        atualizar();
    }

    void apertar(int nivel)
    {
        m_nivel = nivel;
        m_hora->Show(nivel < 1);
        m_tema->Show(nivel < 4);
        mostrar_conta();
        Layout();
    }

private:
    void mostrar_conta()
    {
        wxString nome = m_nome.empty() ? Filuna::trw(m_token.empty() ? "Entrar" : "Conta") : m_nome.BeforeFirst(' ');
        if (m_nivel >= 2)
            nome = nome.Left(1).Upper();
        m_conta->definir_texto(nome);
    }

    void atualizar()
    {
        m_sino->definir_selo(FilunaMensagens::total_nao_lidas());
        const wxString hora = wxDateTime::Now().Format("%H:%M");
        if (m_hora->GetLabel() != hora)
            m_hora->SetLabel(hora);
        AppConfig*        cfg   = wxGetApp().app_config;
        const std::string token = cfg != nullptr ? cfg->get("filuna_token") : std::string();
        if (token != m_token) {
            m_token = token;
            m_nome.clear();
            m_perguntou = 0;
        }
        mostrar_conta();
        // nome da conta: uma consulta por entrada; se o site não responder, tenta de novo depois de 5 minutos
        if (m_token.empty() || !m_nome.empty() || (m_perguntou != 0 && wxGetUTCTime() - m_perguntou < 300))
            return;
        m_perguntou             = wxGetUTCTime();
        const std::string base  = filuna_site_base();
        auto              vivo  = std::weak_ptr<bool>(m_vivo);
        Direita*          self  = this;
        std::thread([base, token, vivo, self] {
            std::string nome;
            Http        http = Http::get(base + "/api/slicer/v1/conta");
            http.tls_verify(true);
            http.timeout_connect(8);
            http.timeout_max(20);
            http.header("Authorization", "Bearer " + token)
                .on_complete([&](std::string corpo, unsigned status) {
                    const auto doc = nlohmann::json::parse(corpo, nullptr, false);
                    if (status == 200 && doc.is_object() && doc.contains("nome") && doc["nome"].is_string())
                        nome = doc["nome"].get<std::string>();
                })
                .on_error([](std::string, std::string, unsigned) {})
                .perform_sync();
            wxGetApp().CallAfter([nome, token, vivo, self] {
                if (vivo.expired() || nome.empty() || self->m_token != token)
                    return;
                self->m_nome = wxString::FromUTF8(nome);
                self->mostrar_conta();
                medir_de_novo(self);
            });
        }).detach();
    }

    FilunaBotaoBarra*     m_sino{nullptr};
    FilunaBotaoBarra*     m_tema{nullptr};
    FilunaBotaoBarra*     m_conta{nullptr};
    wxStaticText*         m_hora{nullptr};
    wxTimer               m_relogio;
    std::string           m_token;
    wxString              m_nome;
    long                  m_perguntou{0};
    int                   m_nivel{0};
    std::shared_ptr<bool> m_vivo{std::make_shared<bool>(true)};
};

} // namespace

// ---------------------------------------------------------------- botão desenhado
FilunaBotaoBarra::FilunaBotaoBarra(wxWindow* parent, Icone icone, const wxString& texto, const wxString& dica)
    : wxControl(), m_icone(icone), m_texto(texto), m_fundo(FilunaCor::caixa()), m_borda(FilunaCor::borda()), m_cor(FilunaCor::texto())
{
    SetBackgroundStyle(wxBG_STYLE_PAINT);
    Create(parent, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxBORDER_NONE);
    SetFont(Label::Body_13);
    SetCursor(wxCursor(wxCURSOR_HAND));
    if (!dica.empty())
        SetToolTip(dica);
    if (icone == Icone::Avatar) {
        wxImage img;
        const auto arq = boost::filesystem::path(Slic3r::resources_dir()) / "images" / "Filuna_mascote.png";
        if (img.LoadFile(wxString::FromUTF8(arq.string()), wxBITMAP_TYPE_PNG))
            m_avatar = wxBitmap(img.Scale(FromDIP(30), FromDIP(30), wxIMAGE_QUALITY_HIGH));
    }
    Bind(wxEVT_PAINT, [this](wxPaintEvent&) { pintar(); });
    Bind(wxEVT_ENTER_WINDOW, [this](wxMouseEvent& e) { m_sobre = true; Refresh(); e.Skip(); });
    Bind(wxEVT_LEAVE_WINDOW, [this](wxMouseEvent& e) { m_sobre = false; Refresh(); e.Skip(); });
    Bind(wxEVT_LEFT_UP, [this](wxMouseEvent&) {
        if (m_acao && GetClientRect().Contains(ScreenToClient(wxGetMousePosition())))
            m_acao();
    });
    InvalidateBestSize();
    SetMinSize(DoGetBestSize());
}

void FilunaBotaoBarra::definir_texto(const wxString& texto)
{
    if (texto == m_texto)
        return;
    m_texto = texto;
    InvalidateBestSize();
    SetMinSize(DoGetBestSize());
    if (GetParent() != nullptr)
        GetParent()->Layout();
    Refresh();
}

void FilunaBotaoBarra::definir_selo(int numero)
{
    if (numero == m_selo)
        return;
    m_selo = numero;
    Refresh();
}

void FilunaBotaoBarra::definir_cores(const wxColour& fundo, const wxColour& borda, const wxColour& texto)
{
    if (fundo == m_fundo && borda == m_borda && texto == m_cor)
        return;
    m_fundo = fundo;
    m_borda = borda;
    m_cor   = texto;
    Refresh();
}

wxSize FilunaBotaoBarra::DoGetBestSize() const
{
    int largura = FromDIP(40);
    if (!m_texto.empty()) {
        int w = 0, h = 0;
        GetTextExtent(m_texto, &w, &h);
        largura = std::max(largura, w + FromDIP(24));
    }
    return wxSize(largura, FromDIP(40));
}

void FilunaBotaoBarra::pintar()
{
    wxAutoBufferedPaintDC dc(this);
    dc.SetBackground(wxBrush(GetParent()->GetBackgroundColour()));
    dc.Clear();
    std::unique_ptr<wxGraphicsContext> g(wxGraphicsContext::Create(dc));
    if (!g)
        return;
    const wxSize s = GetClientSize();
    const double k = FromDIP(100) / 100.0; // escala da tela
    g->SetBrush(wxBrush(m_sobre ? m_fundo.ChangeLightness(118) : m_fundo));
    g->SetPen(wxPen(m_borda, 1));
    g->DrawRoundedRectangle(0.5, 0.5, s.x - 1, s.y - 1, 11 * k);

    const double cx = s.x / 2.0, cy = s.y / 2.0;
    g->SetPen(wxPen(m_cor, std::max(1, FromDIP(2))));
    g->SetBrush(*wxTRANSPARENT_BRUSH);
    wxGraphicsPath p = g->CreatePath();
    switch (m_icone) {
    case Icone::Lupa:
        p.AddCircle(cx - 2 * k, cy - 2 * k, 6 * k);
        p.MoveToPoint(cx + 2.5 * k, cy + 2.5 * k);
        p.AddLineToPoint(cx + 7 * k, cy + 7 * k);
        break;
    case Icone::Sino:
        p.MoveToPoint(cx - 8 * k, cy + 5 * k);
        p.AddLineToPoint(cx - 6 * k, cy + 2 * k);
        p.AddLineToPoint(cx - 6 * k, cy - 2 * k);
        p.AddCurveToPoint(cx - 6 * k, cy - 10 * k, cx + 6 * k, cy - 10 * k, cx + 6 * k, cy - 2 * k);
        p.AddLineToPoint(cx + 6 * k, cy + 2 * k);
        p.AddLineToPoint(cx + 8 * k, cy + 5 * k);
        p.CloseSubpath();
        p.MoveToPoint(cx - 2 * k, cy + 8 * k);
        p.AddLineToPoint(cx + 2 * k, cy + 8 * k);
        break;
    case Icone::Remoto:
        p.AddRoundedRectangle(cx - 9 * k, cy - 8 * k, 18 * k, 12 * k, 2 * k);
        p.MoveToPoint(cx - 4 * k, cy + 8 * k);
        p.AddLineToPoint(cx + 4 * k, cy + 8 * k);
        p.MoveToPoint(cx, cy + 4 * k);
        p.AddLineToPoint(cx, cy + 8 * k);
        p.MoveToPoint(cx - 3 * k, cy - 5 * k);
        p.AddLineToPoint(cx + 4 * k, cy - 2 * k);
        p.AddLineToPoint(cx + 1 * k, cy - 1 * k);
        p.AddLineToPoint(cx, cy + 2 * k);
        p.CloseSubpath();
        break;
    case Icone::Lua:
        p.MoveToPoint(cx + 6 * k, cy + 4 * k);
        p.AddCurveToPoint(cx - 3 * k, cy + 6 * k, cx - 7 * k, cy - 3 * k, cx - 1 * k, cy - 8 * k);
        p.AddCurveToPoint(cx - 12 * k, cy - 7 * k, cx - 10 * k, cy + 9 * k, cx, cy + 8 * k);
        p.AddCurveToPoint(cx + 3 * k, cy + 8 * k, cx + 5 * k, cy + 6 * k, cx + 6 * k, cy + 4 * k);
        break;
    default: break;
    }
    if (m_icone == Icone::Avatar) {
        if (m_avatar.IsOk())
            g->DrawBitmap(m_avatar, cx - m_avatar.GetWidth() / 2.0, cy - m_avatar.GetHeight() / 2.0, m_avatar.GetWidth(), m_avatar.GetHeight());
        g->SetPen(wxPen(FilunaCor::rosa(), std::max(1, FromDIP(2))));
        g->DrawEllipse(cx - 17 * k, cy - 17 * k, 34 * k, 34 * k);
        g->SetPen(wxPen(FilunaCor::barra(), 1));
        g->SetBrush(wxBrush(wxColour(34, 197, 94)));
        g->DrawEllipse(cx + 8 * k, cy + 8 * k, 10 * k, 10 * k);
    } else
        g->StrokePath(p);

    if (!m_texto.empty()) {
        g->SetFont(GetFont(), m_cor);
        double w = 0, h = 0;
        g->GetTextExtent(m_texto, &w, &h);
        g->DrawText(m_texto, cx - w / 2, cy - h / 2);
    }
    if (m_selo > 0) {
        const wxString n = m_selo > 9 ? wxString("9+") : wxString::Format("%d", m_selo);
        g->SetPen(wxPen(FilunaCor::barra(), 1));
        g->SetBrush(wxBrush(FilunaCor::rosa()));
        const double d = 16 * k;
        g->DrawEllipse(s.x - d - 1, 1, d, d);
        g->SetFont(Label::Body_10, *wxWHITE);
        double w = 0, h = 0;
        g->GetTextExtent(n, &w, &h);
        g->DrawText(n, s.x - 1 - d / 2 - w / 2, 1 + d / 2 - h / 2);
    }
}

wxWindow* filuna_barra_centro(wxWindow* parent) { return new Centro(parent); }
wxPanel*  filuna_barra_direita(wxWindow* parent) { return new Direita(parent); }

void filuna_barra_apertar(wxWindow* centro, wxWindow* direita, int nivel)
{
    if (auto* c = dynamic_cast<Centro*>(centro))
        c->apertar(nivel >= 3);
    if (auto* d = dynamic_cast<Direita*>(direita))
        d->apertar(nivel);
}

}} // namespace Slic3r::GUI
