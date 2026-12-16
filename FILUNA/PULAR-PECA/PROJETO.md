# Pular peça no meio da impressão — projeto e regras de construção

Pedido do Anderson (16/12/2026). Documento para a sessão que vai construir, no próximo update.
Estado: **estudo e simulação prontos; nada foi testado em impressora física; nada foi mudado no Slicer nem no site.**

## 1. O que é

Uma peça soltou da mesa. O cliente escolhe essa peça e ela **para de ser impressa; as outras continuam**.
Não é pausar. É o "pular objeto" que o app da Bambu e a tela da Anycubic já têm.

Origem: cliente (Lanny / Caio Eloi, Bambu A1) perdeu 2 de 24 peças numa impressão de mais de 19 h e não achou como pular no Filuna.

## 2. Exigências do Anderson (não negociáveis)

1. **Camada fechada**: depois de pular, todas as peças boas ficam com a mesma camada. Nunca uma na 19 e outras na 18.
2. **Tempo**: medir quanto o Filuna demora para preparar a continuação, e quanto tempo o bico e a peça ficam parados (peça fria marca e pode nem grudar).
3. **Nunca calibrar com peça na mesa**: ao retomar, a impressora não pode voltar à partida zero, achar a posição do bico encostando na mesa nem medir a mesa. O bico bateria em tudo.
4. **Testar primeiro em cenário simulado**, depois na impressora física, com alguém presente.
5. Regras gerais do Filuna: só trabalho testado; dizer o que foi e o que não foi testado; correção não quebra o que já funciona.

## 3. Dois caminhos

### Caminho A — a impressora já tem o comando (preferido)

O Filuna só manda o comando. A impressora cuida da camada e não recalibra. Exigências 1 e 3 ficam por conta dela.

| Impressora | Como | Estado do estudo |
|---|---|---|
| Bambu (A1, A1 mini, P1, P2S, X1) | MQTT local (porta 8883, usuário `bblp`, senha = código de acesso). Mensagem: `{"print":{"sequence_id":"0","command":"skip_objects","obj_list":[ids]}}`. Os `ids` são os `identify_id` de `Metadata/slice_info.config` dentro do `.3mf` fatiado, na placa em impressão. A impressora devolve os pulados em `s_obj`. | Comando documentado (OpenBambuAPI `mqtt.md`) e usado por vários projetos em modo LAN. Em firmware novo exige Modo LAN + Modo Desenvolvedor. **Não testado por nós.** |
| Klipper/Moonraker (Snapmaker U1, Creality K1/KE, Flashforge com Klipper) | `EXCLUDE_OBJECT NAME=<nome>` pelo Moonraker. O arquivo precisa ter `EXCLUDE_OBJECT_DEFINE/START/END` (opção "excluir objetos" do processo) e a impressora precisa ter `[exclude_object]` ligado. Ler `exclude_object.objects` e `excluded_objects` para montar e conferir a lista. | Padrão do Klipper. **Não testado por nós em cada modelo.** |
| Anycubic Kobra (X, 3 V2, S1) | MQTT local do modo LAN (porta 9883, aperto de mão em `:18910/info`). Existe consulta e comando de pular (um plugin do Orca, "Kobra Control", já faz na Kobra X fw 2.0.2.8). | **Comando exato NÃO encontrado em texto.** Fontes para ler: projeto KX-Bridge (`kobrax_client.py`, mudou para gitea.it-drui.de/viewit/KX-Bridge-Release) e `ianloic/anycubic-orca-plugin`. Alternativa: observar o tráfego da Kobra do Anderson quando ele pula pela tela. |
| Marlin / RepRapFirmware | `M486 P<n>`; arquivo com `M486 S<n>`. | Só se o firmware foi compilado com isso. Não estudado a fundo. |

Importante na Bambu: a lista de peças vem do arquivo que está **dentro da impressora** (FTPS). Então dá para pular **mesmo em impressão que não saiu pelo Filuna** (o caso do Caio).

### Caminho B — a impressora não tem o comando ("continuar sem a peça")

Para Elegoo Centauri Carbon / CC2 de fábrica: o protocolo (SDCP) só tem começar (128), pausar (129), parar (130), continuar (131). Não tem pular peça nem envio de comando solto.

Ideia:
1. Pausar e ler onde parou.
2. **Recortar o arquivo original** (não fatiar de novo): começar do ponto da parada e tirar os blocos da peça ruim.
3. Parar o trabalho antigo, enviar o arquivo novo e iniciar.

