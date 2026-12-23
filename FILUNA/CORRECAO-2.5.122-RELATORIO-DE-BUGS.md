# 2.5.122 — Correções do relatório de bugs (70 itens)

**Data:** 23/12/2026 · **Ordem do proprietário:** "quero tudo na 122"
**Ramo de trabalho:** `filuna/2.5.122-relatorio-bugs`, a partir de `eb0c8af9`, já juntado em `filuna/2.5.122` por avanço simples
**Commits:** `56d43ed0` · `ad477609` · `18680539` · `ce9dc839` (o código) e o deste documento
**Origem:** `relatorio_bugs_filuna.md`, inspeção externa da 2.5.121.0 feita com IA. Os números abaixo são os do relatório.
**Estado:** IMPLEMENTADO, compilado no Windows. **Não publicado. Não aberto no Windows. Não testado em impressora.**

## Para revisar primeiro (mudam o comportamento)

1. **3MF de outra impressora, "Cancelar" (34):** antes abria o arquivo como veio, e a autoajuda dizia isso. Agora não abre.
   Fechar a janela no X continua abrindo como antes. Código: `FilunaTresMF.cpp/.hpp` (`cancelou()`) e `Plater.cpp`.
2. **Vigia (12):** o modelo assinado traz limite 0,5 para as três sensibilidades. Sem mexer no modelo, quem diferencia agora
   é quantas olhadas seguidas confirmam a falha: Alta 2, Média 3 (era 2), Baixa 4 (era 3). Média e Baixa avisam um pouco mais tarde.
3. **Farm, várias cores na mesma mesa (17):** conjunto que não cabe na mesa agora fica parado com o motivo na tela. Antes era
   mandado assim mesmo. Cada impressora recebe só o que cabe na mesa dela.
4. **Farm, custos (14, 15):** os valores mostrados ficam menores que na 2.5.121, porque a purga era cobrada duas vezes.
5. **Real só com ponto (31):** "1.500" vale mil e quinhentos; "25.50" vale vinte e cinco e cinquenta.
6. **Loja da Microsoft (70):** o pacote passa a oferecer o Filuna para abrir `.gcode` e `.amf` (`FILUNA/loja-msix/AppxManifest.xml`).
7. **"Exportar para OrcaCloud" (66):** botão escondido; ele nunca teve função.
8. **Sugestão de venda do rodapé (41):** abre as Configurações (a seção antiga não existe mais).

## O que foi corrigido

Prova: **T** = rodado antes e depois ou em teste automático · **C** = compilado, sem abrir o programa · **L** = corrigido e
conferido só por leitura e sintaxe.

| Itens | Correção | Prova |
|---|---|---|
| 1 | Nome de impressora com apóstrofo não quebra o clique | T |
| 2, 61 | Textos da impressora, da conta e das artes entram na tela com escape | L |
| 3 | ZIP com tamanho falso e 3MF que se multiplica param no limite, sem encher a memória | T |
| 4, 5 | Entrar na conta pelo CAD-IA e pelos Paramétricos | T |
| 6 | Busca do Admin em "Pessoas" (T) e em "Central" (L) | T / L |
| 7 | Catálogo vazio ou com erro: um pedido e o botão "Tentar de novo" (eram cerca de 600 pedidos em 2,5 s) | T |
| 8 | RAR no Windows pelo `tar.exe` do sistema; se não abrir, pede ZIP | L |
| 9, 60 | Blender anterior ao 4.2, resultado gravado antes de escrever na tela, limite de faces | L |
| 10 | Dicas dos campos traduzidas em inglês (T) e espanhol (mesmo código) | T |
| 11 | "até null mm/s" vira valor genérico | L |
| 12 | Confiança da vigia usa a resolução real da câmera | T |
| 13, 31 | Valores em dólar e em real | T |
| 14 | Custo por impressora da Farm | L |
| 15, 17, 18 | Purga cobrada uma vez, tamanho da mesa e aviso de cor que faltava | T |
| 16 | Custo de impressão cancelada sem o peso real | T |
| 19, 20 | Bloqueador de suporte não conta como peça; nomes repetidos no ZIP não se apagam | T |
| 21, 22 | Mesa 3D sem mesas fantasmas; não dá para pular todas as peças | L |
| 23, 24, 25 | Posts, Reimprimir e Papelaria (entrega, legenda, marcas de corte) | L |
| 26 | Suporte remoto: uma leitura por vez e só no rodapé | L |
| 27 | A aba Casa não toma mais a tela das outras | T |
| 28, 29, 30 | Vídeo, terminal e telas 3D desligados ao sair | L |
| 32 | O que é feito durante o envio da fila sem internet não se perde | T |
| 33 | 1% não aparece como 100% na impressora ao vivo | L |
| 34 | Cancelar do 3MF | C |
| 35 | Botão "Experimentar" da Papelaria | T |
| 36, 37 | Copiar e colar nos campos do Início; projeto recente com % no nome | L |
| 38 | Terminal pede confirmação com sudo, noutra linha e com o caminho inteiro | T |
| 39 | Terminal: uma consulta por vez e fechar cedo não deixa sessão aberta | L |
| 40, 42, 43, 50 | Assistente guarda o texto; abas do Meu espaço; Esc na Loja; dados de uma impressora não passam para outra | T |
| 44, 45 | Projeto (L); destaque da busca (corrigido, L) | L |
| 46 a 49 | Webcam, Casa, Raio X e Diagnóstico | L |
| 51 | Ambiente de teste não fala mais com o site de produção | L |
| 52, 53 | Farm: pedido duplicado no segundo clique e plano sem peças | L |
| 54 | Papelaria: clicar logo após digitar (T); projeto duplicado (L, **não consegui reproduzir o erro**) | T / L |
| 55, 56 | Foto do vídeo na ficha; copiar cupom | L |
| 58 | STL e 3MF com dados inválidos (T); nomes proibidos no Windows (L) | T / L |
| 59 | Farm: não sugere bobina já em uso nem impressora onde a peça não cabe | T |
| 62 | 13 perfis Dremel de volta ao pacote (causa abaixo) | L |
| 63 | Imagens e modelos de Elegoo, Snapmaker, Qidi e MagicMaker; versão dos perfis aumentada | L |
| 64, 65 | Script de perfis no Windows; detalhes do 3MF | L |
| 67 | SpeedDial sem erro ao abrir | T |
| 68 | `gouraud.fs` 110: `texture2D` | L |
| 69 | Purga: digitar 0,8 (T); demais diálogos (L) | T / L |
| Baixa | Diagnóstico com versão, Admin, calibração, projetos, clima, resumo do dia e preferências iniciais | L |

