# Filuna CAD 2.5.122: peças mecânicas, testes de uso, escultura, mecanismos e guia de montagem

Ramo: `filuna/2.5.122-cad-ia` (a partir de `cade5c1f06`, 2.5.121). Site: `claude/cad-ia-guia-122` no `filuna-site`.
Tudo escrito do zero para o Filuna; nada foi copiado de outro produto.

## O que é novo

| Função | Cliente (aba Design) | IA (`filuna_cad_fazer`) |
|---|---|---|
| Engrenagem externa, interna e cremalheira, com par já engrenado | Inserir > Engrenagem | `engrenagem` |
| Colmeia de furos numa face plana | Ferramentas > Colmeia | `colmeia` |
| Rosca, varredura e transição | já existiam na tela | `thread`, `sweep`, `loft` |
| Teste de força com imagem colorida | Ferramentas > Teste de força / Prender face | `teste_de_forca` |
| DXF para laser | Projeto > Exportar DXF para laser | não (a IA não grava arquivo) |
| Lista de corte | Visualizar > Lista de corte | `lista_de_corte` |
| Junta em movimento e vista explodida | Visualizar > Movimento e vista explodida | `ver` com `explodir`, `junta`, `giro`, `curso` |
| Comentário num ponto da peça | com algo selecionado, Mais > Comentar para a IA | `estado.comentarios`, `comentario_feito` |
| Teste de queda | Ferramentas > Teste de queda | `teste_de_queda` |
| Teste de calor | Ferramentas > Teste de calor | `teste_de_calor` |
| Fica em pé ou tomba | Ferramentas > Equilíbrio | `equilibrio` |
| Peso da própria peça no teste de força | não | `teste_de_forca` com `peso_proprio` |
| Formas orgânicas que viram corpo do CAD | não (o cliente pede para a IA) | `esculpir` |
| Peças que se mexem juntas, com aviso de batida | Visualizar > Movimento e vista explodida | `mecanismo`, `ver` com `mecanismo` e `momento` |
| Guia de montagem com figuras, salvo em página para imprimir | Visualizar > Guia de montagem | `guia_de_montagem` |

O par feito por `engrenagem` já nasce com o mecanismo pronto. Fotos das janelas: `FILUNA/telas-2.5.122/`.

Tudo também aparece na busca (Ctrl+F) do Design.

**Correção:** o esboço aberto pela IA (`sketch_begin`) nascia no canto da mesa, e os outros comandos no centro. Agora
nasce no centro, e aceita `offset` e `face`. Isso muda a posição de quem compensava o canto à mão.

## Onde está o código

- `src/libslic3r/CAD/CadMecanica.*`: engrenagens, juntas, vista explodida, chapas, DXF, colmeia. Sem tela.
- `src/libslic3r/CAD/CadForca.*`: teste de força por elementos finitos (tijolos de 8 nós). Sem tela.
- `src/slic3r/GUI/CAD/McpControl.cpp`: comandos da IA e a lista de parâmetros (`describe_tools`).
- `src/libslic3r/CAD/CadEscultura.*`: formas orgânicas (campo de distância, malha fechada, sólido). Sem tela.
- `src/libslic3r/CAD/CadMundo.*`: equilíbrio e peças em movimento. Queda e calor ficam em `CadForca.*`. Sem tela.
- `src/slic3r/GUI/CAD/CadTestes.*`: comandos novos da IA e as contas que as janelas usam (uma função só para os dois).
- `src/slic3r/GUI/CAD/DesignPanelTestes.cpp` e `FormFiluna.hpp`: janelas de queda, calor, equilíbrio e guia.
- `CadDocument::notas`: comentários, guia e mecanismos, gravados no fim da receita do projeto 3MF. Programa mais antigo
  abre o mesmo projeto e só não vê essa parte. Projeto sem notas grava exatamente os mesmos dados de antes.
- `src/slic3r/GUI/CAD/DesignPanelMecanica.cpp`: janelas novas. Menus e busca em `DesignPanelFiluna.cpp`.
- `resources/web/filuna/i18n/en.json` e `es.json`: 96 frases novas, no começo de `frases`.

Regras que não podem quebrar:

- Cada passo da IA é um só Desfazer; se falhar, a peça volta como estava (`um_passo`).
- Movimento e vista explodida mudam só `m_vista_*` (o que aparece). Nunca `m_body_xform`, que é a posição real.
- DXF respeita `filuna_exportar_barrado()`: peça feita pela IA não é exportada.
- Ids de face só valem com `generation`; `prender_faces`, `forca_faces` e `quente_faces` entraram nessa regra.
- Conta demorada com janela aberta: a janela Filuna continua ligada durante a conta (`run_off_ui_thread`). Se for desligada,
  perde o teclado e a tela de trás volta a aceitar cliques.

## Limites que o cliente precisa saber

