# Filuna CAD 2.5.122: peças mecânicas, teste de força e mais comandos para a IA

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

Tudo também aparece na busca (Ctrl+F) do Design.

**Correção:** o esboço aberto pela IA (`sketch_begin`) nascia no canto da mesa, e os outros comandos no centro. Agora
nasce no centro, e aceita `offset` e `face`. Isso muda a posição de quem compensava o canto à mão.

## Onde está o código

- `src/libslic3r/CAD/CadMecanica.*`: engrenagens, juntas, vista explodida, chapas, DXF, colmeia. Sem tela.
- `src/libslic3r/CAD/CadForca.*`: teste de força por elementos finitos (tijolos de 8 nós). Sem tela.
- `src/slic3r/GUI/CAD/McpControl.cpp`: comandos da IA e a lista de parâmetros (`describe_tools`).
- `src/slic3r/GUI/CAD/DesignPanelMecanica.cpp`: janelas novas. Menus e busca em `DesignPanelFiluna.cpp`.
- `resources/web/filuna/i18n/en.json` e `es.json`: 96 frases novas, no começo de `frases`.

Regras que não podem quebrar:

- Cada passo da IA é um só Desfazer; se falhar, a peça volta como estava (`um_passo`).
- Movimento e vista explodida mudam só `m_vista_*` (o que aparece). Nunca `m_body_xform`, que é a posição real.
- DXF respeita `filuna_exportar_barrado()`: peça feita pela IA não é exportada.
- Ids de face só valem com `generation`; `prender_faces` e `forca_faces` entraram nessa regra.

## Limites que o cliente precisa saber

- O teste de força considera peça maciça, material uniforme e valores típicos de tabela. Não vale para impacto, calor,
  uso repetido nem para o que segura pessoas. A tela e a resposta da IA dizem isso.
- A colmeia sem profundidade atravessa a peça inteira; numa caixa, corta os dois lados.
- O DXF não desconta a largura do corte do laser.
- Comentários ficam só na memória: fechou o programa ou começou outro design, somem.

## O que foi testado (22/12/2026, no servidor, Linux)

- 13 testes novos do motor (`[CadMecanica]`, `[CadForca]`): 2.220 conferências, todas passaram. Incluem a viga em
  balanço contra a fórmula, o par de engrenagens sem se atravessar e a mola pela hélice.
- 229 testes que já existiam do CAD (`[CadDocument]`, `[CadAnalise]`): todos passaram.
- Verificação de compilação dos arquivos de tela alterados, um por um: sem erro.
- Juntar com `filuna/2.5.122` (que já tem `total-mesas` e `elegoo-estado`): sem conflito.
- Site: `tests/test_ia_cad.py`, 12 passaram.

## O que NÃO foi testado

- O programa inteiro não foi compilado nem ligado, nem no Windows nem no Linux.
- Nenhuma janela nova foi aberta. Nenhum comando novo da IA rodou dentro do programa (só o motor por trás deles).
- O DXF não foi aberto num programa de laser.

## Roteiro para quem for juntar e publicar

1. Juntar `filuna/2.5.122-cad-ia` no ramo da versão (`git merge --no-ff`, sem `push --force`).
2. Compilar e rodar `libslic3r_tests "[CadMecanica],[CadForca],[CadDocument],[CadAnalise]"`.
3. Abrir o Design e conferir a lista de testes da versão: `filuna-versoes checklist 2.5.122.0`.
4. Publicar no canal `beta` primeiro.
5. Site: juntar `claude/cad-ia-guia-122` no ramo do site e publicar com `publicar-site.sh`. Pode ir antes ou depois do
   programa: o guia da IA só ensina os comandos que o programa do cliente informa ter.

O laboratório usado está em `/root/trabalho/lab-122-cad-ia` (`compilar.sh [filtro]`): compila só o motor do CAD e os
testes, em poucos minutos.

## Ficou de fora, de propósito

- Preencher a peça por dentro com treliça ou giroide, e textura livre na superfície: o fatiador já faz preenchimento
  giroide e pele difusa. A colmeia cobre o caso de aliviar tampas e painéis.
- Escultura orgânica (personagens, rostos): é outro tipo de programa; o Filuna já tem foto e texto que viram peça.
- Simulação de física com queda e colisão: trabalho grande e pouco uso na impressão 3D.
