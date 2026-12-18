// Filuna CAM - prévia em SVG do que a máquina vai fazer.
// Copyright (C) 2026 Filuna 3D. Licença: AGPL-3.0.
#include "preview.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <sstream>

namespace filuna::cam {

static std::string f2(double v) {
    char b[32];
    std::snprintf(b, sizeof b, "%.2f", v);
    return b;
}

static std::string esc(const std::string &s) {
    std::string o;
    for (char c : s) {
        if (c == '<') o += "&lt;";
        else if (c == '>') o += "&gt;";
        else if (c == '&') o += "&amp;";
        else if (c == '"') o += "&quot;";
        else o += c;
    }
    return o;
}

std::string preview_svg(const Plan &plan, const std::vector<GcodeFile> &files, const PreviewOptions &opt) {
    const Machine &m = plan.machine;
    // Área mostrada: o trabalho com uma folga (ou a mesa inteira, se pedido ou se o trabalho for grande).
    double vx0 = 0, vy0 = 0, vx1 = m.area_x, vy1 = m.area_y;
    BBox job;
    for (auto &c : plan.tp.cuts) job.add(c.path);
    if (opt.recortar && job.valid() && job.width() * job.height() < 0.35 * m.area_x * m.area_y) {
        const double pad = std::max(10.0, 0.08 * std::max(job.width(), job.height()));
        vx0 = std::max(0.0, job.minx - pad); vy0 = std::max(0.0, job.miny - pad);
        vx1 = std::min(m.area_x, job.maxx + pad); vy1 = std::min(m.area_y, job.maxy + pad);
        if (vx1 - vx0 < 20) vx1 = std::min(m.area_x, vx0 + 20);
        if (vy1 - vy0 < 20) vy1 = std::min(m.area_y, vy0 + 20);
    }
    const double k = opt.largura_px > 0 ? opt.largura_px / std::max(vx1 - vx0, 1.0) : opt.px_por_mm;
    const double margin = 40, top = 56;
    const double W = (vx1 - vx0) * k + margin * 2, H = (vy1 - vy0) * k + margin + top + 40;
    auto X = [&](double x) { return margin + (x - vx0) * k; };
    auto Y = [&](double y) { return top + (vy1 - y) * k; };
    std::ostringstream o;
    o << "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"" << f2(W) << "\" height=\"" << f2(H) << "\" viewBox=\"0 0 "
      << f2(W) << ' ' << f2(H) << "\" font-family=\"Segoe UI, Arial, sans-serif\">\n";
    o << "<rect width=\"100%\" height=\"100%\" fill=\"#16131f\"/>\n";
    // Cabeçalho com a marca.
    o << "<text x=\"" << margin << "\" y=\"26\" font-size=\"18\" font-weight=\"700\" fill=\"#FF2E8A\">Filuna</text>";
    o << "<text x=\"" << margin + 62 << "\" y=\"26\" font-size=\"15\" fill=\"#e9e4f5\">" << esc(opt.titulo.empty() ? "Prévia do trabalho" : opt.titulo)
      << "</text>\n";
    char area[160];
    std::snprintf(area, sizeof area, " · mesa %.0f x %.0f mm · mostrando de X %.0f a %.0f e Y %.0f a %.0f mm", m.area_x, m.area_y, vx0, vx1, vy0, vy1);
    o << "<text x=\"" << margin << "\" y=\"44\" font-size=\"12\" fill=\"#a89fc0\">" << esc(m.nome) << area << "</text>\n";
    // Mesa e grade de 10 mm (só a parte mostrada).
    o << "<rect x=\"" << f2(X(vx0)) << "\" y=\"" << f2(Y(vy1)) << "\" width=\"" << f2((vx1 - vx0) * k) << "\" height=\""
      << f2((vy1 - vy0) * k) << "\" fill=\"#1f1b2b\" stroke=\"#7B4BFF\" stroke-width=\"1.5\"/>\n<g stroke=\"#2b2640\" stroke-width=\"0.5\">";
    for (double gx = std::ceil(vx0 / 10) * 10; gx < vx1; gx += 10) o << "<line x1=\"" << f2(X(gx)) << "\" y1=\"" << f2(Y(vy0)) << "\" x2=\"" << f2(X(gx)) << "\" y2=\"" << f2(Y(vy1)) << "\"/>";
    for (double gy = std::ceil(vy0 / 10) * 10; gy < vy1; gy += 10) o << "<line x1=\"" << f2(X(vx0)) << "\" y1=\"" << f2(Y(gy)) << "\" x2=\"" << f2(X(vx1)) << "\" y2=\"" << f2(Y(gy)) << "\"/>";
    o << "</g>\n";
    // Origem (se aparece).
    if (vx0 <= 0 && vy0 <= 0) o << "<circle cx=\"" << f2(X(0)) << "\" cy=\"" << f2(Y(0)) << "\" r=\"4\" fill=\"#FF6B1A\"/>\n";
    // Régua de 10 mm.
    o << "<line x1=\"" << f2(W - margin - 10 * k) << "\" y1=\"44\" x2=\"" << f2(W - margin) << "\" y2=\"44\" stroke=\"#FF6B1A\" stroke-width=\"2\"/>"
      << "<text x=\"" << f2(W - margin - 10 * k) << "\" y=\"38\" font-size=\"11\" fill=\"#FF6B1A\">10 mm</text>\n";
    o << "<clipPath id=\"mesa\"><rect x=\"" << f2(X(vx0)) << "\" y=\"" << f2(Y(vy1)) << "\" width=\"" << f2((vx1 - vx0) * k) << "\" height=\"" << f2((vy1 - vy0) * k) << "\"/></clipPath><g clip-path=\"url(#mesa)\">\n";

    auto layer_color = [&](int li) -> std::string {
        if (li >= 0 && li < (int)plan.tp.layers.size() && plan.tp.layers[li].cor.size() == 7) {
            std::string c = plan.tp.layers[li].cor;
            if (c == "#000000") return "#e9e4f5"; // preto não aparece no fundo escuro
            return c;
        }
        return "#FF2E8A";
    };
    // Trabalho: polilinhas por camada e potência.
    for (auto &f : files) {
        std::ostringstream rap, work;
        double px = 0, py = 0;
        bool first = true;
        std::string cur_key;
        auto close_poly = [&]() { if (!cur_key.empty()) { work << "\"/>\n"; cur_key.clear(); } };
        for (auto &mv : f.moves) {
            if (mv.dwell_s > 0) continue;
            if (first) { px = mv.x; py = mv.y; first = false; if (mv.rapid) continue; }
            bool moved = std::abs(mv.x - px) > 1e-9 || std::abs(mv.y - py) > 1e-9;
            if (!moved) {
                // CNC: descida reta (furo ou entrada da fresa) aparece como um círculo do tamanho da fresa.
                if (int ti = mv.tool >= 0 ? mv.tool : f.tool; plan.tp.cnc && !mv.rapid && mv.z < 0 && ti >= 0 && ti < (int)plan.tp.tools.size()) {
                    close_poly();
                    o << "<circle cx=\"" << f2(X(mv.x)) << "\" cy=\"" << f2(Y(mv.y)) << "\" r=\""
                      << f2(std::max(1.5, plan.tp.tools[ti].diametro_mm * k / 2)) << "\" fill=\"" << layer_color(mv.layer) << "\" fill-opacity=\"0.8\"/>";
                }
                px = mv.x; py = mv.y;
                continue;
            }
            bool working = !mv.rapid && (!plan.tp.cnc ? mv.power_pct > 0 : mv.z < 0);
            if (!working) {
                close_poly();
                if (opt.mostrar_deslocamentos && mv.rapid)
                    rap << "M" << f2(X(px)) << ',' << f2(Y(py)) << "L" << f2(X(mv.x)) << ',' << f2(Y(mv.y));
            } else {
                double opac = plan.tp.cnc ? 0.95 : std::clamp(0.25 + mv.power_pct / 100.0 * 0.75, 0.25, 1.0);
                char key[64];
                std::snprintf(key, sizeof key, "%d/%.2f/%d", mv.layer, opac, mv.tool);
                if (cur_key != key) {
                    close_poly();
                    cur_key = key;
                    double w = 0.8;
                    int ti = mv.tool >= 0 ? mv.tool : f.tool;
                    if (plan.tp.cnc && ti >= 0 && ti < (int)plan.tp.tools.size())
                        w = std::max(1.0, plan.tp.tools[ti].diametro_mm * k); // largura da fresa em escala
                    work << "<polyline fill=\"none\" stroke=\"" << layer_color(mv.layer) << "\" stroke-opacity=\"" << f2(plan.tp.cnc ? 0.55 : opac)
                         << "\" stroke-width=\"" << f2(w) << "\" stroke-linecap=\"round\" stroke-linejoin=\"round\" points=\""
                         << f2(X(px)) << ',' << f2(Y(py));
                }
                work << ' ' << f2(X(mv.x)) << ',' << f2(Y(mv.y));
            }
            px = mv.x; py = mv.y;
        }
        close_poly();
        o << work.str();
        if (opt.mostrar_deslocamentos && rap.tellp() > 0)
            o << "<path d=\"" << rap.str() << "\" fill=\"none\" stroke=\"#8a8499\" stroke-width=\"0.6\" stroke-dasharray=\"3 3\"/>\n";
    }
    o << "</g>\n";
    // Legenda das camadas.
    double ly = H - 18;
    double lx = margin;
    for (size_t li = 0; li < plan.tp.layers.size(); ++li) {
        const auto &L = plan.tp.layers[li];
        std::string t = L.nome + " (" + L.operacao + ")";
        // Se a próxima camada não couber na largura, resume o resto em "+N camadas".
        if (lx + 30 + t.size() * 6.5 > W - margin - 80 && li + 1 < plan.tp.layers.size()) {
            o << "<text x=\"" << f2(lx) << "\" y=\"" << f2(ly) << "\" font-size=\"12\" fill=\"#8a8499\">+"
              << (plan.tp.layers.size() - li) << " camadas</text>";
            break;
        }
        o << "<rect x=\"" << f2(lx) << "\" y=\"" << f2(ly - 10) << "\" width=\"12\" height=\"12\" rx=\"2\" fill=\""
          << (L.cor.size() == 7 ? (L.cor == "#000000" ? std::string("#e9e4f5") : L.cor) : std::string("#FF2E8A")) << "\"/>";
        o << "<text x=\"" << f2(lx + 16) << "\" y=\"" << f2(ly) << "\" font-size=\"12\" fill=\"#e9e4f5\">" << esc(t) << "</text>";
        lx += 30 + t.size() * 6.5;
    }
    o << "\n</svg>\n";
    return o.str();
}

} // namespace filuna::cam
