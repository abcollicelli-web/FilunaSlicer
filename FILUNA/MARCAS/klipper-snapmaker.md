# Snapmaker U1 e família Klipper/Moonraker no Filuna — 2.5.120

Ramo `filuna/2.5.120-snapmaker` (base `f49ab70318`). Agente desta marca: Snapmaker U1 e o Moonraker genérico.
A Qidi tem agente próprio (`wt-120-qidi`); a Creality também. Este documento diz o que mudou no
`MoonrakerPrinterAgent` (a base dos três) e como as classes filhas recebem o resultado real.

Marcas usadas: **[TESTADO]** = rodou no laboratório (sem impressora); **[LIDO]** = conferido lendo código ou firmware
público; **[SUPOSIÇÃO]** = precisa de teste na impressora real, com alguém presente.

Escopo de modelos (catálogo do Filuna, `/root/trabalho/catalogo-modelos-120.txt`, seção "snapmaker"): só a **U1** roda
Klipper/Moonraker. A250, A350 (todas as variantes BKit/QSKit/Dual), Artisan e J1 **não conectam pelo agente Klipper**
(não têm Moonraker; usam o protocolo próprio da Snapmaker/Luban). Ficam numa linha só na tabela da seção 4.

---

## 1. Resumo em palavras simples

1. **Resposta real do Klipper (E3, parte Klipper) — feito e testado no laboratório.** Antes, o agente dizia "deu certo"
   antes de o Klipper executar, e o motivo da recusa se perdia. Agora ele espera a resposta (com prazo), guarda o
   resultado de cada pedido e devolve o motivo em português simples ("Zere os eixos antes (botão Home).").
   Nada trava a tela: o pedido volta na hora e o resultado chega depois.
2. **Pedido da tela do Filuna que a impressora não tem** (`{"filuna": {...}}`) agora responde "não existe"
   (`ORCA_NETWORK_ERR_CMD_NOT_SUPPORTED`). Pedidos automáticos do motor do Orca continuam calados, para não abrir janela
   do Orca.
3. **Controles novos no agente, só quando a configuração do Klipper tem a peça:** luz (`SET_LED`/`SET_PIN`),
   ventilador da câmara e auxiliar (`SET_FAN_SPEED`), extrudar/recuar (com o estado de extrusão restaurado). A tela
   ainda não os mostra para Klipper: pedido na seção 3.
4. **Trava da U1 (relatório R1):** os 1.016 alarmes dos 18 G-codes oficiais são **todos falsos**: em nenhum a cabeça
   passa abaixo do que já foi impresso (folga mínima 0,000 mm, ou seja, na mesma altura ou acima). E a regra de hoje
   **deixa passar** uma batida de verdade fora das "janelas" (caso S1). Regra corrigida proposta e testada no
   laboratório (seção 5); **não aplicada** (o arquivo é de outro agente).
5. **Envio da U1 pela Farm x pelo Imprimir:** diferenças listadas na seção 6. A Farm não tem a trava; seção 5.6 diz
   como ligar a conferência única.

---

## 2. O que mudou no `MoonrakerPrinterAgent` (para Qidi, Creality e Snapmaker)

Arquivos: `src/slic3r/Utils/MoonrakerPrinterAgent.{hpp,cpp}`. A `SnapmakerPrinterAgent` não mudou: herda tudo.

### 2.1 Antes [LIDO no `f49ab70318`]

- `gcode_line`: devolvia `SUCCESS` na hora e o ack só dizia `success/failed` (`MoonrakerPrinterAgent.cpp:1330-1354`).
- `set_bed_temp`, `set_nozzle_temp`, `home`, `pause`, `resume`, `stop`: sem resultado nenhum (`:1368-1391`, `:2558-2574`).
- O texto do erro do Klipper era jogado fora (`:1525-1546`); o texto do curl (que pode trazer o IP) ia para o registro.
- Prazo fixo de 10 s: um `G28` que demora mais virava "falhou" mesmo dando certo.

### 2.2 Agora [TESTADO]