Este caminho só pode ser ligado para clientes depois do teste físico da seção 6.

## 4. O que a simulação mostrou

Simulador em `FILUNA/PULAR-PECA/simulador/` (roda no servidor, com o Orca do servidor).
Mesa: 6 peças, Elegoo CC2, 100 camadas, 71 mil linhas. 200 paradas sorteadas, 1 peça sorteada para pular.

| Como o Filuna sabe onde parou | Resultado |
|---|---|
| Linha exata do arquivo | **200/200 perfeitas** |
| Só a camada; refaz a camada | 14/200; peças com camada em dobro |
| Só a camada; pula para a próxima | 3/200; peças com camada faltando |
| Espera virar a camada e pausa (atraso 0,5–3 s) | 16/200; peças com camada em dobro |

- Tempo para gerar o arquivo novo: **0,04 s em média, 0,07 s no pior caso** (é recorte de texto).
- Nenhum caso imprimiu na peça pulada.
- Tempo de uma camada nessa mesa: ~16 s (é o que cada peça já espera numa impressão normal).

Impressora falsa (regras copiadas do Klipper, **não** da Elegoo real):
- Arquivo original religado: bate (manda medir a mesa). 200/200.
- Arquivo novo, impressora lembra a posição: funciona. 200/200.
- Arquivo novo, impressora esqueceu a posição depois do Parar: trava. 200/200.

**Conclusões:**
1. A exigência 1 só é cumprida com a **posição exata** da parada. Saber só a camada não serve.
2. A exigência 2 (tempo do Filuna) está resolvida; falta medir upload, reaquecimento e mesa na impressora real.
3. A exigência 3 **não pode ser provada em simulação**. Depende de a impressora real guardar a posição do bico depois do Parar e de não calibrar sozinha ao iniciar arquivo.

Limites do simulador: o tempo não considera aceleração (deu 16,5 min contra 27,8 min do Orca; há correção por escala só na conta da camada); não simula temperatura; as regras da impressora falsa são suposições.

## 5. Regras de construção

### Para todas
- R1. O Slicer sempre grava as peças marcadas no arquivo (processo com "excluir objetos" ligado) e guarda o mapa da mesa (nome, contorno, número de cada peça) junto do envio.
- R2. Tela: desenho da mesa visto de cima, peças numeradas, toque para marcar, **confirmação antes de mandar** ("Pular a peça 3? Não dá para desfazer."). Pular é sem volta.
- R3. Nunca permitir pular a última peça que resta (isso é cancelar).
- R4. Depois do comando, ler de volta a lista de pulados da impressora e só então mostrar "pulada". Se não confirmar, avisar com palavras simples.
- R5. Torre de purga, saia e aba não são peças: não aparecem na lista.
- R6. Só mostrar o botão onde o caminho daquela impressora foi testado. Nas outras, não mostrar nada (não prometer).
- R7. Em impressão multicor, conferir se a troca de cor ligada à peça pulada continua acontecendo (há relato antigo de erro na Bambu com ordem "por objeto").

### Caminho A
- R8. Bambu: tirar os ids de `slice_info.config` do arquivo em impressão; se a impressão não saiu pelo Filuna, buscar o `.3mf` na impressora por FTPS (só esse arquivo de dentro do zip e a imagem da placa).
- R9. Klipper: usar exatamente o nome que a impressora devolve em `exclude_object.objects`.

### Caminho B (só depois do teste físico)
- R10. Nunca fatiar de novo. Recortar o arquivo original (função `gerar` do simulador é a referência).
- R11. O arquivo novo **não pode conter** G28, G29, BED_MESH_CALIBRATE, PROBE, Z_TILT, limpeza de bico nem qualquer comando de calibrar. Conferir por lista antes de enviar e recusar se tiver.
- R12. Primeiro movimento: **subir** o bico (5 mm). Só depois andar de lado. Só depois descer para a camada.
- R13. Trocas de camada e subidas de Z que estavam dentro do bloco da peça pulada continuam no arquivo.
- R14. Acertar a retração ao pular um bloco (não deixar puxada sem devolver nem devolver sem puxar).
- R15. Repetir no começo os últimos ajustes em vigor (ventoinha, temperaturas, aceleração).
- R16. Só usar se a impressora informar a posição exata da parada. Se informar só a camada, **não oferecer** o caminho B.
- R17. Manter a mesa aquecida o tempo todo. Marcar o tempo parado e avisar o cliente do risco de marca.

