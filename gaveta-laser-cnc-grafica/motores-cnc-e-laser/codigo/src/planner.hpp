// Filuna CAM - transforma um trabalho (desenho + camadas + máquina) em caminhos.
// Copyright (C) 2026 Filuna 3D. Licença: AGPL-3.0.
#pragma once

#include <string>

#include "profiles.hpp"
#include "toolpath.hpp"

namespace filuna::cam {

struct Plan {
    Machine machine;
    Toolpath tp;
};

// job: o trabalho em JSON (veja exemplos/). base_dir: pasta de onde vêm o desenho e as imagens.
Plan plan_job(const json &job, const ProfileStore &store, const std::string &base_dir);

// Energia por material: escolhe potência e velocidade para esta máquina.
// Linha: energia em J por mm de caminho (soma de todas as passadas).
// Área: energia em J por mm² (gravação), com o intervalo entre linhas.
struct LaserSetting {
    double power_pct = 0, speed_mm_min = 0;
    int passes = 1;
    std::string nota;
};
LaserSetting laser_from_line_energy(const Machine &m, double j_per_mm_total, int passes_hint, double preferred_pct = 100);
LaserSetting laser_from_area_energy(const Machine &m, double j_per_mm2, double interval_mm, double preferred_pct = 100);

// CNC: rotação e avanço pela carga de cavaco do material.
struct CncSetting {
    double rpm = 0, feed_mm_min = 0, plunge_mm_min = 0, step_down_mm = 0, stepover_mm = 0;
    double chip_load_mm = 0;
    std::string nota;
};
CncSetting cnc_feeds(const Machine &m, const struct Tool &t, const json &material_cnc);

// Ordena os cortes para andar menos sem trabalhar, respeitando "dentro primeiro".
void optimize_order(std::vector<Cut> &block, Vec2 &pos);

} // namespace filuna::cam
