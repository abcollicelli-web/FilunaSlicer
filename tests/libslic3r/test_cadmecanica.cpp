// Filuna CAD: gears, joints, exploded view, cut list, DXF, honeycomb and the strength test.
#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>

#include "libslic3r/CAD/CadDocument.hpp"
#include "libslic3r/CAD/CadForca.hpp"
#include "libslic3r/CAD/CadMecanica.hpp"
#include "libslic3r/CAD/GeometryEngine.hpp"

#include <BRepAdaptor_Surface.hxx>
#include <BRepAlgoAPI_Common.hxx>
#include <BRepAlgoAPI_Cut.hxx>
#include <BRepAlgoAPI_Fuse.hxx>
#include <BRepBuilderAPI_Transform.hxx>
#include <BRepCheck_Analyzer.hxx>
#include <BRepGProp.hxx>
#include <BRepPrimAPI_MakeBox.hxx>
#include <BRepPrimAPI_MakeCylinder.hxx>
#include <BRepPrimAPI_MakeSphere.hxx>
#include <GProp_GProps.hxx>
#include <gp_Ax2.hxx>
#include <gp_Trsf.hxx>

#include <cmath>
#include <set>
#include <sstream>
#include <string>

using namespace Slic3r;
using namespace Slic3r::CadMecanica;
using Catch::Approx;

namespace {

double volume(const TopoDS_Shape& s) { GProp_GProps g; BRepGProp::VolumeProperties(s, g); return std::abs(g.Mass()); }

TopoDS_Shape caixa(double x, double y, double z, double dx, double dy, double dz) { return BRepPrimAPI_MakeBox(gp_Pnt(x, y, z), dx, dy, dz).Shape(); }
TopoDS_Shape cilindro(double x, double y, double z, double r, double h)
{
    return BRepPrimAPI_MakeCylinder(gp_Ax2(gp_Pnt(x, y, z), gp_Dir(0, 0, 1)), r, h).Shape();
}

TopoDS_Shape girar_mover(const TopoDS_Shape& s, double graus, double x)
{
    gp_Trsf a, b;
    a.SetRotation(gp_Ax1(gp_Pnt(0, 0, 0), gp_Dir(0, 0, 1)), graus * M_PI / 180);
    b.SetTranslation(gp_Vec(x, 0, 0));
    return BRepBuilderAPI_Transform(s, b * a, true).Shape();
}

TopoDS_Shape solido(const Engrenagem& e, double h)
{
    CadDocument doc;
    const int   s = doc.add_sketch_entities(perfil_da_engrenagem(e), SketchPlane::XY(), "Engrenagem");
    doc.add_extrude(s, h, false, BooleanMode::New, "E");
    const bool ok = doc.recompute();
    INFO(doc.error);
    REQUIRE(ok);
    REQUIRE(doc.bodies.size() == 1);
    CHECK(BRepCheck_Analyzer(doc.bodies[0].shape).IsValid());
    return doc.bodies[0].shape;
}

int face_virada(const TopoDS_Shape& s, const gp_Dir& d)
{
    const auto fs = GeometryEngine::faces_of(s);
    for (size_t i = 0; i < fs.size(); ++i) {
        BRepAdaptor_Surface a(fs[i]);
        if (a.GetType() != GeomAbs_Plane) continue;
        gp_Dir n = a.Plane().Axis().Direction();
        if (fs[i].Orientation() == TopAbs_REVERSED) n.Reverse();
        if (n.Dot(d) > 0.999) return int(i);
    }
    return -1;
}

int conta(const std::string& t, const std::string& o)
{
    int n = 0;
    for (size_t p = t.find(o); p != std::string::npos; p = t.find(o, p + o.size())) ++n;
    return n;
}

} // namespace

