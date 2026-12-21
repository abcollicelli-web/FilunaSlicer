# Anycubic no Filuna (agente `filuna_anycubic_lan`, Modo LAN de fábrica) — 2.5.120

Ramo `filuna/2.5.120-anycubic`. Plano geral: `FILUNA/MOTOR-ORCA-SEGUNDO-PLANO.md` (seções 5.3, 5.4, 8, 11).
Escopo do dono: só os modelos liberados no catálogo (`/root/trabalho/catalogo-modelos-120.txt`, seção anycubic).

Marcas usadas abaixo: **[PROVADO]** = código, teste ou laboratório; **[FONTE]** = fonte pública com link;
**[REAL]** = só uma impressora de verdade responde.

---

## 0. Resumo em palavras simples

1. **Câmera da Kobra X.** O Filuna agora usa o endereço de vídeo que a própria impressora informa
   (`rtspUrl`, `http://<ip>:18088/live/<código>`), exatamente como veio, só `http://` no mesmo IP. Testa esse endereço
   primeiro e depois o `/flv` de sempre. Confere o tipo do vídeo pelos primeiros bytes (FLV, MJPEG ou JPEG) e guarda o
   tipo. Quando a impressora troca o código (reinício, sessão nova), o Filuna acha o endereço novo sozinho. O código
   nunca aparece no registro nem no Raio X. **Falta a tela** tocar FLV pelo tipo (pedido A): hoje ela só toca FLV se o
   endereço tiver `/flv`.
2. **Luz com erro -2.** Causa achada e reproduzida no laboratório: a tela manda acender a luz assim que o cartão abre,
   e a conexão ainda está no aperto de mão (ela roda numa linha separada). O agente agora espera a conexão terminar
   (até 4 s) antes de responder. Também recusa controle que chega com o número de série de outra impressora (antes ia
   para a conectada).
3. **Capacidades.** Tabela na seção 3, só com o que tem fonte pública ou está no código. Extrusão manual, parada de
   emergência, pular peça e temperatura da câmara **não existem** no Modo LAN pelas fontes públicas.
4. **Bloqueio para juntar:** o endereço com código agora vai para `camera_url` do cartão. Este ramo **só pode ir ao beta
   depois da E1b** (filtro do que vai ao site), como o plano já manda (seção 5.3). Ver pedido B.

---

## 1. Câmera da Kobra X (decisão do dono de 21/12)

### 1.1 O que mudou no agente [PROVADO]

Arquivo `src/slic3r/Utils/FilunaAnycubicLanAgent.cpp`:

| O quê | Onde |
|---|---|
| `mascarar_url(texto)`: troca o código depois de `/live/` por `***`, o valor de `token=`, `s=` (envio) e `sign=` por `***`, e o IP de qualquer `http://`, `https://`, `rtsp://`, `rtsps://`, `mqtts://` por `<ip>` | função nova, usada em todo registro de câmera e no Raio X |
| `video_informado(estado, ip)`: lê `rtspUrl` do relatório `video` (sessão nova) e depois de `info.urls`; só aceita `http://<mesmo ip>:` ou `http://<mesmo ip>/`, sem espaço, quebra de linha ou caractere estranho (vai direto numa linha `GET`) | função nova |
| `tipo_do_video(inicio)`: `flv` (corpo começa com `FLV`), `mjpeg` (multipart + fronteira ou FFD8), `jpeg` (FFD8 sem multipart), ou vazio; aceita 200 e 206 | função nova |
| `motivo_sem_video(inicio)`: 1ª linha HTTP, Content-Type e 3 primeiros bytes em hexadecimal | função nova |
| `testar_video(...)`: pede um caminho e lê só o começo; sem resposta diz "conexão recusada" ou "tempo esgotado" | função nova |
| Sonda (`sondar_camera`): a cada tentativa relê o endereço informado, testa ele primeiro e depois os fixos (`18088/flv`, MJPEG 8080/80/4408/8554); pede `info/query` para a próxima releitura; depois de verificar, continua de olho e verifica de novo se a impressora informar outro endereço | reescrita |
| Relatório `video`: guarda `data`/`urls` em `m_estado["video"]`; no `initSuccess` registra o endereço informado (antes: sempre `/flv`), senão `data.url`, senão o já verificado, senão `/flv` | `on_mqtt` |
| Tipo guardado: `camera_tipo()` no agente e `ajustes.camera_tipo` (o cartão já leva `ajustes` para a tela) | `guardar_camera` |
| Raio X (`set_bruto`): sai mascarado (sem `/live/<código>`, sem `?s=<código>` do envio, sem IP) | `on_mqtt` |
| Registros sem IP: "conectado a…", "MQTT … falhou", erro do aperto de mão | `connect_printer` |
| **Reabrir a captura (stop/start) amansado:** só reabre quando a porta 18088 não atende (recusada/tempo esgotado). Se a porta atende (ex.: 404), só relê o endereço. Motivo: cada sessão nova da Kobra X vem com outro `rtspUrl` [FONTE: anycubic_ha_local `coordinator.py#L218-L221`], então reabrir só trocava o código | `sondar_camera` |

