// Filuna CAM - escreve o G-code e a lista de movimentos (para tempo e prévia).
// Copyright (C) 2026 Filuna 3D. Licença: AGPL-3.0.
#include "gcode.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>
#include <sstream>

namespace filuna::cam {

namespace {

std::string num(double v, int casas) {
    if (std::abs(v) < 0.5 * std::pow(10.0, -casas)) v = 0;
    char buf[64];
    std::snprintf(buf, sizeof buf, "%.*f", casas, v);
    std::string s(buf);
    if (s.find('.') != std::string::npos) {
        while (!s.empty() && s.back() == '0') s.pop_back();
        if (!s.empty() && s.back() == '.') s.pop_back();
    }
    if (s == "-0") s = "0";
    return s;
}

const char *dialect_name(Dialect d) {
    switch (d) {
    case Dialect::Grbl: return "GRBL";
    case Dialect::GrblHal: return "grblHAL";
    case Dialect::FluidNC: return "FluidNC";
    case Dialect::Marlin: return "Marlin";
    case Dialect::Smoothie: return "Smoothieware";
    }
    return "?";
}

// Escreve linhas e guarda o estado da máquina para não repetir o que não mudou.
struct Writer {
    const Machine &m;
    int casas;
    std::ostringstream out;
    std::vector<Move> moves;
    double x = 0, y = 0, z = 0;
    bool z_known = false;
    double f = -1, s = -1;
    int layer = -1;
    int tool = -1;

    void push(Move mv) { mv.tool = tool; moves.push_back(mv); }

    explicit Writer(const Machine &mm, int c) : m(mm), casas(c) {}

    void line(const std::string &l) { out << l << '\n'; }
    void comment(const std::string &c) { out << "; " << c << '\n'; }

    double s_value(double pct) const { return std::round(m.s_max * std::clamp(pct, 0.0, 100.0) / 100.0 * 10) / 10; }

