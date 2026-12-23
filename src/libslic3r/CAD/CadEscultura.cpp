#include "libslic3r/CAD/CadEscultura.hpp"

#include "libslic3r/CAD/GeometryEngine.hpp"
#include "libslic3r/QuadricEdgeCollapse.hpp"
#include "libslic3r/TriangleMeshSlicer.hpp"

#include <BRepCheck_Analyzer.hxx>
#include <BRep_Tool.hxx>
#include <ShapeUpgrade_UnifySameDomain.hxx>
#include <Standard_Failure.hxx>
#include <TopExp.hxx>
#include <TopTools_IndexedMapOfShape.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Edge.hxx>
#include <gp_Pnt.hxx>

#include <tbb/blocked_range.h>
#include <tbb/parallel_for.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <new>
#include <unordered_map>

namespace Slic3r { namespace CadEscultura {

namespace {

struct Nome { const char* nome; Tipo tipo; };
const std::array<Nome, 7> kTipos{{{"bola", Tipo::Bola}, {"elipsoide", Tipo::Elipsoide}, {"caixa", Tipo::Caixa}, {"cilindro", Tipo::Cilindro},
                                  {"cone", Tipo::Cone}, {"toro", Tipo::Toro}, {"tubo", Tipo::Tubo}}};

Matrix3d rotacao(const Vec3d& graus)
{
    const Vec3d a = graus * M_PI / 180;
    return (Eigen::AngleAxisd(a.z(), Vec3d::UnitZ()) * Eigen::AngleAxisd(a.y(), Vec3d::UnitY()) * Eigen::AngleAxisd(a.x(), Vec3d::UnitX())).toRotationMatrix();
}

double raio_no(const Forma& f, size_t i) { return f.raios.size() == 1 ? f.raios[0] : f.raios[i]; }

double caixa_2d(double dx, double dy) { return std::min(std::max(dx, dy), 0.0) + std::hypot(std::max(dx, 0.0), std::max(dy, 0.0)); }

// Distance to one shape, `volta` = its rotation undone.
double uma(const Forma& f, const Matrix3d& volta, const Vec3d& mundo)
{
    if (f.tipo == Tipo::Tubo) {
        double d = 1e300;
        for (size_t i = 0; i + 1 < f.pontos.size(); ++i) {
            const Vec3d  ab = f.pontos[i + 1] - f.pontos[i], ap = mundo - f.pontos[i];
            const double c  = ab.squaredNorm(), t = c > 1e-18 ? std::clamp(ap.dot(ab) / c, 0.0, 1.0) : 0.0;
            d = std::min(d, (ap - ab * t).norm() - (raio_no(f, i) * (1 - t) + raio_no(f, i + 1) * t));
        }
        return d;
    }
    const Vec3d p = volta * (mundo - f.centro);
    switch (f.tipo) {
    case Tipo::Bola: return p.norm() - f.raio;
    case Tipo::Elipsoide: {
        const Vec3d  r  = f.tamanho / 2;
        const double k0 = p.cwiseQuotient(r).norm(), k1 = p.cwiseQuotient(r.cwiseProduct(r)).norm();
        return k1 < 1e-12 ? -r.minCoeff() : k0 * (k0 - 1) / k1;
    }
    case Tipo::Caixa: {
        const Vec3d q = p.cwiseAbs() - f.tamanho / 2 + Vec3d::Constant(f.canto);
        return q.cwiseMax(0.0).norm() + std::min(q.maxCoeff(), 0.0) - f.canto;
    }
    case Tipo::Cilindro:
        return caixa_2d(std::hypot(p.x(), p.y()) - f.raio + f.canto, std::abs(p.z()) - f.altura / 2 + f.canto) - f.canto;
    case Tipo::Cone: {
        const double r = std::hypot(p.x(), p.y()), h = f.altura / 2;
        const double inclina = (f.raio - f.raio2) / f.altura;                     // how fast the side closes
        const double lado    = (r - (f.raio + f.raio2) / 2 + p.z() * inclina) / std::sqrt(1 + inclina * inclina);
        return std::max(lado, std::abs(p.z()) - h);
    }
    case Tipo::Toro: return std::hypot(std::hypot(p.x(), p.y()) - f.raio, p.z()) - f.raio2;
    default: return 1e300;
    }
}

double minimo_macio(double a, double b, double k)
{
    if (k <= 0) return std::min(a, b);
    const double h = std::max(k - std::abs(a - b), 0.0) / k;
    return std::min(a, b) - h * h * k / 4;
}

struct Pronta { Forma f; Matrix3d volta; };

std::vector<Pronta> preparar(const std::vector<Forma>& formas)
{
    std::vector<Pronta> out;
    for (const Forma& f : formas) out.push_back({f, rotacao(f.giro).transpose()});
    return out;
}

double campo(const std::vector<Pronta>& fs, const Vec3d& p)
{
    double d = 1e300;
    for (const Pronta& x : fs) {
        double v = uma(x.f, x.volta, p);
        if (x.f.espelhar) v = std::min(v, uma(x.f, x.volta, Vec3d(-p.x(), p.y(), p.z())));
        if (x.f.corta) d = -minimo_macio(-d, v, x.f.misturar);
        else           d = d > 1e299 ? v : minimo_macio(d, v, x.f.misturar);
    }
    return d;
}

std::string conferir(const Forma& f, size_t i)
{
    const std::string onde = "forma " + std::to_string(i + 1) + ": ";
    auto finito = [](const Vec3d& v) { return v.allFinite() && v.cwiseAbs().maxCoeff() < 2000; };
    if (!finito(f.centro) || !finito(f.tamanho) || !f.giro.allFinite()) return onde + "medida inválida";
    for (double v : {f.raio, f.raio2, f.altura, f.canto, f.misturar})
        if (!std::isfinite(v) || v < 0 || v > 2000) return onde + "medida inválida";
    switch (f.tipo) {
    case Tipo::Bola: if (f.raio <= 0) return onde + "a bola precisa de 'raio'"; break;
    case Tipo::Elipsoide:
    case Tipo::Caixa:
        if (f.tamanho.minCoeff() <= 0) return onde + "precisa de 'tamanho' [x, y, z]";
        if (f.canto > f.tamanho.minCoeff() / 2) return onde + "'canto' passa da metade do menor lado";
        break;
    case Tipo::Cilindro:
        if (f.raio <= 0 || f.altura <= 0) return onde + "o cilindro precisa de 'raio' e 'altura'";
        if (f.canto > std::min(f.raio, f.altura / 2)) return onde + "'canto' grande demais para o cilindro";
        break;
    case Tipo::Cone:
        if (f.altura <= 0 || f.raio + f.raio2 <= 0) return onde + "o cone precisa de 'raio' (embaixo), 'raio2' (em cima) e 'altura'";
        break;
    case Tipo::Toro:
        if (f.raio <= 0 || f.raio2 <= 0) return onde + "o toro precisa de 'raio' (do anel) e 'raio2' (metade da grossura)";
        break;
    case Tipo::Tubo:
        if (f.pontos.size() < 2 || f.pontos.size() > 200) return onde + "o tubo precisa de 2 a 200 'pontos'";
        if (f.raios.size() != 1 && f.raios.size() != f.pontos.size()) return onde + "'raios' precisa de um valor, ou um para cada ponto";
        for (const Vec3d& p : f.pontos) if (!finito(p)) return onde + "ponto inválido";
        for (double r : f.raios) if (!std::isfinite(r) || r <= 0 || r > 2000) return onde + "raio inválido";
        break;
    }
    return {};
}

void envolver(const Forma& f, Vec3d& mn, Vec3d& mx)
{
    auto por = [&](const Vec3d& c, double r) {
        mn = mn.cwiseMin(c - Vec3d::Constant(r));
        mx = mx.cwiseMax(c + Vec3d::Constant(r));
        if (f.espelhar) { const Vec3d e(-c.x(), c.y(), c.z()); mn = mn.cwiseMin(e - Vec3d::Constant(r)); mx = mx.cwiseMax(e + Vec3d::Constant(r)); }
    };
    switch (f.tipo) {
    case Tipo::Bola: por(f.centro, f.raio); break;
    case Tipo::Toro: por(f.centro, f.raio + f.raio2); break;
    case Tipo::Tubo: for (size_t i = 0; i < f.pontos.size(); ++i) por(f.pontos[i], raio_no(f, i)); break;
    default: {   // a rotated box around the shape
        const double r = std::max(f.raio, f.raio2);
        const Vec3d  h = f.tipo == Tipo::Elipsoide || f.tipo == Tipo::Caixa ? Vec3d(f.tamanho / 2) : Vec3d(r, r, f.altura / 2);
        const Matrix3d m = rotacao(f.giro);
        for (int c = 0; c < 8; ++c)
            por(f.centro + m * Vec3d(c & 1 ? h.x() : -h.x(), c & 2 ? h.y() : -h.y(), c & 4 ? h.z() : -h.z()), 0);
    }
    }
}

Resultado falha(const std::string& e) { Resultado r; r.erro = e; return r; }

Resultado fazer(const Pedido& p)
{
    if (p.formas.empty()) return falha("mande pelo menos uma forma");
    if (p.formas.size() > 200) return falha("até 200 formas por vez");
    if (p.formas.front().corta) return falha("a primeira forma precisa somar: não há o que cortar ainda");
    Vec3d  mn = Vec3d::Constant(1e300), mx = -mn;
    double sobra = 0;
    for (size_t i = 0; i < p.formas.size(); ++i) {
        if (const std::string e = conferir(p.formas[i], i); !e.empty()) return falha(e);
        if (p.formas[i].corta) continue;
        envolver(p.formas[i], mn, mx);
        sobra = std::max(sobra, p.formas[i].misturar / 4);       // a soft union swells by a quarter of its reach at most
    }
    mn -= Vec3d::Constant(sobra);
    mx += Vec3d::Constant(sobra);
    if (p.base_plana && mn.z() < 0) mn.z() = std::min(0.0, mx.z());
    const Vec3d tam = mx - mn;
    if (tam.minCoeff() <= 0) return falha("a base plana corta a forma inteira: ela está toda abaixo de Z = 0");
    if (tam.maxCoeff() > 1000) return falha("forma maior que 1000 mm");

    Resultado    r;
    const double limite = std::cbrt((tam.x() * tam.y() * tam.z()) / 4.0e6);      // 4 million samples at most
    r.detalhe = p.detalhe > 0 ? p.detalhe : std::max(tam.maxCoeff() / 130, 0.15);
    if (r.detalhe < std::max(limite, tam.maxCoeff() / 600)) {
        r.detalhe = std::max(limite, tam.maxCoeff() / 600);
        if (p.detalhe > 0) r.avisos.push_back("detalhe fino demais para o tamanho: usei " + std::to_string(r.detalhe).substr(0, 4) + " mm");
    }
    const double       h = r.detalhe;
    // A flat base is cut out of the finished mesh, so the shape goes on 3 cells below it.
    const bool         cortar = p.base_plana && mn.z() <= 0;
    const double       fundo  = mn.z() - 3 * h;
    const Vec3d        o = mn - Vec3d(1.5 * h, 1.5 * h, cortar ? 4.5 * h : 1.5 * h);
    const std::array<int, 3> n{{int(std::ceil(tam.x() / h)) + 4, int(std::ceil(tam.y() / h)) + 4, int(std::ceil(tam.z() / h)) + (cortar ? 7 : 4)}};
    const size_t       nx = size_t(n[0]), ny = size_t(n[1]), nz = size_t(n[2]);
    const std::vector<Pronta> fs = preparar(p.formas);
    std::vector<float> v(nx * ny * nz);
    auto no = [&](size_t i, size_t j, size_t k) { return Vec3d(o + Vec3d(double(i), double(j), double(k)) * h); };
    tbb::parallel_for(tbb::blocked_range<size_t>(0, nz), [&](const tbb::blocked_range<size_t>& f) {
        for (size_t k = f.begin(); k != f.end(); ++k)
            for (size_t j = 0; j < ny; ++j)
                for (size_t i = 0; i < nx; ++i) {
                    const Vec3d q = no(i, j, k);
                    double      d = campo(fs, q);
                    if (cortar) d = std::max(d, fundo - q.z());
                    v[(k * ny + j) * nx + i] = float(d);
                }
    });
    if (p.cancelar && p.cancelar()) return falha("cancelado");

    // Marching tetrahedra: each cell is cut in six along its main diagonal, always the same way, so neighbours agree
    // on every edge and the surface closes by construction.
    static const int ordem[6][3] = {{0, 1, 2}, {0, 2, 1}, {1, 0, 2}, {1, 2, 0}, {2, 0, 1}, {2, 1, 0}};
    std::unordered_map<uint64_t, int> arestas;
    arestas.reserve(size_t(4 * (nx * ny + ny * nz + nx * nz)));
    indexed_triangle_set& m = r.malha;
    auto vertice = [&](const std::array<size_t, 3>& a, const std::array<size_t, 3>& b, double va, double vb) {   // a = the lower corner
        const uint64_t id  = (uint64_t((a[2] * ny + a[1]) * nx + a[0]) << 3) | uint64_t((b[0] - a[0]) | (b[1] - a[1]) << 1 | (b[2] - a[2]) << 2);
        const auto     ins = arestas.emplace(id, int(m.vertices.size()));
        if (ins.second) {
            const double t = std::clamp(va / (va - vb), 0.03, 0.97);
            m.vertices.push_back(Vec3d(no(a[0], a[1], a[2]) * (1 - t) + no(b[0], b[1], b[2]) * t).cast<float>());
        }
        return ins.first->second;
    };
    for (size_t k = 0; k + 1 < nz; ++k)
        for (size_t j = 0; j + 1 < ny; ++j)
            for (size_t i = 0; i + 1 < nx; ++i) {
                bool dentro = false, fora = false;
                for (size_t c = 0; c < 8; ++c) (v[((k + (c >> 2)) * ny + j + ((c >> 1) & 1)) * nx + i + (c & 1)] < 0 ? dentro : fora) = true;
                if (!dentro || !fora) continue;
                for (const auto& ord : ordem) {
                    std::array<std::array<size_t, 3>, 4> q;
                    std::array<double, 4>                d;
                    q[0] = {{i, j, k}};
                    for (int s = 0; s < 3; ++s) { q[size_t(s + 1)] = q[size_t(s)]; ++q[size_t(s + 1)][size_t(ord[s])]; }
                    std::array<int, 4> den, fo;
                    int nd = 0, nf = 0;
                    for (int s = 0; s < 4; ++s) {
                        const auto& a = q[size_t(s)];
                        d[size_t(s)]  = v[(a[2] * ny + a[1]) * nx + a[0]];
                        if (d[size_t(s)] < 0) den[size_t(nd++)] = s; else fo[size_t(nf++)] = s;
                    }
                    if (nd == 0 || nf == 0) continue;
                    auto ve = [&](int a, int b) { if (a > b) std::swap(a, b); return vertice(q[size_t(a)], q[size_t(b)], d[size_t(a)], d[size_t(b)]); };
                    Vec3d para_fora = Vec3d::Zero();
                    for (int s = 0; s < nf; ++s) for (int x = 0; x < 3; ++x) para_fora[x] += double(q[size_t(fo[size_t(s)])][size_t(x)]) / nf;
                    for (int s = 0; s < nd; ++s) for (int x = 0; x < 3; ++x) para_fora[x] -= double(q[size_t(den[size_t(s)])][size_t(x)]) / nd;
                    auto tri = [&](int a, int b, int c) {
                        const Vec3f &A = m.vertices[size_t(a)], &B = m.vertices[size_t(b)], &C = m.vertices[size_t(c)];
                        const Vec3f  nn = (B - A).cross(C - A);
                        if (nn.cast<double>().dot(para_fora) < 0) std::swap(b, c);
                        m.indices.emplace_back(a, b, c);
                    };
                    if (nd == 1)      tri(ve(den[0], fo[0]), ve(den[0], fo[1]), ve(den[0], fo[2]));
                    else if (nf == 1) tri(ve(fo[0], den[0]), ve(fo[0], den[1]), ve(fo[0], den[2]));
                    else {
                        const int a = ve(den[0], fo[0]), b = ve(den[0], fo[1]), c = ve(den[1], fo[1]), e = ve(den[1], fo[0]);
                        tri(a, b, c);
                        tri(a, c, e);
                    }
                }
            }
    if (m.indices.empty()) return falha("nada sobrou: os cortes tiraram a forma inteira, ou ela é menor que o detalhe");
    if (p.cancelar && p.cancelar()) return falha("cancelado");

    const int alvo = std::clamp(p.triangulos, 200, 40000);
    if (int(m.indices.size()) > alvo) its_quadric_edge_collapse(m, uint32_t(alvo));
    its_compactify_vertices(m);
    if (cortar) {
        for (stl_vertex& q : m.vertices) if (std::abs(q.z()) < 0.1 * h) q.z() = 0;   // no slivers along the cut
        indexed_triangle_set cima;
        cut_mesh(m, 0.f, &cima, nullptr);
        its_merge_vertices(cima);
        its_remove_degenerate_faces(cima);
        its_compactify_vertices(cima);
        m = std::move(cima);
        if (m.indices.empty()) return falha("a base plana corta a forma inteira: ela está toda abaixo de Z = 0");
    }
    if (its_num_open_edges(m) != 0) return falha("a superfície não fechou: tente outro 'detalhe'");
    r.pedacos = int(its_number_of_patches(m));
    r.volume  = its_volume(m);
    if (r.pedacos > 1) r.avisos.push_back("ficaram " + std::to_string(r.pedacos) + " superfícies separadas: há formas que não se tocam, ou um vazio por dentro");
    r.ok = true;
    return r;
}

} // namespace

bool tipo_de_nome(const std::string& nome, Tipo& out)
{
    for (const Nome& n : kTipos)
        if (nome == n.nome) { out = n.tipo; return true; }
    return false;
}

const char* nomes_dos_tipos() { return "bola, elipsoide, caixa, cilindro, cone, toro, tubo"; }

double distancia(const std::vector<Forma>& formas, const Vec3d& p) { return campo(preparar(formas), p); }

TopoDS_Shape corpo(const indexed_triangle_set& malha)
{
    GeometryEngine::MeshBrepStats st;
    const TopoDS_Shape            s = GeometryEngine::mesh_to_brep(malha, 1e-5, 0, st);
    if (s.IsNull() || !st.is_solid) throw std::runtime_error("a escultura não virou um sólido: tente outro 'detalhe' ou menos triângulos");
    // Merge the flat base only: joining almost flat neighbours elsewhere would bend faces that must stay planes.
    TopTools_IndexedMapOfShape es;
    TopExp::MapShapes(s, TopAbs_EDGE, es);
    try {
        ShapeUpgrade_UnifySameDomain u(s, false, true, false);
        bool                         algum = false;
        for (int i = 1; i <= es.Extent(); ++i) {
            const TopoDS_Edge& e = TopoDS::Edge(es(i));
            const double       a = BRep_Tool::Pnt(TopExp::FirstVertex(e)).Z(), b = BRep_Tool::Pnt(TopExp::LastVertex(e)).Z();
            if (std::abs(a) < 1e-9 && std::abs(b) < 1e-9) algum = true;
            else u.KeepShape(e);
        }
        if (algum) {
            u.Build();
            if (const TopoDS_Shape r = u.Shape(); !r.IsNull() && BRepCheck_Analyzer(r).IsValid()) return r;
        }
    } catch (const Standard_Failure&) {   // the merge is a comfort: the body below is already right
    }
    return s;
}

Resultado esculpir(const Pedido& p)
{
    try {
        return fazer(p);
    } catch (const std::bad_alloc&) {
        return falha("memória insuficiente: use um 'detalhe' maior");
    } catch (const std::exception& e) {
        return falha(e.what());
    }
}

}} // namespace Slic3r::CadEscultura
