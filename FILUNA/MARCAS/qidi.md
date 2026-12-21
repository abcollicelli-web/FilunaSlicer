# Qidi no Filuna — agente `qidi` (`QidiPrinterAgent`)

Versão: 21/12/2026 · ramo `filuna/2.5.120-qidi` (base `f49ab70318`) · plano geral em `FILUNA/MOTOR-ORCA-SEGUNDO-PLANO.md`
(seções 3, 4, 8, 11). Escopo: só os 10 modelos Qidi liberados no catálogo: **Q1 Pro, Q2, Q2C, X-Max 3, X-Max 4,
X-Plus 3, X-Plus 4, X-Plus 5, X-Smart 3, X-Smart 5**. Nenhuma impressora real recebeu comando neste trabalho.

Marcas: **[PROVADO]** = lido no código ou no firmware publicado, com arquivo:linha; **[LAB]** = provado no laboratório
com o Moonraker falso; **[FONTE]** = comando que o aplicativo da própria Qidi (QIDIStudio) manda, sem firmware público
para conferir; **[SUPOSIÇÃO]** = precisa de impressora real.

## 1. O que o agente fazia antes desta mudança [PROVADO]

`QidiPrinterAgent` herda de `MoonrakerPrinterAgent` (`src/slic3r/Utils/QidiPrinterAgent.hpp`, classe). Tudo de
controle (bico, mesa, home, mover, ventilador, velocidade, emergência, pausar/continuar/parar) vem do Moonraker; o que é
só da Qidi:

| O quê | Onde |
|---|---|
| Ler a Qidi Box (cor, material e presença de cada espaço) e montar o "AMS" | `QidiPrinterAgent.cpp` `fetch_filament_info` (:94), `fetch_slot_info` (:186, lê `save_variables`, `box_stepper slotN.runout_button`, `multi_color_controller`), `fetch_filament_dict` (:330, lê `officiall_filas_list.cfg`) |
| Nome "Qidi Box N" na tela | `QidiPrinterAgent.hpp` `ams_unit_name` |
| Enviar e imprimir: grava o espaço da Box de cada filamento (`SAVE_VARIABLE value_tN`) e inicia pelo Moonraker com `plateindex` do 3MF | `build_tool_slot_script` (:137), `print_uploaded_file` (:165), `print_start_request` (:177) |
| Série do modelo para o id de filamento da Qidi | `infer_series_id` (:478) |

Faltava: luz, ventilador auxiliar, ventilador da câmara, aquecedor da câmara, Qidi Box carregar/descarregar, câmera
quando o Moonraker não lista nenhuma, e saber o que **cada modelo** tem. A tela (`GUI/FilunaDispositivos.cpp:124`) dá
à Qidi só `bico, mesa, home, mover, ventilador, velocidade, emergencia`, igual para os 10 modelos.

Achado pequeno (não mexido, sem efeito hoje): `infer_series_id` (:478) dá `"1"` (Q2) para o **Q2C** (o nome contém
"q2") e `""` para X-Plus 5 e X-Smart 5. No QIDIStudio a série (`box_id`) é Q2C=2, X-Plus 5=4, X-Smart 5=5. Hoje não
muda nada: os perfis de filamento do Filuna não têm ids `QD_<série>_…`, então o agente sempre cai em
`filament_id_by_type`.

## 2. O que mudou (este ramo)

Tudo em `QidiPrinterAgent.{hpp,cpp}`; **nenhum** arquivo compartilhado mexido.

1. `FilunaQidi` (no `.hpp`, sem rede e sem wx): `modelo_de` (nome → um dos 10 modelos; Q2C antes do Q2),
   `capacidades`, `controles_proprios` (lista para a tela), `traduzir` (pedido da tela → G-code da fábrica, ou motivo
   em português), `camera_padrao`.
