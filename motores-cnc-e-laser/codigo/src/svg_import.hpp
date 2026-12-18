// Filuna CAM - leitura de desenhos SVG.
// Copyright (C) 2026 Filuna 3D. Licença: AGPL-3.0.
#pragma once

#include <map>
#include <string>

#include "geom.hpp"

namespace filuna::cam {

// Formas agrupadas pela cor do contorno (ou do preenchimento, se não houver contorno).
// A cor vira a "camada", como o cliente pinta no desenho.
struct Drawing {
    std::map<std::string, Paths> by_color; // "#rrggbb" -> caminhos em mm, Y para cima
    BBox bounds;
    double doc_w_mm = 0, doc_h_mm = 0;
};

// tolerance_mm: erro máximo ao transformar curvas em retas.
Drawing load_svg_file(const std::string &path, double tolerance_mm = 0.01);
Drawing load_svg_string(const std::string &svg, double tolerance_mm = 0.01);

std::string color_hex(unsigned int abgr);

} // namespace filuna::cam
