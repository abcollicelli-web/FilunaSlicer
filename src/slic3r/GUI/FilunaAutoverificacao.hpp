#pragma once

// Filuna — autoverificação da impressora (homologação, desenho aprovado em 17/12/2026).
//
// Logo depois de conectar uma impressora (ou pelo botão "Verificar impressora" do cartão), a Filuna confere tudo
// sozinha, passo a passo, numa janela com ela falando: conexão, sensores, multicor, câmera (tentando outras portas
// quando a primeira não responde), envio de um arquivo de teste (sem imprimir; apagado em seguida), aquecimento do
// bico a 120 °C e da mesa a 50 °C (e volta a desligar). Nunca imprime nem move eixo. O que funcionou fica gravado na
// conexão da conta (FilunaDispositivos::salvar_autoconfig) e volta num Filuna reinstalado. O relatório vai para o
// site (/api/slicer/v1/autoverificacao), que monta a página "Impressoras homologadas" e, em erro, abre o chamado para
// a equipe técnica. A janela só tem o botão "Parar o teste", que avisa que não é recomendado parar.
//
// Variável de ambiente para teste: FILUNA_AUTOVERIFICACAO=0 desliga o início automático depois de conectar.

#include <optional>
#include <string>

#include <nlohmann/json.hpp>

namespace Slic3r { namespace GUI { namespace FilunaAutoverificacao {

// Abre a janela e começa a verificar a impressora (se outra verificação está rodando, só mostra a janela).
void abrir(const std::string& dev_id, bool automatica);

// Tem uma autoverificação rodando agora? (o Detetive espera ela terminar antes de olhar a rede). Qualquer linha.
bool rodando();

// Ações da tela autoverificacao.html: "autoverificacao.iniciar" {dev_id}, "autoverificacao.dados", "autoverificacao.parar",
// "autoverificacao.fechar". Nada quando a ação não é daqui.
std::optional<nlohmann::json> acao(const std::string& nome, const nlohmann::json& dados);

}}} // namespace Slic3r::GUI::FilunaAutoverificacao
