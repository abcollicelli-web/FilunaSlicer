// Filuna CAM - testes automáticos do motor (sem máquina de verdade).
// Copyright (C) 2026 Filuna 3D. Licença: AGPL-3.0.
#include <algorithm>
#include <cmath>
#include <cstring>
#include <png.h>
#include <cstdio>
#include <functional>
#include <iostream>
#include <regex>
#include <sstream>
#include <string>
#include <vector>

#include "conexao.hpp"
#include "envio.hpp"
#include "gcode.hpp"
#include "maquina_virtual.hpp"
#include "image.hpp"
#include "material_test.hpp"
#include "planner.hpp"
#include "shapes.hpp"

using namespace filuna::cam;

// ---- mini estrutura de testes (sem dependência externa) ----
static int g_fail = 0, g_checks = 0;
static std::vector<std::pair<std::string, std::function<void()>>> &registry() {
    static std::vector<std::pair<std::string, std::function<void()>>> r;
    return r;
}
struct Reg { Reg(const char *n, std::function<void()> f) { registry().push_back({n, f}); } };
#define CAT2(a, b) a##b
#define CAT(a, b) CAT2(a, b)
#define TESTE(nome) static void CAT(t_, __LINE__)(); static Reg CAT(r_, __LINE__)(nome, CAT(t_, __LINE__)); static void CAT(t_, __LINE__)()
#define CONFERE(c) do { ++g_checks; if (!(c)) { ++g_fail; std::cerr << "  FALHOU " << __FILE__ << ":" << __LINE__ << ": " #c "\n"; } } while (0)
#define PERTO(a, b, tol) do { ++g_checks; double _a = (a), _b = (b); if (std::abs(_a - _b) > (tol)) { ++g_fail; \
    std::cerr << "  FALHOU " << __FILE__ << ":" << __LINE__ << ": " #a " = " << _a << ", esperado " << _b << "\n"; } } while (0)

static ProfileStore store() {
    ProfileStore s;
    s.load_dir(std::string(FILUNA_CAM_DIR) + "/profiles");
    return s;
}

static std::string rect(double x, double y, double w, double h, const char *cor) {
    char b[256];
    std::snprintf(b, sizeof b, "<rect x=\"%g\" y=\"%g\" width=\"%g\" height=\"%g\" fill=\"none\" stroke=\"%s\"/>", x, y, w, h, cor);
    return b;
}
static std::string svg(const std::string &body, double w = 150, double h = 150) {
    char b[160];
    std::snprintf(b, sizeof b, "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"%gmm\" height=\"%gmm\" viewBox=\"0 0 %g %g\">", w, h, w, h);
    return std::string(b) + body + "</svg>";
}

static bool has_msg(const Toolpath &tp, const std::string &code) {
    for (auto &m : tp.messages) if (m.code == code) return true;
    return false;
}

// Confere a segurança do G-code de CNC: nunca anda rápido (G0) em X/Y com a fresa dentro do material,
// e nunca desce mais do que a profundidade pedida.
static void cnc_gcode_seguro(const std::string &g, double prof_max) {
    std::istringstream in(g);
    std::string l;
    double z = 99;
    std::regex rz("Z(-?[0-9.]+)"), rx("X(-?[0-9.]+)");
    bool ok_rapid = true, ok_depth = true;
    while (std::getline(in, l)) {
        if (l.empty() || l[0] == ';') continue;
        std::smatch m;
        bool has_xy = std::regex_search(l, m, rx);
        if (std::regex_search(l, m, rz)) z = std::stod(m[1]);
        if (l.rfind("G0", 0) == 0 && has_xy && z < 0) ok_rapid = false;
        if (z < -prof_max - 1e-6) ok_depth = false;
    }
    CONFERE(ok_rapid);
    CONFERE(ok_depth);
}

// ------------------------------------------------------------------ perfis

TESTE("perfis: herança e perfis abstratos") {
    auto s = store();
    Machine m = parse_machine(s.machine("laser-diodo-20w-ar"));
    PERTO(m.potencia_w, 20, 1e-9);
    CONFERE(m.ar_comprimido);
    PERTO(m.acel_mm_s2, 2000, 1e-9);          // veio do pai
    for (auto &id : s.ids("maquinas")) CONFERE(id[0] != '_');
    CONFERE(s.validate().empty());
}

// ------------------------------------------------------------------ energia e avanço

