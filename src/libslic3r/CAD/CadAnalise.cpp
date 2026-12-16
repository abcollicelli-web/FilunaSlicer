#include "libslic3r/CAD/CadAnalise.hpp"

#include <BRepAdaptor_Curve.hxx>
#include <BRepAlgoAPI_Common.hxx>
#include <BRepBuilderAPI_Transform.hxx>
#include <BRepExtrema_DistShapeShape.hxx>
#include <BRepMesh_IncrementalMesh.hxx>
#include <Poly_Triangulation.hxx>
#include <TopLoc_Location.hxx>
#include <gp_Ax1.hxx>
#include <gp_Cylinder.hxx>
#include <gp_Trsf.hxx>
#include <BRepAdaptor_Surface.hxx>
#include <BRepBndLib.hxx>
#include <BRepCheck_Analyzer.hxx>
#include <BRepGProp.hxx>
#include <BRep_Tool.hxx>
#include <Bnd_Box.hxx>
#include <GProp_GProps.hxx>
#include <Standard_Failure.hxx>
#include <TopExp.hxx>
#include <TopExp_Explorer.hxx>
#include <TopTools_IndexedDataMapOfShapeListOfShape.hxx>
#include <TopTools_IndexedMapOfShape.hxx>
#include <TopTools_ListOfShape.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Edge.hxx>
#include <TopoDS_Face.hxx>
#include <gp_Pln.hxx>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <map>
#include <utility>

