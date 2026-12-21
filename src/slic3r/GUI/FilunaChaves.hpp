#pragma once

// Filuna — chaves das funções novas (roteiro do update 2.5.107, regra 2).
//
// Toda função nova da 2.5.107 fica atrás de uma chave. Com a chave desligada o programa se comporta exatamente como a
// 2.5.106. Quem liga é o servidor Filuna (/api/slicer/v1/chaves, por conta, plano e canal) ou, para teste interno, o
// arquivo de configuração do programa (filuna_chaves_local = {"nome": true}). Sem resposta do servidor e sem
// configuração, tudo fica desligado.
//
// Chaves desta versão (nomes estáveis, são a chave no servidor):
//   rede_modulo_marca      item 3: impressora achada na rede pede o módulo da marca e cai no IP quando não há
//   diagnosticar           item 4a: botão "Diagnosticar" na tela da impressora
//   suporte_proposta       item 4b: resultado do diagnóstico para a equipe e proposta de correção (Aceitar/Recusar)
//   perfis_fabricante      item 5: perfis de filamento publicados pelo fabricante
//   camera_ia              item 7: vigia da câmera no computador do cliente (só avisa)
//   camera_ia_beta         2.5.108: a mesma vigia para clientes, como beta e só com o aceite na tela (a 2.5.107 não
//                          conhece esta chave: ligar para todos não liga a vigia sem aviso nas versões antigas)
//   camera_ia_pausa        item 7: pausa automática (pronta, desligada nesta versão)
//   camera_ia_fotos        item 7: mandar fotos para treino (desligada até o cliente ligar)
//   detetive               2.5.118: Detetive das conexões da impressora, gatilhos automáticos e avisos (FilunaDetetive.cpp)
//   detetive_operador      2.5.118: o Detetive registra a câmera achada que o agente da marca não anunciou
//   motor_unico            2.5.120: motor do Orca em segundo plano, tela única do Filuna (FILUNA/MOTOR-ORCA-SEGUNDO-PLANO.md,
//                          seção 7). Desligada (0, estável) = controles e textos da 2.5.119; ligada (1, beta) = botões
//                          honestos (E1) e as etapas seguintes. Lida uma vez (motor_unico()), não no meio de um comando.
//   filuna_u1_regra        2.5.120: trava da Snapmaker U1 (Utils/FilunaGCodeSafety.hpp). 1 = regra nova A-D; 0 = regra até a
//                          2.5.119. DIFERENTE das outras: sem resposta do servidor (ou resposta sem a chave) vale a regra
//                          NOVA (FILUNA/MOTOR-ORCA-SEGUNDO-PLANO.md seção 14.3). Lida como a motor_unico (u1_regra_nova()).

#include <optional>
#include <string>

#include <nlohmann/json.hpp>

namespace Slic3r { namespace GUI { namespace FilunaChaves {

// A chave está ligada para esta conta (servidor) ou neste computador (configuração local)?
bool ligada(const std::string& nome);

// Chave "motor_unico" (2.5.120), guardada num std::atomic<bool>: lida na primeira consulta (ao abrir o programa) e de
// novo quando atualizar() começa (troca de conta) e termina (resposta do servidor). Nenhum comando relê a chave no meio.
bool motor_unico();

// Chave "filuna_u1_regra" (2.5.120): true = regra nova da trava da U1 (padrão, inclusive sem servidor); false = só quando
// o servidor (ou filuna_chaves_local) manda 0. Guardada num std::atomic<bool> como a motor_unico.
bool u1_regra_nova();

// Todas as chaves conhecidas com o estado atual: {"nome": true|false}.
nlohmann::json todas();

// Pergunta ao servidor de novo (em segundo plano). Chamado ao abrir o programa e quando a conta muda.
void atualizar();

// Ações das telas ("chaves.*"). Nada quando a ação não é daqui.
std::optional<nlohmann::json> acao(const std::string& nome, const nlohmann::json& dados);

}}} // namespace Slic3r::GUI::FilunaChaves