Sobre "amansar o stop/start": **não foi provado numa impressora real** que ele derruba a porta. O que o laboratório
prova é a regra nova: com a porta atendendo, não reabre; com a porta fechada, reabre como antes (cenários B e C, 4.2).

### 1.2 Prova [PROVADO]

- Testes `tests/slic3rutils/test_filuna_anycubic_camera.cpp` (6 casos, 46 verificações): máscara, endereço
  informado (incluindo outro IP, `https`, `rtsp`, quebra de linha, `192.168.1.50.mal.com`), tipo pelos bytes, motivo,
  teste pela rede (FLV em `/live/k5DawnaQ` com o caminho exato no `GET`, 404 no `/flv`, porta fechada, MJPEG).
- Laboratório (seção 4): Kobra X falsa com código, antes/depois.

### 1.3 Pedidos para os arquivos compartilhados (câmera)

**Pedido A — `src/slic3r/GUI/FilunaDispositivos.cpp`, `camera_do_agente` (hoje `:479-481`), etapa E5.**
Hoje:
```cpp
    if (cam.find("/flv") != std::string::npos)
        c["camera_flv"] = repasse;
```
Trocar por:
```cpp
    // tipo verificado pelo agente pelos primeiros bytes (Anycubic: ajustes.camera_tipo). A Kobra X entrega FLV em
    // /live/<código>, sem "/flv" no endereço.
    const json        ajc  = json::parse(Filuna::ajustes(dev_id), nullptr, false);
    const std::string tipo = ajc.is_object() ? ajc.value("camera_tipo", std::string()) : std::string();
    if (tipo == "flv" || (tipo.empty() && cam.find("/flv") != std::string::npos))
        c["camera_flv"] = repasse;
    if (!tipo.empty())
        c["camera_tipo"] = tipo;
```
E em `resources/web/filuna/dispositivo.html` (`:493-495`), escolher o tocador por `v.camera_tipo` quando existir
(`flv` → tocador FLV; `mjpeg`/`jpeg` → imagem). Sem isso a câmera da Kobra X continua preta na tela, mesmo com o
agente achando o vídeo.

**Pedido A2 (opcional, E5) — `src/slic3r/Utils/FilunaCameraUrls.hpp`:** um par `set_camera_tipo(dev_id, tipo)` /
`camera_tipo(dev_id)` igual ao `set_camera_url`, para não usar `ajustes`. Quando existir, o agente troca a linha de
`guardar_camera` (uma linha).

**Pedido B — E1b (bloqueio para juntar).** Com este ramo, `Filuna::camera_url(serie)` da Kobra X passa a ter
`http://<ip>:18088/live/<código>`. Ele vai para `c["camera_url"]` e `c["camera_repasse"]` do cartão
(`FilunaDispositivos.cpp:472-478`) e daí para o Raio X (`FilunaDiagnostico.cpp:862-873`), a Autoverificação
(`FilunaAutoverificacao.cpp:179`, `:383-384`) e o `conexao_json` da sincronização (`FilunaDispositivos.cpp:1608-1624`).
O filtro `para_o_site` da E1b tem de tirar qualquer valor com `/live/` antes de este ramo ir ao beta. A função
`FilunaAnycubicLanAgent::mascarar_url` já está testada e pode virar a `Filuna::mascarar_url` comum (mover para um
cabeçalho sem dependências, ex. `Utils/FilunaParaOSite.hpp`). O bruto do Raio X da Anycubic já sai mascarado pelo
próprio agente.

---

## 2. Luz com erro -2 (5 casos, Kobra X e Kobra 3 V2)

### 2.1 Causa [PROVADO]

- `-2` = `BAMBU_NETWORK_ERR_CONNECT_FAILED` (`bambu_networking.hpp:18`). No agente ele sai quando `pedir()` acha o MQTT
  desligado (`m_mqtt` nulo ou caído).
