#pragma once

// Filuna — 3MF feito para outra impressora (desenho aprovado pelo dono em 18/12/2026).
//
// Quando o 3MF traz perfis de impressora ou de filamento que não existem neste computador (o aviso "Predefinição
// personalizada" do Orca), a tela resources/web/filuna/tres-mf.html pergunta, em palavras simples:
//   * "Ajustar para a minha impressora" (recomendado): o projeto carrega como sempre e, em seguida, o Filuna troca a
//     impressora pela do cliente, põe em cada entrada um filamento do mesmo material compatível com ela (mantendo a cor)
//     e devolve as escolhas do criador que valem em qualquer impressora (camada dentro do limite do bico, paredes,
//     preenchimento, topo e fundo, suporte, aba, torre de limpeza, costura). No fim, uma frase só com o que mudou.
//   * "Abrir assim mesmo": como sempre (os perfis do arquivo), com o aviso de que não dá para imprimir com eles.
// Fechar a janela no X vale "Abrir assim mesmo" (o comportamento de antes).

#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

class wxWindow;

namespace Slic3r { namespace GUI { namespace FilunaTresMF {

// Pergunta o que fazer. Devolve o nome do perfil de impressora escolhido para ajustar, ou vazio para abrir assim mesmo.
std::string perguntar(wxWindow* pai, const std::string& arquivo, const std::vector<std::string>& perfis_do_arquivo);

// O cliente tocou em Cancelar na última pergunta: o arquivo não deve abrir.
bool cancelou();

// Depois que o projeto carregou: troca para a impressora escolhida e ajusta o resto. Devolve {"mudancas": [...]}.
nlohmann::json ajustar(const std::string& impressora);

// Ações da tela tres-mf.html: "tresmf.dados" e "tresmf.escolher". Nada quando a ação não é daqui.
std::optional<nlohmann::json> acao(const std::string& nome, const nlohmann::json& dados);

}}} // namespace Slic3r::GUI::FilunaTresMF
