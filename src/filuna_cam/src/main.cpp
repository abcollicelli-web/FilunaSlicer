// Filuna CAM - programa de linha de comando (o Filuna Slicer chama este programa separado).
// Copyright (C) 2026 Filuna 3D. Licença: AGPL-3.0.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <set>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>

#include "gcode.hpp"
#include "material_test.hpp"
#include "planner.hpp"
#include "preview.hpp"

using namespace filuna::cam;
namespace fs = std::filesystem;

static const char *kUso =
    "Filuna CAM - laser e CNC do Filuna\n"
    "\n"
    "Uso:\n"
    "  filuna-cam gerar <trabalho.json> -o <saida.gcode> [--previa p.svg] [--relatorio r.json]\n"
    "             [--perfis pasta] [--separar-ferramentas] [--forcar]\n"
    "  filuna-cam teste-material --maquina <id> -o <saida> [--acao gravar|corte]\n"
    "             [--potencia 20-100] [--velocidade 600-3000] [--grade 5x5] [--perfis pasta]\n"
    "  filuna-cam validar-perfis [--perfis pasta]\n"
    "  filuna-cam listar maquinas|materiais|ferramentas [--perfis pasta]\n"
    "\n"
    "Saída 0 = tudo certo; 2 = o trabalho tem erro (veja o relatório); 1 = não deu para ler.\n";

static std::string read_file(const std::string &p) {
    std::ifstream f(p, std::ios::binary);
    if (!f) throw CamError("arquivo", "Não consegui abrir o arquivo " + p + ".");
    std::ostringstream o;
    o << f.rdbuf();
    return o.str();
}

static void write_file(const std::string &p, const std::string &s) {
    std::ofstream f(p, std::ios::binary);
    if (!f) throw CamError("arquivo", "Não consegui salvar o arquivo " + p + ".");
    f << s;
}

static std::string default_profiles(const char *argv0) {
    // Perto do programa (instalado) ou na pasta do código (compilado aqui).
    std::vector<fs::path> c;
    std::error_code ec;
    fs::path exe = fs::canonical(fs::path(argv0), ec);
    if (!ec) {
        c.push_back(exe.parent_path() / "profiles");
        c.push_back(exe.parent_path() / ".." / "profiles");
        c.push_back(exe.parent_path() / ".." / ".." / "profiles");
    }
    c.push_back("profiles");
    for (auto &p : c)
        if (fs::exists(p / "maquinas")) return p.string();
    return "profiles";
}

static const char *level_name(Level l) {
    return l == Level::Erro ? "erro" : l == Level::Aviso ? "aviso" : "info";
}

static json report(const Plan &plan, const std::vector<GcodeFile> &files) {
    json r;
    r["programa"] = "Filuna CAM";
    r["maquina"] = plan.machine.id;
    r["tipo"] = plan.tp.cnc ? "cnc" : "laser";
    r["mensagens"] = json::array();
    for (auto &m : plan.tp.messages) r["mensagens"].push_back({{"nivel", level_name(m.level)}, {"codigo", m.code}, {"texto", m.text}});
    r["camadas"] = json::array();
    for (auto &L : plan.tp.layers) {
        json j{{"nome", L.nome}, {"cor", L.cor}, {"operacao", L.operacao}, {"passadas", L.passes}};
        if (plan.tp.cnc) { j["avanco_mm_min"] = std::round(L.feed_mm_min); j["rpm"] = std::round(L.rpm); j["ferramenta"] = L.ferramenta; }
        else { j["velocidade_mm_min"] = std::round(L.feed_mm_min); j["potencia_pct"] = std::round(L.power_pct * 10) / 10; }
        r["camadas"].push_back(j);
    }
    double total = 0;
    r["arquivos"] = json::array();
    BBox b;
    for (auto &f : files) {
        Estimate e = estimate(f.moves, plan.machine);
        total += e.total_s;
        r["arquivos"].push_back({{"nome", f.nome}, {"tempo_s", std::round(e.total_s)}, {"tempo", format_duration(e.total_s)},
                                 {"trabalhando_s", std::round(e.trabalhando_s)}, {"deslocando_s", std::round(e.deslocando_s)},
                                 {"distancia_trabalho_mm", std::round(e.dist_trabalho_mm)},
                                 {"distancia_deslocamento_mm", std::round(e.dist_desloc_mm)}, {"linhas", std::count(f.text.begin(), f.text.end(), '\n')}});
    }
    for (auto &c : plan.tp.cuts) b.add(c.path);
    r["tempo_total_s"] = std::round(total);
    r["tempo_total"] = format_duration(total);
    if (b.valid()) r["limites_mm"] = {{"x_min", b.minx}, {"y_min", b.miny}, {"x_max", b.maxx}, {"y_max", b.maxy}};
    r["ferramentas"] = json::array();
    for (auto &t : plan.tp.tools) r["ferramentas"].push_back({{"id", t.id}, {"nome", t.nome}, {"diametro_mm", t.diametro_mm}, {"rpm", std::round(t.rpm)}});
    r["tem_erro"] = plan.tp.has_errors();
    return r;
}

static int print_messages(const Toolpath &tp) {
    for (auto &m : tp.messages) std::cerr << "[" << level_name(m.level) << "] " << m.text << "\n";
    return 0;
}