2. O agente aceita `{"filuna": {"command": "luz"|"ventilador_aux"|"ventilador_caixa"|"camara"|"carregar"|"descarregar", ...}}`
   em `send_message`/`send_message_to_printer` (`QidiPrinterAgent.cpp:52-92`): traduz pelo modelo do perfil
   (`printer_model`) e manda como `gcode_line` pelo caminho do Moonraker (o mesmo que já devolve `result`
   success/failed). Controle que o modelo não tem → `-7010` (`ORCA_NETWORK_ERR_CMD_NOT_SUPPORTED`); valor inválido ou
   falta de confirmação → `-19`. Qualquer outro `{"filuna": …}` (ex.: `diagnostico` do Raio X) segue para o Moonraker
   como antes. Registro: só o tipo do controle e o G-code, nunca endereço ou chave.
3. **Aquecer a câmara e carregar/descarregar exigem `"confirmado": true`** no pedido (regra 8.6 do plano). Sem isso,
   nada sai. Desligar a câmara (0 °C) não precisa.
4. **Carregar/descarregar não entram na lista da tela** (`controles_proprios`) até o teste na impressora real: a macro
   `LOAD_FILAMENT_CONTROL` que a impressora executa não é pública.
5. Câmera: quando `/server/webcams/list` vem vazio, o agente usa `http://<ip>/webcam/?action=stream` (porta 80,
   servidor web da impressora) em vez de nada (`camera_padrao`, override do gancho do Moonraker).

Nada liga movimento ou aquecimento sozinho: o agente só traduz o que a tela pedir.

## 3. Fontes públicas usadas

- QIDIStudio (AGPL) `src/slic3r/GUI/PrinterTaskDispatcher.cpp:99-121` (comandos LAN do painel: `SET_PIN PIN=caselight`,
  `SET_FAN_SPEED FAN=auxiliary_cooling_fan|chamber_circulation_fan`, `SET_HEATER_TEMPERATURE HEATER=chamber`, `M220 S`,
  `EXCLUDE_OBJECT NAME=`), `:181-187` (`LOAD_FILAMENT_CONTROL SLOT=n`, `UNLOAD_FILAMENT_CONTROL SLOT=n`,
  `EJECT_FILAMENT_CONTROL SLOT=n`), `src/slic3r/GUI/QDSPrinterWebView.cpp:4014` (câmera `<impressora>/webcam/?action=snapshot`),
  `src/slic3r/GUI/QDSDeviceManager.cpp:882-900` (estado lido: `output_pin caselight`, `fan_generic …`).
- Perfis de máquina do QIDIStudio `resources/profiles/{Q,X 3,X 4,X 5} Series/machine/*.json`: `auxiliary_fan` (0 no
  X-Smart 3 e X-Smart 5), `support_chamber_temp_control` (0 no Q2C e X-Smart 5), `is_support_multi_box`/`box_id`
  (Q2, Q2C, X-Plus 4, X-Max 4, X-Plus 5, X-Smart 5), G-code de início com `M106 P3` e `M141`/`M191`.
- Firmware publicado: `QIDITECH/QIDI_Q1_Pro` `config/gcode_macro.cfg:476-522` (M141 limite 60, M191, M106 P0/P2/P3),
  `config/printer.cfg:285,317,325,381` (chamber, auxiliary_cooling_fan, chamber_circulation_fan, caselight);
  `QIDITECH/QIDI_PLUS4` `config/gcode_macro.cfg:689-740` (M141 limite 65, M106), `config/printer.cfg:270-391`;
  `QIDITECH/QIDI_Q2` `config/gcode_macro.cfg:634-689` (M141 limite 65, M106 P2/P3/P4), `:999-1004` (LED_ON/OFF =
  `SET_PIN PIN=caselight`), `config/printer.cfg:289-415`; `QIDITECH/QIDI_MAX4` `config/klipper-macros-qd/fans.cfg`
  (M106 P2 move os dois auxiliares; **P3 > 0 desliga o aquecedor da câmara**), `heaters.cfg:157-165` (M141 desliga a
  circulação ao aquecer), `printer.cfg:302` (chamber, sensor até 68 °C), `config/crowsnest.conf` (ustreamer porta 8080).
