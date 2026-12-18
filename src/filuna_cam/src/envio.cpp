// Filuna CAM - envio do G-code para a máquina (GRBL, grblHAL, FluidNC e Marlin).
// Copyright (C) 2026 Filuna 3D. Licença: AGPL-3.0.
//
// GRBL: "contagem de caracteres" (o método descrito na documentação do GRBL 1.1): o programa sabe
// quantos bytes cabem no buffer de recepção da placa e manda linhas enquanto couberem, tirando da
// conta cada linha confirmada com "ok". Pergunta o estado com "?" algumas vezes por segundo.
// Marlin: uma linha por vez, com número de linha e soma de conferência, reenviando quando pedido.
#include "envio.hpp"
#include "maquina_virtual.hpp" // explicar_erro_grbl / explicar_alarme_grbl

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <deque>
#include <map>
#include <sstream>

namespace filuna::cam {

namespace {

struct Linha {
    int numero;          // linha no arquivo original (1 = primeira)
    std::string texto;   // já sem comentário, em maiúsculas
    std::string aviso;   // comentário logo antes (ex.: "Troque a fresa para: ...")
};

std::string apara(const std::string &s)
{
    size_t a = s.find_first_not_of(" \t\r");
    if (a == std::string::npos) return "";
    size_t b = s.find_last_not_of(" \t\r");
    return s.substr(a, b - a + 1);
}

bool comeca(const std::string &s, const char *p) { return s.rfind(p, 0) == 0; }

std::string num(double v, int casas = 3)
{
    char b[40];
    std::snprintf(b, sizeof b, "%.*f", casas, v);
    std::string s = b;
    if (s.find('.') != std::string::npos) {
        while (s.back() == '0') s.pop_back();
        if (s.back() == '.') s.pop_back();
    }
    return s == "-0" ? "0" : s;
}

// Tira comentários, espaços repetidos e deixa em maiúsculas. Guarda o comentário anterior
// (o gerador escreve "; Troque a fresa para: ..." antes do M0).
std::vector<Linha> preparar(const std::string &gcode)
{
    std::vector<Linha> out;
    std::istringstream in(gcode);
    std::string l, coment;
    int n = 0;
    while (std::getline(in, l)) {
        ++n;
        std::string t;
        bool parenteses = false;
        std::string c_atual;
        for (size_t i = 0; i < l.size(); ++i) {
            char ch = l[i];
            if (parenteses) { if (ch == ')') parenteses = false; else c_atual += ch; continue; }
            if (ch == '(') { parenteses = true; continue; }
            if (ch == ';') { c_atual += l.substr(i + 1); break; }
            if (ch == '\r' || ch == '\t') ch = ' ';
            t += (ch >= 'a' && ch <= 'z') ? char(ch - 32) : ch;
        }
        t = apara(t);
        // Junta espaços repetidos.
        std::string u;
        for (char ch : t) if (!(ch == ' ' && !u.empty() && u.back() == ' ')) u += ch;
        c_atual = apara(c_atual);
        if (u.empty()) {
            if (!c_atual.empty()) coment = c_atual;
            continue;
        }
        out.push_back({n, u, coment});
        coment.clear();
    }
    return out;
}

double valor(const std::string &l, char letra, bool &tem)
{
    tem = false;
    for (size_t i = 0; i < l.size(); ++i) {
        if (l[i] != letra) continue;
        if (i > 0 && std::isalpha((unsigned char)l[i - 1])) continue;
        size_t j = i + 1;
        while (j < l.size() && l[j] == ' ') ++j;
        char *fim = nullptr;
        double v = std::strtod(l.c_str() + j, &fim);
        if (fim != l.c_str() + j) { tem = true; return v; }
    }
    return 0;
}

// Troca o valor de S pela escala da máquina ($30 lido da placa).
std::string reescalar_s(const std::string &l, double fator)
{
    std::string out;
    for (size_t i = 0; i < l.size(); ++i) {
        if (l[i] == 'S' && (i == 0 || !std::isalpha((unsigned char)l[i - 1]))) {
            char *fim = nullptr;
            double v = std::strtod(l.c_str() + i + 1, &fim);
            if (fim != l.c_str() + i + 1) {
                out += "S" + num(v * fator, 1);
                i = size_t(fim - l.c_str()) - 1;
                continue;
            }
        }
        out += l[i];
    }
    return out;
}

struct Limites {
    double x0 = 1e18, y0 = 1e18, x1 = -1e18, y1 = -1e18;
    bool valido() const { return x1 >= x0; }
};

Limites limites(const std::vector<Linha> &ls)
{
    Limites b;
    bool abs_ = true;
    double x = 0, y = 0;
    for (auto &l : ls) {
        if (l.texto.find("G91") != std::string::npos) abs_ = false;
        if (l.texto.find("G90") != std::string::npos) abs_ = true;
        if (l.texto[0] == '$') continue;
        bool tx, ty;
        double vx = valor(l.texto, 'X', tx), vy = valor(l.texto, 'Y', ty);
        if (!tx && !ty) continue;
        if (l.texto.find("G28") != std::string::npos || l.texto.find("G53") != std::string::npos) continue;
        if (tx) x = abs_ ? vx : x + vx;
        if (ty) y = abs_ ? vy : y + vy;
        b.x0 = std::min(b.x0, x); b.x1 = std::max(b.x1, x);
        b.y0 = std::min(b.y0, y); b.y1 = std::max(b.y1, y);
    }
    return b;
}

// Leitor de linhas sobre o transporte.
class Leitor {
public:
    explicit Leitor(Transporte &t) : t_(t) {}
    // Devolve verdadeiro e a linha se chegou uma linha inteira dentro do tempo.
    bool linha(double espera, std::string &out)
    {
        double fim = t_.agora_s() + espera;
        for (;;) {
            size_t p = buf_.find('\n');
            if (p != std::string::npos) {
                out = apara(buf_.substr(0, p));
                buf_.erase(0, p + 1);
                ultima_ = t_.agora_s();
                if (out.empty()) continue;
                return true;
            }
            double falta = fim - t_.agora_s();
            if (falta <= 0) return false;
            buf_ += t_.ler(std::min(falta, 0.05));
        }
    }
    double ultima_resposta() const { return ultima_; }
    void marcar() { ultima_ = t_.agora_s(); }

private:
    Transporte &t_;
    std::string buf_;
    double ultima_ = 0;
};

struct Estado {
    std::string nome;
    double x = 0, y = 0, z = 0, vel = 0, s = 0;
    bool valido = false;
};

Estado ler_estado(const std::string &l)
{
    // <Run|MPos:1.000,2.000,0.000|FS:1200,800>   (às vezes WPos e outros campos)
    Estado e;
    if (l.size() < 3 || l.front() != '<') return e;
    std::string corpo = l.substr(1, l.find('>') - 1);
    std::vector<std::string> partes;
    std::stringstream ss(corpo);
    std::string p;
    while (std::getline(ss, p, '|')) partes.push_back(p);
    if (partes.empty()) return e;
    e.nome = partes[0];
    e.valido = true;
    for (auto &q : partes) {
        if (comeca(q, "MPos:") || comeca(q, "WPos:")) std::sscanf(q.c_str() + 5, "%lf,%lf,%lf", &e.x, &e.y, &e.z);
        if (comeca(q, "FS:")) std::sscanf(q.c_str() + 3, "%lf,%lf", &e.vel, &e.s);
        if (comeca(q, "F:")) std::sscanf(q.c_str() + 2, "%lf", &e.vel);
    }
    return e;
}

class Envio {
public:
    Envio(Transporte &t, const Machine &m, const OpcoesEnvio &o) : t_(t), m_(m), o_(o), ler_(t) {}

