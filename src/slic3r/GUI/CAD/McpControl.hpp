#ifndef slic3r_GUI_McpControl_hpp_
#define slic3r_GUI_McpControl_hpp_

#include "libslic3r/CAD/CadForca.hpp"

#include <nlohmann/json_fwd.hpp>

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

// MCP control surface: a local JSON-RPC 2.0 server, line-delimited over a Unix domain
// socket, that lets an external MCP bridge drive and perceive the Design tab. Off unless the
// CAD feature is enabled in Preferences AND the env var ORCA_CAD_MCP is set:
//   ORCA_CAD_MCP=1                -> socket at /tmp/orca-cad-mcp.sock
//   ORCA_CAD_MCP=/path/to.sock    -> socket at that path (an existing non-socket file there is
//                                    left alone and the server does not start)
// The socket is created 0600 and removed at exit. All CAD work is marshalled onto the wx main
// thread and runs through the SAME CadDocument kernel the GUI uses (no parallel engine);
// describe_tools lists the methods. A method that changes the document is refused (-32002)
// while the Design tab is busy with it — a rebuild, an open feature card, a sketch session.
//
// ponytail: Unix-socket only (POSIX). Windows compiles this to a no-op; add a named
// pipe transport when a Windows agent actually needs it.

namespace Slic3r { namespace GUI {

// Start the server thread iff ORCA_CAD_MCP is set. Safe to call once the MainFrame exists —
// the Design panel is built on the first request. No-op when the env var is unset or on Windows.
void start_mcp_control_if_enabled();

// Filuna CAD: run one control method on the MAIN thread, on every platform — what the customer's
// AI (Claude or ChatGPT, through the Filuna connector) uses to model. `params_json` is a JSON
// object; the reply is a JSON-RPC 2.0 reply string ({"result":...} or {"error":...}).
std::string filuna_cad_rpc(const std::string& method, const std::string& params_json);

// The strength test ("teste de força") as the AI's command and the Design's own window run it: body `corpo` where it
// stands on the plate, computed off the UI thread. Main thread only.
class DesignPanel;
}
class CadDocument;
namespace GUI {
CadForca::Resultado  filuna_testar_forca(DesignPanel* panel, int corpo, CadForca::Pedido p);
Vec3d                filuna_direcao_da_forca(const std::string& nome);   // "para_dentro" = zero; throws on an unknown name
std::vector<uint8_t> filuna_imagem_da_forca(const CadForca::Resultado& r, int tamanho, int& largura, int& altura);   // RGB

// For the other control files: one Undo step, a body where it stands on the plate, a picture as base64 PNG.
nlohmann::json filuna_um_passo(DesignPanel* panel, const std::function<nlohmann::json(CadDocument&)>& montar);
TopoDS_Shape   filuna_corpo_na_mesa(DesignPanel* panel, int corpo);
std::string    filuna_png_base64(const std::vector<uint8_t>& rgb, int largura, int altura);

}} // namespace Slic3r::GUI

#endif // slic3r_GUI_McpControl_hpp_
