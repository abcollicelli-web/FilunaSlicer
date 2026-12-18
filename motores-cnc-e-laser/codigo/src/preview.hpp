// Filuna CAM - prévia em SVG do que a máquina vai fazer.
// Copyright (C) 2026 Filuna 3D. Licença: AGPL-3.0.
#pragma once

#include <string>
#include <vector>

#include "gcode.hpp"

namespace filuna::cam {

struct PreviewOptions {
    bool mostrar_deslocamentos = true; // linhas tracejadas cinza onde a máquina anda sem trabalhar
    double px_por_mm = 2.0;
    double largura_px = 900;           // largura do desenho (0 = usar px_por_mm)
    bool recortar = true;              // mostra só a região do trabalho quando ele é pequeno perto da mesa
    std::string titulo;
};

std::string preview_svg(const Plan &plan, const std::vector<GcodeFile> &files, const PreviewOptions &opt = {});

} // namespace filuna::cam
