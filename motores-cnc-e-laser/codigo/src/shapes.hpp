// Filuna CAM - operações de geometria (deslocamento, união, hachura, abas).
// Copyright (C) 2026 Filuna 3D. Licença: AGPL-3.0.
#pragma once

#include "geom.hpp"

namespace filuna::cam {

// Deslocamento de UM caminho fechado. delta > 0 aumenta, delta < 0 diminui.
// Pode devolver vários caminhos (uma forma fina pode se partir em duas) ou nenhum.
Paths offset_closed(const Path &p, double delta);
// Deslocamento de uma região (lista de contornos com furos, regra par-ímpar).
Paths offset_region(const Paths &region, double delta);
// Junta contornos em uma região limpa (regra par-ímpar: contorno dentro de contorno vira furo).
Paths union_evenodd(const Paths &closed);
double region_area(const Paths &region);

// Quantos contornos fechados envolvem cada um (0 = peça de fora, 1 = furo, 2 = ilha no furo...).
std::vector<int> nesting_depth(const Paths &closed);
// Para cada contorno, a lista dos contornos que estão dentro dele.
std::vector<std::vector<int>> children_of(const Paths &closed);

// Linhas de preenchimento (hachura) de uma região, com ângulo e espaçamento.
// Cada linha devolvida é um segmento de 2 pontos, já em ordem de varredura.
// Linhas na mesma altura (furos no meio) vêm em sequência da esquerda para a direita.
struct ScanLine {
    Vec2 a, b;
    int row = 0;
};
std::vector<ScanLine> hatch(const Paths &region, double angle_deg, double interval_mm);

// Divide um contorno fechado em pedaços abertos, deixando "n" pontes de largura "gap".
// As pontes ficam em trechos retos e longe dos cantos, quando possível.
Paths split_with_tabs(const Path &closed, int n, double gap_mm);
// Posição (distância ao longo do contorno) do centro de cada aba.
std::vector<double> tab_positions(const Path &closed, int n, double gap_mm);

// Ponto e direção a uma distância "s" ao longo do caminho (fechado dá a volta).
Vec2 point_at(const Path &p, double s);

} // namespace filuna::cam
