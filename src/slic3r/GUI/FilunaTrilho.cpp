#include "FilunaTrilho.hpp"

#include "FilunaAutoajuda.hpp"
#include "FilunaBarra.hpp"
#include "FilunaDesenho.hpp"
#include "FilunaIdioma.hpp"
#include "FilunaMensagens.hpp"
#include "FilunaPanel.hpp"
#include "FilunaPrimeiraAbertura.hpp"
#include "FilunaSync.hpp"
#include "GUI_App.hpp"
#include "MainFrame.hpp"
#include "Notebook.hpp"
#include "Plater.hpp"
#include "libslic3r/AppConfig.hpp"
#include "slic3r/Filuna/FilunaPaises.hpp"

#include <algorithm>
#include <memory>
#include <string>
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
        {"dispositivo", "Dispositivo", TAB_ID_FILUNA_DEVICE, ""},
        {"farm", "Farm", TAB_ID_FILUNA_FARM, ""},
        {"estoque", "Estoque", TAB_ID_FILUNA_SPACE, "estoque"},
        {"modelos", "Modelos 3D", TAB_ID_FILUNA_MODELOS, "catalogo"},
        {"comunidade", "Arquivos da comunidade", TAB_ID_FILUNA_MODELOS, "comunidade"}, // 19/12/2026: modelos publicados pelos clientes
        {"makerworld", "Biblioteca 3D", TAB_ID_FILUNA_MAKERWORLD, ""}, // 2.5.116: MakerWorld, Printables e Thingiverse
        {"parametricos", "Paramétricos", TAB_ID_FILUNA_PARAM, "parametricos"},
        {"ferramentas", "Ferramentas", TAB_ID_FILUNA_PARAM, "ferramentas"},
        {"papelaria", "Gráfica e Papelaria", TAB_ID_FILUNA_SPACE, "papelaria"}, // 2.5.116: fase 1 do módulo (estudo na gaveta)
        {"loja", "Loja", TAB_ID_FILUNA_STORE, ""},
        {"conta", "Meu espaço", TAB_ID_FILUNA_SPACE, ""},
        {"apps", "Plugins & Apps", TAB_ID_FILUNA_SPACE, "apps"}, // 2.5.116: os plugins e apps prontos do Filuna
    };
    return lista;
}

