// Filuna CAM - caminhos de trabalho gerados pelo motor.
// Copyright (C) 2026 Filuna 3D. Licença: AGPL-3.0.
#pragma once

#include <string>
#include <vector>

#include "geom.hpp"

namespace filuna::cam {

// Um trecho contínuo: a máquina vai até o começo sem trabalhar e percorre o caminho trabalhando.
struct Cut {
    Path path;
    // Laser: potência (%) do trecho que CHEGA em cada ponto. Vazio = power_pct em tudo.
    std::vector<double> power_per_pt;
    // CNC: altura Z de cada ponto. Vazio = z em tudo.
    std::vector<double> z_per_pt;
    double z = 0;
    double feed_mm_min = 1000;
    double plunge_mm_min = 300;
    double power_pct = 0;
    bool air = false;
    int layer = 0;
    int tool = 0;              // índice da ferramenta no trabalho (CNC)
    bool can_reverse = true;   // o otimizador pode inverter o sentido
    bool can_rotate = true;    // caminho fechado: pode começar em outro ponto
    bool optimize = true;      // falso: manter a ordem gerada (preenchimento, imagem)
    int group = -1;            // cortes do mesmo grupo ficam juntos (passadas da mesma peça)
    std::vector<int> must_follow; // índices (no mesmo bloco) que precisam vir antes deste
    // CNC
    double rapid_z = 1.0;      // altura até onde desce rápido antes de começar a descer cortando
    bool link_from_prev = false; // liga ao corte anterior sem subir (bolsão)
    double rpm = 0;
};

enum class Level { Info, Aviso, Erro };

// Mensagem para o cliente, em português simples, com código para o suporte.
struct Message {
    Level level = Level::Info;
    std::string code;
    std::string text;
};

struct LayerInfo {
    std::string nome, cor, operacao;
    double feed_mm_min = 0, power_pct = 0, rpm = 0;
    int passes = 1;
    std::string ferramenta;
};

struct ToolUse {
    std::string id, nome;
    double diametro_mm = 0;
    double rpm = 0;
};

struct Toolpath {
    std::vector<Cut> cuts;              // na ordem em que serão executados
    std::vector<LayerInfo> layers;
    std::vector<ToolUse> tools;
    std::vector<Message> messages;
    bool cnc = false;

    bool has_errors() const {
        for (auto &m : messages) if (m.level == Level::Erro) return true;
        return false;
    }
    void info(const std::string &c, const std::string &t) { messages.push_back({Level::Info, c, t}); }
    void aviso(const std::string &c, const std::string &t) { messages.push_back({Level::Aviso, c, t}); }
    void erro(const std::string &c, const std::string &t) { messages.push_back({Level::Erro, c, t}); }
};

} // namespace filuna::cam
