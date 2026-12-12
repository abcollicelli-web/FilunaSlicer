#pragma once

// Filuna Slicer Admin (item 6 da 2.5.107, só para o dono e a equipe).
//
// Não é um segundo programa: é o mesmo código. A instalação do administrador é a versão portátil com o arquivo
// filuna-admin.txt ao lado do executável (FilunaCorrecao.hpp, instalacao_admin). Fora do pacote da Microsoft Store e
// com esse marcador, o programa:
//   - usa uma pasta de dados própria (%APPDATA%\FilunaAdmin), o nome "Filuna Slicer Admin" e o ícone com "ADMIN";
//   - mostra o botão Admin, que abre a tela admin.html.
// O MODO ADMINISTRADOR só liga quando a conta do Slicer é da equipe no servidor E a entrada foi confirmada no app
// Filuna Admin (aprovar na notificação ou digitar o código de 6 dígitos do app). Aí a tela usa a mesma API do app
// (/api/admin/v1) e a atualização direta: versão inteira assinada com ECDSA P-256 (a mesma chave da camada 3, que fica
// só no servidor), conferida antes de perguntar; a versão anterior fica guardada ao lado para voltar.
// Sem o marcador (versão da loja), nada disto existe para o cliente: acao() devolve nada e o programa é o de antes.

#include <optional>
#include <string>

#include <nlohmann/json.hpp>
#include <wx/string.h>

class wxTopLevelWindow;

namespace Slic3r { namespace GUI { namespace FilunaAdmin {

bool        instalacao_admin();                   // marcador ao lado do executável, fora do pacote da loja
const char* pasta_de_dados();                     // "FilunaAdmin" na instalação do administrador
wxString    nome_do_programa();                   // "Filuna Slicer Admin" ou o nome de sempre
void        aplicar_icone(wxTopLevelWindow* janela); // ícone com "ADMIN" (só na instalação do administrador)
bool        ligado();                             // modo administrador confirmado para a conta que está no Slicer

std::optional<nlohmann::json> acao(const std::string& nome, const nlohmann::json& dados);
// Chamada à API do app Filuna Admin (/api/admin/v1<rota>) com o token guardado; demora (rede): só fora da tela.
// Lança erro com a mensagem para a tela. Sem o modo administrador ligado, lança erro.
nlohmann::json api(const std::string& metodo, const std::string& rota, const nlohmann::json& corpo);

}}} // namespace Slic3r::GUI::FilunaAdmin