    ResultadoEnvio rodar(const std::string &gcode)
    {
        inicio_ = t_.agora_s();
        linhas_ = preparar(gcode);
        r_.total_linhas = int(linhas_.size());
        try {
            bool ok = m_.dialect == Dialect::Marlin ? rodar_marlin() : rodar_grbl();
            if (ok) {
                r_.ok = true;
                r_.codigo = "ok";
                if (r_.mensagem.empty()) r_.mensagem = o_.so_conferir ? "A máquina respondeu e está pronta." : "Trabalho terminado.";
            }
        } catch (const CamError &e) {
            r_.ok = false;
            r_.codigo = "conexao";
            r_.mensagem = e.what();
        }
        r_.tempo_s = t_.agora_s() - inicio_;
        avisar({{"evento", r_.ok ? "fim" : "erro"}, {"codigo", r_.codigo}, {"mensagem", r_.mensagem}, {"linha", r_.linha},
                {"tempo_s", std::round(r_.tempo_s)}});
        return r_;
    }

private:
    void avisar(json j)
    {
        if (o_.avisar) o_.avisar(j);
    }
    void aviso(const std::string &s)
    {
        r_.avisos.push_back(s);
        avisar({{"evento", "aviso"}, {"texto", s}});
    }
    bool falhar(const std::string &codigo, const std::string &msg)
    {
        r_.ok = false;
        r_.codigo = codigo;
        r_.mensagem = msg;
        return false;
    }
    void escrever(const std::string &s) { t_.escrever(s); }

    // Espera respostas até "ok" ou "error"; guarda as linhas no caminho.
    bool esperar_ok(double espera, std::vector<std::string> *linhas = nullptr, std::string *erro = nullptr)
    {
        double fim = t_.agora_s() + espera;
        std::string l;
        while (t_.agora_s() < fim) {
            if (!ler_.linha(std::max(0.0, fim - t_.agora_s()), l)) break;
            if (l == "ok" || comeca(l, "ok ")) return true;
            if (comeca(l, "error:") || comeca(l, "ALARM:")) { if (erro) *erro = l; return false; }
            if (l[0] == '<') { estado_ = ler_estado(l); continue; }
            if (linhas) linhas->push_back(l);
            tratar_mensagem(l);
        }
        if (erro) *erro = "sem_resposta";
        return false;
    }