namespace Slic3r { namespace CadAnalise {

namespace {

bool caixa_de(const TopoDS_Shape& s, std::array<double, 3>& mn, std::array<double, 3>& mx)
{
    Bnd_Box box;
    BRepBndLib::AddOptimal(s, box, /*useTriangulation*/ true, /*useShapeTolerance*/ false);
    if (box.IsVoid()) return false;
    box.Get(mn[0], mn[1], mn[2], mx[0], mx[1], mx[2]);
    return true;
}

using P2 = std::pair<double, double>;

double cruz(const P2& o, const P2& a, const P2& b)
{
    return (a.first - o.first) * (b.second - o.second) - (a.second - o.second) * (b.first - o.first);
}

// Andrew's monotone chain; counter-clockwise, no repeated last point.
std::vector<P2> casco_convexo(std::vector<P2> p)
{
    std::sort(p.begin(), p.end());
    p.erase(std::unique(p.begin(), p.end()), p.end());
    if (p.size() < 3) return p;
    std::vector<P2> h(2 * p.size());
    size_t k = 0;
    for (size_t i = 0; i < p.size(); ++i) {
        while (k >= 2 && cruz(h[k - 2], h[k - 1], p[i]) <= 0) --k;
        h[k++] = p[i];
    }
    for (size_t i = p.size() - 1, t = k + 1; i > 0; --i) {
        while (k >= t && cruz(h[k - 2], h[k - 1], p[i - 1]) <= 0) --k;
        h[k++] = p[i - 1];
    }
    h.resize(k - 1);
    return h;
}

// Inside a counter-clockwise convex polygon, or within `tol` of it.
bool dentro_do_casco(const std::vector<P2>& h, const P2& q, double tol)
{
    if (h.size() < 3) return false;
    for (size_t i = 0; i < h.size(); ++i) {
        const P2& a = h[i];
        const P2& b = h[(i + 1) % h.size()];
        const double len = std::hypot(b.first - a.first, b.second - a.second);
        if (len <= 0) continue;
        if (cruz(a, b, q) / len < -tol) return false;   // signed distance to the edge, outside beyond tol
    }
    return true;
}

} // namespace

bool arestas_de_nome(const std::string& n, Arestas& out)
{
    if (n == "topo" || n == "top")                      { out = Arestas::Topo; return true; }
    if (n == "base" || n == "bottom")                   { out = Arestas::Base; return true; }
    if (n == "verticais" || n == "vertical")            { out = Arestas::Verticais; return true; }
    if (n == "horizontais" || n == "horizontal")        { out = Arestas::Horizontais; return true; }
    if (n == "circulares" || n == "circular" || n == "circles") { out = Arestas::Circulares; return true; }
    if (n == "todas" || n == "all")                     { out = Arestas::Todas; return true; }
    return false;
}

const char* nomes_de_arestas() { return "topo, base, verticais, horizontais, circulares, todas"; }

std::vector<int> selecionar_arestas(const TopoDS_Shape& shape, Arestas qual, double tol)
{
    std::vector<int> ids;
    if (shape.IsNull()) return ids;
    std::array<double, 3> mn{}, mx{};
    if (!caixa_de(shape, mn, mx)) return ids;

    TopTools_IndexedMapOfShape mapa;
    TopExp::MapShapes(shape, TopAbs_EDGE, mapa);
    TopTools_IndexedDataMapOfShapeListOfShape faces_da_aresta;
    TopExp::MapShapesAndAncestors(shape, TopAbs_EDGE, TopAbs_FACE, faces_da_aresta);

    for (int i = 1; i <= mapa.Extent(); ++i) {
        const TopoDS_Edge& e = TopoDS::Edge(mapa(i));
        if (BRep_Tool::Degenerated(e)) continue;
        bool costura = false;
        if (const TopTools_ListOfShape* fs = faces_da_aresta.Seek(e))
            for (const TopoDS_Shape& f : *fs)
                if (BRep_Tool::IsClosed(e, TopoDS::Face(f))) { costura = true; break; }
        if (costura) continue;

        BRepAdaptor_Curve c(e);
        const double t0 = c.FirstParameter(), t1 = c.LastParameter();
        const gp_Pnt a = c.Value(t0), b = c.Value(t1), m = c.Value(0.5 * (t0 + t1));
        const bool plana_em_z = std::abs(a.Z() - b.Z()) < tol && std::abs(a.Z() - m.Z()) < tol;
        bool pega = false;
        switch (qual) {
        case Arestas::Topo: pega = plana_em_z && std::abs(a.Z() - mx[2]) < tol; break;
        case Arestas::Base: pega = plana_em_z && std::abs(a.Z() - mn[2]) < tol; break;
        case Arestas::Verticais:
            if (c.GetType() == GeomAbs_Line) pega = std::abs(c.Line().Direction().Z()) > 0.999;
            break;
        case Arestas::Horizontais: pega = plana_em_z; break;
        case Arestas::Circulares: pega = c.GetType() == GeomAbs_Circle; break;
        case Arestas::Todas: pega = true; break;
        }
        if (pega) ids.push_back(i - 1);
    }
    return ids;
}

bool codigo_bloqueia(const std::string& c)
{
    return c == "corpo_aberto" || c == "volume_zero" || c == "nao_cabe_na_mesa";
}

LaudoCorpo laudar_corpo(const TopoDS_Shape& shape, const Mesa& mesa, int max_faces_check)
{
    LaudoCorpo r;
    if (shape.IsNull()) {
        r.codigos = {"corpo_aberto", "volume_zero"};
        return r;
    }
    const double tol = 0.05;

    // Closed: at least one solid, every shell closed, no shell or face loose outside a solid, valid B-rep.
    int  solidos = 0;
    bool fechado = true;
    for (TopExp_Explorer ex(shape, TopAbs_SOLID); ex.More(); ex.Next()) ++solidos;
    for (TopExp_Explorer ex(shape, TopAbs_SHELL); ex.More() && fechado; ex.Next())
        if (!BRep_Tool::IsClosed(ex.Current())) fechado = false;
    if (TopExp_Explorer(shape, TopAbs_SHELL, TopAbs_SOLID).More()) fechado = false;
    if (TopExp_Explorer(shape, TopAbs_FACE, TopAbs_SHELL).More()) fechado = false;
    int n_faces = 0;
    for (TopExp_Explorer ex(shape, TopAbs_FACE); ex.More(); ex.Next()) ++n_faces;
    if (fechado && solidos > 0 && n_faces <= max_faces_check) {
        try {
            if (!BRepCheck_Analyzer(shape).IsValid()) fechado = false;
        } catch (const Standard_Failure&) {
            fechado = false;
        }
    }
    r.fechado = fechado && solidos > 0;
    r.pedacos = solidos;

    // Volume and centre of mass over the solids only (a loose sheet encloses nothing).
    double vol = 0;
    gp_XYZ momento(0, 0, 0);
    for (TopExp_Explorer ex(shape, TopAbs_SOLID); ex.More(); ex.Next()) {
        GProp_GProps p;
        BRepGProp::VolumeProperties(ex.Current(), p);
        const double v = std::abs(p.Mass());
        vol += v;
        momento += p.CentreOfMass().XYZ() * v;
    }
    r.volume_mm3 = vol;
    if (vol > 0) {
        const gp_XYZ cm = momento / vol;
        r.centro_massa = {cm.X(), cm.Y(), cm.Z()};
    }

    if (!caixa_de(shape, r.min, r.max)) {
        r.codigos = {"corpo_aberto", "volume_zero"};
        return r;
    }
    const double dx = r.max[0] - r.min[0], dy = r.max[1] - r.min[1], dz = r.max[2] - r.min[2];
    r.cabe_na_mesa = dx <= mesa.xmax - mesa.xmin + 0.01 && dy <= mesa.ymax - mesa.ymin + 0.01 && dz <= mesa.zmax + 0.01;
    r.fora_da_mesa = std::abs(r.min[2]) > tol || r.min[0] < mesa.xmin - tol || r.max[0] > mesa.xmax + tol ||
                     r.min[1] < mesa.ymin - tol || r.max[1] > mesa.ymax + tol || r.max[2] > mesa.zmax + tol;

    // Support: planar faces whose outward normal points down, lying at the lowest Z. The body stands on the
    // convex hull of those faces (a table stands on its four feet), so that is where the centre of mass must fall.
    std::vector<P2> pontos;
    for (TopExp_Explorer ex(shape, TopAbs_FACE); ex.More(); ex.Next()) {
        const TopoDS_Face& f = TopoDS::Face(ex.Current());
        BRepAdaptor_Surface s(f, false);
        if (s.GetType() != GeomAbs_Plane) continue;
        const gp_Pln pl = s.Plane();
        double nz = pl.Axis().Direction().Z();
        if (f.Orientation() == TopAbs_REVERSED) nz = -nz;
        if (nz > -0.999) continue;
        std::array<double, 3> fmn{}, fmx{};
        if (!caixa_de(f, fmn, fmx) || fmx[2] - r.min[2] > tol) continue;
        GProp_GProps p;
        BRepGProp::SurfaceProperties(f, p);
        r.apoio_mm2 += std::abs(p.Mass());
        for (TopExp_Explorer ee(f, TopAbs_EDGE); ee.More(); ee.Next()) {
            const TopoDS_Edge& e = TopoDS::Edge(ee.Current());
            if (BRep_Tool::Degenerated(e)) continue;
            BRepAdaptor_Curve c(e);
            const int n = c.GetType() == GeomAbs_Line ? 1 : 16;
            for (int k = 0; k <= n; ++k) {
                const gp_Pnt q = c.Value(c.FirstParameter() + (c.LastParameter() - c.FirstParameter()) * k / n);
                pontos.emplace_back(q.X(), q.Y());
            }
        }
    }
    r.centro_massa_no_apoio = vol > 0 && dentro_do_casco(casco_convexo(pontos), {r.centro_massa[0], r.centro_massa[1]}, tol);

    if (!r.fechado) r.codigos.push_back("corpo_aberto");
    if (vol < 1e-3) r.codigos.push_back("volume_zero");
    if (solidos > 1) r.codigos.push_back("pedacos_soltos");
    if (!r.cabe_na_mesa) r.codigos.push_back("nao_cabe_na_mesa");
    else if (r.fora_da_mesa) r.codigos.push_back("fora_da_mesa");
    if (r.fechado && vol >= 1e-3 && !r.centro_massa_no_apoio) r.codigos.push_back("pode_tombar");
    return r;
}

// ---- Technical document ---------------------------------------------------------------------------------------

namespace {

struct Tri { gp_XYZ a, b, c; };

std::vector<Tri> triangulos(const TopoDS_Shape& shape)
{
    std::vector<Tri> out;
    try {
        BRepMesh_IncrementalMesh mesh(shape, 0.2, false, 0.35, true);
    } catch (const Standard_Failure&) {
        return out;
    }
    for (TopExp_Explorer ex(shape, TopAbs_FACE); ex.More(); ex.Next()) {
        TopLoc_Location loc;
        Handle(Poly_Triangulation) tri = BRep_Tool::Triangulation(TopoDS::Face(ex.Current()), loc);
        if (tri.IsNull()) continue;
        const gp_Trsf T   = loc.Transformation();
        const bool    rev = ex.Current().Orientation() == TopAbs_REVERSED;
        for (int i = 1; i <= tri->NbTriangles(); ++i) {
            int k[3];
            tri->Triangle(i).Get(k[0], k[1], k[2]);
            if (rev) std::swap(k[1], k[2]);
            gp_Pnt p[3];
            for (int j = 0; j < 3; ++j) { p[j] = tri->Node(k[j]); p[j].Transform(T); }
            out.push_back({p[0].XYZ(), p[1].XYZ(), p[2].XYZ()});
        }
    }
    return out;
}

gp_XYZ xyz(const std::array<double, 3>& v) { return gp_XYZ(v[0], v[1], v[2]); }

bool caixas_perto(const TopoDS_Shape& a, const TopoDS_Shape& b, double margem)
{
    std::array<double, 3> amn{}, amx{}, bmn{}, bmx{};
    if (!caixa_de(a, amn, amx) || !caixa_de(b, bmn, bmx)) return false;
    for (int k = 0; k < 3; ++k)
        if (amn[k] > bmx[k] + margem || bmn[k] > amx[k] + margem) return false;
    return true;
}

// Does `movel` cross any of `fixos`? Shared volume above 0.05 mm3 (a sliver from tolerances is not a hit).
bool bate(const TopoDS_Shape& movel, const std::vector<TopoDS_Shape>& fixos)
{
    for (const TopoDS_Shape& f : fixos) {
        if (!caixas_perto(movel, f, 0.0)) continue;
        if (volume_comum(movel, f) > 0.05) return true;
    }
    return false;
}

using Relogio = std::chrono::steady_clock;
constexpr double kPi = 3.14159265358979323846;

} // namespace

std::vector<Orientacao> orientacoes(const TopoDS_Shape& shape)
{
    static const struct { const char* nome; double d[3]; } k[] = {
        {"como_esta", {0, 0, -1}},   {"de_cabeca_para_baixo", {0, 0, 1}}, {"deitado_+x", {1, 0, 0}},
        {"deitado_-x", {-1, 0, 0}},  {"deitado_+y", {0, 1, 0}},           {"deitado_-y", {0, -1, 0}}};
    std::vector<Orientacao> out;
    if (shape.IsNull()) return out;
    const std::vector<Tri> ts = triangulos(shape);
    if (ts.empty()) return out;
    const double cos45 = std::cos(kPi / 4), quase = std::cos(2.0 * kPi / 180.0), tol = 0.05;
    for (const auto& o : k) {
        const gp_XYZ d(o.d[0], o.d[1], o.d[2]);
        // "Up" is -d: the bed is at the lowest value of -d.
        double lo = 1e300, hi = -1e300;
        for (const Tri& t : ts)
            for (const gp_XYZ* p : {&t.a, &t.b, &t.c}) { const double h = -p->Dot(d); lo = std::min(lo, h); hi = std::max(hi, h); }
        Orientacao r;
        r.nome   = o.nome;
        r.baixo  = {o.d[0], o.d[1], o.d[2]};
        r.altura_mm = hi - lo;
        for (const Tri& t : ts) {
            gp_XYZ n = (t.b - t.a).Crossed(t.c - t.a);
            const double a2 = n.Modulus();
            if (a2 < 1e-12) continue;
            n /= a2;
            const double area = a2 / 2, para_baixo = n.Dot(d);
            if (para_baixo <= cos45) continue;
            const double h = (-t.a.Dot(d) - t.b.Dot(d) - t.c.Dot(d)) / 3 - lo;
            if (para_baixo >= quase && h <= tol) r.apoio_mm2 += area;
            else if (h > tol) r.suporte_mm2 += area;
        }
        out.push_back(r);
    }
    return out;
}

int melhor_orientacao(const std::vector<Orientacao>& os)
{
    if (os.empty()) return -1;
    auto melhor = [](const Orientacao& a, const Orientacao& b) {   // is a clearly better than b?
        const double ds = b.suporte_mm2 - a.suporte_mm2, ref = std::max({a.suporte_mm2, b.suporte_mm2, 25.0});
        if (std::abs(ds) > 0.15 * ref) return ds > 0;
        const double da = a.apoio_mm2 - b.apoio_mm2, refa = std::max({a.apoio_mm2, b.apoio_mm2, 25.0});
        if (std::abs(da) > 0.15 * refa) return da > 0;
        return a.altura_mm < b.altura_mm * 0.85;
    };
    int m = 0;
    for (int i = 1; i < int(os.size()); ++i)
        if (melhor(os[i], os[m])) m = i;
    return m;
}

std::vector<Cilindro> furos_e_pinos(const TopoDS_Shape& shape)
{
    // diameter (0.01 mm) + hole/pin -> axes already counted (a hole split in two faces is one hole)
    std::map<std::pair<long, bool>, std::vector<gp_Ax1>> grupos;
    for (TopExp_Explorer ex(shape, TopAbs_FACE); ex.More(); ex.Next()) {
        const TopoDS_Face& f = TopoDS::Face(ex.Current());
        BRepAdaptor_Surface s(f, true);
        if (s.GetType() != GeomAbs_Cylinder) continue;
        const gp_Cylinder c = s.Cylinder();
        const double u = (s.FirstUParameter() + s.LastUParameter()) / 2, v = (s.FirstVParameter() + s.LastVParameter()) / 2;
        gp_Pnt p;
        gp_Vec du, dv;
        s.D1(u, v, p, du, dv);
        gp_Vec n = du.Crossed(dv);
        if (n.Magnitude() < 1e-12) continue;
        if (f.Orientation() == TopAbs_REVERSED) n.Reverse();
        const gp_Ax1 eixo = c.Axis();
        const gp_XYZ para_fora = p.XYZ() - eixo.Location().XYZ() - eixo.Direction().XYZ() * (p.XYZ() - eixo.Location().XYZ()).Dot(eixo.Direction().XYZ());
        const bool furo = n.XYZ().Dot(para_fora) < 0;
        auto& eixos = grupos[{std::lround(c.Radius() * 200.0), furo}];
        bool novo = true;
        for (const gp_Ax1& e : eixos)
            if (e.IsCoaxial(eixo, 1e-3, 1e-3)) { novo = false; break; }
        if (novo) eixos.push_back(eixo);
    }
    std::vector<Cilindro> out;
    for (const auto& [chave, eixos] : grupos) out.push_back({chave.first / 100.0, int(eixos.size()), chave.second});
    std::sort(out.begin(), out.end(), [](const Cilindro& a, const Cilindro& b) {
        return a.furo != b.furo ? a.furo : a.diametro_mm < b.diametro_mm;
    });
    return out;
}

double distancia(const TopoDS_Shape& a, const TopoDS_Shape& b)
{
    try {
        BRepExtrema_DistShapeShape d(a, b);
        if (!d.IsDone() || d.NbSolution() == 0) return -1;
        return d.Value();
    } catch (const Standard_Failure&) {
        return -1;
    }
}

double volume_comum(const TopoDS_Shape& a, const TopoDS_Shape& b)
{
    try {
        BRepAlgoAPI_Common c(a, b);
        if (!c.IsDone()) return -1;
        double v = 0;
        for (TopExp_Explorer ex(c.Shape(), TopAbs_SOLID); ex.More(); ex.Next()) {
            GProp_GProps p;
            BRepGProp::VolumeProperties(ex.Current(), p);
            v += std::abs(p.Mass());
        }
        return v;
    } catch (const Standard_Failure&) {
        return -1;
    }
}

Folga classificar_folga(double d, double comum, bool movel)
{
    Folga f;
    auto peca = [&](const char* tipo, const char* texto, bool bloq = false, bool av = false) {
        f.tipo = tipo; f.texto = texto; f.bloqueia = bloq; f.aviso = av;
    };
    if (comum > 0.05)  peca("atravessa", "as peças se atravessam: uma entra dentro da outra", true);
    else if (d < 0.05) peca("encostado", movel ? "encostadas sem folga: a peça que se mexe vai travar ou grudar na impressão"
                                                : "encostadas sem folga: impressas juntas, vão sair grudadas", false, true);
    else if (d < 0.15) peca("justo", "folga menor que a impressora consegue fazer: deve travar ou grudar", false, true);
    else if (d < 0.2)  peca("pressao", movel ? "justo demais para se mexer: entra na pressão e trava"
                                              : "encaixe na pressão (justo)", false, movel);
    else if (d <= 0.3) peca("encaixe", movel ? "encaixe firme: pode ficar duro para girar ou correr; o guia pede 0,35 a 0,5 mm"
                                              : "encaixe (0,2 a 0,3 mm, a faixa do guia)", false, movel);
    else if (d < 0.35) peca("encaixe_folgado", movel ? "quase solto: deve girar ou correr, mas o guia pede 0,35 a 0,5 mm"
                                                      : "encaixe folgado (passou de 0,3 mm)", false, false);
    else if (d <= 0.5) peca("articulacao", movel ? "folga de articulação (0,35 a 0,5 mm): gira ou corre sem travar"
                                                  : "folga de articulação (0,35 a 0,5 mm): solto para um encaixe fixo", false, !movel);
    else               peca("livre", movel ? "folga grande: mexe com sobra, pode ficar balançando"
                                            : "folga livre (mais de 0,5 mm)", false, false);
    return f;
}

Faixa faixa_de_giro(const TopoDS_Shape& movel, const std::vector<TopoDS_Shape>& fixos, const std::array<double, 3>& origem,
                    const std::array<double, 3>& eixo, double passo, double tempo_s)
{
    Faixa r;
    const auto fim = Relogio::now() + std::chrono::milliseconds(long(tempo_s * 1000));
    if (bate(movel, fixos)) { r.preso_no_inicio = true; return r; }
    const gp_Ax1 ax(gp_Pnt(origem[0], origem[1], origem[2]), gp_Dir(xyz(eixo)));
    for (int lado : {1, -1}) {
        double ok = 0;
        bool   livre = true, cortado = false;
        for (double a = passo; a <= 180.0 + 1e-9; a += passo) {
            if (Relogio::now() > fim) { cortado = true; break; }
            gp_Trsf t;
            t.SetRotation(ax, lado * a * kPi / 180.0);
            if (bate(movel.Moved(TopLoc_Location(t)), fixos)) { livre = false; break; }
            ok = a;
        }
        if (cortado) r.medido = false;
        (lado > 0 ? r.mais : r.menos) = ok;
        (lado > 0 ? r.livre_mais : r.livre_menos) = livre && !cortado;
    }
    return r;
}

Faixa faixa_de_curso(const TopoDS_Shape& movel, const std::vector<TopoDS_Shape>& fixos, const std::array<double, 3>& eixo,
                     double alcance, double passo, double tempo_s)
{
    Faixa r;
    const auto fim = Relogio::now() + std::chrono::milliseconds(long(tempo_s * 1000));
    if (bate(movel, fixos)) { r.preso_no_inicio = true; return r; }
    gp_XYZ d = xyz(eixo);
    if (d.Modulus() < 1e-12) { r.medido = false; return r; }
    d.Normalize();
    for (int lado : {1, -1}) {
        double ok = 0;
        bool   livre = true, cortado = false;
        for (double s = passo; s <= alcance + 1e-9; s += passo) {
            if (Relogio::now() > fim) { cortado = true; break; }
            gp_Trsf t;
            t.SetTranslation(gp_Vec(d * (lado * s)));
            if (bate(movel.Moved(TopLoc_Location(t)), fixos)) { livre = false; break; }
            ok = s;
        }
        if (cortado) r.medido = false;
        (lado > 0 ? r.mais : r.menos) = ok;
        (lado > 0 ? r.livre_mais : r.livre_menos) = livre && !cortado;
    }
    return r;
}

}} // namespace Slic3r::CadAnalise
