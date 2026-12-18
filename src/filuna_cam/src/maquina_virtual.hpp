// Filuna CAM - máquina virtual: imita o controlador de uma gravadora a laser ou CNC caseira
// (GRBL 1.1, grblHAL, FluidNC ou Marlin) para testar o envio sem máquina de verdade.
// Copyright (C) 2026 Filuna 3D. Licença: AGPL-3.0.
//
// Escrita a partir da documentação pública do protocolo serial do GRBL 1.1 (mensagens, códigos de
// erro e alarme, relatório de estado). Não é cópia do firmware: é um modelo simplificado que
// responde do mesmo jeito para o que um programa de envio precisa ver.
#pragma once
#include "profiles.hpp"
#include <deque>
#include <map>
#include <string>
#include <vector>

namespace filuna::cam {

// O que a máquina virtual "fez" de fato: cada trecho em que o laser ficou aceso ou a fresa
// ficou dentro do material, e os problemas que uma máquina de verdade teria tido.
struct TrechoFeito {
    double x0, y0, z0, x1, y1, z1;
    double s;          // valor de S em vigor (0..$30)
    double potencia;   // 0..1, já considerando M3/M4 e o modo laser
    bool rapido;       // G0
    double rpm;        // CNC
};

struct EventoMaquina {
    double t_s;
    std::string tipo;  // "alarme", "erro", "aviso", "pausa", "reinicio"
    std::string texto;
};

struct ConfigVirtual {
    std::string dialeto = "grbl";     // grbl, grblhal, fluidnc, marlin
    int buffer_rx = 128;              // bytes de recepção
    int blocos_planejador = 15;
    std::map<int, double> ajustes;    // $n=valor (GRBL)
    bool laser = true;
    double area_x = 400, area_y = 400, area_z = 0;
};

// Monta a configuração da máquina virtual a partir do perfil (campo "conexao" e "grbl_ajustes").
ConfigVirtual config_virtual(const Machine &m, const json &perfil);

class MaquinaVirtual {
public:
    explicit MaquinaVirtual(ConfigVirtual c);

    // Bytes que chegam do computador (cabo USB ou Wi-Fi).
    void receber(const std::string &bytes);
    // Avança o relógio da máquina (segundos simulados).
    void avancar(double dt_s);
    // Tudo o que a máquina respondeu desde a última chamada.
    std::string respostas();

    // Estado para quem quiser olhar de fora (testes e relatório).
    std::string estado() const { return estado_; }
    double tempo_s() const { return t_; }
    bool parada() const { return blocos_.empty() && linha_atual_.empty() && rx_.empty(); }
    const std::vector<TrechoFeito> &feito() const { return feito_; }
    const std::vector<EventoMaquina> &eventos() const { return eventos_; }
    int estouros_buffer() const { return estouros_; }
    int linhas_recebidas() const { return linhas_; }
    // Ensaio ($C): linhas conferidas e recusadas enquanto a máquina estava no modo de ensaio.
    int linhas_ensaio() const { return linhas_ensaio_; }
    int erros_ensaio() const { return erros_ensaio_; }
    double pos(int eixo) const { return pos_atual(eixo); }
    const ConfigVirtual &config() const { return cfg_; }
    // Desenho do que foi feito (SVG), para comparar com a prévia do trabalho.
    std::string svg_feito(const std::string &titulo) const;

private:
    struct Bloco {
        double de[3], para[3];
        double vel_mm_s;       // avanço pedido
        bool rapido = false;
        double espera_s = 0;   // G4
        bool pausa = false;    // M0 / M1
        double s = 0;
        int modo_fuso = 5;     // 3, 4 ou 5
        double duracao = 0, decorrido = 0;
        bool calculado = false;
    };
    void falar(const std::string &linha);
    void boas_vindas(bool pode_travar = true);
    void reiniciar(bool por_comando);
    void processar_rx();
    void executar_linha(const std::string &linha);
    void linha_grbl(const std::string &linha);
    void linha_marlin(const std::string &linha);
    void comando_dolar(const std::string &linha);
    void relatorio_estado();
    void alarme(int n, const std::string &texto);
    void erro(int n);
    void registrar_feito(const Bloco &b, double f0, double f1);
    void calcular_duracao(size_t i);
    double teto(int eixo) const;
    double pos_atual(int eixo) const;

    ConfigVirtual cfg_;
    std::string rx_, saida_, linha_atual_;
    std::deque<Bloco> blocos_;
    std::vector<TrechoFeito> feito_;
    std::vector<EventoMaquina> eventos_;
    std::string estado_ = "Idle";
    bool travada_ = false;      // alarme: só $X ou $H destravam
    bool segurando_ = false;    // feed hold (!) ou M0
    bool fim_programa_ = false;
    double t_ = 0;
    double p_[3] = {0, 0, 0};
    // Estado modal do G-code
    bool absoluto_ = true, polegadas_ = false;
    int movimento_ = 0;         // 0 ou 1 (2 e 3 viram retas curtas)
    double avanco_mm_min_ = 0;
    double s_ = 0;
    int modo_fuso_ = 5;
    bool ar_ = false;
    int linhas_ = 0, estouros_ = 0;
    bool pedir_estado_ = false;
    double vel_saida_ = 0;            // velocidade com que o último trecho terminou (mm/s)
    bool laser_modo_avisado_ = false, queimou_deslocamento_ = false, fresa_parada_ = false, rapido_dentro_ = false;
    long marlin_ultima_ = 0;          // última linha numerada aceita (Marlin)
    bool marlin_parada_ = false;      // M112
    double ultimo_ocupado_ = 0;
    bool conferindo_ = false;         // modo de ensaio ($C): confere sem mover nem acender
    int linhas_ensaio_ = 0, erros_ensaio_ = 0;
};

// Resumo do que a máquina virtual fez (para o relatório e os testes).
json resumo_virtual(const MaquinaVirtual &m);

// Lê "32=0,22=1" (ajustes $n da máquina virtual, para simular uma máquina mal configurada).
void aplicar_ajustes_virtuais(ConfigVirtual &c, const std::string &lista);

// Explicações em português dos códigos do GRBL (para mostrar ao cliente).
std::string explicar_erro_grbl(int n);
std::string explicar_alarme_grbl(int n);

} // namespace filuna::cam
