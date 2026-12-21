# Prusa no Filuna (agente `filuna_prusalink`) — o que funciona de verdade

Versão 2.5.120, ramo `filuna/2.5.120-prusa`, 21/12/2026. Agente: `src/slic3r/Utils/FilunaPrusaLinkAgent.{hpp,cpp}`.
Escopo pedido pelo dono: só os modelos Prusa do catálogo do Filuna (57 entradas), agrupados por família de firmware.

Marcas usadas abaixo: **[PROVADO]** = conferido no código-fonte público da Prusa e/ou no teste de laboratório;
**[SUPOSIÇÃO]** = não conferido, precisa de impressora real; **[INFORMADO]** = documentação/README, sem código.

## 0. Resumo em palavras simples

- A Prusa conversa pela **PrusaLink** (rede local, senha da tela da impressora, usuário `maker`).
- Pela PrusaLink das impressoras novas (firmware Buddy: MINI, MK3.5, MK3.9, MK4, MK4S, XL, CORE One) dá para:
  **ver o estado, pausar, continuar, parar, ver os arquivos do pendrive, enviar arquivo e enviar-e-imprimir.**
- **Não dá** para: aquecer bico/mesa/câmara, zerar eixos, mover, extrudar, carregar/descarregar filamento, luz,
  ventiladores, velocidade, parada de emergência, pular peça e câmera. Isso não existe na API da rede local do Buddy
  (só pelo Prusa Connect, a nuvem da Prusa — fora do Filuna).
- O que mudou hoje no agente: pausar/continuar/parar agora devolvem o **resultado real** (código HTTP e motivo em
  português simples, prazo de 10 s); pedido da tela do Filuna que não existe devolve **"não existe"**
  (`ORCA_NETWORK_ERR_CMD_NOT_SUPPORTED`) sem mandar nada à impressora; a lista de arquivos funciona; o envio grava no
  armazenamento certo (pendrive no Buddy, `local` no Raspberry das MK3); e foi corrigido um risco: o **"só enviar"
  mandava `Print-After-Upload: ?0`, que firmware antigo da PrusaLink tratava como "imprimir"** — agora o cabeçalho só
  vai quando é para imprimir (o próprio Orca avisa disso em `src/slic3r/Utils/OctoPrint.cpp:1041-1043`).
- Nada disso foi testado em impressora real. Tudo foi testado contra um **PrusaLink falso** que imita o Buddy.

## 1. Modelos do catálogo por família

| Família | Modelos do catálogo (variações HF, MMU3, Input Shaper juntas) | Rede | Agente |
|---|---|---|---|
| **Buddy (32 bits, PrusaLink embutida)** | MINI & MINI+ (2), MK3.5/MK3.5S (2), MK3.9/MK3.9S (8), MK4 (5), MK4S (4), XL 1T/2T/5T (9), CORE One e CORE One L (8) | Ethernet ou Wi-Fi da própria impressora | `filuna_prusalink` — tabela 2 |
| Buddy [SUPOSIÇÃO] | Signature Oak, Signature Oak HF (2) | [SUPOSIÇÃO: mesma placa/firmware do CORE One; conferir na máquina] | `filuna_prusalink` |
| **8 bits com Raspberry Pi** | i3 MK3, MK3S/MK3S+ (8 entradas) e i3 MK2.5/MK2.5S (6) | Só com um Raspberry Pi ligado na placa rodando a PrusaLink em Python (README do Prusa-Link, linhas 3-14: MK2.5, MK2.5S, MK3, MK3S, MK3S+; firmware 3.14.0 ou mais novo) | `filuna_prusalink` (mesma API v1) — coluna "Raspberry" na tabela 2 |
| **8 bits sem rede** | i3 MK2S (3) | Não existe PrusaLink para a MK2S [INFORMADO: README do Prusa-Link não a lista] | Só fatiar e levar o arquivo no cartão SD |

Total: 40 + 2 + 14 + 3 = 57.

## 2. Tabela de capacidades

Fontes (baixadas em `/root/trabalho/lab-120-prusa/fontes/`):
- **Buddy**: `Prusa-Firmware-Buddy` commit `cf37f497cc034886fbd0d87f95111f624ae99c1c` (13/12/2026),
  `lib/WUI/link_content/prusa_link_api_v1.cpp` (todas as rotas `/api/v1`: só `storage`, `info`, `job`, `job/{id}`,
  `status`, `transfer`, `files`; o resto responde 404 — linhas 107-233) e `lib/WUI/link_content/prusa_link_api_octo.cpp`
  (rotas antigas: `settings`, `files`, `version`, `job`, `printer` só leitura, `download`).
