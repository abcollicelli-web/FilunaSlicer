#include "libslic3r/CAD/CadMundo.hpp"

#include "libslic3r/AABBTreeIndirect.hpp"

#include <tbb/blocked_range.h>
#include <tbb/parallel_for.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <map>
#include <memory>

namespace Slic3r { namespace CadMundo {

namespace {

constexpr double kG = 9.80665;

void massa_da_malha(const indexed_triangle_set& its, double& volume, Vec3d& centro)
{
    volume = 0;
    centro = Vec3d::Zero();
    const Vec3d o = its.vertices.front().cast<double>();   // close to the part: no loss far from the origin
    for (const Vec3i32& t : its.indices) {
        const Vec3d a = its.vertices[size_t(t[0])].cast<double>() - o, b = its.vertices[size_t(t[1])].cast<double>() - o, c = its.vertices[size_t(t[2])].cast<double>() - o;
        const double v = a.dot(b.cross(c)) / 6;
        volume += v;
        centro += v * (a + b + c) / 4;
    }
    if (std::abs(volume) > 1e-9) centro = centro / volume + o;
    volume = std::abs(volume);
}

double cruz(const Vec2d& a, const Vec2d& b) { return a.x() * b.y() - a.y() * b.x(); }

// Convex hull, counter-clockwise, without repeated or collinear points; `id` tells which input each corner is.
std::vector<int> casco(const std::vector<Vec2d>& p)
{
    std::vector<int> o(p.size());
    for (size_t i = 0; i < o.size(); ++i) o[i] = int(i);
    std::sort(o.begin(), o.end(), [&](int a, int b) { return p[size_t(a)].x() != p[size_t(b)].x() ? p[size_t(a)].x() < p[size_t(b)].x() : p[size_t(a)].y() < p[size_t(b)].y(); });
    std::vector<int> h;
    for (int volta = 0; volta < 2; ++volta) {
        const size_t base = h.size();
        for (int i : o) {
            while (h.size() >= base + 2 && cruz(p[size_t(h.back())] - p[size_t(h[h.size() - 2])], p[size_t(i)] - p[size_t(h.back())]) <= 1e-9) h.pop_back();
            h.push_back(i);
        }
        h.pop_back();
        std::reverse(o.begin(), o.end());
    }
    return h;
}

// Signed distance from `q` to the closest side of a counter-clockwise polygon (> 0 inside), and which side.
double folga_ate_a_borda(const std::vector<Vec2d>& poli, const Vec2d& q, size_t& lado)
{
    double melhor = 1e300;
    for (size_t i = 0; i < poli.size(); ++i) {
        const Vec2d a = poli[i], e = poli[(i + 1) % poli.size()] - a;
        const double l = e.norm();
        if (l < 1e-9) continue;
        const double d = cruz(e, q - a) / l;
        if (d < melhor) { melhor = d; lado = i; }
    }
    return melhor;
}

double area_de(const std::vector<Vec2d>& p)
{
    double a = 0;
    for (size_t i = 0; i < p.size(); ++i) a += cruz(p[i], p[(i + 1) % p.size()]);
    return a / 2;
}

struct Lado { Vec3d n; double d; std::vector<int> cantos; std::vector<Vec2d> poli; double folga; size_t fraco; Vec3d u, v; };

// The flat sides of the convex hull, seen from the centre of mass.
std::vector<Lado> lados_do_casco(const indexed_triangle_set& hull, const Vec3d& cm)
{
    std::vector<Lado> out;
    for (const Vec3i32& t : hull.indices) {
        const Vec3d a = hull.vertices[size_t(t[0])].cast<double>() - cm, b = hull.vertices[size_t(t[1])].cast<double>() - cm, c = hull.vertices[size_t(t[2])].cast<double>() - cm;
        Vec3d       n = (b - a).cross(c - a);
        if (n.norm() < 1e-9) continue;
        n.normalize();
        double d = n.dot(a);
        if (d < 0) { n = -n; d = -d; }
        auto it = std::find_if(out.begin(), out.end(), [&](const Lado& l) { return l.n.dot(n) > 0.99995 && std::abs(l.d - d) < 0.02 + 1e-3 * d; });
        if (it == out.end()) { out.push_back({n, d, {}, {}, 0, 0, Vec3d::Zero(), Vec3d::Zero()}); it = out.end() - 1; }
        for (int k = 0; k < 3; ++k) if (std::find(it->cantos.begin(), it->cantos.end(), t[k]) == it->cantos.end()) it->cantos.push_back(t[k]);
    }
    for (Lado& l : out) {
        l.u = l.n.cross(std::abs(l.n.z()) < 0.9 ? Vec3d(Vec3d::UnitZ()) : Vec3d(Vec3d::UnitX())).normalized();
        l.v = l.n.cross(l.u);
        std::vector<Vec2d> q;
        for (int i : l.cantos) { const Vec3d p = hull.vertices[size_t(i)].cast<double>() - cm; q.emplace_back(p.dot(l.u), p.dot(l.v)); }
        std::vector<int> ordem;
        for (int i : casco(q)) { l.poli.push_back(q[size_t(i)]); ordem.push_back(l.cantos[size_t(i)]); }
        l.cantos = ordem;
        l.folga  = l.poli.size() < 3 ? -1e300 : folga_ate_a_borda(l.poli, Vec2d::Zero(), l.fraco);
    }
    out.erase(std::remove_if(out.begin(), out.end(), [](const Lado& l) { return l.poli.size() < 3; }), out.end());
    return out;
}

} // namespace

Equilibrio equilibrio(const indexed_triangle_set& corpo, double densidade, double massa_g, double carga_g, const Vec3d& carga_em)
{
    Equilibrio r;
    if (corpo.indices.empty()) { r.erro = "corpo vazio"; return r; }
    if (!(densidade > 0) || massa_g < 0 || carga_g < 0) { r.erro = "massa inválida"; return r; }
    double volume = 0;
    Vec3d  cm;
    massa_da_malha(corpo, volume, cm);
    if (volume < 1e-3) { r.erro = "o corpo não é um sólido fechado"; return r; }
    const double massa = massa_g > 0 ? massa_g : volume / 1000 * densidade;
    r.massa_g = massa + carga_g;
    r.centro  = (cm * massa + carga_em * carga_g) / r.massa_g;

    // --- as it stands now
    float z0 = corpo.vertices.front().z(), z1 = z0;
    for (const stl_vertex& p : corpo.vertices) { z0 = std::min(z0, p.z()); z1 = std::max(z1, p.z()); }
    r.altura_mm = z1 - z0;
    std::vector<Vec2d> pes;
    for (const stl_vertex& p : corpo.vertices) if (p.z() < z0 + 0.05f) pes.emplace_back(p.x(), p.y());
    std::vector<Vec2d> poli;
    if (pes.size() >= 3) for (int i : casco(pes)) poli.push_back(pes[size_t(i)]);
    if (poli.size() >= 3 && area_de(poli) > 0.01) {
        size_t       lado = 0;
        const double f = folga_ate_a_borda(poli, r.centro.head<2>(), lado), h = std::max(r.centro.z() - z0, 1e-6);
        const Vec2d  e = (poli[(lado + 1) % poli.size()] - poli[lado]).normalized();
        r.lado_fraco    = Vec3d(e.y(), -e.x(), 0);              // out of a counter-clockwise polygon
        r.em_pe         = f > 0;
        r.inclina_graus = std::atan2(f, h) * 180 / M_PI;
        r.empurrao_n    = f > 0 ? r.massa_g / 1000 * kG * f / std::max(r.altura_mm, 1e-6) : 0;
    }

    // --- where it can come to rest: set down in any attitude, it rolls over the nearest edge until it holds
    const std::vector<Lado> lados = lados_do_casco(its_convex_hull(corpo), cm);
    if (lados.empty()) { r.erro = "não foi possível achar os lados de apoio"; return r; }
    std::map<std::pair<int, int>, std::vector<int>> vizinhos;
    for (size_t i = 0; i < lados.size(); ++i)
        for (size_t k = 0; k < lados[i].cantos.size(); ++k) {
            const int a = lados[i].cantos[k], b = lados[i].cantos[(k + 1) % lados[i].cantos.size()];
            vizinhos[{std::min(a, b), std::max(a, b)}].push_back(int(i));
        }
    std::vector<int> destino(lados.size(), -1);
    for (size_t i = 0; i < lados.size(); ++i) {
        int s = int(i);
        for (size_t passo = 0; passo <= lados.size(); ++passo) {
            const Lado& l = lados[size_t(s)];
            if (l.folga > 0) break;
            const int a = l.cantos[l.fraco], b = l.cantos[(l.fraco + 1) % l.cantos.size()];
            int prox = -1;
            for (int j : vizinhos[{std::min(a, b), std::max(a, b)}]) if (j != s && lados[size_t(j)].d < l.d) prox = j;
            if (prox < 0) {   // corners merged on a round side: the lowest side that shares a corner
                for (size_t j = 0; j < lados.size(); ++j)
                    if (lados[j].d < l.d - 1e-9 && (prox < 0 || lados[j].d < lados[size_t(prox)].d) &&
                        (std::find(lados[j].cantos.begin(), lados[j].cantos.end(), a) != lados[j].cantos.end() || std::find(lados[j].cantos.begin(), lados[j].cantos.end(), b) != lados[j].cantos.end()))
                        prox = int(j);
            }
            if (prox < 0) break;
            s = prox;
        }
        destino[i] = s;
    }
    std::vector<double> cai(lados.size(), 0.0);
    const int           N = 4000;
    for (int i = 0; i < N; ++i) {
        const double z = 1 - (2 * i + 1.0) / N, fi = i * M_PI * (3 - std::sqrt(5.0)), rr = std::sqrt(1 - z * z);
        const Vec3d  d(rr * std::cos(fi), rr * std::sin(fi), z);
        size_t       melhor = 0;
        double       v      = -1;
        for (size_t j = 0; j < lados.size(); ++j) { const double x = d.dot(lados[j].n) / std::max(lados[j].d, 1e-9); if (x > v) { v = x; melhor = j; } }
        cai[size_t(destino[melhor])] += 1.0 / N;
    }
    for (size_t j = 0; j < lados.size(); ++j)
        if (cai[j] > 0 && lados[j].folga > 0)
            r.pousos.push_back({lados[j].n, cai[j], lados[j].d, area_de(lados[j].poli), std::atan2(lados[j].folga, lados[j].d) * 180 / M_PI});
    std::sort(r.pousos.begin(), r.pousos.end(), [](const Pouso& a, const Pouso& b) { return a.chance > b.chance; });
    r.ok = true;
    return r;
}

std::vector<Transform3d> poses_em(size_t n, const std::vector<Mexe>& m, double t)
{
    // The joint that carries more bodies comes first: the ones standing on it move along.
    std::vector<size_t> ordem(m.size());
    for (size_t i = 0; i < ordem.size(); ++i) ordem[i] = i;
    std::stable_sort(ordem.begin(), ordem.end(), [&](size_t a, size_t b) { return m[a].corpos.size() > m[b].corpos.size(); });
    std::vector<Transform3d> out(n, Transform3d::Identity());
    for (size_t i : ordem) {
        const Vec3d eixo = m[i].eixo.normalized();
        Transform3d x    = Transform3d::Identity();
        x.translate(m[i].origem + eixo * (m[i].curso * t));
        x.rotate(Eigen::AngleAxisd(m[i].giro * t * M_PI / 180, eixo));
        x.translate(-m[i].origem);
        for (int b : m[i].corpos) if (b >= 0 && size_t(b) < n) out[size_t(b)] = out[size_t(b)] * x;
    }
    return out;
}

Movimento testar_movimento(const std::vector<indexed_triangle_set>& corpos, const std::vector<Mexe>& m, int passos, double tolerancia, double tempo_s)
{
    Movimento r;
    if (corpos.size() < 2) { r.erro = "precisa de duas peças ou mais"; return r; }
    if (m.empty()) { r.erro = "diga pelo menos um movimento"; return r; }
    for (const Mexe& x : m) {
        if (x.eixo.norm() < 1e-9 || !x.eixo.allFinite() || !x.origem.allFinite()) { r.erro = "eixo inválido"; return r; }
        if (x.corpos.empty()) { r.erro = "movimento sem corpo"; return r; }
    }
    passos = std::clamp(passos, 1, 720);
    const auto inicio = std::chrono::steady_clock::now();
    auto       passou = [&] { return std::chrono::duration<double>(std::chrono::steady_clock::now() - inicio).count(); };

    using Arvore = AABBTreeIndirect::Tree3f;
    struct Corpo { Arvore arvore; std::vector<Vec3d> pontos; BoundingBoxf3 caixa; };
    std::vector<Corpo> cs(corpos.size());
    tbb::parallel_for(size_t(0), corpos.size(), [&](size_t i) {
        const indexed_triangle_set& its = corpos[i];
        if (its.indices.empty()) return;
        Corpo& c = cs[i];
        c.arvore = AABBTreeIndirect::build_aabb_tree_over_indexed_triangle_set(its.vertices, its.indices);
        double area = 0;
        for (const stl_vertex& p : its.vertices) { c.caixa.merge(p.cast<double>()); c.pontos.push_back(p.cast<double>()); }
        for (const Vec3i32& t : its.indices)
            area += (its.vertices[size_t(t[1])] - its.vertices[size_t(t[0])]).cross(its.vertices[size_t(t[2])] - its.vertices[size_t(t[0])]).norm() / 2;
        const double passo = std::max(std::sqrt(area / 12000), 0.1);     // about 12 thousand points spread over the skin
        for (const Vec3i32& t : its.indices) {
            const Vec3d a = its.vertices[size_t(t[0])].cast<double>(), e1 = its.vertices[size_t(t[1])].cast<double>() - a, e2 = its.vertices[size_t(t[2])].cast<double>() - a;
            const int   k = std::clamp(int(std::ceil(std::max({e1.norm(), e2.norm(), (e2 - e1).norm()}) / passo)), 1, 300);
            // Long thin triangles would get far too many: keep to the ones their area deserves.
            const int   salto = std::max(1, int((k * k / 2.0) / (e1.cross(e2).norm() / 2 / (passo * passo) * 4 + 3 * k)));
            int         conta = 0;
            for (int u = 0; u <= k; ++u)
                for (int v = 0; u + v <= k; ++v)
                    if (conta++ % salto == 0) c.pontos.push_back(a + e1 * (double(u) / k) + e2 * (double(v) / k));
        }
    });

    // How deep the skin of `a` goes into `b`; `ab` takes a's coordinates to b's.
    auto fundo = [&](size_t a, size_t b, const Transform3d& ab, Vec3d& onde) {
        const Corpo&                B   = cs[b];
        const indexed_triangle_set& its = corpos[b];
        const Vec3d                 mn = B.caixa.min + Vec3d::Constant(tolerancia), mx = B.caixa.max - Vec3d::Constant(tolerancia);
        const std::vector<Vec3d>&   ps = cs[a].pontos;
        std::vector<std::pair<double, size_t>> acha(size_t((ps.size() + 255) / 256), {0.0, 0});
        tbb::parallel_for(size_t(0), acha.size(), [&](size_t bloco) {
            std::vector<igl::Hit<float>> hits;
            for (size_t i = bloco * 256; i < std::min(ps.size(), (bloco + 1) * 256); ++i) {
                const Vec3d p = ab * ps[i];
                if ((p.array() < mn.array()).any() || (p.array() > mx.array()).any()) continue;
                size_t tri = 0;
                Vec3d  perto;
                const double d = std::sqrt(std::max(0.0, AABBTreeIndirect::squared_distance_to_indexed_triangle_set(its.vertices, its.indices, B.arvore, p, tri, perto)));
                if (d <= tolerancia || d <= acha[bloco].first) continue;
                // Inside or outside: two skew rays have to agree, so one that grazes an edge does not decide alone.
                int votos = 0;
                for (const Vec3d& dir : {Vec3d(0.5773, 0.2113, 0.7887), Vec3d(-0.3317, 0.8713, -0.3617)}) {
                    AABBTreeIndirect::intersect_ray_all_hits(its.vertices, its.indices, B.arvore, p, dir, hits);
                    int    n = 0;
                    float  antes = -1;
                    for (const auto& h : hits) if (h.t > 0 && h.t - antes > 1e-5f) { ++n; antes = h.t; }
                    votos += n % 2;
                }
                if (votos == 2) acha[bloco] = {d, i};
            }
        });
        const auto m2 = std::max_element(acha.begin(), acha.end(), [](const auto& x, const auto& y) { return x.first < y.first; });
        if (m2 == acha.end() || m2->first <= 0) return 0.0;
        onde = ps[m2->second];
        return m2->first;
    };

    std::vector<std::vector<char>> visto(corpos.size(), std::vector<char>(corpos.size(), 0));
    for (int s = 0; s <= passos; ++s) {
        const double                   t  = double(s) / passos;
        const std::vector<Transform3d> xf = poses_em(corpos.size(), m, t);
        for (size_t a = 0; a < corpos.size(); ++a)
            for (size_t b = a + 1; b < corpos.size(); ++b) {
                if (visto[a][b] || corpos[a].indices.empty() || corpos[b].indices.empty()) continue;
                const Transform3d ab = xf[b].inverse() * xf[a];
                if (s > 0 && ab.isApprox(Transform3d::Identity(), 1e-9)) continue;     // they move together
                const BoundingBoxf3 ca = cs[a].caixa.transformed(ab);
                if ((ca.min.array() > cs[b].caixa.max.array()).any() || (ca.max.array() < cs[b].caixa.min.array()).any()) continue;
                if (passou() > tempo_s) { r.completo = false; break; }
                Vec3d        o1 = Vec3d::Zero(), o2 = Vec3d::Zero();
                const double f1 = fundo(a, b, ab, o1), f2 = fundo(b, a, ab.inverse(), o2);
                if (std::max(f1, f2) <= tolerancia) continue;
                visto[a][b] = 1;
                r.batidas.push_back({int(a), int(b), t, std::max(f1, f2), f1 >= f2 ? Vec3d(xf[a] * o1) : Vec3d(xf[b] * o2)});
            }
        if (!r.completo) break;
        r.passos = s + 1;
    }
    r.ok = true;
    return r;
}

}} // namespace Slic3r::CadMundo