TESTE("laser: energia de linha vira potência, velocidade e passadas") {
    auto s = store();
    Machine m10 = parse_machine(s.machine("laser-diodo-10w"));
    auto a = laser_from_line_energy(m10, 4.0, 2);
    CONFERE(a.passes == 2);
    PERTO(a.speed_mm_min, 300, 1e-6);
    PERTO(a.power_pct, 100, 1e-6);
    Machine m20 = parse_machine(s.machine("laser-diodo-20w-ar"));
    auto b = laser_from_line_energy(m20, 4.0, 2);
    PERTO(b.speed_mm_min, 600, 1e-6);         // o dobro de potência corta no dobro da velocidade
    auto c = laser_from_line_energy(m10, 0.15, 1);
    CONFERE(c.speed_mm_min <= m10.vel_max_mm_min + 1e-9);
    PERTO(c.power_pct / 100.0 * 10 / (c.speed_mm_min / 60.0), 0.15, 1e-6); // energia mantida
}

TESTE("laser: energia de área e limite de velocidade") {
    auto s = store();
    Machine m = parse_machine(s.machine("laser-diodo-10w"));
    auto a = laser_from_area_energy(m, 0.6, 0.1);
    PERTO(a.speed_mm_min, 10000, 1e-6);       // 100% daria 6000 mm/s... limitado à máquina
    PERTO(a.power_pct / 100.0 * 10 / (a.speed_mm_min / 60.0 * 0.1), 0.6, 1e-6);
}

TESTE("cnc: rotação e avanço pela carga de cavaco") {
    auto s = store();
    Machine m = parse_machine(s.machine("cnc-3018-grblhal"));
    Tool t = parse_tool(s.tool("fresa-3175-2c-12"));
    auto mat = s.material("madeira-macia")["cnc"];
    auto f = cnc_feeds(m, t, mat);
    PERTO(f.rpm, 10000, 1e-6);                // madeira pediria 30 mil rpm; o motor 775 vai até 10 mil
    PERTO(f.feed_mm_min, 10000 * 2 * 0.05, 1e-6);
    PERTO(f.plunge_mm_min, 200, 1e-6);        // limite de mergulho da máquina
    PERTO(f.step_down_mm, 3.175 * 0.5, 1e-9);
    // Máquina rápida com tupia de mão: a rotação não é controlada e a máquina limita o avanço.
    Machine big = parse_machine(s.machine("cnc-6040-tupia-fluidnc"));
    auto g = cnc_feeds(big, t, mat);
    PERTO(g.rpm, 30000, 1e-6);
    PERTO(g.feed_mm_min, 3000, 1e-6);
}

// ------------------------------------------------------------------ geometria

TESTE("laser: compensação do corte (peça cresce, furo diminui) e furo antes da peça") {
    auto s = store();
    json job = {{"maquina", "laser-diodo-10w"},
                {"desenho_svg", svg(rect(10, 10, 20, 20, "#ff0000") + rect(15, 15, 10, 10, "#ff0000"))},
                {"camadas", {{{"cor", "#ff0000"}, {"operacao", "linha"}, {"potencia_pct", 100}, {"velocidade_mm_min", 300}, {"kerf_mm", 0.2}}}}};
    Plan p = plan_job(job, s, ".");
    CONFERE(p.tp.cuts.size() == 2);
    BBox first = bbox_of(p.tp.cuts[0].path), second = bbox_of(p.tp.cuts[1].path);
    PERTO(first.width(), 9.8, 0.01);          // o furo sai primeiro
    PERTO(second.width(), 20.2, 0.01);
    CONFERE(!p.tp.has_errors());
}

TESTE("laser: abas deixam a peça presa") {
    auto s = store();
    json job = {{"maquina", "laser-diodo-10w"},
                {"desenho_svg", svg(rect(10, 10, 40, 20, "#ff0000"))},
                {"camadas", {{{"cor", "#ff0000"}, {"potencia_pct", 100}, {"velocidade_mm_min", 300}, {"abas", {{"quantidade", 2}, {"largura_mm", 1}}}}}}};
    Plan p = plan_job(job, s, ".");
    CONFERE(p.tp.cuts.size() == 2);
    double L = 0;
    for (auto &c : p.tp.cuts) { L += c.path.length(); CONFERE(!c.path.closed); }
    PERTO(L, 120 - 2, 0.05);
}

