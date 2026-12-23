#ifndef slic3r_GUI_CadTestes_hpp_
#define slic3r_GUI_CadTestes_hpp_

// Filuna CAD, control methods of the 2.5.122 beyond modelling: organic shapes ("esculpir"), drop and heat tests,
// balance, linked mechanisms and the assembly guide. The AI calls them through McpControl; the Design's windows
// (DesignPanelTestes.cpp) use the same functions. Main thread only: the long calculations go off it by themselves.

#include "libslic3r/CAD/CadForca.hpp"
#include "libslic3r/CAD/CadMundo.hpp"

#include <nlohmann/json.hpp>

#include <cstdint>
#include <string>
#include <vector>

namespace Slic3r { namespace GUI {

class DesignPanel;

nlohmann::json filuna_testes_descricao();                          // their entries for describe_tools
bool           filuna_testes_so_olha(const std::string& metodo);   // true = never changes the part
// False when `metodo` is not one of these. Throws std::exception with the reason, in Portuguese.
bool           filuna_testes_rodar(DesignPanel* panel, const std::string& metodo, const nlohmann::json& params, nlohmann::json& saida);

std::string          filuna_material_do_preparar();                // "pla" when nothing is chosen
CadForca::Queda      filuna_testar_queda(DesignPanel* panel, int corpo, CadForca::PedidoQueda p);
CadForca::Calor      filuna_testar_calor(DesignPanel* panel, int corpo, CadForca::PedidoCalor p);
CadMundo::Equilibrio filuna_equilibrio(DesignPanel* panel, int corpo, const std::string& material, double massa_g, double carga_g, const Vec3d* carga_em);   // corpo -1 = all in sight
std::vector<uint8_t> filuna_imagem_das_faixas(const std::vector<float>& xyz, const std::array<std::vector<int32_t>, 6>& faixas, int tamanho, int& largura, int& altura);

// Mechanisms: joints or bodies moving together, kept in the project ("mecanismos" in the document's notes).
std::vector<CadMundo::Mexe> filuna_movimentos_do(DesignPanel* panel, const nlohmann::json& mecanismo);
nlohmann::json              filuna_mecanismo_salvo(DesignPanel* panel, const std::string& nome);   // throws when there is none
void                        filuna_guardar_mecanismo(DesignPanel* panel, const nlohmann::json& mecanismo);

// Assembly guide: the one the AI wrote, or a simple one made from the bodies and joints.
nlohmann::json       filuna_guia(DesignPanel* panel);
std::vector<uint8_t> filuna_imagem_do_passo(DesignPanel* panel, const nlohmann::json& guia, int passo, int tamanho, int& largura, int& altura);
std::string          filuna_guia_html(DesignPanel* panel, const nlohmann::json& guia);   // one file, pictures inside

}} // namespace Slic3r::GUI

#endif // slic3r_GUI_CadTestes_hpp_
