// Filuna CAM - máquina virtual (simulador de controlador GRBL, grblHAL, FluidNC e Marlin).
// Copyright (C) 2026 Filuna 3D. Licença: AGPL-3.0.
#include "maquina_virtual.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <sstream>

namespace filuna::cam {

namespace {

std::string num3(double v)
{
    char b[32];
    std::snprintf(b, sizeof b, "%.3f", std::abs(v) < 0.0005 ? 0.0 : v);
    return b;
}

std::string num_curto(double v)
{
    char b[32];
    std::snprintf(b, sizeof b, "%.3f", v);
    std::string s = b;
    while (!s.empty() && s.back() == '0') s.pop_back();
    if (!s.empty() && s.back() == '.') s.pop_back();
    return s;
}

std::string maiusculas_sem_comentario(const std::string &in, bool &comentario_aberto)
{
    std::string out;
    for (char c : in) {
        if (comentario_aberto) {
            if (c == ')') comentario_aberto = false;
            continue;
        }
        if (c == '(') { comentario_aberto = true; continue; }
        if (c == ';') break;
        if (c == ' ' || c == '\t' || c == '\r') continue;
        out += (c >= 'a' && c <= 'z') ? char(c - 32) : c;
    }
    return out;
}

// Lê "G1X10.5Y2" em pares letra/número. Devolve falso se um número está quebrado.
bool palavras(const std::string &l, std::vector<std::pair<char, double>> &out, int &codigo_erro)
{
    size_t i = 0;
    while (i < l.size()) {
        char letra = l[i];
        if (letra < 'A' || letra > 'Z') { codigo_erro = 1; return false; } // esperava uma letra
        ++i;
        size_t j = i;
        if (j < l.size() && (l[j] == '-' || l[j] == '+')) ++j;
        bool digito = false;
        while (j < l.size() && ((l[j] >= '0' && l[j] <= '9') || l[j] == '.')) { digito = digito || (l[j] != '.'); ++j; }
        if (!digito) { codigo_erro = 2; return false; } // número faltando ou ruim
        out.emplace_back(letra, std::stod(l.substr(i, j - i)));
        i = j;
    }
    return true;
}

uint8_t soma_marlin(const std::string &s)
{
    uint8_t cs = 0;
    for (char c : s) cs ^= uint8_t(c);
    return cs;
}

} // namespace

ConfigVirtual config_virtual(const Machine &m, const json &perfil)
{
    ConfigVirtual c;
    switch (m.dialect) {
    case Dialect::Marlin: c.dialeto = "marlin"; break;
    case Dialect::GrblHal: c.dialeto = "grblhal"; break;
    case Dialect::FluidNC: c.dialeto = "fluidnc"; break;
    default: c.dialeto = "grbl"; break;
    }
    c.laser = m.kind == MachineKind::Laser;
    c.area_x = m.area_x;
    c.area_y = m.area_y;
    c.area_z = m.area_z;
    c.buffer_rx = c.dialeto == "grblhal" ? 1024 : (c.dialeto == "marlin" ? 4 : 128);
    c.blocos_planejador = c.dialeto == "grbl" ? 15 : (c.dialeto == "marlin" ? 16 : 32);
    auto &a = c.ajustes;
    a = {{0, 10}, {1, 25}, {2, 0}, {3, 0}, {4, 0}, {5, 0}, {6, 0}, {10, 1}, {11, 0.010}, {12, 0.002}, {13, 0},
         {20, 0}, {21, 0}, {22, 0}, {23, 0}, {24, 25}, {25, 500}, {26, 250}, {27, 1},
         {30, c.laser ? m.s_max : (m.rpm_max > 0 ? m.rpm_max : 1000)}, {31, c.laser ? 0 : m.rpm_min}, {32, c.laser ? 1 : 0},
         {100, 80}, {101, 80}, {102, 400},
         {110, m.vel_desloc_mm_min}, {111, m.vel_desloc_mm_min}, {112, c.laser ? 1000 : std::max(600.0, m.mergulho_max_mm_min * 2)},
         {120, m.acel_mm_s2}, {121, m.acel_mm_s2}, {122, c.laser ? 100 : m.acel_mm_s2},
         {130, m.area_x}, {131, m.area_y}, {132, m.area_z > 0 ? m.area_z : 50}};
    if (perfil.contains("conexao")) {
        const json &cx = perfil["conexao"];
        if (cx.contains("buffer_rx")) c.buffer_rx = cx["buffer_rx"].get<int>();
        if (cx.contains("blocos_planejador")) c.blocos_planejador = cx["blocos_planejador"].get<int>();
        if (cx.contains("grbl_ajustes"))
            for (auto it = cx["grbl_ajustes"].begin(); it != cx["grbl_ajustes"].end(); ++it)
                a[std::stoi(it.key())] = it.value().get<double>();
    }
    return c;
}

MaquinaVirtual::MaquinaVirtual(ConfigVirtual c) : cfg_(std::move(c)) { reiniciar(false); }

double MaquinaVirtual::teto(int eixo) const
{
    auto it = cfg_.ajustes.find(130 + eixo);
    return it == cfg_.ajustes.end() ? 0 : it->second;
}

void MaquinaVirtual::falar(const std::string &linha) { saida_ += linha + "\r\n"; }

void MaquinaVirtual::boas_vindas(bool pode_travar)
{
    if (cfg_.dialeto == "marlin") {
        falar("start");
        falar("echo:Marlin 2.1.2 (máquina virtual Filuna)");
        return;
    }
    if (cfg_.dialeto == "grblhal") falar("GrblHAL 1.1f ['$' or '$HELP' for help]");
    else if (cfg_.dialeto == "fluidnc") falar("Grbl 3.7 [FluidNC v3.7 (máquina virtual Filuna) '$' for help]");
    else falar("Grbl 1.1h ['$' for help]");
    if (pode_travar && cfg_.ajustes[22] != 0) {
        falar("[MSG:'$H'|'$X' to unlock]");
        travada_ = true;
        estado_ = "Alarm";
    }
}

void MaquinaVirtual::reiniciar(bool por_comando)
{
    bool movendo = !blocos_.empty() && !segurando_;
    rx_.clear();
    linha_atual_.clear();
    // O que estava sendo feito até aqui fica registrado.
    if (!blocos_.empty() && blocos_.front().calculado && blocos_.front().duracao > 0)
        registrar_feito(blocos_.front(), 0, std::min(1.0, blocos_.front().decorrido / blocos_.front().duracao));
    blocos_.clear();
    segurando_ = false;
    fim_programa_ = false;
    modo_fuso_ = 5;
    ar_ = false;
    absoluto_ = true;
    polegadas_ = false;
    movimento_ = 0;
    travada_ = false;
    estado_ = "Idle";
    if (por_comando) eventos_.push_back({t_, "reinicio", movendo ? "Parada de emergência durante o movimento." : "Reinício pedido pelo computador."});
    if (por_comando && movendo && cfg_.dialeto != "marlin") {
        falar("ALARM:3");
        boas_vindas();
        travada_ = true;
        estado_ = "Alarm";
        return;
    }
    boas_vindas();
}

void MaquinaVirtual::receber(const std::string &bytes)
{
    for (char ch : bytes) {
        unsigned char c = (unsigned char)ch;
        if (cfg_.dialeto != "marlin") {
            // Comandos de tempo real: não ocupam o buffer.
            if (c == '?') { pedir_estado_ = true; continue; }
            if (c == '!') {
                if (!blocos_.empty() || estado_ == "Run") { segurando_ = true; estado_ = "Hold:0"; }
                continue;
            }
            if (c == '~') {
                if (segurando_ && !travada_) {
                    segurando_ = false;
                    estado_ = blocos_.empty() ? "Idle" : "Run";
                    if (!blocos_.empty() && blocos_.front().pausa) blocos_.pop_front(); // sai do M0
                }
                continue;
            }
            if (c == 0x18) { reiniciar(true); continue; }
            if (c >= 0x80) continue; // ajustes de velocidade e potência em tempo real: aceitos e ignorados
        }
        if (int(rx_.size()) >= cfg_.buffer_rx && cfg_.dialeto != "marlin") {
            ++estouros_;
            if (estouros_ == 1)
                eventos_.push_back({t_, "erro", "O computador mandou dados demais de uma vez e a máquina perdeu parte deles."});
            continue;
        }
        rx_ += char(c);
    }
    if (pedir_estado_) { relatorio_estado(); pedir_estado_ = false; }
    processar_rx();
}

void MaquinaVirtual::processar_rx()
{
    for (;;) {
        if (int(blocos_.size()) >= cfg_.blocos_planejador) return; // planejador cheio: espera
        if (cfg_.dialeto == "marlin" && int(blocos_.size()) >= 4) return; // fila de comandos do Marlin
        size_t fim = rx_.find_first_of("\n");
        if (fim == std::string::npos) {
            if (cfg_.dialeto == "marlin" && rx_.size() > 512) rx_.clear();
            return;
        }
        std::string linha = rx_.substr(0, fim);
        // Marlin: M400 só responde quando todos os movimentos terminam.
        if (cfg_.dialeto == "marlin" && !blocos_.empty() && linha.find("M400") != std::string::npos) return;
        rx_.erase(0, fim + 1);
        if (!linha.empty() && linha.back() == '\r') linha.pop_back();
        executar_linha(linha);
    }
}

void MaquinaVirtual::executar_linha(const std::string &linha)
{
    ++linhas_;
    if (cfg_.dialeto == "marlin") linha_marlin(linha);
    else linha_grbl(linha);
}

void MaquinaVirtual::erro(int n)
{
    if (conferindo_) ++erros_ensaio_;
    falar("error:" + std::to_string(n));
}

void MaquinaVirtual::alarme(int n, const std::string &texto)
{
    falar("ALARM:" + std::to_string(n));
    eventos_.push_back({t_, "alarme", texto});
    if (!blocos_.empty() && blocos_.front().calculado && blocos_.front().duracao > 0)
        registrar_feito(blocos_.front(), 0, std::min(1.0, blocos_.front().decorrido / blocos_.front().duracao));
    blocos_.clear();
    rx_.clear();
    travada_ = true;
    segurando_ = false;
    conferindo_ = false; // alarme também tira do modo de ensaio (o controlador reinicia)
    estado_ = "Alarm";
    modo_fuso_ = 5;
}

void MaquinaVirtual::comando_dolar(const std::string &l)
{
    if (l == "$") { falar("[HLP:$$ $# $G $I $N $x=val $Nx=line $J=line $SLP $C $X $H ~ ! ? ctrl-x]"); falar("ok"); return; }
    if (l == "$$") {
        for (auto &[k, v] : cfg_.ajustes) falar("$" + std::to_string(k) + "=" + num_curto(v));
        falar("ok");
        return;
    }
    if (l == "$I") {
        if (cfg_.dialeto == "grblhal") falar("[VER:1.1f.20240101:Filuna virtual]");
        else if (cfg_.dialeto == "fluidnc") falar("[VER:3.7 FluidNC v3.7:Filuna virtual]");
        else falar("[VER:1.1h.20190825:Filuna virtual]");
        falar("[OPT:V," + std::to_string(cfg_.blocos_planejador) + "," + std::to_string(cfg_.buffer_rx) + "]");
        falar("ok");
        return;
    }
    if (l == "$G") {
        falar(std::string("[GC:G") + std::to_string(movimento_) + " G54 G17 " + (polegadas_ ? "G20" : "G21") + (absoluto_ ? " G90" : " G91") +
              " G94 M" + std::to_string(modo_fuso_) + (ar_ ? " M8" : " M9") + " T0 F" + num_curto(avanco_mm_min_) + " S" + num_curto(s_) + "]");
        falar("ok");
        return;
    }
    if (l == "$#") { falar("[G54:0.000,0.000,0.000]"); falar("[TLO:0.000]"); falar("ok"); return; }
    if (l == "$N") { falar("$N0="); falar("$N1="); falar("ok"); return; }
    if (l == "$X") {
        if (travada_) { falar("[MSG:Caution: Unlocked]"); eventos_.push_back({t_, "aviso", "Máquina destravada sem referenciar ($X)."}); }
        travada_ = false;
        estado_ = "Idle";
        falar("ok");
        return;
    }
    if (l == "$H") {
        if (cfg_.ajustes[22] == 0) { erro(5); return; }
        // Referenciar: vai até os fins de curso e volta ao zero da máquina.
        double dist = std::max(std::abs(p_[0]), std::abs(p_[1])) + 10;
        t_ += dist / std::max(1.0, cfg_.ajustes[25] / 60.0) + 1.0;
        p_[0] = p_[1] = 0;
        if (!cfg_.laser) p_[2] = 0;
        travada_ = false;
        estado_ = "Idle";
        eventos_.push_back({t_, "aviso", "Máquina referenciada ($H)."});
        falar("ok");
        return;
    }
    if (l.rfind("$J=", 0) == 0) {
        if (travada_) { erro(9); return; }
        // Movimento manual: aceito como deslocamento simples.
        {
            std::string resto = l.substr(3);
            std::vector<std::pair<char, double>> w;
            int ce = 0;
            if (!palavras(resto, w, ce)) { erro(ce); return; }
            double alvo[3] = {p_[0], p_[1], p_[2]};
            bool rel = false;
            double f = 0;
            for (auto &[c, v] : w) {
                if (c == 'G' && int(v) == 91) rel = true;
                if (c == 'F') f = v;
            }
            for (auto &[c, v] : w)
                if (c == 'X' || c == 'Y' || c == 'Z') alvo[c - 'X'] = rel ? p_[c - 'X'] + v : v;
            if (f <= 0) { erro(22); return; }
            if (cfg_.ajustes[20] != 0)
                for (int e = 0; e < 2; ++e)
                    if (alvo[e] < -0.001 || alvo[e] > teto(e) + 0.001) { erro(15); return; }
            Bloco b{};
            for (int e = 0; e < 3; ++e) { b.de[e] = p_[e]; b.para[e] = alvo[e]; }
            b.vel_mm_s = f / 60.0;
            b.s = 0;
            b.modo_fuso = 5;
            blocos_.push_back(b);
            for (int e = 0; e < 3; ++e) p_[e] = alvo[e];
            estado_ = "Jog";
            falar("ok");
        }
        return;
    }
    // $n=valor
    size_t eq = l.find('=');
    if (eq != std::string::npos && l.size() > 1 && isdigit((unsigned char)l[1])) {
        if (estado_ != "Idle" && estado_ != "Alarm") { erro(8); return; }
        int n = std::stoi(l.substr(1, eq - 1));
        if (!cfg_.ajustes.count(n)) { erro(3); return; }
        cfg_.ajustes[n] = std::stod(l.substr(eq + 1));
        falar("ok");
        return;
    }
    if (l == "$C") {
        // Como no GRBL 1.1h, grblHAL e FluidNC: liga só com a máquina parada e sem alarme; ao
        // desligar, avisa, responde ok e reinicia (sem travar e sem perder a posição).
        if (conferindo_) {
            conferindo_ = false;
            falar("[MSG:Disabled]");
            falar("ok");
            eventos_.push_back({t_, "aviso", "Ensaio ($C) terminado: " + std::to_string(linhas_ensaio_) + " linhas conferidas, " +
                                                  std::to_string(erros_ensaio_) + " recusada(s)."});
            rx_.clear();
            modo_fuso_ = 5;
            ar_ = false;
            absoluto_ = true;
            polegadas_ = false;
            movimento_ = 0;
            estado_ = "Idle";
            boas_vindas(false);
            return;
        }
        if (travada_ || estado_ != "Idle" || !blocos_.empty()) { erro(8); return; }
        conferindo_ = true;
        linhas_ensaio_ = erros_ensaio_ = 0;
        estado_ = "Check";
        falar("[MSG:Enabled]");
        falar("ok");
        eventos_.push_back({t_, "aviso", "Ensaio ($C) ligado: a máquina confere cada linha sem mover nem acender."});
        return;
    }
    if (l == "$SLP") { falar("ok"); return; }
    erro(3);
}

void MaquinaVirtual::linha_grbl(const std::string &bruta)
{
    if (bruta.size() > 80) { erro(11); return; }
    bool coment = false;
    std::string l = maiusculas_sem_comentario(bruta, coment);
    if (l.empty()) { falar("ok"); return; }
    if (l[0] == '$') { comando_dolar(l); return; }
    if (travada_) { erro(9); return; }
    if (conferindo_) ++linhas_ensaio_;

    std::vector<std::pair<char, double>> w;
    int ce = 0;
    if (!palavras(l, w, ce)) { erro(ce); return; }

    // Separa as palavras.
    std::vector<int> gs, ms;
    double alvo_w[3];
    bool tem[3] = {false, false, false};
    double I = 0, J = 0, P = 0;
    bool tem_p = false, tem_f = false, tem_s = false, g53 = false;
    double f = 0, s = 0;
    for (auto &[c, v] : w) {
        switch (c) {
        case 'G': gs.push_back(int(std::round(v * 10))); break;
        case 'M': ms.push_back(int(v)); break;
        case 'X': case 'Y': case 'Z': alvo_w[c - 'X'] = v; tem[c - 'X'] = true; break;
        case 'F': f = v; tem_f = true; break;
        case 'S': s = v; tem_s = true; break;
        case 'I': I = v; break;
        case 'J': J = v; break;
        case 'P': P = v; tem_p = true; break;
        case 'T': case 'N': case 'K': case 'R': case 'L': break;
        default: erro(20); return;
        }
    }
    int movimento = -1;
    bool dwell = false, g28 = false;
    for (int g : gs) {
        switch (g) {
        case 0: case 10: case 20: case 30: movimento = g / 10; break;
        case 40: dwell = true; break;
        case 170: case 940: case 540: case 400: case 490: case 610: break;
        case 200: polegadas_ = true; break;
        case 210: polegadas_ = false; break;
        case 900: absoluto_ = true; break;
        case 910: absoluto_ = false; break;
        case 530: g53 = true; break;
        case 280: g28 = true; break;
        case 930: erro(20); return; // tempo inverso não é usado pelo Filuna
        default: erro(20); return;
        }
    }
    const double esc = polegadas_ ? 25.4 : 1.0;
    if (tem_f) avanco_mm_min_ = f * esc;
    if (tem_s) s_ = std::clamp(s, 0.0, cfg_.ajustes[30]);
    bool pausa = false, fim = false;
    for (int m : ms) {
        switch (m) {
        case 3: case 4: case 5: modo_fuso_ = m; break;
        case 7: case 8: ar_ = true; break;
        case 9: ar_ = false; break;
        case 0: case 1: pausa = true; break;
        case 2: case 30: fim = true; break;
        case 6:
            if (cfg_.dialeto == "grblhal") { pausa = true; break; }
            erro(20); return;
        case 56: case 62: case 63: case 64: case 65: break;
        default: erro(20); return;
        }
    }
    if (cfg_.laser && cfg_.ajustes[32] == 0 && modo_fuso_ != 5 && !laser_modo_avisado_) {
        laser_modo_avisado_ = true;
        eventos_.push_back({t_, "aviso", "O modo laser está desligado na máquina ($32=0): o laser fica aceso nos deslocamentos e queima pontos."});
    }

    auto enfileirar = [&](const double para[3], bool rapido, double vel_mm_min) {
        if (conferindo_) { for (int e = 0; e < 3; ++e) p_[e] = para[e]; return; } // ensaio: não move
        Bloco b{};
        for (int e = 0; e < 3; ++e) { b.de[e] = p_[e]; b.para[e] = para[e]; }
        b.rapido = rapido;
        b.vel_mm_s = std::max(1e-3, vel_mm_min / 60.0);
        b.s = s_;
        b.modo_fuso = modo_fuso_;
        blocos_.push_back(b);
        for (int e = 0; e < 3; ++e) p_[e] = para[e];
    };

    // Movimento
    if (movimento >= 0) movimento_ = movimento;
    bool algum_eixo = tem[0] || tem[1] || tem[2];
    if (g28) {
        double para[3] = {0, 0, cfg_.laser ? p_[2] : 0};
        enfileirar(para, true, cfg_.ajustes[110]);
    } else if (algum_eixo) {
        double para[3] = {p_[0], p_[1], p_[2]};
        for (int e = 0; e < 3; ++e)
            if (tem[e]) para[e] = (absoluto_ || g53) ? alvo_w[e] * esc : p_[e] + alvo_w[e] * esc;
        if (movimento_ != 0 && avanco_mm_min_ <= 0) { erro(22); return; }
        // Limites: por software (alarme 2) ou fim de curso (alarme 1).
        for (int e = 0; e < 2; ++e) {
            if (para[e] < -0.001 || para[e] > teto(e) + 0.001) {
                if (cfg_.ajustes[20] != 0) {
                    alarme(2, "O desenho passa do limite da mesa (limite por software).");
                    return;
                }
                if (conferindo_) continue; // no ensaio nada se move: só o limite por software vale
                if (cfg_.ajustes[21] != 0) {
                    alarme(1, "A cabeça bateu no fim de curso.");
                    return;
                }
                eventos_.push_back({t_, "erro", std::string("A cabeça foi além do fim do eixo ") + char('X' + e) +
                                                     " e bateria na estrutura (máquina sem fim de curso)."});
                para[e] = std::clamp(para[e], 0.0, teto(e));
            }
        }
        if (movimento_ == 0) {
            double vmax = std::min(cfg_.ajustes[110], cfg_.ajustes[111]);
            enfileirar(para, true, vmax);
        } else if (movimento_ == 1) {
            enfileirar(para, false, std::min(avanco_mm_min_, cfg_.ajustes[110]));
        } else {
            // Arco (G2/G3) no plano XY: vira retas curtas, como o firmware faz.
            double cx = p_[0] + I * esc, cy = p_[1] + J * esc;
            double r = std::hypot(p_[0] - cx, p_[1] - cy);
            double a0 = std::atan2(p_[1] - cy, p_[0] - cx), a1 = std::atan2(para[1] - cy, para[0] - cx);
            double da = a1 - a0;
            if (movimento_ == 2 && da >= 0) da -= 2 * M_PI;
            if (movimento_ == 3 && da <= 0) da += 2 * M_PI;
            int n = std::max(1, int(std::ceil(std::abs(da) * r / 0.5)));
            double z0 = p_[2];
            for (int k = 1; k <= n; ++k) {
                double a = a0 + da * k / n;
                double q[3] = {cx + r * std::cos(a), cy + r * std::sin(a), z0 + (para[2] - z0) * k / n};
                if (k == n) { q[0] = para[0]; q[1] = para[1]; q[2] = para[2]; }
                enfileirar(q, false, std::min(avanco_mm_min_, cfg_.ajustes[110]));
            }
        }
    } else if (!conferindo_ && cfg_.laser == false && (std::find(ms.begin(), ms.end(), 3) != ms.end() || std::find(ms.begin(), ms.end(), 4) != ms.end() ||
                                         std::find(ms.begin(), ms.end(), 5) != ms.end())) {
        // CNC: ligar/desligar o motor espera o que está na fila (bloco vazio).
        double para[3] = {p_[0], p_[1], p_[2]};
        enfileirar(para, true, 1000);
    }
    if (dwell) {
        if (!tem_p) { erro(2); return; }
    }
    if (dwell && !conferindo_) {
        Bloco b{};
        for (int e = 0; e < 3; ++e) b.de[e] = b.para[e] = p_[e];
        b.espera_s = P;
        b.vel_mm_s = 1;
        b.s = s_;
        b.modo_fuso = modo_fuso_;
        blocos_.push_back(b);
    }
    if ((pausa || fim) && conferindo_) {
        if (fim) { modo_fuso_ = 5; ar_ = false; absoluto_ = true; }
    } else if (pausa || fim) {
        Bloco b{};
        for (int e = 0; e < 3; ++e) b.de[e] = b.para[e] = p_[e];
        b.pausa = pausa;
        b.vel_mm_s = 1;
        b.s = s_;
        b.modo_fuso = fim ? 5 : modo_fuso_;
        blocos_.push_back(b);
        if (fim) { modo_fuso_ = 5; ar_ = false; absoluto_ = true; }
    }
    falar("ok");
}

void MaquinaVirtual::linha_marlin(const std::string &bruta)
{
    std::string l = bruta;
    // Número de linha e soma de conferência: "N12 G1 X1*45".
    if (!l.empty() && (l[0] == 'N' || l[0] == 'n')) {
        size_t ast = l.rfind('*');
        size_t esp = l.find(' ');
        long n = std::strtol(l.c_str() + 1, nullptr, 10);
        if (ast != std::string::npos) {
            int cs = std::atoi(l.c_str() + ast + 1);
            if (soma_marlin(l.substr(0, ast)) != cs) {
                falar("Error:checksum mismatch, Last Line: " + std::to_string(marlin_ultima_));
                falar("Resend: " + std::to_string(marlin_ultima_ + 1));
                falar("ok");
                return;
            }
            l = l.substr(0, ast);
        }
        if (n != marlin_ultima_ + 1 && !(l.find("M110") != std::string::npos)) {
            falar("Error:Line Number is not Last Line Number+1, Last Line: " + std::to_string(marlin_ultima_));
            falar("Resend: " + std::to_string(marlin_ultima_ + 1));
            falar("ok");
            return;
        }
        marlin_ultima_ = n;
        l = esp == std::string::npos ? "" : l.substr(esp + 1);
        if (l.find("M110") != std::string::npos) {
            size_t p = l.find('N');
            marlin_ultima_ = p == std::string::npos ? 0 : std::atol(l.c_str() + p + 1);
        }
    }
    bool coment = false;
    std::string c = maiusculas_sem_comentario(l, coment);
    if (c.empty()) { falar("ok"); return; }
    if (marlin_parada_) { falar("echo:Machine stopped. Reset to continue"); return; }
    // "M3 S0 I" (modo laser em linha do Marlin): o I vem sem número.
    if (c.size() >= 2 && c[0] == 'M' && (c[1] == '3' || c[1] == '4')) {
        size_t i = c.find('I');
        if (i != std::string::npos && (i + 1 == c.size() || !std::isdigit((unsigned char)c[i + 1]))) c.insert(i + 1, "1");
    }
    std::vector<std::pair<char, double>> w;
    int ce = 0;
    if (!palavras(c, w, ce)) { falar("echo:Unknown command: \"" + c + "\""); falar("ok"); return; }
    char letra = w[0].first;
    int codigo = int(w[0].second);
    double alvo[3] = {p_[0], p_[1], p_[2]};
    bool mov = false;
    for (auto &[k, v] : w) {
        if (k == 'X' || k == 'Y' || k == 'Z') { alvo[k - 'X'] = absoluto_ ? v : p_[k - 'X'] + v; mov = true; }
        if (k == 'F') avanco_mm_min_ = v;
        if (k == 'S') s_ = std::clamp(v, 0.0, cfg_.ajustes[30]);
        if (k == 'I' && letra == 'M' && (codigo == 3 || codigo == 4)) { /* modo laser em linha: aceito */ }
    }
    if (letra == 'G' && (codigo == 0 || codigo == 1)) {
        if (mov) {
            Bloco b{};
            for (int e = 0; e < 3; ++e) { b.de[e] = p_[e]; b.para[e] = alvo[e]; }
            b.rapido = codigo == 0;
            b.vel_mm_s = std::max(1.0, (avanco_mm_min_ > 0 ? avanco_mm_min_ : 1500) / 60.0);
            b.s = s_;
            b.modo_fuso = modo_fuso_;
            for (int e = 0; e < 2; ++e)
                if (alvo[e] < -0.001 || alvo[e] > teto(e) + 0.001)
                    eventos_.push_back({t_, "erro", std::string("A cabeça foi além do fim do eixo ") + char('X' + e) + "."});
            blocos_.push_back(b);
            for (int e = 0; e < 3; ++e) p_[e] = alvo[e];
        }
        falar("ok");
        return;
    }
    if (letra == 'G' && codigo == 28) {
        Bloco b{};
        for (int e = 0; e < 3; ++e) { b.de[e] = p_[e]; b.para[e] = 0; }
        b.rapido = true;
        b.vel_mm_s = 50;
        blocos_.push_back(b);
        p_[0] = p_[1] = p_[2] = 0;
        falar("ok");
        return;
    }
    if (letra == 'G' && (codigo == 90 || codigo == 91 || codigo == 21 || codigo == 92 || codigo == 4)) {
        if (codigo == 90) absoluto_ = true;
        if (codigo == 91) absoluto_ = false;
        falar("ok");
        return;
    }
    if (letra == 'M') {
        switch (codigo) {
        case 3: case 4: case 106: modo_fuso_ = 3; falar("ok"); return;
        case 5: case 107: modo_fuso_ = 5; falar("ok"); return;
        case 400: case 82: case 83: case 84: case 17: case 18: case 110: case 7: case 8: case 9: falar("ok"); return;
        case 114:
            falar("X:" + num_curto(p_[0]) + " Y:" + num_curto(p_[1]) + " Z:" + num_curto(p_[2]) + " E:0.00 Count X:0 Y:0 Z:0");
            falar("ok");
            return;
        case 115: falar("FIRMWARE_NAME:Marlin 2.1.2 (máquina virtual Filuna) LASER_FEATURE:1"); falar("ok"); return;
        case 112:
            marlin_parada_ = true;
            blocos_.clear();
            falar("Error:Printer halted. kill() called!");
            eventos_.push_back({t_, "alarme", "Parada de emergência (M112)."});
            return;
        default: break;
        }
    }
    falar("echo:Unknown command: \"" + c + "\"");
    falar("ok");
}

void MaquinaVirtual::relatorio_estado()
{
    if (cfg_.dialeto == "marlin") return;
    std::string est = estado_;
    if (est == "Run" && blocos_.empty()) est = "Idle";
    std::string r = "<" + est + "|MPos:" + num3(pos_atual(0)) + "," + num3(pos_atual(1)) + "," + num3(pos_atual(2));
    if (int(cfg_.ajustes[10]) & 2)
        r += "|Bf:" + std::to_string(cfg_.blocos_planejador - int(blocos_.size())) + "," + std::to_string(cfg_.buffer_rx - int(rx_.size()));
    double vel = 0;
    if (!blocos_.empty() && !segurando_ && est == "Run") vel = blocos_.front().vel_mm_s * 60;
    double s_agora = blocos_.empty() ? s_ : blocos_.front().s;
    r += "|FS:" + num_curto(vel) + "," + num_curto(s_agora) + ">";
    falar(r);
}

double MaquinaVirtual::pos_atual(int e) const
{
    if (blocos_.empty()) return p_[e];
    const Bloco &b = blocos_.front();
    if (!b.calculado || b.duracao <= 0) return b.de[e];
    double f = std::clamp(b.decorrido / b.duracao, 0.0, 1.0);
    return b.de[e] + (b.para[e] - b.de[e]) * f;
}

void MaquinaVirtual::calcular_duracao(size_t i)
{
    Bloco &b = blocos_[i];
    b.calculado = true;
    if (b.pausa) { b.duracao = 0; return; }
    double d[3] = {b.para[0] - b.de[0], b.para[1] - b.de[1], b.para[2] - b.de[2]};
    double L = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
    if (L < 1e-9) { b.duracao = b.espera_s; vel_saida_ = 0; return; }
    double a = std::max(1.0, std::min(cfg_.ajustes[120], cfg_.ajustes[121]));
    if (std::abs(d[2]) > 1e-9 && std::abs(d[0]) + std::abs(d[1]) < 1e-9) a = std::max(1.0, cfg_.ajustes[122]);
    double vm = b.vel_mm_s;
    if (std::abs(d[2]) > 1e-9) vm = std::min(vm, cfg_.ajustes[112] / 60.0);
    // Velocidade nas emendas: o cos do ângulo entre os trechos, como uma aproximação do desvio de canto.
    auto unit = [](const Bloco &x, double u[3]) {
        double dd[3] = {x.para[0] - x.de[0], x.para[1] - x.de[1], x.para[2] - x.de[2]};
        double l = std::sqrt(dd[0] * dd[0] + dd[1] * dd[1] + dd[2] * dd[2]);
        for (int k = 0; k < 3; ++k) u[k] = l > 1e-9 ? dd[k] / l : 0;
        return l;
    };
    double u[3];
    unit(b, u);
    double vi = std::min(vel_saida_, vm);
    double vo = 0;
    if (i + 1 < blocos_.size() && !blocos_[i + 1].pausa && blocos_[i + 1].espera_s == 0) {
        double u2[3];
        double l2 = unit(blocos_[i + 1], u2);
        if (l2 > 1e-9) {
            double c = u[0] * u2[0] + u[1] * u2[1] + u[2] * u2[2];
            vo = std::max(0.0, (1 + c) / 2) * std::min(vm, blocos_[i + 1].vel_mm_s);
        }
    }
    double t;
    double da = (vm * vm - vi * vi) / (2 * a), dd = (vm * vm - vo * vo) / (2 * a);
    if (da + dd <= L) {
        t = (vm - vi) / a + (vm - vo) / a + (L - da - dd) / vm;
    } else {
        double vp2 = (2 * a * L + vi * vi + vo * vo) / 2;
        double vp = std::sqrt(std::max(0.0, vp2));
        if (vp < std::max(vi, vo)) {
            vo = std::min(vo, std::sqrt(vi * vi + 2 * a * L));
            t = 2 * L / std::max(1e-6, vi + vo);
        } else {
            t = (vp - vi) / a + (vp - vo) / a;
        }
    }
    b.duracao = t + b.espera_s;
    vel_saida_ = vo;
}

void MaquinaVirtual::registrar_feito(const Bloco &b, double f0, double f1)
{
    if (f1 <= f0) return;
    TrechoFeito t{};
    t.x0 = b.de[0] + (b.para[0] - b.de[0]) * f0;
    t.y0 = b.de[1] + (b.para[1] - b.de[1]) * f0;
    t.z0 = b.de[2] + (b.para[2] - b.de[2]) * f0;
    t.x1 = b.de[0] + (b.para[0] - b.de[0]) * f1;
    t.y1 = b.de[1] + (b.para[1] - b.de[1]) * f1;
    t.z1 = b.de[2] + (b.para[2] - b.de[2]) * f1;
    t.s = b.s;
    t.rapido = b.rapido;
    double smax = std::max(1.0, cfg_.ajustes[30]);
    if (cfg_.laser) {
        bool aceso = b.modo_fuso != 5 && b.s > 0;
        if (cfg_.ajustes[32] != 0 && b.rapido) aceso = false; // modo laser: G0 apaga
        t.potencia = aceso ? std::clamp(b.s / smax, 0.0, 1.0) : 0;
        if (aceso && b.rapido && !queimou_deslocamento_) {
            queimou_deslocamento_ = true;
            eventos_.push_back({t_, "erro", "O laser ficou aceso num deslocamento rápido e marcou o material."});
        }
    } else {
        t.rpm = b.modo_fuso != 5 ? b.s : 0;
        bool dentro = std::min(t.z0, t.z1) < -0.001;
        double xy = std::hypot(t.x1 - t.x0, t.y1 - t.y0);
        // M3 sem S liga uma tupia de rotação manual: o motor está ligado mesmo com S0.
        bool motor_ligado = b.modo_fuso != 5;
        if (dentro && !motor_ligado && xy + std::abs(t.z1 - t.z0) > 1e-6 && !fresa_parada_) {
            fresa_parada_ = true;
            eventos_.push_back({t_, "erro", "A fresa entrou no material com o motor parado."});
        }
        if (dentro && b.rapido && xy > 1e-6 && !rapido_dentro_) {
            rapido_dentro_ = true;
            eventos_.push_back({t_, "erro", "Deslocamento rápido com a fresa dentro do material."});
        }
        t.potencia = dentro ? 1 : 0;
    }
    if (t.potencia > 0 || !cfg_.laser) feito_.push_back(t);
}

void MaquinaVirtual::avancar(double dt)
{
    if (dt <= 0) return;
    // Marlin avisa "ainda ocupado" a cada 2 s quando a fila está cheia (para o computador não achar que caiu).
    if (cfg_.dialeto == "marlin" && rx_.find('\n') != std::string::npos && t_ + dt - ultimo_ocupado_ >= 2) {
        falar("echo:busy: processing");
        ultimo_ocupado_ = t_ + dt;
    }
    if (cfg_.dialeto == "marlin" && marlin_parada_) { t_ += dt; return; }
    double resta = dt;
    while (resta > 0) {
        if (blocos_.empty()) {
            processar_rx();
            if (blocos_.empty()) {
                if (estado_ == "Run" || estado_ == "Jog") estado_ = "Idle";
                vel_saida_ = 0;
                t_ += resta;
                break;
            }
            continue;
        }
        if (segurando_) { t_ += resta; break; }
        Bloco &b = blocos_.front();
        if (!b.calculado) calcular_duracao(0);
        if (b.pausa) {
            // M0: para e espera o "continuar" (~).
            segurando_ = true;
            estado_ = "Hold:0";
            eventos_.push_back({t_, "pausa", "Pausa do programa (M0): troca de ferramenta ou conferência."});
            t_ += resta;
            break;
        }
        if (estado_ != "Jog") estado_ = "Run";
        double falta = b.duracao - b.decorrido;
        if (falta <= resta) {
            t_ += falta;
            resta -= falta;
            registrar_feito(b, 0, 1);
            blocos_.pop_front();
            processar_rx();
        } else {
            b.decorrido += resta;
            t_ += resta;
            resta = 0;
        }
    }
}

std::string MaquinaVirtual::respostas()
{
    std::string r;
    r.swap(saida_);
    return r;
}

std::string MaquinaVirtual::svg_feito(const std::string &titulo) const
{
    double minx = 1e18, miny = 1e18, maxx = -1e18, maxy = -1e18;
    for (auto &t : feito_) {
        if (t.potencia <= 0) continue;
        minx = std::min({minx, t.x0, t.x1});
        maxx = std::max({maxx, t.x0, t.x1});
        miny = std::min({miny, t.y0, t.y1});
        maxy = std::max({maxy, t.y0, t.y1});
    }
    if (minx > maxx) { minx = 0; miny = 0; maxx = cfg_.area_x; maxy = cfg_.area_y; }
    double pad = std::max(5.0, 0.06 * std::max(maxx - minx, maxy - miny));
    minx -= pad; miny -= pad; maxx += pad; maxy += pad;
    double k = 860.0 / std::max(maxx - minx, maxy - miny);
    double W = (maxx - minx) * k + 40, H = (maxy - miny) * k + 100;
    auto X = [&](double x) { return 20 + (x - minx) * k; };
    auto Y = [&](double y) { return 70 + (maxy - y) * k; };
    std::ostringstream o;
    o << "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"" << int(W) << "\" height=\"" << int(H) << "\" viewBox=\"0 0 " << int(W) << ' '
      << int(H) << "\" font-family=\"Inter, Segoe UI, Arial, sans-serif\">\n<rect width=\"100%\" height=\"100%\" fill=\"#1B1F22\"/>\n";
    o << "<text x=\"20\" y=\"30\" font-size=\"20\" font-weight=\"800\" fill=\"#FF2E8A\">Filuna</text><text x=\"92\" y=\"30\" font-size=\"16\" fill=\"#EDEAE6\">"
      << titulo << "</text>\n<text x=\"20\" y=\"52\" font-size=\"12\" fill=\"#9A948C\">Máquina virtual: o que a máquina fez (simulação, não é a máquina real)</text>\n";
    o << "<rect x=\"" << X(minx) << "\" y=\"" << Y(maxy) << "\" width=\"" << (maxx - minx) * k << "\" height=\"" << (maxy - miny) * k
      << "\" fill=\"#24292d\" stroke=\"#7B4BFF\" stroke-width=\"1\"/>\n";
    for (auto &t : feito_) {
        if (t.potencia <= 0) continue;
        double prof = cfg_.laser ? t.potencia : std::clamp(-std::min(t.z0, t.z1) / 6.0, 0.2, 1.0);
        o << "<line x1=\"" << X(t.x0) << "\" y1=\"" << Y(t.y0) << "\" x2=\"" << X(t.x1) << "\" y2=\"" << Y(t.y1) << "\" stroke=\""
          << (cfg_.laser ? "#FF6B1A" : "#FF2E8A") << "\" stroke-opacity=\"" << std::clamp(0.2 + 0.8 * prof, 0.2, 1.0)
          << "\" stroke-width=\"1.2\" stroke-linecap=\"round\"/>\n";
    }
    int y = int(H) - 14;
    int n = 0;
    for (auto &e : eventos_) {
        if (e.tipo != "erro" && e.tipo != "alarme") continue;
        if (++n > 1) break;
        o << "<text x=\"20\" y=\"" << y << "\" font-size=\"12\" fill=\"#FF6B1A\">" << e.texto << "</text>\n";
    }
    o << "</svg>\n";
    return o.str();
}

json resumo_virtual(const MaquinaVirtual &m)
{
    double trabalho = 0;
    for (auto &t : m.feito())
        if (t.potencia > 0) trabalho += std::sqrt((t.x1 - t.x0) * (t.x1 - t.x0) + (t.y1 - t.y0) * (t.y1 - t.y0) + (t.z1 - t.z0) * (t.z1 - t.z0));
    json ev = json::array();
    for (auto &e : m.eventos()) ev.push_back({{"t_s", std::round(e.t_s * 10) / 10}, {"tipo", e.tipo}, {"texto", e.texto}});
    return {{"dialeto", m.config().dialeto}, {"tempo_s", std::round(m.tempo_s() * 10) / 10},
            {"comprimento_trabalho_mm", std::round(trabalho * 10) / 10}, {"linhas_recebidas", m.linhas_recebidas()},
            {"estouros_buffer", m.estouros_buffer()}, {"estado_final", m.estado()}, {"eventos", ev},
            {"ensaio", {{"linhas", m.linhas_ensaio()}, {"recusadas", m.erros_ensaio()}}}};
}

void aplicar_ajustes_virtuais(ConfigVirtual &c, const std::string &lista)
{
    std::stringstream ss(lista);
    std::string item;
    while (std::getline(ss, item, ',')) {
        if (!item.empty() && item[0] == '$') item.erase(0, 1);
        auto eq = item.find('=');
        if (eq == std::string::npos) continue;
        std::string k = item.substr(0, eq);
        double v = std::stod(item.substr(eq + 1));
        if (k == "rx") c.buffer_rx = int(v);
        else if (k == "blocos") c.blocos_planejador = int(v);
        else c.ajustes[std::stoi(k)] = v;
    }
}

std::string explicar_erro_grbl(int n)
{
    switch (n) {
    case 1: return "A máquina recebeu uma linha que não começa com uma letra de comando.";
    case 2: return "Um número da linha está faltando ou está escrito errado.";
    case 3: return "A máquina não conhece este comando de configuração ($).";
    case 4: return "Valor negativo onde a máquina só aceita positivo.";
    case 5: return "Pediu para referenciar, mas a máquina está sem a referência ($22) ligada.";
    case 6: return "Tempo de pulso menor que o mínimo da máquina.";
    case 7: return "A memória de configuração da máquina falhou e voltou ao padrão.";
    case 8: return "Este comando só funciona com a máquina parada.";
    case 9: return "A máquina está travada por alarme. Referencie ou destrave antes de enviar.";
    case 10: return "Limite por software ligado sem referência ligada.";
    case 11: return "Linha longa demais para a máquina (mais de 80 letras).";
    case 14: return "Texto longo demais para guardar na máquina.";
    case 15: return "O movimento manual passaria do limite da mesa.";
    case 16: return "Comando de movimento manual escrito errado.";
    case 17: return "O modo laser precisa de saída de potência variável (PWM).";
    case 20: return "A máquina não aceita este comando de G-code.";
    case 21: return "Dois comandos do mesmo grupo na mesma linha.";
    case 22: return "Movimento de trabalho sem velocidade definida (F).";
    case 23: return "Número inteiro esperado no comando.";
    case 24: return "Dois comandos que usam os eixos na mesma linha.";
    case 25: return "A mesma letra apareceu duas vezes na linha.";
    case 26: return "Comando de movimento sem nenhum eixo.";
    case 27: return "Número de linha inválido.";
    case 28: return "Faltou um valor obrigatório no comando.";
    case 33: return "O arco (G2/G3) não fecha com o centro informado.";
    case 34: return "O arco (G2/G3) está escrito de um jeito que a máquina não aceita.";
    case 37: return "Compensação de ferramenta não aceita pela máquina.";
    case 38: return "Número de ferramenta maior que o máximo da máquina.";
    default: return "A máquina recusou a linha (código " + std::to_string(n) + ").";
    }
}

std::string explicar_alarme_grbl(int n)
{
    switch (n) {
    case 1: return "A cabeça bateu num fim de curso. Confira a posição do desenho e referencie de novo.";
    case 2: return "O trabalho passa do tamanho da mesa (limite por software). Mude a posição do desenho.";
    case 3: return "A máquina foi parada no meio do movimento e pode ter perdido a posição. Referencie de novo.";
    case 4: return "A sonda já estava encostada antes de começar.";
    case 5: return "A sonda não encostou em nada.";
    case 6: return "A referência foi interrompida.";
    case 7: return "A porta foi aberta durante a referência.";
    case 8: return "A referência não conseguiu soltar o fim de curso.";
    case 9: return "A referência não achou o fim de curso.";
    case 10: return "Fim de curso acionado ao ligar.";
    default: return "A máquina entrou em alarme (código " + std::to_string(n) + ").";
    }
}

} // namespace filuna::cam
