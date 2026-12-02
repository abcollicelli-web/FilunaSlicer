#include "FilunaTrilho.hpp"

#include "FilunaBarra.hpp"
#include "FilunaIdioma.hpp"
#include "FilunaMensagens.hpp"
#include "FilunaPanel.hpp"
#include "FilunaSync.hpp"
#include "GUI_App.hpp"
#include "MainFrame.hpp"
#include "Notebook.hpp"
#include "Plater.hpp"

#include <algorithm>
#include <memory>
#include <vector>

#include <wx/dcbuffer.h>
#include <wx/graphics.h>
#include <wx/panel.h>
#include <wx/settings.h>
#include <wx/timer.h>

namespace Slic3r { namespace GUI {

namespace {

struct Item
{
    const char* icone;
    const char* nome;
    const char* aba;
    const char* secao;
};

const std::vector<Item>& itens()
{
    static const std::vector<Item> lista = {
        {"inicio", "Início", TAB_ID_HOME, ""},
        {"design", "Design", TAB_ID_DESIGN, ""},
        {"projeto", "Projeto", TAB_ID_PROJECT, ""},
        {"calibracao", "Calibração", TAB_ID_FILUNA_CALIB, ""},
        {"dispositivo", "Dispositivo", TAB_ID_FILUNA_DEVICE, ""},
        {"farm", "Farm", TAB_ID_FILUNA_FARM, ""},
        {"estoque", "Estoque", TAB_ID_FILUNA_SPACE, "estoque"},
        {"modelos", "Modelos 3D", TAB_ID_FILUNA_MODELOS, ""},
        {"makerworld", "MakerWorld", TAB_ID_FILUNA_MAKERWORLD, ""},
        {"parametricos", "Paramétricos", TAB_ID_FILUNA_PARAM, "parametricos"},
        {"ferramentas", "Ferramentas", TAB_ID_FILUNA_PARAM, "ferramentas"},
        {"loja", "Loja", TAB_ID_FILUNA_STORE, ""},
        {"novidades", "Novidades", "novidades", ""},
        {"conta", "Meu espaço", TAB_ID_FILUNA_SPACE, ""},
        {"ajustes", "Ajustes", "ajustes", ""},
    };
    return lista;
}

class Trilho : public wxPanel
{
public:
    explicit Trilho(wxWindow* parent) : wxPanel(), m_relogio(this)
    {
        m_noite = wxGetApp().dark_mode();
        SetBackgroundStyle(wxBG_STYLE_PAINT);
        Create(parent, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxBORDER_NONE);
        SetMinSize(wxSize(FromDIP(390), -1));
        Bind(wxEVT_PAINT, [this](wxPaintEvent&) { pintar(); });
        Bind(wxEVT_SIZE, [this](wxSizeEvent& e) { Refresh(); e.Skip(); });
        Bind(wxEVT_MOTION, [this](wxMouseEvent& e) { sobre(item_em(e.GetY())); });
        Bind(wxEVT_LEAVE_WINDOW, [this](wxMouseEvent&) { sobre(-1); });
        Bind(wxEVT_LEFT_UP, [this](wxMouseEvent& e) { clicar(item_em(e.GetY())); });
        // a tela também muda por atalhos e botões fora do menu; o tema muda pelas Preferências
        Bind(wxEVT_TIMER, [this](wxTimerEvent&) { conferir(); });
        m_relogio.Start(500);
    }

