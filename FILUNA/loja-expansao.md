# Microsoft Store: o que mudar para a expansão (13 países)

Nada aqui foi enviado. É a lista para o proprietário fazer no Partner Center quando der o OK, junto com a próxima
versão que levar a tela de primeira abertura, o espanhol e as moedas novas (ramo `filuna/expansao-paises`).

App: Microsoft Store **9MV6C5DJ3201**, Partner Center "Filuna Slicer", identidade `AndersonBarroso.FilunaSlicer`
(`FILUNA/loja-msix/AppxManifest.xml`). Como levar um pacote à loja: `FILUNA/CORRECOES-DO-FATIADOR.md` seção 7.

## 1. Mercados

Partner Center › Filuna Slicer › Pricing and availability › Markets. Os 13 países da expansão:

| País | Código | Moeda no Filuna | Idioma sugerido |
|---|---|---|---|
| Brasil | BR | BRL | pt |
| Estados Unidos | US | USD | en |
| Portugal | PT | EUR | pt |
| Espanha | ES | EUR | es |
| Argentina | AR | ARS | es |
| Bolívia | BO | BOB | es |
| Chile | CL | CLP | es |
| Colômbia | CO | COP | es |
| Equador | EC | USD | es |
| Paraguai | PY | PYG | es |
| Peru | PE | PEN | es |
| Uruguai | UY | UYU | es |
| Venezuela | VE | VES | es |

**Quais já estão ligados:** o repositório não diz. O único mercado que aparece escrito é o Brasil (a conferência de
versão em `CORRECOES-DO-FATIADOR.md` usa `market=BR`). Confira na página Markets e marque os que faltarem. Para
conferir depois, sem entrar no Partner Center, troque `market=BR` por outro código na mesma consulta do
`displaycatalog` (só leitura): se o produto não vier, o mercado não está ligado.

Se algum dos 13 não aparecer na lista do Partner Center, a Microsoft não vende apps lá; não há o que fazer do nosso
lado (anote e avise o site, para não prometer a Store nesse país).

## 2. Idiomas da página da loja

Hoje o pacote declara só `pt-BR` (`<Resources><Resource Language="pt-BR" /></Resources>`). O Partner Center monta as
páginas da loja pelos idiomas do pacote. Se a página em espanhol não puder ser criada (o idioma não aparece para
escolher), é por isso: o manifesto precisa declarar os idiomas que o programa já tem. Proposta, **não aplicada**
(muda o pacote, decisão do proprietário):

```xml
  <Resources>
    <Resource Language="pt-BR" />
    <Resource Language="es" />
    <Resource Language="en-US" />
  </Resources>
```

O programa já tem as três línguas (o espanhol das telas Filuna é tradução automática ainda em revisão,
`FILUNA/revisao-espanhol.md`). `es` sem país cobre Espanha e América Latina numa página só.

## 3. Página da loja em espanhol (`es`)

Nome: **Filuna Slicer** (igual em todos os idiomas).

Descrição curta:

> Laminador 3D de Filuna para impresoras FDM, basado en OrcaSlicer. Prepara, lamina y envía tus piezas a la
> impresora desde un solo programa.

Descripción:

> Filuna Slicer es el laminador 3D de Filuna para impresoras FDM. Está basado en OrcaSlicer, de código abierto, y
> suma las herramientas de Filuna para quien imprime todos los días.
>
> - Abre STL, 3MF, OBJ y STEP, coloca las piezas en la cama y lamina con perfiles listos para muchas marcas de
>   impresoras.
> - Envía el trabajo a la impresora por la red y sigue la impresión desde el programa.
> - Cuenta Filuna: tus impresoras, tu inventario de filamento y ofertas de filamento en la moneda de tu país.
> - Modo Farm para quien tiene varias impresoras (desactivado por defecto).
> - En español, portugués e inglés. Al abrirlo por primera vez eliges tu país y tu idioma; puedes cambiarlos
>   después en Configuración.
>
> Disponible en Argentina, Bolivia, Brasil, Chile, Colombia, Ecuador, España, Estados Unidos, Paraguay, Perú,
> Portugal, Uruguay y Venezuela.

Novedades de esta versión:

> Ahora en español. En la primera apertura eliges país, moneda e idioma. Precios de filamento y ofertas en la moneda
> de tu país (13 países).

Palavras de busca (até 7): `laminador 3D`, `slicer`, `impresión 3D`, `impresora 3D`, `FDM`, `OrcaSlicer`, `filamento`.

Antes de publicar, confira cada item da lista com o que a versão enviada faz (Store Policies 10.1.1): se o Modo Farm
ou o envio pela rede não estiverem na versão da loja, tire a linha.

## 4. Português de Portugal (`pt-PT`)

Só vale criar se a página atual em `pt-BR` tiver palavras que em Portugal soam estranhas ou erradas. A página atual
não está no repositório; confira nela:

| Brasil | Portugal |
|---|---|
| arquivo | ficheiro |
| tela | ecrã |
| baixar | transferir |
| celular | telemóvel |
| equipe | equipa |
| R$, Pix, Mercado Livre | € (não citar Pix nem Mercado Livre) |

Se a página em `pt-BR` não usa nenhuma delas nem fala de preço em real, não crie `pt-PT`: a loja mostra a de `pt-BR`
e o programa trata Portugal (moeda EUR, idioma pt) por conta própria. Se usar, copie a página trocando só essas
palavras e acrescente a frase de idiomas e países:

> Em português, espanhol e inglês. Na primeira abertura escolhe o seu país e o seu idioma; pode alterá-los depois
> nas Configurações.

## 5. O que não muda

- Preço do app, classificação etária (IARC) e categoria: iguais. A classificação IARC vale para todos os mercados.
- Pacote: o mesmo MSIX para todos os países; a escolha de país e moeda é feita dentro do programa, na primeira
  abertura.
- Quem já usa (Brasil, pt/en, BRL/USD) não vê a tela nova nem mudança de moeda.
