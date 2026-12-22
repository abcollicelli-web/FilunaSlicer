#pragma once

// Filuna — opções do envio que dependem da marca (sem tela, para ter teste).
// Documentação: FILUNA/VIGIA-RESERVA-E-TIMELAPSE.md (parte 2, "Gravar timelapse").

#include <string>

namespace Slic3r { namespace Filuna { namespace Envio {

// O agente do Filuna desta marca já manda o pedido de timelapse à impressora (PrintParams::task_record_timelapse)?
// Só nestas a tela "Conferir antes de imprimir" mostra "Gravar timelapse". Marca nova: primeiro o agente precisa mandar
// o campo; depois entra aqui, com um caso no teste (tests/slic3rutils/test_filuna_vigia_timelapse.cpp).
inline bool agente_grava_timelapse(const std::string& agente)
{
    return agente == "filuna_bambu_lan"      // project_file: "timelapse"
        || agente == "filuna_anycubic_lan"   // "timelapse": {"status": 1}
        || agente == "filuna_elegoo_cc2"     // "delay_video"
        || agente == "filuna_elegoo_sdcp"    // "Tlp_Switch"
        || agente == "filuna_flashforge_lan"; // "timeLapseVideo"
}

// O que vai em task_record_timelapse: true só quando a marca sabe pedir E o cliente marcou. Desmarcado (o padrão) ou
// marca sem suporte: false, igual a antes da 2.5.121.
inline bool pedir_timelapse(const std::string& agente, bool cliente_marcou) { return cliente_marcou && agente_grava_timelapse(agente); }

}}} // namespace Slic3r::Filuna::Envio
