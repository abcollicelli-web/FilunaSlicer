// Filuna CAM - grade de teste de material (potência x velocidade).
// Copyright (C) 2026 Filuna 3D. Licença: AGPL-3.0.
#include "material_test.hpp"

#include <cmath>
#include <cstdio>
#include <sstream>

namespace filuna::cam {

static std::string n2(double v) {
    char b[32];
    std::snprintf(b, sizeof b, "%.3f", v);
    return b;
}

// Segmentos: a(topo) b(dir. cima) c(dir. baixo) d(base) e(esq. baixo) f(esq. cima) g(meio)
std::string seven_segment(const std::string &text, double x, double y_top, double h) {
    static const char *digits[10] = {"abcdef", "bc", "abged", "abgcd", "fgbc", "afgcd", "afgedc", "abc", "abcdefg", "abcdfg"};
    const double w = h * 0.5, gap = h * 0.25;
    std::ostringstream o;
    double cx = x;
    for (char ch : text) {
        if (ch == ' ') { cx += w + gap; continue; }
        if (ch == '%') { // dois pontinhos e uma barra
            o << "M" << n2(cx) << ',' << n2(y_top + h) << "L" << n2(cx + w) << ',' << n2(y_top);
            cx += w + gap;
            continue;
        }
        if (ch < '0' || ch > '9') { cx += w + gap; continue; }
        const double x0 = cx, x1 = cx + w, y0 = y_top, y1 = y_top + h / 2, y2 = y_top + h;
        for (const char *s = digits[ch - '0']; *s; ++s) {
            double ax, ay, bx, by;
            switch (*s) {
            case 'a': ax = x0; ay = y0; bx = x1; by = y0; break;
            case 'b': ax = x1; ay = y0; bx = x1; by = y1; break;
            case 'c': ax = x1; ay = y1; bx = x1; by = y2; break;
            case 'd': ax = x0; ay = y2; bx = x1; by = y2; break;
            case 'e': ax = x0; ay = y1; bx = x0; by = y2; break;
            case 'f': ax = x0; ay = y0; bx = x0; by = y1; break;
            default: ax = x0; ay = y1; bx = x1; by = y1; break;
            }
            o << "M" << n2(ax) << ',' << n2(ay) << "L" << n2(bx) << ',' << n2(by);
        }
        cx += w + gap;
    }
    return o.str();
}

MaterialTestJob make_material_test(const Machine &m, const MaterialTest &t) {
    MaterialTestJob out;
    const int C = std::max(1, t.colunas), R = std::max(1, t.linhas);
    const double cell = t.lado_mm + t.espaco_mm;
    const double label_w = 14, label_h = 6;
    const double W = t.x_mm + label_w + C * cell + 2, H = t.y_mm + R * cell + label_h + 4;
    std::ostringstream svg;
    svg << "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"" << n2(W) << "mm\" height=\"" << n2(H) << "mm\" viewBox=\"0 0 "
        << n2(W) << ' ' << n2(H) << "\">\n";
    json camadas = json::array();
    auto lerp = [](double a, double b, int i, int n) { return n <= 1 ? a : a + (b - a) * i / (n - 1); };
    // Cada quadrado tem uma cor única: cada cor vira uma camada com sua potência e velocidade.
    for (int r = 0; r < R; ++r) {
        for (int c = 0; c < C; ++c) {
            char col[16];
            std::snprintf(col, sizeof col, "#%02x%02x%02x", 16 + c, 16 + r, 200);
            double x = t.x_mm + label_w + c * cell;
            double y = t.y_mm + r * cell; // SVG: y para baixo; linha 0 em cima
            svg << "<rect x=\"" << n2(x) << "\" y=\"" << n2(y) << "\" width=\"" << n2(t.lado_mm) << "\" height=\"" << n2(t.lado_mm)
                << "\" fill=\"" << (t.acao == "corte" ? "none" : col) << "\" stroke=\"" << (t.acao == "corte" ? col : "none") << "\"/>\n";
            json L;
            L["nome"] = "P" + std::to_string(c + 1) + " V" + std::to_string(r + 1);
            L["cor"] = col;
            L["operacao"] = t.acao == "corte" ? "linha" : "preenchimento";
            L["acao"] = t.acao;
            L["potencia_pct"] = std::round(lerp(t.pot_min, t.pot_max, c, C));
            L["velocidade_mm_min"] = std::round(lerp(t.vel_max, t.vel_min, r, R)); // mais rápido em cima
            L["passes"] = 1;
            if (t.acao != "corte") L["intervalo_mm"] = t.intervalo_mm;
            camadas.push_back(L);
        }
    }
    // Números: potência em cima de cada coluna, velocidade (em centenas) à esquerda de cada linha.
    std::ostringstream lab;
    const double th = 3.0;
    for (int c = 0; c < C; ++c) {
        int p = (int)std::round(lerp(t.pot_min, t.pot_max, c, C));
        lab << seven_segment(std::to_string(p), t.x_mm + label_w + c * cell + 1, t.y_mm + R * cell + 1, th);
    }
    for (int r = 0; r < R; ++r) {
        int v = (int)std::round(lerp(t.vel_max, t.vel_min, r, R) / 100.0);
        lab << seven_segment(std::to_string(v), t.x_mm, t.y_mm + r * cell + (t.lado_mm - th) / 2, th);
    }
    svg << "<path d=\"" << lab.str() << "\" fill=\"none\" stroke=\"#000000\"/>\n</svg>\n";
    json L;
    L["nome"] = "números";
    L["cor"] = "#000000";
    L["operacao"] = "linha";
    L["acao"] = "marcar";
    L["potencia_pct"] = t.potencia_texto_pct > 0 ? t.potencia_texto_pct : std::max(m.potencia_min_pct, std::round(t.pot_min));
    L["velocidade_mm_min"] = t.velocidade_texto > 0 ? t.velocidade_texto : std::min(m.vel_max_mm_min, 1500.0);
    camadas.push_back(L);
    out.svg = svg.str();
    out.job = {{"maquina", m.id}, {"camadas", camadas}};
    return out;
}

} // namespace filuna::cam
