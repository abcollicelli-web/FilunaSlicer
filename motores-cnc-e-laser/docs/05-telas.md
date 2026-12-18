# Telas

Todas as telas são **só para aprovação**. Nenhuma está ligada ao Filuna Slicer. Elas seguem a marca
Filuna (nome em toda tela, cores Magenta #FF2E8A, Laranja #FF6B1A e Roxo #7B4BFF, Direção Visual C).

## As 3 telas do motor de laser e CNC (com números de verdade)

Os números vêm de envios de verdade para a máquina virtual e dos testes simulados. Fonte e programa
que desenha: [`../codigo/tela`](../codigo/tela).

### 1. Enviando um trabalho

Chaveiro indo para o Creality Falcon2, parado em 63%, com pausar, continuar e parar.

![Tela enviando](../codigo/tela/laser-cnc-enviando.png)

### 2. Escolher a máquina

As máquinas caseiras do catálogo, com como se conectam e se passaram no teste simulado. Sem preço
(o preço da pesquisa é só referência). As 4 máquinas de uso profissional ficam de fora.

![Tela máquinas](../codigo/tela/laser-cnc-maquinas.png)

### 3. Testes simulados

Cada máquina na máquina virtual do Filuna e no firmware oficial (GRBL 1.1h ou grblHAL).

![Tela testes simulados](../codigo/tela/laser-cnc-testes.png)

## Primeiro esboço (manhã de 18/12): 5 quadros, dados ilustrativos

Feito antes do motor existir, para mostrar a ideia de juntar filamento, resina, laser e CNC num
programa só. As fontes estão em [`../esboco-fonte`](../esboco-fonte).

As imagens abaixo foram desenhadas com o WeasyPrint, que não é um navegador. Por isso alguns botões
e espaços saem um pouco diferentes do que um navegador mostraria. O conteúdo é o mesmo.

### 1. Início: que máquina vai fazer a sua peça?

![Esboço início](../imagens/esboco/1-inicio.png)

### 2. Laser: gravar e cortar

![Esboço laser](../imagens/esboco/2-laser.png)

### 3. CNC: fresar

![Esboço CNC](../imagens/esboco/3-cnc.png)

### 4. Resina: fatiar

![Esboço resina](../imagens/esboco/4-resina.png)

### 5. Como encaixa no Filuna

![Esboço arquitetura](../imagens/esboco/5-arquitetura.png)
