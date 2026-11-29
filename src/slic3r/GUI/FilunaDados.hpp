#pragma once

// Ligação do banco local do Filuna (slic3r/Filuna/FilunaDb) com o programa: o banco aberto em
// <data_dir>/filuna/filuna.db, as ações da ponte das telas Filuna que leem e gravam nele
// (FILUNA/guia-v1/01-TELAS §5) e o diálogo "Confirmar bobinas" (02-DADOS §4).

#include <optional>
#include <map>
#include <string>

#include <nlohmann/json.hpp>

class wxWindow;

namespace Slic3r {
namespace Filuna {
class FilunaDb;
}

namespace GUI {

// Banco local, aberto na primeira chamada. Lança std::runtime_error se não conseguir abrir.
Filuna::FilunaDb& filuna_db();
// Pede à sincronização com o servidor que suba o que mudou (em 5 segundos, agrupando rajadas).
void filuna_sync_avisar();

// Executa uma ação de dados da ponte (estoque.*, bobina.*, historico.*, trabalho.*, produto.*, painel.*,
// previsao.*, manutencao.*, sync.*). Vazio quando a ação não é de dados.
std::optional<nlohmann::json> filuna_dados_acao(const std::string& acao, const nlohmann::json& dados);

// Depois de exportar ou enviar o G-code da mesa atual: se houver bobinas cadastradas, pergunta de quais
// bobinas sai cada filamento e registra o trabalho como 'enviado'. Sem bobinas ou sem fatiamento, não faz nada.
void filuna_registrar_envio(wxWindow* parent);

// Baixa automática do estoque (pedido do dono, 29/11/2026: imprimia a tarde inteira e a bobina seguia com 1 kg).
// Envio pela janela de escolher impressora (CC2, Kobra, Bambu…): registra o trabalho sem perguntar nada, e cada
// filamento sai da bobina ligada à entrada que o mapa de filamentos escolheu (entrada 1.. = unidade*4 + slot + 1).
// Filamento cuja entrada não tem bobina fica sem baixa (aparece no Histórico).
void filuna_estoque_envio(const std::string& dev_id, const std::map<int, int>& entrada_por_filamento);
// Fim da impressão visto pelo monitor das impressoras: fecha o trabalho aberto daquela impressora e desconta as
// bobinas. Concluída desconta tudo; parada no meio desconta pelo progresso (0..100). Sem trabalho aberto, nada.
void filuna_estoque_fim(const std::string& dev_id, bool concluida, double progresso);
// A bobina ligada a esta entrada da impressora combina com o que a impressora lê agora (mesmo material base e cor
// parecida)? Tirar e recolocar a mesma bobina não é troca: não pergunta nada.
bool filuna_entrada_tem_mesma_bobina(const std::string& dev_id, int entrada, const std::string& material, const std::string& cor_hex);

}} // namespace Slic3r::GUI
