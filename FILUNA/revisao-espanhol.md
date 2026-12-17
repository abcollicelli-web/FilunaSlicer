# Revisão do espanhol (telas do Filuna Slicer)

**Tudo em `resources/web/filuna/i18n/es.json` é tradução automática.** Foi feito a partir do português (a chave) com o
inglês do `en.json` ao lado, sem revisão de um falante nativo. Antes de anunciar o Filuna em espanhol, alguém que fale
espanhol precisa ler o arquivo, de preferência alguém da Argentina ou do Chile e alguém da Colômbia ou do Peru, porque
o vocabulário de impressão 3D muda de país para país.

- Arquivo: `resources/web/filuna/i18n/es.json` (4005 textos: 3429 frases, 565 padrões, 11 trechos; mesmas chaves do
  `en.json`).
- Teste automático (chaves, marcadores `{0}` e `%d`, tradutor em pt/es/en):
  `node resources/web/filuna/i18n/i18n.test.js`.
- Como corrigir: mude só o valor (o texto da direita). Nunca mude a chave (o português da esquerda) nem os marcadores
  `{0}`, `{1}`, `%d`, `%s`, `%.2f`. Depois rode o teste.
- Variante usada: espanhol neutro da América Latina, tratamento por "tú" (o português usa "você"). O vosotros e o
  "vos" argentino não foram usados.

## O que não foi traduzido por este arquivo

- Os textos das telas que vêm do C++ com `_L(...)` (menus e janelas do Orca) usam o catálogo `localization/i18n/es`
  do OrcaSlicer, que já existia. Os textos novos da Filuna em `_L` que não estão no `.po` espanhol aparecem em inglês.
- Novidades, Mensagens da Filuna e Autoajuda vêm do servidor e continuam em português até o site ter espanhol.
- A tela de primeira abertura (`primeira-abertura.html`) tem dicionário próprio em pt/es/en dentro do arquivo
  `primeira-abertura.js`; os textos em espanhol de lá também precisam de revisão.

## Glossário escolhido (confirmar primeiro, porque se repete em centenas de textos)

| Português | Espanhol usado | Alternativas a considerar |
|---|---|---|
| mesa (da impressora) | cama | plataforma, base, placa |
| fatiar / fatiador / fatiamento | laminar / laminador / laminado | rebanar, "slicear", slicer |
| Preparação (aba) | Preparar | Preparación |
| bico | boquilla | nozzle, extrusor |
| camada | capa | — |
| cooler / ventoinha | ventilador | — |
| bobina / carretel | bobina / carrete | rollo, spool |
| estoque | inventario | stock, existencias |
| cadastrar | registrar | dar de alta |
| tomada inteligente | enchufe inteligente | toma, tomacorriente (Colômbia, Peru) |
| computador | computadora | ordenador (Espanha) |
| celular | celular | móvil (Espanha) |
| parear / pareamento | emparejar / emparejamiento | vincular |
| anúncio (Mercado Livre) | publicación | aviso, anuncio |
| Raio X (da impressora) | Rayos X | Radiografía |
| Meu espaço | Mi espacio | — |
| Configurações | Configuración | Ajustes |
| Design (aba do CAD) | Diseño | — |
| check-up | chequeo | revisión |
| lucro | ganancia | utilidad (Colômbia, Peru) |
| nota fiscal | factura | boleta, comprobante |
| pendrive | memoria USB | pendrive (Argentina) |
| suporte (peça) / suporte (atendimento) | soporte | — |
| aba (brim) | borde | brim |
| balanço (overhang) | voladizo | — |
| filete / chanfro | redondeo / chaflán | empalme |
| esboço (CAD) | boceto | croquis |

Nomes de marca e de produto ficaram como estão: Filuna, Filuna Slicer, Filuna Farm, Filuna Home, Filuna TV, Mercado
Filuna, Bambu Studio, MakerWorld, Klipper, Home Assistant, Smart Life, Tapo, Kasa, Shelly, WLED, Philips Hue,
CallMeBot, ntfy, Melhor Envio, Microsoft Store. "Mercado Livre" virou "Mercado Libre" (nome da marca nos países de
língua espanhola).

## Por grupo: o que conferir

1. **Botões e rótulos curtos** (Salvar, Cancelar, Fechar, Próximo...). Conferir se cabem no botão e se o verbo está no
   tom certo (infinitivo nos botões, imperativo "tú" nas instruções).
2. **Impressoras, testes e diagnóstico** (Dispositivo, Assistência técnica, check-up, calibração, fins de curso,
   sonda, input shaper). Vocabulário técnico: "finales de carrera", "llevar a cero los ejes" (home), "sonda",
   "termistor", "celda de carga". Conferir com quem usa impressora 3D.
3. **Instruções que citam a tela da impressora ou de outro app** (ex.: "Configuración › Red (WLAN)", "Ajustes ›
   Autoverificación", menus da Alexa, do Home Assistant, da TV). Foram traduzidos ao pé da letra. O nome real do menu
   em espanhol depende do firmware de cada marca e da versão do app: conferir nas impressoras e apps em espanhol.
4. **Farm, pedidos e filas** (camas, cola, purga, plazo). Plurais montados pelo código: "pieza{1}", "cama{1}",
   "color{4}" recebem "s"/"es" do português; "correç{1}" vira "correcci" + "ón"/"ones"; "entr{3}" vira
   "entra"/"entran". O teste cobre alguns casos; conferir os outros na tela.
5. **Loja, Mercado Livre e envio** (publicación, despacho, etiqueta, Melhor Envio, reputación). Atenção: Mercado
   Livre e Melhor Envio são do Brasil; os textos estão traduzidos, mas o serviço continua brasileiro. Alguns textos
   ainda falam em "R$" (ex.: "Precio (R$)", "se vende por R$ {0}") porque a chave em português tem "R$"; nas telas
   que já seguem a moeda do país o símbolo vem do código, não deste texto. Conferir.
6. **Filuna IA, CAD e conector** (prompts que o Filuna manda para o Claude/ChatGPT, mensagens de erro de comandos
   como `sketch_begin`, `query_topology`, `generation`). Os nomes de comandos e de campos ficaram em inglês/português
   de propósito (são código). Os prompts que pediam "em português do Brasil" agora pedem "en español". Conferir o
   tom e se a IA responde bem.
7. **Casa (avisos na TV, luzes, tomadas, Alexa, Telegram, WhatsApp)**. Os passos de configuração citam telas de
   terceiros; conferir os nomes reais em espanhol.
8. **Mensagens da Filuna (mascote)** ("¡Hola, amiguito!", "guardadito", "rapidito"). O tom carinhoso do português foi
   mantido com diminutivos; conferir se soa natural e não infantil demais em cada país.
9. **Atualização, Microsoft Store e segurança** (SHA-256, pacote, firmware). Textos técnicos, baixo risco.
10. **Textos que falam do Brasil** ("El marketplace de impresión 3D de Brasil", "El error en español, al instante",
    "la guía oficial de la marca, en español"). Seguem o que o inglês já promete; confirmar se é verdade para quem
    usa em espanhol (o guia de erros oficial hoje está em português).

## Pontos para o dono decidir

- "cama" ou outra palavra para a mesa da impressora.
- "laminar" ou "rebanar"/"slicear" para fatiar.
- Se o espanhol deve ter variantes por país (es-AR, es-CO...) ou um só neutro (hoje: um só).