    void tratar_mensagem(const std::string &l)
    {
        if (comeca(l, "[MSG:")) {
            std::string m = l.substr(5, l.size() > 6 ? l.size() - 6 : 0);
            if (m.find("Caution: Unlocked") != std::string::npos) aviso("A máquina foi destravada sem ir aos fins de curso.");
            else if (m.find("unlock") == std::string::npos) avisar({{"evento", "mensagem"}, {"texto", m}});
        }
    }

    // ------------------------------------------------------------------ GRBL
    bool conectar_grbl()
    {
        std::string l, versao;
        bool vivo = false, travada = false;
        // 1) Placas com Arduino reiniciam quando a porta abre e mandam as boas-vindas.
        double fim = t_.agora_s() + o_.espera_boas_vindas_s;
        while (t_.agora_s() < fim && ler_.linha(fim - t_.agora_s(), l)) {
            if (l.find("Grbl") != std::string::npos || l.find("GrblHAL") != std::string::npos) { versao = l; vivo = true; }
            if (l.find("to unlock") != std::string::npos) travada = true;
            if (vivo && !travada) {
                // Pode vir a mensagem de travada logo depois.
                std::string l2;
                if (ler_.linha(0.3, l2) && l2.find("to unlock") != std::string::npos) travada = true;
                break;
            }
            if (vivo) break;
        }
        // 2) Placas com ESP32 e Wi-Fi não reiniciam: perguntamos o estado.
        if (!vivo) {
            escrever("?");
            double f2 = t_.agora_s() + 1.5;
            while (t_.agora_s() < f2 && ler_.linha(f2 - t_.agora_s(), l)) {
                if (l[0] == '<') { estado_ = ler_estado(l); vivo = true; break; }
                if (l.find("Grbl") != std::string::npos) { versao = l; vivo = true; break; }
            }
            if (vivo && estado_.valido) {
                if (estado_.nome == "Run" || comeca(estado_.nome, "Hold") || estado_.nome == "Jog" || estado_.nome == "Home")
                    return falhar("ocupada", "A máquina já está trabalhando (estado " + estado_.nome + "). Espere terminar ou pare pelo painel dela.");
                if (estado_.nome == "Alarm") travada = true;
            }
        }
        // 3) Último recurso: reinício pelo programa (ctrl-x), que faz a placa se apresentar.
        if (!vivo) {
            escrever(std::string(1, '\x18'));
            double f3 = t_.agora_s() + 2.5;
            while (t_.agora_s() < f3 && ler_.linha(f3 - t_.agora_s(), l)) {
                if (l.find("Grbl") != std::string::npos) { versao = l; vivo = true; }
                if (l.find("to unlock") != std::string::npos) travada = true;
                if (vivo) { std::string l2; if (ler_.linha(0.3, l2) && l2.find("to unlock") != std::string::npos) travada = true; break; }
            }
        }
        if (!vivo)
            return falhar("sem_resposta", "A máquina não respondeu (" + t_.descricao() +
                                              "). Confira se ela está ligada, o cabo ou a rede, e a velocidade da porta (normalmente 115200).");
        if (!versao.empty()) r_.maquina["boas_vindas"] = versao;
        travada_ = travada;
        return true;
    }

    bool ler_ajustes_grbl()
    {
        std::vector<std::string> ls;
        std::string err;
        escrever("$I\n");
        if (esperar_ok(3, &ls, &err)) {
            for (auto &l : ls) {
                if (comeca(l, "[VER:")) r_.maquina["versao"] = l.substr(5, l.size() - 6);
                if (comeca(l, "[OPT:")) {
                    std::vector<std::string> p;
                    std::stringstream ss(l.substr(5, l.size() - 6));
                    std::string q;
                    while (std::getline(ss, q, ',')) p.push_back(q);
                    if (p.size() >= 3) {
                        blocos_ = std::atoi(p[1].c_str());
                        rx_ = std::atoi(p[2].c_str());
                    }
                }
            }
        }
        if (rx_ <= 0) {
            rx_ = 128; // o menor que existe (GRBL 1.1 em Arduino): seguro para todas
            aviso("A máquina não informou o tamanho do buffer; usando 128 bytes (o mais seguro).");
        }
        r_.maquina["buffer_rx"] = rx_;
        r_.maquina["blocos_planejador"] = blocos_;
        ls.clear();
        escrever("$$\n");
        if (esperar_ok(4, &ls, &err)) {
            for (auto &l : ls) {
                int n;
                double v;
                if (l[0] == '$' && std::sscanf(l.c_str(), "$%d=%lf", &n, &v) == 2) ajustes_[n] = v;
            }
        } else if (err != "sem_resposta") {
            // FluidNC trava o $$ enquanto em alarme; não é um problema.
        }
        json aj = json::object();
        for (auto &[k, v] : ajustes_) aj["$" + std::to_string(k)] = v;
        r_.maquina["ajustes"] = aj;
        return true;
    }

