// Filuna CAM - perfis de máquina, material e ferramenta.
// Copyright (C) 2026 Filuna 3D. Licença: AGPL-3.0.
#include "profiles.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>

namespace fs = std::filesystem;

namespace filuna::cam {

json deep_merge(const json &a, const json &b) {
    if (!a.is_object() || !b.is_object()) return b;
    json r = a;
    for (auto it = b.begin(); it != b.end(); ++it) {
        if (r.contains(it.key()) && r[it.key()].is_object() && it.value().is_object())
            r[it.key()] = deep_merge(r[it.key()], it.value());
        else
            r[it.key()] = it.value();
    }
    return r;
}

void ProfileStore::add(const std::string &kind, const json &j) {
    if (!j.contains("id") || !j["id"].is_string())
        throw CamError("perfil_sem_id", "Um perfil de " + kind + " está sem o campo \"id\".");
    raw_[kind][j["id"].get<std::string>()] = j;
}

void ProfileStore::load_dir(const std::string &root) {
    for (const char *kind : {"maquinas", "materiais", "ferramentas"}) {
        fs::path dir = fs::path(root) / kind;
        if (!fs::exists(dir)) continue;
        std::vector<fs::path> files;
        for (auto &e : fs::recursive_directory_iterator(dir))
            if (e.is_regular_file() && e.path().extension() == ".json") files.push_back(e.path());
        std::sort(files.begin(), files.end());
        for (auto &f : files) {
            std::ifstream in(f);
            json j;
            try {
                in >> j;
            } catch (const std::exception &ex) {
                throw CamError("perfil_invalido", "O perfil " + f.filename().string() + " tem um erro de escrita: " + ex.what());
            }
            add(kind, j);
        }
    }
}

json ProfileStore::resolve(const std::string &kind, const std::string &id, int depth) const {
    if (depth > 16) throw CamError("heranca_circular", "O perfil " + id + " herda de si mesmo em algum ponto.");
    auto k = raw_.find(kind);
    if (k == raw_.end() || !k->second.count(id))
        throw CamError("perfil_nao_encontrado", "Não achei o perfil \"" + id + "\" em " + kind + ".");
    json j = k->second.at(id);
    if (j.contains("herda") && j["herda"].is_string()) {
        json parent = resolve(kind, j["herda"].get<std::string>(), depth + 1);
        parent.erase("abstrato");
        j = deep_merge(parent, j);
        j.erase("herda");
    }
    return j;
}

std::vector<std::string> ProfileStore::ids(const std::string &kind) const {
    std::vector<std::string> r;
    auto k = raw_.find(kind);
    if (k == raw_.end()) return r;
    for (auto &[id, j] : k->second)
        if (!j.value("abstrato", false)) r.push_back(id);
    return r;
}

std::vector<std::string> ProfileStore::validate() const {
    std::vector<std::string> erros;
    for (auto &[kind, m] : raw_) {
        for (auto &[id, raw] : m) {
            if (raw.value("abstrato", false)) continue;
            try {
                json j = resolve(kind, id);
                if (kind == "maquinas") {
                    Machine mc = parse_machine(j);
                    if (mc.kind == MachineKind::Laser && mc.potencia_w <= 0)
                        erros.push_back(id + ": laser sem potência (laser.potencia_w).");
                    if (mc.kind == MachineKind::Cnc && mc.rpm_max <= 0 && mc.rpm_controlado)
                        erros.push_back(id + ": CNC sem rotação máxima (cnc.rpm_max).");
                    if (mc.area_x <= 0 || mc.area_y <= 0) erros.push_back(id + ": área de trabalho inválida.");
                    if (j.contains("conexao")) {
                        const json &c = j["conexao"];
                        if (!c.contains("tipos") || !c["tipos"].is_array() || c["tipos"].empty())
                            erros.push_back(id + ": conexao.tipos precisa dizer usb, wifi e/ou cartao.");
                        else
                            for (auto &t : c["tipos"])
                                if (!t.is_string() || (t != "usb" && t != "wifi" && t != "cartao"))
                                    erros.push_back(id + ": tipo de conexão desconhecido (use usb, wifi ou cartao).");
                        if (c.contains("baud") && (!c["baud"].is_number_integer() || c["baud"].get<int>() <= 0))
                            erros.push_back(id + ": conexao.baud inválido.");
                        if (c.contains("porta_tcp") && (!c["porta_tcp"].is_number_integer() || c["porta_tcp"].get<int>() <= 0 ||
                                                        c["porta_tcp"].get<int>() > 65535))
                            erros.push_back(id + ": conexao.porta_tcp inválida.");
                        if (c.contains("grbl_ajustes"))
                            for (auto it = c["grbl_ajustes"].begin(); it != c["grbl_ajustes"].end(); ++it)
                                if (!it.value().is_number() || it.key().find_first_not_of("0123456789") != std::string::npos)
                                    erros.push_back(id + ": conexao.grbl_ajustes." + it.key() + " inválido.");
                    }
                } else if (kind == "ferramentas") {
                    Tool t = parse_tool(j);
                    if (t.diametro_mm <= 0) erros.push_back(id + ": diâmetro inválido.");
                    if (t.comprimento_corte_mm <= 0) erros.push_back(id + ": comprimento de corte inválido.");
                } else if (kind == "materiais") {
                    if (!j.contains("nome")) erros.push_back(id + ": material sem nome.");
                }
            } catch (const std::exception &ex) {
                erros.push_back(id + ": " + ex.what());
            }
        }
    }
    return erros;
}

static Dialect parse_dialect(const std::string &s) {
    if (s == "grblhal") return Dialect::GrblHal;
    if (s == "fluidnc") return Dialect::FluidNC;
    if (s == "marlin") return Dialect::Marlin;
    if (s == "smoothie") return Dialect::Smoothie;
    if (s == "grbl" || s.empty()) return Dialect::Grbl;
    throw CamError("dialeto_desconhecido", "O controlador \"" + s + "\" ainda não é suportado. Use grbl, grblhal, fluidnc, marlin ou smoothie.");
}

Machine parse_machine(const json &j) {
    Machine m;
    m.id = j.value("id", "");
    m.nome = j.value("nome", m.id);
    m.fabricante = j.value("fabricante", "");
    std::string tipo = j.value("tipo", "laser");
    if (tipo == "laser") m.kind = MachineKind::Laser;
    else if (tipo == "cnc") m.kind = MachineKind::Cnc;
    else throw CamError("tipo_desconhecido", "Tipo de máquina \"" + tipo + "\" desconhecido (use laser ou cnc).");
    if (j.contains("area_mm")) {
        auto &a = j["area_mm"];
        m.area_x = a.value("x", m.area_x);
        m.area_y = a.value("y", m.area_y);
        m.area_z = a.value("z", m.area_z);
    }
    if (j.contains("controlador")) {
        auto &c = j["controlador"];
        m.dialect = parse_dialect(c.value("dialeto", "grbl"));
        m.s_max = c.value("s_max", m.s_max);
        m.laser_dinamico = c.value("laser_dinamico", m.laser_dinamico);
        m.ar_comprimido = c.value("ar_comprimido", m.ar_comprimido);
    }
    if (j.contains("movimento")) {
        auto &v = j["movimento"];
        m.acel_mm_s2 = v.value("aceleracao_mm_s2", m.acel_mm_s2);
        m.vel_max_mm_min = v.value("velocidade_max_mm_min", m.vel_max_mm_min);
        m.vel_desloc_mm_min = v.value("velocidade_deslocamento_mm_min", m.vel_max_mm_min);
    }
    if (j.contains("laser")) {
        auto &l = j["laser"];
        m.potencia_w = l.value("potencia_w", m.potencia_w);
        m.ponto_mm = l.value("ponto_mm", m.ponto_mm);
        m.potencia_min_pct = l.value("potencia_min_pct", m.potencia_min_pct);
    }
    if (j.contains("cnc")) {
        auto &c = j["cnc"];
        m.rpm_min = c.value("rpm_min", m.rpm_min);
        m.rpm_max = c.value("rpm_max", m.rpm_max);
        m.z_seguro_mm = c.value("z_seguro_mm", m.z_seguro_mm);
        m.mergulho_max_mm_min = c.value("mergulho_max_mm_min", m.mergulho_max_mm_min);
        m.rpm_controlado = c.value("rpm_controlado", m.rpm_controlado);
        m.espera_fuso_s = c.value("espera_fuso_s", m.espera_fuso_s);
    }
    return m;
}

Tool parse_tool(const json &j) {
    Tool t;
    t.id = j.value("id", "");
    t.nome = j.value("nome", t.id);
    t.tipo = j.value("tipo", t.tipo);
    t.diametro_mm = j.value("diametro_mm", t.diametro_mm);
    t.cortes = j.value("cortes", t.cortes);
    t.comprimento_corte_mm = j.value("comprimento_corte_mm", t.comprimento_corte_mm);
    t.angulo_graus = j.value("angulo_graus", t.angulo_graus);
    return t;
}

} // namespace filuna::cam
