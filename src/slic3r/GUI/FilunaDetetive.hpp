#pragma once

// Filuna — Detetive (2.5.118, pedido do dono em 20/12/2026).
//
// Ferramenta interna que atua sozinha na hora certa: quando uma impressora aparece, volta a ficar online, a câmera não
// abre ou um comando falha, ela descobre por onde a impressora conversa (portas e serviços conhecidos de cada marca),
// grava esse "mapa" na conexão da conta, explica ao cliente em palavras simples quando algo não funciona e avisa o site.
//
// Duas partes:
//   OLHEIRO  (Utils/FilunaDetetiveOlheiro.hpp) — só lê a rede, fora da linha da tela, com um retrato pronto da impressora.
//            Só as portas da tabela (Utils/FilunaDetetiveTabela.hpp); nunca manda comando; não olha impressora imprimindo.
//   OPERADOR (aqui, sempre na linha da tela) — lista FECHADA de ações seguras: gravar o mapa, dizer no cartão por que a
//            câmera não abre, registrar uma câmera que o agente não anunciou (só com a chave "detetive_operador") e avisar.
//            Nunca envia impressão, G-code, pausa, aquecimento, nem conecta, corrige ou troca a impressora ativa.
//
// Chaves (FilunaChaves): "detetive" liga os gatilhos automáticos e os avisos; "detetive_operador" liga o registro da
// câmera achada. O botão "Investigar" do cliente e o pedido do suporte funcionam sem chave (olhar + gravar + avisar o
// site). FILUNA_DETETIVE=0 desliga tudo (lido uma vez).

#include <optional>
#include <string>

#include <nlohmann/json.hpp>

namespace Slic3r { namespace GUI { namespace FilunaDetetive {

// Vigia das impressoras (FilunaDispositivos::monitor_iniciar), uma vez por impressora a cada volta, na linha da tela:
// o cartão dela, o estado da volta anterior ("" na primeira) e o de agora. Dispara "online" (estava desligada e voltou)
// e "nova" (primeira vez ligada nesta execução e ainda sem mapa gravado). Só enfileira.
void vigia(const nlohmann::json& cartao, const std::string& estado_antes, const std::string& estado_agora);

// Uma ação das telas respondeu com erro (FilunaPanel). Só as ações de conexão e comando da impressora interessam:
// vira o gatilho "comando_falhou". Linha da tela. Só enfileira.
void acao_falhou(const std::string& acao, const nlohmann::json& dados);

// A tela pediu a câmera desta impressora e ela não abriu (`motivo`: a frase do erro ou um id). Linha da tela.
void camera_falhou(const std::string& dev_id, const std::string& motivo);

// Por que a câmera desta impressora não abre, em uma frase simples no idioma do programa ("" = nada a dizer).
// Pode ser chamada de qualquer linha.
std::string camera_aviso(const std::string& dev_id);

// Ações das telas: "detetive.estado", "detetive.investigar" {dev_id | ip, origem?} (só enfileira e responde
// {ok, na_fila}; o resultado chega pelo evento "detetive.estado") e "detetive.camera_falhou" {dev_id, motivo}.
// Nada quando a ação não é daqui.
std::optional<nlohmann::json> acao(const std::string& nome, const nlohmann::json& dados);

}}} // namespace Slic3r::GUI::FilunaDetetive
