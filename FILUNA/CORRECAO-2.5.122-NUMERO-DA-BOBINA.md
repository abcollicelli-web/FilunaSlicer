# 2.5.122 — Número da bobina onde se escolhe o filamento

**Data:** 23/12/2026 · **Pedido:** cliente Lanny (Gato printado), no grupo; ordem do proprietário: "adicione e corrija isso na
122 sobre os filamentos [...] resolvido em definitivo"
**Ramo de trabalho:** `filuna/2.5.122-numero-da-bobina`, a partir de `a5f63789`
**Estado:** IMPLEMENTADO. **Não publicado. Não aberto no Windows. Não testado em impressora.**

## O problema

Com várias bobinas iguais em uso, a pergunta "Vi uma bobina na entrada 1... É esta aqui?" mostrava uma por vez, sem o número.
Além disso:

- com mais de 4 bobinas iguais, a tela desistia e mandava cadastrar uma nova (bobina repetida no estoque);
- depois de ligar a bobina errada não havia como trocar pela tela do Dispositivo;
- a mesma bobina tinha dois números: `B-0003` no programa e na etiqueta, e "nº 1" (contado por cor) na Farm, que vem do site.

## Como ficou

O número é o `bobina.codigo` do estoque local (`B-0003`), o mesmo da etiqueta e de Meu espaço › Estoque.

| Onde | O que mudou | Código |
|---|---|---|
| Dispositivo, pergunta da entrada | Com mais de uma parecida, lista todas, com número, onde está e quanto resta; busca pelo número com mais de 6 | `dispositivo.html` `estoqueIdentificar` |
| Dispositivo, linha Filamentos | Número embaixo de cada entrada; clicar troca a bobina. Se ela está em outra entrada da mesma impressora, as duas trocam de lugar | `numeroDaEntrada`, `ligar` |
| Dispositivo, bobina nova | Mostra o número que ela ganhou | tela "pronto" |
| Preparar, bobinas do menu lateral | Linha com o número e o que resta **naquela** bobina (sem bobina ligada, continua a soma do estoque) | `FilunaLateral`, `Plater.cpp` `fl_infos` |
| Preparar, Trocar filamento | Números das bobinas de cada tipo; as da impressora primeiro, com a entrada | `FilunaFilamento.cpp` |
| Sincronizar | Com mais de uma parecida, lista para escolher (antes perguntava por uma só) | `FilunaPerfilBobina.cpp` `conferir_entradas_com_estoque` |
| Enviar para impressora | Número em cada entrada na janelinha de escolher o filamento e na dica do filamento | `AmsMappingPopup*`, `SelectMachine.cpp` |
| Calibração, Minhas impressões, Estoque, Início | Número junto do nome da bobina | telas web |
| Farm dentro do programa | Mostra o número da etiqueta no lugar do número por cor do site | `ponte.js` `numerarBobinas` |

A escolha do cliente para uma entrada fica guardada (`estoque.confirmadas`): a pergunta só volta quando a leitura daquela
entrada mudar, mesmo que a cor da bobina seja diferente da que a impressora informa.

## Testado

- Tela do Dispositivo no navegador, com a ponte simulada: 15 de 15 verificações (lista com 8 iguais, busca, ligar, trocar duas
  entradas, voltar sem cadastrar, bobina nova, cor diferente, português, inglês e espanhol sem erro).
- Estoque, Início, Calibração e Farm no navegador, com dados simulados: o número aparece.
- 60 aberturas de telas comparadas com a versão anterior: iguais.
- `numero-bobina.test.js` (novo, no CI), os outros testes das telas e a cobertura da autoajuda.
- Desenho do menu lateral compilado e visto no Linux.
- Revisão independente do código: 8 pontos levantados, todos corrigidos.
- Compilação no Windows de `da18d241` sem erro (execução 51236630835).

## Não testado

- O programa aberto no Windows: menu lateral de verdade, Trocar filamento, a janela da sincronização e a de enviar.
- Impressora de verdade e conta de cliente de verdade na Farm.

## Fica de fora

- O site e o app do celular continuam contando por cor ("Preto nº 1"). Para ficarem iguais, o site precisa guardar o `codigo`
  que o programa já envia (`slicer_sync.py`, `_ponte_bobina`). O código foi lido no ramo `site-v2/lancamento-20-dez`; o que
  está no ar não foi conferido, porque o servidor não respondeu.
- Ao juntar com `filuna/2.5.122-camera-filamento` e `filuna/2.5.122-cad-ia` não há conflito (conferido com `git merge-tree`).
