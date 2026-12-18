#include "FilunaBarra.hpp"
#include "FilunaAdmin.hpp"
#include "FilunaAutoajuda.hpp"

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
#include <map>
#include <mutex>
#include <functional>
#include <cmath>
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
#include <wx/mstream.h>
#include <wx/popupwin.h>
#include <wx/sizer.h>
#include <wx/stattext.h>
#include <wx/textctrl.h>
#include <wx/time.h>
#include <wx/timer.h>
#include <wx/utils.h>
#include <wx/weakref.h>
#include <wx/frame.h>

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

// Chat flutuante da Filuna (pedido do dono, 09/12/2026, prévia aprovada): clicar na Filuna abre direto a conversa, sem
// a escolha "falar com a equipe" — quem aciona a equipe é a IA, quando precisa. Uma janela só, que flutua sobre o
// programa no canto de baixo à direita; fechar só esconde (a conversa fica).
class ChatFlutuante : public wxFrame
{
public:
    explicit ChatFlutuante(wxWindow* dono)
        : wxFrame(dono, wxID_ANY, "Filuna", wxDefaultPosition, wxDefaultSize,
                  wxFRAME_FLOAT_ON_PARENT | wxFRAME_NO_TASKBAR | wxRESIZE_BORDER | wxBORDER_SIMPLE)
    {
        SetBackgroundColour(*wxWHITE);
        auto* s = new wxBoxSizer(wxVERTICAL);
        s->Add(new FilunaPanel(this, "chat.html"), 1, wxEXPAND);
        SetSizer(s);
        SetMinSize(FromDIP(wxSize(340, 420)));
        SetSize(FromDIP(wxSize(400, 580)));
        Bind(wxEVT_CLOSE_WINDOW, [this](wxCloseEvent& e) {
            if (e.CanVeto()) {
                e.Veto();
                Hide();
            } else
                e.Skip();
        });
    }
    void mostrar_no_canto()
    {
        if (wxWindow* p = GetParent()) {
            const wxRect r = p->GetScreenRect();
            const wxSize t = GetSize();
            const int    m = FromDIP(18);
            SetPosition(wxPoint(std::max(r.x, r.GetRight() - t.x - m), std::max(r.y, r.GetBottom() - t.y - m)));
        }
        Show();
        Raise();
    }
};

wxWeakRef<ChatFlutuante> g_chat;

