#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>

#include "libslic3r/CAD/CadDocument.hpp"
#include "libslic3r/CAD/CadEscultura.hpp"
#include "libslic3r/CAD/CadForca.hpp"
#include "libslic3r/CAD/CadMecanica.hpp"
#include "libslic3r/CAD/CadMundo.hpp"

#include <BRepCheck_Analyzer.hxx>
#include <BRepGProp.hxx>
#include <BRepAlgoAPI_Cut.hxx>
#include <BRepPrimAPI_MakeBox.hxx>
#include <BRepPrimAPI_MakeCylinder.hxx>
#include <GProp_GProps.hxx>
#include <TopExp_Explorer.hxx>

#include <chrono>
#include <cmath>

using namespace Slic3r;
using Catch::Approx;

namespace {

TopoDS_Shape caixa(double x, double y, double z, double dx, double dy, double dz) { return BRepPrimAPI_MakeBox(gp_Pnt(x, y, z), dx, dy, dz).Shape(); }

indexed_triangle_set cubo(double x, double y, double z, double dx, double dy, double dz)
{
    indexed_triangle_set m = its_make_cube(dx, dy, dz);
    for (auto& v : m.vertices) v += Vec3f(float(x), float(y), float(z));
    return m;
}

CadEscultura::Forma bola(double x, double y, double z, double r, double misturar = 0)
{
    CadEscultura::Forma f;
    f.centro = Vec3d(x, y, z); f.raio = r; f.misturar = misturar;
    return f;
}

} // namespace

// ---- weight, drop, heat ----------------------------------------------------------------------------------------

TEST_CASE("Peso próprio: viga em balanço bate com a fórmula", "[CadForca]")
{
    CadForca::Pedido p;
    p.corpo      = caixa(0, 0, 0, 100, 10, 10);
    p.presa.lado = "esquerda";
    p.peso_g     = 1;
    const auto r = CadForca::testar(p);
    INFO(r.erro);
    REQUIRE(r.ok);
    CHECK(r.massa_g == Approx(12.4).epsilon(1e-6));
    const double peso = 0.0124 * 9.80665;
    CHECK(r.forca.z() == Approx(-peso).epsilon(1e-6));
    CHECK(r.desloc_max_mm == Approx(peso * 1e6 / (8 * 3500 * (10 * 1000.0 / 12))).epsilon(0.04));     // W L^3 / 8 E I
    // Neither weight nor force: nothing to test.
    p.peso_g = 0;
    CHECK_FALSE(CadForca::testar(p).ok);
}

TEST_CASE("Queda: coluna bate com a conta de energia", "[CadForca]")
{
    CadForca::PedidoQueda p;
    p.corpo     = caixa(0, 0, 0, 10, 10, 80);
    p.altura_mm = 1000;
    const auto q = CadForca::testar_queda(p);
    INFO(q.r.erro);
    REQUIRE(q.r.ok);
    CHECK(q.velocidade_m_s == Approx(4.4287).epsilon(1e-3));
    const double cede = 1.24e-6 * 9.80665 * 80 * 80 / (3 * 3500);                 // rho g L^2 / 3 E
    CHECK(q.freada_g == Approx(1 + std::sqrt(1 + 2 * 1000 / cede)).epsilon(0.05));
    // The height it says is the limit leaves exactly the margin asked for.
    const double limite = q.altura_maxima_mm;
    REQUIRE(limite > 0);
    p.altura_mm   = limite;
    const auto q2 = CadForca::testar_queda(p);
    const double pior = q2.r.fator_camada > 0 ? std::min(q2.r.fator, q2.r.fator_camada) : q2.r.fator;
    CHECK(pior == Approx(q2.r.fator_pedido).epsilon(0.01));
    p.altura_mm = 0;
    CHECK_FALSE(CadForca::testar_queda(p).r.ok);
    p.altura_mm = 100; p.bate_em = "quina";
    CHECK_FALSE(CadForca::testar_queda(p).r.ok);
}