static std::string out_name(const std::string &base, const std::string &suffix) {
    if (suffix.empty()) return base;
    fs::path p(base);
    return (p.parent_path() / (p.stem().string() + "-" + suffix + p.extension().string())).string();
}

static int run_job(const json &job, const std::string &base_dir, const ProfileStore &store, const std::string &out,
                   const std::string &prev, const std::string &rep, bool separar, bool forcar, const std::string &titulo) {
    Plan plan = plan_job(job, store, base_dir);
    GcodeOptions go;
    go.titulo = titulo;
    go.separar_por_ferramenta = separar || job.value("separar_ferramentas", false);
    auto files = write_gcode(plan, go);
    json r = report(plan, files);
    print_messages(plan.tp);
    if (!rep.empty()) write_file(rep, r.dump(2) + "\n");
    if (!prev.empty()) {
        PreviewOptions po;
        po.titulo = titulo;
        write_file(prev, preview_svg(plan, files, po));
    }
    if (plan.tp.has_errors() && !forcar) {
        std::cerr << "Não gerei o G-code porque o trabalho tem erro. Corrija ou use --forcar.\n";
        return 2;
    }
    for (auto &f : files) write_file(out_name(out, f.nome), f.text);
    std::cerr << "Pronto: " << files.size() << " arquivo(s), tempo estimado " << r["tempo_total"].get<std::string>() << ".\n";
    return 0;
}

static bool parse_range(const std::string &s, double &a, double &b) {
    auto d = s.find('-');
    if (d == std::string::npos) return false;
    a = std::stod(s.substr(0, d));
    b = std::stod(s.substr(d + 1));
    return true;
}

int main(int argc, char **argv) {
    if (argc < 2) { std::cerr << kUso; return 1; }
    std::string cmd = argv[1];
    std::vector<std::string> pos;
    std::map<std::string, std::string> opt;
    std::set<std::string> flags;
    for (int i = 2; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "--forcar" || a == "--separar-ferramentas") flags.insert(a);
        else if (a.rfind("--", 0) == 0 || a == "-o") {
            if (i + 1 >= argc) { std::cerr << "Falta o valor de " << a << "\n"; return 1; }
            opt[a] = argv[++i];
        } else pos.push_back(a);
    }
    try {
        ProfileStore store;
        store.load_dir(opt.count("--perfis") ? opt["--perfis"] : default_profiles(argv[0]));
        if (cmd == "gerar") {
            if (pos.empty() || !opt.count("-o")) { std::cerr << kUso; return 1; }
            json job = json::parse(read_file(pos[0]));
            std::string base = fs::absolute(pos[0]).parent_path().string();
            return run_job(job, base, store, opt["-o"], opt["--previa"], opt["--relatorio"], flags.count("--separar-ferramentas"),
                           flags.count("--forcar"), job.value("titulo", fs::path(pos[0]).stem().string()));
        }
        if (cmd == "teste-material") {
            if (!opt.count("--maquina") || !opt.count("-o")) { std::cerr << kUso; return 1; }
            Machine m = parse_machine(store.machine(opt["--maquina"]));
            if (m.kind != MachineKind::Laser) throw CamError("so_laser", "A grade de teste é para laser.");
            MaterialTest t;
            if (opt.count("--acao")) t.acao = opt["--acao"];
            if (opt.count("--potencia")) parse_range(opt["--potencia"], t.pot_min, t.pot_max);
            if (opt.count("--velocidade")) parse_range(opt["--velocidade"], t.vel_min, t.vel_max);
            if (opt.count("--grade")) std::sscanf(opt["--grade"].c_str(), "%dx%d", &t.colunas, &t.linhas);
            MaterialTestJob tj = make_material_test(m, t);
            fs::path out(opt["-o"]);
            fs::path svgp = out.parent_path() / (out.stem().string() + "-desenho.svg");
            write_file(svgp.string(), tj.svg);
            tj.job["desenho"] = svgp.filename().string();
            write_file((out.parent_path() / (out.stem().string() + "-trabalho.json")).string(), tj.job.dump(2) + "\n");
            return run_job(tj.job, fs::absolute(out).parent_path().string(), store, out.string(),
                           opt.count("--previa") ? opt["--previa"] : "", opt.count("--relatorio") ? opt["--relatorio"] : "", false,
                           false, "Teste de material");
        }
        if (cmd == "validar-perfis") {
            auto probs = store.validate();
            for (auto &p : probs) std::cout << p << "\n";
            std::cout << (probs.empty() ? "Todos os perfis estão certos.\n" : "") ;
            return probs.empty() ? 0 : 2;
        }
        if (cmd == "listar") {
            std::string kind = pos.empty() ? "maquinas" : pos[0];
            for (auto &id : store.ids(kind)) {
                json j = kind == "maquinas" ? store.machine(id) : kind == "materiais" ? store.material(id) : store.tool(id);
                std::cout << id << "\t" << j.value("nome", id) << "\n";
            }
            return 0;
        }
        std::cerr << kUso;
        return 1;
    } catch (const CamError &e) {
        std::cerr << "[erro] " << e.what() << "\n";
        return 1;
    } catch (const std::exception &e) {
        std::cerr << "[erro] Algo deu errado: " << e.what() << "\n";
        return 1;
    }
}
