// Filuna CAM - escreve o G-code e a lista de movimentos (para tempo e prévia).
// Copyright (C) 2026 Filuna 3D. Licença: AGPL-3.0.
#pragma once

#include <string>
#include <vector>

#include "planner.hpp"

namespace filuna::cam {

// Um movimento da máquina, já como vai no arquivo.
struct Move {
    double x = 0, y = 0, z = 0;
    double feed_mm_min = 0;   // 0 em deslocamento rápido
    bool rapid = false;
    double power_pct = 0;     // laser: potência neste trecho
    int layer = -1;
    double dwell_s = 0;       // pausa (espera do motor ligar)
    int tool = -1;            // CNC: fresa em uso
};

struct GcodeFile {
    std::string nome;          // sufixo do arquivo ("" = arquivo único, ou nome da ferramenta)
    std::string text;
    std::vector<Move> moves;
    int tool = -1;
};

struct GcodeOptions {
    std::string titulo = "Trabalho Filuna";
    bool separar_por_ferramenta = false; // CNC: um arquivo por fresa em vez de pausa para troca
    int casas = 3;                       // casas decimais nas coordenadas
};

std::vector<GcodeFile> write_gcode(const Plan &plan, const GcodeOptions &opt = {});

// Tempo estimado em segundos, com aceleração e curvas.
struct Estimate {
    double total_s = 0, trabalhando_s = 0, deslocando_s = 0;
    double dist_trabalho_mm = 0, dist_desloc_mm = 0;
};
Estimate estimate(const std::vector<Move> &moves, const Machine &m);

std::string format_duration(double s);

} // namespace filuna::cam
