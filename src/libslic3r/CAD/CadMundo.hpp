#ifndef slic3r_CadMundo_hpp_
#define slic3r_CadMundo_hpp_

// Filuna CAD: how the parts behave once they are out in the world. No GUI, plain triangle meshes in world mm.
//  - Balance: does it stand, how far can it lean, what push tips it over, and on which sides it can come to rest.
//  - Mechanism: several joints (or gears) moving together, watching for parts that run into each other.

#include "libslic3r/Point.hpp"
#include "libslic3r/TriangleMesh.hpp"

#include <functional>
#include <string>
#include <vector>

namespace Slic3r { namespace CadMundo {

// ---- balance -----------------------------------------------------------------------------------------------
struct Pouso {                    // a side the part can rest on
    Vec3d  baixo{Vec3d::Zero()};  // the direction that points at the table, in the part's present axes
    double chance{0};             // share of random gentle drops that end here
    double altura_centro_mm{0};
    double apoio_mm2{0};          // area of the support polygon
    double inclina_graus{0};      // leans this much before rolling off
};
struct Equilibrio {
    bool        ok{false};
    std::string erro;
    double      massa_g{0};
    Vec3d       centro{Vec3d::Zero()};       // centre of mass, with the load
    bool        em_pe{false};                // stands as it is, on its lowest points
    double      inclina_graus{0};            // leans this much before tipping, towards `lado_fraco`
    Vec3d       lado_fraco{Vec3d::Zero()};
    double      empurrao_n{0};               // sideways push at the very top that starts to tip it
    double      altura_mm{0};
    std::vector<Pouso> pousos;               // likeliest first; without the load
};
// `carga_g` hangs or stands at `carga_em`. `massa_g` 0 = solid, from the density.
Equilibrio equilibrio(const indexed_triangle_set& corpo, double densidade_g_cm3, double massa_g = 0, double carga_g = 0,
                      const Vec3d& carga_em = Vec3d::Zero());

// ---- mechanism ---------------------------------------------------------------------------------------------
struct Mexe {                     // one joint, over the whole movement
    std::vector<int> corpos;      // the bodies that go along
    Vec3d            origem{Vec3d::Zero()}, eixo{Vec3d::UnitZ()};
    double           giro{0};     // degrees at the end
    double           curso{0};    // mm at the end
};
// Where each of `n` bodies is at `t` (0..1). A joint standing on a moving body goes along with it.
std::vector<Transform3d> poses_em(size_t n, const std::vector<Mexe>& m, double t);

struct Batida {
    int    a{-1}, b{-1};
    double t{0};                  // 0..1, first moment seen
    double fundo_mm{0};           // how deep one is inside the other then
    Vec3d  onde{Vec3d::Zero()};
};
struct Movimento {
    bool                ok{false};
    std::string         erro;
    int                 passos{0};       // moments looked at
    bool                completo{true};  // false = time ran out before the end
    std::vector<Batida> batidas;         // one per pair, earliest first
};
// `tolerancia`: overlaps up to this deep are the roundness of the meshes, not a crash.
Movimento testar_movimento(const std::vector<indexed_triangle_set>& corpos, const std::vector<Mexe>& m, int passos = 48,
                           double tolerancia = 0.08, double tempo_s = 20);

}} // namespace Slic3r::CadMundo

#endif // slic3r_CadMundo_hpp_