TESTE("laser: preenchimento com linhas a cada intervalo") {
    auto s = store();
    json job = {{"maquina", "laser-diodo-10w"},
                {"desenho_svg", svg("<rect x=\"10\" y=\"10\" width=\"10\" height=\"10\" fill=\"#0000ff\"/>")},
                {"camadas", {{{"cor", "#0000ff"}, {"operacao", "preenchimento"}, {"potencia_pct", 50}, {"velocidade_mm_min", 3000},
                              {"intervalo_mm", 1.0}, {"overscan_mm", 2}}}}};
    Plan p = plan_job(job, s, ".");
    double burn = 0;
    int rows = 0;
    for (auto &c : p.tp.cuts)
        for (size_t i = 1; i < c.path.pts.size(); ++i)
            if (c.power_per_pt[i] > 0) { burn += dist(c.path.pts[i - 1], c.path.pts[i]); ++rows; }
    CONFERE(rows == 10);
    PERTO(burn, 100, 1e-6);
}

TESTE("laser: o G-code só acende o laser trabalhando e não passa do máximo") {
    auto s = store();
    json job = {{"maquina", "laser-diodo-10w"},
                {"desenho_svg", svg(rect(10, 10, 20, 20, "#ff0000"))},
                {"camadas", {{{"cor", "#ff0000"}, {"potencia_pct", 80}, {"velocidade_mm_min", 600}}}}};
    Plan p = plan_job(job, s, ".");
    auto files = write_gcode(p);
    CONFERE(files.size() == 1);
    const std::string &g = files[0].text;
    CONFERE(g.find("M4 S0") != std::string::npos);
    CONFERE(g.find("S800") != std::string::npos);
    CONFERE(g.find("G0 X") != std::string::npos);
    std::regex rs("S([0-9.]+)");
    for (std::sregex_iterator it(g.begin(), g.end(), rs), end; it != end; ++it) CONFERE(std::stod((*it)[1]) <= 1000);
    CONFERE(g.rfind("M2") != std::string::npos);
}

TESTE("laser: material proibido e corte que o diodo não faz") {
    auto s = store();
    json job = {{"maquina", "laser-diodo-10w"},
                {"desenho_svg", svg(rect(10, 10, 20, 20, "#ff0000") + rect(50, 10, 20, 20, "#0000ff"))},
                {"camadas", {{{"cor", "#ff0000"}, {"material", "pvc"}, {"acao", "corte"}},
                             {{"cor", "#0000ff"}, {"material", "acrilico-3mm"}, {"acao", "corte"}}}}};
    Plan p = plan_job(job, s, ".");
    CONFERE(has_msg(p.tp, "material_proibido"));
    CONFERE(has_msg(p.tp, "laser_nao_faz"));
    CONFERE(p.tp.has_errors());
}

TESTE("laser: material com energia vira ajuste e linhas repetidas saem") {
    auto s = store();
    json job = {{"maquina", "laser-co2-40w"},
                {"desenho_svg", svg(rect(10, 10, 20, 20, "#ff0000") + rect(10, 10, 20, 20, "#ff0000"))},
                {"camadas", {{{"cor", "#ff0000"}, {"material", "compensado-3mm"}, {"acao", "corte"}}}}};
    Plan p = plan_job(job, s, ".");
    CONFERE(p.tp.cuts.size() == 1);
    CONFERE(has_msg(p.tp, "linhas_repetidas"));
    PERTO(p.tp.layers[0].feed_mm_min, 40.0 / 2.4 * 60, 1e-6);
}

TESTE("geral: fora da mesa é erro") {
    auto s = store();
    json job = {{"maquina", "laser-co2-40w"},
                {"desenho_svg", svg(rect(10, 10, 20, 20, "#ff0000"), 400, 400)},
                {"posicao", {{"x_mm", 290}, {"y_mm", 0}}},
                {"camadas", {{{"cor", "#ff0000"}, {"potencia_pct", 80}, {"velocidade_mm_min", 600}}}}};
    Plan p = plan_job(job, s, ".");
    CONFERE(has_msg(p.tp, "fora_da_mesa"));
}

// ------------------------------------------------------------------ CNC

TESTE("cnc: perfil por fora, níveis, abas automáticas e G-code seguro") {
    auto s = store();
    json job = {{"maquina", "cnc-3018-grblhal"}, {"espessura_material_mm", 6},
                {"desenho_svg", svg(rect(20, 20, 40, 30, "#ff0000") + "<circle cx=\"40\" cy=\"35\" r=\"5\" fill=\"none\" stroke=\"#ff0000\"/>")},
                {"camadas", {{{"cor", "#ff0000"}, {"operacao", "perfil"}, {"lado", "fora"}, {"ferramenta", "fresa-3175-2c-12"},
                              {"material", "madeira-macia"}, {"profundidade_mm", 6.3}}}}};
    Plan p = plan_job(job, s, ".");
    CONFERE(!p.tp.has_errors());
    CONFERE(has_msg(p.tp, "abas_automaticas"));
    // 4 níveis (6,3 / 1,5875) para cada contorno; o furo (círculo) vem antes da peça.
    CONFERE(p.tp.cuts.size() == 8);
    BBox b0 = bbox_of(p.tp.cuts[0].path);
    CONFERE(b0.width() < 20);
    // A peça foi deslocada pelo raio da fresa.
    BBox outer;
    for (auto &c : p.tp.cuts) outer.add(c.path);
    PERTO(outer.width(), 40 + 3.175, 0.02);
    auto files = write_gcode(p);
    CONFERE(files.size() == 1);
    CONFERE(files[0].text.find("M3 S") != std::string::npos);
    cnc_gcode_seguro(files[0].text, 6.3);
    // As abas sobem até 6,3 - 2 = -4,3 no último nível.
    CONFERE(files[0].text.find("Z-4.3") != std::string::npos);
}

