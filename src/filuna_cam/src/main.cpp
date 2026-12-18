// Filuna CAM - programa de linha de comando (o Filuna Slicer chama este programa separado).
// Copyright (C) 2026 Filuna 3D. Licença: AGPL-3.0.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <set>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <chrono>
#include <cstdlib>
#include <deque>
#include <memory>
#include <mutex>
#include <sstream>
#include <thread>
#ifndef _WIN32
#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <termios.h>
#include <unistd.h>
#endif

#include "conexao.hpp"
#include "envio.hpp"
#include "gcode.hpp"
#include "maquina_virtual.hpp"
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
    "  filuna-cam enviar <arquivo.gcode> --maquina <id> --conexao virtual|usb:PORTA|wifi:IP[:porta]\n"
    "             [--json] [--controle] [--destravar|--referenciar] [--conferir] [--ensaio] [--relatorio r.json]\n"
    "             [--resultado feito.svg] [--ajuste-virtual 32=0,22=1]   (resultado e ajuste: só máquina virtual)\n"
    "  filuna-cam emulador --maquina <id> --tcp PORTA|--pty [--velocidade N] [--uma-vez] [--ajuste-virtual ...]\n"
    "             [--resultado feito.svg] [--relatorio r.json]   (máquina virtual para testar outros programas)\n"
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

// ------------------------------------------------------------------ enviar
// Pedidos da tela chegam pela entrada padrão, uma palavra por linha: pausar, continuar, parar.
class ControleEntrada {
public:
    ControleEntrada()
    {
        std::thread([this] {
            std::string l;
            while (std::getline(std::cin, l)) {
                while (!l.empty() && (l.back() == '\r' || l.back() == ' ')) l.pop_back();
                std::lock_guard<std::mutex> g(m_);
                fila_.push_back(l);
            }
        }).detach();
    }
    std::string proximo()
    {
        std::lock_guard<std::mutex> g(m_);
        if (fila_.empty()) return "";
        std::string s = fila_.front();
        fila_.pop_front();
        return s;
    }

private:
    std::mutex m_;
    std::deque<std::string> fila_;
};

static void mostrar_evento(const json &e, bool como_json)
{
    if (como_json) { std::cout << e.dump() << std::endl; return; }
    std::string ev = e.value("evento", "");
    if (ev == "conectado") {
        std::cerr << "Conectado: " << e["conexao"].get<std::string>();
        if (e["maquina"].contains("versao")) std::cerr << " (" << e["maquina"]["versao"].get<std::string>() << ")";
        std::cerr << ".\n";
    } else if (ev == "progresso") {
        std::cerr << "  " << e["pct"].get<double>() << "%  " << e.value("estado", "") << "\n";
    } else if (ev == "aviso" || ev == "mensagem" || ev == "pausa") {
        std::cerr << "[" << ev << "] " << e["texto"].get<std::string>() << "\n";
    } else if (ev == "fim" || ev == "erro") {
        std::cerr << (ev == "fim" ? "" : "[erro] ") << e["mensagem"].get<std::string>() << "\n";
    }
}

static json resultado_json(const ResultadoEnvio &r)
{
    return {{"ok", r.ok}, {"codigo", r.codigo}, {"mensagem", r.mensagem}, {"linha", r.linha}, {"texto_linha", r.texto_linha},
            {"maquina", r.maquina}, {"avisos", r.avisos}, {"linhas_confirmadas", r.linhas_confirmadas},
            {"total_linhas", r.total_linhas}, {"tempo_s", std::round(r.tempo_s * 10) / 10}, {"ensaio", r.ensaio}};
}