    bool conferir_grbl()
    {
        bool laser = m_.kind == MachineKind::Laser;
        if (ajustes_.count(32)) {
            if (laser && ajustes_[32] != 1)
                return falhar("modo_laser", "O modo laser da máquina está desligado ($32=0). Assim o laser fica aceso nas curvas e "
                                            "nos deslocamentos e queima a mais. Ligue o modo laser no painel da máquina ($32=1) e tente de novo.");
            if (!laser && ajustes_[32] == 1)
                return falhar("modo_laser", "Esta CNC está com o modo laser ligado ($32=1). Assim a fresa pode parar nos deslocamentos "
                                            "e entrar parada no material. Desligue o modo laser ($32=0) e tente de novo.");
        }
        // Escala do S: o trabalho foi gerado para o S máximo do perfil; a placa pode usar outro.
        if (ajustes_.count(30) && ajustes_[30] > 0) {
            double alvo = ajustes_[30];
            double base = laser ? m_.s_max : (m_.rpm_max > 0 ? m_.rpm_max : alvo);
            if (laser && std::abs(alvo - base) > base * 0.005) {
                fator_s_ = alvo / base;
                aviso("A máquina usa potência de 0 a " + num(alvo, 0) + " e o perfil diz 0 a " + num(base, 0) +
                      ". Ajustei a potência do trabalho para a escala da máquina.");
            }
            if (!laser) {
                bool t;
                double maior = 0;
                for (auto &l : linhas_) { double s = valor(l.texto, 'S', t); if (t) maior = std::max(maior, s); }
                if (maior > alvo + 0.5)
                    aviso("O trabalho pede " + num(maior, 0) + " rpm e a máquina vai até " + num(alvo, 0) + " rpm; ela vai girar no máximo dela.");
            }
        }
        // Tamanho da mesa.
        Limites b = limites(linhas_);
        if (b.valido()) {
            double tx = ajustes_.count(130) ? ajustes_[130] : m_.area_x;
            double ty = ajustes_.count(131) ? ajustes_[131] : m_.area_y;
            if (b.x1 - b.x0 > tx + 0.01 || b.y1 - b.y0 > ty + 0.01)
                return falhar("fora_da_area", "O trabalho (" + num(b.x1 - b.x0, 1) + " x " + num(b.y1 - b.y0, 1) + " mm) é maior que a mesa da máquina (" +
                                                  num(tx, 0) + " x " + num(ty, 0) + " mm).");
            if (b.x0 < -0.01 || b.y0 < -0.01 || b.x1 > tx + 0.01 || b.y1 > ty + 0.01)
                aviso("Parte do desenho fica fora de 0 a " + num(tx, 0) + " x 0 a " + num(ty, 0) +
                      " mm. Confira onde está o zero da máquina antes de começar.");
            r_.maquina["limites_trabalho"] = {{"x_min", b.x0}, {"y_min", b.y0}, {"x_max", b.x1}, {"y_max", b.y1}};
        }
        // Linhas grandes demais para o GRBL (80 caracteres no GRBL 1.1 de Arduino).
        size_t lim = rx_ >= 256 ? 255 : 80;
        for (auto &l : linhas_)
            if (l.texto.size() + 1 > lim || l.texto.size() + 1 > size_t(rx_))
                return falhar("linha_longa", "A linha " + std::to_string(l.numero) + " do arquivo é comprida demais para a máquina.");
        // Travada (alarme).
        if (!estado_.valido) {
            escrever("?");
            std::string l;
            double fim = t_.agora_s() + 1.5;
            while (t_.agora_s() < fim && ler_.linha(fim - t_.agora_s(), l))
                if (l[0] == '<') { estado_ = ler_estado(l); break; }
        }
        if (estado_.valido && estado_.nome == "Alarm") travada_ = true;
        if (travada_) {
            if (o_.referenciar) {
                avisar({{"evento", "aviso"}, {"texto", "Indo aos fins de curso para achar o zero da máquina ($H)."}});
                escrever("$H\n");
                std::string err;
                if (!esperar_ok(120, nullptr, &err))
                    return falhar("travada", "A máquina não conseguiu achar o zero ($H): " +
                                                 (comeca(err, "ALARM:") ? explicar_alarme_grbl(std::atoi(err.c_str() + 6)) : err));
            } else if (o_.destravar) {
                escrever("$X\n");
                std::string err;
                if (!esperar_ok(3, nullptr, &err)) return falhar("travada", "A máquina não aceitou destravar ($X).");
            } else {
                return falhar("travada", "A máquina está travada esperando ir aos fins de curso. Peça para referenciar (vai até os cantos "
                                         "e volta) ou destravar, se você já sabe onde ela está.");
            }
            travada_ = false;
        }
        return true;
    }

