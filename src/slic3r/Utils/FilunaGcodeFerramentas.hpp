#pragma once

// Filuna: troca as ferramentas (T0, T1...) de um G-code para as entradas que o cliente escolheu na impressora.
//
// Por que existe: nas Anycubic em modo LAN a impressora imprime o filamento N do projeto pela entrada N do sistema de
// cores e não segue a escolha de entrada mandada junto (visto na Kobra 3 V2). Com o arquivo reescrito, a ferramenta já
// é a entrada certa, então a peça sai da entrada escolhida seja qual for o comportamento da impressora.
// Só as linhas de troca de ferramenta ("T3", "T3 ; comentário") e o cabeçalho "; paint_info" mudam; o resto do
// arquivo fica byte a byte igual.

#include <map>
#include <string>
#include <vector>

namespace Slic3r {
namespace Filuna {

struct PinturaEntrada
{
    int         entrada{0}; // entrada global da impressora (caixa * 4 + slot), a nova ferramenta
    std::string tipo;       // PLA, PETG...
    std::string cor;        // RRGGBB (com ou sem #)
};

// "T1" -> "T3" quando mapa[1] == 3. Linha que não é troca de ferramenta volta igual (ex.: "M204 P6500 T10000").
std::string trocar_ferramenta_na_linha(const std::string& linha, const std::map<int, int>& mapa);

// Linha "; paint_info = [...]" com as entradas usadas (formato do Anycubic Slicer Next).
std::string linha_paint_info(const std::vector<PinturaEntrada>& pinturas);

// Reescreve `origem` em `destino`. `mapa`: ferramenta do projeto -> entrada global. Devolve false e `erro` se não
// conseguiu ler ou gravar. `trocas` (opcional) recebe quantas linhas de ferramenta mudaram.
bool remapear_ferramentas(const std::string& origem, const std::string& destino, const std::map<int, int>& mapa,
                          const std::vector<PinturaEntrada>& pinturas, std::string& erro, int* trocas = nullptr);

} // namespace Filuna
} // namespace Slic3r
