# Motores CNC e laser do Filuna

Tudo o que foi feito em **18/12/2026** para o Filuna Slicer trabalhar com **gravadoras a laser** e
**fresadoras CNC** (e a pesquisa de **resina**), num lugar só: pesquisa, relatório, esboços, catálogo
de máquinas, o motor da Filuna, os perfis, a máquina virtual, os testes simulados, os resultados e
as fotos das telas.

**Estado:** rascunho para aprovação no PR #19 (ramo `filuna/laser-cnc-motor`). Nada foi juntado ao
ramo principal, nada foi publicado para clientes e nada está ligado à tela do fatiador.

![Tela de testes simulados](codigo/tela/laser-cnc-testes.png)

## O que tem nesta pasta

| Pasta ou arquivo | O que é |
|---|---|
| [`docs/01-pesquisa.md`](docs/01-pesquisa.md) | Relatório da pesquisa: programas estudados, lacunas, proposta, licenças, riscos |
| [`docs/02-maquinas.md`](docs/02-maquinas.md) | Catálogo das 31 máquinas caseiras pesquisadas (como se conectam, firmware, fontes) |
| [`docs/03-motor-e-envio.md`](docs/03-motor-e-envio.md) | Como o motor de laser e CNC funciona, perfis, envio e máquina virtual |
| [`docs/04-testes-simulados.md`](docs/04-testes-simulados.md) | Como foram os testes simulados, do começo ao fim, e os cuidados |
| [`docs/04b-resultados-por-maquina.md`](docs/04b-resultados-por-maquina.md) | Cada envio de cada máquina, em tabela |
| [`docs/05-telas.md`](docs/05-telas.md) | As 3 telas do motor e os 5 quadros do primeiro esboço, com imagens |
| [`docs/06-resina.md`](docs/06-resina.md) | Resina: o que foi pesquisado (ainda não construído) |
| [`docs/07-licencas-e-fontes.md`](docs/07-licencas-e-fontes.md) | Licenças do código, das bibliotecas e dos programas estudados |
| [`docs/estudos-dos-manuais`](docs/estudos-dos-manuais) | Estudo função por função dos manuais do LightBurn e do VCarve Pro |
| [`codigo`](codigo) | O motor **Filuna CAM** (C++), perfis, exemplos, testes e as telas ([manual de uso](codigo/README.md)) |
| [`imagens`](imagens) | Fotos: prévias dos exemplos e os 5 quadros do esboço |
| [`esboco-fonte`](esboco-fonte) | HTML original do primeiro esboço |
| [`resultados`](resultados) | Os números de todos os testes simulados (JSON) |

## O que foi feito, em ordem

1. **Pesquisa** de programas de laser, CNC e resina (código aberto lido, programas fechados só pela
   documentação) e relatório com a proposta. Resultado: resina pode entrar pelo módulo Prusa 2.9.7 já
   aprovado; laser e CNC precisam de um motor novo da Filuna.
2. **Primeiro esboço** com 5 quadros: Início, Laser, CNC, Resina e Arquitetura (dados ilustrativos).
3. **Motor Filuna CAM**: um programa separado, sem tela, que transforma desenho ou foto em G-code
   para laser e CNC, com perfis de máquina, material e ferramenta, prévia com a marca Filuna e grade
   de teste de material. Funções desenhadas a partir dos manuais públicos do LightBurn e do VCarve Pro.
4. **Envio para a máquina** pelo cabo USB e pelo Wi-Fi (GRBL, grblHAL, FluidNC e Marlin), com
   conferência antes, pausar, continuar e parar, e uma **máquina virtual** para testar sem máquina.
5. **Máquinas caseiras**: 31 máquinas pesquisadas (até uns R$ 5.000 / € 2.000, Brasil e Europa), 10
   com perfil próprio e 6 perfis genéricos.
6. **Telas** no padrão Filuna: enviando, escolher a máquina (sem preço) e testes simulados.
7. **Ensaio** (a placa só confere, nada mexe) e **testes simulados do começo ao fim** em cada máquina:
   na máquina virtual e no firmware oficial GRBL 1.1h e grblHAL, compilado para o computador.
8. Com o "sim" do Anderson: rodada completa no **servidor da Filuna** numa pasta isolada, **apagada**
   no fim.
9. Tudo **documentado nesta pasta** e o código movido para `codigo/`, compilado e testado de novo.

## Resultado dos testes simulados

| Onde | Máquinas | Envios | Falhas |
|---|---|---|---|
| Máquina virtual do Filuna | 16 | 51 | 0 |
| GRBL 1.1h oficial (servidor da Filuna) | 12 | 38 | 0 |
| grblHAL oficial | 2 | 7 | 0 |

## Compilar e testar

```bash
sudo apt install cmake g++ libpng-dev          # libtbb-dev é opcional
cmake -S motores-cnc-e-laser/codigo -B build-cam -DFILUNA_CAM_TESTS=ON
cmake --build build-cam -j8
cd build-cam && ctest --output-on-failure
```

Rodar todos os testes simulados: `motores-cnc-e-laser/codigo/tests/rodar_testes_simulados.sh`
(detalhes no [manual do código](codigo/README.md)). Gerar de novo as tabelas dos documentos:
`python3 motores-cnc-e-laser/docs/gerar_tabelas.py motores-cnc-e-laser`.

## O que foi testado

- Compilação no Linux (g++), também sem a biblioteca TBB.
- 33 testes de unidade (4253 conferências), validação de todos os perfis, os 3 exemplos comparados
  com o G-code de referência e o emulador (porta serial de mentira e Wi-Fi local).
- Prévias conferidas olhando as imagens.
- Envio para a máquina virtual pelos três caminhos, com pausar, continuar e parar.
- 16 máquinas na máquina virtual: 51 envios, 0 falhas.
- 12 máquinas no firmware oficial GRBL 1.1h, rodado no servidor da Filuna: 38 envios, 0 falhas, com o
  comprimento queimado batendo com o plano (diferença de no máximo 0,4%).
- 2 máquinas no firmware oficial grblHAL (Ortur Laser Master 3 e CNC 3018): 7 envios, 0 falhas.
- Depois de mudar o código para esta pasta: compilado do zero, 4 de 4 testes e a rodada da máquina
  virtual de novo (16 máquinas, 51 envios, 0 falhas).

## O que não foi testado

- **Nenhuma máquina física** (teste físico só com alguém presente).
- Placa Marlin real; FluidNC e Marlin no firmware oficial (só na máquina virtual).
- No grblHAL oficial, o comprimento queimado não é medido.
- Windows: o envio pelo cabo e pelo Wi-Fi tem código, mas não foi compilado nem rodado; compilação
  com MSVC também não.
- Ligação com a tela do fatiador: as telas são só imagens para aprovação.
- Os valores dos materiais são pontos de partida, não medidos em máquina.
- Resina: só pesquisa, nada construído nem rodado.
- As imagens do primeiro esboço foram desenhadas sem navegador (WeasyPrint), então podem sair um
  pouco diferentes do original.

## Próximos passos possíveis

1. Aprovação das telas pelo Anderson.
2. Ligar o motor à tela do fatiador, num ramo novo, com imagem antes.
3. Compilar e testar no Windows.
4. Teste numa máquina física, com alguém presente.
5. Resina pelo módulo Prusa 2.9.7.
