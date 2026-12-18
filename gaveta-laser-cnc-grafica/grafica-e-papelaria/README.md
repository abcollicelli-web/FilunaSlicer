# Gráfica e papelaria do Filuna

Pedido do Anderson (18/12/2026): o Filuna faz impressão 3D, laser, CNC e gráfica, tudo junto, sem o cliente precisar de outro programa.

![Mesa de produção](imagens/telas/5-mesa-de-producao.png)

| Pasta ou arquivo | O que é |
|---|---|
| [`ESTUDO.md`](ESTUDO.md) | O estudo completo: programas, motores por dentro, testes, viabilidade, arquitetura, banco de dados, confiabilidade e fases |
| [`imagens/telas`](imagens/telas) | As 6 telas propostas (desenho, ainda não aprovado): início, kit e cor casada, editor, folhas, mesa de produção, preço e entrega |
| [`esboco-fonte`](esboco-fonte) | Os arquivos originais das telas (quadro de design do Claude: https://claude.ai/artifact/Myqp3NHY3fLBGJgZag78dd) |
| [`testes`](testes) | Os testes rodados no servidor (T1 a T4; o T5 foi pela linha de comando, descrito no estudo) |
| [`resultados`](resultados) | O que cada teste produziu: comandos da cortadora, folha em PDF e prévia, arquivo de corte, encaixes |

## Testes e resultados

| Teste | Arquivo | Resultado |
|---|---|---|
| T1 comandos da Cameo 4 (motor aberto, só estudo) | `testes/t1_gpgl_referencia.py` → `resultados/t1-cameo4.cmd` | 33 comandos, com as marcas |
| T3 motor próprio: folha + corte da mesma geometria | `testes/t3_imprimir_cortar.py` → `resultados/t3-folha.pdf`, `t3-corte.gpgl`, `t3-folha-previa.jpg` | erro de 0,019 mm na marca e 0,035 mm na sangria |
| T3b zona proibida só nos cantos | `testes/t3b_area_util.py` | +8 a 17% de tags por A4 |
| T2/T2b encaixe do kit | `testes/t2_kit_festa.py`, `t2b_folhas_a4.py` → `resultados/t2-*.json`, `t2-sparrow-final.svg`, `t2b-lbf-solucao.json` | 79% com sparrow contra 45% por retângulos; 21 folhas A4 reais |
| T4 cor casada | `testes/t4_cor_casada.c` | verde, laranja, dourado e prata iguais; roxo forte, neon e preto profundo não saem no papel |

Os testes rodam no container `grafica-estudo` (pasta `/estudo`), com Python 3, cairo, Pillow, shapely, Ghostscript e LittleCMS.

**Não testado:** cortadora real, impressora real, conversa USB pelo usbprint, etiqueta, sublimação, gabarito 3D, encaixe do papel na base 3D.

## As telas

| | |
|---|---|
| ![](imagens/telas/1-inicio.png) | ![](imagens/telas/2-kit-e-cor-casada.png) |
| ![](imagens/telas/3-editor.png) | ![](imagens/telas/4-folhas.png) |
| ![](imagens/telas/5-mesa-de-producao.png) | ![](imagens/telas/6-preco-e-entrega.png) |

As telas vieram antes do estudo; pelo estudo, são o último passo e precisam ser revistas com o que ele mostrou.
