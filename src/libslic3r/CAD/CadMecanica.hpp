#ifndef slic3r_CadMecanica_hpp_
#define slic3r_CadMecanica_hpp_

// Filuna CAD: mechanical helpers with no GUI, so the tests can drive them.
//  - Involute gears (external, internal ring and rack) as sketch entities.
//  - Joints: which bodies a moving body carries along, its pose at an angle or a travel, and the exploded view.
//  - Flat parts for laser or CNC cutting: cut list and DXF.
//  - Honeycomb of through holes inside a flat face.

#include "libslic3r/CAD/SketchEngine.hpp"
#include "libslic3r/CAD/SketchImport.hpp"
#include "libslic3r/Point.hpp"

#include <TopoDS_Face.hxx>
#include <TopoDS_Shape.hxx>

#include <array>
#include <string>
#include <utility>
#include <vector>

namespace Slic3r {

class CadDocument;

namespace CadMecanica {

// ---- gears -------------------------------------------------------------------------------------------------
enum class TipoEngrenagem { Externa, Interna, Cremalheira };

struct Engrenagem {
    TipoEngrenagem tipo{TipoEngrenagem::Externa};
    double modulo{2.0};           // mm: pitch diameter / teeth. Gears that mesh share it.
    int    dentes{20};
    double angulo_pressao{20.0};  // degrees
    double folga{0.15};           // mm taken off the tooth thickness at the pitch circle (printing clearance)
    double furo{0.0};             // external: diameter of the shaft hole, 0 = none
    double borda{0.0};            // internal: outer diameter; rack: height of the body under the teeth. 0 = automatic
};

struct MedidasEngrenagem {
    double diametro_primitivo{0}, diametro_externo{0}, diametro_raiz{0}, diametro_base{0};
    double passo{0};              // circular pitch = pi * module, also the rack's travel per tooth
    std::vector<std::string> avisos;
};

// Throws std::runtime_error (Portuguese) for a gear that cannot be made.
MedidasEngrenagem         medidas_da_engrenagem(const Engrenagem& e);
// Closed loops in the sketch plane, centred on (0,0): a tooth points to +X; the rack runs along X, pitch line on Y=0.
std::vector<SketchEntity> perfil_da_engrenagem(const Engrenagem& e);
// Distance between the centres of two gears of the same module.
double                    distancia_entre_eixos(double modulo, int dentes_a, int dentes_b, bool b_interna = false);
// How much (degrees) to turn the gear B, standing on A's +X side, so that its gap faces A's tooth. 0 inside a ring.
double                    giro_do_par(int dentes_b, bool a_interna = false);

// ---- joints ------------------------------------------------------------------------------------------------
struct Junta {
    int   feature{-1};
    int   tipo{0};                // 0 fixed, 1 planar, 2 revolute, 3 slider, 4 cylindrical (CadFeature::mate_kind)
    int   corpo_fixo{-1};         // -1 = the ground
    int   corpo_movel{-1};
    Vec3d origem{Vec3d::Zero()};
    Vec3d eixo{Vec3d::UnitZ()};
};
// The body the joint moves and every body mated, directly or not, on it.
std::vector<int> corpos_levados(const std::vector<Junta>& juntas, int corpo_movel);
// Turn about the joint's axis (degrees) and travel along it (mm).
Transform3d pose_da_junta(const Junta& j, double giro_graus, double curso_mm);

struct Caixa { Vec3d min{Vec3d::Zero()}, max{Vec3d::Zero()}; bool vazia{true}; };
// How far each body moves in the exploded view; `fator` 0 = assembled, 1 = the usual opening. A body that sits on a
// joint leaves along the joint's axis, the others away from the middle of the assembly.
std::vector<Vec3d> explodir(const std::vector<Caixa>& caixas, const std::vector<Junta>& juntas, double fator);

// The Mate features of a document as joints. `xf` = where each body stands on the plate (may be shorter: identity).
std::vector<Junta> juntas_do_documento(const CadDocument& doc, const std::vector<Transform3d>& xf);
struct Pose { double explodir{0}; int junta{-1}; double giro{0}, curso{0}; };   // junta = feature index of a Mate
// `xf` with the joint moved (whoever stands on it goes along) and the assembly opened: for looking only.
// Throws std::runtime_error when `junta` is not a joint of the document, or does not turn or slide that way.
std::vector<Transform3d> poses_de_vista(const CadDocument& doc, const std::vector<Transform3d>& xf, const Pose& p);

// ---- flat parts --------------------------------------------------------------------------------------------
struct Chapa {
    bool        plana{false};
    std::string motivo;           // why it is not a sheet part, in Portuguese
    TopoDS_Face face;             // the face whose contour is cut
    double      espessura{0};
    double      largura{0}, altura{0};      // bounding rectangle, largura >= altura
    double      area{0};                    // mm2 of material
    double      corte{0};                   // mm of cut, holes included
    int         furos{0};                   // inner contours
    SketchPlane plano;                      // origin at the rectangle's corner, X along its long side
};
Chapa medir_chapa(const TopoDS_Shape& corpo);

struct ItemDeCorte {
    std::vector<int> corpos;      // indices of the equal bodies
    Chapa            chapa;
};
// Sheet parts, equal ones grouped, thickest first; `fora` gets (body, why) for those that are not sheets.
std::vector<ItemDeCorte> lista_de_corte(const std::vector<TopoDS_Shape>& corpos, std::vector<std::pair<int, std::string>>* fora = nullptr);

struct PecaDxf {
    Chapa       chapa;
    int         quantidade{1};
    std::string nome;
};
// DXF R12 in millimetres, one layer per thickness (CORTE_3_0MM), the parts side by side with `vao` mm between them.
// Lines, circles and arcs stay exact; other curves become polylines within 0.02 mm.
std::string dxf_das_chapas(const std::vector<PecaDxf>& pecas, double vao = 5.0);

// ---- honeycomb ---------------------------------------------------------------------------------------------
// Whole hexagons (one region each, in `plano`: CadFeature::imported_regions) inside `face`, `borda` mm from its edges.
// `celula` = distance across the flats, `parede` = wall between cells.
ImportRegions colmeia(const TopoDS_Face& face, const SketchPlane& plano, double celula, double parede, double borda, int max_celulas);

}} // namespace Slic3r::CadMecanica

#endif // slic3r_CadMecanica_hpp_