## 6. Testes físicos que faltam (com alguém presente)

Elegoo do Anderson, **com a mesa vazia** (nada para bater):
1. Imprimir qualquer coisa, pausar: o que a impressora informa? Só camada ou também posição no arquivo / bytes / tempo?
2. Parar e iniciar um arquivo que só sobe o bico 5 mm e anda: ela recusa ("precisa achar a posição")? Calibra sozinha? O início (Cmd 128) aceita desligar a calibração?
3. Ela aceita, dentro do arquivo, um comando que informa a altura atual sem encostar na mesa?
4. Medir: tempo de enviar o arquivo, tempo de reaquecer o bico, quanto a mesa esfria.

Só se 1, 2 e 3 derem certo vale construir o caminho B para a Elegoo.

Bambu A1 e uma Klipper: mesa com 3 peças baratas, pular 1, conferir que as outras 2 terminam e que a lista de pulados volta certa.

## 7. Ordem sugerida

1. Bambu (maior valor, comando conhecido).
2. Klipper (Snapmaker U1, Creality, Flashforge).
3. Anycubic (depois de achar o comando).
4. Elegoo (só depois do teste físico da seção 6).

## 8. Como rodar o simulador

No servidor, em `/root/trabalho/pular-peca` (cópia em `FILUNA/PULAR-PECA/simulador/`):

    /opt/filuna-testvenv/bin/python fatiar_mesa.py 6 20     # gera mesa6.gcode (6 peças, 20 mm)
    /opt/filuna-testvenv/bin/python rodar.py mesa6.gcode 200

Usa o Orca e os perfis do site (`/srv/filuna-v2/atual/app/fatiamento`).

## 9. Fontes

- OpenBambuAPI, `mqtt.md` (comando `print.skip_objects`): github.com/Doridian/OpenBambuAPI
- Bambu, modo desenvolvedor: wiki.bambulab.com/en/knowledge-sharing/enable-developer-mode
- Klipper, Exclude Objects: klipper3d.org/Exclude_Object.html
- Elegoo SDCP (lista de comandos): suchmememanyskill.github.io/OpenCentauri/software/api
- Pedido de "skip object" na CC2: github.com/elegooofficial/CentauriCarbon2/issues/5
- Anycubic LAN: github.com/ianloic/anycubic-orca-plugin, github.com/thysson2701/KX-Bridge
- Retomar impressão sem achar a posição: github.com/xboxhacker/klipper_start_at_layer, github.com/ddann/gcode-recovery

## 10. Reaproveitar o que o Orca já tem (ideia do Anderson, 16/12/2026)

Conferido no ramo `filuna/v1-teste-fisico`: **a tela e o comando de pular peça da Bambu já estão dentro do nosso código**, herdados do Orca.

- Tela: `src/slic3r/GUI/PartSkipDialog.cpp/.hpp` e `SkipPartCanvas.cpp/.hpp` (mesa vista de cima, peças clicáveis). Chamada a partir de `StatusPanel.cpp`.
- Comando: `MachineObject::command_task_partskip(part_ids)` em `DeviceManager.cpp` (monta `print.command = "skip_objects"`).
- Leitura dos já pulados: `m_partskip_ids` (campo `s_obj` do relatório).
- Sinal de suporte: `is_support_partskip` (bit 49 de `fun`).

Regra de construção:
- R18. **Não escrever tela nova.** Reaproveitar `PartSkipDialog` + `SkipPartCanvas` como a tela única de "pular peça" do Filuna, em português, com a identidade do Filuna.
- R19. Separar a tela do envio: a tela devolve a lista de peças escolhidas; cada agente de impressora (`IPrinterAgent` e os `Filuna*Agent` em `src/slic3r/Utils/`) ganha duas funções: "listar peças da impressão atual" e "pular estas peças". Bambu usa o caminho que já existe; Klipper manda `EXCLUDE_OBJECT`; Anycubic manda o comando dela; Elegoo de fábrica responde "não tem" (botão não aparece, R6).
- R20. A fonte do desenho da mesa hoje é o arquivo da Bambu. Para as outras, alimentar a mesma tela com os contornos `EXCLUDE_OBJECT_DEFINE ... POLYGON=` do G-code (o Orca já grava) ou com `exclude_object.objects` do Moonraker.
- R21. Antes de mexer, conferir se a tela da Bambu abre e funciona no Filuna de hoje com a `FilunaBambuLanAgent` (pode estar escondida ou presa ao caminho de nuvem da Bambu). Não foi conferido rodando o programa.

