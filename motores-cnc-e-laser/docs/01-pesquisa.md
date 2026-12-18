# Filuna Slicer: pesquisa de laser, CNC e resina

> Este é o relatório da **manhã de 18/12/2026**, do jeito que foi entregue. Nessa hora nada tinha sido
> compilado. O que veio depois (o motor de laser e CNC, o envio, a máquina virtual e os testes simulados)
> está no [README da pasta](../README.md) e nos outros documentos.


18/12/2026 · Pesquisa e esboço. Nada foi alterado no fatiador, no site ou no servidor.

## Resumo

- **Resina é a mais rápida de entrar.** O motor de resina da Prusa ainda existe dentro do código do Orca (desligado), e o módulo Prusa 2.9.7 que o Filuna já aprovou fatia resina pela linha de comando. Dá para ligar resina pelo mesmo caminho dos fabricantes de hoje, sem mexer no Orca.
- **Laser e CNC precisam de um motor novo da Filuna.** Não existe programa aberto que faça filamento, laser e CNC para qualquer marca. O Luban (Snapmaker) só serve Snapmaker e o motor dele é fechado. O Bambu Studio não tem nada de laser (o laser da H2D fica num programa fechado).
- **O Filuna pode ser o primeiro a juntar tudo** com perfis por fabricante, biblioteca de materiais e uma fila só na Farm.

## O que foi estudado e como

| Programa | Tipo | Licença | Como estudei | Por que importa |
| --- | --- | --- | --- | --- |
| PrusaSlicer 2.9 | resina | AGPL-3 | código lido | motor de resina, formatos SL1, Anycubic, registro de formatos |
| OrcaSlicer 2.5 | base do Filuna | AGPL-3 | código lido | resina da Prusa ainda compilada, mas desligada |
| UVtools | resina | AGPL-3 | código lido | lê e grava quase todos os formatos de resina (CTB, GOO, CXDLP, PWMX) |
| Chitubox, Lychee | resina | fechados | documentação | ideias de tela (ilhas, ventosas, suportes) |
| Elegoo SDCP v3 | rede resina | protocolo aberto | documentação e código de terceiros | envio por Wi-Fi |
| LaserGRBL | laser | GPL-3 | código lido | gravação de foto e banco de ~900 materiais |
| MeerK40t | laser | MIT | código lido | separação máquina × ajuste, ordem de corte, Ruida |
| VisiCut | laser | LGPL-3 | código lido | materiais por pasta e espessura, câmera |
| LightBurn | laser | fechado | documentação | pacote de perfis por fabricante, teste de material |
| Luban (Snapmaker) | 3D, laser, CNC | AGPL-3 (motor fechado) | código lido | herança de perfis, protocolo SACP |
| Kiri:Moto | 3D, laser, CNC | licença confusa | código lido só para ideias | interface única para vários tipos |
| FreeCAD CAM | CNC | LGPL-2.1+ | código lido | modelo de máquina e ferramenta, desbaste adaptativo |
| gSender, bCNC, CNCjs | CNC | GPL | código lido | envio GRBL, ajustes do firmware ($) |
| Vectric, Fusion | CNC | fechados | documentação | pós-processador simples por fabricante |
| xTool Creative Space, Bambu Suite | laser | fechados | documentação | só ideias, sem envio direto |

## Lacunas que ninguém resolve bem

- Material de laser que funcione em qualquer máquina (pela energia por área, e não por potência e velocidade de uma máquina só).
- Simulação e aviso de segurança no CNC para quem é iniciante (fresa curta, avanço errado).
- Câmera que mede a espessura e alinha o desenho sozinha.
- Um trabalho que mistura impressão e corte na mesma peça.
- Uma fila só para todas as máquinas da Farm.

## Proposta por tecnologia

### Resina

1. Usar o módulo Prusa 2.9.7 já aprovado como motor de resina (o Prusa tem os comandos de exportar resina na linha de comando; confirmei no código).
2. Criar perfis de impressoras de resina de outras marcas (tela, pixel, luz, formato do arquivo, rede).
3. Criar um conversor da Filuna (baseado no código aberto do UVtools) para gravar CTB, GOO e outros formatos.
4. Envio por Wi-Fi: Elegoo (SDCP), Anycubic, NanoDLP e PrusaLink.
5. Conferência automática: ilhas soltas, ventosas e bolsas de resina, corrigidas sozinhas (segue a regra do Anderson: automático, nunca bloqueio).

### Laser e CNC

1. Motor novo da Filuna, rodando separado, que gera os caminhos de corte, a gravação de foto, a ordem de corte e a simulação.
2. Perfis em três partes: máquina, material e ferramenta, com herança, como os perfis de hoje.
3. Envio: GRBL, grblHAL e FluidNC (cabo e rede), Ruida por rede, Snapmaker. Marcas fechadas (xTool, Bambu): salvar o arquivo e avisar com clareza.
4. Teste de material automático (grade de potência e velocidade) e biblioteca da comunidade no servidor.

### Telas

- Na Preparação, um botão para escolher Filamento, Resina, Laser ou CNC. O resto do programa segue igual.
- Esboço das telas: [05-telas.md](05-telas.md) e as imagens em [`../imagens/esboco`](../imagens/esboco) (dados ilustrativos).

## Licenças

- Combinam com o Filuna (AGPL-3): AGPL-3, GPL-3, LGPL, MIT, BSD. Precisam manter o aviso de autoria.
- Não combina: bCNC (GPL-2 só). Só ideias.
- Kiri:Moto: o arquivo de licença diz MIT, mas os arquivos dizem todos os direitos reservados. Só ideias até esclarecer.
- Programas fechados (Chitubox, Lychee, LightBurn, Vectric, Fusion, xTool, Bambu Suite): só ideias, nenhum código.

## Riscos

- Os arquivos CTB mais novos (v4 e v5) são trancados com chave. Precisa de revisão jurídica antes de gravar nesse formato. O caminho seguro é o formato aberto da mesma marca (por exemplo GOO na Elegoo).
- O motor de resina da Prusa 3.0 tirou o formato Anycubic. Por isso a proposta usa a versão 2.9.7, que já está aprovada no Filuna.
- Laser e CNC mexem com fogo e ferramenta girando: todo teste físico só com alguém presente.

## O que foi e o que não foi testado

- **Testado:** leitura do código dos programas abertos; conferi no código do PrusaSlicer 2.9 que a linha de comando exporta resina e escolhe o formato.
- **Não testado:** nada foi compilado nem executado; o fatiamento de resina pela linha de comando do módulo Prusa não foi rodado; nenhuma máquina física; as telas do esboço não foram vistas desenhadas por mim (sem navegador aqui).
- A ferramenta Craft Anything não estava disponível nesta sessão; como os programas principais são abertos, li o código direto.
- O resumo de passagem (passagem-claude-code-resumo.md) não existe no repositório nem no servidor; usei as regras da pasta FILUNA no ramo filuna/v1-teste-fisico.

## Próximos passos sugeridos

1. Resina: ramo novo, ligar o motor de resina pelo módulo Prusa, teste com arquivo dourado.
2. Laser GRBL: motor novo, perfil de um laser de diodo, teste com alguém presente.
3. CNC GRBL: mesma base do laser com simulação e aviso de segurança.
4. Conversor de formatos de resina para outras marcas.
