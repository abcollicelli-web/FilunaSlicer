// Filuna / Orca C++17. AGPL-3.0-or-later.
// Read-only OEM travel geometry preflight. Never modifies G-code.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <cstdio>
#include <fstream>
#include <functional>
#include <limits>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

namespace Slic3r { namespace Filuna { namespace Safety {

struct Risk {
    size_t line = 0;
    int layer = -1;
    std::array<double, 3> xyz {{0, 0, 0}};
    double printed_z = 0;
    const char* reason = "TRAVEL_CROSSES_PRINTED_GEOMETRY";
};

struct Report {
    enum class Decision { Pass, Warn, Block, Review };
    Decision decision = Decision::Review;
    std::vector<Risk> collisions;
    std::vector<Risk> warnings;
    size_t object_extrusions = 0;
    size_t tower_extrusions = 0;
    size_t checked_travels = 0;
    std::string explanation;
};

// Filuna 2.5.120 (etapa "Trava", FILUNA/MOTOR-ORCA-SEGUNDO-PLANO.md secao 14): qual regra de colisao usar.
//   Antiga = a regra ate a 2.5.119, sem mudar nada (so confere 20 linhas depois de T<n>, a cauda final e a purga final;
//            colisao = bico ate `clearance` ACIMA do topo impresso).
//   Nova   = regra A-D: depois de T<n> X/Y ficam desconhecidos (A); confere todo deslocamento depois da primeira
//            extrusao da peca e a descida so em Z (B); colisao = bico ABAIXO do topo impresso mais de `abaixo_do_topo`,
//            em todos os pontos do caminho (C); chegada vinda de posicao desconhecida confere o ponto de chegada (D).
// Quem escolhe e a chave "filuna_u1_regra" do servidor (FilunaChaves::u1_regra_nova; padrao: Nova).
enum class Regra { Antiga, Nova };

struct Policy {
    std::array<double, 3> max_xyz {{270, 270, 270}};
    double pitch = 0.5;
    double clearance = 0.2;      // so na regra Antiga
    bool bounds_known = true;
    Regra regra = Regra::Nova;
    double abaixo_do_topo = 0.05; // so na regra Nova: quanto abaixo do topo ja impresso conta como batida
};

inline std::string lower(std::string value)
{
    std::transform(value.begin(), value.end(), value.begin(),
                   [](unsigned char c) { return char(std::tolower(c)); });
    return value;
}

inline bool has(const std::string& value, const char* part)
{
    return value.find(part) != std::string::npos;
}

inline std::unordered_map<char, double> words(const std::string& code)
{
    std::unordered_map<char, double> out;
    for (size_t i = 0; i < code.size(); ++i) {
        const char axis = char(std::toupper(static_cast<unsigned char>(code[i])));
        if (axis != 'X' && axis != 'Y' && axis != 'Z' &&
            axis != 'E' && axis != 'I' && axis != 'J' && axis != 'R')
            continue;
        const char* start = code.c_str() + i + 1;
        while (*start == ' ' || *start == '\t')
            ++start;
        char* end = nullptr;
        const double value = std::strtod(start, &end);
        if (end > start && std::isfinite(value)) {
            out[axis] = value;
            i = size_t(end - code.c_str() - 1);
        }
    }
    return out;
}

inline int64_t cell_key(int32_t x, int32_t y)
{
    return int64_t((uint64_t(uint32_t(x)) << 32) | uint32_t(y));
}

struct Deposit {
    double z = 0;
    size_t line = 0;
};

inline Report inspect(const std::string& gcode, const Policy& policy = {})
{
    Report report;
    if (gcode.empty() || gcode.size() > 50u * 1024u * 1024u) {
        report.explanation = "GCODE_EMPTY_OR_TOO_LARGE";
        return report;
    }
    if (!(policy.pitch >= 0.1 && policy.pitch <= 2.0 &&
          policy.clearance >= 0 && policy.clearance <= 3.0 &&
          policy.abaixo_do_topo >= 0 && policy.abaixo_do_topo <= 1.0)) {
        report.explanation = "INVALID_POLICY";
        return report;
    }

    std::vector<std::string> lines;
    {
        std::istringstream reader(gcode);
        std::string line;
        while (std::getline(reader, line))
            lines.emplace_back(std::move(line));
    }
    size_t final_object_close = 0;
    for (size_t i = 0; i < lines.size(); ++i) {
        const auto sep = lines[i].find(';');
        if (sep != std::string::npos &&
            (has(lower(lines[i].substr(sep + 1)), "stop printing object") ||
             has(lower(lines[i].substr(sep + 1)), "exclude_object_end")))
            final_object_close = i + 1;
    }

    std::unordered_map<int64_t, Deposit> occupancy;
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const bool nova = policy.regra == Regra::Nova;
    std::array<double, 3> pos {{nan, nan, nan}};
    double epos = 0;
    bool relative_xyz = false, relative_e = false;
    bool prior_object = false;
    bool final_tail = false, in_wipe = false, tower = false;
    size_t recent_tool = 0, final_marker = 0, spiral_marker = 0;
    int layer = -1;

    auto walk = [&](const std::array<double,3>& a,
                    const std::array<double,3>& b,
                    const std::unordered_map<char,double>& args,
                    bool clockwise, bool arc) {
        std::vector<std::array<double,3>> points;
        const double dx = b[0] - a[0], dy = b[1] - a[1];
        // Arc centre: I/J (offset from the start) or R (radius, the same rule as Marlin/Klipper:
        // negative R = the long way round; a radius shorter than half the chord snaps to the midpoint).
        bool centre = false;
        double cx = 0, cy = 0;
        if (arc && (args.count('I') || args.count('J'))) {
            cx = a[0] + (args.count('I') ? args.at('I') : 0);
            cy = a[1] + (args.count('J') ? args.at('J') : 0);
            centre = true;
        } else if (arc && args.count('R') && std::hypot(dx, dy) > 1e-9) {
            const double rr = args.at('R');
            const double hx = dx / 2, hy = dy / 2;
            const double len = std::hypot(hx, hy);
            const double h2 = (std::abs(rr) - len) * (std::abs(rr) + len);
            const double h = h2 > 0 ? std::sqrt(h2) : 0.0;
            const double e = (clockwise != (rr < 0)) ? -1.0 : 1.0;
            cx = a[0] + hx + (-hy / len) * e * h;
            cy = a[1] + hy + (hx / len) * e * h;
            centre = std::isfinite(cx) && std::isfinite(cy);
        }
        const double r = centre ? std::hypot(a[0] - cx, a[1] - cy) : 0.0;
        // A zero-radius "arc" (for example a spiral Z-lift written as I0 J0) moves like a straight line.
        if (centre && (r < 0.0001 || !std::isfinite(r)))
            arc = false;
        if (arc && centre) {
            const double start = std::atan2(a[1] - cy, a[0] - cx);
            const double end = std::atan2(b[1] - cy, b[0] - cx);
            const double twopi = 6.2831853071795864769;
            double delta = std::fmod(end - start + twopi, twopi);
            if (clockwise)
                delta = -std::fmod(start - end + twopi, twopi);
            if (std::abs(delta) < 1e-8)
                delta = clockwise ? -twopi : twopi;
            const size_t n = std::min(size_t(20000),
                std::max(size_t(4), size_t(std::ceil(std::abs(delta)*r/policy.pitch))));
            points.reserve(n + 1);
            for (size_t j = 0; j <= n; ++j) {
                const double t = double(j) / n;
                const double theta = start + delta * t;
                points.push_back({{cx + r*std::cos(theta),
                                   cy + r*std::sin(theta),
                                   a[2] + (b[2] - a[2])*t}});
            }
            return points;
        }
        if (arc)
            return points;
        const size_t n = std::min(size_t(20000),
            std::max(size_t(1), size_t(std::ceil(std::hypot(dx,dy)/policy.pitch))));
        points.reserve(n + 1);
        for (size_t j = 0; j <= n; ++j) {
            const double t = double(j) / n;
            points.push_back({{a[0] + dx*t, a[1] + dy*t,
                               a[2] + (b[2] - a[2])*t}});
        }
        return points;
    };

    for (size_t k = 0; k < lines.size(); ++k) {
        const size_t line_no = k + 1;
        const auto sep = lines[k].find(';');
        const std::string comment = sep == std::string::npos ?
            "" : lower(lines[k].substr(sep + 1));
        const std::string code = lines[k].substr(0, sep);
        if (has(comment, "type:prime tower") || has(comment, "type:wipe tower"))
            tower = true;
        else if ((has(comment, "type:") && !has(comment, "prime tower") &&
                  !has(comment, "wipe tower")) || has(comment, "exclude_object_start"))
            tower = false;
        if (has(comment, "wipe_start")) in_wipe = true;
        if (has(comment, "wipe_end")) in_wipe = false;
        if (line_no == final_object_close) final_tail = true;
        if (has(comment, "final_purge") || has(comment, "final purge") ||
            has(comment, "final wipe"))
            final_marker = line_no;
        if (has(comment, "spiral") && (has(comment, "hop") || has(comment,"lift")))
            spiral_marker = line_no;
        // Only the exact Orca LAYER_CHANGE marker advances the layer.
        // BEFORE_LAYER_CHANGE and AFTER_LAYER_CHANGE are not new layers.
        const auto first_text = comment.find_first_not_of(" \t");
        if (first_text != std::string::npos &&
            comment.compare(first_text, 12, "layer_change") == 0)
            ++layer;
        const auto layerpos = comment.find("layer:");
        if (layerpos != std::string::npos) {
            char* last = nullptr;
            const char* start = comment.c_str() + layerpos + 6;
            const long parsed = std::strtol(start, &last, 10);
            if (last > start && parsed >= 0 && parsed < 1000000)
                layer = int(parsed);
        }

        std::istringstream cs(code);
        std::string op;
        cs >> op;
        op = lower(op);
        if (op.empty()) continue;
        if (op == "g90") { relative_xyz = false; continue; }
        if (op == "g91") { relative_xyz = true; continue; }
        if (op == "m82") { relative_e = false; continue; }
        if (op == "m83") { relative_e = true; continue; }
        if (op[0] == 't' && op.size() > 1 &&
            std::all_of(op.begin()+1, op.end(), [](unsigned char c){return std::isdigit(c);})) {
            if (prior_object) recent_tool = line_no;
            // Regra nova (A): a cabeca vai buscar a ferramenta no suporte; o caminho nao esta no G-code.
            if (nova) { pos[0] = nan; pos[1] = nan; }
            continue;
        }
        const auto args = words(code);
        if (op == "g28") {
            // A relative move before a trustworthy coordinate anchor is unknown.
            bool any = false;
            for (size_t i = 0; i < 3; ++i) {
                const char axis = "XYZ"[i];
                if (args.count(axis)) { pos[i] = nan; any = true; }
            }
            if (!any) pos = {{nan, nan, nan}};
            continue;
        }
        if (op == "g92") {
            for (size_t i = 0; i < 3; ++i)
                if (args.count("XYZ"[i])) pos[i] = args.at("XYZ"[i]);
            if (args.count('E')) epos = args.at('E');
            continue;
        }
        if (op != "g0" && op != "g1" && op != "g2" && op != "g3")
            continue;
        const std::array<double,3> old = pos;
        for (size_t i = 0; i < 3; ++i) {
            const char axis = "XYZ"[i];
            if (args.count(axis))
                pos[i] = relative_xyz ?
                    (std::isfinite(pos[i]) ? pos[i] + args.at(axis) : nan) :
                    args.at(axis);
        }
        double delta_e = 0;
        if (args.count('E')) {
            const double value = args.at('E');
            const double next = relative_e ? epos + value : value;
            delta_e = next - epos;
            epos = next;
        }
        if (!std::all_of(pos.begin(),pos.end(),[](double v){return std::isfinite(v);}))
            continue;
        if (!std::all_of(old.begin(),old.end(),[](double v){return std::isfinite(v);})) {
            // Regra nova (D): chegada vinda de posicao desconhecida (depois de T<n>): o caminho nao e conhecido, entao
            // confere so o ponto de chegada.
            if (nova && prior_object && delta_e <= 1e-5) {
                ++report.checked_travels;
                const auto it = occupancy.find(cell_key(int32_t(std::floor(pos[0]/policy.pitch)),
                                                        int32_t(std::floor(pos[1]/policy.pitch))));
                if (it != occupancy.end() && it->second.line + 3 < line_no &&
                    pos[2] < it->second.z - policy.abaixo_do_topo && report.collisions.size() < 32) {
                    Risk event;
                    event.line = line_no; event.layer = layer; event.xyz = pos;
                    event.printed_z = it->second.z;
                    report.collisions.emplace_back(event);
                }
            }
            continue;
        }
        const bool arc = op == "g2" || op == "g3";
        const auto points = walk(old,pos,args,op == "g2",arc);
        if (points.empty()) {
            if (arc) { report.explanation = "UNRESOLVED_GCODE_ARC"; }
            continue;
        }
        const bool spiral = ((spiral_marker != 0) && line_no >= spiral_marker &&
                             (line_no - spiral_marker <= 12)) ||
                            (arc && pos[2] > old[2] + 1e-5);
        if (policy.bounds_known) {
            for (const auto& q : points) {
                bool out = false;
                for (size_t i = 0; i < 3; ++i)
                    if (q[i] < -0.001 || q[i] > policy.max_xyz[i] + 0.001)
                        out = true;
                if (out) {
                    if (report.warnings.size() < 32) {
                        Risk event;
                        event.line = line_no; event.layer = layer; event.xyz = q;
                        event.reason = spiral ? "AUTO_SPIRAL_OUT_OF_VOLUME" : "TRAVEL_OUT_OF_PRINT_VOLUME";
                        report.warnings.emplace_back(event);
                    }
                    break;
                }
            }
        }
        const double xy = std::hypot(pos[0]-old[0], pos[1]-old[1]);
        // Regra nova (B): a descida so em Z tambem e conferida (no ponto final).
        const bool desce_so_z = nova && xy < 1e-4 && pos[2] < old[2] - 1e-5 && delta_e <= 1e-5;
        if (xy < 1e-4 && !desce_so_z) continue;
        if (delta_e > 1e-5) {
            prior_object = true;
            if (tower) { ++report.tower_extrusions; continue; }
            ++report.object_extrusions;
            for (const auto& q : points) {
                const int32_t x = int32_t(std::floor(q[0]/policy.pitch));
                const int32_t y = int32_t(std::floor(q[1]/policy.pitch));
                const int32_t xp = int32_t(std::floor((q[0]+policy.pitch/2)/policy.pitch));
                const int32_t xm = int32_t(std::floor((q[0]-policy.pitch/2)/policy.pitch));
                const int32_t yp = int32_t(std::floor((q[1]+policy.pitch/2)/policy.pitch));
                const int32_t ym = int32_t(std::floor((q[1]-policy.pitch/2)/policy.pitch));
                const std::array<int64_t,5> keys {{
                    cell_key(x,y),cell_key(xp,y),cell_key(xm,y),
                    cell_key(x,yp),cell_key(x,ym)
                }};
                for (auto key : keys) {
                    auto it = occupancy.find(key);
                    if (it == occupancy.end() || it->second.z <= q[2])
                        occupancy[key] = Deposit{q[2],line_no};
                }
            }
            continue;
        }
        const bool critical = final_tail || (final_marker && line_no >= final_marker &&
                    line_no - final_marker <= 25) ||
                    (recent_tool && line_no >= recent_tool && line_no - recent_tool <= 20);
        // Regra nova (B): todo deslocamento depois da primeira extrusao da peca, nao so os trechos criticos.
        if ((!nova && !critical) || !prior_object || (in_wipe && delta_e < 0 && xy <= 5))
            continue;
        ++report.checked_travels;
        // Antiga: pontos internos, sem as pontas de 4 %. Nova (C): todos os pontos depois do inicio (descida so em Z:
        // o ponto final).
        const size_t primeiro = desce_so_z ? points.size() - 1 : 1;
        const size_t fim      = nova ? points.size() : points.size() - 1;
        for (size_t j = primeiro; j < fim; ++j) {
            if (!nova) {
                const double fraction = double(j) / double(points.size()-1);
                if (fraction < 0.04 || fraction > 0.96) continue;
            }
            const auto& q = points[j];
            const int32_t ix = int32_t(std::floor(q[0]/policy.pitch));
            const int32_t iy = int32_t(std::floor(q[1]/policy.pitch));
            const auto it = occupancy.find(cell_key(ix,iy));
            // Antiga: ate `clearance` acima do topo. Nova (C): abaixo do topo ja impresso.
            const bool bate = it != occupancy.end() && (nova ? q[2] < it->second.z - policy.abaixo_do_topo :
                                                               q[2] <= it->second.z + policy.clearance);
            if (bate && it->second.line + 3 < line_no) {
                if (report.collisions.size() < 32) {
                    Risk event;
                    event.line = line_no; event.layer = layer; event.xyz = q;
                    event.printed_z = it->second.z;
                    report.collisions.emplace_back(event);
                }
                break;
            }
        }
    }
    if (!report.collisions.empty()) {
        report.decision = Report::Decision::Block;
        report.explanation = "GCODE_TRAVEL_CROSSES_ALREADY_PRINTED_PART";
    } else if (!report.warnings.empty()) {
        report.decision = Report::Decision::Warn;
        report.explanation = "GCODE_MOTION_OUTSIDE_DECLARED_PRINT_VOLUME";
    } else if (!report.explanation.empty() || report.object_extrusions == 0) {
        report.decision = Report::Decision::Review;
        if (report.explanation.empty()) report.explanation = "NO_PRINTED_OBJECT_GEOMETRY";
    } else {
        report.decision = Report::Decision::Pass;
        report.explanation = "NO_DETECTED_RISK_WITHIN_SCOPED_ANALYSIS";
    }
    return report;
}

inline Report inspect_file(const std::string& path, const Policy& policy = {})
{
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        Report missing;
        missing.explanation = "GCODE_FILE_NOT_READABLE";
        return missing;
    }
    std::ostringstream text;
    text << in.rdbuf();
    if (!in.good() && !in.eof()) {
        Report invalid;
        invalid.explanation = "GCODE_FILE_READ_ERROR";
        return invalid;
    }
    return inspect(text.str(),policy);
}

// ---------------------------------------------------------------------------------------------------------------
// Filuna 2.5.120 (etapa "Trava", FILUNA/MOTOR-ORCA-SEGUNDO-PLANO.md secao 14): conferencia UNICA antes de mandar um
// G-code para a Snapmaker U1, usada pelo Imprimir (Utils/PrintHost.cpp) e pela Farm (GUI/FilunaImpressao.cpp).
// Nunca altera o G-code. `texto` e para o cliente (portugues simples, sem codigo); `codigo` so vai para o registro.

// Como ler o arquivo. Vazio = std::ifstream (laboratorio/teste). O programa passa leitor_do_programa() (caminho UTF-8 no
// Windows e o G-code da placa de dentro de um 3MF). `codigo` recebe o motivo quando devolve false.
struct Leitor {
    std::function<bool(const std::string& caminho, std::string& conteudo, std::string& codigo)> arquivo;
    std::function<bool(const std::string& caminho_3mf, int placa, std::string& gcode, std::string& codigo)> placa_3mf;
};

// Definido em Utils/PrintHost.cpp (usa o zip da libslic3r). So o programa chama; o teste usa o seu proprio Leitor.
Leitor leitor_do_programa();

struct Conferencia {
    Report::Decision decisao = Report::Decision::Pass;
    bool             conferido = false; // a trava rodou (modelo U1 e conferencia ligada)
    Regra            regra = Regra::Nova;
    std::string      texto;  // para o cliente; vazio quando libera
    std::string      codigo; // para o registro/suporte
    Report           relatorio;
    bool liberado() const { return decisao == Report::Decision::Pass; }
};

inline bool eh_u1(std::string modelo)
{
    const auto a = modelo.find_first_not_of(" \t\r\n");
    const auto b = modelo.find_last_not_of(" \t\r\n");
    modelo = a == std::string::npos ? std::string() : modelo.substr(a, b - a + 1);
    return lower(modelo) == "snapmaker u1";
}

// 0.5 -> "0,50" (numero como o cliente le)
inline std::string numero_pt(double v, int casas = 2)
{
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%.*f", casas, v);
    std::string s(buf);
    for (char& c : s)
        if (c == '.') c = ',';
    return s;
}

inline std::string motivo_pt(const std::string& codigo)
{
    if (codigo == "GCODE_EMPTY_OR_TOO_LARGE") return "o G-code está vazio ou passa de 50 MB";
    if (codigo == "INVALID_POLICY") return "a regra de conferência está com valores fora do limite";
    if (codigo == "UNRESOLVED_GCODE_ARC") return "o G-code tem arcos (G2/G3) sem o centro, que não dá para medir";
    if (codigo == "NO_PRINTED_OBJECT_GEOMETRY") return "não foi achada nenhuma peça impressa no G-code";
    if (codigo == "GCODE_FILE_NOT_READABLE") return "o arquivo não foi encontrado ou não pôde ser aberto";
    if (codigo == "GCODE_FILE_READ_ERROR") return "deu erro ao ler o arquivo";
    if (codigo == "PLATE_GCODE_NOT_IN_3MF") return "o projeto 3MF não tem o G-code da placa (fatie a placa antes de enviar)";
    return "o arquivo não pôde ser conferido";
}

inline const char* desligar_pt()
{
    return " Se você conferiu e quer enviar mesmo assim, abra Preparar › Impressora › Editar configurações, desligue "
           "\"Conferir a geometria do G-code antes de enviar\" e envie de novo.";
}

// Texto para o cliente a partir do relatorio (vazio quando passa).
inline std::string texto_para_cliente(const Report& r)
{
    if (r.decision == Report::Decision::Pass)
        return {};
    if (r.decision == Report::Decision::Block) {
        std::string t = "Envio cancelado para proteger a impressora: ";
        if (!r.collisions.empty()) {
            const Risk& k = r.collisions.front();
            t += "na linha " + std::to_string(k.line) + " do G-code (altura " + numero_pt(k.xyz[2]) +
                 " mm), o bico passaria por dentro de uma parte da peça que já foi impressa (que chega a " +
                 numero_pt(k.printed_z) + " mm) e poderia bater nela.";
        } else
            t += "um movimento do bico passaria por dentro de uma parte da peça que já foi impressa.";
        return t + " O arquivo não foi alterado. Fatie de novo com \"Levantar Z\" ligado ou afaste as peças, e envie de novo.";
    }
    if (r.decision == Report::Decision::Warn) {
        std::string t = "Envio cancelado: ";
        if (!r.warnings.empty()) {
            const Risk& k = r.warnings.front();
            t += "na linha " + std::to_string(k.line) + " do G-code (altura " + numero_pt(k.xyz[2]) +
                 " mm), um movimento sai da área de impressão de 270 mm.";
        } else
            t += "um movimento sai da área de impressão de 270 mm.";
        return t + " O arquivo não foi alterado. Confira o \"Levantar Z\" e a posição das peças e fatie de novo." + desligar_pt();
    }
    return "Envio cancelado: não deu para conferir o arquivo, porque " + motivo_pt(r.explanation) +
           ". O arquivo não foi alterado." + desligar_pt();
}

inline Conferencia fechar_conferencia(Conferencia c, Report r)
{
    c.decisao   = r.decision;
    c.codigo    = r.explanation;
    c.texto     = texto_para_cliente(r);
    c.relatorio = std::move(r);
    return c;
}

// O G-code ja lido (pura). Fora da U1 ou com a conferencia desligada: libera sem conferir.
inline Conferencia conferir_gcode(const std::string& modelo, const std::string& gcode, bool conferir, Regra regra = Regra::Nova)
{
    Conferencia c;
    c.regra = regra;
    if (!eh_u1(modelo) || !conferir)
        return c;
    c.conferido = true;
    Policy p;
    p.regra = regra;
    return fechar_conferencia(c, inspect(gcode, p));
}

// O arquivo que vai para a impressora. 3MF (use_3mf ou ".3mf" no nome): confere o G-code da placa de dentro dele.
inline Conferencia conferir_envio(const std::string& modelo, const std::string& caminho, bool conferir, bool use_3mf,
                                  Regra regra = Regra::Nova, int placa = 1, const Leitor& leitor = {})
{
    Conferencia c;
    c.regra = regra;
    if (!eh_u1(modelo) || !conferir)
        return c;
    c.conferido = true;
    std::string gcode, codigo;
    bool        leu = false;
    const std::string nome = lower(caminho);
    if (use_3mf || (nome.size() >= 4 && nome.compare(nome.size() - 4, 4, ".3mf") == 0)) {
        leu = leitor.placa_3mf && leitor.placa_3mf(caminho, placa, gcode, codigo);
        if (!leu && codigo.empty()) codigo = "PLATE_GCODE_NOT_IN_3MF";
    } else if (leitor.arquivo) {
        leu = leitor.arquivo(caminho, gcode, codigo);
    } else {
        const Report r = inspect_file(caminho, [&] { Policy p; p.regra = regra; return p; }());
        return fechar_conferencia(c, r);
    }
    if (!leu) {
        Report r;
        r.explanation = codigo.empty() ? "GCODE_FILE_NOT_READABLE" : codigo;
        return fechar_conferencia(c, r);
    }
    Policy p;
    p.regra = regra;
    return fechar_conferencia(c, inspect(gcode, p));
}

// Envio com a trava (Farm): confere e so chama enviar() quando libera. O G-code nunca e alterado.
template<class Enviar>
Conferencia enviar_conferido(const std::string& modelo, const std::string& caminho, bool conferir, bool use_3mf, Regra regra,
                             Enviar&& enviar, int placa = 1, const Leitor& leitor = {})
{
    Conferencia c = conferir_envio(modelo, caminho, conferir, use_3mf, regra, placa, leitor);
    if (c.liberado())
        enviar();
    return c;
}

}}} // namespace Slic3r::Filuna::Safety
