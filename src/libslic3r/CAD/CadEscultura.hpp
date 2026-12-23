#ifndef slic3r_CadEscultura_hpp_
#define slic3r_CadEscultura_hpp_

// Filuna CAD: organic shapes ("esculpir"). Simple volumes that melt into each other — balls, eggs, tubes, rounded
// boxes, cones, rings — described by distance fields, joined with a soft minimum, turned into one closed
// mesh and then into a body the other tools can cut, drill and measure. No GUI.
// Units: mm, degrees.

#include "libslic3r/Point.hpp"
#include "libslic3r/TriangleMesh.hpp"

#include <TopoDS_Shape.hxx>

#include <functional>
#include <string>
#include <vector>

namespace Slic3r { namespace CadEscultura {

enum class Tipo { Bola, Elipsoide, Caixa, Cilindro, Cone, Toro, Tubo };
bool        tipo_de_nome(const std::string& nome, Tipo& out);
const char* nomes_dos_tipos();

struct Forma {
    Tipo                tipo{Tipo::Bola};
    Vec3d               centro{Vec3d::Zero()};      // all but Tubo
    Vec3d               tamanho{Vec3d::Zero()};     // Elipsoide, Caixa: full sizes in X, Y, Z
    double              raio{0};                    // Bola, Cilindro, Cone (at the bottom), Toro (ring radius)
    double              raio2{0};                   // Cone (at the top), Toro (thickness of the ring / 2)
    double              altura{0};                  // Cilindro, Cone: along Z, centred
    double              canto{0};                   // Caixa, Cilindro: rounding of the edges
    std::vector<Vec3d>  pontos;                     // Tubo: 2+ points
    std::vector<double> raios;                      // Tubo: one for all, or one per point
    Vec3d               giro{Vec3d::Zero()};        // about X, then Y, then Z, around `centro`
    double              misturar{0};                // how softly it melts into what came before, mm
    bool                corta{false};               // takes material away instead of adding
    bool                espelhar{false};            // the same shape also at -X
};

struct Pedido {
    std::vector<Forma>    formas;                   // in order: each one joins or cuts what came before
    double                detalhe{0};               // size of the sampling cell; 0 = automatic
    bool                  base_plana{false};        // cut flat at Z = 0, to stand on the bed
    int                   triangulos{6000};         // wanted size of the mesh
    std::function<bool()> cancelar;
};

struct Resultado {
    bool                     ok{false};
    std::string              erro;                  // Portuguese, when !ok
    indexed_triangle_set     malha;                 // closed, wound outwards
    double                   detalhe{0};
    double                   volume{0};
    int                      pedacos{0};
    std::vector<std::string> avisos;
};

double    distancia(const std::vector<Forma>& formas, const Vec3d& p);   // < 0 inside
Resultado esculpir(const Pedido& p);
// The mesh as a solid, one small flat face per triangle; a flat base becomes a single face, to draw or hold on.
// Throws std::runtime_error when it is not a proper solid.
TopoDS_Shape corpo(const indexed_triangle_set& malha);

}} // namespace Slic3r::CadEscultura

#endif // slic3r_CadEscultura_hpp_
