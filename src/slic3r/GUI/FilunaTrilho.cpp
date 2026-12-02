#include "FilunaTrilho.hpp"

#include "FilunaBarra.hpp"
#include "FilunaIdioma.hpp"
#include "FilunaMensagens.hpp"
#include "FilunaPanel.hpp"
#include "FilunaSync.hpp"
#include "GUI_App.hpp"
#include "MainFrame.hpp"
#include "Notebook.hpp"
#include "Widgets/Label.hpp"
#include "wxExtensions.hpp"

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
        SetBackgroundStyle(wxBG_STYLE_PAINT);
        Create(parent, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxBORDER_NONE);
        SetMinSize(wxSize(FromDIP(216), -1));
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
    int altura_item() const
    {
        const int cabe = (GetClientSize().y - FromDIP(24) - FromDIP(76)) / int(itens().size());
        return std::max(FromDIP(30), std::min(FromDIP(46), cabe));
    }
    int item_em(int y) const
    {
        const int i = (y - FromDIP(12)) / altura_item();
        return y >= FromDIP(12) && i < int(itens().size()) ? i : -1;
    }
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
        if (online != m_online || noite != m_noite) {
            m_online = online;
            m_noite  = noite;
            Refresh();
        }
    }

    void pintar()
    {
        wxAutoBufferedPaintDC dc(this);
        const bool     noite = wxGetApp().dark_mode();
        const wxColour fundo = noite ? FilunaCor::barra() : wxColour(255, 255, 255);
        const wxColour borda = noite ? FilunaCor::borda() : wxColour(228, 231, 240);
        const wxColour texto = noite ? FilunaCor::texto() : wxColour(20, 26, 43);
        const wxColour sub   = noite ? FilunaCor::apagado() : wxColour(100, 112, 137);
        dc.SetBackground(wxBrush(fundo));
        dc.Clear();
        std::unique_ptr<wxGraphicsContext> g(wxGraphicsContext::Create(dc));
        if (!g)
            return;
        const wxSize s = GetClientSize();
        const double k = FromDIP(100) / 100.0;
        const int    h = altura_item();
        for (size_t i = 0; i < itens().size(); ++i) {
            const double y        = FromDIP(12) + double(i) * h;
            const bool   marcado  = int(i) == m_escolhido;
            wxColour     cor      = texto;
            if (marcado || int(i) == m_sobre) {
                g->SetPen(*wxTRANSPARENT_PEN);
                g->SetBrush(wxBrush(marcado ? (noite ? wxColour(27, 36, 64) : wxColour(238, 240, 255))
                                            : (noite ? FilunaCor::grupo() : wxColour(241, 243, 249))));
                g->DrawRoundedRectangle(10 * k, y + 1, s.x - 20 * k, h - 2, 12 * k);
                if (marcado)
                    cor = noite ? wxColour(199, 208, 255) : wxColour(67, 56, 202);
            }
            const wxBitmap icone = create_scaled_bitmap(std::string("filuna_trilho_") + itens()[i].icone + (noite ? "" : "_dia"), this, 22);
            if (icone.IsOk())
                g->DrawBitmap(icone, 22 * k, y + (h - icone.GetHeight()) / 2.0, icone.GetWidth(), icone.GetHeight());
            g->SetFont(Label::Head_14, cor);
            const wxString nome = Filuna::trw(itens()[i].nome);
            double         w = 0, a = 0;
            g->GetTextExtent(nome, &w, &a);
            g->DrawText(nome, 58 * k, y + (h - a) / 2.0);
            const int selo = std::string(itens()[i].icone) == "conta" ? FilunaMensagens::total_nao_lidas() : 0;
            if (selo > 0) {
                const wxString n = selo > 9 ? wxString("9+") : wxString::Format("%d", selo);
                g->SetPen(*wxTRANSPARENT_PEN);
                g->SetBrush(wxBrush(FilunaCor::rosa()));
                const double d = 20 * k;
                g->DrawEllipse(s.x - 22 * k - d, y + (h - d) / 2.0, d, d);
                g->SetFont(Label::Body_11, *wxWHITE);
                g->GetTextExtent(n, &w, &a);
                g->DrawText(n, s.x - 22 * k - d / 2 - w / 2, y + (h - a) / 2.0);
            }
        }
        // quadro do pé: estado da ligação com o site (Farm e sincronização)
        const double topo = s.y - 70 * k;
        if (topo > FromDIP(12) + double(itens().size()) * h) {
            g->SetPen(wxPen(borda, 1));
            g->SetBrush(wxBrush(noite ? FilunaCor::caixa() : wxColour(247, 248, 252)));
            g->DrawRoundedRectangle(12 * k, topo, s.x - 24 * k, 58 * k, 14 * k);
            g->SetFont(Label::Head_14, texto);
            g->DrawText(Filuna::trw(m_online ? "Farm Online" : "Farm sem conexão"), 26 * k, topo + 9 * k);
            g->SetPen(*wxTRANSPARENT_PEN);
            g->SetBrush(wxBrush(m_online ? wxColour(34, 197, 94) : wxColour(239, 68, 68)));
            g->DrawEllipse(26 * k, topo + 37 * k, 9 * k, 9 * k);
            g->SetFont(Label::Body_12, sub);
            g->DrawText(Filuna::trw(m_online ? "Sincronizado" : "Sem sincronizar"), 42 * k, topo + 33 * k);
        }
        g->SetPen(wxPen(borda, 1));
        g->StrokeLine(s.x - 1, 0, s.x - 1, s.y);
    }

    wxTimer     m_relogio;
    std::string m_aba;
    int         m_escolhido{0};
    int         m_sobre{-1};
    bool        m_online{false};
    bool        m_noite{false};
};

} // namespace

wxWindow* filuna_trilho(wxWindow* parent) { return new Trilho(parent); }

void filuna_trilho_tela(wxWindow* trilho, const std::string& aba)
{
    if (auto* t = dynamic_cast<Trilho*>(trilho))
        t->tela(aba);
}

}} // namespace Slic3r::GUI
