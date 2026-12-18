#pragma once

// Filuna — Estúdio fotográfico (pedido do Anderson, 18/12/2026; tela aprovada no mesmo dia).
//
// Depois de fatiar, o cliente vê a peça "como se já estivesse impressa": a janela estudio.html manda a peça da mesa
// (STL), a cor do filamento e a altura de camada ao servidor (site-v2/app/estudio_foto.py), que renderiza no Blender
// num cenário com a logo da empresa (a mesma dos Projetos) e devolve as fotos prontas para Instagram e Facebook, com
// os textos de anúncio. Os cenários ficam no servidor e chegam sozinhos.

#include <optional>
#include <string>

#include <nlohmann/json.hpp>

namespace Slic3r { namespace GUI { namespace FilunaEstudio {

// Abre a janela do estúdio (modal) com a peça da mesa atual.
void abrir();

// Ações "estudio.*" das telas Filuna. Nada quando a ação não é daqui.
//   estudio.abrir   -> abre a janela
//   estudio.peca    -> {stl (base64), nome, cor, material, camada}
//   estudio.salvar  -> {fotos: {formato: data URL}, texto, nome} -> grava numa pasta que o cliente escolhe
//   estudio.copiar  -> {texto} para a área de transferência
//   estudio.fechar
std::optional<nlohmann::json> acao(const std::string& nome, const nlohmann::json& dados);

}}} // namespace Slic3r::GUI::FilunaEstudio
