# Esboços da tela "Laser e CNC"

Só para aprovação: nada aqui está ligado ao Filuna Slicer.

- `laser-cnc-enviando.png` / `.html`: enviando um trabalho (números de um envio de verdade para a
  máquina virtual, parado em 63%).
- `laser-cnc-maquinas.png` / `.html`: escolher a máquina, com os dados de `profiles/catalogo-maquinas.json`
  (sem preço; mostra se a máquina passou no teste simulado).
- `laser-cnc-testes.png` / `.html`: testes simulados de cada máquina (máquina virtual do Filuna e
  firmware oficial GRBL 1.1h ou grblHAL), com os resultados de `tests/rodar_testes_simulados.sh`.

Para gerar de novo (precisa de `pip install weasyprint` e `pdftoppm`):

```bash
python3 vista_do_gcode.py chaveiro.gcode 2008 vista.svg
python3 gerar_telas.py . vista.svg envio-relatorio.json exemplo-progresso.json \
    saida/virtual/resultado.json saida/grbl-oficial/resultado.json saida/grblhal/resultado.json
python3 -c "import weasyprint; weasyprint.HTML('laser-cnc-enviando.html').write_pdf('t.pdf')"
pdftoppm -png -r 144 -singlefile t.pdf laser-cnc-enviando
```

As cores e medidas seguem a Direção Visual C (`resources/web/filuna/base.css`).
