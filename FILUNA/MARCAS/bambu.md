# Bambu Lab no Filuna (Modo LAN, agente `filuna_bambu_lan`)

Versão: 21/12/2026 · ramo `filuna/2.5.120-bambu` (base `f49ab70318`) · plano geral em `FILUNA/MOTOR-ORCA-SEGUNDO-PLANO.md`.
Escopo (decisão do dono): só os modelos do catálogo do Filuna — A1, A1 mini, A2L, H2C, H2D, H2D Pro, H2S, H3C, P1P,
P1S, P2S, X1, X1 Carbon, X1E, X2D. O agente `bbl` (plug-in fechado) fica fora.

Marcas: **[PROVADO]** = conferido no código (com arquivo:linha) ou em teste que roda; **[FONTE]** = fonte pública aberta
(abaixo), não testado em impressora; **[REAL]** = só a impressora de verdade responde.

Fontes abertas lidas (cópias em `/root/trabalho/lab-120-bambu/fontes/`, nada delas entra no Filuna):

- Bambu Studio (AGPL), `bambulab/BambuStudio` `9d78c04` (21/12/2026): `src/slic3r/GUI/DeviceCore/DevAxisCtrl.cpp`,
  `DeviceManager.cpp`, `StatusPanel.cpp`, `resources/printers/*.json`.
- OpenBambuAPI `cc383a2`: `mqtt.md`, `video.md`, `cloud-x509-auth.md`.
- ha-bambulab `ff2010c`: `README.md` (tabela de autorização), `pybambu/models.py` (bit 29 / flag3), `pybambu/const.py`,
  `docs/camera-relay.mdx`.

Regras que valem aqui: nada contorna a trava da Bambu (Modo Desenvolvedor é ligado pelo cliente na tela da impressora;
o Filuna só **avisa**); nada move ou aquece sozinho; nenhum IP, código de acesso, número de série ou token em registro.

---

## 1. O que mudou no código desta etapa (só `FilunaBambuLanAgent` e testes)

1. **Mover / extrudar igual ao Bambu Studio** [PROVADO por teste]. O agente agora sobrescreve
   `command_axis_control`. Antes ia o padrão do Orca (`Utils/IPrinterAgent.hpp:181-206`): `G91 / G1 / G90`, sem limite de
   curso e ignorando o `xyz_ctrl`. Agora vai o que o Bambu Studio manda (`DevAxisCtrl.cpp`, `DevAxis::Ctrl_Axis`):
   - impressora que anuncia `xyz_ctrl` (relatório `fun` bit 38, `GUI/DeviceManager.cpp:5483`): `{"print":{"command":"xyz_ctrl","axis":…,"dir":±1,"mode":0|1}}` (passo 1 mm ou 10 mm);
   - senão: `M211 S / M211 X1 Y1 Z1 / M1002 push_ref_mode / G91 / G1 <eixo><valor> F<vel> / M1002 pop_ref_mode / M211 R`
     — **limites de curso ligados durante o movimento** (o padrão do Orca não liga);
   - extrudar/recuar: `M83 / G0 E±10 F900` (igual).
   O sinal (inversão de Y e Z em máquina que não é CoreXY) ficou **igual** ao de antes e ao do Bambu Studio — ver seção 2.
2. **Resposta real de qualquer comando** [PROVADO por teste]. `ler_resposta`, `set_on_resposta_fn`, `enviar_e_esperar`,
   `resposta_de`: o agente reconhece no report a resposta com o mesmo `sequence_id` (`result`, `reason`, `err_code`),
   guarda as 64 últimas e avisa quem pediu. O relatório (`push_status`) nunca vira resposta. Nada muda no que o
   DeviceManager recebe, **a não ser** que se ligue `set_erro_so_no_filuna(true)` (desligado por padrão): aí o
   `err_code` sai da mensagem que vai ao DeviceManager, que deixa de abrir a janela de erro do Orca
   (`GUI/DeviceManager.cpp:3429-3437`, `add_command_error_code_dlg`); o erro continua chegando pelo agente.