| Peça | Onde | O que faz |
|---|---|---|
| `struct RespostaKlipper` | `.hpp` (público) | `estado` (`Feito`, `Recusou`, `SemResposta`, `SemConexao`, `NaoExiste`), `http`, `motivo` (frase para a tela), `texto_klipper` (original, só para o registro) |
| `ler_resposta_klipper(http, corpo, erro_rede)` | `.cpp:1516` | Lê `{"error":{"message":...}}` do Moonraker; HTTP 0 = rede (só o número do erro do curl é lido: 28 = sem resposta, outros = sem conexão; o endereço nunca é guardado) |
| `motivo_em_portugues(texto)` | `.cpp:1482` | "Must home axis first" → "Zere os eixos antes (botão Home)."; "Extrude below minimum temp" → "Aqueça o bico antes de extrudar (mínimo de 170 °C)."; "Move out of range" → "Esse movimento passa do limite da impressora."; temperatura fora do limite; comando desconhecido; parada de emergência; Klipper parado/não pronto; pausa; ocupada; o resto → "A impressora recusou o comando." |
| `prazo_do_gcode(gcode)` | `.cpp:1571` | 120 s para `G28`, `M109`, `M190`, `PAUSE`, `RESUME`, `CANCEL_PRINT`, malha/nivelamento e macros de filamento; 15 s para o resto (o Moonraker só responde quando o Klipper termina) |
| `resultado_do_pedido(dev_id, pedido)` | `.cpp:1584` (estático) | O último resultado guardado: `{}` (não existe), `{"estado":"esperando",...}` ou `{"pedido","comando","estado","ok","motivo","em"}`. Guarda os 200 últimos de todas as impressoras. |
| `enviar_com_resposta(...)` | `.cpp:1642` (privado) | Grava "esperando", manda o G-code e, na resposta, grava o resultado. Para `gcode_line`, quando o Moonraker respondeu (HTTP ≠ 0), entrega também o mesmo ack `{"print": ...}` de antes, agora com `reason`, junto de `{"filuna_resultado": {...}}`. Sem resposta da rede não entrega mensagem: toda mensagem marca a impressora como viva no `MachineObject` (`last_update_time`, `GUI/DeviceManager.cpp:2970`, usado em `is_connected`, `:2771`). Copia as funções de entrega na hora do pedido (não usa `this` na volta). |
| `handle_filuna(...)` | `.cpp:1696` (privado) | Pedidos `{"filuna": {"command": ...}}` da tela: `extrudar`, `recuar`, `luz`, `ventilador_caixa`, `ventilador_aux`. O resto → resultado `nao_existe` e retorno `ORCA_NETWORK_ERR_CMD_NOT_SUPPORTED`. O diagnóstico (`"diagnostico"`) continua como antes. |
| `capacidades_dos_objetos(objetos)` / `capacidades_filuna()` | `.cpp:1591` | A partir de `/printer/objects/list`: `luz` (`led <nome>` ou `output_pin <nome>` com "light/lamp/luz/led" no nome, sem LED de estado), `ventilador_caixa` (`fan_generic` com cavity/chamber/exhaust/enclosure/caixa), `ventilador_aux` (`fan_generic` com aux/side), `extrudar` (tem `extruder`) |
| `gcode_extrudar(mm)` | `.cpp:1634` | `SAVE_GCODE_STATE NAME=filuna_extrudar` / `M83` / `G1 E±mm F300` / `RESTORE_GCODE_STATE NAME=filuna_extrudar` (volta ao M82/M83 de antes; F300 = 5 mm/s, a mesma velocidade da macro de extrusão da U1) |
| `send_gcode_async` (base) | `.cpp:1867` | Mesma assinatura virtual de antes. Prazo pelo `prazo_do_gcode` (ou `prazo_gcode_teste`). Se o `on_result` for um `RetornoDetalhado`, entrega a `RespostaKlipper` inteira; senão, `on_result(bool)` como antes. Registro sem o texto do curl. |
| Registro sem endereço | `send_gcode_sync`, `upload_gcode`, `send_jsonrpc_command` | O texto do curl (que traz "Failed to connect to <IP>") saiu do registro; fica só o estado e o código HTTP. O caminho de envio não mudou. |

Comandos que o motor do Orca manda e o agente não traduz (`print.command` desconhecido): continuam respondendo
`SUCCESS` calado (`.cpp:1449`). Devolver "não existe" ali abriria a janela do Orca
(`MachineObject::publish_json` → `show_unsupported_dlg`, `GUI/DeviceManager.cpp:2869-2871`).

### 2.3 Como as classes filhas recebem o resultado real

- **Snapmaker (U1):** herda tudo; nada a fazer.
- **Qidi:** herda `handle_request`/`send_gcode_async`. Os controles da tela, pausar/continuar/parar e temperatura já
  voltam com resultado real. O `send_gcode_sync` que a Qidi usa no envio (`QidiPrinterAgent.cpp:126`) não mudou de
  comportamento (só o registro). Para luz/ventiladores da Qidi, `capacidades_dos_objetos` já reconhece
  `output_pin caselight`, `fan_generic chamber_fan`/`chamber_circulation_fan` e `fan_generic auxiliary_cooling_fan`
  [SUPOSIÇÃO sobre os nomes na Qidi; o agente da Qidi confere no firmware dela].
- **Creality (`CrealityPrintAgent`):** sobrescreve `send_gcode_async` e embrulha o `on_result` num lambda próprio
  (`CrealityPrintAgent.cpp:552-575`). Continua funcionando: recebe feito/recusou, mas **sem o motivo do Klipper** e,
  quando o Moonraker recusa (HTTP 400), ainda tenta o canal 9999. **Pedido para o agente da Creality:** passar o
  `on_result` adiante sem embrulhar quando o Moonraker respondeu (HTTP ≠ 0), por exemplo:
  ```cpp
  // dentro de CrealityPrintAgent::send_gcode_async
  auto det = on_result.target<RetornoDetalhado>();
  auto fn  = std::make_shared<AoResponderKlipper>([ip, api_key, gcode, on_result, det](const RespostaKlipper& r) {
      if (r.ok() || r.http != 0 || ip.empty()) {           // o Moonraker respondeu: vale a resposta dele
          if (det && det->fn && *det->fn) (*det->fn)(r); else if (on_result) on_result(r.ok());
          return;
      }
      /* ... canal 9999 como hoje ... */
  });
  MoonrakerPrinterAgent::send_gcode_async(dev_id, gcode, RetornoDetalhado{fn});
  ```