    bool rodar_grbl()
    {
        if (!conectar_grbl()) return false;
        if (!ler_ajustes_grbl()) return false;
        avisar({{"evento", "conectado"}, {"conexao", t_.descricao()}, {"maquina", r_.maquina}});
        if (!conferir_grbl()) return false;
        if (o_.so_conferir) return true;
        if (o_.ensaio) return ensaio_grbl();

        struct NoAr { size_t idx; int bytes; };
        std::deque<NoAr> no_ar;
        int usados = 0;
        size_t prox = 0;
        double ultimo_pedido = -1e9, ultimo_progresso = -1e9;
        bool pausa_pedida = false, em_pausa_programa = false, parando = false;
        int idle_seguidos = 0;
        ler_.marcar();
        std::string l;
        std::deque<std::string> pausas; // textos dos M0 já mandados, na ordem
        for (;;) {
            // Manda o que cabe no buffer da placa.
            while (!parando && !pausa_pedida && prox < linhas_.size()) {
                std::string txt = fator_s_ != 1 ? reescalar_s(linhas_[prox].texto, fator_s_) : linhas_[prox].texto;
                int bytes = int(txt.size()) + 1;
                if (usados + bytes > rx_) break;
                escrever(txt + "\n");
                if (txt == "M0" || txt == "M1" || comeca(txt, "M0 ") || comeca(txt, "M00"))
                    pausas.push_back(linhas_[prox].aviso.empty() ? "Pausa do programa." : linhas_[prox].aviso);
                no_ar.push_back({prox, bytes});
                usados += bytes;
                ++prox;
            }
            double agora = t_.agora_s();
            if (agora - ultimo_pedido >= o_.intervalo_estado_s) { escrever("?"); ultimo_pedido = agora; }
            if (o_.comando) {
                std::string c = o_.comando();
                if (c == "pausar" && !pausa_pedida) { escrever("!"); pausa_pedida = true; avisar({{"evento", "pausado"}}); }
                else if (c == "continuar" && (pausa_pedida || em_pausa_programa)) {
                    escrever("~");
                    pausa_pedida = em_pausa_programa = false;
                    avisar({{"evento", "continuando"}});
                } else if (c == "parar") {
                    escrever("!");
                    std::string lixo;
                    ler_.linha(0.2, lixo);
                    escrever(std::string(1, '\x18'));
                    // Espera a placa reiniciar.
                    double fim = t_.agora_s() + 2;
                    while (t_.agora_s() < fim && ler_.linha(fim - t_.agora_s(), lixo))
                        if (lixo.find("Grbl") != std::string::npos) break;
                    r_.linha = no_ar.empty() ? (prox ? linhas_[prox - 1].numero : 0) : linhas_[no_ar.front().idx].numero;
                    return falhar("parado", "Você parou o trabalho na linha " + std::to_string(r_.linha) +
                                                ". A máquina pode precisar destravar ou referenciar antes do próximo.");
                }
            }
            if (!ler_.linha(0.02, l)) {
                if (t_.agora_s() - ler_.ultima_resposta() > o_.sem_resposta_s)
                    return falhar("sem_resposta", "A máquina parou de responder no meio do trabalho. Confira o cabo, a rede e a energia.");
                continue;
            }
            if (l == "ok" || comeca(l, "ok ")) {
                if (!no_ar.empty()) {
                    usados -= no_ar.front().bytes;
                    no_ar.pop_front();
                    ++r_.linhas_confirmadas;
                }
            } else if (comeca(l, "error:")) {
                int n = std::atoi(l.c_str() + 6);
                const Linha &ln = linhas_[no_ar.empty() ? (prox ? prox - 1 : 0) : no_ar.front().idx];
                r_.linha = ln.numero;
                r_.texto_linha = ln.texto;
                escrever("!");
                std::string lixo;
                ler_.linha(0.2, lixo);
                escrever(std::string(1, '\x18'));
                return falhar("erro_gcode", "A máquina recusou a linha " + std::to_string(ln.numero) + " (" + ln.texto + "): " +
                                                explicar_erro_grbl(n) + " Parei o trabalho por segurança.");
            } else if (comeca(l, "ALARM:")) {
                int n = std::atoi(l.c_str() + 6);
                r_.linha = no_ar.empty() ? (prox ? linhas_[prox - 1].numero : 0) : linhas_[no_ar.front().idx].numero;
                return falhar("alarme", "A máquina parou com alarme: " + explicar_alarme_grbl(n));
            } else if (l[0] == '<') {
                estado_ = ler_estado(l);
                if (comeca(estado_.nome, "Hold") && !pausa_pedida && !em_pausa_programa) {
                    em_pausa_programa = true;
                    std::string txt = pausas.empty() ? std::string("Pausa do programa.") : pausas.front();
                    if (!pausas.empty()) pausas.pop_front();
                    avisar({{"evento", "pausa"}, {"texto", txt}});
                    if (o_.continuar_pausa_sozinho) {
                        escrever("~");
                        em_pausa_programa = false;
                        avisar({{"evento", "continuando"}});
                    }
                }
                if (comeca(estado_.nome, "Door"))
                    avisar({{"evento", "aviso"}, {"texto", "A tampa da máquina está aberta: ela parou e espera fechar."}});
                if (agora - ultimo_progresso >= 0.5 || (prox == linhas_.size() && no_ar.empty())) {
                    ultimo_progresso = agora;
                    avisar({{"evento", "progresso"}, {"linha", r_.linhas_confirmadas}, {"total", r_.total_linhas},
                            {"pct", r_.total_linhas ? std::round(1000.0 * r_.linhas_confirmadas / r_.total_linhas) / 10 : 100},
                            {"estado", estado_.nome}, {"x", estado_.x}, {"y", estado_.y}, {"z", estado_.z},
                            {"velocidade_mm_min", estado_.vel}, {"s", estado_.s}, {"tempo_s", std::round(t_.agora_s() - inicio_)}});
                }
                if (prox == linhas_.size() && no_ar.empty()) {
                    idle_seguidos = estado_.nome == "Idle" ? idle_seguidos + 1 : 0;
                    if (idle_seguidos >= 2) return true;
                }
            } else if (l.find("Grbl") != std::string::npos) {
                return falhar("reiniciou", "A máquina reiniciou sozinha no meio do trabalho (falta de energia, cabo ou interferência).");
            } else {
                tratar_mensagem(l);
            }
        }
    }