TEST_CASE("Engrenagem: medidas, sólido válido e furo", "[CadMecanica][engrenagem]")
{
    Engrenagem e;
    e.modulo = 2; e.dentes = 20; e.furo = 8;
    const auto m = medidas_da_engrenagem(e);
    CHECK(m.diametro_primitivo == Approx(40));
    CHECK(m.diametro_externo == Approx(44));
    CHECK(m.diametro_raiz == Approx(35));
    const TopoDS_Shape s = solido(e, 10);
    const double       v = volume(s) / 10;
    CHECK(v > M_PI * (17.5 * 17.5 - 16));    // more than the root circle, less than the tip circle
    CHECK(v < M_PI * (22 * 22 - 16));
    CHECK(v == Approx(M_PI * (20 * 20 - 16)).epsilon(0.06));

    for (int z : {8, 12, 17, 41, 42, 60, 120}) {   // below and above the point where the base circle meets the root
        INFO("dentes " << z);
        Engrenagem k;
        k.dentes = z;
        CHECK(volume(solido(k, 5)) > 0);
    }
    e.furo = 34.5;
    CHECK_THROWS(perfil_da_engrenagem(e));
    e.furo = 0; e.dentes = 5;
    CHECK_THROWS(perfil_da_engrenagem(e));
}

TEST_CASE("Engrenagem: um par engrena sem se atravessar", "[CadMecanica][engrenagem]")
{
    Engrenagem a, b;
    a.dentes = 20; b.dentes = 30; a.folga = b.folga = 0.1;
    const double d = distancia_entre_eixos(2, 20, 30);
    CHECK(d == Approx(50));
    const TopoDS_Shape sa = solido(a, 5), sb = solido(b, 5);
    for (double g : {0.0, 3.0, 9.0, 13.5}) {
        INFO("giro " << g);
        // b has a tooth on its -X side (30 teeth, half a turn = 15 pitches): turn it half a pitch to face a's tooth with a gap
        const TopoDS_Shape ra = girar_mover(sa, g, 0), rb = girar_mover(sb, giro_do_par(30) - g * 20 / 30, d);
        const double       comum = volume(BRepAlgoAPI_Common(ra, rb).Shape());
        CHECK(comum < 0.02);
        // and the teeth do reach into each other: without the half pitch they collide
        if (g == 0.0) CHECK(volume(BRepAlgoAPI_Common(ra, girar_mover(sb, 0, d)).Shape()) > 5);
    }
}

TEST_CASE("Engrenagem interna e cremalheira", "[CadMecanica][engrenagem]")
{
    Engrenagem anel, pinhao, reta;
    anel.tipo = TipoEngrenagem::Interna; anel.dentes = 40;
    pinhao.dentes = 16;
    const TopoDS_Shape sa = solido(anel, 5), sp = solido(pinhao, 5);
    const double       d  = distancia_entre_eixos(2, 16, 40, true);
    CHECK(d == Approx(24));
    // The ring's gaps are where the outline's teeth are: one on +X, like the pinion's tooth.
    CHECK(giro_do_par(16, true) == 0);
    CHECK(giro_do_par(17) == 0);
    CHECK(volume(BRepAlgoAPI_Common(sa, girar_mover(sp, giro_do_par(16, true), d)).Shape()) < 0.05);
    CHECK(volume(BRepAlgoAPI_Common(sa, girar_mover(sp, 11.25, d)).Shape()) > 5);

    reta.tipo = TipoEngrenagem::Cremalheira; reta.dentes = 10;
    const TopoDS_Shape sr = solido(reta, 5);
    CHECK(volume(sr) > 0);
    CHECK(medidas_da_engrenagem(reta).passo == Approx(2 * M_PI));
}

