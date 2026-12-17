#pragma once

// Autoajuda (FILUNA/guia-v1/01-TELAS.md §6): com ela ligada, a dica de cada parâmetro vira um cartão em
// linguagem simples — título, o que faz e o efeito — vindo de resources/filuna/autoajuda/pt_BR.json (en_US.json e
// es_ES.json para o programa em inglês e em espanhol; sem o arquivo do idioma, vale o português).
// Desligada, vale a dica original do programa. Não muda valor nem função de parâmetro nenhum.
// Preferência: app_config "filuna_pref_interface_autoajuda" ("true"/"false", padrão ligada).

#include <functional>
#include <string>
#include <wx/string.h>

class wxWindow;
class wxMenu;
class wxMenuItem;

namespace Slic3r { namespace GUI { namespace FilunaAutoajuda {

bool     ligada();
void     ligar(bool sim);
// Cartão do parâmetro; vazio quando não há texto para ele (ou a Autoajuda está desligada).
wxString cartao(const std::string& opt_key);
// Cartão de uma ferramenta da área 3D: "ferramenta:<nome>" (barra de cima) ou "gizmo:<ícone sem _dark/.svg>".
// Em UTF-8; vazio quando não há texto ou a Autoajuda está desligada.
std::string cartao_ferramenta(const std::string& chave);
// Parâmetro com ilustração (resources/filuna/autoajuda/img/<chave>.png): a dica simples do campo vira um cartão com a
// imagem, o título e o texto, mostrado ao parar o mouse sobre o campo. Sem imagem, fica a dica de texto. Linha da tela.
void ligar_cartao(wxWindow* campo, const std::string& opt_key);
// Cartão de um item da interface: "aba:<id da aba>", "botao:<nome>" ou "menu:<item do menu lateral>". Mesmo texto do
// cartão de ferramenta (título, o que faz, efeito); vazio quando não há texto ou a Autoajuda está desligada.
wxString cartao_interface(const std::string& chave);
// Com a Autoajuda ligada, ao parar o mouse sobre a aba ou botão aparece o cartão no mesmo desenho do cartão de parâmetro
// (título em vinho, texto, imagem quando houver); a dica de sempre sai enquanto o mouse está em cima, aparece embaixo do
// cartão quando diz outra coisa, e volta ao sair. Desligada (ou sem texto), nada muda: fica a dica de sempre. A chave é
// pedida na hora (o botão pode mudar de função, como Fatiar placa / Fatiar tudo).
void ligar_dica(wxWindow* w, std::function<std::string()> chave);
void ligar_dica(wxWindow* w, const std::string& chave);
// O mesmo para um controle feito de várias partes (como a caixa de escolher impressora, filamento ou processo).
void ligar_dica_arvore(wxWindow* w, const std::string& chave);
// Controle desenhado à mão, com vários itens numa janela só (o menu lateral): pede o cartão da chave para o item sob o
// mouse (aparece ao parar o mouse) e o esconde. Desligada ou sem texto: nada aparece.
void mostrar_cartao(wxWindow* w, const std::string& chave);
void esconder_cartao();
// Menus da barra de cima: com a Autoajuda ligada, o item sob o mouse mostra o cartão "barra:<texto original do item>"
// (com "|<contexto>" quando o texto tem contexto de tradução) ao lado do menu. Basta ligar o menu de fora: os submenus
// avisam o menu de cima. marcar_item dá a chave de um item cujo texto muda (Novidades, Sobre).
void ligar_menu(wxMenu* menu);
void marcar_item(wxMenuItem* item, const std::string& chave);
// Controles da Visualização (desenhados com ImGui): chame logo depois do controle, com em_cima = o mouse está sobre ele.
// Com a Autoajuda ligada e o mouse parado em cima, desenha o cartão "visualizar:..." e devolve true; senão não desenha
// nada e devolve false (quem chama pode mostrar a dica de sempre).
bool imgui_cartao(const std::string& chave, bool em_cima);
// O mesmo para um item cujo texto já vem traduzido (menu da cena): acha a chave "<prefixo><texto original>".
bool imgui_cartao_rotulo(const std::string& prefixo, const std::string& rotulo, bool em_cima);
// Dica da área 3D (ferramenta da barra de cima, gizmo): quando o texto é um cartão da Autoajuda, a janelinha da dica usa o
// desenho do cartão (fundo claro, título em vinho). imgui_cores_do_cartao(true) antes de abrir a janela e (false) depois
// de fechar; imgui_texto_do_cartao no lugar do texto simples.
bool imgui_e_cartao(const std::string& texto);
void imgui_cores_do_cartao(bool empurrar);
void imgui_texto_do_cartao(const std::string& texto);

}}} // namespace Slic3r::GUI::FilunaAutoajuda
