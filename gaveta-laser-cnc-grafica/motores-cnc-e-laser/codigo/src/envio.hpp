// Filuna CAM - envio do G-code para a máquina (GRBL, grblHAL, FluidNC e Marlin).
// Copyright (C) 2026 Filuna 3D. Licença: AGPL-3.0.
#pragma once
#include "conexao.hpp"
#include "profiles.hpp"

#include <functional>
#include <string>
#include <vector>

namespace filuna::cam {

struct OpcoesEnvio {
    bool destravar = false;      // manda $X se a máquina estiver travada (alarme)
    bool referenciar = false;    // manda $H (vai aos fins de curso) se a máquina estiver travada
    bool continuar_pausa_sozinho = false; // M0: continua sem esperar a pessoa (só para testes)
    bool so_conferir = false;    // conecta, lê os ajustes e confere, mas não manda o trabalho
    // Ensaio na própria máquina: liga o modo de conferência do controlador ($C no GRBL, grblHAL e
    // FluidNC), manda o trabalho inteiro sem mover nem acender nada, anota cada linha recusada e
    // desliga o modo no fim. O Marlin não tem esse modo.
    bool ensaio = false;
    double intervalo_estado_s = 0.25;
    double espera_boas_vindas_s = 2.5;
    double sem_resposta_s = 10;  // sem nenhuma resposta por este tempo = conexão perdida
    // Eventos para a tela (JSON com "evento": conectado, aviso, progresso, pausa, fim, erro).
    std::function<void(const json &)> avisar;
    // Pedido da pessoa, lido sem esperar: "pausar", "continuar", "parar" ou "".
    std::function<std::string()> comando;
};

struct ResultadoEnvio {
    bool ok = false;
    // ok, sem_resposta, ocupada, travada, modo_laser, fora_da_area, linha_longa, erro_gcode,
    // alarme, parado, conexao, reiniciou
    std::string codigo;
    std::string mensagem;        // em português, para mostrar ao cliente
    int linha = 0;               // linha do arquivo onde parou (1 = primeira)
    std::string texto_linha;
    json maquina = json::object(); // versão, tamanho do buffer, ajustes lidos
    std::vector<std::string> avisos;
    int linhas_confirmadas = 0, total_linhas = 0;
    double tempo_s = 0;
    json ensaio = nullptr;       // só no ensaio: {"linhas", "erros": [{linha, texto, codigo, explicacao}], "alarme"}
};

ResultadoEnvio enviar_gcode(Transporte &t, const std::string &gcode, const Machine &m, const OpcoesEnvio &o);

} // namespace filuna::cam