// Telas de catálogo (Modelos 3D, MakerWorld, Paramétricos e Ferramentas) e telas com menu próprio (Meu espaço e
// Estoque, Loja, Calibração): o menu do programa recolhe e a tela ocupa o lugar; um botão numa faixa à esquerda, que
// não cobre nada, mostra o menu de novo (a tela diminui) e o esconde outra vez. O Servidor (terminal) também recolhe:
// com o menu aberto o terminal ficava cortado.
bool recolhe(const std::string& aba)
{
    return aba == TAB_ID_FILUNA_MODELOS || aba == TAB_ID_FILUNA_MAKERWORLD || aba == TAB_ID_FILUNA_PARAM ||
           aba == TAB_ID_FILUNA_SPACE || aba == TAB_ID_FILUNA_STORE || aba == TAB_ID_FILUNA_CALIB ||
           aba == TAB_ID_FILUNA_SERVIDOR || aba == TAB_ID_FILUNA_ADMIN ||
           // 2.5.110 (pedido do dono, 16/12): Projeto, Farm e Dispositivo também abrem com o menu escondido
           aba == TAB_ID_PROJECT || aba == TAB_ID_FILUNA_FARM || aba == TAB_ID_FILUNA_DEVICE;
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
        Bind(wxEVT_MOTION, [this](wxMouseEvent& e) { sobre(item_em(e.GetPosition())); });
        Bind(wxEVT_LEAVE_WINDOW, [this](wxMouseEvent&) { sobre(-1); });
        Bind(wxEVT_LEFT_UP, [this](wxMouseEvent& e) {
            const int i = item_em(e.GetPosition());
            if (i == BOTAO)
                alternar();
            else if (i == REGIAO)
                wxGetApp().CallAfter([] { FilunaPrimeiraAbertura::abrir(); });
            else
                clicar(i);
        });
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
            // cada vez que entra numa tela que recolhe, o menu começa escondido
            m_recolhe = recolhe(aba);
            m_aberto  = false;
            medir(true);
            // a tela nova pode repintar a barra com as cores do Orca depois de abrir; o tema do Filuna volta em seguida
            m_reaplicar_tema = 2;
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
    static constexpr int BOTAO  = -2; // o botão da faixa
    static constexpr int REGIAO = -3; // o selo de país e moeda no pé do menu

    int  faixa() const { return m_recolhe ? filuna_alca_largura(this) : 0; }
    bool menu_visivel() const { return !m_recolhe || m_aberto; }
    int  item_em(const wxPoint& p) const
    {
        if (p.x < faixa()) {
            if (filuna_alca_botao(this).Contains(p))
                return BOTAO;
            // menu escondido: os ícones da faixa abrem as telas (2.5.116)
            return menu_visivel() ? -1 : filuna_alca_item_em(this, p.y, GetClientSize().y, int(itens().size()));
        }
        if (!menu_visivel())
            return -1;
        if (!m_pais.empty() && filuna_menu_regiao(this, wxSize(GetClientSize().x - faixa(), GetClientSize().y), int(itens().size()))
                                   .Contains(wxPoint(p.x - faixa(), p.y)))
            return REGIAO;
        return filuna_menu_item_em(this, p.y, GetClientSize().y, int(itens().size()));
    }
    void alternar()
    {
        m_aberto = !m_aberto;
        m_sobre  = -1;
        medir(true);
    }
    void sobre(int i)
    {
        SetCursor(wxCursor(i != -1 ? wxCURSOR_HAND : wxCURSOR_ARROW));
        if (i == BOTAO)
            SetToolTip(Filuna::trw(m_aberto ? "Esconder o menu" : "Mostrar o menu"));
        else if (i == REGIAO)
            SetToolTip(Filuna::trw("País e moeda: clique para trocar o país, a moeda e o idioma do Filuna"));
        else if (i >= 0 && !menu_visivel() && i < int(itens().size()))
            SetToolTip(Filuna::trw(itens()[i].nome));
        else if (GetToolTip() != nullptr)
            UnsetToolTip();
        if (i != m_sobre) {
            // Filuna — Autoajuda: com ela ligada, cada item do menu mostra o cartão "menu:<item>" ao parar o mouse, no
            // mesmo desenho do cartão de parâmetro. Desligada (ou sem texto), fica como sempre foi: sem dica nos itens.
            if (i >= 0 && i < int(itens().size()))
                FilunaAutoajuda::mostrar_cartao(this, std::string("menu:") + itens()[i].icone);
            else
                FilunaAutoajuda::esconder_cartao();
            m_sobre = i;
            Refresh();
        }
    }
    void clicar(int i)
    {
        if (i < 0)
            return;
        FilunaAutoajuda::esconder_cartao();
        const Item        item = itens()[i];
        const std::string aba = item.aba, secao = item.secao;
        m_escolhido = i;
        if (m_recolhe && m_aberto) {
            // escolhida a tela, o menu volta a se esconder e a tela ocupa o lugar de novo
            m_aberto = false;
            m_sobre  = -1;
            medir(true);
        }
        Refresh();
        wxGetApp().CallAfter([aba, secao] {
            if (aba == TAB_ID_HOME || aba == TAB_ID_DESIGN) {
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
        if (m_reaplicar_tema > 0) {
            --m_reaplicar_tema;
            if (frame != nullptr)
                frame->filuna_aplicar_tema();
        }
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
        // país e moeda podem mudar pela janela de escolha, pelas Configurações ou pela conta
        if (AppConfig* cfg = wxGetApp().app_config) {
            const Filuna::Pais* p    = Filuna::pais(cfg->get("filuna_pais"));
            const std::string   pais = p != nullptr ? p->codigo : std::string();
            const std::string   moe  = p != nullptr ? p->moeda : std::string(); // o país trava a moeda
            const wxString      sim  = moe.empty() ? wxString() : wxString::FromUTF8(Filuna::simbolo_moeda(moe, pais));
            if (pais != m_pais || sim != m_moeda) {
                m_pais  = pais;
                m_moeda = sim;
                Refresh();
            }
        }
    }

    void pintar()
    {
        wxAutoBufferedPaintDC dc(this);
        const wxSize          s = GetClientSize();
        const int             f = faixa();
        std::vector<FilunaItemMenu> linhas;
        for (const Item& i : itens())
            linhas.push_back({i.icone, Filuna::trw(i.nome), std::string(i.icone) == "conta" ? FilunaMensagens::total_nao_lidas() : 0});
        if (f > 0) {
            filuna_desenhar_alca(this, dc, wxSize(std::min(f, s.x), s.y), m_aberto, m_sobre == BOTAO);
            if (!m_aberto) // menu escondido: os ícones das telas ficam na faixa (pedido do dono, 2.5.116)
                filuna_desenhar_alca_icones(this, dc, wxSize(std::min(f, s.x), s.y), linhas, m_escolhido, m_sobre);
        }
        if (!menu_visivel() || s.x - f <= 0 || s.y <= 0)
            return;
        const wxSize m(s.x - f, s.y);
        if (f == 0) {
            filuna_desenhar_menu(this, dc, m, linhas, m_escolhido, m_sobre, m_online, Filuna::trw(m_online ? "Farm Online" : "Farm sem conexão"),
                                 Filuna::trw(m_online ? "Sincronizado" : "Sem sincronizar"), m_pais, m_moeda,
                                 m_sobre == REGIAO);
            return;
        }
        // com a faixa, o menu é desenhado à parte e colado ao lado dela
        wxBitmap   bmp(m.x, m.y, 24);
        wxMemoryDC mem(bmp);
        filuna_desenhar_menu(this, mem, m, linhas, m_escolhido, m_sobre, m_online, Filuna::trw(m_online ? "Farm Online" : "Farm sem conexão"),
                             Filuna::trw(m_online ? "Sincronizado" : "Sem sincronizar"), m_pais, m_moeda,
                                 m_sobre == REGIAO);
        mem.SelectObject(wxNullBitmap);
        dc.DrawBitmap(bmp, f, 0);
    }
    // A mesma largura da coluna da Preparação, para a troca de tela não mudar o tamanho do menu.
    void medir(bool forcar = false)
    {
        int largura = 0;
        if (wxGetApp().plater() != nullptr)
            largura = wxGetApp().sidebar().ToDIP(wxGetApp().sidebar().GetSize()).GetWidth();
        if (largura < 280 || largura > 560)
            largura = m_largura;
        // o menu tem sempre a largura da coluna da Preparação; a faixa do botão fica ao lado dele
        const int total = faixa() + (menu_visivel() ? FromDIP(largura) : 0);
        if (!forcar && largura == m_largura && GetMinSize().x == total)
            return;
        m_largura = largura;
        SetMinSize(wxSize(total, -1));
        SetSize(wxSize(total, GetSize().y));
        if (GetParent() != nullptr)
            GetParent()->Layout();
        Refresh();
    }

    wxTimer     m_relogio;
    std::string m_aba;
    int         m_escolhido{0};
    int         m_sobre{-1};
    bool        m_online{false};
    std::string m_pais;  // país escolhido (código) e símbolo da moeda, para o selo do pé do menu
    wxString    m_moeda;
    bool        m_noite{false};
    int         m_largura{390};
    bool        m_recolhe{false}; // a tela aberta recolhe o menu
    bool        m_aberto{false};  // o menu foi mostrado pelo botão
    int         m_reaplicar_tema{0}; // quantas conferências ainda repõem o tema depois de trocar de tela
};

} // namespace

wxWindow* filuna_trilho(wxWindow* parent) { return new Trilho(parent); }

void filuna_trilho_tela(wxWindow* trilho, const std::string& aba)
{
    if (auto* t = dynamic_cast<Trilho*>(trilho))
        t->tela(aba);
}

}} // namespace Slic3r::GUI