TESTE("cnc: fresa curta demais é erro e sugere outra") {
    auto s = store();
    json job = {{"maquina", "cnc-3018-grblhal"}, {"espessura_material_mm", 18},
                {"desenho_svg", svg(rect(20, 20, 40, 30, "#ff0000"))},
                {"camadas", {{{"cor", "#ff0000"}, {"operacao", "perfil"}, {"ferramenta", "fresa-3175-2c-12"},
                              {"material", "mdf-3mm"}, {"profundidade_mm", 18.3}}}}};
    Plan p = plan_job(job, s, ".");
    CONFERE(has_msg(p.tp, "fresa_curta"));
    bool sugere = false;
    for (auto &m : p.tp.messages) if (m.text.find("22 mm") != std::string::npos) sugere = true;
    CONFERE(sugere);
}

TESTE("cnc: bolsão fica dentro da forma") {
    auto s = store();
    json job = {{"maquina", "cnc-3018-grblhal"},
                {"desenho_svg", svg(rect(20, 20, 30, 20, "#0000ff"))},
                {"camadas", {{{"cor", "#0000ff"}, {"operacao", "bolsao"}, {"ferramenta", "fresa-3175-2c-12"},
                              {"material", "madeira-macia"}, {"profundidade_mm", 2}}}}};
    Plan p = plan_job(job, s, ".");
    CONFERE(!p.tp.cuts.empty());
    const double r = 3.175 / 2;
    // y do desenho vira y da máquina: 150 - y
    bool inside = true;
    for (auto &c : p.tp.cuts)
        for (auto &v : c.path.pts)
            if (v.x < 20 + r - 0.01 || v.x > 50 - r + 0.01 || v.y < 110 + r - 0.01 || v.y > 130 - r + 0.01) inside = false;
    CONFERE(inside);
    auto files = write_gcode(p);
    cnc_gcode_seguro(files[0].text, 2);
}

TESTE("cnc: duas fresas viram pausa para troca ou dois arquivos") {
    auto s = store();
    json job = {{"maquina", "cnc-3018-grblhal"}, {"espessura_material_mm", 6},
                {"desenho_svg", svg(rect(20, 20, 40, 30, "#ff0000") + "<circle cx=\"30\" cy=\"30\" r=\"1.5\" fill=\"none\" stroke=\"#00aa00\"/>")},
                {"camadas", {{{"cor", "#00aa00"}, {"operacao", "furo"}, {"ferramenta", "broca-3"}, {"material", "madeira-macia"}, {"profundidade_mm", 6.3}},
                             {{"cor", "#ff0000"}, {"operacao", "perfil"}, {"ferramenta", "fresa-3175-2c-12"}, {"material", "madeira-macia"}, {"profundidade_mm", 6.3}}}}};
    Plan p = plan_job(job, s, ".");
    auto one = write_gcode(p);
    CONFERE(one.size() == 1);
    CONFERE(one[0].text.find("M0") != std::string::npos);
    GcodeOptions o;
    o.separar_por_ferramenta = true;
    auto two = write_gcode(p, o);
    CONFERE(two.size() == 2);
    for (auto &f : two) { CONFERE(f.text.find("M0") == std::string::npos); cnc_gcode_seguro(f.text, 6.3); }
}

// ------------------------------------------------------------------ ordem, tempo e imagem

TESTE("ordem: respeita quem precisa vir antes") {
    std::vector<Cut> b(3);
    b[0].path.pts = {{0, 0}, {1, 0}};
    b[1].path.pts = {{100, 0}, {101, 0}};
    b[2].path.pts = {{2, 0}, {3, 0}};
    b[2].must_follow = {1}; // o 2 está perto, mas só pode depois do 1
    Vec2 pos{0, 0};
    optimize_order(b, pos);
    CONFERE(b[0].path.pts[0].x == 0);
    CONFERE(b[1].path.pts[0].x >= 100);
    CONFERE(b[2].path.pts.back().x <= 3);
}