TEST_CASE("Juntas: quem vai junto, pose e vista explodida", "[CadMecanica][juntas]")
{
    std::vector<Junta> js(3);
    js[0].corpo_fixo = 0; js[0].corpo_movel = 1; js[0].tipo = 2; js[0].origem = Vec3d(10, 0, 0);
    js[1].corpo_fixo = 1; js[1].corpo_movel = 2; js[1].tipo = 3;
    js[2].corpo_fixo = 2; js[2].corpo_movel = 1;                      // a loop must not hang
    CHECK(corpos_levados(js, 1) == std::vector<int>{1, 2});
    CHECK(corpos_levados(js, 5) == std::vector<int>{5});
    const Vec3d p = pose_da_junta(js[0], 90, 5) * Vec3d(20, 0, 1);
    CHECK((p - Vec3d(10, 10, 6)).norm() < 1e-9);

    auto cx = [](double x0, double y0, double z0, double x1, double y1, double z1) { Caixa c; c.min = Vec3d(x0, y0, z0); c.max = Vec3d(x1, y1, z1); c.vazia = false; return c; };
    // A pin inside a block's hole, and a lid on top.
    const std::vector<Caixa> cs{cx(0, 0, 0, 40, 40, 20), cx(15, 15, 0, 25, 25, 20), cx(0, 0, 20, 40, 40, 25)};
    std::vector<Junta> pino(1);
    pino[0].corpo_fixo = 0; pino[0].corpo_movel = 1; pino[0].tipo = 4;
    const auto fora = explodir(cs, pino, 1.0);
    CHECK(fora[0].norm() < 1e-9);
    CHECK(fora[1].z() > 20);                 // clear of the block
    CHECK(fora[2].z() > 0);
    CHECK(explodir(cs, pino, 0.0)[1].norm() < 1e-12);
}

TEST_CASE("Chapas: lista de corte e DXF", "[CadMecanica][dxf]")
{
    const TopoDS_Shape chapa = BRepAlgoAPI_Cut(BRepAlgoAPI_Cut(caixa(0, 0, 0, 60, 100, 3), cilindro(15, 20, -1, 4, 9)).Shape(), cilindro(45, 80, -1, 2, 9)).Shape();
    const Chapa        c     = medir_chapa(chapa);
    INFO(c.motivo);
    REQUIRE(c.plana);
    CHECK(c.espessura == Approx(3));
    CHECK(c.largura == Approx(100));
    CHECK(c.altura == Approx(60));
    CHECK(c.furos == 2);
    CHECK(c.corte == Approx(320 + 2 * M_PI * 6).epsilon(1e-4));
    CHECK(c.plano.x_axis.cross(c.plano.y_axis).dot(c.plano.normal) == Approx(1));

    std::vector<std::pair<int, std::string>> fora;
    const TopoDS_Shape rebaixo = BRepAlgoAPI_Cut(caixa(0, 0, 0, 50, 50, 5), caixa(10, 10, 3, 20, 20, 9)).Shape();
    const auto lista = lista_de_corte({caixa(0, 0, 0, 30, 20, 3), chapa, girar_mover(chapa, 33, 200), rebaixo, caixa(0, 0, 0, 30, 20, 6),
                                       BRepPrimAPI_MakeSphere(10).Shape()}, &fora);
    REQUIRE(lista.size() == 3);
    CHECK(lista[0].chapa.espessura == Approx(6));
    CHECK(lista[2].corpos == std::vector<int>{1, 2});      // the turned copy counts as the same part
    REQUIRE(fora.size() == 2);
    CHECK(fora[0].first == 3);
    CHECK(fora[1].first == 5);

    const std::string d = dxf_das_chapas({{c, 2, "Lateral ção"}});
    CHECK(d.find("AC1009") != std::string::npos);
    CHECK(d.find("CORTE_3_0MM") != std::string::npos);
    CHECK(conta(d, "\nCIRCLE\n") == 4);
    CHECK(conta(d, "\nLINE\n") == 8);
    CHECK(d.substr(d.size() - 4) == "EOF\n");
    for (unsigned char ch : d) REQUIRE(ch < 128);

    // A rounded corner is an arc of 90 degrees with its centre in the right place, not a polyline.
    const TopoDS_Shape r = BRepAlgoAPI_Fuse(caixa(0, 0, 0, 40, 30, 4), cilindro(40, 15, 0, 15, 4)).Shape();
    const Chapa        o = medir_chapa(r);
    INFO(o.motivo);
    REQUIRE(o.plana);
    const std::string dr = dxf_das_chapas({{o, 1, "oval"}});
    CHECK(conta(dr, "\nARC\n") >= 1);
    CHECK(conta(dr, "\nLINE\n") == 3);      // the seam between the two parts is not a cut
    CHECK(conta(dr, "\nPOLYLINE\n") == 0);
}

