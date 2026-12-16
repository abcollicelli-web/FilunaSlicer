// Filuna — sonda dos comandos do painel da impressora (aba Dispositivo) no agente Anycubic LAN.
// Conecta ao emulador (lab/oem_homolog/emuladores/anycubic_lan.py) ou a uma Kobra de verdade e manda, no formato
// em que o painel manda, luz ligar/desligar, carregar a entrada 3 do ACE, descarregar, extrudar e retrair.
// Imprime o retorno de cada um; o emulador grava o que chegou na impressora.
//
// sonda_anycubic_painel --ip IP
#include <chrono>
#include <cstdio>
#include <string>
#include <thread>

#include <nlohmann/json.hpp>

#include "slic3r/Utils/FilunaAnycubicLanAgent.hpp"

using namespace Slic3r;
using json = nlohmann::json;

int main(int argc, char** argv)
{
    std::string ip;
    for (int i = 1; i + 1 < argc; ++i)
        if (std::string(argv[i]) == "--ip")
            ip = argv[i + 1];
    if (ip.empty()) {
        std::fprintf(stderr, "uso: sonda_anycubic_painel --ip IP\n");
        return 2;
    }
    FilunaAnycubicLanAgent a(".");
    std::string estado;
    a.set_on_local_message_fn([&estado](std::string, std::string msg) { estado = msg; });
    PrinterConnectionParams p;
    p.host = ip;
    const int c = a.connect_printer(p);
    std::printf("conectar: %d\n", c);
    if (c != 0)
        return 1;
    std::this_thread::sleep_for(std::chrono::seconds(2));

    struct Passo { const char* nome; json cmd; };
    const Passo passos[] = {
        {"luz ligar", json{{"system", {{"command", "ledctrl"}, {"led_node", "chamber_light"}, {"led_mode", "on"}}}}},
        {"luz2 ligar (não existe na Kobra)", json{{"system", {{"command", "ledctrl"}, {"led_node", "chamber_light2"}, {"led_mode", "on"}}}}},
        {"luz desligar", json{{"system", {{"command", "ledctrl"}, {"led_node", "chamber_light"}, {"led_mode", "off"}}}}},
        {"carregar ACE entrada 3", json{{"print", {{"command", "ams_change_filament"}, {"ams_id", 0}, {"slot_id", 2}, {"target", 2},
                                                   {"curr_temp", 210}, {"tar_temp", 210}}}}},
        {"descarregar", json{{"print", {{"command", "ams_change_filament"}, {"ams_id", 0}, {"slot_id", 255}, {"target", 255}}}}},
        {"extrudar 10 mm", json{{"print", {{"command", "gcode_line"}, {"param", "M83 \nG0 E10.0 F900\n"}}}}},
        {"retrair 10 mm", json{{"print", {{"command", "gcode_line"}, {"param", "M83 \nG0 E-10.0 F900\n"}}}}},
    };
    for (const Passo& s : passos) {
        const int r = a.send_message_to_printer("", s.cmd.dump(), 0, 0);
        std::printf("%-34s retorno %d\n", s.nome, r);
        std::this_thread::sleep_for(std::chrono::milliseconds(800));
    }
    std::this_thread::sleep_for(std::chrono::seconds(2));
    const json e = json::parse(estado, nullptr, false);
    if (e.is_object() && e.contains("print")) {
        const json& pr = e["print"];
        std::printf("estado da luz no programa: %s\n", pr.contains("lights_report") ? pr["lights_report"].dump().c_str() : "(sem)");
        if (pr.contains("ams"))
            std::printf("ACE no programa: tray_now=%s\n", pr["ams"].value("tray_now", std::string("?")).c_str());
    }
    a.disconnect_printer();
    return 0;
}
