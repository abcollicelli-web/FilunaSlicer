# Filuna Gráfica e Papelaria — estudo de viabilidade e do motor (18/12/2026)

Pedido do Anderson: estudar os melhores programas de gráfica e papelaria, pagos ou grátis. Ver como cada um funciona por dentro, ler o código dos motores e fazer um motor do Filuna melhor. Primeiro vêm a lógica, o banco de dados, a viabilidade e a confiabilidade; as telas vêm no fim. O laser e o CNC são do Duet (`filuna/laser-cnc-motor`, `src/filuna_cam/`); este estudo não mexe neles, só se liga a eles.

Laboratório no servidor: container `grafica-estudo` (podman, separado do site), pasta `/root/trabalho/grafica-estudo/`.
- `fontes/`: código-fonte baixado
- `testes/`: os testes deste estudo
- `saida/`: os resultados

## 1. Os programas estudados

| Função | Líder fechado (pago ou grátis) | Melhor aberto (código lido) | Licença do aberto |
|---|---|---|---|
| Imprimir e cortar (papelaria) | Silhouette Studio (grátis; Business US$ 99), Cricut Design Space | inkscape-silhouette, plottie | GPLv2 / LGPLv3 |
| Conversa com cortadoras | Silhouette Studio, Cricut (nuvem) | inkscape-silhouette (GPGL), Inkcut (HPGL, GPGL, DMPL, CAMM) | GPLv2 / GPLv3 |
| Encaixe de peças na folha | Silhouette Business (nesting), Caldera | SVGnest/Deepnest (algoritmo genético + NFP), **sparrow** + jagua-rs (estado da arte, 2025) | MIT / MIT / MPL-2.0 |
| Cor (perfil ICC, prova de cor) | RIPs: Caldera, Ergosoft, Fiery | LittleCMS (a mesma que Scribus, GIMP e Inkscape usam) | MIT |
| Paginação profissional (sangria, marcas, PDF/X) | InDesign, CorelDRAW | Scribus | GPL |
| Conversa com impressoras | drivers do fabricante | CUPS + cups-filters, PAPPL (IPP Everywhere), Gutenprint | Apache-2.0 / GPL |
| Impressoras de etiqueta | Zebra Designer, BarTender | LPrint (ZPL, EPL, TSPL, Dymo, Brother, ESC/POS) | Apache-2.0 |

**Os fechados não foram instalados no servidor.**
- O Silhouette Studio e o Cricut só existem para Windows e Mac. O Cricut ainda depende da nuvem dele.
- Abrir o programa compilado deles para ler por dentro esbarra na licença.
- O que importa para o Filuna já está documentado pelos projetos abertos e foi confirmado no teste T1: a linguagem que a cortadora entende e os comandos das marcas.
- O jeito certo de conferir o programa original é outro: no PC do Anderson, com uma Cameo de verdade, gravar a conversa USB do Silhouette Studio. Isso só com o OK dele e a máquina presente.

## 2. O que cada motor faz por dentro (com prova)

**Cortadora Silhouette/Graphtec (GPGL).** Fonte: `inkscape-silhouette/silhouette/Graphtec.py`. Prova: teste T1, transcrição em `resultados/t1-cameo4.cmd`.
- **Comandos:** texto ASCII, cada comando termina com o byte 0x03.
- **Unidade:** 1 mm = 20 unidades. A ordem é Y,X: `M` move, `D` corta.
- **Antes de cortar:** `FX` define a pressão, `!` a velocidade e `FN0`/`TB50` a orientação.
- **Marcas:**
  - `TB99`;
  - `TB52,2` (tipo Cameo/Portrait);
  - `TB51,400` (perna de 20 mm);
  - `TB53,10` (espessura);
  - `TB55,1`;
  - `TB123,altura,largura,topo,esquerda` (procura automática das 3 marcas);
  - `TB124` (4 marcas, Cameo 5 Alpha);
  - `TB23` (procura manual).
- **Resposta:** a máquina devolve `"    0"` quando acha as marcas. Depois disso, o ponto zero é a marca.
- **Marcas no papel:** quadrado de 5 mm, cantos em L de 20 mm, traço de 0,3 mm (achado da comunidade: mais grosso erra mais) e zona sem impressão de 20 mm.
- **Problema grave do motor aberto no Windows:** ele exige trocar o driver USB da máquina com o programa Zadig. Isso é difícil para leigo e estraga o Silhouette Studio, até desfazer.
- **Caminho do Filuna, sem trocar driver:** a Cameo aparece no Windows como "USB Printing Support", a classe de impressora. Um programa pode abrir o driver de impressora do próprio Windows (usbprint.sys) e escrever e ler direto. Uma biblioteca de impressoras térmicas em Rust já faz isso sem Zadig. **Falta testar numa Cameo real.**