- Série X-3 (`QIDITECH/QIDI_MAX3`, `QIDI_PLUS3`, `QIDI_SMART3`): só o programa da tela é público; `src/event.cpp` usa
  `SET_PIN PIN=caselight VALUE=1|0`; `src/KlippyGcodes.cpp` usa `M106 P0|P2|P3` (X-Plus 3) e `SET_PIN PIN=fan0|fan2|fan3`
  (X-Max 3, X-Smart 3). O aquecedor da câmara do X-Plus 3 se chama `hot` (`src/event.cpp:1892-1896`), não `chamber`.
- Q2C, X-Plus 5 e X-Smart 5: **sem firmware público**; só os perfis do QIDIStudio.

## 4. Tabela por controle (os 10 modelos)

Legenda de modelos: **Q1P** Q1 Pro · **Q2** · **Q2C** · **XM3** X-Max 3 · **XM4** X-Max 4 · **XP3** X-Plus 3 ·
**XP4** X-Plus 4 · **XP5** X-Plus 5 · **XS3** X-Smart 3 · **XS5** X-Smart 5. "Tela" = o que `FilunaDispositivos.cpp:124`
já mostra para a Qidi.

| Controle | Existe? | Comando exato | Prova | Impressora real? |
|---|---|---|---|---|
| bico | todos | `M104 S<t>` (tela, `gcode_moonraker`) | Klipper padrão; QIDIStudio usa `SET_HEATER_TEMPERATURE HEATER=extruder` | sim, confirmar resposta |
| mesa | todos | `M140 S<t>` | Klipper padrão | sim |
| câmara (aquecer) | Q1P (até 60), Q2, XM4, XP4 (até 65), XP5 (65 [SUPOSIÇÃO]) | `M141 S<t>` (só com `confirmado`) | [PROVADO] macros M141 do firmware Q1P/Q2/XP4/XM4; XP5 pelo perfil (usa `M141`/`M191`); [LAB] alvo 45 °C e 0 | **sim** (todos; XP5 também o limite) |
| câmara | ✘ Q2C, XS5 (perfil: `support_chamber_temp_control` = 0) | — | perfis do QIDIStudio | não |
| câmara | **? escondido** XM3, XP3, XS3 | XP3: aquecedor `hot` (`SET_HEATER_TEMPERATURE HEATER=hot TARGET=`?) | só a tela da impressora é pública; o perfil X-3 diz que tem controle de câmara, mas o G-code de início só manda `M141 S0` | **sim**, antes de ligar |
| home | todos | `G28` | Klipper padrão; QIDIStudio igual | sim |
| mover | todos | `G91` / `G1 <eixo><mm> F3000` (Z F600) / `G90` | QIDIStudio igual (F7800) | sim |
| extrudar / recuar | possível em todos, **não ligado** (etapa E4 do plano) | `M83` + `G1 E±10 F900` | Klipper padrão; Q1P usa `M83`+`G1 E80` no M604 | sim (bico quente) |
| carregar / descarregar (sem Box) | ✘ não ligado | Q1P: `M604`/`M603`; XP4/XM4: `M603 S<t>` **move e aquece sozinho** | [PROVADO] gcode_macro.cfg | — não vamos oferecer |
| luz | todos | `SET_PIN PIN=caselight VALUE=1|0` | [PROVADO] printer.cfg Q1P/Q2/XP4/XM4, tela X-3; [FONTE] Q2C/XP5/XS5; [LAB] liga e apaga | sim (Q2C, XP5, XS5 sem firmware público) |
| ventilador (peça) | todos | `M106 S<0-255>` (tela) → macro Qidi `P0` = `cooling_fan` | [PROVADO] macros M106 | sim |
| ventilador_aux | Q1P, Q2, Q2C, XM3, XM4, XP3, XP4, XP5; ✘ XS3, XS5 | `M106 P2 S<0-255>` | [PROVADO] macros; perfis `auxiliary_fan`; [LAB] 60 % = S153; XM4 move os 2 auxiliares | sim |
| ventilador_caixa | todos | `M106 P3 S<0-255>` | [PROVADO] macros; G-code de início de todos os perfis usa `M106 P3`; [LAB] | sim. **XM4: ligar desliga o aquecedor da câmara** (macro da Qidi) |
| velocidade | todos | `M220 S50|100|124|166` | QIDIStudio usa exatamente a mesma escala | sim |
| pausar / continuar / parar | todos | `PAUSE` / `RESUME` / `CANCEL_PRINT` (Moonraker, `MoonrakerPrinterAgent.cpp:2558-2574`) | macros Qidi `pause_resume_cancel.cfg` (XM4) | sim |
| emergência | todos | `M112` | Klipper padrão | sim |
| pular_peca | todos com `[exclude_object]` (lido em Q1P, XP4, Q2, XM4) | `EXCLUDE_OBJECT NAME=<objeto>` (`GUI/FilunaImpressao.cpp:1790`) | QIDIStudio igual | sim (X-3, Q2C, XP5, XS5) |
| arquivos | existe no Moonraker (`/server/files/list`); a tela não lista para `qidi` | — | — | não |
| câmera | todos | lista do Moonraker; se vazia, `http://<ip>/webcam/?action=stream` | QIDIStudio usa `/webcam/?action=snapshot`; XM4 crowsnest/ustreamer; [LAB] MJPEG lido | **sim** (Q1P e X-3 sem config pública da câmera) |
| enviar_e_imprimir | todos | upload + `server.files`/print start com `plateindex` no 3MF; Box: `SAVE_VARIABLE value_tN` | código existente (`:165-184`), testes `test_qidi_printer_agent.cpp` | sim (não mudou aqui) |
| Qidi Box (ler) | Q2, Q2C, XM4, XP4, XP5, XS5 | `GET /printer/objects/query?save_variables…&box_stepper slotN=runout_button` | código existente; perfis `is_support_multi_box` | sim (Q2C, XP5, XS5) |
| Qidi Box (carregar/descarregar) | mesmos 6; **escondido da tela** | `LOAD_FILAMENT_CONTROL SLOT=<caixa*4+espaço>` / `UNLOAD_FILAMENT_CONTROL SLOT=…` (só com `confirmado`) | [FONTE] QIDIStudio `PrinterTaskDispatcher.cpp:181-185`; macro não pública; [LAB] só a chegada do pedido | **sim, obrigatório** antes de mostrar |

