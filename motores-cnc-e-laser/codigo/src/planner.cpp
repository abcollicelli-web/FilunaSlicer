// Filuna CAM - planejamento do trabalho de laser e CNC.
// Copyright (C) 2026 Filuna 3D. Licença: AGPL-3.0.
#include "planner.hpp"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <sstream>

#include "image.hpp"
#include "shapes.hpp"
#include "svg_import.hpp"

namespace fs = std::filesystem;

namespace filuna::cam {

static std::string fmt(double v, int prec = 1) {
    std::ostringstream o;
    o.setf(std::ios::fixed);
    o.precision(prec);
    o << v;
    std::string s = o.str();
    for (auto &c : s) if (c == '.') c = ',';
    return s;
}

static std::string lower(std::string s) {
    for (auto &c : s) c = (char)std::tolower((unsigned char)c);
    return s;
}

// ------------------------------------------------------------------ energia (laser)

static constexpr double kMinSpeed = 60; // mm/min: abaixo disso a madeira pega fogo e o tempo explode

LaserSetting laser_from_line_energy(const Machine &m, double e_total, int passes_hint, double pref_pct) {
    LaserSetting r;
    const double pmax = m.potencia_w;
    if (pmax <= 0 || e_total <= 0) return r;
    int passes = std::max(1, passes_hint);
    for (; passes <= 30; ++passes) {
        double e = e_total / passes;              // J/mm por passada
        double p = pmax * std::clamp(pref_pct, 1.0, 100.0) / 100.0;
        double v = p / e * 60.0;                  // mm/min
        if (v > m.vel_max_mm_min) {               // rápido demais: baixa a potência
            v = m.vel_max_mm_min;
            p = e * v / 60.0;
        }
        if (v >= kMinSpeed || passes == 30) {
            r.power_pct = std::clamp(p / pmax * 100.0, 0.0, 100.0);
            r.speed_mm_min = v;
            r.passes = passes;
            if (passes > passes_hint)
                r.nota = "Esta máquina precisa de " + std::to_string(passes) + " passadas para este material.";
            if (v < kMinSpeed)
                r.nota = "Este material é grosso demais para a potência desta máquina.";
            break;
        }
    }
    if (r.power_pct > 0 && r.power_pct < m.potencia_min_pct) {
        r.power_pct = m.potencia_min_pct;
        r.nota += (r.nota.empty() ? "" : " ") + std::string("A potência ficou no mínimo que a máquina aceita.");
    }
    return r;
}

LaserSetting laser_from_area_energy(const Machine &m, double e_area, double interval, double pref_pct) {
    LaserSetting r;
    const double pmax = m.potencia_w;
    if (pmax <= 0 || e_area <= 0 || interval <= 0) return r;
    double p = pmax * std::clamp(pref_pct, 1.0, 100.0) / 100.0;
    double v = p / (e_area * interval) * 60.0;
    if (v > m.vel_max_mm_min) {
        v = m.vel_max_mm_min;
        p = e_area * interval * v / 60.0;
    }
    if (v < kMinSpeed) {
        v = kMinSpeed;
        r.nota = "Esta gravação pede mais energia do que a máquina entrega; vai sair mais clara.";
    }
    r.power_pct = std::clamp(p / pmax * 100.0, 0.0, 100.0);
    r.speed_mm_min = v;
    r.passes = 1;
    if (r.power_pct < m.potencia_min_pct) {
        r.power_pct = m.potencia_min_pct;
        r.nota = "A potência ficou no mínimo que a máquina aceita; a gravação pode sair mais escura.";
    }
    return r;
}

// ------------------------------------------------------------------ CNC

static double interp_chip(const json &tab, double d) {
    if (!tab.is_array() || tab.empty()) return 0;
    std::vector<std::pair<double, double>> v;
    for (auto &e : tab) v.emplace_back(e.value("diametro_mm", 0.0), e.value("carga_mm", 0.0));
    std::sort(v.begin(), v.end());
    if (d <= v.front().first) return v.front().second * d / std::max(v.front().first, 1e-9);
    if (d >= v.back().first) return v.back().second;
    for (size_t i = 1; i < v.size(); ++i)
        if (d <= v[i].first) {
            double t = (d - v[i - 1].first) / (v[i].first - v[i - 1].first);
            return v[i - 1].second + t * (v[i].second - v[i - 1].second);
        }
    return v.back().second;
}

CncSetting cnc_feeds(const Machine &m, const Tool &t, const json &mat) {
    CncSetting s;
    const double d = t.diametro_mm;
    s.chip_load_mm = interp_chip(mat.value("carga_cavaco", json::array()), d);
    if (s.chip_load_mm <= 0) s.chip_load_mm = 0.02 * d / 3.175; // valor cauteloso se o material não tiver tabela
    // Rotação: pela velocidade de corte do material, dentro do que o motor faz.
    double vc = mat.value("velocidade_corte_m_min", 0.0);
    if (!m.rpm_controlado) s.rpm = m.rpm_max > 0 ? m.rpm_max : 10000;
    else if (vc > 0) s.rpm = vc * 1000.0 / (M_PI * d);
    else s.rpm = m.rpm_max * 0.8;
    if (m.rpm_controlado && m.rpm_max > 0) s.rpm = std::clamp(s.rpm, std::max(m.rpm_min, 1.0), m.rpm_max);
    s.feed_mm_min = s.rpm * std::max(1, t.cortes) * s.chip_load_mm;
    if (s.feed_mm_min > m.vel_max_mm_min) {
        // Máquina não acompanha: baixa a rotação para manter o cavaco (não esquentar a fresa).
        s.feed_mm_min = m.vel_max_mm_min;
        double rpm_ok = s.feed_mm_min / (std::max(1, t.cortes) * s.chip_load_mm);
        if (m.rpm_controlado && rpm_ok >= m.rpm_min) {
            s.rpm = rpm_ok;
            s.nota = "Baixei a rotação para " + fmt(s.rpm, 0) + " rpm porque a máquina não anda mais rápido que " +
                     fmt(m.vel_max_mm_min, 0) + " mm/min.";
        } else {
            double real = s.feed_mm_min / (s.rpm * std::max(1, t.cortes));
            s.nota = "A máquina não anda rápido o bastante para esta rotação: o cavaco fica fino (" + fmt(real, 3) +
                     " mm) e a fresa pode esquentar. Se der, baixe a rotação do motor.";
            s.chip_load_mm = real;
        }
    }
    s.plunge_mm_min = std::min(s.feed_mm_min / 3.0, m.mergulho_max_mm_min);
    s.step_down_mm = d * mat.value("passada_fator", 0.5);
    if (t.tipo == "vbit") s.step_down_mm = std::min(s.step_down_mm, 1.0);
    s.stepover_mm = d * mat.value("sobreposicao_pct", 40.0) / 100.0;
    return s;
}

// ------------------------------------------------------------------ ordem

static double entry_cost(const Cut &c, const Vec2 &pos, size_t &best_i, bool &rev) {
    best_i = 0;
    rev = false;
    const auto &p = c.path.pts;
    if (c.path.closed && c.can_rotate) {
        double best = 1e300;
        for (size_t i = 0; i < p.size(); ++i) {
            double d = dist(pos, p[i]);
            if (d < best) { best = d; best_i = i; }
        }
        return best;
    }
    double d0 = dist(pos, p.front());
    if (c.can_reverse) {
        double d1 = dist(pos, p.back());
        if (d1 < d0) { rev = true; return d1; }
    }
    return d0;
}

static Vec2 exit_point(const Cut &c) { return c.path.closed ? c.path.pts.front() : c.path.pts.back(); }

static void rotate_cut(Cut &c, size_t i) {
    if (i == 0) return;
    rotate_start(c.path, i);
    if (!c.power_per_pt.empty())
        std::rotate(c.power_per_pt.begin(), c.power_per_pt.begin() + (long)i, c.power_per_pt.end());
    if (!c.z_per_pt.empty())
        std::rotate(c.z_per_pt.begin(), c.z_per_pt.begin() + (long)i, c.z_per_pt.end());
}

static void reverse_cut(Cut &c) {
    // Potência do trecho que chega no ponto i passa a ser a do trecho que chega no ponto i-1 invertido.
    reverse(c.path);
    if (!c.power_per_pt.empty()) {
        auto &pw = c.power_per_pt;
        std::reverse(pw.begin(), pw.end());
        std::rotate(pw.begin(), pw.end() - 1, pw.end());
    }
    if (!c.z_per_pt.empty()) std::reverse(c.z_per_pt.begin(), c.z_per_pt.end());
}

void optimize_order(std::vector<Cut> &block, Vec2 &pos) {
    const size_t n = block.size();
    if (n == 0) return;
    std::vector<bool> done(n, false);
    std::vector<Cut> out;
    out.reserve(n);
    // Grupos ficam juntos: depois de começar um grupo, termina ele antes de ir para outro.
    int current_group = -1;
    for (size_t k = 0; k < n; ++k) {
        long best = -1;
        double best_cost = 1e300;
        size_t best_i = 0;
        bool best_rev = false;
        for (int pass = 0; pass < 2 && best < 0; ++pass) {
            for (size_t j = 0; j < n; ++j) {
                if (done[j]) continue;
                const Cut &c = block[j];
                if (pass == 0 && current_group >= 0 && c.group != current_group) continue;
                bool ready = true;
                for (int f : c.must_follow)
                    if (f >= 0 && (size_t)f < n && !done[f]) { ready = false; break; }
                if (!ready) continue;
                if (!c.optimize) { // mantém a ordem gerada: o primeiro pendente ganha
                    best = (long)j; best_i = 0; best_rev = false;
                    break;
                }
                size_t i; bool rev;
                double cost = entry_cost(c, pos, i, rev);
                if (cost < best_cost) { best_cost = cost; best = (long)j; best_i = i; best_rev = rev; }
            }
            if (best < 0 && current_group >= 0) current_group = -1; // grupo terminou
        }
        if (best < 0) { // dependência circular: segue a ordem original para não perder nada
            for (size_t j = 0; j < n; ++j) if (!done[j]) { best = (long)j; break; }
        }
        Cut c = block[best];
        if (c.optimize) {
            if (c.path.closed) rotate_cut(c, best_i);
            else if (best_rev) reverse_cut(c);
        }
        done[best] = true;
        current_group = c.group;
        pos = exit_point(c);
        out.push_back(std::move(c));
    }
    block.swap(out);
}

// ------------------------------------------------------------------ ajuda

static double json_num(const json &j, const char *k, double def) {
    if (j.contains(k) && j[k].is_number()) return j[k].get<double>();
    return def;
}

static void translate(Paths &ps, Vec2 d) {
    for (auto &p : ps) for (auto &v : p.pts) v = v + d;
}

static std::string normalize_color(std::string c) {
    c = lower(c);
    if (c.size() == 4 && c[0] == '#') c = std::string("#") + c[1] + c[1] + c[2] + c[2] + c[3] + c[3];
    return c;
}

// Separa uma região em ilhas (contorno de fora + os furos dele).
static std::vector<Paths> islands(const Paths &closed) {
    Paths u = union_evenodd(closed);
    auto depth = nesting_depth(u);
    auto ch = children_of(u);
    std::vector<Paths> out;
    for (size_t i = 0; i < u.size(); ++i) {
        if (depth[i] % 2) continue;
        Paths isl{u[i]};
        for (int j : ch[i])
            if (depth[j] == depth[i] + 1) isl.push_back(u[j]);
        out.push_back(std::move(isl));
    }
    return out;
}

struct Ctx {
    const json &job;
    const ProfileStore &store;
    std::string base;
    Machine m;
    Toolpath tp;
    Vec2 pos{0, 0};
};

// Busca os ajustes de laser do material para a ação (corte, gravar, marcar, imagem),
// respeitando o tipo de fonte (diodo, CO2, fibra) e ajustes testados para esta máquina.
static json laser_material_entry(Ctx &x, const json &mat, const std::string &acao, std::string &fonte_usada) {
    std::string fonte = "diodo";
    json mj = x.store.machine(x.m.id);
    if (mj.contains("laser")) fonte = mj["laser"].value("fonte", fonte);
    fonte_usada = fonte;
    if (mat.contains("por_maquina") && mat["por_maquina"].contains(x.m.id) &&
        mat["por_maquina"][x.m.id].contains(acao))
        return mat["por_maquina"][x.m.id][acao];
    if (mat.contains("laser") && mat["laser"].contains(fonte) && mat["laser"][fonte].contains(acao))
        return mat["laser"][fonte][acao];
    return json();
}

// ------------------------------------------------------------------ laser

static void laser_line(Ctx &x, const json &L, int li, Paths shapes, LayerInfo &info, const LaserSetting &st) {
    const double kerf = json_num(L, "kerf_mm", 0.0);
    const bool air = L.value("ar", x.m.ar_comprimido);
    int tabs_n = 0;
    double tabs_w = 0.5;
    if (L.contains("abas")) {
        tabs_n = L["abas"].value("quantidade", 0);
        tabs_w = L["abas"].value("largura_mm", 0.5);
    }
    // Compensação do corte: peça cresce, furo diminui (a peça sai na medida).
    Paths closed, open;
    for (auto &p : shapes) (p.closed ? closed : open).push_back(p);
    if (!open.empty() && info.operacao == "linha" && L.value("acao", std::string()) == "corte")
        x.tp.aviso("contorno_aberto", "A camada \"" + info.nome + "\" tem " + std::to_string(open.size()) +
                   " linha(s) aberta(s): essas partes não vão se soltar da chapa.");
    std::vector<int> depth = nesting_depth(closed);
    Paths final_closed;
    std::vector<int> final_depth;
    for (size_t i = 0; i < closed.size(); ++i) {
        if (kerf > 0) {
            double d = (depth[i] % 2 == 0 ? 1 : -1) * kerf / 2;
            for (auto &q : offset_closed(closed[i], d)) { final_closed.push_back(q); final_depth.push_back(depth[i]); }
        } else {
            final_closed.push_back(closed[i]);
            final_depth.push_back(depth[i]);
        }
    }
    // Monta os cortes de uma passada.
    std::vector<Cut> block;
    auto ch = children_of(final_closed);
    for (size_t i = 0; i < final_closed.size(); ++i) {
        Paths pieces = (tabs_n > 0 && final_depth[i] % 2 == 0) ? split_with_tabs(final_closed[i], tabs_n, tabs_w)
                                                                 : Paths{final_closed[i]};
        for (auto &pc : pieces) {
            Cut c;
            c.path = pc;
            c.feed_mm_min = st.speed_mm_min;
            c.power_pct = st.power_pct;
            c.air = air;
            c.layer = li;
            c.group = (int)i;
            block.push_back(std::move(c));
        }
    }
    // Dentro primeiro: cada contorno espera os que estão dentro dele.
    {
        std::vector<std::vector<int>> idx_of_shape(final_closed.size());
        for (size_t k = 0; k < block.size(); ++k) idx_of_shape[block[k].group].push_back((int)k);
        for (size_t k = 0; k < block.size(); ++k)
            for (int child : ch[block[k].group])
                for (int kk : idx_of_shape[child]) block[k].must_follow.push_back(kk);
    }
    const int nclosed = (int)final_closed.size();
    for (size_t i = 0; i < open.size(); ++i) {
        Cut c;
        c.path = open[i];
        c.feed_mm_min = st.speed_mm_min;
        c.power_pct = st.power_pct;
        c.air = air;
        c.layer = li;
        c.group = nclosed + (int)i;
        block.push_back(std::move(c));
    }
    Vec2 start = x.pos;
    optimize_order(block, start);
    // Passadas: repete a camada inteira (deixa o material esfriar entre uma e outra).
    for (int p = 0; p < st.passes; ++p)
        for (auto &c : block) x.tp.cuts.push_back(c);
    if (!block.empty()) x.pos = start;
}

static double auto_overscan(const Machine &m, double speed_mm_min) {
    double v = speed_mm_min / 60.0;
    return std::clamp(v * v / (2.0 * std::max(m.acel_mm_s2, 1.0)) * 1.2 + 0.5, 0.5, 15.0);
}

static void laser_fill(Ctx &x, const json &L, int li, const Paths &shapes, LayerInfo &info, const LaserSetting &st,
                       double interval) {
    Paths closed;
    for (auto &p : shapes) if (p.closed) closed.push_back(p);
    if (closed.empty()) {
        x.tp.aviso("preenchimento_sem_area", "A camada \"" + info.nome + "\" não tem nenhuma forma fechada para preencher.");
        return;
    }
    const double angle = json_num(L, "angulo_graus", 0.0);
    const bool bidir = L.value("bidirecional", true);
    const bool cross_hatch = L.value("cruzado", false);
    const double over = L.contains("overscan_mm") ? json_num(L, "overscan_mm", 0) : auto_overscan(x.m, st.speed_mm_min);
    const bool air = L.value("ar", x.m.ar_comprimido);
    const bool together = L.value("preencher_junto", false);
    std::vector<Paths> regions = together ? std::vector<Paths>{closed} : islands(closed);
    // Ordena as ilhas pela mais próxima.
    std::vector<Cut> all;
    for (int pass_angle = 0; pass_angle < (cross_hatch ? 2 : 1); ++pass_angle) {
        const double ang = angle + pass_angle * 90.0;
        const double a = ang * M_PI / 180.0;
        const Vec2 dir{std::cos(a), std::sin(a)};
        std::vector<Cut> island_cuts;
        for (size_t r = 0; r < regions.size(); ++r) {
            auto lines = hatch(regions[r], ang, interval);
            if (lines.empty()) continue;
            // Uma linha de varredura vira: [entrada sem laser] -> [traços com laser] -> [saída sem laser].
            // Várias linhas seguidas (ida e volta) ficam num corte só, sem parar.
            Cut cur;
            auto flush = [&]() {
                if (cur.path.pts.size() >= 2) island_cuts.push_back(cur);
                cur = Cut{};
            };
            size_t i = 0;
            int row_n = 0;
            while (i < lines.size()) {
                size_t j = i;
                while (j < lines.size() && lines[j].row == lines[i].row) ++j;
                bool fwd = !bidir || (row_n % 2 == 0);
                std::vector<std::pair<Vec2, Vec2>> segs;
                for (size_t k = i; k < j; ++k) segs.emplace_back(lines[k].a, lines[k].b);
                if (!fwd) {
                    std::reverse(segs.begin(), segs.end());
                    for (auto &s : segs) std::swap(s.first, s.second);
                }
                Vec2 d = fwd ? dir : dir * -1.0;
                if (!bidir) flush();
                if (cur.path.pts.empty()) {
                    cur.feed_mm_min = st.speed_mm_min;
                    cur.power_pct = st.power_pct;
                    cur.air = air;
                    cur.layer = li;
                    cur.optimize = false;
                    cur.can_reverse = false;
                    cur.group = (int)r;
                }
                cur.path.pts.push_back(segs.front().first - d * over);
                cur.power_per_pt.push_back(0);
                for (size_t k = 0; k < segs.size(); ++k) {
                    cur.path.pts.push_back(segs[k].first);
                    cur.power_per_pt.push_back(0);
                    cur.path.pts.push_back(segs[k].second);
                    cur.power_per_pt.push_back(st.power_pct);
                }
                cur.path.pts.push_back(segs.back().second + d * over);
                cur.power_per_pt.push_back(0);
                i = j;
                ++row_n;
            }
            flush();
        }
        // As ilhas: a mais perto primeiro (dentro de cada ilha a ordem de varredura é mantida).
        std::vector<int> order;
        std::vector<bool> used(island_cuts.size(), false);
        Vec2 pos = x.pos;
        for (size_t k = 0; k < island_cuts.size(); ++k) {
            // Procura o primeiro corte de uma ilha ainda não usada, o mais perto.
            long best = -1;
            double bd = 1e300;
            for (size_t c = 0; c < island_cuts.size(); ++c) {
                if (used[c]) continue;
                if (c > 0 && island_cuts[c - 1].group == island_cuts[c].group && !used[c - 1]) continue;
                double dd = dist(pos, island_cuts[c].path.pts.front());
                if (dd < bd) { bd = dd; best = (long)c; }
            }
            if (best < 0) break;
            // Pega a ilha inteira a partir dali.
            for (size_t c = (size_t)best; c < island_cuts.size() && island_cuts[c].group == island_cuts[best].group; ++c) {
                if (used[c]) continue;
                used[c] = true;
                order.push_back((int)c);
                pos = island_cuts[c].path.pts.back();
            }
        }
        for (int o : order) all.push_back(island_cuts[o]);
        x.pos = pos;
    }
    for (int p = 0; p < st.passes; ++p)
        for (auto &c : all) x.tp.cuts.push_back(c);
    // Overscan fora da mesa?
    BBox b;
    for (auto &c : all) b.add(c.path);
    if (b.valid() && (b.minx < 0 || b.miny < 0 || b.maxx > x.m.area_x || b.maxy > x.m.area_y))
        x.tp.aviso("overscan_fora", "A margem de aceleração da camada \"" + info.nome +
                   "\" passa da borda da mesa. Afaste o desenho uns " + fmt(over, 0) + " mm da borda.");
    info.passes = st.passes;
}

static void laser_image(Ctx &x, const json &L, int li, LayerInfo &info, const LaserSetting &st, double pmin_pct) {
    std::string file = L.value("imagem", std::string());
    fs::path fp = fs::path(file).is_absolute() ? fs::path(file) : fs::path(x.base) / file;
    Gray g = load_png_gray(fp.string());
    double dpi = json_num(L, "dpi", 254);
    double pitch = 25.4 / dpi;
    double wmm = json_num(L, "largura_mm", g.w * 25.4 / 96.0);
    double hmm = json_num(L, "altura_mm", wmm * g.h / std::max(1, g.w));
    double x0 = json_num(L, "x_mm", 0), y0 = json_num(L, "y_mm", 0);
    int W = std::max(1, (int)std::lround(wmm / pitch)), H = std::max(1, (int)std::lround(hmm / pitch));
    Gray r = resample(g, W, H);
    ImageAdjust adj;
    adj.brilho = json_num(L, "brilho", 0);
    adj.contraste = json_num(L, "contraste", 0);
    adj.gama = json_num(L, "gama", 1.0);
    adj.negativo = L.value("negativo", false);
    adj.realce_bordas = L.value("realce_bordas", false);
    adjust(r, adj);
    Dither mode = parse_dither(L.value("pontilhado", std::string("jarvis")));
    dither(r, mode);
    if (L.contains("salvar_previa")) save_png_gray((fs::path(x.base) / L["salvar_previa"].get<std::string>()).string(), r);
    const bool bidir = L.value("bidirecional", true);
    const double over = L.contains("overscan_mm") ? json_num(L, "overscan_mm", 0) : auto_overscan(x.m, st.speed_mm_min);
    const bool air = L.value("ar", x.m.ar_comprimido);
    const double gap_break = 10.0; // espaço branco maior que isso: desliga e pula rápido
    const double pw = wmm / W, ph = hmm / H;
    auto power_of = [&](float v) -> double {
        if (mode == Dither::Cinza) {
            if (v >= 0.98f) return 0;
            return pmin_pct + (1.0 - v) * (st.power_pct - pmin_pct);
        }
        return v < 0.5f ? st.power_pct : 0.0;
    };
    int row_n = 0;
    for (int yy = 0; yy < H; ++yy) { // de cima para baixo
        double ycen = y0 + hmm - (yy + 0.5) * ph;
        // Trechos com potência constante nesta linha.
        struct Run { int a, b; double p; };
        std::vector<Run> runs;
        for (int xx = 0; xx < W; ++xx) {
            double p = power_of(r.at(xx, yy));
            if (p <= 0) continue;
            if (!runs.empty() && runs.back().b == xx && std::abs(runs.back().p - p) < 0.5) runs.back().b = xx + 1;
            else runs.push_back({xx, xx + 1, p});
        }
        if (runs.empty()) continue;
        bool fwd = !bidir || (row_n % 2 == 0);
        ++row_n;
        if (!fwd) std::reverse(runs.begin(), runs.end());
        Cut c;
        c.feed_mm_min = st.speed_mm_min;
        c.power_pct = st.power_pct;
        c.air = air;
        c.layer = li;
        c.optimize = false;
        c.can_reverse = false;
        auto X = [&](int px) { return x0 + px * pw; };
        double sgn = fwd ? 1 : -1;
        auto start_of = [&](const Run &rr) { return fwd ? X(rr.a) : X(rr.b); };
        auto end_of = [&](const Run &rr) { return fwd ? X(rr.b) : X(rr.a); };
        auto open_cut = [&](double xs) {
            c.path.pts.clear();
            c.power_per_pt.clear();
            c.path.pts.push_back({xs - sgn * over, ycen});
            c.power_per_pt.push_back(0);
        };
        auto close_cut = [&](double xe) {
            c.path.pts.push_back({xe + sgn * over, ycen});
            c.power_per_pt.push_back(0);
            x.tp.cuts.push_back(c);
        };
        open_cut(start_of(runs[0]));
        for (size_t k = 0; k < runs.size(); ++k) {
            if (k > 0 && std::abs(start_of(runs[k]) - end_of(runs[k - 1])) > gap_break) {
                close_cut(end_of(runs[k - 1]));
                open_cut(start_of(runs[k]));
            }
            c.path.pts.push_back({start_of(runs[k]), ycen});
            c.power_per_pt.push_back(0);
            c.path.pts.push_back({end_of(runs[k]), ycen});
            c.power_per_pt.push_back(runs[k].p);
        }
        close_cut(end_of(runs.back()));
    }
    x.pos = x.tp.cuts.empty() ? x.pos : x.tp.cuts.back().path.pts.back();
    info.passes = 1;
    (void)pitch;
}

// ------------------------------------------------------------------ CNC

struct CncLayerCtx {
    Tool tool;
    CncSetting feeds;
    int tool_index = 0;
    double depth = 0;
    double step_down = 0;
    bool climb = true;
};

static std::vector<double> depth_levels(double depth, double step) {
    std::vector<double> z;
    int n = std::max(1, (int)std::ceil(depth / std::max(step, 0.01) - 1e-9));
    for (int i = 1; i <= n; ++i) z.push_back(-depth * i / n);
    return z;
}

// Sentido do corte: concordante (climb) deixa melhor acabamento com fuso girando no sentido horário.
static void set_direction(Path &p, bool outside_material_inside, bool climb) {
    if (!p.closed) return;
    bool ccw = p.signed_area() > 0;
    // Contorno de fora com a peça dentro: concordante = anti-horário.
    bool want_ccw = outside_material_inside ? climb : !climb;
    if (ccw != want_ccw) reverse(p);
}

// Corte fechado em várias profundidades, com rampa de entrada e abas nas últimas passadas.
static void cnc_closed_levels(Ctx &x, const Path &loop, const CncLayerCtx &k, int li, int group,
                              const std::vector<double> &levels, double tab_top_z, int tabs_n, double tab_w,
                              bool ramp, std::vector<Cut> &block) {
    const double L = loop.length();
    const double ramp_len = std::min(L * 0.5, std::max(k.tool.diametro_mm * 4, 10.0));
    std::vector<double> tabs = (tabs_n > 0) ? tab_positions(loop, tabs_n, tab_w + k.tool.diametro_mm) : std::vector<double>{};
    double z_prev = 0;
    for (double z : levels) {
        Cut c;
        if (z_prev < 0) c.must_follow.push_back((int)block.size() - 1); // um nível depois do outro
        c.layer = li;
        c.tool = k.tool_index;
        c.rpm = k.feeds.rpm;
        c.feed_mm_min = k.feeds.feed_mm_min;
        c.plunge_mm_min = k.feeds.plunge_mm_min;
        c.group = group;
        c.can_reverse = false;
        c.can_rotate = false; // a rampa e as abas foram calculadas a partir do começo
        c.optimize = true;
        c.rapid_z = z_prev + 0.5;
        // Percorre o laço: rampa (descendo), volta completa no fundo, refaz o trecho da rampa no fundo.
        std::vector<Vec2> pts;
        std::vector<double> zs;
        const auto &v = loop.pts;
        const size_t m = v.size();
        std::vector<double> cum(m + 1, 0);
        for (size_t i = 0; i < m; ++i) cum[i + 1] = cum[i] + dist(v[i], v[(i + 1) % m]);
        (void)x;
        const double rl = (ramp && z < z_prev) ? ramp_len : 0;
        const double total = L + rl;
        // Pontos de quebra: vértices, fim da rampa e bordas das abas.
        std::vector<double> marks;
        for (size_t i = 0; i <= m; ++i) marks.push_back(cum[i]);
        for (size_t i = 1; i <= m; ++i) if (cum[i] + L <= total) marks.push_back(cum[i] + L);
        if (rl > 0) { marks.push_back(rl); marks.push_back(total); }
        const bool tabs_here = z < tab_top_z - 1e-6 && !tabs.empty();
        const double half = (tab_w + k.tool.diametro_mm) * 0.5;
        if (tabs_here)
            for (double t : tabs)
                for (double base : {0.0, L})
                    for (double e : {t - half, t + half})
                        if (base + e > 0 && base + e < total) marks.push_back(base + e);
        std::sort(marks.begin(), marks.end());
        marks.erase(std::unique(marks.begin(), marks.end(), [](double a, double b) { return std::abs(a - b) < 1e-6; }), marks.end());
        auto in_tab = [&](double s) {
            double sl = std::fmod(s, L);
            for (double t : tabs) if (std::abs(sl - t) < half - 1e-6) return true;
            return false;
        };
        auto z_at = [&](double s, bool right_side) {
            double zz = z;
            if (rl > 0 && s < rl) zz = z_prev + (z - z_prev) * (s / rl);
            if (tabs_here) {
                // Na borda da aba, o lado escolhido decide se o ponto está em cima ou embaixo.
                double probe = s + (right_side ? 1e-4 : -1e-4);
                if (in_tab(probe)) zz = std::max(zz, tab_top_z);
            }
            return zz;
        };
        for (size_t i = 0; i < marks.size(); ++i) {
            double s = marks[i];
            if (s > total + 1e-9) break;
            const double sl = std::fmod(s, L);
            Vec2 p = (s > 1e-9 && (sl < 1e-9 || L - sl < 1e-9)) ? v[0] : point_at(loop, sl);
            double z_in = z_at(s, false), z_out = z_at(s, true);
            if (i == 0) { pts.push_back(p); zs.push_back(z_out); continue; }
            pts.push_back(p);
            zs.push_back(z_in);
            if (std::abs(z_out - z_in) > 1e-9) { pts.push_back(p); zs.push_back(z_out); }
        }
        c.path.closed = false;
        c.path.pts = pts;
        c.z_per_pt = zs;
        c.z = z;
        if (rl == 0) c.rapid_z = z_prev + 0.5; // sem rampa: mergulha no começo
        block.push_back(std::move(c));
        z_prev = z;
    }
}

static void cnc_profile(Ctx &x, const json &L, int li, const Paths &shapes, LayerInfo &info, const CncLayerCtx &k,
                        double through_depth) {
    const std::string lado = L.value("lado", std::string("fora"));
    const double r = k.tool.diametro_mm / 2.0;
    const double sobra = json_num(L, "sobra_mm", 0);
    const bool ramp = L.value("rampa", true);
    int tabs_n = 0;
    double tab_w = 6, tab_h = 2;
    bool auto_tabs = false;
    if (L.contains("abas")) {
        tabs_n = L["abas"].value("quantidade", 0);
        tab_w = L["abas"].value("largura_mm", tab_w);
        tab_h = L["abas"].value("altura_mm", tab_h);
    } else if (through_depth > 0 && k.depth >= through_depth - 1e-6 && lado == "fora") {
        tabs_n = 4; // corte que atravessa: abas automáticas para a peça não soltar e bater na fresa
        auto_tabs = true;
    }
    const std::vector<double> levels = depth_levels(k.depth, k.step_down);
    const double tab_top = -k.depth + tab_h;
    Paths closed, open;
    for (auto &p : shapes) (p.closed ? closed : open).push_back(p);
    auto depth = nesting_depth(closed);
    std::vector<Cut> block;
    std::vector<int> shape_of_cut;
    int group = 0;
    for (size_t i = 0; i < closed.size(); ++i) {
        double delta = lado == "fora" ? r + sobra : lado == "dentro" ? -(r + sobra) : 0;
        Paths off = offset_closed(closed[i], delta);
        if (off.empty()) {
            x.tp.aviso("fresa_nao_cabe", "Na camada \"" + info.nome + "\" a fresa de " + fmt(k.tool.diametro_mm, 2) +
                       " mm não cabe dentro de uma das formas; ela ficou sem corte.");
            continue;
        }
        for (auto &loop : off) {
            Path lp = loop;
            set_direction(lp, lado != "dentro", k.climb);
            bool is_part = (depth[i] % 2 == 0) && lado == "fora";
            cnc_closed_levels(x, lp, k, li, group, levels, tab_top, is_part ? tabs_n : 0, tab_w, ramp, block);
            shape_of_cut.resize(block.size(), (int)i);
            ++group;
        }
    }
    for (auto &op : open) {
        // Linha aberta: segue por cima da linha, mergulho reto em cada profundidade (ida e volta).
        double z_prev = 0;
        bool fwd = true;
        for (double z : levels) {
            Cut c;
            if (z_prev < 0) c.must_follow.push_back((int)block.size() - 1);
            c.optimize = false;
            c.layer = li;
            c.tool = k.tool_index;
            c.rpm = k.feeds.rpm;
            c.feed_mm_min = k.feeds.feed_mm_min;
            c.plunge_mm_min = k.feeds.plunge_mm_min;
            c.path = op;
            if (!fwd) reverse(c.path);
            c.z = z;
            c.rapid_z = z_prev + 0.5;
            c.group = group;
            c.can_reverse = false;
            c.link_from_prev = !block.empty() && block.back().group == group;
            block.push_back(std::move(c));
            fwd = !fwd;
            z_prev = z;
        }
        ++group;
    }
    // Dentro primeiro: os furos e recortes de dentro saem antes da peça que os contém
    // (se a peça soltar primeiro, ela mexe e o furo sai torto).
    {
        auto ch = children_of(closed);
        std::vector<std::vector<int>> cuts_of_shape(closed.size());
        for (size_t c = 0; c < shape_of_cut.size(); ++c) cuts_of_shape[shape_of_cut[c]].push_back((int)c);
        for (size_t c = 0; c < shape_of_cut.size(); ++c)
            for (int child : ch[shape_of_cut[c]])
                for (int cc : cuts_of_shape[child]) block[c].must_follow.push_back(cc);
        Vec2 pos = x.pos;
        optimize_order(block, pos);
        x.pos = pos;
    }
    for (auto &c : block) x.tp.cuts.push_back(c);
    if (auto_tabs)
        x.tp.info("abas_automaticas", "A camada \"" + info.nome + "\" atravessa o material: coloquei 4 abas em cada peça para ela não se soltar.");
    info.passes = (int)levels.size();
}

static void cnc_pocket(Ctx &x, const json &L, int li, const Paths &shapes, LayerInfo &info, const CncLayerCtx &k) {
    const double r = k.tool.diametro_mm / 2.0;
    const double stepover = json_num(L, "passo_lateral_mm", k.feeds.stepover_mm);
    const double sobra = json_num(L, "sobra_mm", 0);
    Paths closed;
    for (auto &p : shapes) if (p.closed) closed.push_back(p);
    if (closed.empty()) {
        x.tp.aviso("bolsao_sem_area", "A camada \"" + info.nome + "\" não tem forma fechada para escavar.");
        return;
    }
    const auto levels = depth_levels(k.depth, k.step_down);
    std::vector<Cut> all;
    int group = 0;
    for (auto &isl : islands(closed)) {
        double area0 = region_area(isl);
        // Anéis de fora para dentro; depois invertemos para começar no meio.
        std::vector<Paths> rings;
        Paths cur = offset_region(isl, -(r + sobra));
        if (cur.empty()) {
            x.tp.aviso("fresa_nao_cabe", "Na camada \"" + info.nome + "\" a fresa de " + fmt(k.tool.diametro_mm, 2) +
                       " mm não cabe em uma das áreas; ela ficou sem escavar.");
            continue;
        }
        double reach = region_area(offset_region(cur, r));
        if (area0 > 0 && reach / area0 < 0.97)
            x.tp.info("cantos_sem_alcance", "Na camada \"" + info.nome + "\" " + fmt((1 - reach / area0) * 100, 0) +
                      "% da área fica nos cantos que a fresa redonda não alcança. Uma fresa menor limpa melhor.");
        while (!cur.empty() && rings.size() < 5000) {
            rings.push_back(cur);
            cur = offset_region(cur, -stepover);
        }
        std::reverse(rings.begin(), rings.end());
        double z_prev = 0;
        for (double z : levels) {
            bool first_ring = true;
            Vec2 last{};
            for (auto &ring : rings) {
                for (auto &loop : ring) {
                    Path lp = loop;
                    bool hole = lp.signed_area() < 0; // contorno de ilha dentro do bolsão
                    set_direction(lp, hole, k.climb);
                    // Começa no ponto mais perto do fim anterior.
                    if (!first_ring) {
                        size_t bi = 0;
                        double bd = 1e300;
                        for (size_t i = 0; i < lp.pts.size(); ++i) {
                            double d = dist(last, lp.pts[i]);
                            if (d < bd) { bd = d; bi = i; }
                        }
                        rotate_start(lp, bi);
                    }
                    Cut c;
                    c.layer = li;
                    c.tool = k.tool_index;
                    c.rpm = k.feeds.rpm;
                    c.feed_mm_min = k.feeds.feed_mm_min;
                    c.plunge_mm_min = k.feeds.plunge_mm_min;
                    c.path = lp;
                    c.z = z;
                    c.rapid_z = z_prev + 0.5;
                    c.optimize = false;
                    c.group = group;
                    c.link_from_prev = !first_ring && dist(last, lp.pts.front()) <= stepover * 1.5 + 1e-6;
                    last = lp.pts.front();
                    all.push_back(std::move(c));
                    first_ring = false;
                }
            }
            z_prev = z;
        }
        ++group;
    }
    for (auto &c : all) x.tp.cuts.push_back(c);
    if (!all.empty()) x.pos = all.back().path.pts.front();
    info.passes = (int)levels.size();
}

static void cnc_drill(Ctx &x, const json &L, int li, const Paths &shapes, LayerInfo &info, const CncLayerCtx &k) {
    const double peck = json_num(L, "bicada_mm", std::max(k.tool.diametro_mm, 1.0));
    std::vector<Cut> block;
    for (auto &p : shapes) {
        BBox b = bbox_of(p);
        Vec2 c{(b.minx + b.maxx) / 2, (b.miny + b.maxy) / 2};
        double hole_d = std::max(b.width(), b.height());
        if (hole_d > k.tool.diametro_mm * 1.05 && k.tool.tipo == "broca")
            x.tp.aviso("furo_maior_que_broca", "Na camada \"" + info.nome + "\" há furo de " + fmt(hole_d, 1) +
                       " mm, maior que a broca de " + fmt(k.tool.diametro_mm, 1) + " mm. Use \"perfil\" por dentro para ele.");
        Cut cut;
        cut.layer = li;
        cut.tool = k.tool_index;
        cut.rpm = k.feeds.rpm;
        cut.feed_mm_min = k.feeds.plunge_mm_min;
        cut.plunge_mm_min = k.feeds.plunge_mm_min;
        cut.rapid_z = 0.5;
        cut.can_reverse = false;
        // Bicadas: desce um pouco, sobe para tirar o cavaco, desce mais.
        double z = 0;
        cut.path.pts.push_back(c);
        cut.z_per_pt.push_back(0.5);
        while (z > -k.depth + 1e-9) {
            z = std::max(z - peck, -k.depth);
            cut.path.pts.push_back(c);
            cut.z_per_pt.push_back(z);
            if (z > -k.depth + 1e-9) {
                cut.path.pts.push_back(c);
                cut.z_per_pt.push_back(0.5);
                cut.path.pts.push_back(c);
                cut.z_per_pt.push_back(z + 0.3);
            }
        }
        cut.z = -k.depth;
        block.push_back(std::move(cut));
    }
    Vec2 pos = x.pos;
    optimize_order(block, pos);
    x.pos = pos;
    for (auto &c : block) x.tp.cuts.push_back(c);
    info.passes = 1;
}

// ------------------------------------------------------------------ trabalho

Plan plan_job(const json &job, const ProfileStore &store, const std::string &base_dir) {
    Ctx x{job, store, base_dir, {}, {}, {}};
    if (!job.contains("maquina")) throw CamError("sem_maquina", "O trabalho não diz qual máquina vai usar (\"maquina\").");
    x.m = parse_machine(store.machine(job["maquina"].get<std::string>()));
    x.tp.cnc = x.m.kind == MachineKind::Cnc;

    Drawing d;
    if (job.contains("desenho")) {
        std::string f = job["desenho"].get<std::string>();
        fs::path fp = fs::path(f).is_absolute() ? fs::path(f) : fs::path(base_dir) / f;
        d = load_svg_file(fp.string(), json_num(job, "tolerancia_mm", 0.01));
    } else if (job.contains("desenho_svg")) {
        d = load_svg_string(job["desenho_svg"].get<std::string>(), json_num(job, "tolerancia_mm", 0.01));
    }
    // Posição do desenho na mesa.
    Vec2 shift{0, 0};
    if (job.contains("posicao")) {
        auto &p = job["posicao"];
        std::string ancora = p.value("ancora", std::string("documento"));
        Vec2 at{json_num(p, "x_mm", 0), json_num(p, "y_mm", 0)};
        if (ancora == "desenho" && d.bounds.valid()) shift = at - Vec2{d.bounds.minx, d.bounds.miny};
        else shift = at;
    }
    for (auto &[c, ps] : d.by_color) translate(ps, shift);

    // Remove linhas repetidas (desenho com contorno duplicado corta duas vezes e queima a borda).
    int dup = 0;
    for (auto &[c, ps] : d.by_color) {
        Paths uniq;
        for (auto &p : ps) {
            bool same = false;
            for (auto &q : uniq)
                if (q.closed == p.closed && q.pts.size() == p.pts.size() &&
                    std::equal(q.pts.begin(), q.pts.end(), p.pts.begin(), [](const Vec2 &a, const Vec2 &b) { return dist(a, b) < 1e-4; })) {
                    same = true;
                    break;
                }
            if (same) ++dup; else uniq.push_back(p);
        }
        ps.swap(uniq);
    }
    if (dup) x.tp.info("linhas_repetidas", "Tirei " + std::to_string(dup) + " linha(s) repetida(s) do desenho.");

    const double thickness = json_num(job, "espessura_material_mm", 0);
    std::vector<bool> color_used;
    std::vector<std::string> tool_ids;
    if (!job.contains("camadas") || !job["camadas"].is_array())
        throw CamError("sem_camadas", "O trabalho não tem camadas (\"camadas\").");

    int li = 0;
    for (auto &L : job["camadas"]) {
        if (!L.value("ativa", true)) { ++li; continue; }
        LayerInfo info;
        info.operacao = L.value("operacao", std::string(x.tp.cnc ? "perfil" : "linha"));
        info.cor = normalize_color(L.value("cor", std::string()));
        info.nome = L.value("nome", info.cor.empty() ? info.operacao : info.cor);
        Paths shapes;
        if (!info.cor.empty()) {
            auto it = d.by_color.find(info.cor);
            if (it != d.by_color.end()) shapes = it->second;
            if (shapes.empty() && info.operacao != "imagem") {
                x.tp.aviso("camada_vazia", "A camada \"" + info.nome + "\" (" + info.cor + ") não tem nada desenhado nessa cor.");
                x.tp.layers.push_back(info);
                ++li;
                continue;
            }
        }
        json mat = L.contains("material") ? store.material(L["material"].get<std::string>()) : json::object();
        if (!x.tp.cnc) {
            if (info.operacao != "linha" && info.operacao != "preenchimento" && info.operacao != "imagem")
                throw CamError("operacao_invalida", "No laser a camada \"" + info.nome + "\" pode ser linha, preenchimento ou imagem.");
            std::string acao = L.value("acao", std::string(info.operacao == "linha" ? "corte" : info.operacao == "imagem" ? "imagem" : "gravar"));
            std::string fonte;
            json e = mat.is_object() && !mat.empty() ? laser_material_entry(x, mat, acao, fonte) : json();
            if (mat.is_object() && mat.contains("proibido")) {
                // Materiais que soltam gás tóxico ou pegam fogo: nunca vão para o laser.
                x.tp.erro("material_proibido", "A camada \"" + info.nome + "\" usa " + mat.value("nome", std::string("este material")) +
                          ": " + mat["proibido"].get<std::string>());
                x.tp.layers.push_back(info);
                ++li;
                continue;
            }
            if (e.is_object() && e.contains("nao_faz")) {
                x.tp.erro("laser_nao_faz", "A camada \"" + info.nome + "\": " + e["nao_faz"].get<std::string>());
                x.tp.layers.push_back(info);
                ++li;
                continue;
            }
            if (e.is_object() && e.contains("aviso")) x.tp.aviso("aviso_material", "Camada \"" + info.nome + "\": " + e["aviso"].get<std::string>());
            LaserSetting st;
            double interval = json_num(L, "intervalo_mm", e.is_object() ? json_num(e, "intervalo_mm", 0.1) : 0.1);
            if (info.operacao == "imagem") interval = 25.4 / json_num(L, "dpi", e.is_object() ? json_num(e, "dpi", 254) : 254);
            if (L.contains("potencia_pct") && L.contains("velocidade_mm_min")) {
                st.power_pct = json_num(L, "potencia_pct", 0);
                st.speed_mm_min = json_num(L, "velocidade_mm_min", 0);
                st.passes = L.value("passes", 1);
            } else if (e.is_object() && e.contains("potencia_pct") && e.contains("velocidade_mm_min")) {
                st.power_pct = json_num(e, "potencia_pct", 0);
                st.speed_mm_min = json_num(e, "velocidade_mm_min", 0);
                st.passes = e.value("passes", 1);
                st.nota = "Usei os valores testados deste material nesta máquina.";
            } else if (e.is_object() && info.operacao == "linha" && e.contains("energia_j_mm")) {
                st = laser_from_line_energy(x.m, json_num(e, "energia_j_mm", 0), e.value("passes", 1), json_num(e, "potencia_preferida_pct", 100));
            } else if (e.is_object() && info.operacao != "linha" && e.contains("energia_j_mm2")) {
                st = laser_from_area_energy(x.m, json_num(e, "energia_j_mm2", 0), interval, json_num(e, "potencia_preferida_pct", 100));
            } else {
                throw CamError("sem_ajuste_laser", "A camada \"" + info.nome + "\" precisa de um material com ajuste para \"" + acao +
                               "\" neste tipo de laser (" + (fonte.empty() ? "?" : fonte) + "), ou de potencia_pct e velocidade_mm_min.");
            }
            if (L.contains("passes")) st.passes = std::max(1, L["passes"].get<int>());
            if (st.speed_mm_min > x.m.vel_max_mm_min) {
                x.tp.aviso("velocidade_acima", "A camada \"" + info.nome + "\" pede " + fmt(st.speed_mm_min, 0) +
                           " mm/min, mas a máquina vai até " + fmt(x.m.vel_max_mm_min, 0) + ". Usei o máximo.");
                st.speed_mm_min = x.m.vel_max_mm_min;
            }
            if (!st.nota.empty()) x.tp.info("ajuste_material", "Camada \"" + info.nome + "\": " + st.nota);
            info.feed_mm_min = st.speed_mm_min;
            info.power_pct = st.power_pct;
            info.passes = st.passes;
            if (info.operacao == "linha") laser_line(x, L, li, shapes, info, st);
            else if (info.operacao == "preenchimento") laser_fill(x, L, li, shapes, info, st, interval);
            else laser_image(x, L, li, info, st, json_num(L, "potencia_min_pct", e.is_object() ? json_num(e, "potencia_min_pct", 0) : 0));
        } else {
            CncLayerCtx k;
            std::string tid = L.value("ferramenta", std::string());
            if (tid.empty()) throw CamError("sem_ferramenta", "A camada \"" + info.nome + "\" não diz qual fresa usar (\"ferramenta\").");
            k.tool = parse_tool(store.tool(tid));
            auto it = std::find(tool_ids.begin(), tool_ids.end(), tid);
            if (it == tool_ids.end()) { tool_ids.push_back(tid); k.tool_index = (int)tool_ids.size() - 1; }
            else k.tool_index = (int)(it - tool_ids.begin());
            json mc = mat.contains("cnc") ? mat["cnc"] : json::object();
            k.feeds = cnc_feeds(x.m, k.tool, mc);
            if (L.contains("rpm")) k.feeds.rpm = json_num(L, "rpm", k.feeds.rpm);
            if (L.contains("avanco_mm_min")) k.feeds.feed_mm_min = json_num(L, "avanco_mm_min", k.feeds.feed_mm_min);
            if (L.contains("mergulho_mm_min")) k.feeds.plunge_mm_min = json_num(L, "mergulho_mm_min", k.feeds.plunge_mm_min);
            k.depth = json_num(L, "profundidade_mm", thickness);
            if (k.depth <= 0) throw CamError("sem_profundidade", "A camada \"" + info.nome + "\" não diz a profundidade (\"profundidade_mm\").");
            k.step_down = json_num(L, "passada_mm", k.feeds.step_down_mm);
            k.climb = L.value("sentido", std::string("concordante")) != "convencional";
            if (!k.feeds.nota.empty()) x.tp.aviso("avanco_limitado", "Camada \"" + info.nome + "\": " + k.feeds.nota);
            // Segurança: fresa curta demais para a profundidade.
            if (k.depth > k.tool.comprimento_corte_mm + 1e-9 && info.operacao != "furo") {
                std::string sug;
                for (auto &id : store.ids("ferramentas")) {
                    Tool t = parse_tool(store.tool(id));
                    if (t.tipo == k.tool.tipo && t.comprimento_corte_mm >= k.depth && std::abs(t.diametro_mm - k.tool.diametro_mm) < 3.2) {
                        sug = " Use a \"" + t.nome + "\" (corta até " + fmt(t.comprimento_corte_mm, 0) + " mm).";
                        break;
                    }
                }
                x.tp.erro("fresa_curta", "A camada \"" + info.nome + "\" vai " + fmt(k.depth, 1) + " mm fundo, mas a \"" + k.tool.nome +
                          "\" só corta " + fmt(k.tool.comprimento_corte_mm, 1) + " mm. O corpo da fresa ia raspar e quebrar." + sug);
            }
            if (thickness > 0 && k.depth > thickness + 0.6)
                x.tp.aviso("corta_mesa", "A camada \"" + info.nome + "\" desce " + fmt(k.depth - thickness, 1) +
                           " mm abaixo do material e vai marcar a mesa. Para atravessar, 0,2 a 0,5 mm a mais bastam.");
            if (k.step_down > k.tool.diametro_mm * 1.0 + 1e-9)
                x.tp.aviso("passada_funda", "A camada \"" + info.nome + "\" desce " + fmt(k.step_down, 1) +
                           " mm por passada, mais que o diâmetro da fresa. Isso força a máquina; o normal é até metade.");
            info.feed_mm_min = k.feeds.feed_mm_min;
            info.rpm = k.feeds.rpm;
            info.ferramenta = k.tool.nome;
            if (info.operacao == "perfil") cnc_profile(x, L, li, shapes, info, k, thickness);
            else if (info.operacao == "bolsao") cnc_pocket(x, L, li, shapes, info, k);
            else if (info.operacao == "furo") cnc_drill(x, L, li, shapes, info, k);
            else throw CamError("operacao_invalida", "No CNC a camada \"" + info.nome + "\" pode ser perfil, bolsao ou furo.");
            if ((int)x.tp.tools.size() <= k.tool_index)
                x.tp.tools.push_back({k.tool.id, k.tool.nome, k.tool.diametro_mm, k.feeds.rpm});
        }
        x.tp.layers.push_back(info);
        ++li;
    }
    // Cortes de cada ferramenta juntos (menos trocas). Ordem das camadas é mantida para cada fresa.
    if (x.tp.cnc && x.tp.tools.size() > 1)
        std::stable_sort(x.tp.cuts.begin(), x.tp.cuts.end(), [](const Cut &a, const Cut &b) { return a.tool < b.tool; });

    // Tudo dentro da mesa?
    BBox all;
    for (auto &c : x.tp.cuts) all.add(c.path);
    if (all.valid()) {
        const double tol = 1e-6;
        if (all.minx < -tol || all.miny < -tol || all.maxx > x.m.area_x + tol || all.maxy > x.m.area_y + tol)
            x.tp.erro("fora_da_mesa", "O trabalho vai de (" + fmt(all.minx) + "; " + fmt(all.miny) + ") a (" + fmt(all.maxx) + "; " +
                      fmt(all.maxy) + ") mm e passa da área da máquina (" + fmt(x.m.area_x, 0) + " x " + fmt(x.m.area_y, 0) + " mm).");
    } else {
        x.tp.aviso("trabalho_vazio", "Não sobrou nada para a máquina fazer.");
    }
    return Plan{x.m, std::move(x.tp)};
}

} // namespace filuna::cam
