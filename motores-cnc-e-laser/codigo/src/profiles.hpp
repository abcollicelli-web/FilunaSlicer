// Filuna CAM - perfis de máquina, material e ferramenta.
// Copyright (C) 2026 Filuna 3D. Licença: AGPL-3.0.
#pragma once

#include <map>
#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

namespace filuna::cam {

using json = nlohmann::json;

// Erro com mensagem já em português simples, para mostrar ao cliente.
struct CamError : std::runtime_error {
    std::string code;
    CamError(std::string c, const std::string &msg) : std::runtime_error(msg), code(std::move(c)) {}
};

// Carrega perfis JSON com herança ("herda": "id-do-pai"), igual aos perfis do fatiador.
class ProfileStore {
public:
    // Lê todos os *.json de <raiz>/maquinas, <raiz>/materiais e <raiz>/ferramentas.
    void load_dir(const std::string &root);
    // Adiciona um perfil solto (usado nos testes e por perfis do usuário).
    void add(const std::string &kind, const json &j);

    json machine(const std::string &id) const { return resolve("maquinas", id); }
    json material(const std::string &id) const { return resolve("materiais", id); }
    json tool(const std::string &id) const { return resolve("ferramentas", id); }

    std::vector<std::string> ids(const std::string &kind) const;
    // Confere todos os perfis: herança quebrada, campos obrigatórios, valores fora do normal.
    std::vector<std::string> validate() const;

private:
    json resolve(const std::string &kind, const std::string &id, int depth = 0) const;
    std::map<std::string, std::map<std::string, json>> raw_;
};

// Junta b em cima de a (objetos são misturados campo a campo; o resto é trocado).
json deep_merge(const json &a, const json &b);

// ---------- Modelos já resolvidos ----------

enum class MachineKind { Laser, Cnc };
enum class Dialect { Grbl, GrblHal, FluidNC, Marlin, Smoothie };

struct Machine {
    std::string id, nome, fabricante;
    MachineKind kind = MachineKind::Laser;
    double area_x = 400, area_y = 400, area_z = 0;
    Dialect dialect = Dialect::Grbl;
    double s_max = 1000;           // valor de S que vale 100%
    bool laser_dinamico = true;    // M4 (potência acompanha a velocidade)
    bool ar_comprimido = false;    // tem assistência de ar ligada por M8
    double acel_mm_s2 = 1500;      // aceleração para estimar tempo
    double vel_max_mm_min = 6000;  // velocidade máxima de trabalho
    double vel_desloc_mm_min = 6000;
    // Laser
    double potencia_w = 0;         // potência óptica
    double ponto_mm = 0.08;        // tamanho do ponto do laser
    double potencia_min_pct = 0;   // abaixo disso o tubo/diodo não acende bem
    // CNC
    double rpm_min = 0, rpm_max = 0;
    double z_seguro_mm = 5;
    double mergulho_max_mm_min = 300;
    bool rpm_controlado = true;    // falso: fresadora com controle manual de rotação
    double espera_fuso_s = 3;
};

struct Tool {
    std::string id, nome, tipo = "fresa_topo"; // fresa_topo, fresa_esferica, vbit, broca
    double diametro_mm = 3.175;
    int cortes = 2;
    double comprimento_corte_mm = 12;
    double angulo_graus = 90;      // vbit
};

Machine parse_machine(const json &j);
Tool parse_tool(const json &j);

} // namespace filuna::cam
