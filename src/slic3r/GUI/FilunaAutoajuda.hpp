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
// Com a Autoajuda ligada, ao passar o mouse sobre a aba ou botão a dica vira o cartão; ao sair, a dica original volta.
// Desligada (ou sem texto), nada muda: fica a dica de sempre. A chave é pedida na hora (o botão pode mudar de função,
// como Fatiar placa / Fatiar tudo).
void ligar_dica(wxWindow* w, std::function<std::string()> chave);
void ligar_dica(wxWindow* w, const std::string& chave);
// O mesmo para um controle feito de várias partes (como a caixa de escolher impressora, filamento ou processo).
void ligar_dica_arvore(wxWindow* w, const std::string& chave);

}}} // namespace Slic3r::GUI::FilunaAutoajuda