- **Qualquer filha nova** que quiser o motivo: chamar `send_gcode_async(dev, gcode, RetornoDetalhado{fn})`.

---

## 3. Como a tela recebe o resultado (contrato) e pedidos para os arquivos de outros agentes

### 3.1 Contrato

1. A tela manda o pedido com um número **único** de pedido:
   - G-code de controle: `{"print": {"command": "gcode_line", "param": "<G-code>", "sequence_id": "<pedido>"}}`
   - Controles novos: `{"filuna": {"command": "luz"|"ventilador_caixa"|"ventilador_aux"|"extrudar"|"recuar", "pedido": "<pedido>", ...}}`
     (`ligar` para luz; `valor` 0–100 para ventiladores; `mm` 1–50 para extrudar/recuar, padrão 10)
2. O retorno imediato só diz se o pedido saiu (`0`) ou se não existe (`-7010`). **Não é o resultado.**
3. O resultado: `MoonrakerPrinterAgent::resultado_do_pedido(dev_id, pedido)` (busca, de qualquer linha; **é a fonte
   certa para todos os pedidos**). Para `gcode_line` com resposta do Moonraker chega também a mensagem
   `{"print": {..., "result", "reason"}, "filuna_resultado": {"pedido","comando","estado","ok","motivo","em"}}` pelo
   caminho das outras mensagens do agente (`on_local_message_fn`, na linha da tela quando há `queue_on_main_fn`).
4. Estados: `esperando` → `feito` | `recusou` | `sem_resposta` | `sem_conexao` | `nao_existe`. Textos prontos em
   `motivo`. Se ficar em `esperando` além de 125 s, a tela deve dizer "A impressora não respondeu. Confira na tela
   dela." (o Http não chama ninguém numa resposta 3xx; caso raro).

### 3.2 Pedidos (não mexi nestes arquivos)

**Pedido para a tela / etapa E3 (`GUI/FilunaDispositivos.cpp`, `controle()`, `:2017-2025` no `f49ab70318`):**
```cpp
// Klipper: número de pedido único em vez de "0", e o resultado vem depois
static std::atomic<unsigned> seq_klipper{1};
const std::string pedido = "fil" + std::to_string(seq_klipper++);
r = o->publish_json(json{{"print", {{"command", "gcode_line"}, {"param", g}, {"sequence_id", pedido}}}}, 1);
if (r != 0) return {{"erro", "A impressora não aceitou o comando (" + std::to_string(r) + ")."}};
return {{"ok", true}, {"pedido", pedido}, {"esperando", true}};
// + um tipo novo "dispositivos.resultado" que devolve MoonrakerPrinterAgent::resultado_do_pedido(dev_id, pedido)
```
E no `web/dispositivo.html:604-609`: com `esperando`, mostrar "Pedido enviado — esperando a impressora…" e perguntar o
resultado a cada 1 s até sair de `esperando` (mostra `motivo` quando `ok` = falso).

**Pedido para a etapa E1/E7 (`Utils/FilunaControles.hpp` / `CONTROLES` em `FilunaDispositivos.cpp:123-127`):**
para `snapmaker` e `moonraker`, mostrar `luz`, `ventilador_caixa`, `ventilador_aux` **só** quando
`capacidades_filuna()` do agente conectado tiver a chave (o cartão pode ler isso por
`dynamic_cast<MoonrakerPrinterAgent*>(o->get_agent())`); e esses tipos devem ir como `{"filuna": f}` (com `pedido`),
não como `gcode_line`. Para a U1 hoje isso dá: luz e ventilador da câmara; **sem** ventilador auxiliar.

**Pedido para a etapa E4 (extrudar):** para Klipper, mandar `{"filuna": {"command": "extrudar"|"recuar", "mm": 10,
"pedido": ...}}`. O agente já recusa durante impressão e com o bico (ferramenta 0) abaixo de 170 °C; com outra
ferramenta ativa quem recusa é o próprio Klipper (`min_extrude_temp`), e a frase é a mesma. A confirmação com o nome
da impressora e o limite de 6 por minuto continuam na tela.

**Janela do Orca:** `{"filuna": ...}` que não existe devolve `-7010`, e `MachineObject::publish_json` abre a janela do
Orca nesse código (`GUI/DeviceManager.cpp:2869-2871`). **Pedido para a tela:** mandar `{"filuna": ...}` pelo agente
direto (`o->get_agent()->send_message(dev_id, json, 1, 0)`), ou nunca mandar um tipo fora de `capacidades_filuna()`.
(A Anycubic já devolve `-7010` pelo mesmo caminho hoje.)

---

## 4. Tabela de capacidades

Legenda da coluna "existe?": **sim** / **não** / **só com macro** / **sim (agente)** = o agente faz, a tela ainda não
mostra (pedido 3.2).