static int cmd_enviar(const ProfileStore &store, const std::vector<std::string> &pos, std::map<std::string, std::string> &opt,
                      const std::set<std::string> &flags)
{
    if (pos.empty() || !opt.count("--maquina") || !opt.count("--conexao")) { std::cerr << kUso; return 1; }
    json perfil = store.machine(opt["--maquina"]);
    Machine m = parse_machine(perfil);
    std::string gcode = read_file(pos[0]);
    bool como_json = flags.count("--json");
    std::unique_ptr<ControleEntrada> controle;
    if (flags.count("--controle")) controle = std::make_unique<ControleEntrada>();

    OpcoesEnvio o;
    o.destravar = flags.count("--destravar");
    o.referenciar = flags.count("--referenciar");
    o.so_conferir = flags.count("--conferir");
    o.ensaio = flags.count("--ensaio");
    o.avisar = [&](const json &e) { mostrar_evento(e, como_json); };
    if (controle) o.comando = [&] { return controle->proximo(); };

    std::string alvo = opt["--conexao"];
    std::unique_ptr<MaquinaVirtual> virt;
    std::unique_ptr<Transporte> t;
    int baud = 115200, porta = 23;
    if (perfil.contains("conexao")) {
        baud = perfil["conexao"].value("baud", 115200);
        porta = perfil["conexao"].value("porta_tcp", 23);
    }
    if (alvo == "virtual") {
        ConfigVirtual c = config_virtual(m, perfil);
        if (opt.count("--ajuste-virtual")) aplicar_ajustes_virtuais(c, opt["--ajuste-virtual"]);
        virt = std::make_unique<MaquinaVirtual>(c);
        t = conexao_virtual(*virt, baud);
        if (!controle) o.continuar_pausa_sozinho = true;
    } else {
        t = abrir_conexao(alvo, baud, porta);
    }
    ResultadoEnvio r = enviar_gcode(*t, gcode, m, o);
    json rel = resultado_json(r);
    if (virt) {
        rel["maquina_virtual"] = resumo_virtual(*virt);
        if (opt.count("--resultado")) write_file(opt["--resultado"], virt->svg_feito(fs::path(pos[0]).stem().string()));
        if (!como_json)
            for (auto &e : virt->eventos())
                if (e.tipo == "erro" || e.tipo == "alarme") std::cerr << "[máquina virtual] " << e.texto << "\n";
    }
    if (opt.count("--relatorio")) write_file(opt["--relatorio"], rel.dump(2) + "\n");
    if (como_json) std::cout << json{{"evento", "resultado"}, {"resultado", rel}}.dump() << std::endl;
    int rc = r.ok ? 0 : 2;
    if (controle) {
        // A leitura dos comandos fica parada esperando a próxima linha do programa que nos chamou. Na saída normal o
        // sistema esperaria essa linha para fechar a entrada; então terminamos direto, com tudo já gravado.
        std::cout.flush();
        std::cerr.flush();
        std::_Exit(rc);
    }
    return rc;
}

// ------------------------------------------------------------------ emulador
#ifndef _WIN32
static double agora_real()
{
    using namespace std::chrono;
    return duration<double>(steady_clock::now().time_since_epoch()).count();
}