- O teste de força considera peça maciça, material uniforme e valores típicos de tabela. Não vale para uso repetido nem para o que segura pessoas. A tela e a resposta da IA dizem isso.
- A colmeia sem profundidade atravessa a peça inteira; numa caixa, corta os dois lados.
- O DXF não desconta a largura do corte do laser.
- Queda: a peça cai reta, em chão duro. Cair de quina é pior. Calor: conta de peça maciça depois de horas ligada; não vale
  para fogo nem libera peça ligada na tomada. São estimativas para comparar e reforçar, não garantia.
- Escultura serve para pegador, cabo, pé e enfeite simples; não faz rosto nem personagem detalhado.
- Comentários ficam salvos no projeto. Reaberto, a IA acha o lugar pelo ponto, porque o número da face pode mudar.

## O que foi testado (23/12/2026, no servidor, Linux)

- Motor: 254 testes, 6.206 conferências, todos passaram (novos e os que já existiam do CAD). Viga, peso próprio, queda e
  calor foram comparados com a fórmula; engrenagens na relação certa não batem e na errada batem.
- Programa inteiro compilado e ligado no Linux, e aberto numa tela virtual sem internet.
- Abertas pela busca e lidas na tela: queda, calor, força, equilíbrio, guia, movimento, lista de corte, engrenagem e
  comentários. Queda, calor, força e equilíbrio calculados; animação das engrenagens ligada, parada e de volta ao lugar.
- Projeto salvo e reaberto: guia e mecanismo voltaram. O comentário foi conferido gravado dentro do arquivo.
- Guia salvo em página com as duas figuras.
- Comandos da IA rodados dentro do programa: engrenagem, mecanismo, ver, queda, calor, força, equilíbrio, guia, esculpir,
  colmeia, lista de corte, rosca, mola com varredura, interferência e transição (`loft`).
- Caminho completo, com uma cópia de teste do site deste ramo (banco vazio, sem internet) e o programa aberto: o conector
  da IA mandou os pedidos, o programa fez e as imagens voltaram para a IA. O guia chega com a regra contra armas em
  primeiro lugar. Pedido errado volta com o motivo.
- Projeto salvo com comentário e aberto de novo: a IA leu o comentário e o mecanismo pelo site e tirou o comentário da lista.
- Colmeia criada pela tela. DXF exportado pela tela e lido por um leitor escrito à parte: 180 contornos, todos fechados, em
  mm, com a mesma área que o programa informou (9.278,8 mm²). Em peça feita pela IA, o DXF foi recusado com o aviso.
- Fotos de seis janelas conferidas com os olhos: queda, calor, equilíbrio, engrenagem, guia e movimento.
- Site: `tests/test_ia_cad.py`, 12 passaram.

Defeitos achados abrindo o programa, já corrigidos: Esc não fechava as janelas; depois de uma conta a tela de trás
aceitava cliques; a busca por "Teste de força" abria "Prender face".

## O que NÃO foi testado

- Nada no Windows: nem compilado, nem aberto.
- O Claude ou o ChatGPT de um cliente de verdade no caminho completo: no teste, um programa fez o papel da IA. Por isso, a
  recusa de um pedido de arma também não foi vista na prática; só foi conferido que a regra chega à IA.
- O DXF não foi aberto num programa de laser. Nenhuma peça foi impressa para comparar com os testes de uso.

## Roteiro para quem for juntar e publicar

1. Juntar `filuna/2.5.122-cad-ia` no ramo da versão (`git merge --no-ff`, sem `push --force`).
2. Compilar e rodar `libslic3r_tests "[CadMecanica],[CadForca],[CadMundo],[CadEscultura],[CadDocument],[CadAnalise]"`.
3. Abrir o Design e conferir a lista de testes da versão: `filuna-versoes checklist 2.5.122.0`.
4. Publicar no canal `beta` primeiro.
5. Site: juntar `claude/cad-ia-guia-122` no ramo do site. Vai no mesmo update do programa (decisão do Anderson,
   23/12/2026); não publicar antes.
6. Conferido em 23/12/2026: todos os ramos da 2.5.122 (`filuna/2.5.122` em 7490f0d5be, este e `-camera-filamento`) juntam
   sem choque, e o programa inteiro compila no Linux e abre. Os quatro ramos do site também juntam sem choque. Ramo que
   receber código depois disso precisa ser conferido de novo.
7. Compilar no servidor pede memória livre (uns 8 GB com 2 processos): com emulador ou bateria de IA abertos, a proteção
   `earlyoom` derruba a compilação e pode derrubar testes de outras sessões.

O laboratório usado está em `/root/trabalho/lab-122-cad-ia` (`compilar.sh [filtro]`): compila só o motor do CAD e os
testes, em poucos minutos.

## Ficou de fora, de propósito

- Preencher a peça por dentro com treliça ou giroide, e textura livre na superfície: o fatiador já faz preenchimento
  giroide e pele difusa. A colmeia cobre o caso de aliviar tampas e painéis.
- Personagens e rostos detalhados: é outro tipo de programa; o Filuna já tem foto e texto que viram peça.
- Simulação livre de física (peças soltas quicando). Queda, equilíbrio e mecanismo cobrem o que serve à impressão.