**Encaixe (nesting).**
- **SVGnest/Deepnest** usa o "polígono de não-encaixe" (NFP) e um algoritmo genético. O núcleo do Deepnest é em C++ com Boost. A configuração padrão é de 4 rotações e população de 10.
- **sparrow** é de 2025, MIT e em Rust, sobre o jagua-rs. Os autores dizem que o software aberto ficou mais de dez anos parado em qualidade e que o sparrow reabre essa disputa.
- **Limite do sparrow:** ele resolve faixa contínua, não folhas separadas. O jagua-rs tem folhas e "zonas proibidas", que servem para as marcas, mas o algoritmo de exemplo dele (LBF) é simples, como o próprio autor avisa.

**Cor.** LittleCMS: sRGB → perfil da impressora → Lab, com a diferença medida pela fórmula DeltaE 2000. Testado (T4).

**Impressoras.**
- Quase todas as impressoras vendidas hoje falam IPP. Isso permite perguntar à impressora o que ela aceita e mandar PDF direto, sem driver. Testado (T5).
- No Windows, qualquer impressora instalada aceita trabalho pelo spooler.
- O WebView2, que o Filuna já usa, imprime numa impressora pelo nome, com escala, tamanho de papel e páginas escolhidos pelo programa.

**Etiquetas (LPrint).** O motor converte a imagem em pontos (dithering) e manda em ZPL com compressão por repetição (`~DGR`). Não testado: não há impressora.

## 3. Testes feitos no servidor e resultados

| Teste | O que prova | Resultado |
|---|---|---|
| T1 | Comandos exatos que o motor aberto manda à Cameo 4 num trabalho com marcas | 33 comandos capturados (marcas, pressão, velocidade, corte) |
| T3 | **Motor próprio do Filuna** (código nosso): folha A4 em PDF com sangria e marcas, e o arquivo de corte GPGL da mesma geometria. A folha foi rasterizada a 600 dpi e medida | Marca no lugar com **0,019 mm** de erro; borda impressa a 2 mm do corte com erro máximo de **0,035 mm** (menos de 1 pixel). Testado com tags de 30, 45 e 60 mm |
| T3 | Folga entre peças | Folga de 3 mm com sangria de 2 mm faz a arte de uma tag invadir a vizinha. Regra: folga ≥ 2 × sangria + 1 mm |
| T3b | Zona proibida só nos cantos das marcas, em vez de faixas inteiras | Mais tags por A4: 30 mm 30→33, 45 mm 12→13, 60 mm 6→7 |
| T2 | Kit (60 tags, 20 caixinhas planificadas, 1 topo) em faixa: caixa-retângulo x sparrow | Retângulos: 45% de aproveitamento (≈ 23 A4). sparrow em 90 s: **79%** (≈ 13 larguras de A4) |
| T2b | O mesmo kit em folhas A4 reais, com os cantos das marcas proibidos (jagua-rs LBF) | 21 folhas em 0,19 s. A caixinha de 5×5×7 planificada só cabe 1 por A4 (2 precisam de 208 mm, e a A4 dá 180) |
| T4 | Cor casada (LittleCMS, perfil CMYK genérico) | Iguais ao olho (ΔE < 2): verde floresta 1,7, laranja 1,4, dourado 1,1, prata 1,4. Parecidas: magenta Filuna 2,8, marrom 4,0, azul cobalto 5,0. **Impossíveis no papel:** roxo Filuna 13, verde neon 16, preto profundo 9,2 |
| T5 | Impressora IPP virtual (ippeveprinter) | Perguntou e recebeu os papéis aceitos (A4, Carta...). Mandou o PDF da T3, que chegou byte a byte igual |

**Não testado:**
- cortadora real;
- impressora real (escala e deslocamento físico);
- conversa USB pelo usbprint;
- etiqueta;
- sublimação;
- gabarito 3D;
- encaixe papel + base 3D.

## 4. Conclusão de viabilidade

**É viável e dá para fazer melhor que os programas atuais em 5 pontos**, todos com base nos testes acima:
1. **Cortadora sem trocar driver** (usbprint do Windows), ao contrário do motor aberto, que exige Zadig.
2. **Um projeto, várias máquinas:** papel, cortadora, laser (Duet), 3D e etiqueta. Nenhum programa estudado junta isso.
3. **Encaixe melhor:** zona proibida só nos cantos (+8 a 17% de peças por folha) e encaixe de verdade. O Silhouette cobra US$ 99 pelo encaixe automático.
4. **Cor casada com aviso honesto:** o Filuna diz antes, cor por cor, o que sai igual e o que não sai no papel.
5. **Folhas até a A3:** o Cricut só passou a aceitar A4, Ofício, Tabloide e A3 depois de anos limitado a 6,75 × 9,25 polegadas.

**Limites que o cliente precisa saber:**
- **Cricut:** é fechado e dependente da nuvem. O Filuna gera a folha, mas o corte segue no programa da Cricut.
- **Cores fora da tinta:** roxos fortes, neon, metálicos e silk não saem iguais no papel.
- **Precisão do corte:** depende do sensor da máquina. Por isso, folha de teste e calibração por máquina e papel.

## 5. Arquitetura do motor (proposta)