TEST_CASE("Colmeia: só células inteiras, longe da borda e dos furos", "[CadMecanica][colmeia]")
{
    const TopoDS_Shape s  = BRepAlgoAPI_Cut(caixa(0, 0, 0, 80, 50, 4), cilindro(40, 25, -1, 8, 9)).Shape();
    const int          f  = face_virada(s, gp_Dir(0, 0, 1));
    REQUIRE(f >= 0);
    CadDocument doc;
    SketchPlane pl;
    pl.origin = Vec3d(40, 25, 4);
    const auto reg = colmeia(GeometryEngine::face_by_index(s, f), pl, 6, 1.6, 3, 600);
    const int  n   = int(reg.size());
    CHECK(n > 20);
    for (const auto& r : reg) for (const Vec2d& v : r.at(0)) {
        const Vec3d p = pl.to_world(v);
        CHECK(p.x() >= 3 - 1e-6); CHECK(p.x() <= 77 + 1e-6);
        CHECK(p.y() >= 3 - 1e-6); CHECK(p.y() <= 47 + 1e-6);
        CHECK(std::hypot(p.x() - 40, p.y() - 25) >= 11 - 0.03);
    }
    CHECK_THROWS(colmeia(GeometryEngine::face_by_index(s, f), pl, 6, 1.6, 3, 10));
    CHECK_THROWS(colmeia(GeometryEngine::face_by_index(s, f), pl, 60, 1.6, 3, 600));

    // Cut for real: every cell takes its hexagon out of the plate, and the part stays one valid solid.
    doc.add_sketch(SketchShape::Rectangle, SketchPlane::XY(), 80, 50, 0, "Placa");
    doc.add_extrude(0, 4, false, BooleanMode::New, "E");
    REQUIRE(doc.recompute());
    // The face's own frame looks out of the part, above and below: cutting is always "flip".
    SketchPlane topo, baixo;
    const int   ft = face_virada(doc.bodies[0].shape, gp_Dir(0, 0, 1));
    REQUIRE(doc.plane_of_face(0, ft, topo));
    REQUIRE(doc.plane_of_face(0, face_virada(doc.bodies[0].shape, gp_Dir(0, 0, -1)), baixo));
    CHECK(topo.normal.z() == Approx(1));
    CHECK(baixo.normal.z() == Approx(-1));
    CadFeature c;
    c.type             = CadFeatureType::Sketch;
    c.plane            = topo;
    c.imported_regions = colmeia(GeometryEngine::face_by_index(doc.bodies[0].shape, face_virada(doc.bodies[0].shape, gp_Dir(0, 0, 1))), topo, 6, 1.6, 3, 600);
    doc.features.push_back(c);
    const int x = doc.add_extrude(2, 4, false, BooleanMode::Cut, "Colmeia");
    doc.features[x].flip = true;
    const bool ok = doc.recompute();
    INFO(doc.error);
    REQUIRE(ok);
    REQUIRE(doc.bodies.size() == 1);
    CHECK(BRepCheck_Analyzer(doc.bodies[0].shape).IsValid());
    CHECK(volume(doc.bodies[0].shape) == Approx(16000 - 4 * c.imported_regions.size() * 36 * std::sqrt(3.0) / 2).epsilon(1e-4));
}

