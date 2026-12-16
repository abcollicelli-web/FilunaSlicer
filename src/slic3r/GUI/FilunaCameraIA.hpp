#pragma once

// Filuna — IA da câmera no computador do cliente (roteiro do update 2.5.107, item 7; chave "camera_ia").
//
// O que roda onde:
//   - A conta (inferência) roda na própria tela do Dispositivo, com o ONNX Runtime para a web (WebAssembly, só CPU),
//     numa página servida de dentro do programa em https://ia.filuna.local/ (pasta resources/web/filuna/ia). Nenhuma
//     foto sai do computador para a conta: o modelo base (MobileNetV2, Apache-2.0) e a "cabeça" treinada pela Filuna
//     ficam no PC.
//   - A cabeça (o que separa espaguete, peça solta, bolha no bico e empenamento) vem assinada (Ed25519, a mesma chave
//     das correções de perfis). Sem cabeça assinada a vigia fica parada e a tela diz que o modelo ainda não chegou.
//   - O servidor recebe só o tipo do aviso e a hora. A foto só vai junto se a chave "camera_ia_fotos" estiver ligada
//     E o cliente ligar "mandar a foto junto" nos ajustes (vem desligado).
//   - "Era falha" / "Não era falha" ficam guardados no PC (<data_dir>/filuna/camera-ia/retornos). Mandar essas fotos
//     para o treino da Filuna vem desligado e também depende da chave "camera_ia_fotos".
//   - Pausar sozinho existe, mas só funciona com a chave "camera_ia_pausa" ligada pelo servidor E o cliente ligando.
//
// Com a chave "camera_ia" desligada nada disto aparece nem roda: o programa fica igual à 2.5.106.

#include <optional>
#include <string>

#include <nlohmann/json.hpp>

namespace Slic3r { namespace GUI { namespace FilunaCameraIA {

// Endereço da página da IA dentro do WebView2 (mapeado para a pasta ia/ das telas).
constexpr const char* HOST = "ia.filuna.local";

// Cabeça do modelo em uso (a do servidor, se assinada e mais nova; senão a que vem no programa) ou nulo.
nlohmann::json modelo();

// Pergunta ao servidor por um modelo mais novo (em segundo plano). Nada com a chave desligada.
void atualizar();

// A vigia está liberada para esta conta: chave camera_ia (equipe) ou camera_ia_beta (clientes, com o aceite na tela).
bool liberada();

// 2.5.109 (item 18): a vigia está olhando esta impressora? (chave, aceite do cliente e "Vigiar esta impressora")
bool vigiando(const std::string& dev_id);
// A vigia pode pausar a impressão sozinha (chave camera_ia_pausa e a opção do cliente)?
bool pausa_automatica();

// Ações da tela ("ia.*"). Nada quando a ação não é daqui.
std::optional<nlohmann::json> acao(const std::string& nome, const nlohmann::json& dados);

}}} // namespace Slic3r::GUI::FilunaCameraIA