- **Spec**: `Prusa-Link-Web/spec/openapi.yaml` (1703 linhas): `/api/v1/job/{id}/pause|resume|continue`, `/api/v1/files`,
  `/api/v1/cameras*` (câmera é da PrusaLink do Raspberry, ver abaixo).
- **Raspberry (MK3/MK2.5)**: `Prusa-Link` commit `f9c30a56109688ed5669c430b9dd2a595d57adf9` (17/12/2026),
  `prusa/link/web/controls.py` e `prusa/link/web/cameras.py`.
- **Prusa Connect (nuvem, fora do Filuna)**: `Prusa-Firmware-Buddy/src/connect/command.cpp:165-199` (`SET_VALUE`,
  `CANCEL_OBJECT`, `Gcode`…) — só pela conta Prusa, não pela rede local.
- **Teste**: `tests/slic3rutils/test_filuna_prusa_link.cpp` + `/root/trabalho/lab-120-prusa/prusalink_falso.py`.

| Controle | Buddy: existe? | Chamada exata (Buddy) | Prova | Raspberry (MK3/MK2.5) | No agente hoje | Precisa de impressora real? |
|---|---|---|---|---|---|---|
| bico | ✘ | — | `prusa_link_api_v1.cpp:107-233` não tem rota; `prusa_link_api_octo.cpp` `printer` é só GET | ✔ `POST /api/printer/tool {"command":"target","targets":{"tool0":T}}` (`controls.py:175-196`) | "não existe" (-7010) | Não para o ✘. Raspberry: sim, e precisa da confirmação da E2 |
| mesa | ✘ | — | idem | ✔ `POST /api/printer/bed {"command":"target","target":T}` (`controls.py:218-232`) | "não existe" | idem |
| câmara | ✘ | — | idem; só Connect `ChamberTargetTemp` (`command.cpp:448`) | ✘ | "não existe" | Não |
| home | ✘ | — | idem | ✔ `POST /api/printer/printhead {"command":"home"}` só parada (`controls.py:159-163`) | "não existe" | Raspberry: sim |
| mover | ✘ | — | idem | ✔ `printhead {"command":"jog"}`; Z só parada (`controls.py:145-157`) | "não existe" | Raspberry: sim |
| extrudar | ✘ | — | idem | ✔ `tool {"command":"extrude"}`, bico quente e sem imprimir (`controls.py:198-204`) | "não existe" | Raspberry: sim |
| recuar | ✘ | — | idem | ✔ mesmo `extrude` com valor negativo [SUPOSIÇÃO] | "não existe" | Raspberry: sim |
| carregar | ✘ | — | idem | ✘ (sem rota em `controls.py`) | "não existe" | Não |
| descarregar | ✘ | — | idem | ✘ | "não existe" | Não |
| luz | ✘ | — | idem; só Connect `ChamberLedIntensity` (`command.cpp:456`) | ✘ | "não existe" | Não |
| ventilador | ✘ | — | idem | ✘ (sem rota) | "não existe" | Não |
| ventilador_aux | ✘ | — | idem | ✘ | "não existe" | Não |
| ventilador_caixa | ✘ | — | idem; só Connect `ChamberFanPwmTarget` (`command.cpp:450`) | ✘ | "não existe" | Não |
| velocidade | ✘ | — | idem | ✔ `printhead {"command":"speed"}` → `M220` (`controls.py:108`, `:166-167`) | "não existe" | Raspberry: sim |
| pausar | ✔ | `PUT /api/v1/job/{id}/pause` → 204; 409 se não está imprimindo; 404 se o número mudou | `prusa_link_api_v1.cpp:68-75`, `:124-147`; spec `/api/v1/job/{id}/pause`; teste [lab] | ✔ mesma rota | ✔ resposta real | Sim (conferir na impressora com alguém presente) |
| continuar | ✔ | `PUT /api/v1/job/{id}/resume` → 204; 409 se não está pausada | `prusa_link_api_v1.cpp:77-84`; teste [lab] | ✔ | ✔ resposta real | Sim |
| parar | ✔ | `DELETE /api/v1/job/{id}` → 204; 409 se não há impressão | `prusa_link_api_v1.cpp:54-66`; teste [lab] | ✔ | ✔ resposta real | Sim |
| emergência | ✘ | — (parar não é parada de emergência) | sem rota | ✘ | "não existe" | Não |
| pular_peca | ✘ | — | só Connect `CANCEL_OBJECT` (`command.cpp:198`) | ✘ | "não existe" | Não |
| arquivos | ✔ | `GET /api/v1/files/{armazenamento}/` (lista `children`, `PRINT_FILE`, `display_name`, `m_timestamp`) | `prusa_link_api_v1.cpp:179-213`, `nhttp/file_info.cpp:97-165`; teste [lab] | ✔ (`/local`) | ✔ vai para `Filuna::set_arquivos` (cartão) | Sim (nome longo e pendrive real) |
| câmera | ✘ | — (`/api/v1/cameras` dá 404 no Buddy) | sem rota em `prusa_link_api_v1.cpp`; a câmera Buddy3D fala com o Prusa Connect [SUPOSIÇÃO: conferir se a câmera tem vídeo local] | ✔ `GET /api/v1/cameras/snap` (JPEG, com Digest) (`cameras.py:30-80`) | Não ligado (pedido 4) | Sim |
| enviar_e_imprimir | ✔ | `PUT /api/v1/files/{armazenamento}/{nome}` + `Print-After-Upload: ?1` + `Overwrite: ?1` → 201 | spec `files` PUT; `prusa_link_api_v1.cpp:193-209`; teste [lab] | ✔ (`/local`) | ✔ | Sim |
| só enviar | ✔ | mesmo PUT **sem** `Print-After-Upload` | idem; firmware antigo imprimia com `?0` (`OctoPrint.cpp:1041-1043`); teste [lab] com "firmware antigo" | ✔ | ✔ (corrigido hoje) | Sim |
| imprimir arquivo guardado | ✔ | `POST /api/v1/files/{armazenamento}/{nome}` → 204; 409 se ocupada | `prusa_link_api_v1.cpp:223-226`; teste [lab] | ✔ | ✔ | Sim |