TESTE("tempo: aceleração em linha reta") {
    Machine m;
    m.acel_mm_s2 = 1000;
    m.vel_desloc_mm_min = 6000;
    std::vector<Move> mv = {{0, 0, 0, 0, true}, {100, 0, 0, 6000, false}};
    Estimate e = estimate(mv, m);
    PERTO(e.trabalhando_s, 1.1, 1e-6);         // 0,1 s acelerando + 0,9 s em velocidade + 0,1 s freando
    std::vector<Move> sq = {{0, 0, 0, 0, true}, {10, 0, 0, 6000, false}, {10, 10, 0, 6000, false}, {0, 10, 0, 6000, false}};
    Estimate e2 = estimate(sq, m);
    CONFERE(e2.trabalhando_s > 30 / 100.0); // curvas custam tempo
}

TESTE("imagem: pontilhado mantém o tom médio") {
    Gray g;
    g.w = g.h = 64;
    g.px.assign(64 * 64, 0.5f);
    dither(g, Dither::FloydSteinberg);
    int black = 0;
    for (float v : g.px) black += v < 0.5f;
    PERTO(black / 4096.0, 0.5, 0.03);
    for (float v : g.px) CONFERE(v == 0.0f || v == 1.0f);
}

TESTE("grade de teste de material") {
    auto s = store();
    Machine m = parse_machine(s.machine("laser-diodo-10w"));
    MaterialTest t;
    t.colunas = 3;
    t.linhas = 2;
    auto tj = make_material_test(m, t);
    tj.job["desenho_svg"] = tj.svg;
    Plan p = plan_job(tj.job, s, ".");
    CONFERE(!p.tp.has_errors());
    CONFERE(p.tp.layers.size() == 7);
    PERTO(p.tp.layers[0].power_pct, 20, 1e-9);
    PERTO(p.tp.layers[2].power_pct, 100, 1e-9);
    PERTO(p.tp.layers[0].feed_mm_min, 3000, 1e-9);
    PERTO(p.tp.layers[3].feed_mm_min, 600, 1e-9);
}

TESTE("imagem: PNG de 8 e de 16 bits dão o mesmo tom") {
    const int W = 4, H = 4;
    std::vector<uint8_t> b8(W * H, (uint8_t)std::lround(0.4 * 255));
    std::vector<uint16_t> b16(W * H, (uint16_t)std::lround(0.4 * 65535));
    png_image a;
    std::memset(&a, 0, sizeof a);
    a.version = PNG_IMAGE_VERSION; a.width = W; a.height = H; a.format = PNG_FORMAT_GRAY;
    CONFERE(png_image_write_to_file(&a, "/tmp/filuna-cam-8.png", 0, b8.data(), 0, nullptr));
    png_image b;
    std::memset(&b, 0, sizeof b);
    b.version = PNG_IMAGE_VERSION; b.width = W; b.height = H; b.format = PNG_FORMAT_LINEAR_Y;
    CONFERE(png_image_write_to_file(&b, "/tmp/filuna-cam-16.png", 0, b16.data(), 0, nullptr));
    Gray g8 = load_png_gray("/tmp/filuna-cam-8.png"), g16 = load_png_gray("/tmp/filuna-cam-16.png");
    PERTO(g8.at(1, 1), 0.4, 0.01);
    PERTO(g16.at(1, 1), g8.at(1, 1), 0.01);
}

TESTE("laser: placa Marlin gera G-code com potência em cada linha (ainda não testado na máquina)") {
    auto s = store();
    json job = {{"maquina", "laser-diodo-5w-marlin"},
                {"desenho_svg", svg(rect(10, 10, 20, 20, "#ff0000"))},
                {"camadas", {{{"cor", "#ff0000"}, {"potencia_pct", 100}, {"velocidade_mm_min", 300}}}}};
    Plan p = plan_job(job, s, ".");
    auto f = write_gcode(p);
    CONFERE(f[0].text.find("M3 S0 I") != std::string::npos);
    CONFERE(f[0].text.find("S255") != std::string::npos);
    CONFERE(!std::regex_search(f[0].text, std::regex("(^|\n)M4[ \n]")));
    CONFERE(f[0].text.find("M400") != std::string::npos);  // Marlin não tem M2
    CONFERE(f[0].text.find("M2\n") == std::string::npos);
}

