// Filuna CAM - grade de teste de material (potência x velocidade), para achar o ajuste certo.
// Copyright (C) 2026 Filuna 3D. Licença: AGPL-3.0.
#pragma once

#include <string>

#include "profiles.hpp"

namespace filuna::cam {

struct MaterialTest {
    std::string acao = "gravar";   // "gravar" (quadrados preenchidos) ou "corte" (quadrados só contorno)
    double pot_min = 20, pot_max = 100;
    double vel_min = 600, vel_max = 3000;
    int colunas = 5, linhas = 5;   // colunas = potência, linhas = velocidade
    double lado_mm = 8, espaco_mm = 3;
    double x_mm = 5, y_mm = 5;
    double intervalo_mm = 0.1;
    double potencia_texto_pct = 0, velocidade_texto = 0; // 0 = automático
};

// Devolve o desenho (SVG) e o trabalho (JSON) prontos para plan_job.
struct MaterialTestJob {
    std::string svg;
    json job;
};
MaterialTestJob make_material_test(const Machine &m, const MaterialTest &t);

// Desenha um número com traços (como num relógio digital). Altura em mm. Devolve caminhos SVG "M..L..".
std::string seven_segment(const std::string &text, double x, double y_top, double h);

} // namespace filuna::cam