void abrir_ajuda(wxWindow*)
{
    if (janela() == nullptr)
        return;
    if (g_chat && g_chat->IsShown()) {
        g_chat->Hide();
        return;
    }
    const bool novo = !g_chat;
    if (novo)
        g_chat = new ChatFlutuante(janela());
    if (novo || !g_chat->IsShown())
        g_chat->mostrar_no_canto();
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

// Busca da barra (pedido do dono, 09/12/2026: "porta alho" não achava nada, só procurava nome de tela): acha também os
// paramétricos, as ferramentas e os modelos 3D do catálogo e abre direto; telas continuam no fim da lista.
struct ItemBusca
{
    std::string tipo; // "parametrico", "ferramenta", "modelo", "tela", "procurar"
    std::string id;   // id do recurso, slug do modelo, aba da tela ou o termo procurado
    wxString    nome;
    wxString    alvo; // texto sem acento onde a busca procura
};

wxString sem_acento(const wxString& t)
{
    static const wxString com = wxString::FromUTF8("áàâãäéèêëíìîïóòôõöúùûüçñÁÀÂÃÄÉÈÊËÍÌÎÏÓÒÔÕÖÚÙÛÜÇÑ");
    static const wxString sem = "aaaaaeeeeiiiiooooouuuucnAAAAAEEEEIIIIOOOOOUUUUCN";
    wxString r = t;
    for (size_t k = 0; k < com.size(); ++k)
        r.Replace(com[k], sem[k]);
    return r.Lower();
}

std::mutex&             trava_catalogo() { static std::mutex m; return m; }
std::vector<ItemBusca>& catalogo_busca() { static std::vector<ItemBusca> v; return v; }

// Uma leitura por abertura do programa (e de novo se a conta mudar): recursos da conta e modelos 3D do site.
void carregar_catalogo(std::function<void()> pronto)
{
    static std::string lido_com = "-";
    AppConfig*        cfg   = wxGetApp().app_config;
    const std::string token = cfg != nullptr ? cfg->get("filuna_token") : std::string();
    if (lido_com == token)
        return;
    lido_com              = token;
    const std::string base = filuna_site_base();
    std::thread([base, token, pronto] {
        std::vector<ItemBusca> l;
        auto ler = [&](const std::string& rota, bool com_token, auto&& cada) {
            Http http = Http::get(base + rota);
            http.tls_verify(true);
            http.timeout_connect(8);
            http.timeout_max(25);
            if (com_token)
                http.header("Authorization", "Bearer " + token);
            http.on_complete([&](std::string corpo, unsigned status) {
                    const auto doc = nlohmann::json::parse(corpo, nullptr, false);
                    if (status == 200 && doc.is_object())
                        cada(doc);
                })
                .on_error([](std::string, std::string, unsigned) {})
                .perform_sync();
        };
        auto txt = [](const nlohmann::json& j, const char* k) { return j.contains(k) && j[k].is_string() ? j[k].get<std::string>() : std::string(); };
        if (!token.empty())
            ler("/api/slicer/v1/recursos", true, [&](const nlohmann::json& doc) {
                if (doc.contains("itens") && doc["itens"].is_array())
                    for (const auto& i : doc["itens"]) {
                        const std::string tipo = txt(i, "tipo") == "ferramenta" ? "ferramenta" : "parametrico";
                        const wxString nome = wxString::FromUTF8(txt(i, "nome"));
                        l.push_back({tipo, txt(i, "id"), nome,
                                     sem_acento(nome + " " + wxString::FromUTF8(txt(i, "categoria") + " " + txt(i, "descricao") + " " + txt(i, "id")))});
                    }
            });
        ler("/api/slicer/v1/modelos3d", false, [&](const nlohmann::json& doc) {
            if (doc.contains("modelos") && doc["modelos"].is_array())
                for (const auto& m : doc["modelos"]) {
                    const wxString nome = wxString::FromUTF8(txt(m, "titulo"));
                    l.push_back({"modelo", txt(m, "slug"), nome, sem_acento(nome + " " + wxString::FromUTF8(txt(m, "categoria") + " " + txt(m, "slug")))});
                }
        });
        {
            std::lock_guard<std::mutex> g(trava_catalogo());
            catalogo_busca() = std::move(l);
        }
        wxGetApp().CallAfter(pronto);
    }).detach();
}

void abrir_busca(wxWindow* dono)
{
    static const std::vector<std::pair<const char*, const char*>> telas = {
        {"Início", TAB_ID_HOME}, {"Design", TAB_ID_DESIGN}, {"Preparar", TAB_ID_PREPARE}, {"Visualizar", TAB_ID_PREVIEW},
        {"Dispositivo", TAB_ID_FILUNA_DEVICE}, {"Projeto", TAB_ID_PROJECT}, {"Calibração", TAB_ID_FILUNA_CALIB},
        {"Meu espaço", TAB_ID_FILUNA_SPACE}, {"Farm", TAB_ID_FILUNA_FARM}, {"Paramétricos e ferramentas", TAB_ID_FILUNA_PARAM},
        {"Modelos 3D", TAB_ID_FILUNA_MODELOS}, {"Biblioteca 3D", TAB_ID_FILUNA_MAKERWORLD}, {"Minha loja", TAB_ID_FILUNA_STORE},
        {"Novidades", "novidades"}};
    auto* caixa  = new Caixinha(dono);
    auto* coluna = new wxBoxSizer(wxVERTICAL);
    auto* campo  = new wxTextCtrl(caixa, wxID_ANY, wxEmptyString, wxDefaultPosition, caixa->FromDIP(wxSize(420, -1)),
                                  wxTE_PROCESS_ENTER);
    campo->SetHint(Filuna::trw("Buscar modelo, paramétrico, ferramenta ou tela"));
    auto* lista = new wxListBox(caixa, wxID_ANY, wxDefaultPosition, caixa->FromDIP(wxSize(420, 300)));
    lista->SetBackgroundColour(FilunaCor::caixa());
    lista->SetForegroundColour(FilunaCor::texto());
    auto achadas = std::make_shared<std::vector<ItemBusca>>();
    auto filtrar = [campo, lista, achadas] {
        const wxString         q = sem_acento(campo->GetValue().Trim().Trim(false));
        const wxArrayString    palavras = wxSplit(q, ' ');
        auto bate = [&](const wxString& alvo) {
            for (const wxString& p : palavras)
                if (!p.empty() && !alvo.Contains(p.length() > 4 ? p.Left(p.length() - 1) : p))
                    return false;
            return true;
        };
        lista->Clear();
        achadas->clear();
        if (!q.empty()) {
            std::lock_guard<std::mutex> g(trava_catalogo());
            static const std::map<std::string, const char*> rotulo = {{"parametrico", "Paramétrico"}, {"ferramenta", "Ferramenta"}, {"modelo", "Modelo 3D"}};
            for (const ItemBusca& i : catalogo_busca())
                if (achadas->size() < 12 && bate(i.alvo)) {
                    achadas->push_back(i);
                    lista->Append(Filuna::trw(rotulo.at(i.tipo)) + wxString::FromUTF8("  ·  ") + i.nome);
                }
        }
        for (const auto& t : telas) {
            const wxString nome = Filuna::trw(t.first);
            if (q.empty() || bate(sem_acento(nome))) {
                achadas->push_back({"tela", t.second, nome, wxString()});
                lista->Append(Filuna::trw("Tela") + wxString::FromUTF8("  ·  ") + nome);
            }
        }
        if (!q.empty()) {
            const wxString termo = campo->GetValue().Trim().Trim(false);
            achadas->push_back({"procurar", std::string(termo.ToUTF8()), termo, wxString()});
            lista->Append(wxString::Format(Filuna::trw("Procurar \"%s\" em Paramétricos e ferramentas"), termo));
            achadas->push_back({"procurar_modelo", std::string(termo.ToUTF8()), termo, wxString()});
            lista->Append(wxString::Format(Filuna::trw("Procurar \"%s\" em Modelos 3D"), termo));
        }
        if (!achadas->empty())
            lista->SetSelection(0);
    };
    auto escolher = [caixa, lista, achadas] {
        const int i = lista->GetSelection();
        if (i < 0 || i >= int(achadas->size()))
            return;
        const ItemBusca it = (*achadas)[i];
        caixa->Dismiss();
        wxPendingDelete.Append(caixa);
        wxGetApp().CallAfter([it] {
            if (janela() == nullptr)
                return;
            if (it.tipo == "tela")
                ir_para(it.id);
            else if (it.tipo == "modelo")
                FilunaPanel::open_tab(TAB_ID_FILUNA_MODELOS, "modelo:" + it.id);
            else if (it.tipo == "parametrico" || it.tipo == "ferramenta")
                FilunaPanel::open_tab(TAB_ID_FILUNA_PARAM, "abrir:" + it.id);
            else if (it.tipo == "procurar")
                FilunaPanel::open_tab(TAB_ID_FILUNA_PARAM, "busca:" + it.id);
            else if (it.tipo == "procurar_modelo")
                FilunaPanel::open_tab(TAB_ID_FILUNA_MODELOS, "busca:" + it.id);
        });
    };
    campo->Bind(wxEVT_TEXT, [filtrar](wxCommandEvent&) { filtrar(); });
    campo->Bind(wxEVT_TEXT_ENTER, [escolher](wxCommandEvent&) { escolher(); });
    campo->Bind(wxEVT_KEY_DOWN, [lista](wxKeyEvent& e) { // setas descem e sobem na lista sem sair do campo
        const int n = int(lista->GetCount()), i = lista->GetSelection();
        if (e.GetKeyCode() == WXK_DOWN && n > 0)
            lista->SetSelection(std::min(n - 1, i + 1));
        else if (e.GetKeyCode() == WXK_UP && n > 0)
            lista->SetSelection(std::max(0, i - 1));
        else
            e.Skip();
    });
    lista->Bind(wxEVT_LISTBOX, [escolher](wxCommandEvent&) { escolher(); });
    coluna->Add(campo, 0, wxEXPAND | wxALL, caixa->FromDIP(8));
    coluna->Add(lista, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, caixa->FromDIP(8));
    caixa->SetSizerAndFit(coluna);
    filtrar();
    caixa->abrir_sob(dono);
    campo->SetFocus();
    wxWeakRef<wxTextCtrl> vivo(campo);
    carregar_catalogo([vivo, filtrar] { if (vivo) filtrar(); });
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
        // Filuna — Autoajuda: com ela ligada, a dica vira o cartão que explica o botão; desligada, nada muda.
        FilunaAutoajuda::ligar_dica(m_conta, "botao:estado_conta");
        FilunaAutoajuda::ligar_dica(lupa, "botao:buscar");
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

// Foto quadrada e redonda (canal alfa), a partir dos bytes da imagem do Google; vazia se não abrir.
wxImage foto_redonda(const std::string& bytes)
{
    wxMemoryInputStream in(bytes.data(), bytes.size());
    wxImage             img;
    if (!img.LoadFile(in, wxBITMAP_TYPE_ANY) || !img.IsOk())
        return wxImage();
    const int l = std::min(img.GetWidth(), img.GetHeight());
    img         = img.GetSubImage(wxRect((img.GetWidth() - l) / 2, (img.GetHeight() - l) / 2, l, l)).Scale(128, 128, wxIMAGE_QUALITY_HIGH);
    if (!img.HasAlpha())
        img.InitAlpha();
    for (int y = 0; y < 128; ++y)
        for (int x = 0; x < 128; ++x) {
            const double d = std::hypot(x + 0.5 - 64.0, y + 0.5 - 64.0);
            img.SetAlpha(x, y, d >= 64.0 ? 0 : d > 63.0 ? (unsigned char) (255 * (64.0 - d)) : img.GetAlpha(x, y));
        }
    return img;
}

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
        // Terminal do servidor: só aparece quando a conta é a do dono (o site diz em /conta; pedido de 10/12/2026)
        m_servidor = new FilunaBotaoBarra(this, FilunaBotaoBarra::Icone::Servidor, wxEmptyString, Filuna::trw("Terminal do servidor"));
        m_servidor->ao_clicar([] { ir_para(TAB_ID_FILUNA_SERVIDOR); });
        m_servidor->Hide();
        // Filuna Slicer Admin (item 6): botão só na instalação do administrador; na versão da loja nem é criado.
        if (FilunaAdmin::instalacao_admin()) {
            m_admin = new FilunaBotaoBarra(this, FilunaBotaoBarra::Icone::Nenhum, Filuna::trw("Admin"), Filuna::trw("Filuna Slicer Admin"));
            m_admin->ao_clicar([] { ir_para(TAB_ID_FILUNA_ADMIN); });
        }
        m_hora = new wxStaticText(this, wxID_ANY, wxDateTime::Now().Format("%H:%M"));
        m_hora->SetFont(filuna_fonte(this, 14));
        m_hora->SetForegroundColour(FilunaCor::texto());
        m_conta = new FilunaBotaoBarra(this, FilunaBotaoBarra::Icone::Nenhum, Filuna::trw("Entrar"), Filuna::trw("Meu espaço"));
        m_conta->ao_clicar([] { ir_para(TAB_ID_FILUNA_SPACE); });
        // Filuna — Autoajuda: com ela ligada, a dica vira o cartão que explica o botão; desligada, nada muda.
        FilunaAutoajuda::ligar_dica(m_sino, "botao:notificacoes");
        FilunaAutoajuda::ligar_dica(filuna, "botao:falar_com_filuna");
        FilunaAutoajuda::ligar_dica(remoto, "botao:suporte_remoto");
        FilunaAutoajuda::ligar_dica(m_tema, "botao:tema");
        FilunaAutoajuda::ligar_dica(m_ajustes, "botao:ajustes");
        FilunaAutoajuda::ligar_dica(m_conta, "botao:conta");
        // Botões do dono: só existem (ou só aparecem) na conta ou na instalação do dono
        FilunaAutoajuda::ligar_dica(m_servidor, "botao:servidor");
        if (m_admin != nullptr)
            FilunaAutoajuda::ligar_dica(m_admin, "botao:admin");
        por(m_sino);
        por(filuna);
        por(remoto);
        por(m_tema);
        por(m_ajustes);
        por(m_servidor);
        if (m_admin != nullptr)
            por(m_admin);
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
            // com o site fora do ar a consulta da conta falha: vale o que ficou guardado para esta mesma conta
            const bool dono_antes = !token.empty() && cfg->get("filuna_servidor_dono") == std::to_string(std::hash<std::string>{}(token));
            if (m_servidor->IsShown() != dono_antes) {
                m_servidor->Show(dono_antes);
                medir_de_novo(this);
            }
            m_conta->definir_foto(wxImage());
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
            std::string nome, foto_url, foto;
            bool        dono = false;
            Http        http = Http::get(base + "/api/slicer/v1/conta");
            http.tls_verify(true);
            http.timeout_connect(8);
            http.timeout_max(20);
            http.header("Authorization", "Bearer " + token)
                .on_complete([&](std::string corpo, unsigned status) {
                    const auto doc = nlohmann::json::parse(corpo, nullptr, false);
                    if (status == 200 && doc.is_object()) {
                        if (doc.contains("nome") && doc["nome"].is_string())
                            nome = doc["nome"].get<std::string>();
                        if (doc.contains("foto") && doc["foto"].is_string())
                            foto_url = doc["foto"].get<std::string>();
                        dono = doc.contains("dono") && doc["dono"].is_boolean() && doc["dono"].get<bool>();
                    }
                })
                .on_error([](std::string, std::string, unsigned) {})
                .perform_sync();
            // foto da conta Google (pedido do dono, 09/12/2026): só https e no máximo 2 MB
            if (foto_url.rfind("https://", 0) == 0) {
                Http img = Http::get(foto_url);
                img.tls_verify(true);
                img.timeout_connect(8);
                img.timeout_max(20);
                img.on_complete([&](std::string corpo, unsigned status) {
                        if (status == 200 && corpo.size() < 2u * 1024u * 1024u)
                            foto = std::move(corpo);
                    })
                    .on_error([](std::string, std::string, unsigned) {})
                    .perform_sync();
            }
            wxGetApp().CallAfter([nome, foto, token, vivo, self, dono] {
                if (vivo.expired() || nome.empty() || self->m_token != token)
                    return;
                self->m_nome = wxString::FromUTF8(nome);
                self->m_servidor->Show(dono);
                if (AppConfig* c = wxGetApp().app_config)
                    c->set("filuna_servidor_dono", dono ? std::to_string(std::hash<std::string>{}(token)) : std::string());
                if (!foto.empty())
                    self->m_conta->definir_foto(foto_redonda(foto));
                self->mostrar_conta();
                medir_de_novo(self);
            });
        }).detach();
    }

    FilunaBotaoBarra*     m_sino{nullptr};
    FilunaBotaoBarra*     m_tema{nullptr};
    FilunaBotaoBarra*     m_ajustes{nullptr};
    FilunaBotaoBarra*     m_servidor{nullptr};
    FilunaBotaoBarra*     m_admin{nullptr}; // Filuna Slicer Admin (item 6)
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
