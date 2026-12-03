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
#include "wxExtensions.hpp"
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

namespace FilunaCor {
bool noite() { return wxGetApp().dark_mode(); }
} // namespace FilunaCor

wxBitmap filuna_icone(wxWindow* win, const std::string& nome, int altura) { return create_scaled_bitmap(nome, win, altura); }

wxBitmap filuna_imagem(wxWindow* win, const std::string& nome, int altura)
{
    wxImage        img;
    const wxString caminho = wxString::FromUTF8(
        (boost::filesystem::path(Slic3r::resources_dir()) / "images" / (nome + ".png")).string());
    if (!img.LoadFile(caminho, wxBITMAP_TYPE_PNG) || img.GetHeight() <= 0)
        return wxNullBitmap;
    const int h = win->FromDIP(altura);
    img.Rescale(std::max(1, img.GetWidth() * h / img.GetHeight()), h, wxIMAGE_QUALITY_HIGH);
    return wxBitmap(img);
}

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

struct Opcao
{
    wxString              texto;
    std::function<void()> acao;
};

void abrir_opcoes(wxWindow* dono, const wxString& cabecalho, const std::vector<Opcao>& opcoes)
{
    auto* caixa = new Caixinha(dono);
    auto* coluna = new wxBoxSizer(wxVERTICAL);
    auto* titulo = new wxStaticText(caixa, wxID_ANY, cabecalho);
    titulo->SetFont(Label::Head_14);
    titulo->SetForegroundColour(FilunaCor::texto());
    coluna->Add(titulo, 0, wxALL, caixa->FromDIP(12));
    for (const Opcao& o : opcoes) {
        auto* b = new FilunaBotaoBarra(caixa, FilunaBotaoBarra::Icone::Nenhum, o.texto, wxEmptyString);
        b->definir_cores(FilunaCor::grupo(), FilunaCor::borda(), FilunaCor::texto());
        b->SetMinSize(caixa->FromDIP(wxSize(320, 46)));
        const std::function<void()> acao = o.acao;
        b->ao_clicar([caixa, acao] {
            caixa->Dismiss();
            wxPendingDelete.Append(caixa);
            wxGetApp().CallAfter(acao);
        });
        coluna->Add(b, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, caixa->FromDIP(8));
    }
    caixa->SetSizerAndFit(coluna);
    caixa->abrir_sob(dono);
}

void abrir_ajuda(wxWindow* dono)
{
    auto rotulo = [](const char* nome, const char* sobre) { return Filuna::trw(nome) + u("  ·  ") + Filuna::trw(sobre); };
    abrir_opcoes(dono, Filuna::trw("Como a Filuna pode ajudar?"),
                 {{rotulo("Conversar com o suporte", "equipe Filuna"), &abrir_suporte},
                  {rotulo("Ajuda da IA", "resposta na hora"), &abrir_ajuda_ia}});
}