    void tela(const std::string& aba)
    {
        medir();
        const bool mostrar = aba != TAB_ID_DESIGN && aba != TAB_ID_PREPARE && aba != TAB_ID_PREVIEW;
        if (aba != m_aba) {
            m_aba = aba;
            // abas divididas por dois itens (Estoque/Meu espaço, Paramétricos/Ferramentas): vale o último clicado
            if (m_escolhido < 0 || itens()[m_escolhido].aba != aba) {
                m_escolhido = -1;
                for (size_t i = 0; i < itens().size(); ++i)
                    if (aba == itens()[i].aba) {
                        m_escolhido = int(i);
                        if (aba != TAB_ID_FILUNA_SPACE || std::string(itens()[i].secao).empty())
                            break;
                    }
            }
            Refresh();
        }
        if (IsShown() != mostrar) {
            Show(mostrar);
            if (GetParent() != nullptr)
                GetParent()->Layout();
        }
    }

private:
    int item_em(int y) const { return filuna_menu_item_em(this, y, GetClientSize().y, int(itens().size())); }
    void sobre(int i)
    {
        SetCursor(wxCursor(i >= 0 ? wxCURSOR_HAND : wxCURSOR_ARROW));
        if (i != m_sobre) {
            m_sobre = i;
            Refresh();
        }
    }
    void clicar(int i)
    {
        if (i < 0)
            return;
        const Item        item = itens()[i];
        const std::string aba = item.aba, secao = item.secao;
        if (aba != "novidades" && aba != "ajustes") {
            m_escolhido = i;
            Refresh();
        }
        wxGetApp().CallAfter([aba, secao] {
            if (aba == "ajustes")
                wxGetApp().open_preferences();
            else if (aba == TAB_ID_HOME || aba == TAB_ID_DESIGN) {
                if (wxGetApp().mainframe != nullptr)
                    wxGetApp().mainframe->select_tab(wxString::FromUTF8(aba));
            } else
                FilunaPanel::open_tab(aba, secao.empty() && aba == TAB_ID_FILUNA_SPACE ? std::string("visao") : secao);
        });
    }
    void conferir()
    {
        MainFrame* frame = wxGetApp().mainframe;
        if (frame != nullptr && frame->m_tabpanel != nullptr)
            tela(frame->m_tabpanel->GetSelectedPageName().ToStdString());
        const FilunaSync::Estado e      = FilunaSync::instancia().estado();
        const bool               online = e.ligado && e.ultimo_erro.empty();
        const bool               noite  = wxGetApp().dark_mode();
        medir();
        if (noite != m_noite) {
            m_noite = noite;
            Refresh();
            if (frame != nullptr)
                frame->filuna_aplicar_tema();
        }
        if (online != m_online) {
            m_online = online;
            Refresh();
        }
    }

    void pintar()
    {
        wxAutoBufferedPaintDC       dc(this);
        std::vector<FilunaItemMenu> linhas;
        for (const Item& i : itens())
            linhas.push_back({i.icone, Filuna::trw(i.nome), std::string(i.icone) == "conta" ? FilunaMensagens::total_nao_lidas() : 0});
        filuna_desenhar_menu(this, dc, GetClientSize(), linhas, m_escolhido, m_sobre, m_online,
                             Filuna::trw(m_online ? "Farm Online" : "Farm sem conexão"),
                             Filuna::trw(m_online ? "Sincronizado" : "Sem sincronizar"));
    }
    // A mesma largura da coluna da Preparação, para a troca de tela não mudar o tamanho do menu.
    void medir()
    {
        int largura = 0;
        if (wxGetApp().plater() != nullptr)
            largura = wxGetApp().sidebar().ToDIP(wxGetApp().sidebar().GetSize()).GetWidth();
        if (largura < 280 || largura > 560)
            largura = m_largura;
        if (largura == m_largura && GetMinSize().x == FromDIP(largura))
            return;
        m_largura = largura;
        SetMinSize(wxSize(FromDIP(largura), -1));
        if (GetParent() != nullptr)
            GetParent()->Layout();
        Refresh();
    }

    wxTimer     m_relogio;
    std::string m_aba;
    int         m_escolhido{0};
    int         m_sobre{-1};
    bool        m_online{false};
    bool        m_noite{false};
    int         m_largura{390};
};

} // namespace

wxWindow* filuna_trilho(wxWindow* parent) { return new Trilho(parent); }

void filuna_trilho_tela(wxWindow* trilho, const std::string& aba)
{
    if (auto* t = dynamic_cast<Trilho*>(trilho))
        t->tela(aba);
}

}} // namespace Slic3r::GUI