### 4.1 Snapmaker U1 (Klipper da Snapmaker, firmware público `github.com/Snapmaker/u1-klipper`, versão 2.2.0, cópia
local `/root/trabalho/u1-klipper`; configuração de fábrica `lava/printer.cfg` + `lava/fluidd.cfg`)

| controle | existe? | comando exato | prova | impressora real? |
|---|---|---|---|---|
| bico | sim | `M104 S<t>` (tela) / `SET_HEATER_TEMPERATURE HEATER=extruder TARGET=<t>` (motor) | `FilunaDispositivos.cpp:130-161`; `MoonrakerPrinterAgent.cpp` (`set_nozzle_temp`); resposta real [TESTADO] | sim (4 bicos: só o ativo/T0 é acompanhado) |
| mesa | sim | `M140 S<t>` / `SET_HEATER_TEMPERATURE HEATER=heater_bed TARGET=<t>` | idem; teste `f6` [TESTADO] | não |
| câmara | não (só lê) | — | `lava/printer.cfg:276` `[temperature_sensor cavity]`, sem aquecedor | não |
| home | sim | `G28` (prazo 120 s) | teste `f1` [TESTADO] | sim (tempo do G28 da U1) |
| mover | sim | `G91` / `G1 X.. F3000` / `G90` | teste `f2` (recusa "Must home axis first") [TESTADO] | sim (texto exato da recusa) |
| extrudar | sim (agente) | `SAVE_GCODE_STATE NAME=filuna_extrudar` / `M83` / `G1 E10.0 F300` / `RESTORE_GCODE_STATE ...` | teste `f8`; a U1 tem `_CLIENT_EXTRUDE` e `CONTROL_EXTRUDE_ACTION` (`lava/fluidd.cfg:674`, `:1327`) | **sim** (bico quente e frio, alguém presente) |
| recuar | sim (agente) | igual com `G1 E-10.0 F300` | idem | **sim** |
| carregar | só com macro | `AUTO_FEEDING EXTRUDER=<n>` / `MANUAL_FEEDING EXTRUDER=<n>` (módulo de alimentação) | `lava/fluidd.cfg:732`, `:762` | **sim** — não ligado: a macro mexe no alimentador e pode aquecer |
| descarregar | só com macro | `INNER_FILAMENT_UNLOAD` (vai à posição de descarte, **aquece a 250 °C**, corta) | `lava/fluidd.cfg:714-730` | **sim** — não ligado (aquece e move sozinha; é macro interna) |
| luz | sim (agente) | `SET_LED LED=cavity_led WHITE=1` / `WHITE=0` | `lava/printer.cfg:297` `[led cavity_led]`; teste de capacidades [TESTADO] | sim |
| ventilador | sim | `M106 S<0-255>` (peça, ferramenta ativa) | `FilunaDispositivos.cpp:130-161`; `lava/printer.cfg:678` `[fan]` | não |
| ventilador_aux | não | — (a U1 não tem `fan_generic` auxiliar; `M106 P2` é o da câmara) | `lava/printer.cfg:678-686` (`aux_cool_fan: cavity_fan`, `aux_cool_fan_id: 2`) | — |
| ventilador_caixa | sim (agente) | `SET_FAN_SPEED FAN=cavity_fan SPEED=<0.00-1.00>` | `lava/printer.cfg:283` `[fan_generic cavity_fan]` | sim (a impressão pode retomar o controle pelo `M106 P2`) |
| velocidade | sim | `M220 S50/100/124/166` | `FilunaDispositivos.cpp:130-161` | não |
| pausar | sim | `PAUSE` (prazo 120 s) | `lava/fluidd.cfg:54` `[pause_resume]`; teste `f7` [TESTADO] | sim |
| continuar | sim | `RESUME` | idem | sim |
| parar | sim | `CANCEL_PRINT` (macro da U1) | `lava/fluidd.cfg:279` | sim |
| emergência | sim | `M112` | `FilunaDispositivos.cpp:130-161` | não (não testar à toa: exige reiniciar o firmware) |
| pular_peca | sim | `EXCLUDE_OBJECT NAME=<objeto>` | `lava/printer.cfg:3` `[exclude_object]`; `GUI/FilunaImpressao.cpp:1790` | sim |
| arquivos | não (na tela) | a API tem `/server/files/list?root=gcodes` | Moonraker; a tela não mostra para Klipper | — |
| câmera (como chega) | sim | foto `/server/files/camera/monitor.jpg`, acordada e entregue como MJPEG pelo repasse local (`FilunaCameraRelay`) | `SnapmakerPrinterAgent.cpp:264-267` | sim (já em uso) |
| enviar_e_imprimir | sim | Imprimir: `PrintHost` Moonraker com a trava; Farm: `start_local_print` do agente, **sem** trava | seção 6 | sim |

Purificador (`[purifier]`, `SET_PURIFIER`, `lava/printer.cfg:301`): existe na U1, não há controle na tela. Fora do
escopo.

### 4.2 Klipper/Moonraker genérico (`moonraker`)