    // Ensaio: o controlador lê e confere cada linha como num trabalho de verdade (mesmo
    // interpretador, mesmos limites da mesa), mas não move os motores nem liga o laser ou a fresa.
    // No GRBL 1.1, grblHAL e FluidNC isso é o "$C". Para sair, o controlador reinicia sozinho.
    bool ensaio_grbl()
    {
        json erros = json::array();
        r_.ensaio = {{"linhas", 0}, {"erros", erros}, {"alarme", nullptr}};
        escrever("$C\n");
        std::vector<std::string> ls;
        std::string err;
        if (!esperar_ok(3, &ls, &err))
            return falhar("ensaio", "A máquina não entrou no modo de ensaio ($C)" + (err.empty() || err == "sem_resposta" ? std::string(".") : ": " + err + "."));
        avisar({{"evento", "ensaio"}, {"texto", "A máquina está em modo de ensaio: confere cada linha sem mover nem acender."}});
        struct NoAr { size_t idx; int bytes; };
        std::deque<NoAr> no_ar;
        int usados = 0;
        size_t prox = 0;
        double ultimo_progresso = -1e9;
        ler_.marcar();
        std::string l;
        bool parar = false;
        while (!(prox == linhas_.size() && no_ar.empty())) {
            while (!parar && prox < linhas_.size()) {
                std::string txt = fator_s_ != 1 ? reescalar_s(linhas_[prox].texto, fator_s_) : linhas_[prox].texto;
                int bytes = int(txt.size()) + 1;
                if (usados + bytes > rx_) break;
                escrever(txt + "\n");
                no_ar.push_back({prox, bytes});
                usados += bytes;
                ++prox;
            }
            if (o_.comando && o_.comando() == "parar") parar = true;
            if (parar && no_ar.empty()) break;
            if (!ler_.linha(0.05, l)) {
                if (t_.agora_s() - ler_.ultima_resposta() > o_.sem_resposta_s)
                    return falhar("sem_resposta", "A máquina parou de responder no meio do ensaio. Confira o cabo, a rede e a energia.");
                continue;
            }
            bool e_ok = l == "ok" || comeca(l, "ok ");
            if (e_ok || comeca(l, "error:")) {
                if (no_ar.empty()) continue;
                const Linha &ln = linhas_[no_ar.front().idx];
                usados -= no_ar.front().bytes;
                no_ar.pop_front();
                ++r_.linhas_confirmadas;
                if (!e_ok) {
                    int n = std::atoi(l.c_str() + 6);
                    erros.push_back({{"linha", ln.numero}, {"texto", ln.texto}, {"codigo", n}, {"explicacao", explicar_erro_grbl(n)}});
                    avisar({{"evento", "aviso"}, {"texto", "Ensaio: a máquina recusaria a linha " + std::to_string(ln.numero) + " (" + ln.texto +
                                                               "): " + explicar_erro_grbl(n)}});
                }
                double agora = t_.agora_s();
                if (agora - ultimo_progresso >= 0.5 || (prox == linhas_.size() && no_ar.empty())) {
                    ultimo_progresso = agora;
                    avisar({{"evento", "progresso"}, {"ensaio", true}, {"linha", r_.linhas_confirmadas}, {"total", r_.total_linhas},
                            {"pct", r_.total_linhas ? std::round(1000.0 * r_.linhas_confirmadas / r_.total_linhas) / 10 : 100},
                            {"estado", "Check"}, {"tempo_s", std::round(agora - inicio_)}});
                }
            } else if (comeca(l, "ALARM:")) {
                // Ex.: o desenho passa do limite da mesa. A máquina reinicia e trava.
                int n = std::atoi(l.c_str() + 6);
                r_.linha = no_ar.empty() ? (prox ? linhas_[prox - 1].numero : 0) : linhas_[no_ar.front().idx].numero;
                r_.ensaio["alarme"] = {{"codigo", n}, {"linha", r_.linha}, {"explicacao", explicar_alarme_grbl(n)}};
                r_.ensaio["erros"] = erros;
                r_.ensaio["linhas"] = r_.linhas_confirmadas;
                return falhar("ensaio_alarme", "No ensaio, a máquina daria alarme na linha " + std::to_string(r_.linha) + ": " +
                                                   explicar_alarme_grbl(n) + " Nada se moveu.");
            } else if (l[0] == '<') {
                estado_ = ler_estado(l);
            } else if (l.find("Grbl") != std::string::npos) {
                return falhar("reiniciou", "A máquina reiniciou sozinha no meio do ensaio (falta de energia, cabo ou interferência).");
            } else {
                tratar_mensagem(l);
            }
        }
        // Sai do modo de ensaio: o controlador avisa, responde ok e reinicia (sem travar).
        escrever("$C\n");
        bool saiu = false, reiniciou = false;
        double fim = t_.agora_s() + 5;
        while (t_.agora_s() < fim && !(saiu && reiniciou) && ler_.linha(fim - t_.agora_s(), l)) {
            if (l == "ok" || l.find("Disabled") != std::string::npos) saiu = true;
            if (l.find("Grbl") != std::string::npos) reiniciou = true;
        }
        r_.ensaio["erros"] = erros;
        r_.ensaio["linhas"] = r_.linhas_confirmadas;
        r_.ensaio["saiu_do_modo"] = saiu && reiniciou;
        if (parar) {
            r_.linha = prox ? linhas_[prox - 1].numero : 0;
            return falhar("parado", "Você parou o ensaio na linha " + std::to_string(r_.linha) + ".");
        }
        if (!(saiu && reiniciou))
            return falhar("ensaio", "O ensaio terminou, mas a máquina não confirmou a saída do modo de ensaio. Desligue e ligue a máquina antes do trabalho.");
        if (!erros.empty())
            return falhar("ensaio_erros", "O ensaio achou " + std::to_string(erros.size()) + " linha(s) que a máquina recusaria. A primeira é a " +
                                              std::to_string(erros[0]["linha"].get<int>()) + ": " + erros[0]["explicacao"].get<std::string>());
        r_.mensagem = "Ensaio sem nenhum problema: a máquina aceitou as " + std::to_string(r_.linhas_confirmadas) + " linhas.";
        return true;
    }

