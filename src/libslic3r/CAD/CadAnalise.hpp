#ifndef slic3r_CadAnalise_hpp_
#define slic3r_CadAnalise_hpp_

// Filuna CAD: what the customer's AI needs to judge a body without seeing it.
//  - Edge selection by geometry ("topo", "base", "verticais"...), so a fillet or a chamfer can be asked for
//    without first reading edge ids that expire with the next rebuild.
//  - The printability report ("laudo") of one body: closed solid, volume, loose pieces, fits and sits on the
//    bed, support area and whether the centre of mass falls inside it. Pure OCCT, no GUI, cheap enough to run
//    after every modelling step.

#include <TopoDS_Shape.hxx>

#include <array>
#include <string>
#include <vector>

namespace Slic3r { namespace CadAnalise {

enum class Arestas { Topo, Base, Verticais, Horizontais, Circulares, Todas };

// "topo" | "base" | "verticais" | "horizontais" | "circulares" | "todas" (also the English names).
bool arestas_de_nome(const std::string& nome, Arestas& out);
const char* nomes_de_arestas();   // the accepted names, for error hints

// Edge ids of `shape` (indices into TopExp::MapShapes(shape, TopAbs_EDGE), the ids query_topology and the
// fillet/chamfer handlers use) that match `qual`. Seam edges of closed surfaces and degenerate edges are never
// returned: neither is a real edge a fillet could round.
//   topo        both ends and the middle at the body's highest Z
//   base        both ends and the middle at the body's lowest Z
//   verticais   straight edges along +-Z
//   horizontais edges lying in one horizontal plane (lines and arcs)
//   circulares  circles and circular arcs
//   todas       every real edge
std::vector<int> selecionar_arestas(const TopoDS_Shape& shape, Arestas qual, double tol = 0.01);

// The printer's bed in world mm (the Design tab's world is the bed's: the modelling origin is its centre).
struct Mesa {
    double xmin{0}, ymin{0}, xmax{256}, ymax{256}, zmax{256};
    bool   do_perfil{false};   // false = the printer profile could not be read; these are the 256 mm defaults
};

struct LaudoCorpo {
    bool                  fechado{false};
    double                volume_mm3{0};
    int                   pedacos{0};          // solids in the body
    std::array<double, 3> min{}, max{};        // world bounding box
    bool                  cabe_na_mesa{false};
    bool                  fora_da_mesa{false};
    double                apoio_mm2{0};        // planar faces facing down at the lowest Z
    bool                  centro_massa_no_apoio{false};
    std::array<double, 3> centro_massa{};
    std::vector<std::string> codigos;          // corpo_aberto, volume_zero, pedacos_soltos, nao_cabe_na_mesa, fora_da_mesa, pode_tombar
};

// Codes that stop the part from going to the printer, as opposed to warnings.
bool codigo_bloqueia(const std::string& codigo);

// `max_faces_check`: above this face count the full BRepCheck pass is skipped (the closedness test still runs),
// so a big imported solid does not cost seconds after every step.
LaudoCorpo laudar_corpo(const TopoDS_Shape& shape, const Mesa& mesa, int max_faces_check = 3000);

// ---- Technical document of a project (documento técnico, item 11 of 2.5.109) --------------------------------
// The six ways a body can lie on the bed, judged on a tessellation: contact area on the bed, area that faces
// down more steeply than 45 degrees above the bed (it needs support; bridges count too, so it is an upper bound)
// and the printed height. The first entry is the body as it is now (down = -Z).
struct Orientacao {
    std::string           nome;          // "como_esta", "de_cabeca_para_baixo", "deitado_+x", ...
    std::array<double, 3> baixo{};       // the direction that points into the bed
    double                apoio_mm2{0};
    double                suporte_mm2{0};
    double                altura_mm{0};
};
std::vector<Orientacao> orientacoes(const TopoDS_Shape& shape);
// Index of the best one: least support, then most contact, then lowest. Ties (within 15%) keep the current one.
int melhor_orientacao(const std::vector<Orientacao>& os);

// Cylindrical faces grouped by diameter: holes (the material is outside) and pins (the material is inside).
struct Cilindro {
    double diametro_mm{0};
    int    quantidade{0};   // distinct axes
    bool   furo{true};
};
std::vector<Cilindro> furos_e_pinos(const TopoDS_Shape& shape);

// Smallest distance between two shapes (0 when they touch or overlap), -1 when OCCT cannot measure it.
double distancia(const TopoDS_Shape& a, const TopoDS_Shape& b);
// Volume both shapes share (they cross each other), 0 when they don't, -1 when the boolean fails.
double volume_comum(const TopoDS_Shape& a, const TopoDS_Shape& b);

// The gap between two parts, named the way the FDM guide of the parametrics names it (0.2-0.3 mm fit,
// 0.35-0.5 mm joint). `movel` = one of them turns or slides on the other.
struct Folga {
    std::string tipo;     // atravessa, encostado, justo, pressao, encaixe, encaixe_folgado, articulacao, livre
    std::string texto;    // the plain-words explanation shown to the customer
    bool        bloqueia{false};
    bool        aviso{false};
};
Folga classificar_folga(double distancia_mm, double comum_mm3, bool movel);

// How far a moving part turns (degrees) or slides (mm) before it hits a fixed one. Each side is either the
// value where it first hits, or `livre` when it reached the end of the search (360 degrees / the reach).
// `medido` = false when the time budget ran out before both sides were known.
struct Faixa {
    double menos{0}, mais{0};
    bool   livre_menos{false}, livre_mais{false};
    bool   medido{true};
    bool   preso_no_inicio{false};   // it already crosses a fixed part where it stands
};
Faixa faixa_de_giro(const TopoDS_Shape& movel, const std::vector<TopoDS_Shape>& fixos, const std::array<double, 3>& origem,
                    const std::array<double, 3>& eixo, double passo_graus = 5.0, double tempo_s = 4.0);
Faixa faixa_de_curso(const TopoDS_Shape& movel, const std::vector<TopoDS_Shape>& fixos, const std::array<double, 3>& eixo,
                     double alcance_mm, double passo_mm = 0.5, double tempo_s = 4.0);

}} // namespace Slic3r::CadAnalise

#endif // slic3r_CadAnalise_hpp_