| controle | existe? | comando exato | prova | impressora real? |
|---|---|---|---|---|
| bico, mesa, home, mover, ventilador, velocidade, emergência | sim | os mesmos da U1 (`M104`, `M140`, `G28`, `G91/G1/G90`, `M106`, `M220`, `M112`) | `FilunaDispositivos.cpp:130-161`; Klipper G-Codes (klipper3d.org/G-Codes.html) | não |
| câmara | não | — (Klipper não tem padrão; `heater_generic` varia) | — | — |
| extrudar / recuar | sim (agente) | `gcode_extrudar(±10)` | Klipper `SAVE_GCODE_STATE`/`RESTORE_GCODE_STATE` (G-Codes.html) | sim |
| carregar / descarregar | só com macro | `LOAD_FILAMENT` / `UNLOAD_FILAMENT` quando o cliente tem a macro (não é padrão do Klipper) | — | **sim**; não ligado |
| luz | sim (agente), se houver | `SET_LED LED=<nome> WHITE=1` ou `SET_PIN PIN=<nome> VALUE=1` | `capacidades_dos_objetos` [TESTADO]; Klipper `SET_LED`/`SET_PIN` | sim |
| ventilador_aux / ventilador_caixa | sim (agente), se houver | `SET_FAN_SPEED FAN=<nome> SPEED=<0-1>` | idem; Klipper `[fan_generic]` | sim |
| pausar / continuar / parar | sim | `PAUSE` / `RESUME` / `CANCEL_PRINT` (precisam de `[pause_resume]` e da macro `CANCEL_PRINT`) | Klipper docs; resposta real [TESTADO] | sim |
| pular_peca | sim, se `[exclude_object]` | `EXCLUDE_OBJECT NAME=<objeto>` | `GUI/FilunaImpressao.cpp:1790` | sim |
| arquivos | não (na tela) | `/server/files/list` | — | — |
| câmera | sim, se listada | `/server/webcams/list` (stream/snapshot) | `MoonrakerPrinterAgent.cpp` (câmeras do Moonraker) | sim |
| enviar_e_imprimir | sim | `PrintHost` Moonraker | seção 6 | sim |

### 4.3 Snapmaker A250 / A350 (todas as variantes) / Artisan / J1

**Não conectam pela rede pelo agente Klipper.** Não rodam Klipper/Moonraker; a rede delas é o protocolo próprio da
Snapmaker (Luban). O Filuna não tem agente para esse protocolo hoje; elas imprimem por arquivo (USB/cartão) ou pelo
Luban. Nenhum controle remoto. Sem pesquisa longa, a pedido do dono.

---

## 5. Trava da U1 — relatório R1 e regra corrigida (proposta, NÃO aplicada)

> **Atualização (etapa "Trava", 2.5.120):** a regra A–D foi aplicada em `FilunaGCodeSafety.hpp` atrás da chave
> `filuna_u1_regra` (padrão: regra nova), e a Farm passou a conferir antes de enviar. Ver
> `FILUNA/MOTOR-ORCA-SEGUNDO-PLANO.md`, seção 14.

Laboratório: `/root/trabalho/lab-120-snapmaker/r1/`. O programa `r1.cpp` inclui o `FilunaGCodeSafety.hpp` **do
worktree, sem cópia** (regra atual). `gerar_regras.py` gera duas cópias só de laboratório: a regra atual sem o limite
de 32 colisões (para contar todas) e a regra proposta. Saída completa: `r1-resumo.txt`, `r1-detalhe.txt` (todas as
colisões com 4 linhas antes e 3 depois), `sinteticos.txt`. [TESTADO]

### 5.1 Resultado nos 18 G-codes

`/srv/filuna-homolog/res/paridade-snapmaker/casos/{073,075,076}/{cubo,cores}-{oficial-A,oficial-B,compilado}/plate_1.gcode`.
Oficial-A, oficial-B e compilado dão **exatamente** o mesmo resultado em todos os casos.

| caso | regra atual | colisões (todas) | folga Z − topo | por que o deslocamento foi conferido | regra proposta |
|---|---|---|---|---|---|
| 073 cubo (×3) | Pass | 0 (0 deslocamentos conferidos) | — | nenhum: sem troca de ferramenta, nada é conferido | Pass (2.370 conferidos) |
| 073 cores (×3) | **Block** | 690 | 0,000 a 0,200 (53 acima, 637 na mesma altura) | 690 depois de troca de ferramenta | Pass (9.049 conferidos) |
| 075 cubo (×3) | Pass | 0 | — | nenhum | Pass (453) |
| 075 cores (×3) | **Block** | 186 | 0,000 a 0,100 (3 acima, 183 na mesma altura) | 186 depois de troca | Pass (1.786) |
| 076 cubo (×3) | **Block** | 1 | 0,000 | cauda final (depois do último "stop printing object") | Pass (461) |
| 076 cores (×3) | **Block** | 139 | 0,000 | 138 depois de troca, 1 cauda final | Pass (1.756) |

**Nenhuma das 1.016 colisões por arquivo-variante tem o bico abaixo do topo já impresso** (menor folga 0,000 mm).

### 5.2 Explicação, linha por linha, dos três tipos de alarme