TEST_CASE("Calor: barra bate com a fórmula da aleta", "[CadForca]")
{
    CadForca::PedidoCalor p;
    p.corpo       = caixa(0, 0, 0, 100, 10, 10);
    p.quente.lado = "esquerda";
    p.quente_c    = 60;
    p.troca       = 1;
    const auto r  = CadForca::testar_calor(p);
    INFO(r.erro);
    REQUIRE(r.ok);
    CHECK(r.potencia_w == Approx(std::sqrt(1 * 0.04 * 0.15 * 1e-4) * 35).epsilon(0.06));    // sqrt(h P k A) * dT
    CHECK(r.max_c == Approx(60).margin(1e-6));
    CHECK(r.min_c < 27);
    CHECK(r.veredito == "amolece");                                                      // PLA gives in at 55
    CHECK(r.parte_mole > 0);
    CHECK(r.parte_mole < 0.1);
    size_t tri = 0;
    for (const auto& f : r.faixas) tri += f.size() / 3;
    CHECK(tri > 100);
    // The same heat as a power gives the same temperature back.
    CadForca::PedidoCalor w = p;
    w.quente_c   = 0;
    w.potencia_w = r.potencia_w;
    const auto r2 = CadForca::testar_calor(w);
    REQUIRE(r2.ok);
    CHECK(r2.max_c == Approx(60).margin(2.5));
    CHECK(r2.potencia_w == Approx(w.potencia_w).epsilon(1e-4));                           // all that enters leaves
    w.potencia_w = r2.potencia_maxima_w;
    CHECK(CadForca::testar_calor(w).max_c == Approx(45).margin(0.01));
    w.material = "pc"; w.potencia_w = r.potencia_w;
    CHECK(CadForca::testar_calor(w).veredito == "aguenta");
    w.quente_c = 20; w.potencia_w = 0;
    CHECK_FALSE(CadForca::testar_calor(w).ok);
}

// ---- balance ---------------------------------------------------------------------------------------------------

TEST_CASE("Equilíbrio: bloco em pé", "[CadMundo]")
{
    const auto b = cubo(50, 50, 0, 20, 20, 40);
    const auto e = CadMundo::equilibrio(b, 1.24);
    INFO(e.erro);
    REQUIRE(e.ok);
    CHECK(e.massa_g == Approx(19.84).epsilon(1e-4));
    CHECK((e.centro - Vec3d(60, 60, 20)).norm() < 1e-3);
    CHECK(e.em_pe);
    CHECK(e.inclina_graus == Approx(std::atan2(10, 20) * 180 / M_PI).epsilon(1e-3));
    CHECK(e.empurrao_n == Approx(0.01984 * 9.80665 * 10 / 40).epsilon(1e-3));
    REQUIRE(e.pousos.size() == 6);
    double soma = 0;
    for (const auto& p : e.pousos) soma += p.chance;
    CHECK(soma == Approx(1).epsilon(1e-9));
    CHECK(std::abs(e.pousos.front().baixo.z()) < 1e-6);                   // it mostly ends lying down
    CHECK(e.pousos.front().chance > e.pousos.back().chance);
    // A load hanging far to the side tips it over.
    const auto c = CadMundo::equilibrio(b, 1.24, 0, 100, Vec3d(100, 60, 40));
    REQUIRE(c.ok);
    CHECK_FALSE(c.em_pe);
    CHECK(c.lado_fraco.x() == Approx(1).epsilon(1e-6));
    CHECK(c.empurrao_n == 0);
}

TEST_CASE("Equilíbrio: peça que não para em pé", "[CadMundo]")
{
    // An L on its short foot, with the weight far out of it.
    indexed_triangle_set m = cubo(0, 0, 0, 5, 20, 30);
    its_merge(m, cubo(0, 0, 30, 80, 20, 5));
    const auto e = CadMundo::equilibrio(m, 1.24);
    REQUIRE(e.ok);
    CHECK_FALSE(e.em_pe);
    CHECK(e.inclina_graus < 0);
    for (const auto& p : e.pousos) CHECK(p.baixo.z() > -0.99);
    CHECK_FALSE(CadMundo::equilibrio(indexed_triangle_set{}, 1.24).ok);
}

