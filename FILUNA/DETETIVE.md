# Detetive do Filuna: as conexões de cada impressora (2.5.118)

Pedido do proprietário em 20/12/2026: uma ferramenta do próprio Filuna Slicer que descobre por onde cada impressora
conversa com o computador, explica em palavras simples o que não abriu e o que fazer, e avisa o cliente, a Filuna (IA)
e o dono. Este documento é a regra de uso e o retrato do que o código faz hoje. Onde o texto e o código divergirem,
vale o código, e o texto tem de ser corrigido.

**Decisão do proprietário em 20/12/2026, depois do teste com as duas impressoras dele: "Nada para o cliente".** O
painel "Conexões desta impressora" e o botão Investigar **não aparecem mais para o cliente**. O que o Detetive acha vai
só para o sistema (admin do site e painel do notebook). O cliente recebe só os avisos na caixa de mensagens, com o passo
a passo. Na tela isso é a constante `MOSTRAR_AO_CLIENTE = false` no começo de `resources/web/filuna/detetive.js`: com
ela desligada o arquivo não desenha nada, não pede `detetive.estado` e não ouve evento; só `Detetive.cameraFalhou`
continua valendo. O código do painel ficou guardado para o dia em que o dono mandar mostrar de novo. Vale a partir das
telas 1.9.8; a 2.5.118 que está na loja saiu com as telas 1.9.7, que ainda mostram o painel.

O lado do servidor está em `site-v2/docs/detetive.md` (repositório do site). O painel do notebook está no `LEIA-ME.md`
da pasta `filuna-ia`.

## 1. Para que serve

- Descobre por onde vêm o **controle**, a **câmera** e o **arquivo** de cada impressora, e o que pede código de acesso.
- Quando a câmera ou a conexão não abre, diz o motivo em uma frase e o que fazer: no cartão da impressora (câmera) e na caixa de
  mensagens (conexão). O painel da impressora não aparece para o cliente (decisão de 20/12/2026).
- Só lê. Nunca envia comando para a impressora e nunca contorna trava do fabricante.
- Guarda um resumo (o "mapa") na conexão da conta e manda o mesmo resumo ao site, para a Filuna e o dono ajudarem.
- No site, os mapas somados mostram o que funciona em cada modelo.

## 2. Regras de uso

### Quem pode ligar o quê

| O que | Quem liga | O que passa a acontecer |
|---|---|---|
| Botão **Investigar** (tela Dispositivos › impressora, painel "Conexões desta impressora") | **Ninguém, hoje:** o painel está escondido do cliente (`MOSTRAR_AO_CLIENTE = false`, decisão de 20/12/2026). O botão volta junto com o painel, se o dono mandar. Não depende de chave. | Quando existe: olha a rede, grava o mapa e avisa o site. Não põe aviso na caixa e não registra câmera, a não ser que as chaves abaixo estejam ligadas. |
| **Suporte remoto** (ação `detetive.investigar`) | O dono, só com o acesso remoto autorizado pelo cliente e a categoria Diagnóstico. Não depende de chave. | O mesmo que o botão, só para impressora que o programa já conhece (leva só o `dev_id`, nunca um endereço). Nunca põe aviso na caixa do cliente e nunca registra câmera. |
| Chave **`detetive`** | O dono, no site (`slicer_chave.detetive`) | Liga a investigação automática (os gatilhos da seção 3) e os avisos ao cliente na caixa de mensagens. |
| Chave **`detetive_operador`** | O dono, no site (`slicer_chave.detetive_operador`) | Deixa o programa mostrar no cartão a câmera que o Detetive achou e que o agente da marca não anunciou. Só em impressora Klipper (agentes `snapmaker`, `qidi`, `crealityprint`, `moonraker`). |
| Variável **`FILUNA_DETETIVE=0`** | Quem cuida do computador | Desliga tudo naquele computador, inclusive o pedido do suporte remoto (e o botão, quando o painel estiver ligado). É lida uma vez, ao abrir o programa. |

As duas chaves nascem em `nenhum` (desligadas para todos). Valores possíveis: `nenhum`, `admin` (só a equipe),
`plano_beta` (equipe e contas com o plano Beta ativo), `todos`. Não existe ligar para uma conta avulsa.
Sem conta, ou sem resposta do servidor, as chaves valem desligadas: o programa fica igual à 2.5.117, mais o pedido
do suporte remoto (o botão do cliente está escondido desde as telas 1.9.8).