Resumo por modelo (controles próprios que o agente oferece em `controles_proprios`):

| Modelo | luz | ventilador_aux | ventilador_caixa | câmara (°C) | Qidi Box |
|---|---|---|---|---|---|
| Q1 Pro | ✔ | ✔ | ✔ | ✔ 60 | ✘ |
| Q2 | ✔ | ✔ | ✔ | ✔ 65 | ✔ (ler; carregar escondido) |
| Q2C | ✔ | ✔ | ✔ | ✘ | ✔ (idem) |
| X-Max 3 | ✔ | ✔ | ✔ | ? escondido | ✘ |
| X-Max 4 | ✔ | ✔ (os 2) | ✔ | ✔ 65 | ✔ (idem) |
| X-Plus 3 | ✔ | ✔ | ✔ | ? escondido | ✘ |
| X-Plus 4 | ✔ | ✔ | ✔ | ✔ 65 | ✔ (idem) |
| X-Plus 5 | ✔ | ✔ | ✔ | ✔ 65 (limite [SUPOSIÇÃO]) | ✔ (idem) |
| X-Smart 3 | ✔ | ✘ | ✔ | ? escondido | ✘ |
| X-Smart 5 | ✔ | ✘ | ✔ | ✘ | ✔ (idem) |

## 5. Laboratório (`/root/trabalho/lab-120-qidi/`)

- `testar.sh`: compila só o teste novo (comandos do `teste-fisico`, que só é lido), liga com o Catch2 já compilado,
  roda `[FilunaQidi]`; compila `qidi_traduz` (linha de comando com o **mesmo** cabeçalho do agente) e roda `prova.py`
  dentro de `unshare -n` (rede isolada, só 127.0.0.1: nada sai do servidor).
- `moonraker_qidi_falso.py`: Moonraker falso por modelo; imita as macros publicadas (M106 P0/P2/P3, M141 com limite,
  SET_PIN caselight, efeitos do X-Max 4) e o servidor web com `/webcam/?action=stream` (MJPEG). Comando desconhecido
  volta 400 "Unknown command", como o Klipper.