// ---- movement --------------------------------------------------------------------------------------------------

TEST_CASE("Movimento: braço que bate num poste", "[CadMundo]")
{
    // An arm turning about Z meets a post standing at 90 degrees.
    const std::vector<indexed_triangle_set> cs{cubo(0, -2, 0, 40, 4, 4), cubo(-3, 30, 0, 6, 6, 10)};
    CadMundo::Mexe g;
    g.corpos = {0}; g.giro = 180;
    auto r = CadMundo::testar_movimento(cs, {g}, 90);
    INFO(r.erro);
    REQUIRE(r.ok);
    REQUIRE(r.batidas.size() == 1);
    CHECK(r.batidas[0].t * 180 > 75);
    CHECK(r.batidas[0].t * 180 < 90);
    CHECK(r.batidas[0].fundo_mm > 0.08);
    g.giro = 60;
    r = CadMundo::testar_movimento(cs, {g}, 60);
    REQUIRE(r.ok);
    CHECK(r.batidas.empty());
    CHECK(r.passos == 61);
    // Touching faces are not a crash.
    g.giro = 0; g.curso = 5;
    CHECK(CadMundo::testar_movimento({cubo(0, 0, 0, 10, 10, 10), cubo(10, 0, 0, 10, 10, 10)}, {g}, 10).batidas.empty());
    CHECK_FALSE(CadMundo::testar_movimento(cs, {}, 10).ok);
}

TEST_CASE("Movimento: junta em cima de junta", "[CadMundo]")
{
    CadMundo::Mexe ombro, cotovelo;
    ombro.corpos = {0, 1}; ombro.giro = 90;
    cotovelo.corpos = {1}; cotovelo.origem = Vec3d(10, 0, 0); cotovelo.giro = 90;
    for (const auto& ordem : {std::vector<CadMundo::Mexe>{ombro, cotovelo}, std::vector<CadMundo::Mexe>{cotovelo, ombro}}) {
        const auto xf = CadMundo::poses_em(2, ordem, 1);
        CHECK((xf[0] * Vec3d(10, 0, 0) - Vec3d(0, 10, 0)).norm() < 1e-9);
        CHECK((xf[1] * Vec3d(20, 0, 0) - Vec3d(-10, 10, 0)).norm() < 1e-9);
    }
}

TEST_CASE("Movimento: engrenagens ligadas giram sem bater", "[CadMundo]")
{
    using namespace CadMecanica;
    // The pair as the "engrenagem" command makes it: 20 and 40 teeth, the second one facing the first.
    auto malha = [](const Engrenagem& e, double x, double giro) {
        SketchPlane  pl;
        const double a = giro * M_PI / 180;
        pl.origin = Vec3d(x, 0, 0);
        pl.x_axis = Vec3d(std::cos(a), std::sin(a), 0);
        pl.y_axis = Vec3d(-std::sin(a), std::cos(a), 0);
        CadDocument doc;
        const int   s = doc.add_sketch_entities(perfil_da_engrenagem(e), pl, "g");
        doc.add_extrude(s, 6, false, BooleanMode::New, "Gear");
        REQUIRE(doc.recompute());
        return doc.display_body_meshes.at(0).its;
    };
    Engrenagem a, b;
    a.dentes = 20; b.dentes = 40;
    const double d = distancia_entre_eixos(2, 20, 40);
    const std::vector<indexed_triangle_set> cs{malha(a, 0, 0), malha(b, d, giro_do_par(40))};
    CadMundo::Mexe m1, m2;
    m1.corpos = {0}; m1.giro = 36;
    m2.corpos = {1}; m2.origem = Vec3d(d, 0, 0); m2.giro = -18;
    const auto certo = CadMundo::testar_movimento(cs, {m1, m2}, 24);
    REQUIRE(certo.ok);
    CHECK(certo.completo);
    for (const auto& x : certo.batidas) INFO("bate em " << x.t << " fundo " << x.fundo_mm);
    CHECK(certo.batidas.empty());
    m2.giro = -30;                                    // the wrong ratio jams
    CHECK(CadMundo::testar_movimento(cs, {m1, m2}, 24).batidas.size() == 1);
    CHECK(CadMundo::testar_movimento(cs, {m1}, 24).batidas.size() == 1);
}

