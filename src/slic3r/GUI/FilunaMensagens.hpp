#pragma once

// Filuna — caixa de mensagens (pedido do dono, 29/11/2026).
//
// No canto inferior esquerdo da janela principal: um cartão abre sozinho quando chega mensagem nova e o sino guarda o
// histórico até o cliente ler (lido tudo, o sino some; o menu Ajuda › "Minhas mensagens" abre o histórico de novo).
// Tela resources/web/filuna/mensagens.html, na linguagem da Filuna ("Bom dia, meu amiguinho!").
//
// De onde vêm: o site (/api/slicer/v1/mensagens: ofertas e avisos do admin, correção publicada, paramétrico ou
// ferramenta nova) e o próprio programa (mensagens locais: versão nova já baixada, lembrete de completar a compra de
// uma bobina em Meu espaço › Financeiro).

#include <optional>
#include <string>

#include <nlohmann/json.hpp>

namespace Slic3r { namespace GUI { namespace FilunaMensagens {

// Uma vez, depois que a janela principal abriu: consulta o site agora e a cada 10 minutos.
void iniciar();
// Entrou ou saiu da conta: consulta de novo.
void conta_mudou();

// Mensagem do próprio programa. `chave` estável (ex.: "a:2.5.95.0"): repetir a mesma chave não duplica, e ela fica
// até o cliente ler ou até retirar(). link: "https://…" ou "filuna:<ação>" (veja abrir_link).
void local(const std::string& chave, const std::string& tipo, const std::string& titulo, const std::string& texto,
           const std::string& botao = std::string(), const std::string& link = std::string());
void retirar(const std::string& chave);
// A mensagem do programa com esta chave está na caixa agora? Só consulta: não grava nada e não mexe na tela.
// (Detetive, 2.5.118: retirar() só é chamada quando a mensagem existe, inclusive a que ficou de uma execução anterior.)
bool tem_local(const std::string& chave);

// Quantas mensagens ainda não foram lidas (o número do sino da barra).
int total_nao_lidas();

// Menu Ajuda › "Minhas mensagens": abre o histórico (mesmo com tudo lido).
void abrir_caixa();
std::string rotulo_menu();

// Ações da tela mensagens.html ("mensagens.*"). Nada quando a ação não é daqui.
std::optional<nlohmann::json> acao(const std::string& nome, const nlohmann::json& dados);

}}} // namespace Slic3r::GUI::FilunaMensagens
