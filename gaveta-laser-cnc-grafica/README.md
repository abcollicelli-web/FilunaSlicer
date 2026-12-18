# Gaveta: laser, CNC e gráfica do Filuna

Projeto guardado para crescer com calma. Junta num lugar só o que foi feito em **18/12/2026** para o Filuna ir além da impressão 3D:

| Pasta | O que é | Quem fez |
|---|---|---|
| [`motores-cnc-e-laser`](motores-cnc-e-laser) | Gravadoras a laser e fresadoras CNC (e pesquisa de resina): pesquisa, catálogo de 31 máquinas, motor **Filuna CAM** em C++, testes simulados, resultados, esboço e telas | Duet (cópia fiel do ramo `filuna/laser-cnc-motor`, commit `af53113bdf`) |
| [`grafica-e-papelaria`](grafica-e-papelaria) | Gráfica e papelaria: estudo dos programas e motores, testes no servidor, arquitetura, banco de dados, confiabilidade, fases e as 6 telas propostas | Filuna (sessão do fatiador) |

**Estado:** estudo e rascunho. Nada foi juntado ao fatiador, nada foi publicado para clientes, nada foi testado em máquina física.

**A ideia que une as duas:** um projeto, várias máquinas. Cada camada da peça diz onde é feita: papel, cortadora, laser, CNC ou impressora 3D. O motor de gráfica manda o corte a laser para o Filuna CAM do Duet; os dois não se misturam por dentro.

**Para retomar:**
- Laser e CNC: [`motores-cnc-e-laser/README.md`](motores-cnc-e-laser/README.md).
- Gráfica: [`grafica-e-papelaria/README.md`](grafica-e-papelaria/README.md), e o estudo completo em `ESTUDO.md`.
- O laboratório da gráfica, com os códigos abertos baixados, fica no servidor em `/root/trabalho/grafica-estudo/` (container podman `grafica-estudo`).