**Outra chave do programa, que não é do Detetive (2.5.120):** **`motor_unico`** — `0` (desligada) na versão
**estável**, `1` (ligada) no **beta**. Mesmo esquema de valores no site (`slicer_chave.motor_unico`). Com 1, o cartão da
impressora mostra só os controles que a marca faz de verdade e a linha "Não existe nesta impressora: …"; com 0, tudo
igual à 2.5.119. Regra de uso completa: `FILUNA/MOTOR-ORCA-SEGUNDO-PLANO.md`, seção 7 ("Regra de uso da chave
`motor_unico`") e seção 12.

### O que o Detetive NUNCA faz

- Não manda comando, não aquece, não move, não pausa, não envia impressão nem G-code, não apaga nada.
- Não manda o código de acesso para lugar nenhum e não tenta adivinhar código.
- Não contorna trava do fabricante: só detecta e explica (ver a câmera da Creality, seção 6).
- Não varre a rede: olha um endereço só, e só as 15 portas da tabela (seção 4).
- Não toca nas portas 6000, 322 e 990 da Bambu (câmera e arquivos). Elas não estão na tabela de propósito, e o teste
  confere. A porta 8883 da Bambu é só aberta, e só com a impressora desconectada; o certificado dela não é lido.
- Não abre vídeo contínuo (`?action=stream`, `/flv`): para a câmera, pede uma foto ou faz a pergunta da câmera WebRTC.
- Não lista nem lê arquivos da impressora ou do computador.
- Não olha nada com a impressora **imprimindo, pausada ou em estado desconhecido**.
- Não reconecta sozinho: oferece o botão **Reconectar** na caixa de mensagens, e quem clica é o cliente.
- Só investiga endereço de rede local (10.x, 172.16 a 172.31, 192.168.x, 169.254.x), escrito em números.

### Privacidade: o que sai e o que não sai do computador

**Sai para o site** (um POST em `/api/slicer/v1/detetive`, com a conta do programa): `dev_id`, `cadastro_id`, nome e
modelo da impressora, agente, motivo, o mapa, o que foi feito, versão e compilação do programa. A versão é a do Filuna
Slicer que o cliente vê (`FilunaManutencao::versao_para_mostrar()`: "2.5.118" na Store, ou a do `filuna-build.json` fora
dela), a mesma fonte do Filuna Admin. A 2.5.118 da loja mandava o número do motor ("02.08.01.55"), por engano; corrigido
no código em 20/12/2026 (vale na próxima versão compilada).

**Não sai**: endereço de rede (IP), MAC, nome de rede, endereço de vídeo, código de acesso, o código do repasse local
da câmera, o texto que a impressora respondeu, arquivos e outros aparelhos da rede. O mapa é refeito por lista branca
(`limpar`) antes de ser gravado, mostrado ou enviado: o que não é conhecido some.

Três avisos honestos:

- O `dev_id` é o identificador que o programa usa para a impressora. Em algumas marcas ele é o número de série e, sem
  cadastro, pode ser o endereço local. Ele vai no POST; no site aparece só para o dono.
- O mapa leva o **número da porta** de cada serviço (é uma porta conhecida da marca, não um endereço). As telas do
  cliente não mostram porta.
- O endereço que o cliente digitou para investigar volta só para a tela deste computador: não é gravado, não vai ao
  site, e a recusa do pedido não vai para o diagnóstico do servidor.

## 3. Como funciona

São duas partes, em arquivos separados:

- **Olheiro** (`src/slic3r/Utils/FilunaDetetiveOlheiro.hpp`): olha a rede. Só lê. Roda fora da linha da tela e não
  consulta nada do programa: recebe pronto um "retrato" da impressora (endereço, agente, se está conectada, se está
  imprimindo, se o cartão já tem câmera, se a câmera falhou há pouco).
- **Operador** (`src/slic3r/GUI/FilunaDetetive.cpp`, função `concluir`): recebe o mapa e faz só o que está numa lista
  fechada, sempre na linha da tela.

A tabela e as contas (sem rede) ficam em `src/slic3r/Utils/FilunaDetetiveTabela.hpp`: `portas_a_olhar`, `classificar`,
`mapa_json`, `limpar`, as frases dos problemas e o roteiro "o que fazer".

### O que o Olheiro faz

1. Monta a lista de portas para aquele retrato. Imprimindo ou estado desconhecido: lista vazia.
   Com a impressora conectada ficam de fora a porta de controle da marca dela e a 8883; as portas de câmera da marca
   só ficam de fora quando o cartão já mostra a câmera.
2. Abre **uma porta por vez**, esperando até **1,2 s** cada. Endereço sem ninguém: 15 portas x 1,2 s = 18 s.
   Impressora ligada responde em bem menos, porque a espera acaba assim que a porta aceita ou recusa.
3. Nas portas abertas, faz a leitura que a tabela manda: conexão em até **2 s**, tudo em até **3 s**. Da resposta fica
   só o começo (até 2 KB) e dois cabeçalhos, para classificar; depois é jogada fora. A foto da câmera pode ter até 4 MB;
   as outras respostas, até 64 KB. A pergunta da câmera WebRTC tem 2 s.
4. Classifica e devolve o mapa. Se o programa está fechando, para entre uma porta e outra.

### O que o Operador faz (lista fechada)

1. **Grava o mapa** na conexão da conta (`conexao_json["detetive"]`), só quando mudou em relação ao gravado. Sem
   cadastro, guarda na memória e grava uma vez quando o cadastro aparecer. Mapa feito só com o que o cartão sabe
   (impressora imprimindo) não inaugura a gravação.
2. **Guarda o motivo da câmera**: quando o cartão não tem câmera, ele ganha `camera_aviso` com a frase do problema.
3. **Registra a câmera achada** (só com a chave `detetive_operador`, nunca a pedido do suporte, só agente Klipper, só
   endereço de rede local, só se o agente ainda não tem câmera): câmera por fotos só depois de uma foto de verdade;
   câmera WebRTC da Creality só depois de ela responder à pergunta.
4. **Avisa o cliente** (só com a chave `detetive`, nunca a pedido do suporte): aviso na caixa de mensagens só para
   problema novo, uma vez por impressora e assunto. Problemas que vão para a caixa: `nenhum_servico`,
   `controle_sem_resposta`, `controle_precisa_codigo` e `camera_exige_senha_fabricante`. Problema que some sai da caixa.
   Se o controle caiu e a impressora responde na rede, entra o convite com o botão **Reconectar**.
5. **Avisa o site**: gatilho automático só envia se o mapa mudou ou se algo foi feito; botão e suporte sempre enviam.
   Há um piso de **60 s** entre dois envios da mesma impressora, e mapa igual só vai de novo depois de **10 min**.
   Sem conta no programa, não envia.

### Gatilhos e limites (constantes no começo de `FilunaDetetive.cpp`)

| Gatilho (motivo) | Quando dispara | Precisa da chave `detetive` |
|---|---|---|
| `nova` | Primeira vez que a impressora aparece ligada e parada nesta execução, e ainda não há mapa gravado | Sim |
| `online` | A impressora estava desligada e voltou | Sim |
| `camera_falhou` | A tela pediu a câmera e ela não abriu | Sim |
| `comando_falhou` | Erro em conectar, conectar por endereço, trocar endereço, controle, comando ou reconectar | Sim |
| `manual` | Botão Investigar (escondido do cliente desde as telas 1.9.8; a ação `detetive.investigar` continua no programa) | Não |
| `suporte` | Pedido do suporte remoto | Não |

| Limite | Valor |
|---|---|
| Nenhuma investigação automática no começo do programa | primeiros 90 s (o pedido espera, não se perde) |
| Gatilhos automáticos iguais (impressora + motivo) | contam como um em 60 s |
| Investigação automática por impressora | no máximo uma a cada 10 min |
| Investigações ao mesmo tempo | 2, e nunca duas no mesmo endereço |
| Fila | até 20 pedidos; o mesmo alvo nunca entra duas vezes |
| Passo da fila | relógio de 5 s |
| Outra verificação do Filuna rodando | o pedido espera 60 s, até 3 vezes; depois é deixado de lado (no pedido manual a tela mostra a frase "O Filuna está fazendo outra verificação nesta hora...") |
| Câmera que falhou | vale como problema por 15 min; a tela avisa no máximo a cada 30 s por impressora, e o programa ignora motivo igual repetido em menos de 30 s |
| Endereços digitados guardados para a tela | 20 |

Quando a câmera falha e a impressora foi investigada há menos de 10 min, o Detetive não volta à rede: refaz o mapa só
com o que o cartão sabe. Se o motivo "exige senha" chegou há menos de 15 min, uma falha seguinte sem motivo não o apaga.
O botão e o suporte não têm o limite de 10 min, mas respeitam a fila e o piso de envio ao site.

**Quando o Filuna confere de novo sozinho** (é o que os roteiros da seção 5 prometem ao cliente): só pelos gatilhos
acima, com a chave `detetive` ligada. Não existe conferência de tempos em tempos. Na prática: a impressora estava
desligada no Filuna e voltou (`online`); a câmera foi pedida e não abriu (`camera_falhou`); conectar ou um comando deu
erro (`comando_falhou`). Sempre no máximo uma investigação automática por impressora a cada 10 min, e nenhuma nos
primeiros 90 s do programa. O gatilho que cai dentro desses 10 min é deixado de lado (não fica guardado para depois).

## 4. A tabela de serviços (como está no código)

`tabela()` em `FilunaDetetiveTabela.hpp`. São 18 linhas e 15 portas. Quando uma porta tem mais de uma linha, vale a
primeira que combina com a resposta.

| Porta | Serviço | Função | Marcas | Tipo de leitura | Pede código |
|---|---|---|---|---|---|
| 7125 | `moonraker` | controle | creality, qidi, snapmaker, klipper | GET `/printer/info` (401 ou 403 = pede código) | não |
| 80 | `prusalink` | controle | prusa | GET `/api/version` e procura "prusalink" | sim |
| 80 | `octoprint` | controle | klipper | GET `/api/version` e procura "octoprint" | sim |
| 80 | `http` | painel | qualquer | GET `/api/version`; qualquer resposta vale | não |
| 4408 | `http` | painel | qualquer | só abre a porta | não |
| 5000 | `octoprint` | controle | klipper | GET `/api/version` e procura "octoprint" | sim |
| 5000 | `http` | painel | qualquer | GET `/api/version`; qualquer resposta vale | não |
| 8080 | `mjpeg` | câmera | creality, qidi, snapmaker, klipper, anycubic | uma foto (`/?action=snapshot`: resposta 200, mais de 500 bytes, começo de JPEG) só em agente Klipper; nos outros, só abre a porta | não |
| 8000 | `creality-webrtc` | câmera | creality | GET `/call/webrtc_local` (resposta 200 com JSON) | não |
| 8883 | `bambu-mqtt` | controle | bambu | só abre a porta, e só com a impressora desconectada | sim |
| 1883 | `elegoo-cc2` | controle | elegoo | só abre a porta | não |
| 3030 | `elegoo-sdcp` | controle | elegoo | só abre a porta | não |
| 18910 | `anycubic-lan` | controle | anycubic | só abre a porta | não |
| 18088 | `anycubic-lan` | câmera | anycubic | só abre a porta | não |
| 8898 | `flashforge` | controle | flashforge | só abre a porta | sim |
| 8899 | `flashforge` | controle | flashforge | só abre a porta | sim |
| 554 | `rtsp` | câmera | qualquer | só abre a porta | não |
| 8554 | `rtsp` | câmera | qualquer | só abre a porta | não |

Os ids `ftps` e `ssh` existem na lista de serviços, mas não têm linha na tabela: `ftps` aparece só como rota de
arquivo da Bambu (sabido pela marca, sem tocar na porta) e `ssh` não é usado nesta versão.

Rota do arquivo: é deduzida do controle. `bambu-mqtt` -> `ftps`; `elegoo-cc2` -> `http`; nos outros, o próprio serviço
de controle.

## 5. O mapa e a lista de problemas

### Formato do mapa

```
{"v":1,
 "marca":"creality|qidi|snapmaker|klipper|bambu|elegoo|anycubic|flashforge|prusa|desconhecida",
 "servicos":[{"servico","funcao","porta","aberta","precisa_codigo","sem_codigo_ok"}],   (até 40)
 "rotas":{"controle":"<serviço ou vazio>","camera":"<serviço ou vazio>","arquivo":"<serviço ou vazio>"},
 "problemas":["<id>", ...]}
```

É o mesmo objeto gravado na conta, mostrado nas telas e mandado ao site. Não leva data, contador, endereço nem texto.
`sem_codigo_ok` quer dizer: respondeu de verdade e funciona sem código de acesso.

O que as telas leem é `detetive.estado` (ação e evento):
`{"ligado","automatico","fila":[dev_id],"impressoras":{dev_id:{"mapa","problemas":[{"id","texto","o_que_fazer"}],
"feito":[...],"em","investigando","aviso_camera","nome","motivo","sondou"}},"enderecos":{...},"aviso"}`.
`feito` pode ter `mapa_gravado`, `camera_registrada` e `aviso_cliente`.

### Problemas (lista fechada) e o que fazer

O texto e o roteiro estão em `texto_problema_pt` e `o_que_fazer_pt`. O site usa o mesmo roteiro, frase por frase.

| id | Quando aparece | O que o cliente lê | O que fazer |
|---|---|---|---|
| `nenhum_servico` | Olhou e nenhuma porta abriu | O Filuna não achou a impressora neste endereço. Ela pode estar desligada ou ter mudado de endereço. | Confira se a impressora está ligada e na mesma rede Wi-Fi do computador. Na tela da impressora, veja em Rede o endereço dela: se mudou, conecte de novo no Filuna pelo endereço novo. O Filuna confere a conexão de novo sozinho quando a impressora volta a aparecer ligada nele, no máximo uma vez a cada dez minutos. |
| `controle_sem_resposta` | Desconectada, e a porta de controle da marca não abriu (outra porta abriu) | A impressora não respondeu ao Filuna. | Confira se a impressora está ligada e na mesma rede do computador. Desligue e ligue a impressora e espere um minuto. Se continuar, desligue e ligue também o roteador. O Filuna confere a conexão de novo sozinho quando a impressora volta a aparecer ligada nele, no máximo uma vez a cada dez minutos. |
| `controle_precisa_codigo` | Desconectada, e o controle respondeu mas pede código | A impressora respondeu, mas pede o código de acesso para conectar. | Abra a tela da impressora, ache o código de acesso em Rede e digite no Filuna ao conectar. Se a impressora tiver o modo de rede local (LAN), ligue esse modo antes. |
| `camera_exige_senha_fabricante` | A tela pediu a câmera e a impressora recusou por senha (vale 15 min) | A câmera desta impressora exige a senha de vídeo do fabricante. O Filuna ainda não abre essa câmera. | Esta trava é do fabricante e o Filuna não contorna. A câmera continua disponível no aplicativo do fabricante. O resto funciona normal pelo Filuna: enviar, acompanhar e controlar a impressão. |
| `camera_sem_resposta` | A tela pediu a câmera e ela não abriu, sem motivo de senha (15 min); ou, em Klipper, a porta da câmera abriu mas não deu foto nem resposta | A câmera da impressora não respondeu. | Confira na tela da impressora se a câmera está ligada e se o cabo dela está bem encaixado. Desligue e ligue a impressora, espere um minuto e abra a câmera de novo. |
| `camera_precisa_codigo` | Bambu desconectada, com o controle respondendo e sem câmera no cartão | Esta marca precisa do código de acesso para mostrar a câmera. | Abra a tela da impressora, ache o código de acesso em Rede e digite no Filuna. Depois de conectar, a câmera aparece no cartão da impressora. |
| `camera_nao_encontrada` | Klipper sem câmera no cartão e sem porta de câmera aberta | O Filuna não achou câmera nesta impressora. | Se a sua impressora tem câmera, confira na tela dela se a câmera está ligada. Depois, com a impressora parada, desligue e ligue a impressora: o Filuna confere de novo sozinho quando ela volta a aparecer ligada nele, no máximo uma vez a cada dez minutos. Se ela não tem câmera, não precisa fazer nada. |

Os problemas de câmera achados pela rede só entram quando o controle está de pé, o cartão não tem câmera e não há falha
recente da câmera. Com o controle caído, o problema é o controle.

Regra dos textos (o teste confere): sem número, sem "porta", sem endereço, sem nome técnico de protocolo, e sempre
"código de acesso".

## 6. A câmera WebRTC da Creality (K2, K1C novo, Hi)

Essas impressoras só entregam o vídeo por WebRTC (H.264), na porta 8000.

**Como chega.** O agente da Creality marca a câmera como `webrtc://<ip>:8000/call/webrtc_local`. O cartão troca isso
pelo repasse local e registra a impressora nele. Quem recebe o vídeo é o navegador embutido do programa
(`resources/web/filuna/camera-webrtc.js`, no rodapé). A conversa de abertura passa pelo programa
(`src/slic3r/Utils/FilunaCameraWebrtc.hpp`, ação `camera.webrtc.negociar`): um POST em `/call/webrtc_local` com o pedido
de vídeo, e a resposta da impressora volta para a tela. O pedido leva só caminhos diretos de rede local, com o
endereço deste computador na rede da impressora.

**O repasse local** (`src/slic3r/Utils/FilunaCameraRelay.hpp`). Escuta só em 127.0.0.1. A tela entrega cada quadro em
`/webrtc-in` e o repasse distribui como FLV em `/webrtc`, igual às outras câmeras (tela Dispositivos, site e app). As
duas rotas exigem o código desta execução (128 bits sorteados ao abrir o programa), que nunca sai do computador, e só
valem para impressora registrada.

**Só abre por pedido.** A página não abre nada sozinha: o repasse avisa "pedir" quando alguém quer ver e não há imagem.
Pedir só uma foto (`m=foto`) não liga a câmera. Uma sessão por impressora.

| Limite | Valor |
|---|---|
| Pedido de abertura à impressora | no máximo um a cada 4 s por impressora; tudo em até 8 s |
| Tamanho do pedido de vídeo da tela | até 32 KB |
| Aviso "pedir" do repasse | quando não chega quadro há 8 s, no máximo um a cada 5 s |
| Ninguém assistindo | a câmera é fechada depois de 45 s |
| Entrada sem quadro | fecha em 20 s |
| Na tela | negociação até 15 s; sem quadro por 8 s a sessão é refeita; ligação caída por 5 s fecha |
| Um quadro / um grupo de quadros | até 2 MB / até 4 MB |

**O limite: a senha de vídeo do fabricante.** Com a senha de vídeo ligada na impressora, ela recusa o pedido. O Filuna
reconhece a recusa (resposta 401 ou 403, ou erro que fala de autorização) e mostra: "Esta impressora exige a senha de
vídeo do fabricante; o Filuna ainda não abre essa câmera." O Detetive transforma isso no problema
`camera_exige_senha_fabricante`. O Filuna **não** pede, não guarda e não tenta essa senha. O controle e o envio de
arquivo continuam funcionando.

**O Detetive e essa câmera.** O Olheiro só faz a pergunta de leitura (GET em `/call/webrtc_local`); não abre vídeo.
Essa pergunta é uma função própria (`creality_webrtc_responde`); o agente da Creality continua igual ao da 2.5.117.

## 7. Caminhos de uso

**Cliente, no Filuna Slicer.** O cliente não faz nada e não vê painel nem botão (decisão do dono, 20/12/2026). Com a
chave `detetive` ligada para a conta dele, o Filuna confere a conexão sozinho (gatilhos da seção 3) e, quando acha
problema de conexão, põe um aviso na **caixa de mensagens** com o que aconteceu e o passo a passo do que fazer (o
roteiro da seção 5). Se a impressora responde na rede mas o Filuna não está conectado, o aviso traz o botão
**Reconectar**. Quando o cartão não tem câmera e o Detetive sabe o motivo, o cartão mostra a frase. Nenhum roteiro manda
"tocar em Investigar": os três que mandavam dizem agora quando o Filuna confere de novo sozinho.

**Painel "Conexões desta impressora" (guardado, desligado).** O código continua em `resources/web/filuna/detetive.js`.
Com `MOSTRAR_AO_CLIENTE = true` ele mostraria, em Dispositivos › impressora, as três rotas, o que a impressora oferece, o
que pede código, cada problema com "O que fazer", o que o Filuna fez, a hora da última investigação, o botão
**Investigar** / "Investigar de novo" e o link "Como o Filuna investiga". Só ligar com ordem do dono. O defeito que fazia
o painel piscar (o estilo ia dentro do próprio painel e sumia a cada duas atualizações) está corrigido: o estilo entra
uma vez no `<head>` da página. O pedido manual que continua existindo hoje é o do **suporte remoto** (abaixo).

**Cliente, no site.** Página pública `/ajuda/conexao-de-impressoras` (atalho em Contato e em Conta › Suporte), com o
passo a passo de cada problema.

**Dono, no painel do notebook** (programa Filuna IA). Menu Operação › **Detetive**: faixa "Como usar o Detetive",
clientes e impressoras com problemas e "O que fazer", seção "O que funciona por modelo" e o botão "Investigar agora"
(só aparece quando o cliente está com o acesso remoto ligado). A Luna tem a ferramenta de leitura `site_detetive`.

**Admin, no site.** `/admin/detetive` (menu Filuna Slicer › Detetive das impressoras): "Como usar" no topo, o valor de
hoje das duas chaves, clientes, impressoras, problemas com o que fazer e "O que funciona por modelo". O mesmo em JSON:
`GET /api/admin/v1/detetive` (app Filuna Admin e painel do notebook). Problema novo vira aviso do tipo "Detetive das
impressoras" no app.

**Filuna IA do site.** Ferramenta de leitura `filuna_conexoes_da_impressora`: conta ao cliente, em palavras, por onde
vêm o controle, a câmera e o arquivo, os problemas, o passo a passo e o que acontece em outras impressoras do mesmo
modelo (só a contagem). Sem porta, sem endereço. O conhecimento está em
`site-v2/app/conhecimento/detetive-das-impressoras.md`.

**Suporte remoto.** Com a autorização do cliente em vigor e a categoria Diagnóstico:
`POST /api/admin/v1/remoto/<sessão>/comando` com a ação `detetive.investigar` e só o `dev_id`. No programa, a lista fica
em `resources/web/filuna/ponte.js`. `detetive.estado` e `detetive.camera_falhou` não estão na lista do suporte.

## 8. Como testar

Tudo abaixo roda no servidor de trabalho, sem impressora e sem compilar o programa inteiro.

| O que prova | Comando | Resultado esperado |
|---|---|---|
| Tabela e classificador (17 casos, sem rede) | `/root/trabalho/detetive/teste/teste-classificador.sh` | `All tests passed (2522 assertions in 17 test cases)` e `fim rodar rc=0` |
| Olheiro de verdade contra os emuladores, contando cada conexão aberta | `/root/trabalho/detetive/lab/compilar.sh` e depois `/root/trabalho/detetive/teste/rodar-bancada.sh` | `TERMINOU`; 28 cenários com `rc=0` em `teste/bancada/*.out`; nenhuma conexão nas portas 6000, 322 e 990 |
| Um endereço só, à mão | `/root/trabalho/detetive/lab/olheiro_teste <ip> [agente] [conectada] [camera_no_cartao] [imprimindo] [camera_falhou]` | linhas `PORTAS`, `ACHADO`, `MAPA`, `RESUMO`, `TEMPO` |
| Sintaxe dos arquivos C++ mexidos | `/root/trabalho/detetive/teste/sintaxe.sh` | `rc=0` em cada arquivo e `TERMINOU` |
| Painel "Conexões desta impressora" | `node resources/web/filuna/detetive.test.js` | `13 grupos conferidos, tudo certo.` (o grupo 12 é o arquivo como vai para o cliente: não desenha e não chama o programa; os outros ligam o painel só dentro do teste) |
| Frases nos três idiomas | `node scripts/filuna-i18n/testar.js` | `0 frases que não voltam iguais` |
| Câmera WebRTC de ponta a ponta, com emulador da impressora (uns 7 minutos) | `/root/trabalho/lab-webrtc/e2e/rodar_tudo.sh` | uma linha `RESULTADO: N conferências, 0 falharam` em cada `prova-*.log` |
| Site | `teste-site/pt.py tests/test_detetive.py -q` e `teste-site/suite.sh` (pasta `/root/trabalho/detetive`) | `36 passed`; na suíte inteira, só a falha antiga `test_ia_conector.py::test_protocolo_das_duas_geracoes_e_anotacoes` |
| Roteiro do site igual ao do programa | `python3 /root/trabalho/detetive/teste-site/alinhar_roteiro.py --conferir` | `FIM diferentes=0` |

O teste do classificador também está em `tests/slic3rutils/CMakeLists.txt` (`test_filuna_detetive.cpp`, etiquetas
`[Filuna][Detetive]`) e roda no `ctest` quando o programa é compilado.

### O que NÃO foi provado

- **Nenhuma impressora de verdade.** Tudo foi contra emuladores e servidores falsos. Falta ver em impressora real:
  cada marca da tabela, a foto da câmera por fotos, a câmera WebRTC da K2 e, principalmente, a recusa por senha de vídeo.
- O programa inteiro compilado (Linux e Windows) com o Detetive: só sintaxe arquivo por arquivo.
- O programa na tela: o painel dentro do navegador embutido, a caixa de mensagens, o botão Reconectar, o envio ao site,
  fechar o programa no meio de uma investigação.
- As chaves ligadas de verdade para uma conta, e o suporte remoto de ponta a ponta com um cliente real.
- A espera de 1,2 s por porta numa rede Wi-Fi ruim (pode dar "não respondeu" em impressora lenta).

## 9. Ligar aos poucos e desligar na hora

### Ligar aos poucos

1. Publicar o site e a versão com as duas chaves em `nenhum`. Só o suporte remoto funciona (e o botão Investigar, nas
   telas 1.9.7 da 2.5.118 da loja; das telas 1.9.8 em diante o cliente não tem o botão).
2. `slicer_chave.detetive` = `admin`: a equipe passa a ter gatilhos e avisos. Acompanhar em `/admin/detetive`.
3. `slicer_chave.detetive` = `plano_beta`. Olhar a quantidade de avisos e se as frases ajudam.
4. `slicer_chave.detetive_operador` = `admin`, depois `plano_beta`: só depois de ver a câmera achada funcionar em
   impressora real.
5. `todos`, uma chave de cada vez.

As chaves são valores na tabela `config` do site. O dono troca na página `/admin/detetive` do site, no bloco "Quem
recebe o Detetive" (só o dono muda; ligar para todos pede uma confirmação). O programa pergunta as chaves
ao abrir e, depois, no máximo de 10 em 10 minutos quando uma tela pede; a resposta guardada vale só para a mesma conta.
Para teste interno num computador, sem o servidor: `filuna_chaves_local` na configuração do programa
(por exemplo `{"detetive": true}`).

### Desligar na hora

| Quero desligar | Como | Quando vale |
|---|---|---|
| Gatilhos automáticos e avisos, para todos | `slicer_chave.detetive` = `nenhum` | Quando cada programa perguntar as chaves de novo (até 10 min com tela aberta, ou ao abrir) |
| Registro da câmera achada | `slicer_chave.detetive_operador` = `nenhum` | Igual acima |
| Tudo num computador, inclusive o pedido do suporte (e o botão, se o painel estiver ligado) | Variável de ambiente `FILUNA_DETETIVE=0` | Ao abrir o programa de novo |
| Avisos no app do dono | Ajustes do Filuna Admin, tipo "Detetive das impressoras" | Na hora |

Não existe chave do servidor que desligue o botão Investigar nem o pedido do suporte remoto: eles são só leitura e
foram deixados sem chave de propósito. O botão saiu da tela do cliente por correção das telas (1.9.8,
`MOSTRAR_AO_CLIENTE = false`); o pedido do suporte só sai com `FILUNA_DETETIVE=0` em cada computador. Desligar a chave não apaga o mapa já gravado nem a câmera já registrada naquela execução.

## 10. Como acrescentar uma marca ou uma porta

1. Conferir o número da porta no código do agente da marca (`src/slic3r/Utils/Filuna*Agent.cpp` e os outros agentes).
   Porta de câmera ou de arquivo protegida por código do fabricante não entra.
2. `FilunaDetetiveTabela.hpp`, função `tabela()`: uma linha nova (porta, serviço, função, marcas, leitura, caminho,
   pede código, só se desconectada). Leitura nova só se for GET de leitura; nunca caminho de vídeo contínuo.
3. Serviço novo: acrescentar o id em `servicos_conhecidos()`, o nome em `nome_servico_pt` e a rota de arquivo em
   `arquivo_do_servico`. Marca nova: `marcas_conhecidas()`, `marca_do_agente`, `servico_do_agente`,
   `camera_do_agente_padrao` e a ordem de "marca provável" em `classificar`.
4. Tipo de leitura novo: `combina()` na tabela e o trecho correspondente em `olhar()` do Olheiro.
5. Tela: nome do serviço em `SERVICO` de `resources/web/filuna/detetive.js`, e as frases novas em
   `resources/web/filuna/i18n/en.json` e `es.json`.
6. Site: o id novo em `SERVICO_NOME` e `SERVICO_PARA_O_CLIENTE` de `site-v2/app/detetive.py`. Sem isso o site descarta
   o serviço em silêncio.
7. Testes a acrescentar ou ajustar em `tests/slic3rutils/test_filuna_detetive.cpp`:
   - no caso "a tabela so tem portas e servicos conhecidos": a porta nova na lista e o total (hoje `portas.size() == 15`);
   - um `TEST_CASE` da marca (nome sem acento), com a impressora desconectada, conectada e com a porta fechada;
   - se houver problema novo, ele entra em `problemas_conhecidos()`, `texto_problema_pt`, `o_que_fazer_pt` e no caso
     "frases simples para o cliente".
   No site: `test_servico_e_rota_so_da_lista_fechada` (a lista tem de ser igual à do programa) e, se o roteiro mudou,
   `alinhar_roteiro.py`.
8. Atualizar a conta de tempo no comentário do Olheiro (15 portas x 1,2 s), a tabela da seção 4 deste documento e
   rodar a bancada com um emulador da marca.

## 11. O que ficou fora desta versão

- Abrir a câmera da Creality que exige a senha de vídeo do fabricante.
- Câmeras da Flashforge, da Elegoo SDCP e da Prusa.
- Uma central de descoberta única para todas as marcas (as listas antigas dos agentes continuam; não foram refeitas).
- Sentinela de sensor com defeito, botões por capacidade e agente por impressora.
- Reconectar sozinho: o Detetive só oferece o botão.
- Mostrar no painel o resultado de um endereço digitado: o programa guarda (`enderecos` em `detetive.estado`), mas a
  tela `detetive.js` desta versão só mostra as impressoras conhecidas.
- Tela no site para trocar as chaves, e ligar chave para uma conta avulsa.
- Aviso já lido não volta: se o mesmo problema reaparecer na mesma impressora, a caixa de mensagens não repete.
- Leitura do certificado da Bambu e qualquer porta fora da tabela.