TEST_CASE("Teste de força: viga em balanço bate com a fórmula", "[CadForca]")
{
    // 100 x 10 x 10 mm in PLA, held at x = 0, 10 N down at the far end.
    CadForca::Pedido p;
    p.corpo         = caixa(100, 100, 0, 100, 10, 10);
    p.presa.lado    = "esquerda";
    p.forca_em.lado = "direita";
    p.forca_n       = 10;
    p.direcao       = Vec3d(0, 0, -1);
    for (int el : {3000, 40000}) {
        INFO("elementos " << el);
        p.elementos  = el;
        const auto r = CadForca::testar(p);
        INFO(r.erro);
        REQUIRE(r.ok);
        const double flecha = 10 * 1e6 / (3 * 3500 * (10 * 1000.0 / 12));      // F L^3 / 3 E I
        CHECK(r.desloc_max_mm == Approx(flecha).epsilon(0.03));
        CHECK(r.tensao_mpa == Approx(6.0).epsilon(0.12));                      // 6 F L / b h^2
        CHECK(r.desloc_onde.x() == Approx(200).margin(0.01));
        CHECK((r.forca - Vec3d(0, 0, -10)).norm() < 1e-9);
        CHECK(r.veredito == "aguenta");
        CHECK(r.erro_volume < 1e-6);
    }
    // Twice the force, twice everything; the force that keeps the margin does not change.
    const auto a = CadForca::testar(p);
    p.forca_n    = 200;
    const auto b = CadForca::testar(p);
    CHECK(b.desloc_max_mm == Approx(20 * a.desloc_max_mm).epsilon(1e-3));
    CHECK(b.forca_maxima_n == Approx(a.forca_maxima_n).epsilon(1e-3));
    CHECK(b.veredito == "quebra");
}

TEST_CASE("Teste de força: parede fina com poucos elementos", "[CadForca]")
{
    // A 60 x 20 x 1.2 mm tab: with ordinary bricks this would come out several times too stiff.
    CadForca::Pedido p;
    p.corpo = caixa(0, 0, 0, 60, 20, 1.2);
    p.presa.lado = "esquerda"; p.forca_em.lado = "direita"; p.forca_n = 0.5; p.direcao = Vec3d(0, 0, -1); p.elementos = 1500;
    const auto   r      = CadForca::testar(p);
    INFO(r.erro);
    REQUIRE(r.ok);
    const double flecha = 0.5 * 216000 / (3 * 3500 * (20 * 1.728 / 12));
    CHECK(r.desloc_max_mm == Approx(flecha).epsilon(0.08));
}

TEST_CASE("Teste de força: tração, faces escolhidas e camadas", "[CadForca]")
{
    // A post pulled up by its top: stress F/A everywhere, all of it across the layers.
    CadForca::Pedido p;
    p.corpo          = caixa(0, 0, 0, 10, 10, 60);
    p.presa.faces    = {face_virada(p.corpo, gp_Dir(0, 0, -1))};
    p.forca_em.faces = {face_virada(p.corpo, gp_Dir(0, 0, 1))};
    p.forca_n        = 1000;
    p.direcao        = Vec3d(0, 0, 1);
    p.elementos      = 6000;
    auto r = CadForca::testar(p);
    INFO(r.erro);
    REQUIRE(r.ok);
    CHECK(r.desloc_max_mm == Approx(1000 * 60 / (100 * 3500.0)).epsilon(0.03));
    CHECK(r.tensao_mpa == Approx(10).epsilon(0.25));
    CHECK(r.fator_camada > 0);
    CHECK(r.fator_camada < r.fator);
    // No direction = into the face: pushes down, and nothing pulls the layers apart.
    p.direcao = Vec3d::Zero();
    r         = CadForca::testar(p);
    REQUIRE(r.ok);
    CHECK(r.forca.z() == Approx(-1000));
    CHECK(r.fator > 2.5);
    size_t tri = 0;
    for (const auto& f : r.faixas) tri += f.size() / 3;
    CHECK(tri > 100);
}