TEST_CASE("Notas do projeto: vão e voltam com a receita, e projeto sem notas não muda", "[CadMundo]")
{
    CadDocument doc;
    const int   s = doc.add_sketch(SketchShape::Rectangle, SketchPlane::XY(), 20, 10, 0, "s");
    doc.add_extrude(s, 5, false, BooleanMode::New, "e");
    REQUIRE(doc.recompute());
    const std::string sem = doc.serialize_recipe();
    doc.notas = "{\"guia\":{\"titulo\":\"Suporte\"}}";
    const std::string com = doc.serialize_recipe();
    CHECK(com.substr(0, sem.size()) == sem);          // older programs read the same bytes
    CadDocument d2;
    REQUIRE(d2.deserialize_recipe(com));
    CHECK(d2.notas == doc.notas);
    REQUIRE(d2.deserialize_recipe(sem));
    CHECK(d2.notas.empty());
    REQUIRE(d2.deserialize_recipe(com.substr(0, com.size() - 3)));     // cut short: the part opens all the same
    CHECK(d2.notas.empty());
    CHECK(d2.bodies.size() == 1);
    doc.clear();
    CHECK(doc.notas.empty());
}

// ---- organic shapes --------------------------------------------------------------------------------------------

TEST_CASE("Escultura: volume, superfície fechada e fusão suave", "[CadEscultura]")
{
    using namespace CadEscultura;
    Pedido p;
    p.formas = {bola(0, 0, 0, 20)};
    auto r = esculpir(p);
    INFO(r.erro);
    REQUIRE(r.ok);
    CHECK(r.volume == Approx(4 * M_PI * 8000 / 3).epsilon(0.01));
    CHECK(r.pedacos == 1);
    CHECK(int(r.malha.indices.size()) <= p.triangulos);

    p.formas = {bola(0, 0, 0, 20), bola(30, 0, 0, 14, 10)};
    const auto macia = esculpir(p);
    p.formas[1].misturar = 0;
    const auto seca = esculpir(p);
    REQUIRE((macia.ok && seca.ok));
    CHECK(macia.volume > seca.volume * 1.005);                            // the neck fills in
    CHECK(macia.pedacos == 1);

    // Cut, mirror, and a flat base.
    Forma tubo;
    tubo.tipo = Tipo::Tubo; tubo.pontos = {Vec3d(10, 0, 0), Vec3d(30, 0, 25)}; tubo.raios = {6, 3}; tubo.misturar = 4; tubo.espelhar = true;
    Forma furo;
    furo.tipo = Tipo::Cilindro; furo.raio = 5; furo.altura = 100; furo.corta = true;
    p.formas     = {bola(0, 0, 5, 20), tubo, furo};
    p.base_plana = true;
    r = esculpir(p);
    INFO(r.erro);
    REQUIRE(r.ok);
    CHECK(r.pedacos == 1);
    CHECK(distancia(p.formas, Vec3d(0, 0, 10)) > 0);
    CHECK(distancia(p.formas, Vec3d(-28, 0, 22)) < 0);
    BoundingBoxf3 bb;
    double        apoio = 0;
    for (const auto& v : r.malha.vertices) bb.merge(v.cast<double>());
    for (const auto& t : r.malha.indices) {
        const Vec3f a = r.malha.vertices[t[0]], b = r.malha.vertices[t[1]], c = r.malha.vertices[t[2]];
        if (std::max({std::abs(a.z()), std::abs(b.z()), std::abs(c.z())}) < 0.02f) apoio += (b - a).cross(c - a).norm() / 2;
    }
    CHECK(std::abs(bb.min.z()) < 0.02);
    CHECK(apoio > 0.9 * M_PI * (400 - 25 - 25));                         // a real flat foot, minus the hole
    CHECK(bb.max.x() == Approx(-bb.min.x()).margin(0.2));

    // Refusals.
    p.formas = {furo};
    CHECK_FALSE(esculpir(p).ok);
    p.formas = {bola(0, 0, 0, 0)};
    CHECK_FALSE(esculpir(p).ok);
    p.formas = {};
    CHECK_FALSE(esculpir(p).ok);
}

