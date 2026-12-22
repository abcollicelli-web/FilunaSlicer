#ifndef slic3r_CadForca_hpp_
#define slic3r_CadForca_hpp_

// Filuna CAD: strength test ("teste de força") of one body, inside the program.
//
// Linear static finite elements on a grid of equal bricks filling the body, held on some faces and pushed on
// others. The brick is the 8-node element with incompatible modes, which bends correctly even with one or two
// elements through a wall; all bricks being equal, one stiffness matrix serves them all and the system is solved
// matrix-free (conjugate gradients). Units: mm, N, MPa.
//
// Honest limits: solid, uniform material; small deformation; no fatigue, impact or buckling. Curved walls become
// small steps, so the stress there is approximate; that is why the report leads with the 99.5% value, not the peak.

#include "libslic3r/Point.hpp"

#include <TopoDS_Shape.hxx>

#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace Slic3r { namespace CadForca {

struct Material {
    const char* id;
    const char* nome;
    double      modulo_mpa;
    double      poisson;
    double      limite_mpa;    // along the layers
    double      limite_camada_mpa;   // pulling one layer off the other (estimate: half)
    bool        impresso;
};
const std::vector<Material>& materiais();
// By id or by the slicer's filament type ("PLA", "PETG-CF", "ABS"...); PLA when unknown, `achou` says so.
const Material& material_de(const std::string& nome, bool* achou = nullptr);

// Where to hold or push: faces by index (GeometryEngine::face_by_index), or a side of the body's box:
// "base" | "topo" | "esquerda" | "direita" | "frente" | "tras".
struct Onde {
    std::vector<int> faces;
    std::string      lado;
};
bool        lado_valido(const std::string& lado);
const char* nomes_dos_lados();

struct Pedido {
    TopoDS_Shape corpo;
    Onde         presa;
    Onde         forca_em;
    double       forca_n{0};              // total
    Vec3d        direcao{Vec3d::Zero()};  // zero = into the face
    std::string  material{"pla"};
    int          elementos{40000};        // wanted number of bricks
    double       tempo_s{60};
    std::function<bool()> cancelar;       // asked now and then
};

struct Resultado {
    bool        ok{false};
    std::string erro;                     // Portuguese, when !ok

    double desloc_max_mm{0};
    Vec3d  desloc_onde{Vec3d::Zero()};
    double tensao_max_mpa{0};             // peak, may sit on a sharp corner
    double tensao_mpa{0};                 // 99.5% of the part is below this
    Vec3d  tensao_onde{Vec3d::Zero()};
    double puxa_camada_mpa{0};            // 99.5% of the pull across the layers (Z)
    double fator{0};                      // limit / tensao_mpa
    double fator_camada{0};               // layer limit / puxa_camada_mpa, 0 = nothing pulls the layers
    double fator_pedido{3};
    double forca_maxima_n{0};             // force that still leaves fator_pedido
    std::string veredito;                 // "aguenta" | "no_limite" | "quebra"

    Vec3d  forca{Vec3d::Zero()};
    int    elementos{0}, nos_presos{0}, nos_com_forca{0}, voltas{0};
    Vec3d  tijolo{Vec3d::Zero()};         // brick size, mm
    double erro_volume{0};                // |bricks - body| / body
    std::vector<std::string> avisos;

    // The deformed body, for the picture: the outside of the bricks, moved `ampliacao` times, in 6 bands of stress
    // (0 = lightly loaded, 5 = near `tensao_mpa` or above).
    std::vector<float>                  xyz;
    std::array<std::vector<int32_t>, 6> faixas;
    double                              ampliacao{1};
};

Resultado testar(const Pedido& p);

}} // namespace Slic3r::CadForca

#endif // slic3r_CadForca_hpp_