// ---------------------------------------------------------------- máquina virtual e envio
static double comprimento_aceso(const std::string &g) {
    // Soma o caminho com o laser aceso (G1 com S > 0 depois de M3/M4), lendo o G-code.
    std::istringstream in(g);
    std::string l;
    double x = 0, y = 0, s = 0, tot = 0;
    bool on = false;
    std::regex rx("X(-?[0-9.]+)"), ry("Y(-?[0-9.]+)"), rs("S(-?[0-9.]+)");
    while (std::getline(in, l)) {
        l = l.substr(0, l.find(';'));
        if (l.rfind("M3", 0) == 0 || l.rfind("M4", 0) == 0) on = true;
        if (l.rfind("M5", 0) == 0) on = false;
        std::smatch m;
        if (std::regex_search(l, m, rs)) s = std::stod(m[1]);
        double nx = x, ny = y;
        if (std::regex_search(l, m, rx)) nx = std::stod(m[1]);
        if (std::regex_search(l, m, ry)) ny = std::stod(m[1]);
        if (l.rfind("G1", 0) == 0 && on && s > 0) tot += std::hypot(nx - x, ny - y);
        x = nx; y = ny;
    }
    return tot;
}

struct Rodada {
    ResultadoEnvio r;
    json resumo;
    std::vector<json> eventos;
};

static Rodada mandar_virtual(const std::string &id, const std::string &g, const std::string &ajustes = "", OpcoesEnvio o = {}) {
    auto s = store();
    json perfil = s.machine(id);
    Machine m = parse_machine(perfil);
    ConfigVirtual c = config_virtual(m, perfil);
    if (!ajustes.empty()) aplicar_ajustes_virtuais(c, ajustes);
    MaquinaVirtual mv(c);
    auto t = conexao_virtual(mv);
    Rodada rd;
    o.continuar_pausa_sozinho = true;
    o.avisar = [&](const json &e) { rd.eventos.push_back(e); };
    rd.r = enviar_gcode(*t, g, m, o);
    rd.resumo = resumo_virtual(mv);
    return rd;
}

static std::string gcode_laser(const std::string &maquina, double pot = 60) {
    auto s = store();
    json job = {{"maquina", maquina},
                {"desenho_svg", svg(rect(10, 10, 30, 20, "#ff0000") + "<circle cx=\"80\" cy=\"40\" r=\"15\" fill=\"none\" stroke=\"#ff0000\"/>")},
                {"camadas", {{{"cor", "#ff0000"}, {"potencia_pct", pot}, {"velocidade_mm_min", 1200}}}}};
    return write_gcode(plan_job(job, s, "."))[0].text;
}

TESTE("máquina virtual: responde como GRBL 1.1 (boas-vindas, estado, ajustes, erros)") {
    auto s = store();
    Machine m = parse_machine(s.machine("laser-diodo-10w"));
    MaquinaVirtual mv(config_virtual(m, s.machine("laser-diodo-10w")));
    std::string r = mv.respostas();
    CONFERE(r.find("Grbl 1.1h") != std::string::npos);
    mv.receber("?");
    r = mv.respostas();
    CONFERE(r.find("<Idle|MPos:0.000,0.000,0.000|FS:0,0>") != std::string::npos);
    mv.receber("$I\n");
    r = mv.respostas();
    CONFERE(r.find("[OPT:V,15,128]") != std::string::npos);
    mv.receber("$$\n");
    r = mv.respostas();
    CONFERE(r.find("$32=1") != std::string::npos);
    CONFERE(r.find("$30=1000") != std::string::npos);
    mv.receber("G93 X1\n");      // comando que o GRBL não tem
    CONFERE(mv.respostas() == "error:20\r\n");
    mv.receber("G1 X10\n");      // G1 sem velocidade
    CONFERE(mv.respostas() == "error:22\r\n");
    mv.receber("G1 X10 F600\n");
    CONFERE(mv.respostas() == "ok\r\n");
    mv.avancar(0.5);
    mv.receber("?");
    CONFERE(mv.respostas().find("<Run|") == 0);
    mv.avancar(2);
    PERTO(mv.pos(0), 10, 1e-6);
    // Passar do fim do eixo com limite por software ligado = alarme 2 e máquina travada.
    mv.receber("$20=1\n");
    mv.respostas();
    mv.receber("G0 X900\n");
    r = mv.respostas();
    CONFERE(r.find("ALARM:2") != std::string::npos);
    mv.receber("G0 X1\n");
    CONFERE(mv.respostas() == "error:9\r\n");
}

