#pragma once
// Filuna — módulo Blender (beta, pedido do dono, 15/12/2026).
//
// Opcional e baixado só quando o cliente pede: o Blender oficial (blender.org, GPL) em versão portátil, na pasta de
// dados do Filuna (<data_dir>/filuna/blender). Antes de baixar a tela mostra o tamanho real do download (lido do
// servidor do Blender) e avisa se o computador tem pouca memória ou pouco espaço. O arquivo baixado é conferido pelo
// SHA-256 publicado pelo Blender.
//
// O Filuna não abre a interface do Blender: roda em segundo plano o roteiro resources/filuna/blender/filuna_blender.py,
// que só aceita a lista fixa de comandos em JSON (cubo, cilindro, texto, booleana, chanfro…), sem rede e sem rodar
// código de fora. O sha256 do roteiro é conferido antes de cada uso. O resultado (STL em mm) abre na Preparação.

#include <nlohmann/json.hpp>
#include <optional>
#include <string>

namespace Slic3r { namespace GUI { namespace FilunaBlender {

// Ações das telas ("blender.*"): estado, baixar, cancelar, remover, executar. Nada quando a ação não é daqui.
std::optional<nlohmann::json> acao(const std::string& nome, const nlohmann::json& dados);

// Pedido vindo da IA (comando "blender" na mesa): roda os comandos e abre o resultado na Preparação.
nlohmann::json executar(const nlohmann::json& pedido);

}}} // namespace Slic3r::GUI::FilunaBlender
