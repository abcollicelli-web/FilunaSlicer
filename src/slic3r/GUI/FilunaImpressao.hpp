#pragma once

// Impressão pelo motor de rede da marca (camada ÚNICA para todas as marcas que conectam pelo Filuna).
//
// O Orca tem dois caminhos para o botão Imprimir: o da Bambu (janela "Enviar para impressora") e o antigo,
// de "host de impressão" (OctoPrint, Klipper…), que só habilita o botão quando o perfil tem um endereço
// preenchido. As marcas do Filuna não usam nenhum dos dois: a impressora é achada na rede e conectada pelo
// agente da marca (IPrinterAgent). Este arquivo liga o botão Imprimir e a sincronização de filamentos a
// esse agente, de um jeito só, para qualquer marca — nada aqui conhece Elegoo, Anycubic ou outra.
//
// Contrato com os agentes (todos os Filuna*Agent já seguem):
//   start_local_print(params)          params.filename = arquivo .gcode local; params.ams_mapping = "[b0,b1,…]"
//                                      (posição = filamento do projeto, valor = entrada global unidade*4+slot,
//                                      -1 = filamento não usado nesta mesa)
//   start_send_gcode_to_sdcard(params) só envia o arquivo

#include <functional>
#include <cstddef>
#include <string>

#include <nlohmann/json.hpp>

namespace Slic3r { class ModelObject; }

namespace Slic3r { namespace GUI { namespace FilunaImpressao {

// A impressora do perfil ativo fala por um agente de marca do Filuna (não vale para a Bambu, que tem janela própria).
bool agente_filuna();
// Endereço da impressora conectada quando o perfil não tem "host de impressão" (vazio = não usa)
std::string host_da_conectada();

// Janela de envio (impressora, arquivo, entrada de cada filamento) e envio do G-code da mesa.
void imprimir(int plate_idx);
// Fim de um fatiamento (Plater): se o Imprimir mandou fatiar antes (mesa ainda não fatiada ou perfil trocado para o
// da impressora), manda imprimir agora.
void apos_fatiar(bool sucesso);

// filament_id de um perfil de filamento compatível com a impressora ativa, por MARCA e tipo: cada marca de
// filamento tem o seu perfil de impressão. `marca` é o que a impressora leu do carretel ("ELEGOO PLA+",
// "Anycubic", sku…); pode vir vazia. Ordem: perfil da marca do filamento e da mesma linha, perfil da marca do
// filamento, perfil da marca da impressora, genérico, qualquer um do tipo. Vazio quando não há nenhum.
// O protocolo da marca imprime o filamento N pela entrada N: a sincronização mantém as entradas vazias no lugar.
bool agente_entrada_fixa();

// Filuna Farm: o Slicer imprime as mesas da fila do site pela impressora conectada (fila, fatiamento sem tela,
// envio e andamento). Desliga com filuna_farm_auto=0 no app_config.
void farm_iniciar();
// Modo Farm (2.5.109): a Farm roda também com a janela escondida perto do relógio. O site recebe um pulso por minuto
// e avisa o celular se o computador sumir. Ligada = conta conectada e filuna_farm_auto diferente de "0".
bool farm_ligada();
// Origem das impressões (2.5.109, item 18): cada envio que sai pelo Filuna (botão Imprimir, IA da Filuna, site, Farm)
// fica marcado neste computador. O estado que vai ao site diz, para a impressão em andamento, se ela saiu pelo Filuna
// e por onde, ou se veio de outro programa (Bambu Studio, Orca do cliente...), e o que o Filuna está fazendo por ela.
void envio_pendente(const std::string& origem, int segundos = 180); // "ia" ou "site": o próximo envio veio daí
void envio_marcar(const std::string& dev_id, const std::string& ip, const std::string& arquivo, const std::string& origem = {});
nlohmann::json envio_origem(const std::string& dev_id, const std::string& ip, const std::string& peca, bool imprimindo, bool camera,
                            bool pular);
void farm_ligar(bool ligar);
int  farm_impressoras();
void farm_marcar_escondida(bool escondida);
// Reparo pelo suporte remoto: esquece as mesas que o programa acha que estão em andamento (mesa presa depois de a
// impressora sumir). As mesas continuam no site; a próxima volta da Farm recomeça do estado real das impressoras.
void farm_destravar();
// Assistência remota: impressão de teste. Uma placa de 40 × 40 mm (três camadas) fatiada aqui com o perfil da
// impressora e o filamento pedido, enviada pelo mesmo caminho da Farm, em segundo plano. dev_id vazio = a impressora
// aberta no programa; posicao = entrada do sistema de cores. O resultado sai em impressao_teste_estado().
nlohmann::json impressao_teste(const std::string& dev_id, const std::string& material, int posicao);
nlohmann::json impressao_teste_estado();

// Modelos da Filuna (catálogo, paramétricos, ferramentas, CAD com IA): só imprimir. Enquanto um estiver no projeto,
// exportar (3MF, STL/OBJ/DRC, G-code, mesa fatiada, caminhos) fica bloqueado e o projeto só se salva protegido
// (cifrado, FilunaProtegido.hpp); imprimir pela impressora vale.
bool objeto_protegido(const ModelObject& objeto);
bool modelo_protegido();
void proteger_desde(size_t primeiro);                      // marca os objetos da mesa deste índice em diante (os que acabaram de entrar)
void proteger_modelo(bool ligar);                          // ligar: marca todos os objetos da mesa
bool saida_barrada(); // true = bloqueou (avisa o cliente)

// Farm local (a tela da Farm no Slicer): "farm.escolher" (arquivo), "farm.analisar" (peças, cores, medidas e foto, com o
// farm_arquivos.py do site no Python do programa), "farm.medir" (tempo e gramas fatiando cada arquivo com os perfis da
// impressora conectada) e "farm.salvar" (projeto planejado no computador guardado no site para acompanhar). As de
// trabalho longo respondem depois pelo evento.
nlohmann::json farm_acao(const std::string& acao, const nlohmann::json& d, std::function<void(const std::string&, const nlohmann::json&)> evento);

std::string filamento_id_do_tipo(const std::string& tipo, const std::string& marca = std::string());

// Análise da impressão (Filuna/FilunaAnalise.hpp): com o G-code que o Filuna enviou, monta o plano camada a camada
// no computador e acompanha a impressora a cada 5 s, sem interferir. No fim manda só o relatório (anomalias com a
// camada e a altura) para a conta do cliente; o G-code e o arquivo não saem do computador. Desliga com
// filuna_analise=0 no app_config. O plano é lido fora da linha da tela.
void analise_comecar(const std::string& dev_id, const std::string& gcode_utf8, const std::string& nome, const std::string& impressora,
                     const std::string& trabalho_id = std::string());
// Liga o acompanhamento de todas as impressoras (uma vez; a Farm chama ao subir).
void analise_monitor();

}}} // namespace Slic3r::GUI::FilunaImpressao