1. **Troca de ferramenta, deslocamento com Z-hop por cima de outro cubo** (073 e 075 "cores").
   `073/cores-oficial-A`, `T3` na linha 57265, depois:
   ```
   57280: G1 Z1.9 F30000
   57281: G1 X133.782 Y134.282      <- alarme: passa em X153.9 Y138.6 a Z1.9; topo impresso ali = 1.7
   57282: G1 Z1.9
   57283: G1 Z1.7
   ```
   Os quatro cubos são impressos camada por camada, cada um com uma ferramenta. Nesta camada (Z1.7) outro cubo já foi
   impresso; a cabeça sobe 0,2 mm (Z1.9) e passa **por cima** dele. A regra atual bloqueia porque usa
   `Z <= topo + 0,2` (`FilunaGCodeSafety.hpp:341`): 1,9 ≤ 1,7 + 0,2 (com arredondamento, 1,9000000000000001).
   **Não cruza a peça.** Falso alarme. (075: o mesmo com 0,1 mm de folga, linha 2897, `T3` na 2881.)
2. **Troca de ferramenta, deslocamento na mesma altura da camada** (637 em 073, 183 em 075, 138 em 076).
   `073/cores-oficial-A`, `T3` na linha 68038:
   ```
   68053: G1 Z1.94 F30000
   68054: G1 X133.782 Y134.282      <- alarme: Z1.94, topo 1.94 (outro cubo, mesma camada)
   ```
   `076/cores-oficial-A`, `T3` na 2287: `2303: G1 Z2 F30000` / `2304: G1 X133.356 Y133.856` (Z2, topo 2).
   Depois da troca, o fatiador da Snapmaker vai ao próximo cubo **na altura da camada atual**, passando sobre a camada
   que outro bico acabou de fazer, na mesma altura. É a altura em que o bico já estava imprimindo: pode encostar de
   leve na superfície ainda morna (risco de marca), **não bate** em nada mais alto. Falso alarme de colisão.
3. **Limpeza (wipe) no fim da peça** (076 cubo e 1 em 076 cores).
   ```
   3822: ; stop printing object cube20.stl id:0 copy 0
   3823: G1 E-.8 F2400
   3824: ;WIPE_START
   3825: G1 F3727.942
   3826: G1 X126.837 Y127.417       <- alarme: Z20, topo 20 (a última camada)
   3827: ;WIPE_END
   ```
   É o movimento de limpar o bico em cima da última camada, sem subir. A regra só perdoa limpeza que tem recuo **na
   mesma linha** (`delta_e < 0`); aqui o recuo está na linha anterior. Falso alarme.

### 5.3 Achado: a regra atual deixa passar batida de verdade

Casos sintéticos (`r1/sinteticos.cpp`, `base()` igual ao do `test_filuna_gcode_safety.cpp`: quadrado de 20 mm,
X100..120 Y100..120, 5 camadas, topo Z1.0):

| caso | G-code acrescentado | atual | proposta |
|---|---|---|---|
| S1 colisão de deslocamento | `G1 X110 Y90 Z0.5 F6000` / `G1 X110 Y130` | **Pass** ✘ | Block (linha 35) ✔ |
| S2 troca e deslocamento baixo | `T1` / `G1 X110 Y90 Z0.5` / `G1 X110 Y130` | Block | Block ✔ |
| S3 purga final baixa | `; stop printing object` / `G1 X110 Y90 Z0.5` / `G1 X110 Y130 F12000` | Block | Block ✔ |
| S4 sem colisão | `G1 Z2` / `G1 X110 Y130` | Pass | Pass ✔ |
| S5 arquivo grande | 50 MB + 1 byte | Review | Review ✔ |
| S6 troca, chega direto sobre a peça abaixo do topo | `T1` / `G1 X110 Y100 Z0.5` | Block | Block ✔ |
| S7 desce só em Z para dentro da peça | `G1 Z2` / `G1 X110 Y100` / `G1 Z0.5` | **Pass** ✘ | Block ✔ |
| F1 troca e passa rasante no topo | `T1` / `G1 Z1.0` / `G1 X110 Y90` / `G1 X110 Y130` | **Block** ✘ | Pass ✔ |
| F2 Z-hop 0,2 acima | `T1` / `G1 Z1.2` / ... | **Block** ✘ | Pass ✔ |
| F3 limpeza no topo depois do fim | `; stop printing object` / `G1 E-.8` / `;WIPE_START` / `G1 X105 Y100` / `;WIPE_END` | **Block** ✘ | Pass ✔ |
| M1 (073/075/076) mutante do plano | na 10ª `;LAYER_CHANGE`: `G1 X<x> Y<y> Z0.3 F6000` + `G1 X<x+5> Y<y>` | 073 e 075 **Pass** ✘; 076 Block só pelo falso alarme da linha 3828 | Block na linha inserida (±1) ✔ |
| M2 (073/075/076) mutante indo ao centro | idem, segundo movimento ao centro da peça | igual ao M1 | Block ✔ |

Motivo: a regra atual só confere deslocamentos nas "janelas" (20 linhas depois de `T<n>`, a cauda final, 25 linhas
depois de marcador de purga final — `FilunaGCodeSafety.hpp:327-330`). Numa peça de uma cor, **nenhum** deslocamento é
conferido (073/075 cubo: 0 conferidos). E descida só em Z nunca é conferida (`:303`).

