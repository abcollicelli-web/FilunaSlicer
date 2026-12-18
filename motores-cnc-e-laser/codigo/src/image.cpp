// Filuna CAM - imagens para gravar a laser. Usa a libpng (já usada pelo Filuna).
// Os métodos de pontilhado são os algoritmos públicos clássicos (Floyd-Steinberg 1976,
// Jarvis-Judice-Ninke 1976, Stucki 1981, Atkinson, Sierra, matriz de Bayer), escritos aqui do zero.
// Copyright (C) 2026 Filuna 3D. Licença: AGPL-3.0.
#include "image.hpp"
#include "profiles.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

#include <png.h>

namespace filuna::cam {

Gray load_png_gray(const std::string &path) {
    png_image img;
    std::memset(&img, 0, sizeof img);
    img.version = PNG_IMAGE_VERSION;
    if (!png_image_begin_read_from_file(&img, path.c_str()))
        throw CamError("imagem_nao_abriu", "Não consegui abrir a imagem \"" + path + "\" (use PNG).");
    // Lê com transparência para misturar sobre fundo branco.
    // Arquivo de 16 bits: o libpng supõe tons "lineares" e clarearia a foto ao converter para 8 bits.
    // Por isso lemos os 16 bits como estão (é como os programas de imagem salvam).
    const bool sixteen = (img.format & PNG_FORMAT_FLAG_LINEAR) != 0;
    img.format = sixteen ? PNG_FORMAT_LINEAR_Y_ALPHA : PNG_FORMAT_GA;
    std::vector<uint8_t> buf(PNG_IMAGE_SIZE(img));
    if (!png_image_finish_read(&img, nullptr, buf.data(), 0, nullptr)) {
        png_image_free(&img);
        throw CamError("imagem_invalida", "A imagem \"" + path + "\" está danificada.");
    }
    Gray g;
    g.w = (int)img.width;
    g.h = (int)img.height;
    g.px.resize((size_t)g.w * g.h);
    const uint16_t *b16 = reinterpret_cast<const uint16_t *>(buf.data());
    for (size_t i = 0; i < g.px.size(); ++i) {
        float v, a;
        if (sixteen) {
            // No formato linear o libpng já multiplica o tom pela transparência.
            a = b16[i * 2 + 1] / 65535.0f;
            v = a > 0 ? (b16[i * 2] / 65535.0f) / a : 1.0f;
        } else {
            v = buf[i * 2] / 255.0f;
            a = buf[i * 2 + 1] / 255.0f;
        }
        g.px[i] = std::clamp(v * a + 1.0f * (1.0f - a), 0.0f, 1.0f);
    }
    return g;
}

bool save_png_gray(const std::string &path, const Gray &g) {
    png_image img;
    std::memset(&img, 0, sizeof img);
    img.version = PNG_IMAGE_VERSION;
    img.width = g.w;
    img.height = g.h;
    img.format = PNG_FORMAT_GRAY;
    std::vector<uint8_t> buf(g.px.size());
    for (size_t i = 0; i < buf.size(); ++i) buf[i] = (uint8_t)std::lround(std::clamp(g.px[i], 0.f, 1.f) * 255);
    return png_image_write_to_file(&img, path.c_str(), 0, buf.data(), 0, nullptr) != 0;
}

Gray resample(const Gray &in, int w, int h) {
    Gray o;
    o.w = std::max(1, w);
    o.h = std::max(1, h);
    o.px.assign((size_t)o.w * o.h, 1.f);
    const double sx = (double)in.w / o.w, sy = (double)in.h / o.h;
    for (int y = 0; y < o.h; ++y) {
        for (int x = 0; x < o.w; ++x) {
            if (sx >= 1 && sy >= 1) {
                // Reduzir: média dos pixels cobertos.
                int x0 = (int)std::floor(x * sx), x1 = std::max(x0 + 1, (int)std::floor((x + 1) * sx));
                int y0 = (int)std::floor(y * sy), y1 = std::max(y0 + 1, (int)std::floor((y + 1) * sy));
                double acc = 0;
                int n = 0;
                for (int yy = y0; yy < std::min(y1, in.h); ++yy)
                    for (int xx = x0; xx < std::min(x1, in.w); ++xx) { acc += in.at(xx, yy); ++n; }
                o.at(x, y) = n ? (float)(acc / n) : 1.f;
            } else {
                // Aumentar: interpolação bilinear.
                double fx = std::clamp((x + 0.5) * sx - 0.5, 0.0, in.w - 1.0);
                double fy = std::clamp((y + 0.5) * sy - 0.5, 0.0, in.h - 1.0);
                int x0 = (int)fx, y0 = (int)fy, x1 = std::min(x0 + 1, in.w - 1), y1 = std::min(y0 + 1, in.h - 1);
                double tx = fx - x0, ty = fy - y0;
                double a = in.at(x0, y0) * (1 - tx) + in.at(x1, y0) * tx;
                double b = in.at(x0, y1) * (1 - tx) + in.at(x1, y1) * tx;
                o.at(x, y) = (float)(a * (1 - ty) + b * ty);
            }
        }
    }
    return o;
}

void adjust(Gray &g, const ImageAdjust &a) {
    if (a.realce_bordas && g.w > 2 && g.h > 2) {
        Gray src = g;
        for (int y = 1; y < g.h - 1; ++y)
            for (int x = 1; x < g.w - 1; ++x) {
                float lap = 4 * src.at(x, y) - src.at(x - 1, y) - src.at(x + 1, y) - src.at(x, y - 1) - src.at(x, y + 1);
                g.at(x, y) = src.at(x, y) + 0.5f * lap;
            }
    }
    const double c = std::tan((std::clamp(a.contraste, -0.99, 0.99) + 1) * M_PI / 4); // 1 = sem mudança
    for (auto &v : g.px) {
        double t = v;
        t = (t - 0.5) * c + 0.5 + a.brilho;
        t = std::clamp(t, 0.0, 1.0);
        if (a.gama > 0 && a.gama != 1.0) t = std::pow(t, 1.0 / a.gama);
        if (a.negativo) t = 1.0 - t;
        v = (float)t;
    }
}

Dither parse_dither(const std::string &s) {
    if (s == "limiar") return Dither::Limiar;
    if (s == "floyd" || s == "floyd-steinberg") return Dither::FloydSteinberg;
    if (s == "jarvis") return Dither::Jarvis;
    if (s == "stucki") return Dither::Stucki;
    if (s == "atkinson") return Dither::Atkinson;
    if (s == "sierra") return Dither::Sierra;
    if (s == "bayer" || s == "ordenado") return Dither::Bayer;
    if (s == "cinza" || s == "tons-de-cinza") return Dither::Cinza;
    throw CamError("pontilhado_desconhecido", "Modo de pontilhado \"" + s +
        "\" desconhecido. Use limiar, floyd, jarvis, stucki, atkinson, sierra, bayer ou cinza.");
}

struct Kernel { int dx, dy; float w; };

static void error_diffusion(Gray &g, const std::vector<Kernel> &k, float div, bool serpentine) {
    for (int y = 0; y < g.h; ++y) {
        const bool rev = serpentine && (y & 1);
        for (int i = 0; i < g.w; ++i) {
            int x = rev ? g.w - 1 - i : i;
            float old = g.at(x, y);
            float nv = old < 0.5f ? 0.f : 1.f;
            g.at(x, y) = nv;
            float err = (old - nv) / div;
            for (auto &kk : k) {
                int xx = x + (rev ? -kk.dx : kk.dx), yy = y + kk.dy;
                if (xx < 0 || xx >= g.w || yy >= g.h) continue;
                g.at(xx, yy) += err * kk.w;
            }
        }
    }
}

void dither(Gray &g, Dither mode) {
    switch (mode) {
    case Dither::Cinza:
        return;
    case Dither::Limiar:
        for (auto &v : g.px) v = v < 0.5f ? 0.f : 1.f;
        return;
    case Dither::FloydSteinberg:
        error_diffusion(g, {{1, 0, 7}, {-1, 1, 3}, {0, 1, 5}, {1, 1, 1}}, 16, true);
        return;
    case Dither::Jarvis:
        error_diffusion(g, {{1, 0, 7}, {2, 0, 5}, {-2, 1, 3}, {-1, 1, 5}, {0, 1, 7}, {1, 1, 5}, {2, 1, 3},
                            {-2, 2, 1}, {-1, 2, 3}, {0, 2, 5}, {1, 2, 3}, {2, 2, 1}}, 48, true);
        return;
    case Dither::Stucki:
        error_diffusion(g, {{1, 0, 8}, {2, 0, 4}, {-2, 1, 2}, {-1, 1, 4}, {0, 1, 8}, {1, 1, 4}, {2, 1, 2},
                            {-2, 2, 1}, {-1, 2, 2}, {0, 2, 4}, {1, 2, 2}, {2, 2, 1}}, 42, true);
        return;
    case Dither::Atkinson:
        // Atkinson espalha só 6/8 do erro: deixa as áreas claras mais limpas.
        error_diffusion(g, {{1, 0, 1}, {2, 0, 1}, {-1, 1, 1}, {0, 1, 1}, {1, 1, 1}, {0, 2, 1}}, 8, false);
        return;
    case Dither::Sierra:
        error_diffusion(g, {{1, 0, 5}, {2, 0, 3}, {-2, 1, 2}, {-1, 1, 4}, {0, 1, 5}, {1, 1, 4}, {2, 1, 2},
                            {-1, 2, 2}, {0, 2, 3}, {1, 2, 2}}, 32, true);
        return;
    case Dither::Bayer: {
        static const int m[8][8] = {
            {0, 32, 8, 40, 2, 34, 10, 42}, {48, 16, 56, 24, 50, 18, 58, 26},
            {12, 44, 4, 36, 14, 46, 6, 38}, {60, 28, 52, 20, 62, 30, 54, 22},
            {3, 35, 11, 43, 1, 33, 9, 41}, {51, 19, 59, 27, 49, 17, 57, 25},
            {15, 47, 7, 39, 13, 45, 5, 37}, {63, 31, 55, 23, 61, 29, 53, 21}};
        for (int y = 0; y < g.h; ++y)
            for (int x = 0; x < g.w; ++x)
                g.at(x, y) = g.at(x, y) < (m[y & 7][x & 7] + 0.5f) / 64.f ? 0.f : 1.f;
        return;
    }
    }
}

} // namespace filuna::cam