Autenticação [PROVADO]: Digest sem `qop`, `realm="Printer API"`, usuário `maker`, resposta = md5(HA1:nonce:HA2)
(`nhttp/status_page.cpp:98`, `nhttp/req_parser.cpp:327-349`, `:400-412`); nonce vencido volta 401 com `stale` e o agente
repete uma vez com o novo (provado no laboratório com nonce trocando a cada 3 pedidos). Chave de API (`X-Api-Key`) para
firmware antigo continua aceita quando o usuário fica vazio. A senha é do cliente: não vai a registro nenhum — o
registro do agente só leva ação, código HTTP e motivo (`guardar()`), e o teste confere que a senha não aparece.

## 3. Como o agente separa "pedido da tela" de "comando automático"

`FilunaPrusaLinkAgent::classificar()`:
- `{"filuna": {"command": tipo}}` (vem de `controle()` em `GUI/FilunaDispositivos.cpp`): `pausar/continuar/parar/arquivos/
  diagnostico` são feitos; **qualquer outro tipo devolve `ORCA_NETWORK_ERR_CMD_NOT_SUPPORTED` (-7010)** e nada é mandado.
- `{"print": {"command": "pause"|"resume"|"stop"}}` (botões "Controle local", `MachineObject::command_task_*`): feitos.
- Todo o resto (`pushing`, `gcode_line`, `get_version`, `system`…): silêncio (`BAMBU_NETWORK_SUCCESS`), como antes —
  devolver "não suportado" aqui abria a janela do Orca a cada comando automático.

Resultado de cada pedido real: `ultimo_resultado()` = `{acao, http, ok, motivo}`; `http` = 0 sem resposta em 10 s,
-1 quando nada foi mandado. Códigos de retorno: sucesso 0; sem resposta `BAMBU_NETWORK_ERR_TIMEOUT` (-17); recusa
`BAMBU_NETWORK_ERR_SEND_MSG_FAILED` (-4); envio recusado `BAMBU_NETWORK_ERR_FTP_UPLOAD_FAILED` com o motivo simples.

## 4. Testes (o que foi e o que NÃO foi testado)

