# Resina: o que foi pesquisado (ainda não construído)

Resina ficou **só na pesquisa**. Nenhum código de resina foi escrito nem testado. Detalhes no
[relatório da pesquisa](01-pesquisa.md).

## O que foi achado

- O OrcaSlicer 2.5 (base do Filuna) ainda compila o motor de resina da Prusa, mas ele está desligado
  na tela.
- O PrusaSlicer 2.9 exporta resina pela linha de comando e escolhe o formato do arquivo (lido no
  código). O módulo **Prusa 2.9.7**, que o Filuna já aprovou, pode ser o motor de resina.
- O PrusaSlicer 3.0 tirou o formato Anycubic. Por isso a proposta fica na 2.9.7.
- O **UVtools** (AGPL-3, combina com o Filuna) lê e grava quase todos os formatos de resina (CTB, GOO,
  CXDLP, PWMX) e serve de base para um conversor da Filuna.
- Os arquivos **CTB novos (v4 e v5)** são trancados com chave. Precisa de revisão jurídica antes de
  gravar nesse formato. O caminho seguro é o formato aberto da mesma marca (por exemplo GOO na Elegoo).
- Envio por Wi-Fi: Elegoo (SDCP v3, protocolo aberto), Anycubic, NanoDLP e PrusaLink.

## Proposta

1. Ligar resina pelo módulo Prusa 2.9.7, do mesmo jeito que o Filuna já chama os fabricantes de
   filamento, sem mexer no código do Orca.
2. Perfis de impressoras de resina de outras marcas (tela, pixel, luz, formato do arquivo, rede).
3. Conversor da Filuna para os formatos de cada marca.
4. Envio por Wi-Fi.
5. Conferência automática de ilhas soltas, ventosas e bolsas de resina, corrigidas sozinhas (regra
   do Anderson: automático, nunca bloqueio para o cliente).

O esboço da tela de resina está em [05-telas.md](05-telas.md).