### 5.4 Regra corrigida proposta (para quem cuida de `FilunaGCodeSafety.hpp`)

Diferença exata da cópia de laboratório (`r1/regra_proposta.hpp`, gerada por `r1/gerar_regras.py`):

- **A — depois de `T<n>`, X/Y ficam desconhecidos** (a cabeça vem do suporte da ferramenta, caminho que o G-code não
  descreve): no `if (op[0] == 't' ...)`, acrescentar `pos[0] = nan; pos[1] = nan;`.
- **B — conferir todo deslocamento depois da primeira extrusão da peça**, não só as janelas: trocar
  `if (!critical || !prior_object || (in_wipe && delta_e < 0 && xy <= 5))` por
  `if (!prior_object || (in_wipe && delta_e < 0 && xy <= 5))`; e conferir também a **descida pura em Z**
  (`desce_so_z = xy < 1e-4 && pos[2] < old[2] - 1e-5 && delta_e <= 1e-5`, conferindo o ponto final).
- **C — colisão = o bico passa abaixo do topo já impresso** (mais de 0,05 mm): trocar
  `q[2] <= it->second.z + policy.clearance` por `q[2] < it->second.z - 0.05`, e conferir todos os pontos do caminho
  (sem pular as pontas de 4 %).
- **D — chegada vinda de posição desconhecida** (depois de `T<n>`): conferir só o ponto de chegada (S6).

Resultado no laboratório: os 18 G-codes passam (Pass), todos os sintéticos de batida bloqueiam, os três falsos
alarmes passam (tabela 5.3). Tempo: os 18 arquivos com as três regras em ~16 s no servidor.

Limites que continuam: a regra não conhece o deslocamento de Z de cada ferramenta (calibração da U1) nem o que as
macros (`SM_PRINT_*`, `T<n>` da U1) fazem por dentro; passar rasante na mesma altura (tipo 2) não é bloqueado, porque
é o comportamento normal do fatiador oficial. **Dúvida para a impressora real:** a passagem rasante depois da troca
deixa marca na peça? (alguém presente, peça de 4 cores).

Casos que **devem continuar bloqueados** no teste da etapa "Trava" (`test_filuna_gcode_safety.cpp`): S1, S2, S3, S6,
S7, M1 e M2 nos três casos (073/075/076). Devem passar: S4, F1, F2, F3 e os 18 oficiais.

### 5.5 Pedido para a etapa "Trava" (`FilunaGCodeSafety.hpp` + `test_filuna_gcode_safety.cpp`, outro agente)

Aplicar A–D atrás da chave `filuna_u1_regra = antiga|nova` (seção 6.2 do plano) e copiar os casos da tabela 5.3 para
o teste. O programa do laboratório roda de novo com: `cd /root/trabalho/lab-120-snapmaker/r1 && python3
gerar_regras.py <FilunaGCodeSafety.hpp> && g++ -O2 -std=c++17 -I<worktree>/src -o sint.bin sinteticos.cpp && ./sint.bin`.

### 5.6 Como a Farm deve chamar a conferência única

Hoje a Farm manda pela `start_local_print` do agente ativo ou do ao vivo (`GUI/FilunaImpressao.cpp:1617-1628`) **sem
trava**. Pedido (com a função única da seção 6.2 do plano, `Filuna::Safety::conferir_envio`):

1. Em `FilunaImpressao.cpp`, logo antes de `FilunaAoVivo::imprimir` / `net->start_local_print`:
   ```cpp
   const auto conf = Filuna::Safety::conferir_envio(modelo_do_cadastro /* não o perfil aberto */, p.filename,
                                                    app_config->get("filuna_u1_conferencia") != "0", /*use_3mf*/ false);
   if (conf.decisao != Filuna::Safety::Decisao::Pass)
       return conf.texto; // a Farm marca a mesa como recusada, com o texto simples
   ```
   O trabalho da Farm já roda fora da linha da tela; a conferência de até 50 MB pode ficar ali.
2. **Projeto 3MF na Farm:** o agente extrai `Metadata/plate_<n>.gcode` e manda o G-code (quando a impressora não usa
   3MF, `MoonrakerPrinterAgent.cpp:243-285`). A conferência deve ler **esse mesmo** G-code da placa (não recusar o
   3MF), senão a Farm da U1 para de funcionar com projetos.
3. **Última barreira (sugestão):** `SnapmakerPrinterAgent` pode sobrescrever `start_local_print` e chamar
   `conferir_envio` com o arquivo que vai subir (depois da extração). Assim qualquer caminho novo que use o agente
   para a U1 passa pela mesma trava. Só depois de `conferir_envio` existir; não fiz agora.

---

## 6. Envio da U1: agente (`start_local_print`) x `PrintHost` [LIDO; nada mudou no caminho de envio]

