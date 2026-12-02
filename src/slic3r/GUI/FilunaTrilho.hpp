#ifndef slic3r_GUI_FilunaTrilho_hpp_
#define slic3r_GUI_FilunaTrilho_hpp_

// Filuna — menu lateral do visual aprovado em 02/12/2026. É um só para todas as telas; some em Design, Preparar e
// Visualizar, que mantêm o conteúdo como sempre foi. Só abre telas que o programa já tinha.

#include <string>

class wxWindow;

namespace Slic3r { namespace GUI {

wxWindow* filuna_trilho(wxWindow* parent);
// Mostra ou esconde o menu conforme a tela aberta e marca o item dela.
void filuna_trilho_tela(wxWindow* trilho, const std::string& aba);

}} // namespace Slic3r::GUI

#endif