TEST_CASE("Teste de força: a placa com furo concentra a tensão, e os erros se explicam", "[CadForca]")
{
    CadForca::Pedido p;
    p.corpo = BRepAlgoAPI_Cut(caixa(0, 0, 0, 100, 40, 4), cilindro(50, 20, -1, 6, 9)).Shape();
    p.presa.lado = "esquerda"; p.forca_em.lado = "direita"; p.forca_n = 400; p.direcao = Vec3d(1, 0, 0); p.elementos = 60000;
    const auto r = CadForca::testar(p);
    INFO(r.erro);
    REQUIRE(r.ok);
    CHECK(r.erro_volume < 0.02);
    // Nominal 400 / ((40 - 12) * 4) = 3.57 MPa, Kt about 2.35 for d/w = 0.3: 8.4 MPa at the hole's edge (steps add some).
    CHECK(r.tensao_max_mpa > 7.0);
    CHECK(r.tensao_max_mpa < 11.5);
    CHECK(std::abs(r.tensao_onde.x() - 50) < 3);

    p.forca_em.lado = "esquerda";
    CHECK_FALSE(CadForca::testar(p).ok);
    p.forca_em.lado = "xyz";
    CHECK(CadForca::testar(p).erro.find("base, topo") != std::string::npos);
    // The hole's wall goes all the way round: "into the face" has no direction there.
    const auto fs = GeometryEngine::faces_of(p.corpo);
    for (size_t i = 0; i < fs.size(); ++i)
        if (BRepAdaptor_Surface(fs[i]).GetType() == GeomAbs_Cylinder) p.forca_em.faces = {int(i)};
    REQUIRE_FALSE(p.forca_em.faces.empty());
    p.direcao = Vec3d::Zero();
    CHECK(CadForca::testar(p).erro.find("dire") != std::string::npos);
    p.direcao = Vec3d(0, 0, -1);
    CHECK(CadForca::testar(p).ok);
    // Two separate blocks: the force on the loose one cannot reach the held one.
    CadForca::Pedido s;
    s.corpo = BRepAlgoAPI_Fuse(caixa(0, 0, 0, 10, 10, 10), caixa(30, 0, 0, 10, 10, 10)).Shape();
    s.presa.lado = "esquerda"; s.forca_em.lado = "direita"; s.forca_n = 1;
    CHECK(CadForca::testar(s).erro.find("não se liga") != std::string::npos);
    CHECK(CadForca::material_de("PETG-CF").id == std::string("petg"));
    CHECK(CadForca::material_de("PA6-CF").id == std::string("nylon"));
}

TEST_CASE("Rosca, varredura e transição com os planos que a IA usa", "[CadMecanica][ia]")
{
    // The bed centre is the modelling origin: everything stands there, sketches included.
    CadDocument doc;
    doc.modeling_origin = Vec3d(128, 128, 0);
    auto plano = [&](SketchPlane p, double off) { p.origin = doc.modeling_origin + p.normal * off; return p; };
    // Threaded rod M8 (no body yet: it makes the rod), then a sweep and a loft as new bodies.
    doc.add_thread(4, 1.25, 20, 0.6134 * 1.25, false, 0, 0, plano(SketchPlane::XY(), 0), "M8");
    REQUIRE(doc.recompute());
    CHECK(volume(doc.bodies[0].shape) < M_PI * 16 * 20);
    CHECK(volume(doc.bodies[0].shape) > M_PI * 3.2 * 3.2 * 20);

    SketchEntity c;
    c.type = SketchEntity::Type::Circle;
    c.center = Vec2d(30, 0); c.radius = 3;
    const int perfil = doc.add_sketch_entities({c}, plano(SketchPlane::XY(), 0), "Perfil");
    SketchEntity l;
    l.p0 = Vec2d(30, 0); l.p1 = Vec2d(30, 40);
    const int caminho = doc.add_sketch_entities({l}, plano(SketchPlane::XZ(), 0), "Caminho");
    Vec3d       inicio, sentido;
    std::string motivo;
    REQUIRE(doc.path_start(caminho, inicio, sentido, motivo));
    CHECK((inicio - Vec3d(158, 128, 0)).norm() < 1e-9);
    CHECK((sentido - Vec3d(0, 0, 1)).norm() < 1e-9);
    CHECK_FALSE(doc.path_start(0, inicio, sentido, motivo));   // a thread is not a path
    CHECK_FALSE(motivo.empty());
    doc.add_sweep(perfil, caminho, BooleanMode::New, "Tubo");
    REQUIRE(doc.recompute());
    REQUIRE(doc.bodies.size() == 2);
    CHECK(volume(doc.bodies[1].shape) == Approx(M_PI * 9 * 40).epsilon(1e-3));

    c.center = Vec2d(-30, 0); c.radius = 10;
    const int baixo = doc.add_sketch_entities({c}, plano(SketchPlane::XY(), 0), "Baixo");
    c.radius = 5;
    const int cima = doc.add_sketch_entities({c}, plano(SketchPlane::XY(), 30), "Cima");
    doc.add_loft({baixo, cima}, true, BooleanMode::New, "Cone");
    REQUIRE(doc.recompute());
    REQUIRE(doc.bodies.size() == 3);
    CHECK(volume(doc.bodies[2].shape) == Approx(M_PI * 30 / 3 * (100 + 50 + 25)).epsilon(5e-3));
}

