# Esboços da tela "Laser e CNC"

Só para aprovação: nada aqui está ligado ao Filuna Slicer.

- `laser-cnc-enviando.png` / `.html`: enviando um trabalho (números de um envio de verdade para a
  máquina virtual, parado em 63%).
- `laser-cnc-maquinas.png` / `.html`: escolher a máquina, com os dados de `profiles/catalogo-maquinas.json`.

Para gerar de novo (precisa de `pip install weasyprint` e `pdftoppm`):

```bash
python3 vista_do_gcode.py chaveiro.gcode 2008 vista.svg
python3 gerar_telas.py . vista.svg envio-relatorio.json exemplo-progresso.json
python3 -c "import weasyprint; weasyprint.HTML('laser-cnc-enviando.html').write_pdf('t.pdf')"
pdftoppm -png -r 144 -singlefile t.pdf laser-cnc-enviando
```

As cores e medidas seguem a Direção Visual C (`resources/web/filuna/base.css`).