    // ------------------------------------------------------------------ Marlin
    std::string com_soma(long n, const std::string &cmd)
    {
        std::string s = "N" + std::to_string(n) + " " + cmd;
        uint8_t cs = 0;
        for (char c : s) cs ^= uint8_t(c);
        return s + "*" + std::to_string(cs) + "\n";
    }

    bool rodar_marlin()
    {
        std::string l;
        bool vivo = false;
        double fim = t_.agora_s() + o_.espera_boas_vindas_s;
        while (t_.agora_s() < fim && ler_.linha(fim - t_.agora_s(), l)) {
            if (l == "start" || comeca(l, "echo:") || comeca(l, "Marlin")) vivo = true;
            if (vivo) { while (ler_.linha(0.2, l)) {} break; }
        }
        escrever(com_soma(0, "M110 N0"));
        std::vector<std::string> ls;
        if (!esperar_ok(3, &ls) && !vivo)
            return falhar("sem_resposta", "A máquina não respondeu (" + t_.descricao() +
                                              "). Confira se ela está ligada, o cabo e a velocidade da porta.");
        ls.clear();
        escrever(com_soma(1, "M115"));
        if (esperar_ok(3, &ls))
            for (auto &x : ls)
                if (comeca(x, "FIRMWARE_NAME:")) r_.maquina["versao"] = x.substr(14);
        avisar({{"evento", "conectado"}, {"conexao", t_.descricao()}, {"maquina", r_.maquina}});
        if (o_.so_conferir) return true;
        if (o_.ensaio)
            return falhar("sem_ensaio", "Esta placa (Marlin) não tem modo de ensaio: ela moveria a cabeça de verdade. "
                                        "A conferência do Filuna no computador já foi feita; para ensaiar, use o envio com a potência zerada.");
        // Uma linha por vez. Cada uma vai com número e soma de conferência; se chegar com
        // defeito a máquina pede "Resend" e mandamos de novo.
        struct Pendente { long n = 0; std::string txt; long idx = -1; } pend;
        long n = 2;
        size_t prox = 0;
        std::deque<std::string> extras;   // comandos nossos (desligar o laser na pausa)
        bool esperando = false, reenviar = false, pausa = false, fim_pedido = false, laser_aceso = false;
        std::string modo_laser = "M3", ultimo_s = "0";
        double ultimo_progresso = -1e9;
        ler_.marcar();
        auto mandar = [&](const std::string &txt, long idx) {
            pend = {n++, txt, idx};
            escrever(com_soma(pend.n, pend.txt));
            esperando = true;
        };
        for (;;) {
            if (!esperando) {
                if (!extras.empty()) { std::string e = extras.front(); extras.pop_front(); mandar(e, -1); }
                else if (!pausa && prox < linhas_.size()) {
                    const std::string &t = linhas_[prox].texto;
                    bool tem;
                    double s = valor(t, 'S', tem);
                    if (tem) ultimo_s = num(s, 1);
                    if (comeca(t, "M3") || comeca(t, "M4")) { laser_aceso = true; modo_laser = t.substr(0, 2); }
                    if (comeca(t, "M5")) laser_aceso = false;
                    mandar(t, long(prox));
                    ++prox;
                } else if (prox >= linhas_.size() && !fim_pedido) {
                    fim_pedido = true;
                    mandar("M400", -2); // só confirma quando os movimentos acabarem
                }
            }
            if (o_.comando) {
                std::string c = o_.comando();
                if (c == "parar") {
                    escrever("M112\n"); // parada de emergência (a placa obedece na hora)
                    r_.linha = linhas_.empty() ? 0 : linhas_[prox ? prox - 1 : 0].numero;
                    return falhar("parado", "Você parou o trabalho (parada de emergência). Desligue e ligue a máquina antes do próximo.");
                }
                if (c == "pausar" && !pausa) {
                    pausa = true;
                    if (laser_aceso) extras.push_back("M5");
                    avisar({{"evento", "pausado"}});
                }
                if (c == "continuar" && pausa) {
                    pausa = false;
                    if (laser_aceso) extras.push_back(modo_laser + " S" + ultimo_s);
                    avisar({{"evento", "continuando"}});
                }
            }
            std::string l;
            if (!ler_.linha(0.05, l)) {
                if (esperando && t_.agora_s() - ler_.ultima_resposta() > o_.sem_resposta_s)
                    return falhar("sem_resposta", "A máquina parou de responder no meio do trabalho.");
                continue;
            }
            if (comeca(l, "Resend:")) {
                reenviar = true;
                if (pend.idx >= 0) aviso("A linha " + std::to_string(linhas_[size_t(pend.idx)].numero) + " chegou com defeito e foi mandada de novo.");
                continue;
            }
            if (l == "ok" || comeca(l, "ok ")) {
                if (reenviar) { reenviar = false; escrever(com_soma(pend.n, pend.txt)); continue; }
                if (!esperando) continue;
                esperando = false;
                if (pend.idx == -2) return true;
                if (pend.idx >= 0) ++r_.linhas_confirmadas;
                double agora = t_.agora_s();
                if (agora - ultimo_progresso > 0.5) {
                    ultimo_progresso = agora;
                    avisar({{"evento", "progresso"}, {"linha", r_.linhas_confirmadas}, {"total", r_.total_linhas},
                            {"pct", std::round(1000.0 * r_.linhas_confirmadas / std::max(1, r_.total_linhas)) / 10},
                            {"tempo_s", std::round(agora - inicio_)}});
                }
                continue;
            }
            if (comeca(l, "echo:busy")) continue; // "ainda trabalhando": a conexão está viva
            if (comeca(l, "Error:") && (l.find("checksum") != std::string::npos || l.find("Line Number") != std::string::npos)) continue;
            if (comeca(l, "Error:") || l.find("Printer halted") != std::string::npos || l.find("stopped") != std::string::npos) {
                r_.linha = pend.idx >= 0 ? linhas_[size_t(pend.idx)].numero : 0;
                return falhar("alarme", "A máquina parou com erro: " + l.substr(l.find(':') + 1));
            }
            if (comeca(l, "echo:Unknown command")) {
                if (pend.idx >= 0) aviso("A máquina não conhece o comando da linha " + std::to_string(linhas_[size_t(pend.idx)].numero) + " e pulou ele.");
                continue;
            }
        }
    }

    Transporte &t_;
    const Machine &m_;
    const OpcoesEnvio &o_;
    Leitor ler_;
    ResultadoEnvio r_;
    std::vector<Linha> linhas_;
    std::map<int, double> ajustes_;
    Estado estado_;
    int rx_ = 0, blocos_ = 0;
    double fator_s_ = 1;
    bool travada_ = false;
    double inicio_ = 0;
};

} // namespace

ResultadoEnvio enviar_gcode(Transporte &t, const std::string &gcode, const Machine &m, const OpcoesEnvio &o)
{
    Envio e(t, m, o);
    return e.rodar(gcode);
}

} // namespace filuna::cam