static int cmd_emulador(const ProfileStore &store, std::map<std::string, std::string> &opt, const std::set<std::string> &flags)
{
    if (!opt.count("--maquina") || (!opt.count("--tcp") && !flags.count("--pty"))) { std::cerr << kUso; return 1; }
    json perfil = store.machine(opt["--maquina"]);
    Machine m = parse_machine(perfil);
    ConfigVirtual cfg = config_virtual(m, perfil);
    if (opt.count("--ajuste-virtual")) aplicar_ajustes_virtuais(cfg, opt["--ajuste-virtual"]);
    double vel = opt.count("--velocidade") ? std::stod(opt["--velocidade"]) : 1.0;
    bool uma_vez = flags.count("--uma-vez");
    std::unique_ptr<MaquinaVirtual> mv;
    std::string titulo = m.nome.empty() ? m.id : m.nome;

    auto terminar = [&]() {
        if (!mv) return;
        json r = resumo_virtual(*mv);
        if (opt.count("--relatorio")) write_file(opt["--relatorio"], r.dump(2) + "\n");
        if (opt.count("--resultado")) write_file(opt["--resultado"], mv->svg_feito(titulo));
        std::cout << r.dump() << std::endl;
    };
    // Laço comum: lê do cliente, avança o relógio e devolve as respostas.
    // `ler` devolve -1 quando o cliente foi embora.
    auto atender = [&](const std::function<int(char *, int, int)> &ler, const std::function<void(const std::string &)> &mandar) {
        double antes = agora_real();
        char buf[4096];
        for (;;) {
            int n = ler(buf, sizeof buf, 2);
            if (n < 0) return;
            if (n > 0) mv->receber(std::string(buf, size_t(n)));
            double agora = agora_real();
            mv->avancar((agora - antes) * vel);
            antes = agora;
            std::string out = mv->respostas();
            if (!out.empty()) mandar(out);
        }
    };

    if (flags.count("--pty")) {
        int mfd = posix_openpt(O_RDWR | O_NOCTTY | O_NONBLOCK);
        if (mfd < 0 || grantpt(mfd) != 0 || unlockpt(mfd) != 0) throw CamError("emulador", "Não consegui criar a porta virtual.");
        termios t{};
        tcgetattr(mfd, &t);
        cfmakeraw(&t);
        tcsetattr(mfd, TCSANOW, &t);
        std::cout << "Máquina virtual (" << cfg.dialeto << ") pronta na porta " << ptsname(mfd) << std::endl;
        // Como uma placa com Arduino: reinicia quando o programa abre a porta.
        for (;;) {
            // Espera alguém abrir a porta (enquanto ninguém abre, o lado de cá vê "desligado").
            for (;;) {
                pollfd p{mfd, POLLIN, 0};
                poll(&p, 1, 20);
                if (!(p.revents & POLLHUP)) break;
            }
            mv = std::make_unique<MaquinaVirtual>(cfg);
            {
                // A placa leva cerca de 1,5 s para reiniciar; o que chega nesse tempo se perde.
                std::string boas = mv->respostas();
                std::this_thread::sleep_for(std::chrono::milliseconds(1500));
                char lixo[512];
                while (::read(mfd, lixo, sizeof lixo) > 0) {}
                if (::write(mfd, boas.data(), boas.size()) < 0) {}
            }
            atender(
                [&](char *b, int n, int ms) {
                    pollfd p{mfd, POLLIN, 0};
                    poll(&p, 1, ms);
                    if (p.revents & POLLHUP) return -1;
                    if (p.revents & POLLIN) { int r = int(::read(mfd, b, size_t(n))); return r < 0 ? 0 : r; }
                    return 0;
                },
                [&](const std::string &s) { if (::write(mfd, s.data(), s.size()) < 0) {} });
            if (uma_vez) break;
        }
        terminar();
        ::close(mfd);
        return 0;
    }

    int porta = std::stoi(opt["--tcp"]);
    int srv = socket(AF_INET, SOCK_STREAM, 0);
    int um = 1;
    setsockopt(srv, SOL_SOCKET, SO_REUSEADDR, &um, sizeof um);
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_port = htons(uint16_t(porta));
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK); // só neste computador
    if (bind(srv, (sockaddr *)&a, sizeof a) != 0 || listen(srv, 1) != 0)
        throw CamError("emulador", "Não consegui abrir a porta " + std::to_string(porta) + " (já em uso?).");
    std::cout << "Máquina virtual (" << cfg.dialeto << ") pronta em 127.0.0.1:" << porta << std::endl;
    mv = std::make_unique<MaquinaVirtual>(cfg);
    mv->respostas(); // como uma placa Wi-Fi já ligada: as boas-vindas saíram antes de alguém conectar
    for (;;) {
        int c = accept(srv, nullptr, nullptr);
        if (c < 0) continue;
        atender(
            [&](char *b, int n, int ms) {
                pollfd p{c, POLLIN, 0};
                poll(&p, 1, ms);
                if (p.revents & (POLLHUP | POLLERR)) return -1;
                if (p.revents & POLLIN) { int r = int(::recv(c, b, size_t(n), 0)); return r <= 0 ? -1 : r; }
                return 0;
            },
            [&](const std::string &s) { if (::send(c, s.data(), s.size(), MSG_NOSIGNAL) < 0) {} });
        ::close(c);
        if (uma_vez) break;
    }
    terminar();
    ::close(srv);
    return 0;
}
#else
static int cmd_emulador(const ProfileStore &, std::map<std::string, std::string> &, const std::set<std::string> &)
{
    std::cerr << "O emulador com porta ainda não existe no Windows. Use --conexao virtual no comando enviar.\n";
    return 1;
}
#endif

int main(int argc, char **argv) {
    if (argc < 2) { std::cerr << kUso; return 1; }
    std::string cmd = argv[1];
    std::vector<std::string> pos;
    std::map<std::string, std::string> opt;
    std::set<std::string> flags;
    for (int i = 2; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "--forcar" || a == "--separar-ferramentas" || a == "--json" || a == "--controle" || a == "--destravar" ||
            a == "--referenciar" || a == "--conferir" || a == "--ensaio" || a == "--uma-vez" || a == "--pty")
            flags.insert(a);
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
        if (cmd == "enviar") return cmd_enviar(store, pos, opt, flags);
        if (cmd == "emulador") return cmd_emulador(store, opt, flags);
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