3. **Trava do Modo Desenvolvedor só informada** [PROVADO por teste]. `exige_assinatura()` lê o relatório como o
   ha-bambulab (`fun` bit 29; sem `fun`, `flag3` bit 4): 1 = a impressora só aceita mensagem assinada (Modo
   Desenvolvedor desligado), 0 = aceita, −1 = ainda não sabe. A recusa por essa trava (`reason` "mqtt message verify
   failed", `err_code` 0x05024007 / 0x05024009) vira o texto "ligue o Modo LAN e o Modo Desenvolvedor…". O Filuna não
   assina nada e não tenta outro caminho.
4. **Tipo da câmera por modelo** [PROVADO por teste; tabela por FONTE]: `tipo_camera(modelo, rtsp_url)` e
   `tipo_camera()` da impressora conectada (lê `ipcam.rtsp_url` do relatório).
5. **Registros sem dado sensível** [PROVADO no código]: tirados o IP e o número de série de 6 registros do agente
   (achada pela porta 8883, FTPS, memória interna, apagar do cartão). A resposta de comando é registrada só com
   grupo, comando, resultado, motivo e código.

Testes: `tests/slic3rutils/test_filuna_bambu_comandos.cpp` (7 casos + 1 escondido de laboratório com TLS). Saída na
seção 9.

---

## 2. Eixos: modelo → arquitetura → sinal (pergunta 1)

**Como o Bambu Studio faz** [PROVADO no código da Bambu]: o painel manda **−10 no botão "subir" do Z** e +10 no
"descer" (`StatusPanel.cpp` `on_axis_ctrl_z_up_10` → `Ctrl_Axis("Z", 1.0, -10.0f, 900)`); a seta "para cima" do XY
manda `Y +10`. Em máquina que **não** é CoreXY, Y e Z são invertidos (`DevAxisCtrl.cpp`, também no `xyz_ctrl`, `dir = -dir`).
O rótulo muda: CoreXY mostra "Mesa"; i3 mostra "Z" (`StatusPanel.cpp` ~4860). Resultado: no painel da Bambu a seta
sempre move **a peça que anda** no sentido da seta:

- CoreXY (mesa sobe e desce em Z; cabeça anda em X e Y): "subir" → `G1 Z-10` → a mesa sobe.
- i3 (A1, A1 mini, A2L: bico sobe e desce em Z; mesa anda em Y): "subir" → `G1 Z+10` → o bico sobe; seta "para trás"
  → `G1 Y-10` → a mesa vai para trás.

Então **a inversão do Orca está certa para o painel da Bambu** (mesma regra, mesmo sinal). [PROVADO]

**O problema é a tela do Filuna** [PROVADO]: os botões são "X −/X +, Y −/Y +, Z −/Z +" (`web/dispositivo.html:479-480`)
e mandam a distância com o sinal do botão (`:593`); `FilunaDispositivos.cpp:1997-1999` passa esse número direto para
`command_axis_control`. Para o Klipper "Z +" é `G1 Z+10` (o bico se afasta da mesa). Na Bambu i3 o mesmo "Z +" sai
`G1 Z-10`: **o bico desce em direção à mesa**. Na Bambu CoreXY "Z +" sai `G1 Z+10` (a mesa desce, certo).

| Modelo (catálogo) | Código | Arquitetura (`resources/printers/*.json`) | Tela "X +" | Tela "Y +" hoje | Tela "Z +" hoje | Certo? |
|---|---|---|---|---|---|---|
| A1 mini | N1 | i3 | G1 X+ | G1 **Y−** | G1 **Z−** (bico desce) | ✘ Y e Z trocados |
| A1 | N2S | i3 | G1 X+ | G1 **Y−** | G1 **Z−** | ✘ |
| A2L | N9 | i3 | G1 X+ | G1 **Y−** | G1 **Z−** | ✘ |
| P1P / P1S | C11 / C12 | core_xy | G1 X+ | G1 Y+ | G1 Z+ (mesa desce) | ✔ |
| X1 / X1 Carbon / X1E | BL-P002 / BL-P001 / C13 | core_xy | G1 X+ | G1 Y+ | G1 Z+ | ✔ |
| P2S | N7 | core_xy | G1 X+ | G1 Y+ | G1 Z+ | ✔ |
| X2D | N6 | core_xy | G1 X+ | G1 Y+ | G1 Z+ | ✔ |
| H2C / H2D / H2D Pro / H2S | O1C, O1C2 / O1D / O1E / O1S | core_xy | G1 X+ | G1 Y+ | G1 Z+ | ✔ |
| H3C | N10 | core_xy (Bambu Studio `N10.json`) | G1 X+ | G1 Y+ | G1 Z+ | ✔ — o Filuna não tem `N10.json`; `get_printer_arch` cai no padrão `core_xy` (`GUI/DeviceCore/DevConfigUtil.cpp:139`), que por sorte é o certo |

Com `xyz_ctrl` (fun bit 38) o passo é só 1 mm ou 10 mm (`mode`); o "50 mm" da tela vira 10 mm. [PROVADO no código]

**Pedido para `GUI/FilunaDispositivos.cpp` (não mexi):** na linha do `mover` (hoje `:1997-1999`), desfazer a inversão
para que "+" seja sempre a coordenada da máquina (igual ao Klipper):

```cpp
        else if (tipo == "mover") {
            const std::string eixo = boost::to_upper_copy(f.value("eixo", std::string("x")));
            double            dist = f.value("distancia", 0.0);
            // A tela usa a coordenada da máquina ("Z +" = afastar bico e mesa). O agente segue o painel da Bambu, que
            // inverte Y e Z em máquina i3 (A1, A1 mini, A2L); aqui se desfaz isso.
            if (!o->is_core_xy() && (eixo == "Y" || eixo == "Z"))
                dist = -dist;
            r = o->command_axis_control(eixo, 1.0, dist, eixo == "Z" ? 900 : 3000);
        }
```

E no Despachante (E2, caso 2, impressora ao vivo) fazer o mesmo com `DevPrinterConfigUtil::get_printer_arch` do modelo.
Pedido para `resources/printers/`: copiar `N10.json` (H3C) do Bambu Studio, para o Filuna saber o modelo e não depender
do padrão. Na tela, para Bambu com `xyz_ctrl`, oferecer só 1 e 10 mm.

**Precisa de impressora real:** confirmar em uma A1 ou A1 mini, com alguém do lado, que `G1 Z+10` sobe o bico e
`G1 Y-10` leva a mesa para trás (o código da Bambu diz que sim; ninguém aqui viu). [REAL]

---

## 3. Extrudar / recuar no Modo LAN (pergunta 2)

- Caminho do Orca [PROVADO]: `StatusPanel.cpp:4268-4297` → `command_extruder_control` (`set_extrusion_length`, quando
  `is_enable_np`, H2D/H2C/X2D de dois bicos) ou `command_axis_control("E", 1, ±10, 900)` → agora o do agente (seção 1).
  Ambos saem como `print.*` pelo tópico `device/<série>/request` (testado: `M83 / G0 E10.0 F900`).
- `gcode_line` é aceito no Modo LAN **com o Modo Desenvolvedor ligado** [FONTE: ha-bambulab README, tabela "Bambu Lab
  firmware and authorization": desde X1C 01.08.05.00, P1 01.08.02.00 e A1 01.05.00.00, controles só com "LAN Mode +
  Developer LAN Mode"]. Sem ele, todo `print.*` (inclusive `gcode_line`, `skip_objects`, `project_file`) volta com
  `result:"failed"`, `reason:"mqtt message verify failed"`, `err_code:0x05024007` [FONTE: OpenBambuAPI
  `cloud-x509-auth.md`, tabela "Auth requirements per command class"]. O Filuna **não** contorna: só mostra a frase.
- O que a resposta traz [FONTE: OpenBambuAPI `mqtt.md` "Report structure"]: o mesmo grupo e `command`, o mesmo
  `sequence_id`, `result` ("success" em qualquer caixa), `reason` (às vezes) e os parâmetros do pedido. É o que
  `ler_resposta` lê. [PROVADO por teste com o formato da fonte; o firmware atual de cada modelo é REAL]
- O bico precisa estar acima de 170 °C (o painel do Orca recusa abaixo, `TEMP_THRESHOLD_ALLOW_E_CTRL`); a tela do
  Filuna deve exigir o mesmo e a confirmação com o nome da impressora (plano, seção 2.4).

---

## 4. Pular peça (pergunta 3)

- [PROVADO] `MachineObject::command_task_partskip` (`GUI/DeviceManager.cpp:1568-1576`) monta
  `{"print":{"command":"skip_objects","obj_list":[…],"sequence_id":…}}` e manda por `publish_json` →
  `local_publish_json` → `FilunaBambuLanAgent::send_message_to_printer`, que publica o JSON **sem mudar nada**. O agente
  LAN já repassa; nada a implementar. Teste: o JSON chega idêntico ao tópico de pedido e a confirmação volta por
  `enviar_e_esperar`.
- Só existe se a impressora anuncia (`fun` bit 49, `GUI/DeviceManager.cpp:5492`, `is_support_partskip`) e se o 3MF tem
  os objetos marcados (`PartSkipDialog.cpp:723`). O relatório devolve as peças puladas em `s_obj` [FONTE: OpenBambuAPI
  `mqtt.md` "print.skip_objects"]. Precisa do Modo Desenvolvedor (é `print.*`).
- A tela do Filuna ainda não tem o controle (é E7). **Precisa de impressora real:** números dos objetos de um 3MF real e
  o `s_obj` voltando. [REAL]

---

## 5. Resposta real sem misturar com o relatório e sem janela do Orca (pergunta 4)

Feito no agente (seção 1, item 2). O que falta fora do agente (pedidos):

1. **`GUI/FilunaAoVivo.cpp` `ao_receber` (~110-122)** mescla **toda** mensagem `print` no relatório — a resposta de um
   comando (`command`, `param`, `result`, `reason`) entra no relatório da impressora ao vivo. Pedido:

   ```cpp
       if (!j.is_object() || !j.contains("print") || !j["print"].is_object())
           return;
       // Resposta de comando (tem "result" e não é push_status): não é relatório.
       if (j["print"].value("command", std::string()) != "push_status" && j["print"].contains("result"))
           return;
   ```
   e, para a Bambu ao vivo, ligar `FilunaBambuLanAgent::set_on_resposta_fn` (o agente do ao vivo é
   `FilunaBambuLanAgent`; um `dynamic_cast` basta) para mostrar o resultado na tela.
2. **Despachante / `dispositivos.controle`** (E2/E3): para a Bambu, publicar com `enviar_e_esperar(dev, json, 5000)`
   em vez de "Comando enviado", e mostrar `RespostaComando::texto()`. Para a ativa, o `MachineObject` usa
   `m_sequence_id` (20000+); basta `resposta_de(seq)` logo depois do `command_*`. Só quando a tela mostrar o erro,
   ligar `FilunaBambuLanAgent::set_erro_so_no_filuna(true)` — aí a janela do Orca deixa de abrir.
   **Feito na 2.5.121** para a impressora ativa (`dispositivos.controle` com a chave `motor_unico`): pedido com os
   `sequence_id` do `MachineObject` e resultado real na tela (`FILUNA/CORRECAO-2.5.121-BAMBU-RESPOSTA-E-SELECAO.md`).
   A janela do Orca continua (o `set_erro_so_no_filuna` segue desligado).

---

## 6. Conexões MQTT ao mesmo tempo (pergunta 5)

- **Não há número oficial.** [FONTE, relatos] Fórum da Bambu ("Does LAN mode have a maximum number of connections?",
  09/2023): numa P1P, o 3º Bambu Studio derrubou o 1º; a câmera da P1 aceita no máximo 2. ha-bambulab
  `docs/camera-relay.mdx`: as câmeras RTSP da Bambu "são frágeis" com várias sessões e recomendam **uma conexão
  mantida e repartida**. No Modo LAN o Bambu Handy não conecta (ha-bambulab README: Handy ✘ com LAN + Developer).
- Desenho que isso pede (já é a regra 5 do plano): **uma** conexão MQTT do Filuna por impressora (a ativa **ou** a do
  ao vivo, nunca as duas; troca com espera, plano 2.4) e **uma** sessão de câmera repartida pelo repasse local
  (`Utils/FilunaCameraRelay.hpp`). Sobra folga para um Bambu Studio/Orca em outro computador.
- **Precisa de impressora real:** contar quantas conexões cada série aguenta (P1/A1 com processador menor). [REAL]

---

## 7. Câmera fora da impressora ativa (pergunta 6)

| Modelo | Tipo (`tipo_camera`) | Como (sem plug-in fechado) | Fonte |
|---|---|---|---|
| A1, A1 mini, A2L, P1P, P1S | `jpeg_6000` | TLS na porta 6000, pacote de 80 bytes com `bblp` + código, depois quadros JPEG com cabeçalho de 16 bytes | OpenBambuAPI `video.md` "A1 and P1"; ha-bambulab `CAMERA_IMAGE` = A1/A2/P1 |
| X1, X1 Carbon, X1E, P2S, X2D, H2C, H2D, H2D Pro, H2S, H3C | `rtsps_322` | `rtsps://<ip>:322/streaming/live/1`, `bblp` + código | `video.md`; ha-bambulab `CAMERA_RTSP` |
| H2* com `ipcam.rtsp_url = "disable"` | `desligada` | o cliente liga "LAN Only Liveview" na tela da impressora | `video.md` "H2 series" |

O que o Filuna já faz para a **ativa** [PROVADO]: `GUI/FilunaDispositivos.cpp:569-590` registra IP e código no repasse
(`CameraRelay::set_bambu`, e `set_bambu_rtsp` quando o relatório traz `rtsps://`) e a tela recebe só
`http://127.0.0.1:<porta>/bambu?d=<série>` (JPEG) ou `/bambu-rtsp?d=` (FLV). O código não vai para a página.

O que falta para a **não ativa** (pedidos, nada no agente precisa de plug-in):

1. `GUI/FilunaAoVivo.cpp`: quando o agente Bambu ao vivo conecta, `CameraRelay::set_bambu(dev, ip, codigo)` (o acesso
   já está em `m.acesso`); quando o relatório trouxer `ipcam.rtsp_url` começando com `rtsps://`,
   `CameraRelay::set_bambu_rtsp(dev, url)` (ou pedir `tipo_camera()` ao agente).
2. `GUI/FilunaDispositivos.cpp`: montar `camera_repasse` / `camera_flv` também no cartão da impressora ao vivo, como nas
   linhas 569-590, e `web/dispositivo.html:493-494` parar de mostrar câmera só da ativa (E2).
3. Antes disso, a E1b (limpar o que vai ao site): o endereço do repasse leva a série (`d=`).

Não gravei `Filuna::set_camera_url` no agente de propósito: `camera_do_agente` (`FilunaDispositivos.cpp:447-472`)
passaria o texto para a tela como endereço de vídeo, e a tela tentaria tocar. **Precisa de impressora real:** câmera
RTSPS de H2/X2D pelo repasse; limite de sessões. [REAL]

---

## 8. Tabela de capacidades por modelo

Igual para todos os modelos do catálogo, salvo as colunas "Só em". "Dev" = precisa do Modo Desenvolvedor ligado pelo
cliente (todo `print.*`, FONTE seção 3). Prova "código" = caminho do Orca/Filuna lido; "teste" = coberto por teste aqui.

| Controle | Existe? | Comando exato | Só em | Prova | Impressora real? |
|---|---|---|---|---|---|
| bico | ✔ (Dev) | `print.gcode_line` `M104 S<t>`; dois bicos: `print.set_nozzle_temp` (`DeviceManager.cpp:1691-1715`) | todos | código | sim (firmware atual) |
| mesa | ✔ (Dev) | `print.set_bed_temp` se `fun` anuncia, senão `M140 S<t>` (`IPrinterAgent.hpp:159-171`) | todos | código | sim |
| câmara | ✔ (Dev) | `print.set_ctt` (`DeviceManager.cpp:1718-1730`) se `SupportChamberEdit()` | modelos com câmara aquecida (H2*, X1E…; a impressora anuncia) | código | sim |
| home | ✔ (Dev) | `print.back_to_center` (fun bit 32) ou `G28` (`IPrinterAgent.hpp:147-158`) | todos | código | sim |
| mover | ✔ (Dev) | `print.xyz_ctrl` (fun bit 38) ou `M211…G91 G1…M211 R` (agente, seção 1) | todos; **sinal errado na tela para A1/A1 mini/A2L** (seção 2) | teste | sim (sentido físico na A1) |
| extrudar | ✔ (Dev) | `M83 / G0 E10 F900` ou `print.set_extrusion_length` (2 bicos) | todos | teste | sim |
| recuar | ✔ (Dev) | `M83 / G0 E-10 F900` ou `set_extrusion_length` −10 | todos | teste | sim |
| carregar | ✔ (Dev) | `print.ams_change_filament` (`DeviceManager.cpp:1736-1760`) | com AMS / AMS lite | código | sim |
| descarregar | ✔ (Dev) | `print.ams_change_filament` (descarregar) | com AMS / AMS lite | código | sim |
| luz | ✔ | `system.ledctrl` `chamber_light` (`DevLampCtrl.cpp:40-42`) — `system.*` não pede assinatura (FONTE) | todos | código | sim |
| ventilador (peça) | ✔ (Dev) | `M106 P1 S<0-255>` ou `print.set_fan` (`DevFan.cpp:53-70`) | todos | código | sim |
| ventilador_aux | ✔ (Dev) | `M106 P2 S…` | se `GetSupportAuxFanData()` (P1S, X1, H2…; A1 não) | código | sim |
| ventilador_caixa | ✔ (Dev) | `M106 P3 S…` | se `GetSupportChamberFan()` | código | sim |
| velocidade | ✔ (Dev) | `print.print_speed` `param` 1-4 (`DeviceManager.cpp:1935-1942`) | todos | código | sim |
| pausar | ✔ (Dev) | `print.pause` | todos | código | sim |
| continuar | ✔ (Dev) | `print.resume` | todos | código | sim |
| parar | ✔ (Dev) | `print.stop` (`DeviceManager.cpp:1578-1586`) | todos | código | sim |
| emergência | ✘ | não há comando de parada de emergência no protocolo aberto; `M112` por `gcode_line` não usado (risco, sem prova) | — | — | — |
| pular_peça | ✔ (Dev) | `print.skip_objects` `obj_list` (repassado sem mudança) | se `fun` bit 49 e 3MF com objetos marcados | teste | sim |
| arquivos | ✘ hoje | o agente não lista o cartão (`Filuna::arquivos` vazio para Bambu); possível por FTPS 990 `LIST` (já usado para enviar) | com cartão | código | sim |
| câmera | ✔ ativa / ✘ não ativa | JPEG 6000 ou RTSPS 322 pelo repasse local (seção 7) | tabela 7 | código + teste do tipo | sim |
| enviar_e_imprimir | ✔ (Dev) | FTPS 990 (cartão) ou porta 6000 (memória interna) + `print.project_file`, com espera da resposta (`FilunaBambuLanAgent.cpp` `start_local_print`) | todos (sem memória interna: A1, A1 mini, P1, X1 só com cartão) | código + testes antigos | sim |
| AMS (RFID / calibrar / bandeja) | ✘ | o agente não sobrescreve `command_ams_refresh_rfid/calibrate/select_tray` (`IPrinterAgent.hpp:115-122` recusa) | — | código | — |

---

## 9. O que foi e o que NÃO foi testado

Testado (no servidor, sem impressora):

- `test_filuna_bambu_comandos.cpp`: eixos e sinais por arquitetura, `xyz_ctrl`, extrusão, leitura de resposta
  (sucesso, trava do Modo Desenvolvedor, recusa comum, relatório que não é resposta), leitura do bit 29 / flag3, tipo de
  câmera por modelo, e pelo broker MQTT falso: pular peça (JSON idêntico + confirmação), extrudar pelo método do Orca,
  recusa reconhecida, `err_code` fora do DeviceManager quando ligado, prazo sem resposta, relatório com a trava e câmera
  de P1S e X1 Carbon.
- Os testes antigos `test_filuna_bambu_lan.cpp` continuam passando com o agente novo.
- Laboratório com **TLS** (caso escondido `[lab_bambu]`) contra `/root/trabalho/lab-120-bambu/emu_bambu_comandos.py`
  (certificado próprio, CN = série de teste), nos dois modos: Modo Desenvolvedor ligado (tudo aceito) e desligado
  (tudo recusado com 0x05024007, trava lida do `fun`).
- Checagem de sintaxe do agente com as opções do programa: rc=0.

Como rodar: `bash /root/trabalho/lab-120-bambu/compilar-teste.sh` (compila só o agente, o cliente MQTT, dois arquivos
pequenos e os dois testes; o executável usa `stubs_lab.cpp` no lugar de 4 funções de libslic3r que os testes não usam)
e depois `/root/trabalho/lab-120-bambu/obj/teste_bambu "[FilunaBambuComandos],[FilunaBambuLan]"`.

NÃO testado:

- Nada em impressora real (regra do dono). Formatos de resposta vêm do OpenBambuAPI, não de captura própria.
- O programa inteiro não foi compilado nem rodado; a tela não foi aberta.
- O executável de teste do CMake (`slic3rutils_tests`) não foi ligado; os testes rodaram no executável pequeno do
  laboratório, compilados com as mesmas opções Release.

## 10. Dúvidas que só a impressora real resolve

1. A1/A1 mini/A2L: sentido físico de `G1 Z+10` e `G1 Y-10` (seção 2).
2. Cada firmware: o `fun` anuncia `xyz_ctrl` (bit 38)? A resposta vem com `sequence_id` igual? `err_code` da trava é
   0x05024007?
3. Quantas conexões MQTT e de câmera cada série aceita.
4. `skip_objects` com números de objeto de um 3MF real; `s_obj` no relatório.
5. Câmera RTSPS de H2/X2D/H3C pelo repasse; "LAN Only Liveview" desligado de fábrica nas H2.
