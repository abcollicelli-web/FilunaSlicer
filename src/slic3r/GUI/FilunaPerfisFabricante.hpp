#pragma once

// Filuna — perfis de filamento publicados pelo fabricante (roteiro do update 2.5.107, item 5; chave "perfis_fabricante").
//
// Catálogo: Bambu Lab, SUNLU, eSUN, Polymaker, Creality e Elegoo, só com os números que o fabricante publica no site
// oficial (link da fonte em cada item). O que o fabricante não publica fica com o valor do perfil genérico do material
// e aparece na tela como "valor genérico".
//
// De onde vem: a cópia que vem no programa (resources/filuna/perfis-fabricante.json) ou a mais nova do servidor
// (/api/slicer/v1/perfis-fabricante), que só vale com a assinatura Ed25519 da Filuna (a mesma chave da camada 1, as
// correções de perfis). Assinatura errada, documento de outro tipo ou versão mais velha: fica a cópia do programa.
//
// "Usar este perfil" cria (ou atualiza) um perfil de filamento do usuário que herda do genérico do material para a
// impressora em uso, com os valores do fabricante, e escolhe ele na entrada. É um perfil comum do Orca: vai no .3mf
// como qualquer perfil do usuário, então o projeto abre igual em qualquer Filuna Slicer.

#include <optional>
#include <string>

#include <nlohmann/json.hpp>

namespace Slic3r { namespace GUI { namespace FilunaPerfisFabricante {

// Catálogo em uso (o do servidor, se assinado e mais novo; senão o do programa).
nlohmann::json catalogo();

// Pergunta ao servidor por um catálogo mais novo (em segundo plano). Não faz nada com a chave desligada.
void atualizar();

// Janela "Perfis dos fabricantes" para a entrada de filamento. true quando o cliente usou um perfil.
bool abrir(int entrada);

// Ações da tela ("fabricante.*"). Nada quando a ação não é daqui.
std::optional<nlohmann::json> acao(const std::string& nome, const nlohmann::json& dados);

}}} // namespace Slic3r::GUI::FilunaPerfisFabricante
