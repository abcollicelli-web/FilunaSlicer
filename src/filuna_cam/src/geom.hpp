// Filuna CAM - motor de laser e CNC da Filuna 3D
// Copyright (C) 2026 Filuna 3D. Licença: AGPL-3.0 (a mesma do Filuna Slicer).
#pragma once

#include <algorithm>
#include <cmath>
#include <limits>
#include <string>
#include <vector>

namespace filuna::cam {

struct Vec2 {
    double x = 0, y = 0;
    Vec2() = default;
    Vec2(double x_, double y_) : x(x_), y(y_) {}
    Vec2 operator+(const Vec2 &o) const { return {x + o.x, y + o.y}; }
    Vec2 operator-(const Vec2 &o) const { return {x - o.x, y - o.y}; }
    Vec2 operator*(double s) const { return {x * s, y * s}; }
    bool operator==(const Vec2 &o) const { return x == o.x && y == o.y; }
};

inline double dot(const Vec2 &a, const Vec2 &b) { return a.x * b.x + a.y * b.y; }
inline double cross(const Vec2 &a, const Vec2 &b) { return a.x * b.y - a.y * b.x; }
inline double length(const Vec2 &a) { return std::sqrt(dot(a, a)); }
inline double dist(const Vec2 &a, const Vec2 &b) { return length(a - b); }

// Uma linha aberta ou fechada, em milímetros, no sistema da máquina (Y para cima).
struct Path {
    std::vector<Vec2> pts;
    bool closed = false;

    bool empty() const { return pts.size() < 2; }
    double length() const {
        double l = 0;
        for (size_t i = 1; i < pts.size(); ++i) l += dist(pts[i - 1], pts[i]);
        if (closed && pts.size() > 2) l += dist(pts.back(), pts.front());
        return l;
    }
    // Área com sinal (positiva = anti-horária). Só faz sentido em caminho fechado.
    double signed_area() const {
        double a = 0;
        for (size_t i = 0, n = pts.size(); i < n; ++i) a += cross(pts[i], pts[(i + 1) % n]);
        return a * 0.5;
    }
};

using Paths = std::vector<Path>;

struct BBox {
    double minx = std::numeric_limits<double>::max(), miny = std::numeric_limits<double>::max();
    double maxx = std::numeric_limits<double>::lowest(), maxy = std::numeric_limits<double>::lowest();
    bool valid() const { return minx <= maxx && miny <= maxy; }
    void add(const Vec2 &p) {
        minx = std::min(minx, p.x); miny = std::min(miny, p.y);
        maxx = std::max(maxx, p.x); maxy = std::max(maxy, p.y);
    }
    void add(const Path &p) { for (auto &v : p.pts) add(v); }
    void add(const Paths &ps) { for (auto &p : ps) add(p); }
    void add(const BBox &b) { if (b.valid()) { add(Vec2{b.minx, b.miny}); add(Vec2{b.maxx, b.maxy}); } }
    double width() const { return valid() ? maxx - minx : 0; }
    double height() const { return valid() ? maxy - miny : 0; }
    bool contains(const BBox &o) const {
        return valid() && o.valid() && o.minx >= minx && o.maxx <= maxx && o.miny >= miny && o.maxy <= maxy;
    }
};

inline BBox bbox_of(const Path &p) { BBox b; b.add(p); return b; }
inline BBox bbox_of(const Paths &p) { BBox b; b.add(p); return b; }

// Ponto dentro de polígono (regra par-ímpar).
inline bool point_in_polygon(const Vec2 &pt, const Path &poly) {
    bool in = false;
    const auto &v = poly.pts;
    for (size_t i = 0, j = v.size() - 1; i < v.size(); j = i++) {
        if (((v[i].y > pt.y) != (v[j].y > pt.y)) &&
            (pt.x < (v[j].x - v[i].x) * (pt.y - v[i].y) / (v[j].y - v[i].y) + v[i].x))
            in = !in;
    }
    return in;
}

// Remove pontos repetidos e colineares quase perfeitos.
inline void simplify_inplace(Path &p, double eps = 1e-6) {
    if (p.pts.size() < 3) return;
    std::vector<Vec2> out;
    out.reserve(p.pts.size());
    for (auto &v : p.pts)
        if (out.empty() || dist(out.back(), v) > eps) out.push_back(v);
    if (p.closed && out.size() > 1 && dist(out.front(), out.back()) <= eps) out.pop_back();
    p.pts.swap(out);
}

// Gira o ponto de partida de um caminho fechado para o índice i.
inline void rotate_start(Path &p, size_t i) {
    if (!p.closed || i == 0 || i >= p.pts.size()) return;
    std::rotate(p.pts.begin(), p.pts.begin() + (long)i, p.pts.end());
}

inline void reverse(Path &p) { std::reverse(p.pts.begin(), p.pts.end()); }

} // namespace filuna::cam
