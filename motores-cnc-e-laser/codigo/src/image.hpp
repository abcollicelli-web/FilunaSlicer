// Filuna CAM - imagens para gravar a laser (foto, logo).
// Copyright (C) 2026 Filuna 3D. Licença: AGPL-3.0.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace filuna::cam {

// Imagem em tons de cinza: 0 = preto (queima tudo), 1 = branco (não queima).
struct Gray {
    int w = 0, h = 0;
    std::vector<float> px;
    float at(int x, int y) const { return px[(size_t)y * w + x]; }
    float &at(int x, int y) { return px[(size_t)y * w + x]; }
};

Gray load_png_gray(const std::string &path);
bool save_png_gray(const std::string &path, const Gray &g);

// Redimensiona para w x h com média da área (boa para reduzir) ou interpolação (para aumentar).
Gray resample(const Gray &in, int w, int h);

// Ajustes antes do pontilhado.
struct ImageAdjust {
    double brilho = 0;     // -1..1
    double contraste = 0;  // -1..1
    double gama = 1.0;
    bool negativo = false;
    bool realce_bordas = false; // nitidez leve
};
void adjust(Gray &g, const ImageAdjust &a);

// Modos de pontilhado. "cinza" não pontilha: a potência acompanha o tom.
enum class Dither { Limiar, FloydSteinberg, Jarvis, Stucki, Atkinson, Sierra, Bayer, Cinza };
Dither parse_dither(const std::string &s);
// Resultado: 0 = queimar com força total, 1 = não queimar; em "cinza" os valores ficam contínuos.
void dither(Gray &g, Dither mode);

} // namespace filuna::cam