- `prova.py`: para os 10 modelos, pede a lista e o G-code ao tradutor, manda por `POST /printer/gcode/script` (como
  `MoonrakerPrinterAgent::send_gcode_async`) e confere o estado. Resultado: **tudo certo** (10 modelos).
- `fontes/`: cópias dos arquivos públicos lidos (configs QIDI_*, QIDIStudio, perfis).

**O que o laboratório NÃO prova:** o caminho HTTP do agente em C++ (é o do Moonraker, sem mudança); o override
`send_message*` só teve checagem de sintaxe; o firmware real de Q2C, X-Plus 5, X-Smart 5 e série X-3 (o falso deles segue
os perfis); a macro `LOAD_FILAMENT_CONTROL` (só o pedido chega).

## 6. Pedidos para arquivos compartilhados (não mexidos por este agente)

1. `GUI/FilunaDispositivos.cpp` (dono: coordenador / E1):
   - Para `qidi`, a lista da tela deve ser `comuns do Klipper` + `FilunaQidi::controles_proprios(FilunaQidi::modelo_de(<printer_model do cadastro>))`
     (em vez da linha fixa `:124`).
   - `controle()` (`:2016-2020`): para `qidi` e tipo em `luz|ventilador_aux|ventilador_caixa|camara|carregar|descarregar`,
     mandar `publish_json({"filuna": f})` (o agente traduz e devolve `-7010` quando o modelo não tem) em vez de
     `gcode_moonraker`, que não conhece esses tipos. A tela precisa mandar `"confirmado": true` depois de perguntar ao
     cliente (câmara > 0 °C, carregar, descarregar).
   - Tipo novo `camara` (valor em °C) na tela, como bico/mesa.
2. `dispositivo.html`: textos "Ligar a câmara desliga o aquecimento" para o X-Max 4 (ventilador da câmara × aquecedor),
   e pergunta de confirmação para câmara.
3. `MoonrakerPrinterAgent.*` (outro agente, "resposta real do Klipper"): a Qidi precisa que
   - o `gcode_line` devolva o **motivo** do Klipper (corpo do 400 `error.message`), não só success/failed — o Qidi
     reaproveita esse caminho para todos os controles próprios;
   - `camera_padrao` continue sendo chamado quando `/server/webcams/list` vem vazio (o Qidi já sobrescreve);
   - `send_message`/`send_message_to_printer` continuem virtuais e chamando `handle_request` (o Qidi intercepta antes);
   - se `device_info` ganhar trava própria, expor um jeito protegido de ler `model_name` (hoje o Qidi lê como o
     próprio Moonraker lê `base_url`, sem trava).
4. Traduções das recusas comuns da Qidi (para a E3): `Unknown command:"LOAD_FILAMENT_CONTROL"` → "Esta impressora não tem
   a Qidi Box ligada"; `The value 'caselight' is not valid for PIN` → "Esta impressora não tem luz controlável".

## 7. O que precisa de impressora real (com alguém presente)

1. Luz, ventiladores aux/câmara: confirmar em **Q2C, X-Plus 5, X-Smart 5** (sem firmware público) e na **série X-3**
   (M106 P2/P3 só visto nos perfis e na tela).
2. Câmara: confirmar `M141` e o limite no **X-Plus 5**; descobrir o comando do aquecedor `hot` no **X-Plus 3** e se o
   **X-Max 3** e o **X-Smart 3** têm aquecedor (hoje escondidos).
3. Qidi Box: `LOAD_FILAMENT_CONTROL`/`UNLOAD_FILAMENT_CONTROL SLOT=n` (o que a impressora faz sozinha: aquece? corta?
   move?) antes de mostrar carregar/descarregar.
4. Câmera: se o Moonraker lista a câmera; se não, se `http://<ip>/webcam/?action=stream` responde (Q1 Pro e X-3 sem
   config pública).
5. Textos exatos das recusas do Klipper da Qidi (E3).