TESTE("máquina virtual: buffer de 128 bytes estoura se mandar demais de uma vez") {
    auto s = store();
    Machine m = parse_machine(s.machine("laser-diodo-10w"));
    MaquinaVirtual mv(config_virtual(m, s.machine("laser-diodo-10w")));
    std::string muito;
    for (int i = 0; i < 40; ++i) muito += "G1 X" + std::to_string(i) + " Y1 F600\n";
    mv.receber(muito);
    CONFERE(mv.estouros_buffer() > 0);
}

TESTE("envio: trabalho de laser inteiro na máquina virtual, sem estouro e queimando só o desenho") {
    std::string g = gcode_laser("laser-diodo-10w");
    Rodada rd = mandar_virtual("laser-diodo-10w", g);
    CONFERE(rd.r.ok);
    CONFERE(rd.r.linhas_confirmadas == rd.r.total_linhas);
    CONFERE(rd.resumo["estouros_buffer"] == 0);
    CONFERE(rd.resumo["eventos"].empty());
    PERTO(rd.resumo["comprimento_trabalho_mm"].get<double>(), comprimento_aceso(g), 0.2);
    PERTO(rd.resumo["comprimento_trabalho_mm"].get<double>(), 100 + 2 * M_PI * 15, 1.0);
    CONFERE(rd.r.maquina["buffer_rx"] == 128);
}

TESTE("envio: mesmo trabalho em grblHAL (buffer 1024) e FluidNC") {
    std::string g = gcode_laser("laser-diodo-10w");
    Rodada a = mandar_virtual("laser-diodo-10w", g, "rx=1024,blocos=32");
    CONFERE(a.r.ok);
    CONFERE(a.r.maquina["buffer_rx"] == 1024);
    CONFERE(a.resumo["estouros_buffer"] == 0);
    PERTO(a.resumo["comprimento_trabalho_mm"].get<double>(), comprimento_aceso(g), 0.2);
}

TESTE("envio: recusa com explicação quando a máquina está mal configurada") {
    std::string g = gcode_laser("laser-diodo-10w");
    CONFERE(mandar_virtual("laser-diodo-10w", g, "32=0").r.codigo == "modo_laser");
    CONFERE(mandar_virtual("laser-diodo-10w", g, "22=1").r.codigo == "travada");
    CONFERE(mandar_virtual("laser-diodo-10w", g, "130=50,131=50").r.codigo == "fora_da_area");
    OpcoesEnvio o;
    o.destravar = true;
    Rodada d = mandar_virtual("laser-diodo-10w", g, "22=1", o);
    CONFERE(d.r.ok);
    CONFERE(!d.r.avisos.empty());
    OpcoesEnvio h;
    h.referenciar = true;
    CONFERE(mandar_virtual("laser-diodo-10w", g, "22=1", h).r.ok);
}

TESTE("envio: placa com potência 0-255 recebe a potência ajustada") {
    std::string g = gcode_laser("laser-diodo-10w", 100);
    Rodada rd = mandar_virtual("laser-diodo-10w", g, "30=255");
    CONFERE(rd.r.ok);
    CONFERE(rd.r.avisos.size() == 1);
    PERTO(rd.resumo["comprimento_trabalho_mm"].get<double>(), comprimento_aceso(g), 0.2);
}

TESTE("envio: linha recusada para o trabalho e diz qual linha") {
    std::string g = gcode_laser("laser-diodo-10w");
    auto p = g.find("\n", g.find("G1 X"));
    g.insert(p + 1, "G93 X1\n");
    int linha = 1 + int(std::count(g.begin(), g.begin() + long(p + 1), '\n'));
    Rodada rd = mandar_virtual("laser-diodo-10w", g);
    CONFERE(!rd.r.ok);
    CONFERE(rd.r.codigo == "erro_gcode");
    CONFERE(rd.r.linha == linha);
    CONFERE(rd.r.texto_linha == "G93 X1");
}

TESTE("envio: CNC com troca de fresa pausa no M0 e mostra qual fresa") {
    auto s = store();
    json job = {{"maquina", "cnc-3018-grblhal"}, {"espessura_material_mm", 6},
                {"desenho_svg", svg(rect(20, 20, 40, 30, "#ff0000") + "<circle cx=\"30\" cy=\"30\" r=\"1.5\" fill=\"none\" stroke=\"#00aa00\"/>")},
                {"camadas", {{{"cor", "#00aa00"}, {"operacao", "furo"}, {"ferramenta", "broca-3"}, {"material", "madeira-macia"}, {"profundidade_mm", 6.3}},
                             {{"cor", "#ff0000"}, {"operacao", "perfil"}, {"ferramenta", "fresa-3175-2c-12"}, {"material", "madeira-macia"}, {"profundidade_mm", 6.3}}}}};
    Plan p = plan_job(job, s, ".");
    auto files = write_gcode(p);
    Rodada rd = mandar_virtual("cnc-3018-grblhal", files[0].text);
    CONFERE(rd.r.ok);
    int pausas = 0;
    for (auto &e : rd.eventos)
        if (e["evento"] == "pausa") { ++pausas; CONFERE(e["texto"].get<std::string>().find("Troque a fresa") != std::string::npos); }
    CONFERE(pausas >= 1);
    for (auto &e : rd.resumo["eventos"]) CONFERE(e["tipo"] != "erro");
}