Módulo separado `src/filuna_grafica/`, como o `src/filuna_cam/` do Duet, com biblioteca, linha de comando e testes, sem mexer em `src/libslic3r/`.

1. **Documento:** projeto → peças → camadas, e cada camada com seu destino:
   - arte (papel);
   - corte;
   - vinco;
   - gravar (laser);
   - peça 3D.

   Tudo em milímetros, com geometria pelo Clipper que o Orca já tem.
2. **Modelos e dados variáveis:** modelos que vêm do servidor e parâmetros (nome, idade, tema). Uma lista de nomes, de planilha ou CSV, gera uma peça para cada linha.
3. **Encaixe:**
   - peças iguais: grade ou colmeia rápida, que já funciona (T3/T3b);
   - peças diferentes: encaixe por folha com zonas proibidas;
   - o sparrow (MIT) roda no servidor Filuna como serviço, e o fatiador tem um método local de reserva.
4. **Saída de papel:**
   - PDF próprio, a versão mestra: caixas de corte e sangria, marcas e perfil ICC (LittleCMS);
   - impressão no Windows pelo nome da impressora, sempre a 100%, descontando o deslocamento físico da impressora;
   - IPP direto para impressoras de rede.
5. **Saída de corte:**
   - GPGL (Silhouette e Graphtec) por usbprint ou Bluetooth;
   - HPGL para as cortadoras genéricas;
   - laser pelo Filuna CAM do Duet;
   - gabarito 3D (régua de corte e vinco) pelo fatiador.
6. **Etiquetas:** ZPL, EPL e TSPL em rastreio, mais a etiqueta de envio.
7. **Sublimação:** espelho, perfil da tinta e gabaritos de caneca e copo.
8. **Mesa de produção:** fila por máquina, próximo passo do cliente, aviso no celular e baixa do papel e do filamento no estoque.

## 6. Banco de dados (proposta)

**No fatiador** (o SQLite da casa do cliente, ao lado do estoque que já existe):

| Tabela | Para quê |
|---|---|
| `maquina` | tipo (papel, cortadora, laser, 3D, etiqueta, sublimação), modelo, conexão (spooler, IPP, usbprint, Bluetooth, serial, rede), endereço, capacidades, perfil ICC |
| `calibracao` | máquina + papel: deslocamento X/Y medido, escala, data. Vem da folha de teste |
| `midia` | papel: tipo, gramatura, espessura (para a fenda 3D), tamanho, preço por folha; ajustes de corte (lâmina, pressão, velocidade, passadas) |
| `modelo_peca` | modelo vindo do servidor: camadas, parâmetros, versão |
| `projeto` | festa ou pedido: nome, ocasião, data, tema, paleta (cores casadas), estado, ligação com Projetos e orçamentos |
| `projeto_peca` | modelo + quantidade + parâmetros |
| `lista_dados` | lista de convidados ou nomes para dados variáveis |
| `folha` | folha montada: mídia, posições e rotações, marcas, PDF e corte gerados, estado (montada, impressa, cortada) |
| `trabalho` | fila por máquina: arquivo, estado, tentativas, erro, início e fim |
| `consumo` | papel, tinta estimada e filamento por trabalho, ligado à baixa do estoque que já funciona |

**No servidor:** catálogo de modelos, perfis ICC por impressora e papel, tabela de corte por cortadora e material, serviço de encaixe e cenários do estúdio.

## 7. Confiabilidade

**Testes automáticos** (sem máquina, a cada versão):
- transcrição GPGL de referência (T1) como teste "de ouro";
- medição em pixel da folha (T3);
- impressora IPP virtual (T5);
- prova de cor (T4);
- tempo e aproveitamento do encaixe (T2).

**Testes físicos** (só com alguém presente):
- folha de teste numa Cameo e numa impressora jato de tinta, medindo o erro do corte;
- fenda da base 3D com papéis de 180 e 250 g;
- gabarito 3D.

**Regras do motor:**
- sempre 100% e nunca "ajustar à página";
- nada impresso na zona das marcas;
- folga ≥ 2 × sangria + 1 mm;
- cor fora da tinta avisada antes de imprimir;
- se a cortadora não achar as marcas, para e explica, sem cortar no lugar errado.

## 8. Fases sugeridas

1. Motor de folha (PDF + marcas + encaixe de peças iguais), impressão no Windows e folha de teste.
2. Cortadora Silhouette por usbprint e HPGL, e calibração (precisa da máquina real).
3. Kit de festa, modelos do servidor, dados variáveis e cor casada.
4. Encaixe de peças diferentes no servidor, gabarito 3D, encaixe papel + 3D.
5. Etiquetas, sublimação e mesa de produção com todas as máquinas.
6. Telas (as 6 já desenhadas viram ponto de partida, revistas com o que o estudo mostrou).

Código dos abertos GPL (inkscape-silhouette, Inkcut): só estudo; o Filuna escreve o próprio, a partir dos protocolos documentados. MIT e Apache (sparrow, LittleCMS, PAPPL, LPrint) podem ser usados, com o crédito.