**Dremel (62):** os arquivos sempre existiram no projeto. O nome deles começa com ponto, e o `upload-artifact` do GitHub descarta
esses arquivos por padrão. Entrou `include-hidden-files: true` nas compilações, e o pacote da Loja agora falha se faltar algum.

## O que ficou como estava

- **57** (`trocarMesa` do visualizador): nenhuma tela usa essa função.
- **68**, `dashed_thick_lines` e `outline_edges`: só visual, e a divisão já é protegida pelo teste seguinte. Mudar pede teste em placa de vídeo.
- **63**, BIQU: não há modelo do bico no projeto; o programa usa o padrão.
- **70**, firewall só em rede privada: é decisão de segurança. Idiomas no manifesto: podem exigir página da Loja em cada idioma.
  `hints.ini`: mudar o texto em inglês apaga as traduções. Arquivos vazios e as duas numerações de versão: sem efeito para o cliente.
- **Baixa:** cores favoritas acima de 16, mistura de cores do tema, terminal do Orca e intervalo do cartão de ofertas.

## Testes feitos

- `python3 FILUNA/scripts/teste_farm_plano.py`: 600 pedidos sorteados, mesmo resultado em `farm-plano.js` e `farm_plano.py`.
- `node resources/web/filuna/moeda.test.js`, com casos novos em real.
- autoajuda, detetive, controles, papelaria, total de mesas, i18n e fuzzy-search: passaram.
- Autoajuda: 894 cartões em cada idioma, nenhum faltando.
- 60 aberturas de tela no Chrome, com o programa simulado: nenhuma piorou em relação à 122 anterior.
- Compilação rápida do Windows em `ce9dc839`: https://github.com/abcollicelli-web/FilunaSlicer/actions/runs/51225213274
- `speeddial.test.js` já falhava antes. `colorpicker.browser.test.js` também falhou aqui; não comparei com a versão anterior.

## Antes de publicar

1. **Gerar o pacote pela compilação completa** (`filuna-windows-qa-exe.yml`) a partir da 2.5.122. Não usar o programa da
   compilação rápida acima: ela rodou com a receita antiga e ainda sai sem os perfis Dremel.
2. Abrir o programa no Windows e conferir: Cancelar do 3MF de outra impressora; perfis Dremel na lista; RAR na Farm;
   colar a senha no Início; valores em Projetos e no Estoque; login pelo CAD-IA; vigia com câmera real.
3. Escrever as novidades da 2.5.122 em `novidades.json` (português, inglês e espanhol). **Não foram escritas.**
4. Impressora física só com alguém ao lado.

## Junção com as outras frentes

Simulada em 23/12/2026 com `filuna/2.5.122-camera-filamento` (`3b0cb8a6`) e `filuna/2.5.122-cad-ia` (`38d072a1`), uma de cada vez:
sem conflito. As duas juntas não foram simuladas nem compiladas.

## Pendente fora daqui

A Farm do **site** usa a mesma conta (`farm_plano.py` e `farm_arquivos.py`, dos quais os daqui são cópia) e deve ter os itens
3, 15, 17, 18, 19, 20, 58 e 59. O servidor não respondeu, então nada foi conferido nem corrigido lá. Levar as mesmas mudanças
e publicar com `publicar-site.sh`.
