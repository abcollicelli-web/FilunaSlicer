#ifndef slic3r_GUI_FilunaDesenho_hpp_
#define slic3r_GUI_FilunaDesenho_hpp_

// Filuna — desenho da barra superior e do menu lateral do visual aprovado (claro e azul-noite). Só depende do
// wxWidgets: o programa diz o tema e carrega os ícones, e o mesmo código pode ser desenhado fora dele para conferir.

#include <functional>
#include <wx/image.h>
#include <string>
#include <vector>

#include <wx/bitmap.h>
#include <wx/colour.h>
#include <wx/control.h>
#include <wx/font.h>

class wxDC;

namespace Slic3r { namespace GUI {

namespace FilunaCor {
bool noite(); // quem usa o desenho informa
inline wxColour par(int nr, int ng, int nb, int dr, int dg, int db) { return noite() ? wxColour(nr, ng, nb) : wxColour(dr, dg, db); }
inline wxColour barra() { return par(11, 16, 32, 255, 255, 255); }
inline wxColour caixa() { return par(18, 24, 41, 255, 255, 255); }
inline wxColour grupo() { return par(23, 30, 49, 241, 243, 249); }
inline wxColour borda() { return par(34, 42, 64, 228, 231, 240); }
inline wxColour texto() { return par(238, 241, 248, 20, 26, 43); }
inline wxColour apagado() { return par(154, 165, 189, 100, 112, 137); }
inline wxColour rosa() { return wxColour(255, 45, 135); }
inline wxColour escolhida_fundo() { return par(58, 21, 48, 255, 227, 239); }
inline wxColour escolhida_texto() { return par(255, 92, 165, 214, 23, 107); }
} // namespace FilunaCor

// Ícone dos recursos do programa, na altura pedida (DIP). Também fornecido por quem usa o desenho.
wxBitmap filuna_icone(wxWindow* win, const std::string& nome, int altura);
// Imagem PNG dos recursos (resources/images/<nome>.png), na altura pedida (DIP). Também fornecida por quem usa.
wxBitmap filuna_imagem(wxWindow* win, const std::string& nome, int altura);
// nome do ícone conforme o tema ("..." no escuro, "..._dia" no claro)
inline std::string filuna_do_tema(const std::string& nome) { return FilunaCor::noite() ? nome : nome + "_dia"; }
wxFont filuna_fonte(const wxWindow* win, int altura, bool forte = true);

// Botão desenhado da barra: caixa arredondada com ícone e/ou texto, com selo de número.
class FilunaBotaoBarra : public wxControl
{
public:
    enum class Icone { Nenhum, Lupa, Sino, Remoto, Lua, Engrenagem, Avatar, Conexao, Conta, Servidor };

    FilunaBotaoBarra(wxWindow* parent, Icone icone, const wxString& texto, const wxString& dica);

    void definir_texto(const wxString& texto);
    void definir_icone(Icone icone);
    void definir_ligado(bool ligado); // conexão: verde ou vermelha
    void definir_selo(int numero);
    void definir_cores(const wxColour& fundo, const wxColour& borda, const wxColour& texto);
    void definir_foto(const wxImage& foto); // conta: foto do Google (vazia = a inicial do nome)
    void ao_clicar(std::function<void()> acao) { m_acao = std::move(acao); }

protected:
    wxSize DoGetBestSize() const override;

private:
    void pintar();
    void medir();

    Icone                 m_icone;
    wxString              m_texto;
    wxColour              m_fundo, m_borda, m_cor; // vazias = as do tema
    int                   m_selo{0};
    bool                  m_sobre{false};
    bool                  m_ligado{false};
    std::function<void()> m_acao;
    wxImage               m_foto;
};

// Linha vertical que separa a hora e a conta.
wxWindow* filuna_divisor(wxWindow* parent);
// A caixa "Filuna ▾" que abre os menus.
wxBitmap filuna_marca_da_barra(wxWindow* win);

struct FilunaItemMenu
{
    std::string icone;
    wxString    nome;
    int         selo{0};
};
// Menu lateral: altura de cada linha conforme o espaço (medidas do protótipo: 46 + 2).
int  filuna_menu_passo(const wxWindow* win, int altura, int itens);
int  filuna_menu_item_em(const wxWindow* win, int y, int altura, int itens);
void filuna_desenhar_menu(wxWindow* win, wxDC& dc, const wxSize& tamanho, const std::vector<FilunaItemMenu>& itens, int escolhido,
                          int sobre, bool online, const wxString& titulo, const wxString& estado,
                          const std::string& pais = std::string(), const wxString& moeda = wxString(), bool sobre_regiao = false);
// Selo do país e da moeda no quadro do pé do menu (17/12/2026): onde fica, para o clique abrir a escolha de país.
// Retângulo vazio quando o quadro não cabe.
wxRect filuna_menu_regiao(const wxWindow* win, const wxSize& tamanho, int itens);
// Bandeira simplificada (faixas e formas) dos países do Filuna; o Windows não desenha bandeiras em emoji.
void filuna_desenhar_bandeira(wxGraphicsContext* g, double x, double y, double w, double h, const std::string& pais);
// Faixa estreita à esquerda das telas de catálogo e das que têm menu próprio: só o botão que mostra ou esconde o menu.
int      filuna_alca_largura(const wxWindow* win);
wxRect   filuna_alca_botao(const wxWindow* win);
void     filuna_desenhar_alca(wxWindow* win, wxDC& dc, const wxSize& tamanho, bool menu_aberto, bool sobre);
// Menu escondido (2.5.116): a faixa mostra o ícone de cada tela embaixo do botão; clicar no ícone abre a tela.
int      filuna_alca_item_em(const wxWindow* win, int y, int altura, int itens);
void     filuna_desenhar_alca_icones(wxWindow* win, wxDC& dc, const wxSize& tamanho, const std::vector<FilunaItemMenu>& itens, int escolhido, int sobre);

}} // namespace Slic3r::GUI

#endif