    void rapid(double nx, double ny) {
        if (std::abs(nx - x) < 1e-9 && std::abs(ny - y) < 1e-9) return;
        line("G0 X" + num(nx, casas) + " Y" + num(ny, casas));
        x = nx; y = ny;
        push({x, y, z, 0, true, 0, layer, 0});
    }
    void rapid_z(double nz) {
        if (z_known && std::abs(nz - z) < 1e-9) return;
        line("G0 Z" + num(nz, casas));
        z = nz; z_known = true;
        push({x, y, z, 0, true, 0, layer, 0});
    }
    void feed_part(std::string &l, double feed) {
        if (std::abs(feed - f) > 1e-6) { l += " F" + num(feed, 0); f = feed; }
    }
    // Laser: G1 com potência (só escreve S quando muda).
    void laser_to(double nx, double ny, double pct, double feed, bool marlin) {
        std::string l = "G1 X" + num(nx, casas) + " Y" + num(ny, casas);
        double sv = s_value(pct);
        if (std::abs(sv - s) > 1e-6 || marlin) { l += " S" + num(sv, 1); s = sv; }
        feed_part(l, feed);
        line(l);
        x = nx; y = ny;
        push({x, y, z, feed, false, pct, layer, 0});
    }
    // CNC: G1 com X/Y/Z.
    void cut_to(double nx, double ny, double nz, double feed) {
        bool mx = std::abs(nx - x) > 1e-9 || std::abs(ny - y) > 1e-9;
        bool mz = !z_known || std::abs(nz - z) > 1e-9;
        if (!mx && !mz) return;
        std::string l = "G1";
        if (mx) l += " X" + num(nx, casas) + " Y" + num(ny, casas);
        if (mz) l += " Z" + num(nz, casas);
        feed_part(l, feed);
        line(l);
        x = nx; y = ny; z = nz; z_known = true;
        push({x, y, z, feed, false, 0, layer, 0});
    }
    void dwell(double sec) {
        if (sec <= 0) return;
        line("G4 P" + num(sec, 1));
        Move mv{x, y, z, 0, true, 0, layer, sec};
        push(mv);
    }
};

void laser_file(const Plan &plan, const GcodeOptions &opt, GcodeFile &file) {
    const Machine &m = plan.machine;
    Writer w(m, opt.casas);
    const bool marlin = m.dialect == Dialect::Marlin;
    w.comment("Filuna CAM - " + opt.titulo);
    w.comment("Maquina: " + m.nome + " (" + dialect_name(m.dialect) + ")");
    w.comment("Gerado pelo Filuna. Confira a posicao do material e use oculos de protecao.");
    if (!marlin) w.comment("Precisa do modo laser ligado no controlador ($32=1).");
    for (auto &L : plan.tp.layers)
        w.comment("Camada " + L.nome + ": " + L.operacao + ", " + num(L.power_pct, 1) + "% , " + num(L.feed_mm_min, 0) +
                  " mm/min, " + std::to_string(L.passes) + " passada(s)");
    w.line("G21");
    w.line("G90");
    if (marlin) {
        w.line("M5");
    } else {
        // M4: a potência acompanha a velocidade (não queima mais nos cantos).
        w.line(std::string(m.laser_dinamico ? "M4" : "M3") + " S0");
        w.s = 0;
    }
    bool air_on = false;
    for (auto &c : plan.tp.cuts) {
        if (c.path.pts.size() < 2) continue;
        if (c.layer != w.layer) {
            w.layer = c.layer;
            if (c.layer >= 0 && c.layer < (int)plan.tp.layers.size()) w.comment("Camada " + plan.tp.layers[c.layer].nome);
        }
        if (c.air != air_on) {
            w.line(c.air ? "M8" : "M9");
            air_on = c.air;
        }
        const auto &p = c.path.pts;
        w.rapid(p[0].x, p[0].y);
        if (marlin) { w.line(std::string("M3 S0 I")); w.s = 0; }
        auto power_at = [&](size_t i) { return c.power_per_pt.empty() ? c.power_pct : c.power_per_pt[i]; };
        for (size_t i = 1; i < p.size(); ++i) w.laser_to(p[i].x, p[i].y, power_at(i), c.feed_mm_min, false);
        if (c.path.closed) w.laser_to(p[0].x, p[0].y, power_at(0), c.feed_mm_min, false);
        if (marlin) { w.line("M5"); w.s = -1; }
    }
    if (air_on) w.line("M9");
    w.line("M5");
    w.line("G0 X0 Y0");
    w.moves.push_back({0, 0, 0, 0, true, 0, -1, 0});
    if (marlin) w.line("M400"); // Marlin não tem M2: espera os movimentos acabarem
    else w.line("M2");
    file.text = w.out.str();
    file.moves = std::move(w.moves);
}

void cnc_files(const Plan &plan, const GcodeOptions &opt, std::vector<GcodeFile> &files) {
    const Machine &m = plan.machine;
    const double safe = m.z_seguro_mm;
    auto header = [&](Writer &w, const std::string &extra) {
        w.comment("Filuna CAM - " + opt.titulo + extra);
        w.comment("Maquina: " + m.nome + " (" + dialect_name(m.dialect) + ")");
        w.comment("Zero: X/Y no canto de baixo a esquerda, Z no topo do material.");
        w.comment("Gerado pelo Filuna. Prenda bem o material e use oculos de protecao.");
        for (auto &L : plan.tp.layers)
            w.comment("Camada " + L.nome + ": " + L.operacao + " com " + L.ferramenta + ", " + num(L.rpm, 0) + " rpm, " +
                      num(L.feed_mm_min, 0) + " mm/min");
        w.line("G21 G90 G17 G94");
        w.line("M5");
        w.rapid_z(safe);
    };
    auto start_tool = [&](Writer &w, int t, bool first) {
        const ToolUse &tu = plan.tp.tools[t];
        w.tool = t;
        if (!first) {
            w.rapid_z(safe);
            w.line("M5");
            w.line("M9");
            w.comment("Troque a fresa para: " + tu.nome + " (" + num(tu.diametro_mm, 3) + " mm) e acerte o zero Z no topo do material");
            w.line("M0");
        } else {
            w.comment("Fresa: " + tu.nome + " (" + num(tu.diametro_mm, 3) + " mm)");
        }
        w.f = -1; // depois da troca, escreve o avanço de novo
        if (m.rpm_controlado) w.line("M3 S" + num(tu.rpm, 0));
        else {
            w.line("M3");
            w.comment("Ligue o motor da fresa em cerca de " + num(tu.rpm, 0) + " rpm antes de continuar");
            w.line("M0");
        }
        w.dwell(m.espera_fuso_s);
    };
    auto finish = [&](Writer &w, GcodeFile &f) {
        w.rapid_z(safe);
        w.line("M5");
        w.line("M9");
        w.rapid(0, 0);
        w.line("M2");
        f.text = w.out.str();
        f.moves = std::move(w.moves);
    };

    std::vector<int> tools_in_order;
    for (auto &c : plan.tp.cuts)
        if (tools_in_order.empty() || tools_in_order.back() != c.tool) tools_in_order.push_back(c.tool);

    std::unique_ptr<Writer> w;
    size_t cur = 0;
    int cur_tool = -1;
    bool first_tool_in_file = true;
    for (auto &c : plan.tp.cuts) {
        if (c.path.pts.empty()) continue;
        if (c.tool != cur_tool) {
            if (opt.separar_por_ferramenta || !w) {
                if (w) finish(*w, files[cur]);
                files.push_back(GcodeFile{});
                cur = files.size() - 1;
                files[cur].tool = c.tool;
                if (opt.separar_por_ferramenta && c.tool >= 0 && c.tool < (int)plan.tp.tools.size())
                    files[cur].nome = plan.tp.tools[c.tool].id;
                w = std::make_unique<Writer>(m, opt.casas);
                header(*w, opt.separar_por_ferramenta ? " - fresa " + std::to_string(c.tool + 1) : "");
                first_tool_in_file = true;
            }
            start_tool(*w, c.tool, first_tool_in_file);
            first_tool_in_file = false;
            cur_tool = c.tool;
        }
        if (c.layer != w->layer) {
            w->layer = c.layer;
            if (c.layer >= 0 && c.layer < (int)plan.tp.layers.size()) w->comment("Camada " + plan.tp.layers[c.layer].nome);
        }
        const auto &p = c.path.pts;
        auto z_at = [&](size_t i) { return c.z_per_pt.empty() ? c.z : c.z_per_pt[i]; };
        const double z0 = z_at(0);
        if (c.link_from_prev && w->z_known && w->z <= 0) {
            // Liga direto ao corte anterior sem subir (bolsão): primeiro no mesmo nível, depois desce se precisar.
            w->cut_to(p[0].x, p[0].y, std::max(w->z, z0), c.feed_mm_min);
            if (z0 < w->z) w->cut_to(p[0].x, p[0].y, z0, c.plunge_mm_min);
        } else {
            w->rapid_z(safe);
            w->rapid(p[0].x, p[0].y);
            double rz = std::max(c.rapid_z, z0);
            if (rz < safe) w->rapid_z(rz);
            if (z0 < w->z) w->cut_to(p[0].x, p[0].y, z0, c.plunge_mm_min);
            else if (z0 > w->z) w->rapid_z(z0);
        }
        auto step = [&](const Vec2 &q, double zq) {
            bool same_xy = std::abs(q.x - w->x) < 1e-9 && std::abs(q.y - w->y) < 1e-9;
            if (same_xy) {
                if (zq > w->z + 1e-9) w->rapid_z(zq);                 // subir: rápido
                else if (zq < w->z - 1e-9) w->cut_to(q.x, q.y, zq, c.plunge_mm_min); // descer: devagar
            } else {
                w->cut_to(q.x, q.y, zq, c.feed_mm_min);
            }
        };
        for (size_t i = 1; i < p.size(); ++i) step(p[i], z_at(i));
        if (c.path.closed) step(p[0], z_at(0));
    }
    if (w) finish(*w, files[cur]);
    (void)tools_in_order;
}

} // namespace

std::vector<GcodeFile> write_gcode(const Plan &plan, const GcodeOptions &opt) {
    std::vector<GcodeFile> files;
    if (plan.machine.kind == MachineKind::Laser) {
        files.emplace_back();
        laser_file(plan, opt, files.back());
    } else {
        cnc_files(plan, opt, files);
    }
    return files;
}

// ------------------------------------------------------------------ tempo

Estimate estimate(const std::vector<Move> &moves, const Machine &m) {
    Estimate e;
    const double a = std::max(m.acel_mm_s2, 1.0);
    const double v_rapid = std::max(m.vel_desloc_mm_min, 1.0) / 60.0;
    const double v_rapid_z = std::min(v_rapid, 15.0); // Z costuma ser bem mais lento
    struct Seg { double len, v, dx, dy, dz; bool rapid; };
    // Agrupa em sequências de trabalho contínuas para tratar curvas e aceleração.
    std::vector<Seg> run;
    double px = 0, py = 0, pz = moves.empty() ? 0 : moves.front().z;
    bool have_prev = false;
    auto flush = [&]() {
        const size_t n = run.size();
        if (!n) return;
        // Velocidade máxima em cada junção (0 nas pontas da sequência).
        std::vector<double> vj(n + 1, 0.0);
        for (size_t i = 1; i < n; ++i) {
            const Seg &s0 = run[i - 1], &s1 = run[i];
            double l0 = std::max(s0.len, 1e-12), l1 = std::max(s1.len, 1e-12);
            double c = (s0.dx * s1.dx + s0.dy * s1.dy + s0.dz * s1.dz) / (l0 * l1);
            double factor = std::clamp((1.0 + c) / 2.0, 0.0, 1.0); // reto = 1, 90° = 0,5, volta = 0
            vj[i] = std::min(s0.v, s1.v) * factor;
        }
        for (size_t i = 0; i < n; ++i) vj[i + 1] = std::min(vj[i + 1], std::sqrt(vj[i] * vj[i] + 2 * a * run[i].len));
        for (size_t i = n; i-- > 0;) vj[i] = std::min(vj[i], std::sqrt(vj[i + 1] * vj[i + 1] + 2 * a * run[i].len));
        for (size_t i = 0; i < n; ++i) {
            const Seg &s = run[i];
            double v0 = vj[i], v1 = vj[i + 1], v = s.v, L = s.len;
            double d_acc = (v * v - v0 * v0) / (2 * a), d_dec = (v * v - v1 * v1) / (2 * a);
            double t;
            if (d_acc + d_dec <= L) {
                t = (v - v0) / a + (v - v1) / a + (L - d_acc - d_dec) / v;
            } else {
                double vp = std::sqrt(std::max(0.0, (2 * a * L + v0 * v0 + v1 * v1) / 2));
                t = std::max(0.0, (vp - v0) / a) + std::max(0.0, (vp - v1) / a);
            }
            if (s.rapid) { e.deslocando_s += t; e.dist_desloc_mm += L; }
            else { e.trabalhando_s += t; e.dist_trabalho_mm += L; }
        }
        run.clear();
    };
    for (auto &mv : moves) {
        if (mv.dwell_s > 0) { flush(); e.trabalhando_s += mv.dwell_s; continue; }
        if (!have_prev) { px = mv.x; py = mv.y; pz = mv.z; have_prev = true; if (mv.rapid) continue; }
        double dx = mv.x - px, dy = mv.y - py, dz = mv.z - pz;
        double len = std::sqrt(dx * dx + dy * dy + dz * dz);
        px = mv.x; py = mv.y; pz = mv.z;
        if (len < 1e-9) continue;
        double v = mv.rapid ? (std::abs(dz) > 1e-9 && std::abs(dx) + std::abs(dy) < 1e-9 ? v_rapid_z : v_rapid)
                            : std::max(mv.feed_mm_min, 1.0) / 60.0;
        bool kind_change = !run.empty() && run.back().rapid != mv.rapid;
        if (kind_change || mv.rapid) flush(); // cada deslocamento rápido para e começa do zero
        run.push_back({len, v, dx, dy, dz, mv.rapid});
        if (mv.rapid) flush();
    }
    flush();
    e.total_s = e.trabalhando_s + e.deslocando_s;
    return e;
}

std::string format_duration(double s) {
    long t = std::lround(s);
    long h = t / 3600, mi = (t % 3600) / 60, se = t % 60;
    char buf[64];
    if (h > 0) std::snprintf(buf, sizeof buf, "%ld h %02ld min", h, mi);
    else if (mi > 0) std::snprintf(buf, sizeof buf, "%ld min %02ld s", mi, se);
    else std::snprintf(buf, sizeof buf, "%ld s", se);
    return buf;
}

} // namespace filuna::cam