| Ponto | Imprimir (`PrintHost`) | Farm (`MoonrakerPrinterAgent::start_local_print`, `:537`) |
|---|---|---|
| Classe | `Moonraker` quando o perfil não tem host e a impressora está conectada (`GUI/Plater.cpp:22988-22993`); se o cliente preencheu o host, o tipo do perfil (a U1 vem com `host_type: octoprint`) | o agente da impressora (U1 = `SnapmakerPrinterAgent`) |
| Nome do arquivo | o que a janela de envio mostra (o cliente pode trocar) | `project_name` limpo: tira `.3mf`/`.gcode`, troca `"#;*/\` e controles por `_`, tira ponto/espaço do começo, corta em 245 bytes (`:287-312`); `.gcode` (ou `.gcode.3mf` com use_3mf) |
| Pasta | a pasta escolhida na janela (`upload_path.parent_path()`), raiz `gcodes` ou a escolhida | sempre a raiz `gcodes`, sem pasta |
| Arquivo igual já existente | o Moonraker sobrescreve (mesmo pedido de upload) | sobrescreve sem perguntar (igual) |
| Iniciar | `print=true` no upload (o Moonraker inicia ou põe na fila); se não, `/printer/print/start` com o caminho guardado | upload com `print=false` e depois `SDCARD_PRINT_FILE FILENAME="<nome>"` por `/printer/gcode/script` (espera até 10 s) |
| 3MF | `.gcode.3mf` com `plateindex`; **a trava da U1 recusa 3MF** (`PrintHost.cpp:539-540`) | se o perfil aberto tiver `use_3mf`: manda o 3MF inteiro; senão extrai `Metadata/plate_<n>.gcode` |
| Trava da U1 | sim, antes do envio (`PrintHost.cpp:536-575`) | **não** |
| Pós-processamento, barra com cancelar, eventos | sim | não |
| Modelo usado | o perfil do Plater (`filuna_effective_printer_model`) | `use_3mf` do **perfil aberto**, não do cadastro (`:596-601`) |
| Fila do Moonraker | respeita (`print_queued`) | não usa |

Conclusão: o Imprimir fica no `PrintHost` (decisão 6.4 do plano). Na Farm, as diferenças que importam são a falta da
trava (5.6) e o `use_3mf` lido do perfil aberto (pode mandar 3MF para uma U1 que não o aceita, se o cliente estiver
com outro perfil aberto) — **pedido para a Farm:** passar o modelo/`use_3mf` do cadastro.

---

## 7. O que foi testado, o que não foi, e o que precisa da impressora real

### Testado no laboratório (sem impressora)

- Sintaxe (`sintaxe-120-snapmaker.sh`): `MoonrakerPrinterAgent.cpp`, `SnapmakerPrinterAgent.cpp`,
  `CrealityPrintAgent.cpp`, `QidiPrinterAgent.cpp` — rc=0.
- `tests/slic3rutils/test_filuna_klipper_resposta.cpp` (novo, registrado no `CMakeLists.txt`), compilado com as opções
  do alvo `slic3rutils_tests` e ligado só com o agente + `Http.cpp` (script `/root/trabalho/lab-120-snapmaker/rodar-testes.sh`):
  - sem o Moonraker falso (como no CI): 4 casos passam, 2 pulados (SKIP), 34 verificações.
  - com o Moonraker falso em Python (`/root/trabalho/lab-120-snapmaker/moonraker_falso.py`, só 127.0.0.1): 6 casos,
    64 verificações, todos passam — aceita (G28), recusa ("Must home axis first" → "Zere os eixos antes (botão
    Home)."), demora (passa do prazo sem travar quem pediu: o pedido volta em menos de 0,5 s), cai (conexão fechada),
    Klipper fora do ar (503), porta fechada, temperatura e pausar com resultado, extrudar com bico frio, pedido da tela
    que não existe (-7010) e pedido do motor calado (0). O registro não tem endereço (só "curl 7", "curl 28", "curl 52").
- Teste antigo `test_moonraker_printer_agent.cpp` com o agente novo: 18 casos, 75 verificações passam. Os 4 casos
  `[Upload]` **não rodaram no laboratório** (usam o zip da libslic3r, que não foi ligado; o caminho de envio não mudou).
- R1 e sintéticos da trava (seção 5).

### Não testado

- O programa inteiro não foi compilado; o `slic3rutils_tests` completo não foi ligado (fica para o CI/compilação do
  coordenador).
- A tela ainda não usa o resultado (pedidos da seção 3.2).
- Nenhum comando foi para impressora real.

### Precisa de impressora real (alguém presente)

1. Textos exatos das recusas no Klipper da U1 (o Klipper da Snapmaker pode ter mensagens próprias).
2. Tempo do `G28` e do `PAUSE`/`CANCEL_PRINT` da U1 cabem em 120 s?
3. Luz `SET_LED LED=cavity_led` e `SET_FAN_SPEED FAN=cavity_fan` funcionam parada e imprimindo?
4. Extrudar/recuar com bico quente e frio (e com outra ferramenta ativa).
5. Carregar/descarregar pelas macros (`AUTO_FEEDING`, `INNER_FILAMENT_UNLOAD`) — **não ligados**; decidir depois do teste.
6. Regra corrigida da trava: uma peça simples e uma de 4 cores pela Farm e pelo Imprimir; a passagem rasante depois
   da troca marca a peça?