// Um sino só para os avisos: as mensagens da conta e as novidades do programa.
void abrir_notificacoes(wxWindow* dono)
{
    wxString  mensagens = wxString::FromUTF8(FilunaMensagens::rotulo_menu());
    const int novas     = FilunaMensagens::total_nao_lidas();
    if (novas > 0)
        mensagens += wxString::Format("  (%d)", novas);
    abrir_opcoes(dono, Filuna::trw("Notificações"),
                 {{mensagens, [] { FilunaMensagens::abrir_caixa(); }}, {Filuna::trw("Novidades"), [] { ir_para("novidades"); }}});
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
        m_conta     = new FilunaBotaoBarra(this, FilunaBotaoBarra::Icone::Conexao, wxEmptyString, Filuna::trw("Meu espaço"));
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
    void tema()
    {
        SetBackgroundColour(FilunaCor::barra());
        Refresh();
        for (wxWindow* w : GetChildren())
            w->Refresh();
    }

private:
    void atualizar()
    {
        const FilunaSync::Estado e  = FilunaSync::instancia().estado();
        const bool               ok = e.ligado && e.ultimo_erro.empty();
        m_conta->definir_ligado(ok);
        m_conta->definir_texto(m_curto ? wxString() : Filuna::trw(ok ? "Filuna conectado" : "Filuna desconectado"));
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
        m_sino      = new FilunaBotaoBarra(this, FilunaBotaoBarra::Icone::Sino, wxEmptyString, Filuna::trw("Notificações"));
        m_sino->ao_clicar([this] { abrir_notificacoes(m_sino); });
        auto* filuna = new FilunaBotaoBarra(this, FilunaBotaoBarra::Icone::Avatar, wxEmptyString, Filuna::trw("Falar com a Filuna"));
        filuna->ao_clicar([filuna] { abrir_ajuda(filuna); });
        auto* remoto = new FilunaBotaoBarra(this, FilunaBotaoBarra::Icone::Remoto, wxEmptyString, Filuna::trw("Suporte remoto"));
        remoto->ao_clicar([] { abrir_suporte_remoto(); });
        m_tema = new FilunaBotaoBarra(this, FilunaBotaoBarra::Icone::Lua, wxEmptyString, Filuna::trw("Tema claro ou escuro"));
        m_tema->ao_clicar([] { wxGetApp().CallAfter([] { alternar_tema(); }); });
        m_ajustes = new FilunaBotaoBarra(this, FilunaBotaoBarra::Icone::Engrenagem, wxEmptyString, Filuna::trw("Ajustes"));
        m_ajustes->ao_clicar([] { wxGetApp().CallAfter([] { wxGetApp().open_preferences(); }); });
        m_hora = new wxStaticText(this, wxID_ANY, wxDateTime::Now().Format("%H:%M"));
        m_hora->SetFont(filuna_fonte(this, 14));
        m_hora->SetForegroundColour(FilunaCor::texto());
        m_conta = new FilunaBotaoBarra(this, FilunaBotaoBarra::Icone::Nenhum, Filuna::trw("Entrar"), Filuna::trw("Meu espaço"));
        m_conta->ao_clicar([] { ir_para(TAB_ID_FILUNA_SPACE); });
        por(m_sino);
        por(filuna);
        por(remoto);
        por(m_tema);
        por(m_ajustes);
        m_antes_hora = filuna_divisor(this);
        por(m_antes_hora);
        por(m_hora);
        por(filuna_divisor(this));
        por(m_conta);
        SetSizer(linha);
        Bind(wxEVT_TIMER, [this](wxTimerEvent&) { atualizar(); });
        m_relogio.Start(3000);
        atualizar();
    }

    void tema()
    {
        SetBackgroundColour(FilunaCor::barra());
        m_hora->SetForegroundColour(FilunaCor::texto());
        m_hora->SetBackgroundColour(FilunaCor::barra());
        Refresh();
        for (wxWindow* w : GetChildren())
            w->Refresh();
    }

    void apertar(int nivel)
    {
        m_nivel = nivel;
        m_hora->Show(nivel < 1);
        m_antes_hora->Show(nivel < 1);
        m_tema->Show(nivel < 4);
        m_ajustes->Show(nivel < 4); // as Preferências continuam no menu do logo
        mostrar_conta();
        Layout();
    }

private:
    void mostrar_conta()
    {
        m_conta->definir_icone(m_token.empty() || m_nivel >= 2 ? FilunaBotaoBarra::Icone::Nenhum : FilunaBotaoBarra::Icone::Conta);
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
    FilunaBotaoBarra*     m_ajustes{nullptr};
    FilunaBotaoBarra*     m_conta{nullptr};
    wxStaticText*         m_hora{nullptr};
    wxWindow*             m_antes_hora{nullptr};
    wxTimer               m_relogio;
    std::string           m_token;
    wxString              m_nome;
    long                  m_perguntou{0};
    int                   m_nivel{0};
    std::shared_ptr<bool> m_vivo{std::make_shared<bool>(true)};
};

} // namespace

wxWindow* filuna_barra_centro(wxWindow* parent) { return new Centro(parent); }
wxPanel*  filuna_barra_direita(wxWindow* parent) { return new Direita(parent); }

void filuna_barra_apertar(wxWindow* centro, wxWindow* direita, int nivel)
{
    if (auto* c = dynamic_cast<Centro*>(centro))
        c->apertar(nivel >= 3);
    if (auto* d = dynamic_cast<Direita*>(direita))
        d->apertar(nivel);
}

void filuna_barra_tema(wxWindow* centro, wxWindow* direita)
{
    if (auto* c = dynamic_cast<Centro*>(centro))
        c->tema();
    if (auto* d = dynamic_cast<Direita*>(direita))
        d->tema();
}

}} // namespace Slic3r::GUI
