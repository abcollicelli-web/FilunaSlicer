// Filuna CAM - leitura de desenhos SVG (usa o nanosvg, licença zlib, já presente no Filuna).
// Copyright (C) 2026 Filuna 3D. Licença: AGPL-3.0.
#include "svg_import.hpp"
#include "profiles.hpp"

#include <cstdio>
#include <cstring>
#include <vector>

#define NANOSVG_IMPLEMENTATION
#include "nanosvg.h"

namespace filuna::cam {

std::string color_hex(unsigned int abgr) {
    char buf[8];
    std::snprintf(buf, sizeof buf, "#%02x%02x%02x", abgr & 0xff, (abgr >> 8) & 0xff, (abgr >> 16) & 0xff);
    return buf;
}

// Divide a curva até ficar mais reta que a tolerância.
static void flatten_cubic(std::vector<Vec2> &out, Vec2 p0, Vec2 p1, Vec2 p2, Vec2 p3, double tol, int depth = 0) {
    // Distância dos pontos de controle até a reta p0-p3.
    Vec2 d = p3 - p0;
    double dd = length(d);
    double d1, d2;
    if (dd < 1e-12) {
        d1 = dist(p1, p0);
        d2 = dist(p2, p0);
    } else {
        d1 = std::abs(cross(p1 - p0, d)) / dd;
        d2 = std::abs(cross(p2 - p0, d)) / dd;
    }
    if (depth > 16 || (d1 + d2) <= tol) {
        out.push_back(p3);
        return;
    }
    Vec2 p01 = (p0 + p1) * 0.5, p12 = (p1 + p2) * 0.5, p23 = (p2 + p3) * 0.5;
    Vec2 p012 = (p01 + p12) * 0.5, p123 = (p12 + p23) * 0.5;
    Vec2 mid = (p012 + p123) * 0.5;
    flatten_cubic(out, p0, p01, p012, mid, tol, depth + 1);
    flatten_cubic(out, mid, p123, p23, p3, tol, depth + 1);
}

static Drawing from_image(NSVGimage *img, double tol) {
    Drawing d;
    if (!img) throw CamError("svg_invalido", "Não consegui ler o desenho SVG.");
    // O nanosvg devolve os pontos em mm, mas o tamanho da página continua em pixels (96 por polegada).
    const double px_to_mm = 25.4 / 96.0;
    d.doc_w_mm = img->width * px_to_mm;
    d.doc_h_mm = img->height * px_to_mm;
    const double H = d.doc_h_mm;
    for (NSVGshape *s = img->shapes; s; s = s->next) {
        if (!(s->flags & NSVG_FLAGS_VISIBLE)) continue;
        std::string key;
        if (s->stroke.type == NSVG_PAINT_COLOR) key = color_hex(s->stroke.color);
        else if (s->fill.type == NSVG_PAINT_COLOR) key = color_hex(s->fill.color);
        else key = "#000000";
        for (NSVGpath *p = s->paths; p; p = p->next) {
            if (p->npts < 2) continue;
            Path path;
            path.closed = p->closed != 0;
            auto P = [&](int i) { return Vec2{p->pts[i * 2], H - p->pts[i * 2 + 1]}; };
            path.pts.push_back(P(0));
            for (int i = 0; i + 3 < p->npts; i += 3)
                flatten_cubic(path.pts, P(i), P(i + 1), P(i + 2), P(i + 3), tol);
            // Caminho que termina onde começou conta como fechado.
            if (!path.closed && path.pts.size() > 2 && dist(path.pts.front(), path.pts.back()) < 1e-4)
                path.closed = true;
            simplify_inplace(path);
            if (path.empty()) continue;
            d.bounds.add(path);
            d.by_color[key].push_back(std::move(path));
        }
    }
    nsvgDelete(img);
    return d;
}

Drawing load_svg_file(const std::string &path, double tol) {
    NSVGimage *img = nsvgParseFromFile(path.c_str(), "mm", 96.0f);
    if (!img) throw CamError("svg_nao_abriu", "Não consegui abrir o desenho \"" + path + "\".");
    return from_image(img, tol);
}

Drawing load_svg_string(const std::string &svg, double tol) {
    std::vector<char> buf(svg.begin(), svg.end());
    buf.push_back('\0');
    NSVGimage *img = nsvgParse(buf.data(), "mm", 96.0f);
    return from_image(img, tol);
}

} // namespace filuna::cam
