#pragma once

// Filuna — primeira abertura (expansão internacional, §3.9).
//
// Numa instalação nova, depois que a janela principal abre, a tela resources/web/filuna/primeira-abertura.html
// pergunta o país (a moeda vem dele) e o idioma (livre: português, espanhol ou inglês). A escolha fica em app_config
// ("filuna_pais", "filuna_moeda" e "language") e dá para trocar depois em Configurações.
//
// Desde 17/12/2026 a tela aparece uma vez para todos (clientes novos e antigos) até o país ser escolhido nela. A marca
// fica em "filuna_primeira_abertura": "pendente" enquanto a tela não foi respondida, "feita" depois de salvar. Depois
// disso o selo de país e moeda no pé do menu lateral (FilunaTrilho) abre a mesma janela para trocar.
// Para testar: a variável de ambiente FILUNA_PRIMEIRA_ABERTURA=1 mostra a tela mesmo numa instalação usada.

#include <optional>
#include <string>

#include <nlohmann/json.hpp>

namespace Slic3r { namespace GUI { namespace FilunaPrimeiraAbertura {

// Uma vez, depois que a janela principal abriu. instalacao_nova: não havia configuração antes desta abertura.
void ao_abrir(bool instalacao_nova);

// Abre a janela de país e idioma (o selo do pé do menu).
void abrir();

// Ações da tela primeira-abertura.html: "primeira.dados", "primeira.salvar" e "primeira.fechar". Nada quando a ação
// não é daqui.
std::optional<nlohmann::json> acao(const std::string& nome, const nlohmann::json& dados);

}}} // namespace Slic3r::GUI::FilunaPrimeiraAbertura
