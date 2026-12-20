#pragma once

// Filuna — verificação das impressoras ao abrir (pedido do dono em 17/12/2026, desenho aprovado).
//
// Uns segundos depois que o programa abre, cada impressora salva é testada no endereço gravado, sem travar a tela
// (FilunaDispositivos::verificar_conexoes). Se alguma mudou de endereço, recusou o código de acesso ou não foi
// achada na rede, abre a janela resources/web/filuna/verificacao.html com o que fazer: atualizar o endereço com um
// clique, digitar o código novo, procurar de novo ou cadastrar como impressora nova. Se está tudo certo, nada aparece.
// Para testar: FILUNA_VERIFICACAO=1 abre a janela mesmo com tudo certo; FILUNA_VERIFICACAO=0 desliga.

#include <optional>
#include <string>

#include <nlohmann/json.hpp>

namespace Slic3r { namespace GUI { namespace FilunaVerificacao {

// Uma vez, depois que a janela principal abriu.
void ao_abrir();

// A conferência das impressoras salvas está rodando agora? (o Detetive espera ela terminar). Qualquer linha.
bool rodando();

// Ações da tela verificacao.html: "verificacao.dados", "verificacao.atualizar", "verificacao.codigo",
// "verificacao.procurar" e "verificacao.fechar". Nada quando a ação não é daqui.
std::optional<nlohmann::json> acao(const std::string& nome, const nlohmann::json& dados);

}}} // namespace Slic3r::GUI::FilunaVerificacao
