// Filuna CAM - operações de geometria. Usa o Clipper2 (licença Boost 1.0), já presente no Filuna.
// Copyright (C) 2026 Filuna 3D. Licença: AGPL-3.0.
#include "shapes.hpp"

#include <algorithm>
#include <map>

#include "clipper2/clipper.h"

namespace filuna::cam {

using namespace Clipper2Lib;

static constexpr int kPrec = 4;          // 0,0001 mm
static constexpr double kArcTol = 0.005; // erro máximo nos cantos arredondados

static PathD to_c(const Path &p) {
    PathD r;
    r.reserve(p.pts.size());
    for (auto &v : p.pts) r.emplace_back(v.x, v.y);
    return r;
}
static PathsD to_c(const Paths &ps) {
    PathsD r;
    for (auto &p : ps)
        if (p.closed && p.pts.size() >= 3) r.push_back(to_c(p));
    return r;
}
static Paths from_c(const PathsD &ps) {
    Paths r;
    for (auto &p : ps) {
        if (p.size() < 3) continue;
        Path q;
        q.closed = true;
        for (auto &v : p) q.pts.emplace_back(v.x, v.y);
        r.push_back(std::move(q));
    }
    return r;
}

Paths offset_closed(const Path &p, double delta) {
    if (!p.closed || p.pts.size() < 3) return {};
    if (delta == 0) return {p};
    PathsD in{to_c(p)};
    // Garante sentido anti-horário para que delta positivo sempre aumente.
    if (Area(in[0]) < 0) std::reverse(in[0].begin(), in[0].end());
    return from_c(InflatePaths(in, delta, JoinType::Round, EndType::Polygon, 2.0, kPrec, kArcTol));
}

Paths union_evenodd(const Paths &closed) {
    return from_c(Union(to_c(closed), FillRule::EvenOdd, kPrec));
}

Paths offset_region(const Paths &region, double delta) {
    PathsD u = Union(to_c(region), FillRule::EvenOdd, kPrec);
    if (delta == 0) return from_c(u);
    return from_c(InflatePaths(u, delta, JoinType::Round, EndType::Polygon, 2.0, kPrec, kArcTol));
}

double region_area(const Paths &region) {
    PathsD u = Union(to_c(region), FillRule::EvenOdd, kPrec);
    return std::abs(Area(u));
}

std::vector<std::vector<int>> children_of(const Paths &closed) {
    const int n = (int)closed.size();
    std::vector<BBox> bb(n);
    std::vector<double> area(n);
    for (int i = 0; i < n; ++i) {
        bb[i] = bbox_of(closed[i]);
        area[i] = std::abs(closed[i].signed_area());
    }
    std::vector<std::vector<int>> ch(n);
    for (int i = 0; i < n; ++i) {
        if (!closed[i].closed) continue;
        for (int j = 0; j < n; ++j) {
            if (i == j || area[j] >= area[i] || closed[j].pts.empty()) continue;
            if (!bb[i].contains(bb[j])) continue;
            // Usa o ponto médio do primeiro trecho, que fica longe dos cantos compartilhados.
            const auto &q = closed[j].pts;
            Vec2 probe = q.size() > 1 ? (q[0] + q[1]) * 0.5 : q[0];
            if (point_in_polygon(probe, closed[i])) ch[i].push_back(j);
        }
    }
    return ch;
}

std::vector<int> nesting_depth(const Paths &closed) {
    auto ch = children_of(closed);
    std::vector<int> depth(closed.size(), 0);
    for (auto &c : ch)
        for (int j : c) depth[j]++;
    return depth;
}

std::vector<ScanLine> hatch(const Paths &region_in, double angle_deg, double interval) {
    std::vector<ScanLine> out;
    if (interval <= 0) return out;
    Paths region = union_evenodd(region_in);
    if (region.empty()) return out;
    const double a = angle_deg * M_PI / 180.0, c = std::cos(a), s = std::sin(a);
    // Gira a região em -ângulo para varrer na horizontal, depois volta.
    auto rot = [&](const Vec2 &v) { return Vec2{v.x * c + v.y * s, -v.x * s + v.y * c}; };
    auto unrot = [&](const Vec2 &v) { return Vec2{v.x * c - v.y * s, v.x * s + v.y * c}; };
    std::vector<std::pair<Vec2, Vec2>> edges;
    BBox b;
    for (auto &p : region) {
        for (size_t i = 0, n = p.pts.size(); i < n; ++i) {
            Vec2 p0 = rot(p.pts[i]), p1 = rot(p.pts[(i + 1) % n]);
            edges.emplace_back(p0, p1);
            b.add(p0);
            b.add(p1);
        }
    }
    // Linhas centradas no intervalo, para a primeira e a última ficarem por dentro.
    const double y0 = std::floor(b.miny / interval) * interval + interval * 0.5;
    int row = 0;
    std::vector<double> xs;
    for (double y = y0; y < b.maxy; y += interval, ++row) {
        xs.clear();
        for (auto &[p0, p1] : edges) {
            if ((p0.y > y) == (p1.y > y)) continue;
            double t = (y - p0.y) / (p1.y - p0.y);
            xs.push_back(p0.x + t * (p1.x - p0.x));
        }
        std::sort(xs.begin(), xs.end());
        for (size_t k = 0; k + 1 < xs.size(); k += 2) {
            if (xs[k + 1] - xs[k] < 1e-6) continue;
            out.push_back({unrot({xs[k], y}), unrot({xs[k + 1], y}), row});
        }
    }
    return out;
}

Vec2 point_at(const Path &p, double s) {
    const auto &v = p.pts;
    const size_t n = v.size();
    const size_t segs = p.closed ? n : n - 1;
    double acc = 0;
    for (size_t i = 0; i < segs; ++i) {
        const Vec2 &a = v[i], &b = v[(i + 1) % n];
        double l = dist(a, b);
        if (acc + l >= s && l > 0) return a + (b - a) * ((s - acc) / l);
        acc += l;
    }
    return p.closed ? v.front() : v.back();
}

std::vector<double> tab_positions(const Path &p, int n, double gap) {
    std::vector<double> r;
    const double L = p.length();
    if (n <= 0 || L <= n * gap * 3) return r;
    // Escolhe, para cada aba, o trecho reto mais longo perto da posição ideal (evita cantos).
    struct Seg { double s0, len; };
    std::vector<Seg> segs;
    double acc = 0;
    for (size_t i = 0, m = p.pts.size(); i < m; ++i) {
        double l = dist(p.pts[i], p.pts[(i + 1) % m]);
        segs.push_back({acc, l});
        acc += l;
    }
    for (int k = 0; k < n; ++k) {
        double ideal = (k + 0.5) * L / n;
        double best = ideal, best_score = -1;
        for (auto &sg : segs) {
            if (sg.len < gap * 2) continue;
            double mid = sg.s0 + sg.len * 0.5;
            double d = std::abs(mid - ideal);
            d = std::min(d, L - d);
            if (d > L / n * 0.5) continue; // longe demais da posição ideal
            double score = sg.len / (1.0 + d);
            if (score > best_score) { best_score = score; best = mid; }
        }
        r.push_back(best);
    }
    std::sort(r.begin(), r.end());
    return r;
}

Paths split_with_tabs(const Path &p, int n, double gap) {
    auto centers = tab_positions(p, n, gap);
    if (centers.empty()) return {p};
    const double L = p.length();
    // Intervalos de corte: do fim de uma aba ao começo da próxima.
    Paths out;
    const size_t m = p.pts.size();
    std::vector<double> cum(m + 1, 0);
    for (size_t i = 0; i < m; ++i) cum[i + 1] = cum[i] + dist(p.pts[i], p.pts[(i + 1) % m]);
    for (size_t k = 0; k < centers.size(); ++k) {
        double s0 = centers[k] + gap * 0.5;
        double s1 = centers[(k + 1) % centers.size()] - gap * 0.5;
        if (k + 1 == centers.size()) s1 += L;
        if (s1 <= s0) continue;
        Path piece;
        piece.closed = false;
        piece.pts.push_back(point_at(p, std::fmod(s0, L)));
        // Vértices entre s0 e s1 (dando a volta se precisar).
        for (int lap = 0; lap < 2; ++lap)
            for (size_t i = 1; i <= m; ++i) {
                double s = cum[i] + lap * L;
                if (s > s0 && s < s1) piece.pts.push_back(p.pts[i % m]);
            }
        piece.pts.push_back(point_at(p, std::fmod(s1, L)));
        simplify_inplace(piece);
        if (!piece.empty()) out.push_back(std::move(piece));
    }
    return out;
}

} // namespace filuna::cam
