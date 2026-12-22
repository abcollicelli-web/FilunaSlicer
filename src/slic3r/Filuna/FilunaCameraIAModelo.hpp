#pragma once

// Filuna — regra de escolha da "cabeça" da vigia (IA da câmera), sem tela, para ter teste.
// Documentação: FILUNA/VIGIA-RESERVA-E-TIMELAPSE.md
//
// A cabeça vem em {"documento": <texto exato>, "assinatura": <Ed25519 base64>}. Só vale com a assinatura da Filuna
// (chave pública fixa abaixo) e com o documento de uma cabeça válida. Há duas cópias possíveis: a que vem no programa
// (resources/web/filuna/ia/modelo.assinado.json, reserva) e a baixada do servidor. Vale a do servidor quando for
// válida e de versão maior; senão a do programa; senão nenhuma (a vigia fica parada).

#include <string>

#include <nlohmann/json.hpp>

namespace Slic3r { namespace Filuna { namespace CameraIAModelo {

// A mesma chave pública das correções de perfis e dos perfis dos fabricantes: o servidor assina com ela.
constexpr const char* CHAVE = "54e050b44876dfb8738a9913aa323f89b4df4cc20813ba8d7aa8e223706a43b1";
constexpr const char* TIPO  = "camera_ia_modelo";

// Cabeça válida: tipo, versão, classes (a primeira "ok"), pesos (uma linha por classe, do tamanho das
// características), viés, média e desvio.
bool valido(const nlohmann::json& m);

// Texto do pacote {documento, assinatura} -> cabeça conferida, ou nulo (assinatura errada, faltando ou cabeça inválida).
// `chave_hex` existe só para o teste usar um par próprio; o programa usa sempre CHAVE.
nlohmann::json conferir(const std::string& texto, const std::string& chave_hex = CHAVE);

// `a` tem versão maior que `b`? (nulo nunca é maior; qualquer cabeça é maior que nulo)
bool mais_novo(const nlohmann::json& a, const nlohmann::json& b);

// Escolhe entre a cópia do programa e a do servidor (textos dos arquivos; vazio = não existe). Devolve a cabeça com
// "origem" = "programa" ou "servidor", ou nulo.
nlohmann::json escolher(const std::string& texto_programa, const std::string& texto_servidor, const std::string& chave_hex = CHAVE);

}}} // namespace Slic3r::Filuna::CameraIAModelo
