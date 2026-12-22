#include "libslic3r/CAD/CadMecanica.hpp"

#include "libslic3r/CAD/CadDocument.hpp"
#include "libslic3r/CAD/GeometryEngine.hpp"
#include "libslic3r/TriangleMesh.hpp"

#include <BRepAdaptor_Curve.hxx>
#include <BRepAdaptor_Surface.hxx>
#include <BRepGProp.hxx>
#include <GCPnts_AbscissaPoint.hxx>
#include <GCPnts_QuasiUniformDeflection.hxx>
#include <GProp_GProps.hxx>
#include <ShapeUpgrade_UnifySameDomain.hxx>
#include <Standard_Failure.hxx>
#include <TopAbs.hxx>
#include <TopExp_Explorer.hxx>
#include <TopoDS.hxx>
#include <gp_Circ.hxx>
#include <gp_Pln.hxx>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <set>
#include <stdexcept>

namespace Slic3r { namespace CadMecanica {

namespace {

constexpr double kPi = 3.14159265358979323846;

double inv(double a) { return std::tan(a) - a; }
double rad(double g) { return g * kPi / 180.0; }
Vec2d  polar(double r, double a) { return Vec2d(r * std::cos(a), r * std::sin(a)); }

SketchEntity linha(const Vec2d& a, const Vec2d& b)
{
    SketchEntity e;
    e.type = SketchEntity::Type::Line;
    e.p0 = a;
    e.p1 = b;
    return e;
}

// Arc around (0,0) from angle a to angle b, with the exact end points of its neighbours.
SketchEntity arco(double r, double a, double b, const Vec2d& p0, const Vec2d& p1)
{
    SketchEntity e;
    e.type = SketchEntity::Type::Arc;
    e.radius = r;
    e.start_angle = a;
    e.end_angle = b;
    e.p0 = p0;
    e.p1 = p1;
    return e;
}

SketchEntity circulo(double r)
{
    SketchEntity e;
    e.type = SketchEntity::Type::Circle;
    e.radius = r;
    return e;
}

SketchEntity bezier(const std::array<Vec2d, 4>& p)
{
    SketchEntity e;
    e.type = SketchEntity::Type::BSpline;
    e.ctrl.assign(p.begin(), p.end());
    e.p0 = p[0];
    e.p1 = p[3];
    return e;
}

std::array<Vec2d, 4> ao_contrario(const std::array<Vec2d, 4>& p) { return {{p[3], p[2], p[1], p[0]}}; }

// The involute of the base circle rb between the radii r0 and r1, turned so that at the radius R it stands at the
// angle ang(R) = fim - (inv(aR)) * lado, written as cubic Beziers. Parameter u = t*t (t = roll angle): the curve's
// speed is then rb/2 at the base circle instead of zero, so the Hermite ends are well defined there too.
std::vector<std::array<Vec2d, 4>> evolvente(double rb, double r0, double r1, double giro, double lado)
{
    auto roll = [rb](double r) { return std::sqrt(std::max(0.0, (r / rb) * (r / rb) - 1.0)); };
    const double u0 = std::pow(roll(r0), 2), u1 = std::pow(roll(r1), 2);
    auto gira = [&](double x, double y) {
        y *= lado;
        const double c = std::cos(giro), s = std::sin(giro);
        return Vec2d(c * x - s * y, s * x + c * y);
    };
    auto ponto = [&](double u) {
        const double t = std::sqrt(u);
        return gira(rb * (std::cos(t) + t * std::sin(t)), rb * (std::sin(t) - t * std::cos(t)));
    };
    auto deriv = [&](double u) { const double t = std::sqrt(u); return gira(rb / 2 * std::cos(t), rb / 2 * std::sin(t)); };
    std::vector<std::array<Vec2d, 4>> out;
    constexpr int kPartes = 2;
    for (int i = 0; i < kPartes; ++i) {
        const double a = u0 + (u1 - u0) * i / kPartes, b = u0 + (u1 - u0) * (i + 1) / kPartes, h = (b - a) / 3;
        out.push_back({{ponto(a), Vec2d(ponto(a) + deriv(a) * h), Vec2d(ponto(b) - deriv(b) * h), ponto(b)}});
    }
    for (int i = 1; i < kPartes; ++i) out[size_t(i)][0] = out[size_t(i) - 1][3];   // the very same joint
    return out;
}

struct Raios { double primitivo, base, topo, raiz, meio; };   // meio = half the tooth's angle at the pitch circle

// The internal gear is the outline of an external one with the teeth's height swapped and the gap wider, so that the
// ring's own teeth come out thinner by the clearance.
Raios raios(const Engrenagem& e)
{
    const bool   interna = e.tipo == TipoEngrenagem::Interna;
    const double r       = e.modulo * e.dentes / 2;
    Raios        x;
    x.primitivo = r;
    x.base      = r * std::cos(rad(e.angulo_pressao));
    x.topo      = r + e.modulo * (interna ? 1.25 : 1.0);
    x.raiz      = r - e.modulo * (interna ? 1.0 : 1.25);
    x.meio      = (kPi * e.modulo / 2 + (interna ? e.folga : -e.folga)) / (2 * r);
    return x;
}

void conferir(const Engrenagem& e)
{
    if (!(e.modulo >= 0.3 && e.modulo <= 50)) throw std::runtime_error("engrenagem: o módulo vai de 0,3 a 50 mm");
    if (e.dentes < 1 || e.dentes > 400) throw std::runtime_error("engrenagem: de 1 a 400 dentes");
    if (e.tipo == TipoEngrenagem::Externa && e.dentes < 8) throw std::runtime_error("engrenagem: no mínimo 8 dentes");
    if (e.tipo == TipoEngrenagem::Interna && e.dentes < 20) throw std::runtime_error("engrenagem interna: no mínimo 20 dentes");
    if (!(e.angulo_pressao >= 14 && e.angulo_pressao <= 30)) throw std::runtime_error("engrenagem: ângulo de pressão de 14 a 30 graus");
    if (e.folga < 0 || e.folga > 0.4 * e.modulo) throw std::runtime_error("engrenagem: a folga vai de 0 a 0,4 x o módulo");
    if (e.furo < 0 || e.borda < 0) throw std::runtime_error("engrenagem: furo e borda não podem ser negativos");
}

} // namespace

double distancia_entre_eixos(double modulo, int a, int b, bool b_interna)
{
    return modulo * (b_interna ? std::abs(b - a) : a + b) / 2;
}

// B has a tooth facing A when it has one at half a turn, that is, with an even number of teeth.
double giro_do_par(int dentes_b, bool a_interna) { return a_interna || dentes_b % 2 != 0 ? 0.0 : 180.0 / dentes_b; }

MedidasEngrenagem medidas_da_engrenagem(const Engrenagem& e)
{
    conferir(e);
    MedidasEngrenagem m;
    m.passo = kPi * e.modulo;
    if (e.tipo == TipoEngrenagem::Cremalheira) {
        const double corpo = e.borda > 0 ? e.borda : 2 * e.modulo;
        m.diametro_externo = e.modulo * 2.25 + corpo;   // total height
        return m;
    }
    const Raios r        = raios(e);
    m.diametro_primitivo = 2 * r.primitivo;
    m.diametro_base      = 2 * r.base;
    if (e.tipo == TipoEngrenagem::Externa) {
        m.diametro_externo = 2 * r.topo;
        m.diametro_raiz    = 2 * r.raiz;
        if (e.furo > 0 && e.furo / 2 > r.raiz - 0.8)
            throw std::runtime_error("engrenagem: o furo não deixa parede até a raiz dos dentes (diâmetro da raiz " +
                                     std::to_string(2 * r.raiz).substr(0, 6) + " mm)");
        if (e.dentes < 17)
            m.avisos.push_back("com menos de 17 dentes o pé do dente fica fraco e pode raspar numa engrenagem grande; prefira 17 ou mais");
    } else {
        m.diametro_raiz    = 2 * r.topo;                // the bottom of the ring's gaps
        m.diametro_externo = e.borda > 0 ? e.borda : 2 * r.topo + 4 * e.modulo;
        if (m.diametro_externo / 2 < r.topo + 0.8)
            throw std::runtime_error("engrenagem interna: o diâmetro externo precisa passar de " +
                                     std::to_string(2 * r.topo + 1.6).substr(0, 6) + " mm");
        m.avisos.push_back("a engrenagem de dentro precisa ter pelo menos 10 dentes a menos que a coroa");
    }
    if (e.modulo < 1)
        m.avisos.push_back("módulo abaixo de 1 mm: com bico de 0,4 mm os dentes saem fracos; prefira 1,5 mm ou mais");
    return m;
}

std::vector<SketchEntity> perfil_da_engrenagem(const Engrenagem& e)
{
    const MedidasEngrenagem   md = medidas_da_engrenagem(e);
    std::vector<SketchEntity> out;

    if (e.tipo == TipoEngrenagem::Cremalheira) {
        const double t = std::tan(rad(e.angulo_pressao)), m = e.modulo, p = kPi * m;
        const double topo = m, raiz = -1.25 * m, base = raiz - (e.borda > 0 ? e.borda : 2 * m);
        const double meio = (p / 2 - e.folga) / 2;       // half thickness on the pitch line
        std::vector<Vec2d> v;
        const double x0 = -p * e.dentes / 2;
        v.emplace_back(x0, base);
        v.emplace_back(x0, raiz);
        for (int i = 0; i < e.dentes; ++i) {
            const double c = x0 + p * (i + 0.5);
            v.emplace_back(c - meio - 1.25 * m * t, raiz);
            v.emplace_back(c - meio + m * t, topo);
            v.emplace_back(c + meio - m * t, topo);
            v.emplace_back(c + meio + 1.25 * m * t, raiz);
        }
        v.emplace_back(-x0, raiz);
        v.emplace_back(-x0, base);
        for (size_t i = 0; i < v.size(); ++i) out.push_back(linha(v[i], v[(i + 1) % v.size()]));
        return out;
    }

    const Raios  r     = raios(e);
    const double a     = rad(e.angulo_pressao);
    const double passo = 2 * kPi / e.dentes;
    const double r0    = std::max(r.base, r.raiz);
    // Half angle of the tooth at the radius R: psi(R) = meio + inv(a) - inv(acos(rb/R)).
    const double psi_base = r.meio + inv(a);
    auto psi = [&](double R) { return psi_base - inv(std::acos(std::min(1.0, r.base / R))); };
    if (psi(r.topo) * r.topo < 0.02) throw std::runtime_error("engrenagem: o dente termina em ponta; use mais dentes ou outro ângulo de pressão");
    if (psi(r0) >= passo / 2 - 1e-4) throw std::runtime_error("engrenagem: os dentes se encostam na raiz; aumente a folga ou os dentes");

    std::vector<std::array<Vec2d, 4>> um, dois;   // the two flanks of tooth 0: root to tip on -Y, and on +Y
    um   = evolvente(r.base, r0, r.topo, -psi_base, 1.0);
    dois = evolvente(r.base, r0, r.topo, psi_base, -1.0);
    auto girar = [](std::array<Vec2d, 4> p, double g) {
        const double c = std::cos(g), s = std::sin(g);
        for (Vec2d& v : p) v = Vec2d(c * v.x() - s * v.y(), s * v.x() + c * v.y());
        return p;
    };
    const bool perna = r.base > r.raiz + 1e-6;     // a radial leg from the base circle down to the root
    auto pe = [&](int dente, double lado) {        // where the tooth meets the root circle
        const double g = passo * dente + lado * psi(r0);
        return perna ? polar(r.raiz, g) : girar(lado < 0 ? um[0] : dois[0], passo * dente)[0];
    };
    for (int i = 0; i < e.dentes; ++i) {
        const double g  = passo * i;
        const auto   sobe0 = girar(um[0], g);
        if (perna) out.push_back(linha(pe(i, -1), sobe0[0]));
        Vec2d fim_sobe = sobe0[0], ini_desce;
        for (const auto& b : um) {
            auto q = girar(b, g);
            out.push_back(bezier(q));
            fim_sobe = q[3];
        }
        ini_desce = girar(dois.back(), g)[3];
        out.push_back(arco(r.topo, g - psi(r.topo), g + psi(r.topo), fim_sobe, ini_desce));
        for (size_t k = dois.size(); k-- > 0;) out.push_back(bezier(ao_contrario(girar(dois[k], g))));
        if (perna) out.push_back(linha(girar(dois[0], g)[0], pe(i, 1)));
        out.push_back(arco(r.raiz, g + psi(r0), g + passo - psi(r0), pe(i, 1), pe((i + 1) % e.dentes, -1)));
    }
    if (e.tipo == TipoEngrenagem::Externa) {
        if (e.furo > 0) out.push_back(circulo(e.furo / 2));
    } else {
        out.push_back(circulo(md.diametro_externo / 2));
    }
    return out;
}

// ---- joints ------------------------------------------------------------------------------------------------

std::vector<int> corpos_levados(const std::vector<Junta>& juntas, int corpo_movel)
{
    std::vector<int> out{corpo_movel};
    for (size_t i = 0; i < out.size(); ++i)
        for (const Junta& j : juntas)
            if (j.corpo_fixo == out[i] && j.corpo_movel >= 0 && std::find(out.begin(), out.end(), j.corpo_movel) == out.end())
                out.push_back(j.corpo_movel);
    return out;
}

Transform3d pose_da_junta(const Junta& j, double giro_graus, double curso_mm)
{
    const Vec3d z = j.eixo.normalized();
    Transform3d t = Transform3d::Identity();
    t.translate(z * curso_mm);
    t.translate(j.origem);
    t.rotate(Eigen::AngleAxisd(rad(giro_graus), z));
    t.translate(-j.origem);
    return t;
}

std::vector<Vec3d> explodir(const std::vector<Caixa>& caixas, const std::vector<Junta>& juntas, double fator)
{
    std::vector<Vec3d> out(caixas.size(), Vec3d::Zero());
    Vec3d mn = Vec3d::Constant(1e300), mx = Vec3d::Constant(-1e300);
    int   n = 0;
    for (const Caixa& c : caixas)
        if (!c.vazia) { mn = mn.cwiseMin(c.min); mx = mx.cwiseMax(c.max); ++n; }
    if (n < 2 || !(fator > 0)) return out;
    const Vec3d  meio  = (mn + mx) / 2;
    const double diag  = (mx - mn).norm();

    // How far to go along `dir` for the box `b` to clear the box `a` it was assembled with.
    auto saida = [](const Caixa& a, const Caixa& b, const Vec3d& dir) {
        const Vec3d ha = (a.max - a.min) / 2, hb = (b.max - b.min) / 2;
        const double alcance = (ha + hb).dot(dir.cwiseAbs());
        const double ja      = ((b.min + b.max) / 2 - (a.min + a.max) / 2).dot(dir);
        return std::max(0.0, alcance - ja);
    };
    std::vector<char> feito(caixas.size(), 0);
    // Bodies on joints, base first, each measured from where the one it sits on went.
    for (size_t volta = 0; volta <= juntas.size(); ++volta)
        for (const Junta& j : juntas) {
            const int b = j.corpo_movel, a = j.corpo_fixo;
            if (b < 0 || b >= int(caixas.size()) || feito[size_t(b)] || caixas[size_t(b)].vazia) continue;
            const bool a_vale  = a >= 0 && a < int(caixas.size()) && !caixas[size_t(a)].vazia;
            const bool a_junta = a_vale && std::any_of(juntas.begin(), juntas.end(), [a](const Junta& k) { return k.corpo_movel == a; });
            if (a_junta && !feito[size_t(a)] && volta < juntas.size()) continue;
            Vec3d d = j.eixo.normalized();
            const Vec3d de = a_vale ? Vec3d((caixas[size_t(a)].min + caixas[size_t(a)].max) / 2) : meio;
            const double s = ((caixas[size_t(b)].min + caixas[size_t(b)].max) / 2 - de).dot(d);
            if (s < -1e-6 || (std::abs(s) <= 1e-6 && d.z() < 0)) d = -d;
            const double anda = a_vale ? saida(caixas[size_t(a)], caixas[size_t(b)], d) + 0.08 * diag : 0.5 * diag;
            out[size_t(b)]    = (a_vale ? out[size_t(a)] : Vec3d(Vec3d::Zero())) + d * anda * fator;
            feito[size_t(b)]  = 1;
        }
    // The others move away from the middle. One that sits right at the middle stays; it is the core.
    for (size_t b = 0; b < caixas.size(); ++b) {
        if (feito[b] || caixas[b].vazia) continue;
        const Vec3d d = (caixas[b].min + caixas[b].max) / 2 - meio;
        // a body that has something mounted on it is a base: it stays where it is
        const bool base = std::any_of(juntas.begin(), juntas.end(), [b](const Junta& j) { return j.corpo_fixo == int(b); });
        if (!base) out[b] = d * fator;
    }
    return out;
}

std::vector<Junta> juntas_do_documento(const CadDocument& doc, const std::vector<Transform3d>& xf)
{
    const std::vector<CadDocument::DatumCoordSys> ordem = doc.resolve_datum_coordsys();   // enabled ones, in order
    std::vector<int> qual(doc.features.size(), -1);
    int              k = 0;
    for (size_t i = 0; i < doc.features.size(); ++i)
        if (doc.features[i].type == CadFeatureType::CoordSys && doc.features[i].enabled && k < int(ordem.size())) qual[i] = k++;
    std::vector<Junta> out;
    for (size_t i = 0; i < doc.features.size(); ++i) {
        const CadFeature& f = doc.features[i];
        if (f.type != CadFeatureType::Mate || !f.enabled) continue;
        if (f.mate_cs_a < 0 || f.mate_cs_b < 0 || f.mate_cs_a >= int(doc.features.size()) || f.mate_cs_b >= int(doc.features.size())) continue;
        const int a = doc.features[size_t(f.mate_cs_a)].coordsys_body, b = doc.features[size_t(f.mate_cs_b)].coordsys_body;
        if (b < 0 || b >= int(doc.bodies.size()) || qual[size_t(f.mate_cs_a)] < 0) continue;
        const CadDocument::DatumCoordSys& cs = ordem[size_t(qual[size_t(f.mate_cs_a)])];
        Junta j;
        j.feature     = int(i);
        j.tipo        = f.mate_kind;
        j.corpo_fixo  = a;
        j.corpo_movel = b;
        j.origem      = cs.origin;
        j.eixo        = cs.x.cross(cs.y).normalized();
        if (a >= 0 && a < int(xf.size())) {
            j.origem = xf[size_t(a)] * j.origem;
            j.eixo   = (xf[size_t(a)].linear() * j.eixo).normalized();
        }
        out.push_back(j);
    }
    return out;
}

std::vector<Transform3d> poses_de_vista(const CadDocument& doc, const std::vector<Transform3d>& xf, const Pose& p)
{
    std::vector<Transform3d> out(doc.bodies.size(), Transform3d::Identity());
    for (size_t b = 0; b < out.size() && b < xf.size(); ++b) out[b] = xf[b];
    const std::vector<Junta> juntas = juntas_do_documento(doc, xf);
    if (p.junta >= 0) {
        const auto j = std::find_if(juntas.begin(), juntas.end(), [&](const Junta& k) { return k.feature == p.junta; });
        if (j == juntas.end()) throw std::runtime_error("o recurso " + std::to_string(p.junta) + " não é uma junta (Encaixe) deste design");
        if (p.giro != 0 && j->tipo != 2 && j->tipo != 4) throw std::runtime_error("esta junta não gira");
        if (p.curso != 0 && j->tipo != 3 && j->tipo != 4) throw std::runtime_error("esta junta não corre");
        const Transform3d t = pose_da_junta(*j, p.giro, p.curso);
        for (int b : corpos_levados(juntas, j->corpo_movel))
            if (b != j->corpo_fixo && b < int(out.size())) out[size_t(b)] = t * out[size_t(b)];
    }
    if (p.explodir > 0) {
        std::vector<Caixa> caixas(out.size());
        for (size_t b = 0; b < out.size() && b < doc.display_body_meshes.size(); ++b)
            for (const stl_vertex& v : doc.display_body_meshes[b].its.vertices) {
                const Vec3d q = out[b] * v.cast<double>();
                Caixa&      c = caixas[b];
                c.min = c.vazia ? q : Vec3d(c.min.cwiseMin(q));
                c.max = c.vazia ? q : Vec3d(c.max.cwiseMax(q));
                c.vazia = false;
            }
        const std::vector<Vec3d> d = explodir(caixas, juntas, p.explodir);
        for (size_t b = 0; b < out.size(); ++b) out[b].pretranslate(d[b]);
    }
    return out;
}

// ---- flat parts --------------------------------------------------------------------------------------------

namespace {

double area_de(const TopoDS_Shape& s) { GProp_GProps g; BRepGProp::SurfaceProperties(s, g); return std::abs(g.Mass()); }

Vec3d v3(const gp_Pnt& p) { return Vec3d(p.X(), p.Y(), p.Z()); }

// Points along an edge, in the wire's direction, exact at the ends of straight lines.
std::vector<Vec3d> pontos_da_aresta(const TopoDS_Edge& ed, double flecha)
{
    std::vector<Vec3d> out;
    BRepAdaptor_Curve  c(ed);
    if (c.GetType() == GeomAbs_Line) {
        out = {v3(c.Value(c.FirstParameter())), v3(c.Value(c.LastParameter()))};
    } else {
        GCPnts_QuasiUniformDeflection q(c, flecha);
        if (q.IsDone())
            for (int i = 1; i <= q.NbPoints(); ++i) out.push_back(v3(q.Value(i)));
    }
    return out;
}

} // namespace

Chapa medir_chapa(const TopoDS_Shape& original)
{
    Chapa c;
    if (original.IsNull()) { c.motivo = "corpo vazio"; return c; }
    // Parts joined with a union keep the seam: the same flat side in two or three faces. Merge them (on a copy).
    TopoDS_Shape corpo = original;
    try {
        ShapeUpgrade_UnifySameDomain u(original, true, true, false);
        u.Build();
        if (!u.Shape().IsNull()) corpo = u.Shape();
    } catch (const Standard_Failure&) {   // keep the shape as it came
    }
    GProp_GProps gv;
    BRepGProp::VolumeProperties(corpo, gv);
    const double volume = std::abs(gv.Mass());
    if (volume < 1e-6) { c.motivo = "não é um sólido fechado"; return c; }

    struct Plana { TopoDS_Face f; double area; gp_Dir n; gp_Pnt p; };
    std::vector<Plana> planas;
    for (TopExp_Explorer ex(corpo, TopAbs_FACE); ex.More(); ex.Next()) {
        const TopoDS_Face   f = TopoDS::Face(ex.Current());
        BRepAdaptor_Surface s(f);
        if (s.GetType() != GeomAbs_Plane) continue;
        gp_Dir n = s.Plane().Axis().Direction();
        if (f.Orientation() == TopAbs_REVERSED) n.Reverse();
        planas.push_back({f, area_de(f), n, s.Plane().Location()});
    }
    std::sort(planas.begin(), planas.end(), [](const Plana& a, const Plana& b) { return a.area > b.area; });
    // The sheet's two sides: opposite, equal faces whose area times their distance is the whole volume.
    const Plana* lado = nullptr;
    for (size_t i = 0; i < planas.size() && i < 12 && lado == nullptr; ++i)
        for (size_t j = i + 1; j < planas.size() && j < 12; ++j) {
            if (planas[i].n.Dot(planas[j].n) > -0.99999) continue;
            if (std::abs(planas[i].area - planas[j].area) > 0.005 * planas[i].area) continue;
            const double t = std::abs(gp_Vec(planas[i].p, planas[j].p).Dot(gp_Vec(planas[i].n)));
            if (t < 1e-3 || std::abs(planas[i].area * t - volume) > 0.01 * volume) continue;
            lado        = &planas[i];
            c.espessura = t;
            break;
        }
    if (lado == nullptr) {
        c.motivo = "não é uma chapa de espessura única (tem rebaixo, relevo, chanfro ou parede inclinada)";
        return c;
    }
    c.face = lado->f;
    c.area = lado->area;

    // Contours, and the smallest rectangle among those lined up with a straight edge (or with the axes).
    const Vec3d n(lado->n.X(), lado->n.Y(), lado->n.Z());
    std::vector<Vec3d> pts, dirs;
    int                contornos = 0;
    for (TopExp_Explorer w(c.face, TopAbs_WIRE); w.More(); w.Next()) {
        ++contornos;
        for (TopExp_Explorer e(w.Current(), TopAbs_EDGE); e.More(); e.Next()) {
            const TopoDS_Edge  ed = TopoDS::Edge(e.Current());
            BRepAdaptor_Curve  cv(ed);
            c.corte += GCPnts_AbscissaPoint::Length(cv);
            const auto q = pontos_da_aresta(ed, 0.02);
            pts.insert(pts.end(), q.begin(), q.end());
            if (cv.GetType() == GeomAbs_Line && q.size() == 2 && (q[1] - q[0]).norm() > 1e-6 && dirs.size() < 400)
                dirs.push_back((q[1] - q[0]).normalized());
        }
    }
    c.furos = std::max(0, contornos - 1);
    if (pts.empty()) { c.motivo = "a face não tem contorno"; return c; }
    const Vec3d ref = std::abs(n.x()) < 0.9 ? Vec3d::UnitX() : Vec3d::UnitY();
    dirs.insert(dirs.begin(), Vec3d((ref - n * ref.dot(n)).normalized()));
    double melhor = 1e300;
    for (const Vec3d& d : dirs) {
        const Vec3d x = d, y = n.cross(x).normalized();
        double x0 = 1e300, x1 = -1e300, y0 = 1e300, y1 = -1e300;
        for (const Vec3d& p : pts) {
            x0 = std::min(x0, p.dot(x)); x1 = std::max(x1, p.dot(x));
            y0 = std::min(y0, p.dot(y)); y1 = std::max(y1, p.dot(y));
        }
        const double a = (x1 - x0) * (y1 - y0);
        if (a > melhor * (1 - 1e-6)) continue;
        melhor            = a;
        const double fora = pts[0].dot(n);
        if (x1 - x0 >= y1 - y0) {
            c.largura = x1 - x0; c.altura = y1 - y0;
            c.plano.x_axis = x; c.plano.y_axis = y;
            c.plano.origin = x * x0 + y * y0 + n * fora;
        } else {   // the long side along X: turn the frame a quarter, still right-handed about n
            c.largura = y1 - y0; c.altura = x1 - x0;
            c.plano.x_axis = y; c.plano.y_axis = -x;
            c.plano.origin = y * y0 - x * (-x1) + n * fora;
        }
        c.plano.normal = n;
    }
    c.plana = true;
    return c;
}

std::vector<ItemDeCorte> lista_de_corte(const std::vector<TopoDS_Shape>& corpos, std::vector<std::pair<int, std::string>>* fora)
{
    std::vector<ItemDeCorte> out;
    for (size_t i = 0; i < corpos.size(); ++i) {
        const Chapa c = medir_chapa(corpos[i]);
        if (!c.plana) {
            if (fora != nullptr) fora->emplace_back(int(i), c.motivo);
            continue;
        }
        auto perto = [](double a, double b, double tol) { return std::abs(a - b) <= tol; };
        auto it = std::find_if(out.begin(), out.end(), [&](const ItemDeCorte& o) {
            return perto(o.chapa.espessura, c.espessura, 0.01) && perto(o.chapa.largura, c.largura, 0.02) && perto(o.chapa.altura, c.altura, 0.02) &&
                   perto(o.chapa.area, c.area, 1e-3 * c.area) && perto(o.chapa.corte, c.corte, 1e-3 * c.corte) && o.chapa.furos == c.furos;
        });
        if (it != out.end()) it->corpos.push_back(int(i));
        else out.push_back({{int(i)}, c});
    }
    std::stable_sort(out.begin(), out.end(), [](const ItemDeCorte& a, const ItemDeCorte& b) { return a.chapa.espessura > b.chapa.espessura + 1e-6; });
    return out;
}

namespace {

class Dxf
{
public:
    void par(int codigo, const std::string& v) { m_s += std::to_string(codigo) + "\n" + v + "\n"; }
    void num(int codigo, double v)
    {
        char b[48];
        std::snprintf(b, sizeof(b), "%.6f", std::abs(v) < 5e-7 ? 0.0 : v);
        std::string s(b);
        std::replace(s.begin(), s.end(), ',', '.');   // whatever the program's locale is
        par(codigo, s);
    }
    std::string& s() { return m_s; }
private:
    std::string m_s;
};

std::string camada(double espessura)
{
    char b[32];
    std::snprintf(b, sizeof(b), "CORTE_%d_%dMM", int(std::floor(espessura + 0.05)), int(std::lround(espessura * 10)) % 10);
    return b;
}

// R12 text and layer names are plain ASCII.
std::string ascii(const std::string& t)
{
    std::string o;
    for (unsigned char ch : t)
        if (ch >= 32 && ch < 127) o += char(ch);
        else if (ch >= 0xC0 || ch < 32) o += '_';
    return o;
}

} // namespace

std::string dxf_das_chapas(const std::vector<PecaDxf>& pecas, double vao)
{
    Dxf corpo;
    std::set<std::string> camadas{"NOTAS"};
    double x = 0, larg = 0, alt = 0;
    for (const PecaDxf& p : pecas) {
        if (!p.chapa.plana) continue;
        const std::string  cam = camada(p.chapa.espessura);
        const SketchPlane& pl  = p.chapa.plano;
        camadas.insert(cam);
        for (int copia = 0; copia < std::max(1, p.quantidade); ++copia) {
            auto em2d = [&](const Vec3d& q) { const Vec3d d = q - pl.origin; return Vec2d(d.dot(pl.x_axis) + x, d.dot(pl.y_axis)); };
            for (TopExp_Explorer e(p.chapa.face, TopAbs_EDGE); e.More(); e.Next()) {
                const TopoDS_Edge ed = TopoDS::Edge(e.Current());
                BRepAdaptor_Curve c(ed);
                const Vec3d a3 = v3(c.Value(c.FirstParameter())), b3 = v3(c.Value(c.LastParameter()));
                if (c.GetType() == GeomAbs_Line) {
                    const Vec2d a = em2d(a3), b = em2d(b3);
                    corpo.par(0, "LINE"); corpo.par(8, cam);
                    corpo.num(10, a.x()); corpo.num(20, a.y()); corpo.num(11, b.x()); corpo.num(21, b.y());
                } else if (c.GetType() == GeomAbs_Circle) {
                    const gp_Circ ci   = c.Circle();
                    const Vec2d   o    = em2d(v3(ci.Location()));
                    const double  volta = std::abs(c.LastParameter() - c.FirstParameter());
                    const bool    cheio = volta > 2 * kPi - 1e-6;
                    corpo.par(0, cheio ? "CIRCLE" : "ARC"); corpo.par(8, cam);
                    corpo.num(10, o.x()); corpo.num(20, o.y()); corpo.num(40, ci.Radius());
                    if (!cheio) {   // DXF arcs always run counter-clockwise
                        Vec2d a = em2d(a3) - o, b = em2d(b3) - o;
                        const Vec2d m  = em2d(v3(c.Value((c.FirstParameter() + c.LastParameter()) / 2))) - o;
                        auto ang = [](const Vec2d& v) { double g = std::atan2(v.y(), v.x()) * 180 / kPi; return g < 0 ? g + 360 : g; };
                        auto ate = [](double de, double para) { double d = para - de; while (d < 0) d += 360; return d; };
                        double ga = ang(a), gb = ang(b);
                        if (ate(ga, ang(m)) > ate(ga, gb)) std::swap(ga, gb);
                        corpo.num(50, ga); corpo.num(51, gb);
                    }
                } else {
                    const auto q = pontos_da_aresta(ed, 0.02);
                    if (q.size() < 2) continue;
                    corpo.par(0, "POLYLINE"); corpo.par(8, cam); corpo.par(66, "1"); corpo.num(10, 0); corpo.num(20, 0); corpo.par(70, "0");
                    for (const Vec3d& k : q) {
                        const Vec2d v = em2d(k);
                        corpo.par(0, "VERTEX"); corpo.par(8, cam); corpo.num(10, v.x()); corpo.num(20, v.y());
                    }
                    corpo.par(0, "SEQEND"); corpo.par(8, cam);
                }
            }
            x += p.chapa.largura + vao;
        }
        char nota[160];
        std::snprintf(nota, sizeof(nota), "%s  %dx  esp %.2f mm", ascii(p.nome).c_str(), std::max(1, p.quantidade), p.chapa.espessura);
        corpo.par(0, "TEXT"); corpo.par(8, "NOTAS");
        corpo.num(10, x - (p.chapa.largura + vao) * std::max(1, p.quantidade)); corpo.num(20, -6); corpo.num(40, 3); corpo.par(1, nota);
        larg = x;
        alt  = std::max(alt, p.chapa.altura);
    }
    Dxf d;
    d.par(0, "SECTION"); d.par(2, "HEADER");
    d.par(9, "$ACADVER"); d.par(1, "AC1009");
    d.par(9, "$INSUNITS"); d.par(70, "4");
    d.par(9, "$EXTMIN"); d.num(10, 0); d.num(20, -6);
    d.par(9, "$EXTMAX"); d.num(10, larg); d.num(20, alt);
    d.par(0, "ENDSEC");
    d.par(0, "SECTION"); d.par(2, "TABLES"); d.par(0, "TABLE"); d.par(2, "LAYER"); d.par(70, std::to_string(camadas.size()));
    int cor = 1;
    for (const std::string& c : camadas) {
        d.par(0, "LAYER"); d.par(2, c); d.par(70, "0"); d.par(62, std::to_string(c == "NOTAS" ? 8 : cor++)); d.par(6, "CONTINUOUS");
    }
    d.par(0, "ENDTAB"); d.par(0, "ENDSEC");
    d.par(0, "SECTION"); d.par(2, "ENTITIES");
    d.s() += corpo.s();
    d.par(0, "ENDSEC"); d.par(0, "EOF");
    return d.s();
}

// ---- honeycomb ---------------------------------------------------------------------------------------------

ImportRegions colmeia(const TopoDS_Face& face, const SketchPlane& plano, double celula, double parede, double borda, int max_celulas)
{
    if (face.IsNull() || BRepAdaptor_Surface(face).GetType() != GeomAbs_Plane) throw std::runtime_error("colmeia: escolha uma face plana");
    if (!(celula >= 1 && celula <= 200)) throw std::runtime_error("colmeia: a célula vai de 1 a 200 mm");
    if (!(parede >= 0.4 && parede <= 100)) throw std::runtime_error("colmeia: a parede entre células vai de 0,4 a 100 mm");
    if (borda < 0) throw std::runtime_error("colmeia: a borda não pode ser negativa");
    double x0 = 1e300, x1 = -1e300, y0 = 1e300, y1 = -1e300;
    std::vector<std::pair<Vec2d, Vec2d>> segs;     // the face's outline, in the plane
    auto em2d = [&](const Vec3d& q) { const Vec3d d = q - plano.origin; return Vec2d(d.dot(plano.x_axis), d.dot(plano.y_axis)); };
    for (TopExp_Explorer e(face, TopAbs_EDGE); e.More(); e.Next()) {
        const auto q = pontos_da_aresta(TopoDS::Edge(e.Current()), 0.02);
        for (size_t i = 0; i < q.size(); ++i) {
            const Vec2d p = em2d(q[i]);
            x0 = std::min(x0, p.x()); x1 = std::max(x1, p.x()); y0 = std::min(y0, p.y()); y1 = std::max(y1, p.y());
            if (i > 0) segs.emplace_back(em2d(q[i - 1]), p);
        }
    }
    if (segs.empty()) throw std::runtime_error("colmeia: a face não tem contorno");
    auto dist = [](const Vec2d& p, const Vec2d& a, const Vec2d& b) {
        const Vec2d  d = b - a;
        const double l = d.squaredNorm(), t = l > 0 ? std::clamp((p - a).dot(d) / l, 0.0, 1.0) : 0.0;
        return (p - (a + d * t)).norm();
    };
    // Even-odd rule: outside the outline or in one of its holes is out.
    auto dentro = [&](const Vec2d& p) {
        bool in = false;
        for (const auto& s : segs)
            if ((s.first.y() > p.y()) != (s.second.y() > p.y()) &&
                p.x() < s.first.x() + (p.y() - s.first.y()) / (s.second.y() - s.first.y()) * (s.second.x() - s.first.x()))
                in = !in;
        return in;
    };
    const double passo = celula + parede, linha_h = passo * std::sqrt(3.0) / 2, R = celula / std::sqrt(3.0);
    const Vec2d  meio((x0 + x1) / 2, (y0 + y1) / 2);
    const int    nx = int((x1 - x0) / passo) + 2, ny = int((y1 - y0) / linha_h) + 2;
    if (double(nx) * ny > 200000) throw std::runtime_error("colmeia: células pequenas demais para esta face");
    ImportRegions out;
    for (int j = -ny; j <= ny; ++j)
        for (int i = -nx; i <= nx; ++i) {
            const Vec2d c = meio + Vec2d((i + (j & 1 ? 0.5 : 0.0)) * passo, j * linha_h);
            if (c.x() < x0 || c.x() > x1 || c.y() < y0 || c.y() > y1 || !dentro(c)) continue;
            std::vector<Vec2d> v(6);
            for (int k = 0; k < 6; ++k) v[size_t(k)] = c + polar(R, rad(30 + 60 * k));
            bool cabe = true;
            for (const auto& s : segs) {   // the outline stays `borda` away from every side of the hexagon
                if (dist(c, s.first, s.second) > R + borda) continue;
                for (int k = 0; k < 6 && cabe; ++k) {
                    const Vec2d &a = v[size_t(k)], &b = v[size_t((k + 1) % 6)];
                    cabe = std::min({dist(a, s.first, s.second), dist(s.first, a, b), dist(s.second, a, b)}) >= borda - 1e-9;
                }
                if (!cabe) break;
            }
            for (int k = 0; k < 6 && cabe; ++k) cabe = dentro(v[size_t(k)]);
            if (!cabe) continue;
            if (int(out.size()) >= max_celulas)
                throw std::runtime_error("colmeia: passou de " + std::to_string(max_celulas) + " células; use uma célula maior");
            out.push_back({std::move(v)});
        }
    if (out.empty()) throw std::runtime_error("colmeia: nenhuma célula cabe nesta face com essa borda");
    return out;
}

}} // namespace Slic3r::CadMecanica
