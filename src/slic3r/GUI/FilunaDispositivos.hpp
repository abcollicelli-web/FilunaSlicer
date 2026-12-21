#pragma once

// Dispositivos (REGRA-CANONICA-ARQUITETURA-V2 §6): fabricante pela logo oficial → modelos homologados
// (catálogo assinado) → foto oficial do Orca → "Baixar complemento" (update interno do módulo) →
// busca na rede LAN pelo agente da marca → outros meios (IP) → ponte LAN assistida → card com estado,
// cores do sistema de cores e câmera. Preparar troca de impressora/perfil/agente sozinho.
// Tudo aqui é código Filuna; o Orca fornece perfis, covers, DeviceManager e agentes de rede.

#include <functional>
#include <nlohmann/json.hpp>
#include <string>

namespace Slic3r {
class MachineObject;
namespace GUI { namespace FilunaDispositivos {

using json = nlohmann::json;

// Torna a marca desta impressora a ativa do programa: agente de rede da marca e perfil do modelo em Preparar.
// Também usada pelo DeviceManager quando o cliente escolhe numa lista uma impressora de outra marca (2.5.115, Caio).
void ativar_marca_de(MachineObject* o);

// id do módulo no catálogo ("anycubic") -> id do fabricante nos perfis do Orca ("Anycubic")
std::string vendor_orca(const std::string& modulo_id);
// id do módulo -> id do agente de rede da marca (IPrinterAgent::get_agent_info().id)
std::string agente_da_marca(const std::string& modulo_id, const std::string& modelo = {});

// Fabricantes do catálogo com logo, estado e contagem de modelos disponíveis/indisponíveis.
json fabricantes();
// Modelos do fabricante: nome, foto (caminho do cover do Orca), disponível, mensagem quando não.
json modelos(const std::string& modulo_id);
// Complemento (módulo) a baixar para o fabricante: tamanho, versão, se já está instalado.
json complemento(const std::string& modulo_id);
// Seleciona em Preparar o perfil de máquina do modelo (bico padrão), instala o agente da marca e
// começa a busca na LAN. Devolve {"perfil": ..., "agente": ...} ou {"erro": ...}.
json preparar(const std::string& modulo_id, const std::string& modelo);
// Impressoras vistas na LAN pelo agente ativo.
json descobertas();
// Conecta a uma impressora descoberta (código de acesso quando a marca exige).
json conectar(const std::string& dev_id, const std::string& codigo);
// Outro meio: por endereço IP (e código), quando a descoberta não achou. A Flashforge pede o número de série: o
// programa pergunta direto ao IP; 'serie' só é preciso se ela não responder.
json conectar_ip(const std::string& modulo_id, const std::string& modelo, const std::string& ip, const std::string& codigo,
                 const std::string& nome, const std::string& serie = {});
// IP de impressora na rede de casa: quatro números sem zero à esquerda, numa faixa de rede local (192.168, 10,
// 172.16-31, 169.254). O Detetive (FilunaDetetive.cpp) só olha endereço que passa aqui.
bool ip_da_rede_local(const std::string& ip);
// ---- Assistência remota (lista fechada do suporte; só leitura, exceto onde dito) ----
// Rede até uma impressora: redes do computador, por qual endereço ele sai até o IP, se é a mesma rede, portas das
// marcas abertas no IP, nome e série da Flashforge (pergunta direta) e da Bambu (certificado), e um resumo.
json rede_diagnostico(const std::string& ip, const std::string& modulo_id);
// Procura impressoras nas redes do computador pelas portas das marcas (e pela pergunta direta da Flashforge).
json rede_procurar();
// Predefinições ativas no fatiador e se combinam com a impressora conectada.
json fatiador_estado();
// Acerta a predefinição de impressora do fatiador para o modelo da impressora (muda a escolha do cliente).
json fatiador_ajustar(const std::string& dev_id);
// Passo a passo da ponte LAN assistida da marca (resources/filuna/ponte-lan.json).
json ponte_instrucoes(const std::string& modulo_id);
// Cadastra a impressora conectada no banco local (sincroniza com a conta e o app) e guarda o vínculo.
json registrar(const std::string& nome, const std::string& modulo_id, const std::string& modelo, const std::string& dev_id);
// Cadastro local (FilunaDb) da impressora com este dev_id; vazio se não está cadastrada.
std::string cadastro_de(const std::string& dev_id);
// Estado ao vivo de todas as impressoras (cards): ligada/imprimindo/livre/desligada, cores, temperaturas, câmera.
json estado();
// Troca a impressora ativa (Preparar + agente + perfil) para a cadastrada.
json selecionar(const std::string& dev_id);
// Reparo pelo suporte remoto: tira a impressora da lista do programa, do acompanhamento ao vivo e do vínculo com a
// conta (cadastro errado, IP trocado). Não mexe na impressora aberta no programa.
// Exclui a impressora de vez, a pedido do cliente (Dispositivo › Excluir): rede, vínculo e cadastro.
json excluir(const std::string& dev_id, const std::string& cadastro_id);
json esquecer(const std::string& dev_id);
json comando(const std::string& dev_id, const std::string& cmd);
json controle(const std::string& dev_id, const nlohmann::json& dados);
// 2.5.120 (plano seção 13.3): resultado atual de um pedido de controle() ({"estado","texto","fim"}); só leitura.
json resultado(const std::string& dev_id, const std::string& pedido, const std::string& tipo);
// Liga o vigia das impressoras (uma vez; independe da aba aberta): avisa impressão concluída e envia o estado.
// o cliente respondeu a pergunta do estoque sobre as entradas com filamento trocado
json troca_vista(const std::string& dev_id);
void monitor_iniciar();
// Impressoras salvas na conta (endereço e código) que este computador ainda não tem: volta com elas (Filuna reinstalado).
// Devolve quantas voltaram.
int restaurar_conexoes();
// Verificação ao abrir: testa cada impressora salva e procura na rede as que não respondem. Demora alguns segundos
// (rodar fora da linha da tela). {"impressoras":[{dev_id,nome,ip,agente,cadastro,estado: ok|codigo|mudou|sumiu,
// novo_ip?, provavel?, sem_codigo}]}. Regra única para todas as marcas: responde no endereço, é a mesma impressora e,
// nas que pedem código, o código guardado entra (sem código = "codigo" com sem_codigo).
json verificar_conexoes();
// `agora` = acesso_agora() lido na linha da tela: conexões vivas e códigos que o programa tem em memória.
json verificar_conexoes(const json& agora);
// Linha da tela: {dev_id: {conectada, codigo}} das impressoras que o programa conhece agora.
json acesso_agora();
// Autoverificação: junta `extra` (câmera que funcionou, envio de arquivo...) à conexão salva na conta. Linha da tela.
json salvar_autoconfig(const std::string& dev_id, const json& extra);
json verificacao_ultima();
// A impressora mudou de endereço: grava o novo (e leva para a conta); reconecta se for a impressora aberta.
json atualizar_endereco(const std::string& dev_id, const std::string& novo_host);

// Temperaturas de verdade do bico e da mesa de uma impressora conectada (a janela de envio desenha com elas).
// false quando a impressora não está conectada ou não informa.
bool temperaturas(const std::string& dev_id, double& bico, double& bico_alvo, double& mesa, double& mesa_alvo);
// Envia o estado resumido para a conta (servidor → app Android). Pouco tráfego: chamar a cada ~30 s.
void sincronizar_estado(const json& estado, const std::string& token);

// ---- 2.5.107, item 4a (chave "diagnosticar"): botão Diagnosticar na tela da impressora ----
// Parte 1, na thread da interface: o que o programa sabe da impressora (endereço, marca, firmware, perfil em uso,
// conexão, módulo, disco). Parte 2, fora da interface: rede, porta da marca e relógio do computador (pergunta ao
// servidor a hora), e junta tudo em itens {id, titulo, ok (true/false/null), detalhe, correcao} e uma causa provável.
json diagnosticar_dados(const std::string& dev_id);
json diagnosticar_rede(const json& dados);
// Correções da lista fechada (sempre por clique do cliente ou proposta aceita por ele):
//   "perfil"     troca o perfil de Preparar para o modelo que a impressora disse
//   "reconectar" refaz a conexão (reabre a porta da marca) com o código guardado
//   "relogio"    abre o ajuste de data e hora do Windows (o Filuna não mexe no relógio sozinho)
//   "modulo"     limpa o módulo da marca neste computador e baixa de novo (volta o anterior se falhar)
// Nada fora desta lista é aceito.
bool correcao_valida(const std::string& correcao);
json corrigir(const std::string& dev_id, const std::string& correcao, std::function<void(const json&)> progresso_modulo);

}}} // namespace Slic3r::GUI::FilunaDispositivos
