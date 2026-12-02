#ifndef slic3r_GUI_FilunaBarra_hpp_
#define slic3r_GUI_FilunaBarra_hpp_

// Filuna — barra superior "azul-noite" aprovada pelo dono em 02/12/2026. Só aparência e atalhos: cada botão chama uma
// função que o programa já tinha (menus, mensagens, Assistente, suporte, preferência de tema).

#include "FilunaDesenho.hpp"

#include <wx/panel.h>

namespace Slic3r { namespace GUI {

// O meio da barra: estado da conta ("Filuna conectado") e a lupa da busca.
wxWindow* filuna_barra_centro(wxWindow* parent);
// O lado direito: sino, avatar da Filuna, suporte remoto, tema, hora e conta.
wxPanel* filuna_barra_direita(wxWindow* parent);
// Quanto apertar quando a janela encolhe: 0 = tudo; 1 sem a hora; 2 conta curta; 3 conexão curta; 4 sem o tema.
void filuna_barra_apertar(wxWindow* centro, wxWindow* direita, int nivel);

// Repinta a barra quando o tema muda.
void filuna_barra_tema(wxWindow* centro, wxWindow* direita);

}} // namespace Slic3r::GUI

#endif