TEST_CASE("Escultura: cada tipo tem o volume certo", "[CadEscultura]")
{
    using namespace CadEscultura;
    auto vol = [](Forma f) { Pedido p; p.formas = {f}; p.triangulos = 20000; const auto r = esculpir(p); INFO(r.erro); REQUIRE(r.ok); return r.volume; };
    Forma f;
    f.tipo = Tipo::Elipsoide; f.tamanho = Vec3d(40, 20, 30);
    CHECK(vol(f) == Approx(M_PI / 6 * 24000).epsilon(0.015));
    f = Forma{}; f.tipo = Tipo::Caixa; f.tamanho = Vec3d(40, 20, 30); f.giro = Vec3d(20, 30, 40);
    CHECK(vol(f) == Approx(24000).epsilon(0.015));
    f = Forma{}; f.tipo = Tipo::Cilindro; f.raio = 10; f.altura = 30;
    CHECK(vol(f) == Approx(M_PI * 3000).epsilon(0.015));
    f = Forma{}; f.tipo = Tipo::Cone; f.raio = 12; f.raio2 = 6; f.altura = 30;
    CHECK(vol(f) == Approx(M_PI * 30 / 3 * (144 + 72 + 36)).epsilon(0.015));
    f = Forma{}; f.tipo = Tipo::Toro; f.raio = 20; f.raio2 = 5;
    CHECK(vol(f) == Approx(2 * M_PI * M_PI * 20 * 25).epsilon(0.015));
}

TEST_CASE("Escultura: vira corpo sólido do CAD", "[CadEscultura]")
{
    using namespace CadEscultura;
    Pedido p;
    p.formas     = {bola(0, 0, 14, 20), bola(0, 0, 45, 13, 8)};
    p.base_plana = true;
    const auto t0 = std::chrono::steady_clock::now();
    const auto r  = esculpir(p);
    const auto t1 = std::chrono::steady_clock::now();
    REQUIRE(r.ok);
    const TopoDS_Shape s  = corpo(r.malha);
    const auto         t2 = std::chrono::steady_clock::now();
    WARN("escultura " << std::chrono::duration<double>(t1 - t0).count() << " s, corpo " << std::chrono::duration<double>(t2 - t1).count() << " s, "
         << r.malha.indices.size() << " triângulos");
    CHECK(BRepCheck_Analyzer(s).IsValid());
    double base = 0;   // the largest flat face is the whole foot
    for (TopExp_Explorer e(s, TopAbs_FACE); e.More(); e.Next()) { GProp_GProps a; BRepGProp::SurfaceProperties(e.Current(), a); base = std::max(base, a.Mass()); }
    CHECK(base == Approx(M_PI * (400 - 196)).epsilon(0.03));
    // The usual tools work on it: a hole from the top.
    const TopoDS_Shape furado = BRepAlgoAPI_Cut(s, BRepPrimAPI_MakeCylinder(gp_Ax2(gp_Pnt(0, 0, -5), gp_Dir(0, 0, 1)), 4, 100).Shape()).Shape();
    CHECK(BRepCheck_Analyzer(furado).IsValid());
    WARN("furo " << std::chrono::duration<double>(std::chrono::steady_clock::now() - t2).count() << " s");
    GProp_GProps g;
    BRepGProp::VolumeProperties(s, g);
    CHECK(g.Mass() == Approx(r.volume).epsilon(0.01));
}
