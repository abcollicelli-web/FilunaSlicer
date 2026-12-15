// Filuna — sonda do estado da Elegoo Centauri Carbon 2 durante a impressão (homologação do update 2.5.108):
// liga o FilunaElegooCC2Agent ao emulador com --roteiro, inicia a impressão e grava, segundo a segundo, o estado que o
// Filuna mostra (gcode_state, %) enquanto a impressora nivela, opera o Canvas na troca de cor, termina ou fica muda.
//
// filuna_sonda_cc2_roteiro --ip IP --serial SERIAL --codigo CODIGO --arquivo arquivo.3mf --segundos N --prova prova.json
//                          [--porta-a MQTT --porta-b HTTP --porta-c DESCOBERTA]
#include <chrono>
#include <fstream>
#include <iostream>
#include <map>
#include <mutex>
#include <string>
#include <thread>

#include <nlohmann/json.hpp>

#include "slic3r/Utils/FilunaElegooCC2Agent.hpp"

using namespace Slic3r;
using json = nlohmann::json;

int main(int argc, char** argv)
{
    std::map<std::string, std::string> a{{"--ip", "127.0.0.1"}, {"--segundos", "60"}};
    for (int i = 1; i + 1 < argc; i += 2)
        a[argv[i]] = argv[i + 1];
    auto porta = [&](const char* k, int padrao) { return (unsigned short) (a.count(k) ? std::stoi(a[k]) : padrao); };

    FilunaElegooCC2Agent agent("");
    agent.set_ports({porta("--porta-a", 1883), porta("--porta-b", 80), porta("--porta-c", 52700)});

    std::mutex mx;
    json       ultimo;
    json       conexao = json::array();
    const auto t0      = std::chrono::steady_clock::now();
    auto       agora   = [&] { return std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count(); };
    agent.set_on_local_connect_fn([&](int s, std::string, std::string m) {
        std::lock_guard<std::mutex> l(mx);
        conexao.push_back({{"t", int(agora())}, {"status", s}, {"msg", m}});
    });
    agent.set_on_local_message_fn([&](std::string, std::string m) {
        json j = json::parse(m, nullptr, false);
        if (j.is_object() && j.contains("print") && j["print"].value("command", "") == "push_status") {
            std::lock_guard<std::mutex> l(mx);
            ultimo = j["print"];
        }
    });

    PrinterConnectionParams p;
    p.dev_id   = a["--serial"];
    p.host     = a["--ip"];
    p.password = a["--codigo"];
    json prova = {{"agente", "elegoo-cc2"}, {"amostras", json::array()}};
    if (agent.connect_printer(p) != BAMBU_NETWORK_SUCCESS) {
        prova["erro"] = "não conectou";
        std::ofstream(a["--prova"]) << prova.dump(1);
        return 1;
    }
    std::this_thread::sleep_for(std::chrono::seconds(2));

    PrintParams pp{};
    pp.dev_id       = a["--serial"];
    pp.dev_ip       = a["--ip"];
    pp.password     = a["--codigo"];
    pp.filename     = a["--arquivo"];
    pp.project_name = "Filuna sonda roteiro";
    pp.plate_index  = 1;
    pp.task_use_ams = true;
    pp.ams_mapping  = "[0,1,2,3]";
    agent.start_local_print(pp, [](int, int, std::string) {}, [] { return false; });
    const auto t_inicio = agora();

    // uma amostra por segundo; grava só quando o estado ou o % mudam (e a primeira)
    std::string ant;
    for (int s = 0; s < std::stoi(a["--segundos"]); ++s) {
        std::this_thread::sleep_for(std::chrono::seconds(1));
        std::lock_guard<std::mutex> l(mx);
        const std::string gs  = ultimo.value("gcode_state", "");
        const int         pct = ultimo.value("mc_percent", -1);
        const std::string chave = gs + "/" + std::to_string(pct);
        if (chave != ant)
            prova["amostras"].push_back({{"t", int(agora() - t_inicio)}, {"gcode_state", gs}, {"mc_percent", pct}});
        ant = chave;
    }
    {
        std::lock_guard<std::mutex> l(mx);
        prova["conexao"] = conexao;
    }
    std::ofstream(a["--prova"]) << prova.dump(1);
    std::cout << prova.dump() << std::endl;
    agent.disconnect_printer();
    return 0;
}