- O `DeviceManager` conecta os agentes `filuna_*` numa linha separada e volta na hora (`DeviceManager.cpp:2733-2747`).
- O `connect_printer` começa com `disconnect_printer()` (zera `m_mqtt`) e só põe o MQTT novo depois do `/info`, do
  `/ctrl` e do TLS.
- A tela abre a "preparação" assim que o cartão fica ativo (`dispositivo.html:571`) e ela manda acender a luz na hora
  (`:950`). Nesse momento a conexão ainda está no aperto de mão ⇒ `-2`.
- Laboratório, agente antigo (commit base): **luz durante o aperto de mão: retorno -2 em 0 ms**. Agente novo: retorno 0
  em 2208 ms (esperou a conexão terminar) e o comando chegou na impressora falsa
  (`light/control {"type":3,"status":1,"brightness":100}`).

### 2.2 Correção no agente [PROVADO]

- `pronta_para(dev_id, controle)`: se o aperto de mão está em andamento, espera ele terminar (até 4 s,
  `set_espera_conexao_ms`). Sem conexão e sem aperto em andamento, responde `-2` na hora (teste
  "controle sem conexao responde na hora"). Registra o motivo: "ainda conectando", "não conectada" ou
  "conexão perdida: <motivo>".
- O aviso de "conexão terminou" sai no fim do `connect_printer`, depois do `light/query`: a luz sai com o tipo que a
  impressora informou (Kobra X/Kobra 3: tipo 3) em vez do 2 de reserva.
- Controle com número de série diferente da conexão aberta: recusado (antes ia para a impressora conectada — no
  laboratório antigo: "controle para outra impressora retorna 0").
- Vale para os controles do Filuna (`{"filuna":…}`), a luz do painel (`ledctrl`) e pausar/continuar/parar. O `pushall`
  periódico não espera.
- Custo: o controle pode prender a linha da tela por até 4 s **só** enquanto a conexão está sendo feita.

### 2.3 Pedido C — `resources/web/filuna/dispositivo.html:571` (preparação só com a impressora conectada)

