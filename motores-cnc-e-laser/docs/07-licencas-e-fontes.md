# Licenças e fontes

## Código da Filuna

Todo o código em [`../codigo`](../codigo) foi escrito pela Filuna 3D, com licença **AGPL-3.0**, a
mesma do Filuna Slicer.

## Bibliotecas usadas pelo motor

Todas já estão em `deps_src` do repositório ou no sistema.

| Biblioteca | Para quê | Licença |
|---|---|---|
| Clipper2 | deslocar e recortar contornos | BSL-1.0 |
| nlohmann/json | ler perfis e trabalhos | MIT |
| nanosvg | ler SVG | zlib |
| libpng | ler PNG | libpng |
| oneTBB (tbbmalloc) | pedido pelo Clipper2 do Orca; opcional, sem ele usa `codigo/compat` | Apache-2.0 |

## Usados só nos testes (baixados e compilados à parte, nunca dentro do Filuna)

| Programa | Licença |
|---|---|
| [grbl-sim](https://github.com/grbl/grbl-sim) e [GRBL 1.1h](https://github.com/gnea/grbl) | GPL-3.0 |
| [grblHAL Simulator](https://github.com/grblHAL/Simulator) | GPL-3.0 |

## Programas estudados

| Programa | Licença | Como entrou |
|---|---|---|
| PrusaSlicer, OrcaSlicer, UVtools | AGPL-3 | código lido |
| Luban (Snapmaker) | AGPL-3, mas o motor de corte é fechado | código aberto lido |
| LaserGRBL, gSender | GPL-3 | código lido |
| CNCjs | MIT | código lido |
| MeerK40t | MIT | código lido |
| VisiCut | LGPL-3 | código lido |
| FreeCAD CAM | LGPL-2.1+ | código lido |
| bCNC | GPL-2 só | **não combina** com o Filuna: só ideias |
| Kiri:Moto | confusa (MIT no arquivo de licença, "todos os direitos reservados" nos arquivos) | só ideias até esclarecer |
| LightBurn, VCarve Pro | fechados | só os manuais públicos ([estudos](estudos-dos-manuais)) |
| Chitubox, Lychee, Fusion, xTool Creative Space, Bambu Suite | fechados | só documentação, ideias de tela |

Regra seguida: só entra código com licença que combina com a AGPL-3. Programa fechado entra só como
ideia, nunca como código, texto, ícone ou imagem. Nenhum programa foi descompilado e nenhum
download bloqueado foi contornado.

## Fontes das máquinas

Cada máquina do catálogo tem a lista de páginas que foram lidas (fabricante, manual, GitHub,
fóruns) no campo `fontes` de [`../codigo/profiles/catalogo-maquinas.json`](../codigo/profiles/catalogo-maquinas.json).
O que foi deduzido, e não lido numa fonte, fica marcado no campo `inferido`.
