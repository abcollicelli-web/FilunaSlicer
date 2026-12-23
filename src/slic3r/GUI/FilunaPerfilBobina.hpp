#pragma once

// Perfil de filamento da bobina do estoque (pedido do dono e do cliente Lucas, 29/11/2026). Quando a impressora só diz o
// material e a cor ("PLA", branco), o filamento do projeto usa o perfil da bobina ligada àquela entrada: marca e tipo
// (Voolt PLA Silk, PLA Matte, PLA+, PETG HF…). Sem perfil da marca, um perfil do usuário com o nome da bobina, herdando
// de um perfil semelhante; o nome da bobina (com o Silk, o Matte…) nunca some da Preparação.

#include <map>
#include <string>

#include <nlohmann/json.hpp>

namespace Slic3r { namespace GUI { namespace FilunaPerfilBobina {

// Perfil para o tipo do estoque na impressora da Preparação, nesta ordem: o ligado ao tipo (preset_orca), o da marca
// com o mesmo tipo, ou o perfil do usuário "<marca> <material> @<impressora>" herdando de um semelhante (o mesmo tipo de
// outra marca, o genérico do tipo, o genérico do material). Com criar=false nada é criado: vem o semelhante. Vazio se
// não há perfil compatível com a impressora.
std::string perfil_do_tipo(const std::string& tipo_id, bool criar);
// Cadastro rápido da bobina: grava no tipo o perfil da regra acima quando ele ainda não tem um. dev_id vazio = a
// impressora da Preparação; com dev_id, só quando ela é a mesma impressora conectada.
void preencher_tipo(const std::string& tipo_id, const std::string& dev_id);
// A lista de filamentos do projeto foi sincronizada com a impressora selecionada: a entrada de cada filamento
// (0.. no projeto -> entrada 1.. = unidade*4 + slot + 1).
void apos_sincronizar(const std::map<int, int>& entrada_por_filamento);
// Uma bobina foi ligada a uma entrada (estoque.local): o filamento daquela entrada passa a ser o da bobina.
void bobina_ligada(const std::string& bobina_id, const std::string& local);
// O tipo de uma bobina mudou (Meu espaço › Editar): refaz o perfil dela onde ela está.
void tipo_mudou(const std::string& bobina_id);
// A cada leitura do vigia das impressoras: aplica quando a impressora selecionada, as entradas ou as bobinas mudaram.
void vigiar();
// O cliente escolheu o filamento desta entrada do projeto à mão: o automático não troca mais até a próxima
// sincronização ou bobina nova.
void escolha_manual(int filamento);
// Projeto novo ou aberto: o que se lembrava dos filamentos e das entradas do projeto anterior não vale mais.
void projeto_novo();

// 2.5.117 (AD5X da Valéria, 20/12): a impressora mandou só a cor da entrada, sem o material (não foi escolhido na tela
// dela). Material da bobina do estoque ligada a essa entrada; senão o da bobina com a cor mais parecida; senão PLA.
// entrada = unidade*4 + slot + 1; cor em "#RRGGBB".
std::string material_para_entrada(int entrada, const std::string& cor);
// Depois da sincronização (pedido do Anderson, 20/12): cada entrada sem bobina do estoque ligada ganha a pergunta
// "Identificamos que na entrada 1 tem um PLA verde. Confirma que é a bobina X do seu estoque?", com o histórico dela.
void conferir_entradas_com_estoque();

// 2.5.122 (pedido da cliente Lanny, 23/12): com várias bobinas iguais em uso, só o número ("B-0003") diz qual é qual.
struct BobinaNaEntrada
{
    std::string codigo; // o número que está na etiqueta e em Meu espaço › Estoque
    double      restante_g{0.};
};
// Bobina do estoque ligada a cada entrada (unidade*4 + slot + 1). dev_id vazio = a impressora selecionada.
std::map<int, BobinaNaEntrada> bobinas_nas_entradas(const std::string& dev_id = {});
// A bobina de onde sai cada filamento do projeto (0..), quando se sabe a entrada dele e o material confere.
std::map<int, BobinaNaEntrada> bobinas_do_projeto();

// Seletor da Calibração: o filamento N do projeto, as bobinas da impressora (com a cor) e os perfis compatíveis.
nlohmann::json opcoes(int filamento);
// Troca o filamento N do projeto por um perfil (nome) ou pelo perfil da bobina de um tipo do estoque (tipo_id).
nlohmann::json trocar(int filamento, const std::string& nome, const std::string& tipo_id);
// Grava a calibração no perfil do filamento N (um perfil do usuário derivado quando N usa um perfil de sistema) e liga o
// perfil ao tipo da bobina, para a próxima impressão já sair calibrada. Devolve {"filamento": rótulo, "perfil": nome}.
nlohmann::json gravar_calibracao(int filamento, const std::string& opcao, double valor);

}}} // namespace Slic3r::GUI::FilunaPerfilBobina