## 11. Situação em 16/12/2026 à tarde e sistema para as impressoras SEM o comando

### O que a outra sessão já fez (lido no ramo `filuna/update-2.5.109`, sem mexer)
- Klipper/Moonraker (Snapmaker U1, Creality K, Qidi e Klipper em geral): lê as peças por `exclude_object` e pula com `EXCLUDE_OBJECT NAME=...` (`FilunaImpressao.cpp`, bloco "Farm fácil (2.5.109)"). Mesa para pular peça no painel da Farm.
- Bambu: o sinal `pular_ok` (`is_support_partskip`) já vai para o site; o envio sai no update dela.
- Para as outras marcas o código diz: "ainda não deixam pular pela rede: a Farm diz que não dá".

Este projeto passa a cuidar **só dessas outras**: Elegoo (SDCP e CC2), Anycubic, Flashforge, PrusaLink.

### Estratégia E — "parar em cima da peça ruim" (resolve a camada fechada sem saber a linha exata)

Problema achado na seção 4: sem a linha exata da parada, sobra camada em dobro ou faltando.
Solução: **o Filuna escolhe o momento da parada.** Ele acompanha a posição do bico (X,Y) que a impressora informa e manda pausar quando o bico **entra na peça ruim**. Se a parada cai dentro da visita à peça ruim:
- tudo o que vem antes dessa visita, naquela camada, está feito;
- tudo o que vem depois não está;
- o que ficou pela metade é justamente a peça que vai ser descartada.

O arquivo de continuação começa logo depois do bloco da peça ruim. Camada fechada, sem dobra e sem falta.

Se a parada passar do ponto e cair numa peça boa, o Filuna percebe (pela posição) e **não continua sozinho**: retoma a impressão normal (comando continuar) e tenta de novo na camada seguinte. Nunca gera arquivo com dúvida.

Simulação (`simulador/estrategia_e.py`, 60 paradas por caso):

| Mesa | Leitura da posição | Parou em cima da peça ruim |
|---|---|---|
| 6 peças pequenas (18 mm; visita de ~2,8 s) | a cada 1 s | 54/60 |
| idem | a cada 0,5 s | 57/60 |
| idem | a cada 2 s | 26/60 |
| 6 peças médias (45 mm; visita de ~12 s) | a cada 1 s | 60/60 |
| idem | a cada 0,5 s | 60/60 |
| idem | a cada 2 s | 56/60 |

Todas as paradas "em cima" deram conferência perfeita (cada peça boa com cada camada uma vez só).
Espera entre o cliente pedir e a impressora parar: ~10 s nas pequenas, ~35 s nas médias.
Os atrasos (0,3–3 s) são suposições; medir na impressora real.

Regras:
- R22. Só oferecer se a impressora informar a posição do bico pelo menos 1 vez por segundo. A CC2 informa (`gcode_move` no estado que a `FilunaElegooCC2Agent` já recebe). SDCP (CC1) tem campo de coordenada no estado; conferir a frequência.
- R23. Parada que não caiu em cima da peça ruim: continuar a impressão e tentar de novo. Máximo de 5 tentativas; depois avisar o cliente.
- R24. Peça muito pequena (visita menor que 2 vezes o atraso medido): avisar que não dá para pular com segurança.
- R25. Valem R10 a R17. A exigência 3 (não calibrar com peça na mesa) continua dependendo do teste físico da seção 6. **Sem esse teste aprovado, nada disso é ligado para cliente.**

### Por marca
- **Elegoo CC2** (`FilunaElegooCC2Agent`): melhor candidata. Fala parecido com Klipper por MQTT e informa posição. Conferir também se aceita `EXCLUDE_OBJECT` em algum método; se aceitar, vira caminho A.
- **Elegoo CC1 / SDCP** (`FilunaElegooSDCPAgent`): só começar/pausar/continuar/parar. Estratégia E + arquivo de continuação.
- **Anycubic**: tem comando próprio (caminho A); falta achar o texto exato.
- **Flashforge e PrusaLink**: não estudados ainda.