Hoje:
```js
	if (ativa && !prep.adiado && !prepFeito(v.dev_id)) prepararImpressora(v, !!(camVivo || flv));
```
Trocar por (igual à regra da Autoverificação, 2.5.118 #17, logo abaixo):
```js
	if (ativa && v.ligada && !prep.adiado && !prepFeito(v.dev_id)) prepararImpressora(v, !!(camVivo || flv));
```
Com o agente novo a luz já funciona sem isso; o pedido tira a espera de até 4 s da tela.

### 2.4 Não provado
Os registros dos 5 casos reais não foram lidos (dado de cliente). A causa acima é a única no agente que dá `-2` na luz
com o MQTT conectando; queda real da conexão também dá `-2` e agora fica no registro com o motivo.

---

## 3. Capacidades reais no Modo LAN

Formato do pedido MQTT: `{type, action, timestamp, msgid, data}` no tópico
`anycubic/anycubicCloud/v1/web/printer/<modelId>/<deviceId>/<type>`; relatórios em
`…/printer/public/<modelId>/<deviceId>/<type>/report` (`FilunaAnycubicLanAgent.cpp`, função `pedir`).

Fontes (commit fixado):
- **R** = https://github.com/jbatonnet/Rinkhals/blob/04c690017459a8b4cdceee2eb03125b705bdda1e/
- **HL** = https://github.com/chrisfore/anycubic_ha_local/blob/7b27562b8299b55e19cceb0f18012e575cb594c5/ (`research/PROTOCOL-VALIDATED.md`: capturas numa S1 Max)
- **SX** = https://github.com/stribor/anycubic_kobrax/blob/34955343bf5fe71c0490f87682776d4b8053c43f/ (Kobra X)
- **KC** = https://github.com/rvanderp3/kobra-connect/blob/3edba24606d7122c4a68accd09af937ba4fdbd08/
- **WW** = https://github.com/WaresWichall/hass-anycubic_cloud/blob/7512a3fb9a59c30fe6240392c585aa3695dcc858/custom_components/anycubic_cloud/anycubic_cloud_api/ (nuvem)
- **tspi** = https://tspi.at/2026/07/04/kobrax.html
- **A** = `src/slic3r/Utils/FilunaAnycubicLanAgent.cpp` (linhas deste ramo)

### 3.1 Kobra 3 / Kobra 3 V2 / Kobra 3 Max (modelId 20024 / 20027 / 20026, HL `const.py#L73-L84`)

| controle | existe? | comando exato | prova | precisa de impressora real? |
|---|---|---|---|---|
| bico | sim | parada: `tempature/set {type:0, target_nozzle_temp:N, target_hotbed_temp:0}`; imprimindo: `print/update {taskid:"-1", settings:{target_nozzle_temp:N}}` | A:1490-1493; R `docs/docs/firmware/mqtt.md#L96-L113`; HL `custom_components/anycubic/anycubic_local/commands.py#L31-L52` | sim: o `tempature/set` com mesa 0 desliga a mesa? (SX manda o alvo atual da mesa) |
| mesa | sim | `tempature/set {type:1,…}` / `print/update {settings:{target_hotbed_temp:N}}` | A:1490-1493; R `mqtt.md#L77-L94` | idem |
| camara | não (K3 não tem câmara aquecida) | — | — | não |
| home | no código; fonte só para Kobra X | `axis/move {axis:4, move_type:2, distance:0}` e depois `{axis:3,…}` | A:1510, A:1075; SX `coordinator.py#L563-L583` | **sim** (K3 aceita `axis/move`?) |
| mover | no código; fonte só para Kobra X | `axis/move {axis:1\|2\|3, move_type:1(+)\|0(−), distance:mm}` | A:1514; SX `coordinator.py#L555-L587` | **sim** |
| extrudar / recuar | **não** | nenhum comando público; o agente responde "não suportado" | A:1596-1604; KC `kobra_connect/octoeverywhere/command_handler.py#L89-L90`; KC `docs/mqtt-commands.md#L549-L571` (sem G-code bruto) | não |
| carregar / descarregar (ACE) | sim | `multiColorBox/feedFilament {multi_color_box:[{id, feed_status:{slot_index, type:1\|2}}]}` | A:1527, A:1591; WW `api/functions.py#L475-L510` (formato vem da nuvem) | **sim** (ninguém publicou captura pelo LAN) |
| secar (ACE) | sim | `multiColorBox/setDry {multi_color_box:[{id, drying_status:{status:1, target_temp, duration}}]}`; parar `{status:0}` | A:1547; HL `PROTOCOL-VALIDATED.md#L94`, `#L107-L111` | não (capturado na S1 Max; mesmo ACE) |
| luz | sim | `light/control {type, status:0\|1, brightness}`; tipo lido de `light/query` (K3: 3 = luz da câmera) | A:1536; R `mqtt.md#L115-L189`; HL `const.py#L419-L422` | não |
| ventilador | sim | parada: `fan/setSpeed {fan_speed_pct}`; imprimindo: `print/update {settings:{fan_speed_pct}}` | A:1490-1495; HL `commands.py#L31-L36` | sim (`fan/setSpeed` parada só tem fonte na Kobra X) |
| ventilador_aux | sim | `print/update {settings:{aux_fan_speed_pct}}` / `fan/setSpeed` | A:1490-1495; HL `commands.py#L33-L35` | sim (idem) |
| ventilador_caixa | sim (campo existe) | `print/update {settings:{box_fan_level}}` | A:1490; HL `commands.py#L34` | **sim**: faixa de valores não achada (a tela manda 0-100) |
| velocidade | sim, só imprimindo | `print/update {settings:{print_speed_mode:1\|2\|3}}` (silencioso, padrão, esporte) | A:1487-1490; R `mqtt.md#L191-L244` | não |
| pausar / continuar / parar | sim | `print/pause`, `print/resume`, `print/stop` com `{taskid:"-1"}` | A:1617; HL `PROTOCOL-VALIDATED.md#L102-L103`; R `files/4-apps/home/rinkhals/apps/40-moonraker/kobra.py#L363-L374` | não |
| emergencia | **não** no LAN | só existe na nuvem (`STOP_PRINT_FORCE = 44`) | WW `const/enums.py#L28` | não |
| pular_peca | **não** no LAN | nenhum comando público (Rinkhals pula por socket interno, não MQTT) | R `kobra.py#L593-L625` | não |
| arquivos | sim (listar) | `file/listLocal {path:"/", page_num:1, page_size:20}`; também existem `file/deleteLocal`, `file/listUdisk` (não usados) | A:1533; KC `docs/mqtt-commands.md#L460-L520` | não |
| camera | sim | `video/startCapture` / `stopCapture` (`data:null`); vídeo HTTP-FLV H.264 em `info.urls.rtspUrl` = `http://IP:18088/flv` | A:sondar_camera; R `mqtt.md#L246-L260`; HL `PROTOCOL-VALIDATED.md#L141-L146` | não |
| enviar_e_imprimir | sim | POST multipart em `fileUploadurl` (`…:18910/gcode_upload?s=<código>`, parte `gcode`) + `print/start {taskid, filename, filepath:"/", filetype:1, md5, filesize, ams_settings, task_settings}` | A:1774, A:1844; HL `anycubic_local/upload.py#L156-L184`; R `mqtt.md#L262-L332` | sim: KC diz que o `print/start` vai no tópico `slicer` (KC `mqtt-commands.md#L583`); o agente usa `web` |

### 3.2 Kobra S1 / S1 Max (modelId 20025 / 20029)

Igual à 3.1, com estas diferenças:

| controle | existe? | comando exato | prova | precisa de impressora real? |
|---|---|---|---|---|
| camara | **só leitura** | `info.data.temp.curr_chamber_temp` / `target_chamber_temp`; comando para definir não achado | HL `PROTOCOL-VALIDATED.md#L38`; HL `const.py#L93-L95` | não |
| luz | sim | `light/control` tipo 2 (luz da câmara) | HL `PROTOCOL-VALIDATED.md#L106`, `#L113-L124` | não |
| ventilador_caixa | sim | `print/update {settings:{box_fan_level}}` | HL `commands.py#L34` | **sim** (faixa) |
| pausar/continuar, secar, luz | capturados no hardware (S1 Max, firmware 2.6.9.6) | — | HL `PROTOCOL-VALIDATED.md` | não |

### 3.3 Kobra X (modelId 20030)

Igual à 3.1, com estas diferenças:

| controle | existe? | comando exato | prova | precisa de impressora real? |
|---|---|---|---|---|
| home | sim | `axis/move {axis:4 (XY) \| 3 (Z) \| 5 (XYZ), move_type:2, distance:0}` | SX `coordinator.py#L179`, `#L563-L583`; A:1510 | não |
| mover | sim | `axis/move {axis:1\|2\|3, move_type:1\|0, distance}` | SX `coordinator.py#L555-L587`; A:1514 | não |
| ventilador | sim | `fan/setSpeed {fan_speed_pct}` | SX `coordinator.py#L506-L513` | não |
| luz | sim | `light/control` tipo informado no `light/query` (3) | HL `const.py#L419-L422` | não |
| pular_peca | **não** (só leitura) | relatório `skip/query_obj` com `objects_skip_parts`; comando de pular não publicado | SX `coordinator.py#L776-L786`, `README.md#L184-L187` | não |
| camera | sim | `rtspUrl` = `http://IP:18088/live/<código>`, FLV; código muda ao reiniciar e a cada sessão; `/flv` não serve | tspi; SX `README.md#L48-L54`, `camera.py#L26`; HL `coordinator.py#L218-L221`, `#L838-L841` | **sim**: o código expira sem reinício? o repasse local toca? |

### 3.4 Kobra 2 Pro / Plus / Max / Neo

| controle | existe? | prova | precisa de impressora real? |
|---|---|---|---|
| todos | **não confirmado pelo Modo LAN de fábrica.** O firmware de fábrica da Kobra 2 Pro/Plus/Max fala só com o MQTT da nuvem Anycubic; o anycubic_ha_local marca a Kobra 2 como "experimental, protocolo antigo, não validado" e recusa o firmware antigo; o Rinkhals só suporta a Kobra 2 Pro com uma placa específica. Kobra 2 Neo: nada achado. | https://github.com/anjomro/kobra-unleashed/blob/db2a17a499dc01f17d7f30db67560ea47167b1dc/README.md#L4; HL `README.md#L62`, `custom_components/anycubic/anycubic_local/handshake.py#L71-L72`; R `README.md#L35` | **sim**: com firmware atual, o `/info` na 18910 responde? Até lá o agente diz "Esta impressora não usa o aperto de mão do Modo LAN que o Filuna conhece" (A, `aperto_de_mao`) |

### 3.5 Não conecta pela rede

Anycubic Kobra (1ª geração), Kobra Max, Kobra Plus, Kobra Neo, i3 Mega S, Chiron, Vyper, Predator, 4Max Pro,
4Max Pro 2: só USB/cartão. O Filuna fatia e salva o arquivo; não há controle, câmera nem envio pela rede.

### 3.6 Dúvidas abertas das fontes
1. `print/start` no tópico `web` (agente) ou `slicer` (KC, Rinkhals)? [REAL]
2. `feedFilament` pelo LAN: formato só da nuvem. [REAL]
3. Faixa de `box_fan_level`. [REAL]
4. `axis/move` na Kobra 3 e S1. [REAL]

---

## 4. Laboratório (`/root/trabalho/lab-120-anycubic/`)

Nada sai de `127.0.0.1`; nenhuma impressora real foi acessada.

| Arquivo | Para quê |
|---|---|
| `kobrax_falsa.py` | Kobra X falsa: HTTP 18910 (`/info`, `/ctrl` com AES e 1,5 s de atraso), MQTT 3.1.1 sobre TLS na 19883 (responde `info/query` com `urls.rtspUrl` e `fileUploadurl?s=SEGREDOENVIO`, `light/*` tipo 3, `video/startCapture` → `initSuccess` + `rtspUrl`, `stopCapture` → `pushStopped`), HTTP 18088 (`/live/<código>` = FLV com 1 quadro H.264, `/flv` = 404). `/lab/reiniciar` troca o código. Opções `--sem-video`, `--sem-porta-video`, `--codigo-por-sessao`. Registra todo comando em `comandos.log`. Usa só `cryptography` (já no servidor). |
| `lab_kobrax.cpp` | o agente de verdade contra a falsa (com `-DANTIGO`, o agente do commit base) |
| `compilar-testes.sh` | compila só agente + MQTT + testes Anycubic + Catch2 num executável pequeno (`testes-anycubic`) |
| `compilar-lab.sh` | compila `lab-novo` e `lab-antigo` |
| `cenario.sh <nome> [opções]` | sobe a falsa, roda `lab-novo` e guarda `saida-<nome>.log` |

### 4.1 Cenário A — normal (`saida-normal.log`) [PROVADO]
```
LAB OK  : luz durante o aperto de mão espera a conexão e é enviada (retorno 0)
LAB OK  : controle com o número de série de outra impressora é recusado
LAB OK  : câmera = endereço informado pela impressora, exatamente como veio
LAB OK  : tipo do vídeo verificado pelos primeiros bytes = flv
LAB OK  : ajustes.camera_tipo = flv (para a tela)
LAB OK  : Raio X (bruto) sem código do vídeo, sem código do envio e sem IP
LAB OK  : impressora falsa trocou o código
LAB OK  : depois do reinício a câmera passa para o endereço novo e é verificada de novo
LAB fim: 0 falha(s)
grep código1: 0, código2: 0, IP: 0, SEGREDOENVIO: 0
```
O mesmo cenário com o agente antigo (`saida-antigo.log`): luz `-2` em 0 ms; câmera registrada `…:18088/flv` (404);
o código aparece em 2 linhas do registro; controle para outra impressora volta 0.

### 4.2 Cenários B e C — sem vídeo [PROVADO]
- B `--sem-video` (porta atende, tudo 404): registra uma vez
  `sem vídeo em http://<ip>:18088/live/*** (tentativa 1): HTTP/1.1 404 Not Found; Content-Type text/plain; primeiros bytes 6e616f`
  e `… /flv …` igual; nas tentativas pares: "a porta do vídeo atende; relendo o endereço sem reabrir a captura".
- C `--sem-porta-video` (porta fechada): `sem vídeo … : conexão recusada`; nas tentativas pares:
  "porta do vídeo fechada, reabrindo a captura" (stop/start como antes).

---

## 5. Testado e não testado

**Testado:** sintaxe do agente com os comandos da pasta Linux (`sintaxe-120-anycubic.sh`, rc=0); 14 casos Catch2
Anycubic (8 antigos + 6 novos), todos passando no executável pequeno do laboratório; laboratório A, B, C e antigo.

**Não testado:** o programa inteiro (não compilado, por regra); `slic3rutils_tests` pelo CMake (só a linha nova no
`CMakeLists.txt`); Windows; a tela (pedidos A e C não feitos — arquivos de outra etapa); nenhuma impressora real.

**Precisa de impressora real (com alguém presente):**
1. Kobra X: o `rtspUrl` toca pelo repasse local? O código expira sem reinício? Cada `startCapture` troca o código (o
   `pushall` manda `startCapture` periódico)?
2. Kobra X e Kobra 3 V2: a luz acende na 1ª vez ao abrir o cartão (caso dos 5 erros)?
3. Kobra 3/S1: `axis/move` (home e mover) funciona?
4. `box_fan_level`: faixa.
5. `print/start` no tópico `web`.
6. Kobra 2 Pro/Plus/Max com firmware atual: tem Modo LAN?