TESTE("envio: tupia de rotação manual pausa na ordem certa e o motor conta como ligado") {
    auto s = store();
    json job = {{"maquina", "cnc-6040-tupia-fluidnc"}, {"espessura_material_mm", 6},
                {"desenho_svg", svg(rect(20, 20, 40, 30, "#ff0000") + "<circle cx=\"30\" cy=\"30\" r=\"1.5\" fill=\"none\" stroke=\"#00aa00\"/>")},
                {"camadas", {{{"cor", "#00aa00"}, {"operacao", "furo"}, {"ferramenta", "broca-3"}, {"material", "madeira-macia"}, {"profundidade_mm", 6.3}},
                             {{"cor", "#ff0000"}, {"operacao", "perfil"}, {"ferramenta", "fresa-3175-2c-12"}, {"material", "madeira-macia"}, {"profundidade_mm", 6.3}}}}};
    std::string g = write_gcode(plan_job(job, s, "."))[0].text;
    // Os textos esperados são os comentários logo antes de cada M0, na ordem do arquivo.
    std::vector<std::string> esperado;
    std::istringstream in(g);
    std::string l, ant;
    while (std::getline(in, l)) { if (l == "M0" && ant.rfind("; ", 0) == 0) esperado.push_back(ant.substr(2)); ant = l; }
    Rodada rd = mandar_virtual("cnc-6040-tupia-fluidnc", g);
    CONFERE(rd.r.ok);
    std::vector<std::string> visto;
    for (auto &e : rd.eventos) if (e["evento"] == "pausa") visto.push_back(e["texto"]);
    CONFERE(esperado.size() >= 2);
    CONFERE(visto == esperado);
    for (auto &e : rd.resumo["eventos"]) CONFERE(e["tipo"] != "erro");
}

TESTE("envio: placa Marlin com número de linha e soma de conferência") {
    std::string g = gcode_laser("laser-diodo-5w-marlin");
    Rodada rd = mandar_virtual("laser-diodo-5w-marlin", g);
    CONFERE(rd.r.ok);
    CONFERE(rd.r.avisos.empty());
    CONFERE(rd.resumo["eventos"].empty());
    PERTO(rd.resumo["comprimento_trabalho_mm"].get<double>(), comprimento_aceso(g), 0.2);
}

TESTE("envio: placa Marlin pede reenvio de linha com defeito") {
    // Uma linha com soma errada: a máquina pede de novo e o envio continua.
    auto s = store();
    Machine m = parse_machine(s.machine("laser-diodo-5w-marlin"));
    MaquinaVirtual mv(config_virtual(m, s.machine("laser-diodo-5w-marlin")));
    mv.respostas();
    mv.receber("N1 G1 X5 F600*99\n");
    std::string r = mv.respostas();
    CONFERE(r.find("Resend: 1") != std::string::npos);
}

TESTE("envio: máquina que não responde") {
    // Uma máquina virtual "desligada": um transporte que nunca responde.
    struct Mudo : Transporte {
        double t = 0;
        void escrever(const std::string &) override {}
        std::string ler(double e) override { t += e; return ""; }
        double agora_s() const override { return t; }
        std::string descricao() const override { return "teste"; }
    } mudo;
    auto s = store();
    Machine m = parse_machine(s.machine("laser-diodo-10w"));
    ResultadoEnvio r = enviar_gcode(mudo, "G0 X1\n", m, {});
    CONFERE(r.codigo == "sem_resposta");
}

int main() {
    for (auto &[nome, f] : registry()) {
        int before = g_fail;
        try {
            f();
        } catch (const std::exception &e) {
            ++g_fail;
            std::cerr << "  EXCEÇÃO: " << e.what() << "\n";
        }
        std::cout << (g_fail == before ? "ok     " : "FALHOU ") << nome << "\n";
    }
    std::cout << registry().size() << " testes, " << g_checks << " conferências, " << g_fail << " falha(s)\n";
    return g_fail ? 1 : 0;
}
