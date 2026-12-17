#pragma once

// Filuna — primeira abertura (expansão internacional, §3.9).
//
// Numa instalação nova, depois que a janela principal abre, a tela resources/web/filuna/primeira-abertura.html
// pergunta o país (a moeda vem dele) e o idioma (livre: português, espanhol ou inglês). A escolha fica em app_config
// ("filuna_pais", "filuna_moeda" e "language") e dá para trocar depois em Configurações.
//
// Quem já usa o Filuna nunca vê esta tela: ela só aparece quando não havia configuração antes desta abertura e não
// há sinal de uso anterior (país, moeda, moeda da conta, login ou dados locais das telas). A marca fica em
// "filuna_primeira_abertura": "pendente" enquanto a tela não foi respondida, "feita" depois (inclusive fechada no X).
// Para testar: a variável de ambiente FILUNA_PRIMEIRA_ABERTURA=1 mostra a tela mesmo numa instalação usada.

#include <optional>
#include <string>

#include <nlohmann/json.hpp>

namespace Slic3r { namespace GUI { namespace FilunaPrimeiraAbertura {

// Uma vez, depois que a janela principal abriu. instalacao_nova: não havia configuração antes desta abertura.
void ao_abrir(bool instalacao_nova);

// Ações da tela primeira-abertura.html: "primeira.dados", "primeira.salvar" e "primeira.fechar". Nada quando a ação
// não é daqui.
std::optional<nlohmann::json> acao(const std::string& nome, const nlohmann::json& dados);

}}} // namespace Slic3r::GUI::FilunaPrimeiraAbertura
