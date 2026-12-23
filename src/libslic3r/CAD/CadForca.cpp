#include "libslic3r/CAD/CadForca.hpp"

#include <BRepBuilderAPI_Copy.hxx>
#include <BRepBndLib.hxx>
#include <BRepGProp.hxx>
#include <BRepMesh_IncrementalMesh.hxx>
#include <BRep_Tool.hxx>
#include <Bnd_Box.hxx>
#include <GProp_GProps.hxx>
#include <Poly_Triangulation.hxx>
#include <Standard_Failure.hxx>
#include <TopExp_Explorer.hxx>
#include <TopLoc_Location.hxx>
#include <TopoDS.hxx>

#include <Eigen/Dense>
#include <tbb/blocked_range.h>
#include <tbb/parallel_for.h>
#include <tbb/parallel_reduce.h>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <memory>
#include <unordered_map>

namespace Slic3r { namespace CadForca {

// Typical data-sheet values of the solid printed material, rounded down: the same table the server's analysis uses.
const std::vector<Material>& materiais()
{
    static const std::vector<Material> t = {
        {"pla", "PLA", 3500, 0.35, 40, 20, true, 1.24, 55, 0.15},
        {"petg", "PETG", 2000, 0.38, 35, 17.5, true, 1.27, 70, 0.20},
        {"abs", "ABS", 2000, 0.35, 30, 15, true, 1.04, 90, 0.17},
        {"asa", "ASA", 2000, 0.35, 30, 15, true, 1.07, 90, 0.17},
        {"nylon", "Nylon (PA)", 1500, 0.39, 40, 20, true, 1.13, 75, 0.25},
        {"pc", "Policarbonato (PC)", 2200, 0.37, 50, 25, true, 1.20, 110, 0.20},
        {"tpu", "TPU 95A (borracha)", 60, 0.45, 15, 7.5, true, 1.21, 60, 0.20},
    };
    return t;
}

const Material& material_de(const std::string& nome, bool* achou)
{
    std::string n;
    for (char c : nome) n += char(std::tolower(static_cast<unsigned char>(c)));
    if (n.rfind("pa", 0) == 0) n = "nylon";
    for (const Material& m : materiais())
        if (n.rfind(m.id, 0) == 0) { if (achou) *achou = true; return m; }
    if (achou) *achou = false;
    return materiais().front();
}

namespace {

const std::array<const char*, 6> kLados{{"esquerda", "direita", "frente", "tras", "base", "topo"}};   // axis * 2 + side

int lado_indice(const std::string& l)
{
    for (int i = 0; i < 6; ++i)
        if (l == kLados[size_t(i)]) return i;
    return -1;
}

using M24  = Eigen::Matrix<double, 24, 24>;
using M6   = Eigen::Matrix<double, 6, 6>;
using S624 = Eigen::Matrix<double, 6, 24>;

// Corner i of the brick: x = i & 1, y = (i >> 1) & 1, z = (i >> 2) & 1.
struct Elemento {
    M24                 K;
    std::array<S624, 8> S;     // displacements -> stress at each corner (xx, yy, zz, xy, yz, zx)
};

Elemento elemento(const Vec3d& h, double E, double nu)
{
    M6 D = M6::Zero();
    const double l = E * nu / ((1 + nu) * (1 - 2 * nu)), g = E / (2 * (1 + nu));
    for (int i = 0; i < 3; ++i) {
        for (int j = 0; j < 3; ++j) D(i, j) = l;
        D(i, i) += 2 * g;
        D(i + 3, i + 3) = g;
    }
    auto deforma = [](const Eigen::Vector3d& d) {   // strain of a shape function with gradient d, for ux, uy, uz
        Eigen::Matrix<double, 6, 3> b;
        b << d.x(), 0, 0, 0, d.y(), 0, 0, 0, d.z(), d.y(), d.x(), 0, 0, d.z(), d.y(), d.z(), 0, d.x();
        return b;
    };
    auto B = [&](double x, double y, double z) {
        S624 b;
        for (int i = 0; i < 8; ++i) {
            const double sx = i & 1 ? 1 : -1, sy = i & 2 ? 1 : -1, sz = i & 4 ? 1 : -1;
            const Eigen::Vector3d d(sx * (1 + sy * y) * (1 + sz * z) / 8 * 2 / h.x(), sy * (1 + sx * x) * (1 + sz * z) / 8 * 2 / h.y(),
                                    sz * (1 + sx * x) * (1 + sy * y) / 8 * 2 / h.z());
            b.block<6, 3>(0, 3 * i) = deforma(d);
        }
        return b;
    };
    using M69 = Eigen::Matrix<double, 6, 9>;
    auto G = [&](double x, double y, double z) {    // incompatible modes 1 - x^2, 1 - y^2, 1 - z^2
        M69 b;
        b.block<6, 3>(0, 0) = deforma(Eigen::Vector3d(-2 * x * 2 / h.x(), 0, 0));
        b.block<6, 3>(0, 3) = deforma(Eigen::Vector3d(0, -2 * y * 2 / h.y(), 0));
        b.block<6, 3>(0, 6) = deforma(Eigen::Vector3d(0, 0, -2 * z * 2 / h.z()));
        return b;
    };
    M24                          Kuu = M24::Zero();
    Eigen::Matrix<double, 9, 9>  Kaa = Eigen::Matrix<double, 9, 9>::Zero();
    Eigen::Matrix<double, 9, 24> Kau = Eigen::Matrix<double, 9, 24>::Zero();
    const double p = 1 / std::sqrt(3.0), dv = h.x() * h.y() * h.z() / 8;
    for (int q = 0; q < 8; ++q) {
        const double x = q & 1 ? p : -p, y = q & 2 ? p : -p, z = q & 4 ? p : -p;
        const S624 b  = B(x, y, z);
        const M69  gg = G(x, y, z);
        Kuu += b.transpose() * D * b * dv;
        Kaa += gg.transpose() * D * gg * dv;
        Kau += gg.transpose() * D * b * dv;
    }
    const Eigen::Matrix<double, 9, 24> A = -Kaa.ldlt().solve(Kau);
    Elemento e;
    e.K = Kuu + Kau.transpose() * A;
    e.K = (0.5 * (e.K + e.K.transpose())).eval();
    for (int i = 0; i < 8; ++i) {
        const double x = i & 1 ? 1 : -1, y = i & 2 ? 1 : -1, z = i & 4 ? 1 : -1;
        e.S[size_t(i)] = D * (B(x, y, z) + G(x, y, z) * A);
    }
    return e;
}

struct Tri { std::array<Vec3d, 3> v; int face; };

std::vector<Tri> triangular(const TopoDS_Shape& corpo, double flecha)
{
    // A copy: meshing writes the triangles into the shape, and this one belongs to the open document.
    const TopoDS_Shape s = BRepBuilderAPI_Copy(corpo, true, false).Shape();
    BRepMesh_IncrementalMesh(s, flecha, false, 0.35, true);
    std::vector<Tri> out;
    int              face = 0;
    for (TopExp_Explorer ex(s, TopAbs_FACE); ex.More(); ex.Next(), ++face) {
        const TopoDS_Face          f = TopoDS::Face(ex.Current());
        TopLoc_Location            loc;
        Handle(Poly_Triangulation) t = BRep_Tool::Triangulation(f, loc);
        if (t.IsNull()) continue;
        for (int i = 1; i <= t->NbTriangles(); ++i) {
            int a = 0, b = 0, c = 0;
            t->Triangle(i).Get(a, b, c);
            if (f.Orientation() == TopAbs_REVERSED) std::swap(b, c);
            auto p = [&](int k) { const gp_Pnt q = t->Node(k).Transformed(loc.Transformation()); return Vec3d(q.X(), q.Y(), q.Z()); };
            out.push_back({{{p(a), p(b), p(c)}}, face});
        }
    }
    return out;
}

struct Grade {
    std::array<int, 3>   n{{0, 0, 0}};
    Vec3d                o{Vec3d::Zero()}, h{Vec3d::Ones()};
    std::vector<int32_t> cel;       // element number, or -1
    size_t idx(int i, int j, int k) const { return (size_t(k) * size_t(n[1]) + size_t(j)) * size_t(n[0]) + size_t(i); }
    int    em(int i, int j, int k) const
    {
        return i < 0 || j < 0 || k < 0 || i >= n[0] || j >= n[1] || k >= n[2] ? -1 : cel[idx(i, j, k)];
    }
};

// Fill the grid: along each vertical column the surface crossings pair into inside stretches.
bool preencher(Grade& g, const std::vector<Tri>& tris, int& cheios)
{
    for (int tentativa = 0; tentativa < 4; ++tentativa) {
        // Off-centre by a hair, so that no column runs along an edge shared by two triangles.
        const double jx = (1.237e-4 + 3.1e-4 * tentativa) * g.h.x(), jy = (2.171e-4 + 2.3e-4 * tentativa) * g.h.y();
        std::vector<std::vector<float>> cruza(size_t(g.n[0]) * size_t(g.n[1]));
        for (const Tri& t : tris) {
            const Vec3d &a = t.v[0], &b = t.v[1], &c = t.v[2];
            const double det = (b.x() - a.x()) * (c.y() - a.y()) - (c.x() - a.x()) * (b.y() - a.y());
            if (std::abs(det) < 1e-14) continue;
            auto lim = [](double v, int n) { return std::clamp(int(std::floor(v)), 0, n - 1); };
            const int i0 = lim((std::min({a.x(), b.x(), c.x()}) - g.o.x() - jx) / g.h.x() - 0.5, g.n[0]);
            const int i1 = lim((std::max({a.x(), b.x(), c.x()}) - g.o.x() - jx) / g.h.x() + 0.5, g.n[0]);
            const int j0 = lim((std::min({a.y(), b.y(), c.y()}) - g.o.y() - jy) / g.h.y() - 0.5, g.n[1]);
            const int j1 = lim((std::max({a.y(), b.y(), c.y()}) - g.o.y() - jy) / g.h.y() + 0.5, g.n[1]);
            for (int j = j0; j <= j1; ++j)
                for (int i = i0; i <= i1; ++i) {
                    const double x = g.o.x() + (i + 0.5) * g.h.x() + jx, y = g.o.y() + (j + 0.5) * g.h.y() + jy;
                    const double u = ((x - a.x()) * (c.y() - a.y()) - (c.x() - a.x()) * (y - a.y())) / det;
                    const double v = ((b.x() - a.x()) * (y - a.y()) - (x - a.x()) * (b.y() - a.y())) / det;
                    if (u < 0 || v < 0 || u + v > 1) continue;
                    cruza[size_t(j) * size_t(g.n[0]) + size_t(i)].push_back(float(a.z() + u * (b.z() - a.z()) + v * (c.z() - a.z()) - g.o.z()));
                }
        }
        size_t impares = 0;
        cheios = 0;
        std::fill(g.cel.begin(), g.cel.end(), -1);
        for (int j = 0; j < g.n[1]; ++j)
            for (int i = 0; i < g.n[0]; ++i) {
                auto& z = cruza[size_t(j) * size_t(g.n[0]) + size_t(i)];
                if (z.size() % 2) { ++impares; continue; }
                std::sort(z.begin(), z.end());
                for (size_t q = 0; q + 1 < z.size(); q += 2) {
                    const int k0 = std::max(0, int(std::ceil(z[q] / g.h.z() - 0.5))), k1 = std::min(g.n[2] - 1, int(std::ceil(z[q + 1] / g.h.z() - 0.5)) - 1);
                    for (int k = k0; k <= k1; ++k) { int32_t& c = g.cel[g.idx(i, j, k)]; if (c < 0) { c = 0; ++cheios; } }
                }
            }
        if (impares <= cruza.size() / 500) return true;
    }
    return false;
}

std::string mm(double v) { char b[32]; std::snprintf(b, sizeof(b), "%.2f", v); return b; }

Resultado falha(const std::string& e) { Resultado r; r.erro = e; return r; }

// A body as bricks, ready for any of the tests.
struct Solido { std::vector<Tri> tris; Grade g; Vec3d tam{Vec3d::Zero()}; double volume{0}; int cheios{0}; };

// "" when it worked, or what is wrong with the body.
std::string montar(const TopoDS_Shape& corpo, int elementos, Solido& s)
{
    if (corpo.IsNull()) return "corpo vazio";
    GProp_GProps gp;
    BRepGProp::VolumeProperties(corpo, gp);
    s.volume = std::abs(gp.Mass());
    if (s.volume < 1e-3) return "o corpo não é um sólido fechado";
    Bnd_Box bb;
    BRepBndLib::AddOptimal(corpo, bb, false, false);
    double c0[6];
    bb.Get(c0[0], c0[1], c0[2], c0[3], c0[4], c0[5]);
    const Vec3d mn(c0[0], c0[1], c0[2]);
    s.tam = Vec3d(c0[3], c0[4], c0[5]) - mn;
    if (s.tam.minCoeff() < 1e-3) return "o corpo não tem espessura";
    double lado = std::cbrt(s.volume / std::clamp(elementos, 500, 400000));
    lado        = std::max(lado, std::cbrt(s.tam.x() * s.tam.y() * s.tam.z() / 3.0e7));    // the box's own grid stays within memory
    s.tris      = triangular(corpo, std::max(0.01, std::min(0.1 * lado, 0.1)));
    if (s.tris.empty()) return "não foi possível ler a superfície do corpo";
    Grade& g = s.g;
    g.o = mn;
    for (int a = 0; a < 3; ++a) { g.n[size_t(a)] = std::max(1, int(std::lround(s.tam[a] / lado))); g.h[a] = s.tam[a] / g.n[size_t(a)]; }
    g.cel.assign(size_t(g.n[0]) * size_t(g.n[1]) * size_t(g.n[2]), -1);
    if (!preencher(g, s.tris, s.cheios) || s.cheios == 0) return "a superfície do corpo tem falhas: não deu para separar dentro e fora";
    return {};
}

// A side of a brick where the part is held, pushed or heated, with its share of the area.
struct Toque { int i, j, k, lado; double peso; Vec3d normal; };

void tocar(const Solido& so, const Onde& o, std::vector<Toque>& out)
{
    const Grade&            g    = so.g;
    const std::vector<Tri>& tris = so.tris;
    if (o.faces.empty()) {
        const int l = lado_indice(o.lado), a = l / 2, b = (a + 1) % 3, c = (a + 2) % 3;
        std::array<int, 3> q;
        q[size_t(a)] = l % 2 ? g.n[size_t(a)] - 1 : 0;
        Vec3d nn = Vec3d::Zero();
        nn[a] = l % 2 ? 1 : -1;
        for (q[size_t(b)] = 0; q[size_t(b)] < g.n[size_t(b)]; ++q[size_t(b)])
            for (q[size_t(c)] = 0; q[size_t(c)] < g.n[size_t(c)]; ++q[size_t(c)])
                if (g.em(q[0], q[1], q[2]) >= 0) out.push_back({q[0], q[1], q[2], l, 1.0, nn});
        return;
    }
    const double passo = 0.5 * g.h.minCoeff();
    for (const Tri& t : tris) {
        if (std::find(o.faces.begin(), o.faces.end(), t.face) == o.faces.end()) continue;
        const Vec3d  e1 = t.v[1] - t.v[0], e2 = t.v[2] - t.v[0], cr = e1.cross(e2);
        const double area = cr.norm() / 2;
        if (area < 1e-12) continue;
        const Vec3d nn = cr.normalized();
        int eixo = 0;
        nn.cwiseAbs().maxCoeff(&eixo);
        const int l = eixo * 2 + (nn[eixo] > 0 ? 1 : 0);
        const int m = std::clamp(int(std::ceil(std::max({e1.norm(), e2.norm(), (e2 - e1).norm()}) / passo)), 1, 400);
        for (int u = 0; u < m; ++u)
            for (int v = 0; u + v < m; ++v)
                for (int meia = 0; meia < (u + v < m - 1 ? 2 : 1); ++meia) {
                    const double s = (u + (meia ? 2.0 : 1.0) / 3) / m, w = (v + (meia ? 2.0 : 1.0) / 3) / m;
                    const Vec3d  q = t.v[0] + e1 * s + e2 * w - nn.cwiseProduct(g.h) * 0.5 - g.o;
                    const int i = int(std::floor(q.x() / g.h.x())), j = int(std::floor(q.y() / g.h.y())), k = int(std::floor(q.z() / g.h.z()));
                    double melhor = 1e300;
                    Toque  achado{0, 0, 0, l, area / (double(m) * m), nn};
                    for (int dk = -1; dk <= 1; ++dk)
                        for (int dj = -1; dj <= 1; ++dj)
                            for (int di = -1; di <= 1; ++di) {
                                if (g.em(i + di, j + dj, k + dk) < 0) continue;
                                const Vec3d  c((i + di + 0.5) * g.h.x(), (j + dj + 0.5) * g.h.y(), (k + dk + 0.5) * g.h.z());
                                const double d = (c - q).squaredNorm();
                                if (d < melhor) { melhor = d; achado.i = i + di; achado.j = j + dj; achado.k = k + dk; }
                            }
                    if (melhor < 1e299) out.push_back(achado);
                }
    }
}

Resultado calcular(const Pedido& p)
{
    const auto   inicio = std::chrono::steady_clock::now();
    auto         passou = [&] { return std::chrono::duration<double>(std::chrono::steady_clock::now() - inicio).count(); };
    Resultado    r;
    bool         conhecido = true;
    const Material& mat = material_de(p.material, &conhecido);
    if (!conhecido) r.avisos.push_back("material \"" + p.material + "\" não está na tabela: usei os números do PLA");
    if (p.corpo.IsNull()) return falha("corpo vazio");
    if (!(p.forca_n >= 0) || !(p.peso_g >= 0) || !std::isfinite(p.forca_n + p.peso_g) || p.forca_n + p.peso_g <= 0) return falha("a força precisa ser maior que zero (em newtons; 10 N = 1 kg)");
    std::vector<const Onde*> ondes{&p.presa};
    if (p.forca_n > 0) ondes.push_back(&p.forca_em);
    for (const Onde* o : ondes)
        if (o->faces.empty() && !lado_valido(o->lado)) return falha(std::string("diga onde: faces, ou um lado entre ") + nomes_dos_lados());
    if (p.forca_n > 0 && p.presa.faces.empty() && p.forca_em.faces.empty() && p.presa.lado == p.forca_em.lado)
        return falha("a peça não pode ser presa e empurrada no mesmo lado");

    Solido so;
    if (const std::string e = montar(p.corpo, p.elementos, so); !e.empty()) return falha(e);
    Grade&                  g      = so.g;
    const Vec3d&            tam    = so.tam;
    const double            volume = so.volume;
    int                     cheios = so.cheios;

    // --- where it is held and pushed: (brick, side of the brick, share)
    std::vector<Toque> presa, forca;
    tocar(so, p.presa, presa);
    if (p.forca_n > 0) tocar(so, p.forca_em, forca);
    if (presa.empty()) return falha("não achei onde prender a peça: confira as faces escolhidas");
    if (forca.empty() && p.forca_n > 0) return falha("não achei onde aplicar a força: confira as faces escolhidas");

    // --- only what hangs on the held faces can carry load: number it, drop the rest
    std::vector<std::array<int, 3>> elems;
    {
        std::vector<char> visto(g.cel.size(), 0);
        auto por = [&](int i, int j, int k) {
            if (g.em(i, j, k) < 0 || visto[g.idx(i, j, k)]) return;
            visto[g.idx(i, j, k)] = 1;
            elems.push_back({{i, j, k}});
        };
        for (const Toque& t : presa) por(t.i, t.j, t.k);
        for (size_t q = 0; q < elems.size(); ++q) {
            const auto e = elems[q];
            por(e[0] - 1, e[1], e[2]); por(e[0] + 1, e[1], e[2]);
            por(e[0], e[1] - 1, e[2]); por(e[0], e[1] + 1, e[2]);
            por(e[0], e[1], e[2] - 1); por(e[0], e[1], e[2] + 1);
        }
        std::sort(elems.begin(), elems.end(), [](const auto& a, const auto& b) { return std::tie(a[2], a[1], a[0]) < std::tie(b[2], b[1], b[0]); });
        std::fill(g.cel.begin(), g.cel.end(), -1);
        for (size_t q = 0; q < elems.size(); ++q) g.cel[g.idx(elems[q][0], elems[q][1], elems[q][2])] = int32_t(q);
        const size_t antes = forca.size();
        forca.erase(std::remove_if(forca.begin(), forca.end(), [&](const Toque& t) { return g.em(t.i, t.j, t.k) < 0; }), forca.end());
        if (forca.empty() && p.forca_n > 0) return falha("a força está num pedaço que não se liga à parte presa");
        if (forca.size() < antes) r.avisos.push_back("parte da face empurrada está solta da parte presa e ficou de fora da conta");
        if (double(cheios) - double(elems.size()) > 0.02 * cheios)
            r.avisos.push_back("o corpo tem pedaços soltos da parte presa: eles ficaram fora da conta");
    }
    const int ne = int(elems.size());

    // --- nodes
    const std::array<int, 3> nn{{g.n[0] + 1, g.n[1] + 1, g.n[2] + 1}};
    auto nid = [&](int i, int j, int k) { return (size_t(k) * size_t(nn[1]) + size_t(j)) * size_t(nn[0]) + size_t(i); };
    std::vector<int32_t>            num(size_t(nn[0]) * size_t(nn[1]) * size_t(nn[2]), -1);
    std::vector<std::array<int, 3>> nos;
    for (const auto& e : elems)
        for (int c = 0; c < 8; ++c) {
            const int i = e[0] + (c & 1), j = e[1] + ((c >> 1) & 1), k = e[2] + ((c >> 2) & 1);
            int32_t&  x = num[nid(i, j, k)];
            if (x < 0) { x = int32_t(nos.size()); nos.push_back({{i, j, k}}); }
        }
    const int N = int(nos.size());
    // The 27 neighbours of each node and which of the 8 bricks around it exist.
    std::vector<std::array<int32_t, 27>> viz(static_cast<size_t>(N));
    std::vector<uint8_t>                 masc(static_cast<size_t>(N), 0);
    tbb::parallel_for(tbb::blocked_range<int>(0, N), [&](const tbb::blocked_range<int>& f) {
        for (int a = f.begin(); a != f.end(); ++a) {
            const auto& q = nos[size_t(a)];
            for (int o = 0; o < 8; ++o)
                if (g.em(q[0] - 1 + (o & 1), q[1] - 1 + ((o >> 1) & 1), q[2] - 1 + ((o >> 2) & 1)) >= 0) masc[size_t(a)] |= uint8_t(1 << o);
            for (int v = 0; v < 27; ++v) {
                const int i = q[0] + v % 3 - 1, j = q[1] + (v / 3) % 3 - 1, k = q[2] + v / 9 - 1;
                viz[size_t(a)][size_t(v)] = i < 0 || j < 0 || k < 0 || i >= nn[0] || j >= nn[1] || k >= nn[2] ? -1 : num[nid(i, j, k)];
            }
        }
    });

    // One row of stiffness blocks per pattern of bricks around a node (256 at most).
    const Elemento el = elemento(g.h, mat.modulo_mpa, mat.poisson);
    using Linha = std::array<double, 27 * 9>;
    std::vector<std::unique_ptr<Linha>> linhas(256);
    for (int a = 0; a < N; ++a) {
        const int m = masc[size_t(a)];
        if (linhas[size_t(m)]) continue;
        auto l = std::make_unique<Linha>();
        l->fill(0);
        for (int o = 0; o < 8; ++o) {
            if (!(m & (1 << o))) continue;
            const int meu = 7 - o;                      // this node's corner in that brick
            for (int c = 0; c < 8; ++c) {
                const int v = (o & 1) + (c & 1) + 3 * (((o >> 1) & 1) + ((c >> 1) & 1)) + 9 * (((o >> 2) & 1) + ((c >> 2) & 1));
                for (int x = 0; x < 3; ++x)
                    for (int y = 0; y < 3; ++y) (*l)[size_t(v * 9 + x * 3 + y)] += el.K(3 * meu + x, 3 * c + y);
            }
        }
        linhas[size_t(m)] = std::move(l);
    }

    // --- boundary conditions
    auto cantos = [&](const Toque& t, std::array<int32_t, 4>& q) {
        int n = 0;
        for (int c = 0; c < 8; ++c)
            if (((c >> (t.lado / 2)) & 1) == t.lado % 2) q[size_t(n++)] = num[nid(t.i + (c & 1), t.j + ((c >> 1) & 1), t.k + ((c >> 2) & 1))];
    };
    std::vector<char>      preso(static_cast<size_t>(N), 0);
    std::array<int32_t, 4> q4;
    for (const Toque& t : presa) { cantos(t, q4); for (int32_t q : q4) preso[size_t(q)] = 1; }
    std::vector<double> F(size_t(3 * N), 0.0);
    double peso = 0;
    for (const Toque& t : forca) peso += t.peso;
    const bool  para_dentro = p.direcao.norm() < 1e-9;
    const Vec3d dir         = para_dentro ? Vec3d(Vec3d::Zero()) : Vec3d(p.direcao.normalized());
    Vec3d       soma = Vec3d::Zero();
    for (const Toque& t : forca) soma += (para_dentro ? Vec3d(-t.normal) : dir) * t.peso;
    if (p.forca_n > 0 && para_dentro && soma.norm() < 0.05 * peso)
        return falha("a face empurrada dá a volta (um furo, por exemplo): diga a direção da força [x, y, z]");
    const double escala = p.forca_n > 0 ? p.forca_n / (para_dentro ? soma.norm() : peso) : 0.0;
    std::vector<char> empurrado(static_cast<size_t>(N), 0);
    for (const Toque& t : forca) {
        const Vec3d f = (para_dentro ? Vec3d(-t.normal) : dir) * (t.peso * escala / 4);
        cantos(t, q4);
        for (int32_t q : q4) {
            empurrado[size_t(q)] = 1;
            for (int x = 0; x < 3; ++x) F[size_t(3 * q + x)] += f[x];
        }
    }
    r.forca   = soma * escala;
    r.massa_g = volume / 1000 * mat.densidade;
    if (p.peso_g > 0) {   // its own weight, shared by the corners of every brick
        const Vec3d f = p.para_baixo.normalized() * (r.massa_g / 1000 * 9.80665 * p.peso_g / ne / 8);
        for (const auto& e : elems)
            for (int c = 0; c < 8; ++c) {
                const int32_t q = num[nid(e[0] + (c & 1), e[1] + ((c >> 1) & 1), e[2] + ((c >> 2) & 1))];
                empurrado[size_t(q)] = 1;
                for (int x = 0; x < 3; ++x) F[size_t(3 * q + x)] += f[x];
            }
        r.forca += p.para_baixo.normalized() * (r.massa_g / 1000 * 9.80665 * p.peso_g);
    }
    int livres_com_forca = 0;
    for (int a = 0; a < N; ++a) {
        r.nos_presos += preso[size_t(a)];
        r.nos_com_forca += empurrado[size_t(a)];
        if (empurrado[size_t(a)] && !preso[size_t(a)]) ++livres_com_forca;
        if (preso[size_t(a)]) for (int x = 0; x < 3; ++x) F[size_t(3 * a + x)] = 0;
    }
    if (livres_com_forca == 0) return falha("a força está toda na parte presa: escolha outra face");

    // --- conjugate gradients, preconditioned by the diagonal
    auto aplicar = [&](const std::vector<double>& x, std::vector<double>& y) {
        tbb::parallel_for(tbb::blocked_range<int>(0, N, 2048), [&](const tbb::blocked_range<int>& f) {
            for (int a = f.begin(); a != f.end(); ++a) {
                double s0 = 0, s1 = 0, s2 = 0;
                if (!preso[size_t(a)]) {
                    const double* k = linhas[masc[size_t(a)]]->data();
                    const auto&   w = viz[size_t(a)];
                    for (int v = 0; v < 27; ++v, k += 9) {
                        const int32_t b = w[size_t(v)];
                        if (b < 0) continue;
                        const double *u = &x[size_t(3 * b)];
                        s0 += k[0] * u[0] + k[1] * u[1] + k[2] * u[2];
                        s1 += k[3] * u[0] + k[4] * u[1] + k[5] * u[2];
                        s2 += k[6] * u[0] + k[7] * u[1] + k[8] * u[2];
                    }
                }
                y[size_t(3 * a)] = s0; y[size_t(3 * a + 1)] = s1; y[size_t(3 * a + 2)] = s2;
            }
        });
    };
    auto escalar = [&](const std::vector<double>& a, const std::vector<double>& b) {
        return tbb::parallel_reduce(tbb::blocked_range<size_t>(0, a.size(), 8192), 0.0,
            [&](const tbb::blocked_range<size_t>& f, double s) { for (size_t i = f.begin(); i != f.end(); ++i) s += a[i] * b[i]; return s; },
            [](double x, double y) { return x + y; });
    };
    const size_t nd = size_t(3 * N);
    std::vector<double> u(nd, 0.0), res = F, z(nd), d(nd), Kd(nd), inv(nd);
    for (int a = 0; a < N; ++a)
        for (int x = 0; x < 3; ++x) inv[size_t(3 * a + x)] = 1 / (*linhas[masc[size_t(a)]])[size_t(13 * 9 + x * 4)];
    for (size_t i = 0; i < nd; ++i) z[i] = inv[i] * res[i];
    d = z;
    double       rz  = escalar(res, z);
    const double fim = 1e-6 * std::sqrt(escalar(F, F));
    bool         convergiu = false;
    for (r.voltas = 0; r.voltas < 30000; ++r.voltas) {
        aplicar(d, Kd);
        const double dKd = escalar(d, Kd);
        if (!(dKd > 0)) break;
        const double al = rz / dKd;
        tbb::parallel_for(tbb::blocked_range<size_t>(0, nd, 8192), [&](const tbb::blocked_range<size_t>& f) {
            for (size_t i = f.begin(); i != f.end(); ++i) { u[i] += al * d[i]; res[i] -= al * Kd[i]; z[i] = inv[i] * res[i]; }
        });
        if (std::sqrt(escalar(res, res)) <= fim) { convergiu = true; break; }
        const double nz = escalar(res, z), be = nz / rz;
        rz = nz;
        tbb::parallel_for(tbb::blocked_range<size_t>(0, nd, 8192), [&](const tbb::blocked_range<size_t>& f) {
            for (size_t i = f.begin(); i != f.end(); ++i) d[i] = z[i] + be * d[i];
        });
        if (r.voltas % 50 == 49) {
            if (p.cancelar && p.cancelar()) return falha("teste cancelado");
            if (passou() > p.tempo_s) return falha("a conta passou do tempo (" + std::to_string(int(p.tempo_s)) + " s): use menos elementos");
        }
    }
    if (!convergiu) return falha("a conta não fechou: a peça pode estar presa por uma parte pequena demais");

    // --- stress at the nodes: the average of the bricks that meet there
    std::vector<std::array<double, 6>> sig(static_cast<size_t>(N), std::array<double, 6>{});
    std::vector<uint8_t>               vezes(static_cast<size_t>(N), 0);
    for (const auto& e : elems) {
        Eigen::Matrix<double, 24, 1> ue;
        std::array<int32_t, 8>       id;
        for (int c = 0; c < 8; ++c) {
            id[size_t(c)] = num[nid(e[0] + (c & 1), e[1] + ((c >> 1) & 1), e[2] + ((c >> 2) & 1))];
            for (int x = 0; x < 3; ++x) ue[3 * c + x] = u[size_t(3 * id[size_t(c)] + x)];
        }
        for (int c = 0; c < 8; ++c) {
            const Eigen::Matrix<double, 6, 1> s = el.S[size_t(c)] * ue;
            for (int x = 0; x < 6; ++x) sig[size_t(id[size_t(c)])][size_t(x)] += s[x];
            ++vezes[size_t(id[size_t(c)])];
        }
    }
    std::vector<double> vm(static_cast<size_t>(N)), puxa(static_cast<size_t>(N));
    auto pos = [&](int a) { return Vec3d(g.o + Vec3d(nos[size_t(a)][0], nos[size_t(a)][1], nos[size_t(a)][2]).cwiseProduct(g.h)); };
    int  no_desloc = 0, no_tensao = 0;
    for (int a = 0; a < N; ++a) {
        auto& s = sig[size_t(a)];
        for (double& x : s) x /= vezes[size_t(a)];
        vm[size_t(a)] = std::sqrt(0.5 * (std::pow(s[0] - s[1], 2) + std::pow(s[1] - s[2], 2) + std::pow(s[2] - s[0], 2)) +
                                  3 * (s[3] * s[3] + s[4] * s[4] + s[5] * s[5]));
        puxa[size_t(a)] = std::max(0.0, s[2]);
        const double m  = Vec3d(u[size_t(3 * a)], u[size_t(3 * a + 1)], u[size_t(3 * a + 2)]).norm();
        if (m > r.desloc_max_mm) { r.desloc_max_mm = m; no_desloc = a; }
        if (vm[size_t(a)] > vm[size_t(no_tensao)]) no_tensao = a;
    }
    auto p995 = [](std::vector<double> v) {
        const size_t k = std::min(v.size() - 1, size_t(0.995 * double(v.size())));
        std::nth_element(v.begin(), v.begin() + long(k), v.end());
        return v[k];
    };
    r.ok              = true;
    r.elementos       = ne;
    r.tijolo          = g.h;
    r.erro_volume     = std::abs(cheios * g.h.x() * g.h.y() * g.h.z() - volume) / volume;
    r.desloc_onde     = pos(no_desloc);
    r.tensao_onde     = pos(no_tensao);
    r.tensao_max_mpa  = vm[size_t(no_tensao)];
    r.tensao_mpa      = p995(vm);
    r.puxa_camada_mpa = p995(puxa);
    r.fator_pedido    = mat.impresso ? 3.0 : 1.5;
    r.fator           = mat.limite_mpa / std::max(r.tensao_mpa, 1e-9);
    r.fator_camada    = r.puxa_camada_mpa > 1e-3 * r.tensao_mpa ? mat.limite_camada_mpa / r.puxa_camada_mpa : 0.0;
    const double pior = r.fator_camada > 0 ? std::min(r.fator, r.fator_camada) : r.fator;
    r.trabalho        = escalar(F, u);
    r.forca_maxima_n  = r.forca.norm() * pior / r.fator_pedido;
    r.veredito        = pior < 1 ? "quebra" : pior < r.fator_pedido ? "no_limite" : "aguenta";
    if (r.erro_volume > 0.08)
        r.avisos.push_back("a peça tem detalhes menores que os tijolos da conta (" + mm(g.h.minCoeff()) + " mm): aumente 'elementos' para um número melhor");
    if (r.desloc_max_mm > 0.1 * tam.maxCoeff())
        r.avisos.push_back("a peça entorta demais para esta conta (feita para deformação pequena): leia como \"mole demais\", não como medida");
    if (r.tensao_max_mpa > mat.limite_mpa && r.tensao_mpa <= mat.limite_mpa)
        r.avisos.push_back("só poucos pontos passam do limite: costuma ser canto vivo ou a borda da parte presa; arredonde o canto");
    if (r.fator_camada > 0 && r.fator_camada < r.fator)
        r.avisos.push_back("a força puxa uma camada para longe da outra, a direção mais fraca da peça impressa: deite a peça se puder");

    // --- the picture: outside of the bricks, bent
    const double diag = tam.norm();
    r.ampliacao       = r.desloc_max_mm > 1e-12 ? std::clamp(0.06 * diag / r.desloc_max_mm, 1.0, 1e6) : 1.0;
    r.xyz.resize(nd);
    for (int a = 0; a < N; ++a) {
        const Vec3d q = pos(a);
        for (int x = 0; x < 3; ++x) r.xyz[size_t(3 * a + x)] = float(q[x] + r.ampliacao * u[size_t(3 * a + x)]);
    }
    for (const auto& e : elems)
        for (int l = 0; l < 6; ++l) {
            std::array<int, 3> v = e;
            v[size_t(l / 2)] += l % 2 ? 1 : -1;
            if (g.em(v[0], v[1], v[2]) >= 0) continue;
            cantos({e[0], e[1], e[2], l, 0, Vec3d::Zero()}, q4);   // order 0,1,2,3 = (0,0) (1,0) (0,1) (1,1)
            // seen from outside, counter-clockwise; the Y sides run the other way round (x, z is left-handed about y)
            const bool vira = (l % 2 == 0) != (l / 2 == 1);
            if (vira) std::swap(q4[1], q4[2]);
            const double media = (vm[size_t(q4[0])] + vm[size_t(q4[1])] + vm[size_t(q4[2])] + vm[size_t(q4[3])]) / 4;
            auto& f = r.faixas[size_t(std::clamp(int(6 * media / std::max(r.tensao_mpa, 1e-9)), 0, 5))];
            for (int32_t x : {q4[0], q4[1], q4[3], q4[0], q4[3], q4[2]}) f.push_back(x);
        }
    return r;
}

Calor falha_calor(const std::string& e) { Calor r; r.erro = e; return r; }

Calor esquentar(const PedidoCalor& p)
{
    const auto      inicio = std::chrono::steady_clock::now();
    Calor           r;
    bool            conhecido = true;
    const Material& mat = material_de(p.material, &conhecido);
    if (!conhecido) r.avisos.push_back("material \"" + p.material + "\" não está na tabela: usei os números do PLA");
    if (p.quente.faces.empty() && !lado_valido(p.quente.lado)) return falha_calor(std::string("diga onde esquenta: faces, ou um lado entre ") + nomes_dos_lados());
    const bool fixa = !(p.potencia_w > 0);
    if (fixa && !(p.quente_c > p.ambiente_c)) return falha_calor("diga a temperatura (maior que a do ambiente) ou a potência em watts");
    if (!std::isfinite(p.quente_c + p.potencia_w + p.ambiente_c + p.troca) || p.troca <= 0 || p.quente_c > 1000 || p.potencia_w > 10000) return falha_calor("número inválido");
    Solido so;
    if (const std::string e = montar(p.corpo, p.elementos, so); !e.empty()) return falha_calor(e);
    const Grade&       g = so.g;
    std::vector<Toque> quente;
    tocar(so, p.quente, quente);
    if (quente.empty()) return falha_calor("não achei a face quente: confira as faces escolhidas");

    // One temperature per brick. Heat crosses from brick to brick, and from each outer side to the air.
    std::vector<std::array<int, 3>> elems;
    std::vector<int32_t>            num(g.cel.size(), -1);
    for (int k = 0; k < g.n[2]; ++k)
        for (int j = 0; j < g.n[1]; ++j)
            for (int i = 0; i < g.n[0]; ++i)
                if (g.em(i, j, k) >= 0) { num[g.idx(i, j, k)] = int32_t(elems.size()); elems.push_back({{i, j, k}}); }
    const size_t N = elems.size();
    const double kk = mat.conduz / 1000, hh = p.troca * 1e-6;      // W/(mm K), W/(mm2 K)
    std::array<double, 3> area, passa, ar, contato;
    for (int a = 0; a < 3; ++a) {
        area[size_t(a)]    = g.h[(a + 1) % 3] * g.h[(a + 2) % 3];
        passa[size_t(a)]   = kk * area[size_t(a)] / g.h[a];
        ar[size_t(a)]      = area[size_t(a)] / (1 / hh + g.h[a] / 2 / kk);
        contato[size_t(a)] = 2 * passa[size_t(a)];
    }
    // Which outer sides are the hot ones (each once), and the heat they get.
    std::vector<uint8_t> toca(N, 0);
    std::vector<double>  peso(N, 0.0);
    double               soma = 0;
    for (const Toque& t : quente) {
        const int32_t q = num[g.idx(t.i, t.j, t.k)];
        toca[size_t(q)] |= uint8_t(1 << t.lado);
        peso[size_t(q)] += t.peso;
        soma += t.peso;
    }
    std::vector<std::array<int32_t, 6>> viz(N);
    std::vector<double>                 diag(N, 0.0), b(N, 0.0);
    for (size_t e = 0; e < N; ++e)
        for (int l = 0; l < 6; ++l) {
            std::array<int, 3> v = elems[e];
            v[size_t(l / 2)] += l % 2 ? 1 : -1;
            const size_t a  = size_t(l / 2);
            const bool   ha = g.em(v[0], v[1], v[2]) >= 0;
            viz[e][size_t(l)] = ha ? num[g.idx(v[0], v[1], v[2])] : -1;
            if (ha) diag[e] += passa[a];
            else if (toca[e] >> l & 1) { if (fixa) { diag[e] += contato[a]; b[e] += contato[a] * (p.quente_c - p.ambiente_c); } }
            else diag[e] += ar[a];
        }
    if (!fixa) for (size_t e = 0; e < N; ++e) b[e] = p.potencia_w * peso[e] / soma;
    for (double d : diag) if (!(d > 0)) return falha_calor("a peça não tem por onde perder calor");

    auto aplicar = [&](const std::vector<double>& x, std::vector<double>& y) {
        tbb::parallel_for(tbb::blocked_range<size_t>(0, N, 4096), [&](const tbb::blocked_range<size_t>& f) {
            for (size_t e = f.begin(); e != f.end(); ++e) {
                double s = diag[e] * x[e];
                for (int l = 0; l < 6; ++l) if (viz[e][size_t(l)] >= 0) s -= passa[size_t(l / 2)] * x[size_t(viz[e][size_t(l)])];
                y[e] = s;
            }
        });
    };
    auto escalar = [&](const std::vector<double>& x, const std::vector<double>& y) {
        double s = 0;
        for (size_t i = 0; i < N; ++i) s += x[i] * y[i];
        return s;
    };
    std::vector<double> t(N, 0.0), res = b, z(N), d(N), Ad(N);
    for (size_t i = 0; i < N; ++i) z[i] = res[i] / diag[i];
    d = z;
    double       rz  = escalar(res, z);
    const double fim = 1e-8 * std::sqrt(escalar(b, b));
    bool         ok  = false;
    for (int volta = 0; volta < 20000; ++volta) {
        aplicar(d, Ad);
        const double al = rz / escalar(d, Ad);
        if (!std::isfinite(al)) break;
        for (size_t i = 0; i < N; ++i) { t[i] += al * d[i]; res[i] -= al * Ad[i]; z[i] = res[i] / diag[i]; }
        if (std::sqrt(escalar(res, res)) <= fim) { ok = true; break; }
        const double nz = escalar(res, z), be = nz / rz;
        rz = nz;
        for (size_t i = 0; i < N; ++i) d[i] = z[i] + be * d[i];
        if (volta % 50 == 49) {
            if (p.cancelar && p.cancelar()) return falha_calor("teste cancelado");
            if (std::chrono::duration<double>(std::chrono::steady_clock::now() - inicio).count() > p.tempo_s) return falha_calor("a conta passou do tempo: use menos elementos");
        }
    }
    if (!ok) return falha_calor("a conta do calor não fechou");

    size_t quem = 0;
    double min = 1e300, perde = 0;
    int    moles = 0;
    // Temperature of the hot skin itself, half a brick outside the centre of the hottest one.
    auto pele = [&](size_t e) {
        double x = t[e];
        for (int l = 0; l < 6; ++l)
            if (toca[e] >> l & 1) x = fixa ? p.quente_c - p.ambiente_c : std::max(x, t[e] + p.potencia_w * peso[e] / soma / contato[size_t(l / 2)]);
        return x;
    };
    for (size_t e = 0; e < N; ++e) {
        if (pele(e) > pele(quem)) quem = e;
        min = std::min(min, t[e]);
        if (t[e] + p.ambiente_c > mat.amolece_c) ++moles;
        for (int l = 0; l < 6; ++l) if (viz[e][size_t(l)] < 0 && !(toca[e] >> l & 1)) perde += ar[size_t(l / 2)] * t[e];
    }
    r.ok         = true;
    r.elementos  = int(N);
    r.max_c      = p.ambiente_c + pele(quem);
    r.min_c      = p.ambiente_c + min;
    r.max_onde   = g.o + Vec3d(elems[quem][0] + 0.5, elems[quem][1] + 0.5, elems[quem][2] + 0.5).cwiseProduct(g.h);
    r.amolece_c  = mat.amolece_c;
    r.parte_mole = double(moles) / double(N);
    r.potencia_w = perde;
    r.veredito   = r.max_c >= mat.amolece_c ? "amolece" : r.max_c >= mat.amolece_c - 10 ? "no_limite" : "aguenta";
    if (!fixa) r.potencia_maxima_w = std::max(0.0, p.potencia_w * (mat.amolece_c - 10 - p.ambiente_c) / (r.max_c - p.ambiente_c));
    if (p.ambiente_c >= mat.amolece_c - 10) r.avisos.push_back("só o ar em volta já chega perto da temperatura em que este material amolece");
    if (std::abs(so.cheios * g.h.x() * g.h.y() * g.h.z() - so.volume) / so.volume > 0.08)
        r.avisos.push_back("a peça tem detalhes menores que os tijolos da conta (" + mm(g.h.minCoeff()) + " mm): aumente 'elementos' para um número melhor");

    // --- the picture
    const std::array<size_t, 3> nn{{size_t(g.n[0]) + 1, size_t(g.n[1]) + 1, size_t(g.n[2]) + 1}};
    std::unordered_map<size_t, int32_t> canto;
    for (size_t e = 0; e < N; ++e)
        for (int l = 0; l < 6; ++l) {
            if (viz[e][size_t(l)] >= 0) continue;
            std::array<int32_t, 4> q;
            int                    n = 0;
            for (int c = 0; c < 8; ++c) {
                if (((c >> (l / 2)) & 1) != l % 2) continue;
                const size_t i = size_t(elems[e][0] + (c & 1)), j = size_t(elems[e][1] + ((c >> 1) & 1)), k = size_t(elems[e][2] + ((c >> 2) & 1));
                const auto   ins = canto.emplace((k * nn[1] + j) * nn[0] + i, int32_t(r.xyz.size() / 3));
                if (ins.second) for (double x : {g.o.x() + double(i) * g.h.x(), g.o.y() + double(j) * g.h.y(), g.o.z() + double(k) * g.h.z()}) r.xyz.push_back(float(x));
                q[size_t(n++)] = ins.first->second;
            }
            if ((l % 2 == 0) != (l / 2 == 1)) std::swap(q[1], q[2]);
            const double x = (t[e] - min) / std::max(r.max_c - r.min_c, 1e-9);
            auto&        f = r.faixas[size_t(std::clamp(int(6 * x), 0, 5))];
            for (int32_t c : {q[0], q[1], q[3], q[0], q[3], q[2]}) f.push_back(c);
        }
    return r;
}

Queda cair(const PedidoQueda& p)
{
    Queda out;
    const int l = lado_indice(p.bate_em);
    if (l < 0) { out.r = falha(std::string("bate_em: use ") + nomes_dos_lados()); return out; }
    if (!(p.altura_mm > 0) || p.altura_mm > 100000) { out.r = falha("altura inválida: de 1 mm a 100 m"); return out; }
    Pedido f;
    f.corpo = p.corpo; f.material = p.material; f.elementos = p.elementos; f.tempo_s = p.tempo_s; f.cancelar = p.cancelar;
    f.presa.lado = p.bate_em;
    f.peso_g     = 1;
    f.para_baixo = Vec3d::Zero();
    f.para_baixo[l / 2] = l % 2 ? 1 : -1;
    Resultado& r = out.r;
    r = calcular(f);
    if (!r.ok) return out;
    // All the energy of the fall goes into the part: 1/2 k x^2 = W (h + x), so everything grows 1 + sqrt(1 + 2 h / x) times.
    const double peso_n = r.massa_g / 1000 * 9.80665, cede = std::max(r.trabalho / peso_n, 1e-12);
    const double n      = 1 + std::sqrt(1 + 2 * p.altura_mm / cede);
    for (double* x : {&r.desloc_max_mm, &r.tensao_max_mpa, &r.tensao_mpa, &r.puxa_camada_mpa, &r.forca_maxima_n}) *x *= n;
    // The part springs back after the blow: what was squeezed is pulled just as hard.
    r.puxa_camada_mpa = std::max(r.puxa_camada_mpa, l / 2 == 2 ? r.tensao_mpa : 0.0);
    r.forca *= n;
    const Material& mat = material_de(p.material);
    r.fator_pedido = 2;
    r.fator        = mat.limite_mpa / std::max(r.tensao_mpa, 1e-9);
    r.fator_camada = r.puxa_camada_mpa > 1e-3 * r.tensao_mpa ? mat.limite_camada_mpa / r.puxa_camada_mpa : 0.0;
    const double pior = r.fator_camada > 0 ? std::min(r.fator, r.fator_camada) : r.fator;
    r.veredito     = pior < 1 ? "quebra" : pior < r.fator_pedido ? "no_limite" : "aguenta";
    r.forca_maxima_n = 0;
    out.velocidade_m_s = std::sqrt(2 * 9.80665 * p.altura_mm / 1000);
    out.freada_g       = n;
    const double m     = std::max(n * pior / r.fator_pedido, 2.0);
    out.altura_maxima_mm = cede * ((m - 1) * (m - 1) - 1) / 2;
    r.ampliacao = std::max(1.0, r.ampliacao / n);
    std::vector<std::string> av;
    for (const std::string& a : r.avisos) if (a.find("deite a peça") == std::string::npos && a.find("entorta demais") == std::string::npos) av.push_back(a);
    r.avisos = av;
    return out;
}

} // namespace

bool        lado_valido(const std::string& l) { return lado_indice(l) >= 0; }
const char* nomes_dos_lados() { return "base, topo, esquerda, direita, frente, tras"; }

Resultado testar(const Pedido& p)
{
    try {
        return calcular(p);
    } catch (const Standard_Failure& e) {
        return falha(std::string("erro na geometria: ") + (e.what() && *e.what() ? e.what() : "falha"));
    } catch (const std::bad_alloc&) {
        return falha("memória insuficiente: use menos elementos");
    } catch (const std::exception& e) {
        return falha(e.what());
    }
}

Queda testar_queda(const PedidoQueda& p)
{
    try {
        return cair(p);
    } catch (const Standard_Failure& e) {
        Queda q; q.r = falha(std::string("erro na geometria: ") + (e.what() && *e.what() ? e.what() : "falha")); return q;
    } catch (const std::bad_alloc&) {
        Queda q; q.r = falha("memória insuficiente: use menos elementos"); return q;
    } catch (const std::exception& e) {
        Queda q; q.r = falha(e.what()); return q;
    }
}

Calor testar_calor(const PedidoCalor& p)
{
    try {
        return esquentar(p);
    } catch (const Standard_Failure& e) {
        return falha_calor(std::string("erro na geometria: ") + (e.what() && *e.what() ? e.what() : "falha"));
    } catch (const std::bad_alloc&) {
        return falha_calor("memória insuficiente: use menos elementos");
    } catch (const std::exception& e) {
        return falha_calor(e.what());
    }
}

}} // namespace Slic3r::CadForca