Compilado só o teste (sem o programa): `/root/trabalho/lab-120-prusa/compilar-teste.sh`; rodado com
`/root/trabalho/lab-120-prusa/rodar-teste.sh` (dois PrusaLink falsos em 127.0.0.1: Buddy com nonce curto e "firmware
antigo", e Raspberry com `/local`; senha sorteada a cada rodada).

Testado [PROVADO no laboratório]: classificação dos pedidos; motivos sem número de código; escolha do armazenamento
(Buddy `usb`/`internal`, Raspberry `local`); lista de arquivos; conectar com Digest; senha errada; impressora desligada
(resposta 0 e motivo "não respondeu"); pausar parada (nada enviado); bico/mover pela tela (-7010, **nenhum** pedido chega
à impressora); `gcode_line` automático (silêncio, nenhum pedido); enviar e imprimir; pausar 204; pausar de novo 409;
continuar; parar com número de trabalho trocado (404 → confere → 204); arquivos; só enviar sem começar a imprimir
**mesmo com o "firmware antigo"**; imprimir arquivo guardado (204) e com impressora ocupada (409); envio no Raspberry vai
para `/local`; senha fora dos registros.

NÃO testado: nenhuma impressora real; a tela do Filuna com este agente (o programa não foi compilado inteiro); Signature
Oak; MK3 com Raspberry de verdade; nomes com acento num pendrive real; pendrive ausente (404) numa impressora real;
estado `ATTENTION` durante pausa.

## 5. Pedidos para arquivos compartilhados (não mexi neles)

1. **`Utils/FilunaControles.hpp` (E1)** — depois da E1, se a tela tiver o botão "arquivos" para a Prusa:
   ```cpp
   {"filuna_prusalink", {"arquivos"}},
   ```
   em `CONTROLES_HONESTOS` (hoje a E1 prevê entrada vazia; `nao_existem` continua os 11 de `TODOS`, porque `arquivos`
   não está em `TODOS`). O caso de teste da E1 para `filuna_prusalink` passa a esperar `controles == {"arquivos"}`.
2. **`GUI/FilunaDispositivos.cpp`, `controle()`** — o retorno -7010 hoje vira "A impressora não aceitou o comando
   (-7010)". E o `publish_json` abre a janela do Orca para -7010 (`GUI/DeviceManager.cpp:2869-2871`). Trocar a última
   chamada por:
   ```cpp
   } else
       r = o->local_publish_json(json{{"filuna", f}}.dump(), 1); // sem a janela do Orca
   if (r == ORCA_NETWORK_ERR_CMD_NOT_SUPPORTED)
       return {{"erro", "Este controle não existe nesta impressora."}, {"nao_existe", true}};
   ```
   (`local_publish_json` é público: `GUI/DeviceManager.hpp:911`.)
3. **E3 — guarda de resultados** (`Utils/FilunaResultados.hpp`, quando existir): o agente já tem o lugar certo; uma
   linha em `FilunaPrusaLinkAgent::guardar()`:
   ```cpp
   Filuna::set_resultado(m_dev_id, acao, ok, motivo);
   ```
   e a tela (`FilunaDispositivos.cpp:1918-1927`) passa a mostrar o motivo em vez de "(" + código + ")".
4. **Câmera da MK3 com Raspberry** (`/api/v1/cameras/snap`, JPEG com Digest): o repasse de câmera
   (`Utils/FilunaCameraRelay.hpp`) não sabe fazer Digest. Se o dono quiser, o agente pode buscar a foto e entregar
   ao repasse local — precisa de uma função nova no repasse para receber foto pronta. Não feito.
5. **Controles da MK3/MK2.5 com Raspberry** (bico, mesa, home, mover, extrudar, velocidade — tabela 2): existem na API
   do Raspberry, mas a lista de controles é por agente, não por modelo. Precisaria de: (a) o agente saber que é
   Raspberry (`/api/version` → `server` 0.x e armazenamento `/local`), (b) uma lista por família em
   `FilunaControles.hpp`, (c) a confirmação da E2 antes de mover/aquecer. Não feito (sem impressora para testar).

## 6. O que precisa de impressora real (com alguém presente)

1. MK4/MK4S/CORE One/XL/MINI: pausar, continuar e parar durante uma impressão de teste; conferir o motivo do 409.
2. Enviar com nome com acento e espaço; lista de arquivos com nomes longos (`display_name`).
3. "Só enviar" no firmware atual e num firmware antigo: a impressão **não** pode começar.
4. Impressora sem pendrive: o envio deve dar "não achou o pendrive".
5. Signature Oak: confirmar que é Buddy e responde em `/api/v1/status`.
6. MK3S+ com Raspberry: conexão, envio para `/local`, pausar/continuar/parar.
7. Câmera Buddy3D: confirmar que não há vídeo pela rede local (só Prusa Connect).