TEST_CASE("Mola: arame redondo pela hélice, com o plano do começo do caminho", "[CadMecanica][ia]")
{
    CadDocument doc;
    const int   h = doc.add_helix(SketchPlane::XY(), 10, 4, 20, false, 0, "Helice");
    Vec3d       p, t;
    std::string motivo;
    REQUIRE(doc.path_start(h, p, t, motivo));
    CHECK((p - Vec3d(10, 0, 0)).norm() < 1e-6);
    SketchEntity c;
    c.type   = SketchEntity::Type::Circle;
    c.radius = 1;
    const int perfil = doc.add_sketch_entities({c}, SketchPlane::normal_a(p, t), "Arame");
    doc.add_sweep(perfil, h, BooleanMode::New, "Mola");
    const bool ok = doc.recompute();
    INFO(doc.error);
    REQUIRE(ok);
    CHECK(volume(doc.bodies[0].shape) == Approx(M_PI * 5 * std::hypot(2 * M_PI * 10, 4)).epsilon(0.02));
}

TEST_CASE("Pose para ver: a junta do documento gira, corre e abre, sem mexer na peça", "[CadMecanica][juntas]")
{
    CadDocument doc;
    doc.add_sketch(SketchShape::Rectangle, SketchPlane::XY(), 40, 40, 0, "Base");
    doc.add_extrude(0, 10, false, BooleanMode::New, "Base");
    doc.add_sketch(SketchShape::Rectangle, SketchPlane::XY(), 20, 6, 0, "Braco");
    doc.add_extrude(2, 4, false, BooleanMode::New, "Braco");
    CadFeature cs;
    cs.type            = CadFeatureType::CoordSys;
    cs.coordsys_body   = 0;
    cs.coordsys_point  = Vec3d(0, 0, 10);
    doc.features.push_back(cs);
    cs.coordsys_body   = 1;
    cs.coordsys_point  = Vec3d(0, 0, 0);
    doc.features.push_back(cs);
    const int m = doc.add_mate(2, 4, 5, 0, 0, false, "Pino");
    const bool ok = doc.recompute();
    INFO(doc.error);
    REQUIRE(ok);
    REQUIRE(doc.bodies.size() == 2);
    const auto js = juntas_do_documento(doc, {});
    REQUIRE(js.size() == 1);
    CHECK(js[0].corpo_fixo == 0);
    CHECK(js[0].corpo_movel == 1);
    CHECK((js[0].origem - Vec3d(0, 0, 10)).norm() < 1e-9);
    CHECK((js[0].eixo - Vec3d(0, 0, 1)).norm() < 1e-9);

    Pose p;
    p.junta = m; p.giro = 90;
    auto xf = poses_de_vista(doc, {}, p);
    CHECK(xf[0].isApprox(Transform3d::Identity()));
    CHECK((xf[1] * Vec3d(10, 0, 12) - Vec3d(0, 10, 12)).norm() < 1e-9);
    p.curso = 3;
    CHECK_THROWS(poses_de_vista(doc, {}, p));              // a pin does not slide
    p.curso = 0; p.junta = 0;
    CHECK_THROWS(poses_de_vista(doc, {}, p));              // a sketch is not a joint
    p = Pose{};
    p.explodir = 1;
    xf = poses_de_vista(doc, {}, p);
    CHECK(xf[0].isApprox(Transform3d::Identity()));
    CHECK(xf[1].translation().z() > 1);
    // On a body the customer moved with the gizmo, the joint goes along.
    Transform3d t = Transform3d::Identity();
    t.translate(Vec3d(50, 0, 0));
    CHECK((juntas_do_documento(doc, {t, t})[0].origem - Vec3d(50, 0, 10)).norm() < 1e-9);
}
