#ifndef slic3r_GUI_FilunaBarra_hpp_
#define slic3r_GUI_FilunaBarra_hpp_

// Filuna — barra superior "azul-noite" aprovada pelo dono em 02/12/2026. Só aparência e atalhos: cada botão chama uma
// função que o programa já tinha (menus, mensagens, Assistente, suporte, preferência de tema).

#include <functional>

#include <wx/bitmap.h>
#include <wx/colour.h>
#include <wx/control.h>
#include <wx/panel.h>

namespace Slic3r { namespace GUI {

namespace FilunaCor {
inline wxColour barra() { return wxColour(11, 16, 32); }
inline wxColour caixa() { return wxColour(18, 24, 41); }
inline wxColour grupo() { return wxColour(23, 30, 49); }
inline wxColour borda() { return wxColour(34, 42, 64); }
inline wxColour texto() { return wxColour(238, 241, 248); }
inline wxColour apagado() { return wxColour(154, 165, 189); }
inline wxColour rosa() { return wxColour(255, 45, 135); }
inline wxColour escolhida_fundo() { return wxColour(58, 21, 48); }
inline wxColour escolhida_texto() { return wxColour(255, 92, 165); }
} // namespace FilunaCor

// Botão desenhado da barra: caixa arredondada com ícone e/ou texto, com selo de número.
class FilunaBotaoBarra : public wxControl
{
public:
    enum class Icone { Nenhum, Lupa, Sino, Remoto, Lua, Avatar };

    FilunaBotaoBarra(wxWindow* parent, Icone icone, const wxString& texto, const wxString& dica);

    void definir_texto(const wxString& texto);
    void definir_selo(int numero);
    void definir_cores(const wxColour& fundo, const wxColour& borda, const wxColour& texto);
    void ao_clicar(std::function<void()> acao) { m_acao = std::move(acao); }

protected:
    wxSize DoGetBestSize() const override;

private:
    void pintar();

    Icone                 m_icone;
    wxString              m_texto;
    wxColour              m_fundo, m_borda, m_cor;
    wxBitmap              m_avatar;
    int                   m_selo{0};
    bool                  m_sobre{false};
    std::function<void()> m_acao;
};

// O meio da barra: estado da conta ("Filuna conectado") e a lupa da busca.
wxWindow* filuna_barra_centro(wxWindow* parent);
// O lado direito: sino, avatar da Filuna, suporte remoto, tema, hora e conta.
wxPanel* filuna_barra_direita(wxWindow* parent);
// Quanto apertar quando a janela encolhe: 0 = tudo; 1 sem a hora; 2 conta curta; 3 conexão curta; 4 sem o tema.
void filuna_barra_apertar(wxWindow* centro, wxWindow* direita, int nivel);

}} // namespace Slic3r::GUI

#endif
