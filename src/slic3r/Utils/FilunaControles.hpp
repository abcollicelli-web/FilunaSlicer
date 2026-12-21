#pragma once

// Filuna — lista de controles da tela por motor de rede (agente), num lugar só, sem wx e sem tela.
// Plano FILUNA/MOTOR-ORCA-SEGUNDO-PLANO.md, seção 3.3 e etapas E0/E1.
//
// E0 (2.5.120): CONTROLES, gcode_moonraker, CONTROLES_PADRAO, controles_do_agente e SO_IMPRIMINDO foram movidos sem
// mudança de GUI/FilunaDispositivos.cpp (as funções só ganharam "inline" por estarem num cabeçalho); lista_do_cartao
// repete a regra que o cartão usava (padrão + sistema de cores ganha carregar/descarregar; os "só imprimindo" vão
// para controles_impressao quando parada). Testes: tests/slic3rutils/test_filuna_controles.cpp, tag [FilunaControles].
//
// E1 (2.5.120, atrás da chave "motor_unico" do FilunaChaves): CONTROLES_HONESTOS, TODOS e Lista::nao_existem. Com a
// chave desligada (honesto = false) tudo sai exatamente como na 2.5.119.
//
// Quem usa: GUI/FilunaDispositivos.cpp (card e controle). Na E2, o Despachante.

#include <algorithm>
#include <cctype>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

namespace Slic3r { namespace Filuna { namespace Controles {

// Controles que cada motor de rede sabe executar na impressora (a tela só mostra os que existem).
// CC2: métodos do SDK Elegoo-Link (1026 home, 1027 mover, 1028 temperatura, 1029 luz, 1030 ventiladores, 1031
// velocidade, 2001/2002 carregar/descarregar pelo Canvas, 1007 parada). Anycubic Modo LAN: print/update e light/control.
const std::map<std::string, std::vector<std::string>> CONTROLES = {
    {"filuna_elegoo_cc2", {"bico", "mesa", "home", "mover", "luz", "ventilador", "ventilador_aux", "ventilador_caixa", "velocidade",
                           "carregar", "descarregar", "emergencia", "arquivos"}},
    {"filuna_anycubic_lan", {"bico", "mesa", "home", "mover", "luz", "ventilador", "ventilador_aux", "ventilador_caixa", "velocidade",
                             "carregar", "descarregar", "secar", "arquivos"}},
    // Klipper/Moonraker (Snapmaker U1, Qidi, Creality K): G-code pelo Moonraker (ver gcode_moonraker)
    {"snapmaker", {"bico", "mesa", "home", "mover", "ventilador", "velocidade", "emergencia"}},
    {"qidi", {"bico", "mesa", "home", "mover", "ventilador", "velocidade", "emergencia"}},
    {"crealityprint", {"bico", "mesa", "home", "mover", "ventilador", "velocidade", "emergencia"}},
    {"moonraker", {"bico", "mesa", "home", "mover", "ventilador", "velocidade", "emergencia"}},
};

// Controle da tela -> G-code do Klipper (o agente Moonraker executa "gcode_line" pelo /printer/gcode/script).
inline std::string gcode_moonraker(const nlohmann::json& f)
{
    const std::string tipo = f.value("command", std::string());
    if (tipo == "bico")
        return "M104 S" + std::to_string(f.value("valor", 0));
    if (tipo == "mesa")
        return "M140 S" + std::to_string(f.value("valor", 0));
    if (tipo == "home") {
        std::string g = "G28";
        for (char e : f.value("eixos", std::string("xyz")))
            g += std::string(" ") + char(std::toupper(static_cast<unsigned char>(e)));
        return f.value("eixos", std::string("xyz")) == "xyz" ? std::string("G28") : g;
    }
    if (tipo == "mover") {
        const std::string e = f.value("eixo", std::string("x"));
        std::ostringstream g;
        g << "G91\nG1 " << char(std::toupper(static_cast<unsigned char>(e[0]))) << f.value("distancia", 0.0) << " F" << (e == "z" ? 600 : 3000)
          << "\nG90";
        return g.str();
    }
    if (tipo == "ventilador")
        return "M106 S" + std::to_string(f.value("valor", 0) * 255 / 100);
    if (tipo == "velocidade") { // 0 silencioso, 1 padrão, 2 esporte, 3 turbo (mesma escala da Bambu)
        static const int pct[] = {50, 100, 124, 166};
        return "M220 S" + std::to_string(pct[std::max(0, std::min(3, f.value("valor", 1)))]);
    }
    if (tipo == "emergencia")
        return "M112";
    return std::string();
}

// Marcas sem tabela própria acima falam os comandos padrão do programa (os mesmos do painel nativo): Bambu
// (LAN ou conta), Snapmaker, QIDI, Creality, Klipper/Moonraker. Para elas os controles saem pelos comandos do
// MachineObject, numa regra só — marca nova que fale o padrão já nasce com controles.
const std::vector<std::string> CONTROLES_PADRAO = {"bico", "mesa", "home", "mover", "luz", "ventilador", "ventilador_aux",
                                                   "ventilador_caixa", "velocidade"};

inline const std::vector<std::string>& controles_do_agente(const std::string& agente)
{
    auto it = CONTROLES.find(agente);
    return it != CONTROLES.end() ? it->second : CONTROLES_PADRAO;
}

// Controles que o protocolo da marca só aceita com uma impressão em andamento. Parada, a tela não os oferece
// (e diz por quê) em vez de mostrar um botão que a impressora ignora.
// Anycubic Modo LAN: a velocidade vai por print/update, que só vale durante o trabalho. Parada, a impressora aceita
// aquecimento (tempature/set), ventiladores (fan/setSpeed), eixos (axis/move) e carregar/descarregar (feedFilament).

const std::map<std::string, std::vector<std::string>> SO_IMPRIMINDO = {
    {"filuna_anycubic_lan", {"velocidade"}},
};

// E1 (chave motor_unico): a tabela honesta. Igual a CONTROLES, mais as marcas cujo agente devolve sucesso sem fazer
// nada nos controles (Utils/FilunaFlashforgeAgent.cpp, FilunaPrusaLinkAgent.cpp, FilunaElegooSDCPAgent.cpp,
// OrcaPrinterAgent.cpp): lista vazia. Para elas a tela mostra só Pausar/Continuar/Parar (que funcionam) e a linha
// "Não existe nesta impressora: ...". Bambu/bbl continuam no padrão (sem entrada aqui).
const std::map<std::string, std::vector<std::string>> CONTROLES_HONESTOS = [] {
    std::map<std::string, std::vector<std::string>> m = CONTROLES;
    m["filuna_flashforge_lan"] = {};
    m["filuna_prusalink"]      = {};
    m["filuna_elegoo_sdcp"]    = {};
    m["orca"]                  = {};
    return m;
}();

// O que a tela sabe desenhar no painel "Controles da impressora" (e a ordem da linha "Não existe nesta impressora").
const std::vector<std::string> TODOS = {"bico",           "mesa",             "home",       "mover",    "luz",        "ventilador",
                                        "ventilador_aux", "ventilador_caixa", "velocidade", "carregar", "descarregar"};

struct Lista
{
    std::vector<std::string> controles;           // botões que a tela mostra agora
    std::vector<std::string> controles_impressao; // existem, mas só durante uma impressão
    std::vector<std::string> nao_existem;         // E1: só com honesto = true e agente com entrada em CONTROLES_HONESTOS
};

// A lista do cartão (GUI/FilunaDispositivos.cpp, card). honesto = false é a regra da 2.5.119 sem mudança.
inline Lista lista_do_cartao(const std::string& agente, bool tem_cores, bool imprimindo, bool honesto = false)
{
    const std::map<std::string, std::vector<std::string>>& tabela = honesto ? CONTROLES_HONESTOS : CONTROLES;
    auto ctl = tabela.find(agente);
    Lista r;
    auto so = SO_IMPRIMINDO.find(agente);
    std::vector<std::string> lista = ctl != tabela.end() ? ctl->second : CONTROLES_PADRAO;
    if (ctl == tabela.end() && tem_cores) { // padrão + sistema de cores: carregar/descarregar
        lista.push_back("carregar");
        lista.push_back("descarregar");
    }
    for (const std::string& k : lista) {
        const bool precisa = so != SO_IMPRIMINDO.end() && std::find(so->second.begin(), so->second.end(), k) != so->second.end();
        (precisa && !imprimindo ? r.controles_impressao : r.controles).push_back(k);
    }
    if (honesto && ctl != tabela.end())
        for (const std::string& k : TODOS)
            if (std::find(r.controles.begin(), r.controles.end(), k) == r.controles.end() &&
                std::find(r.controles_impressao.begin(), r.controles_impressao.end(), k) == r.controles_impressao.end())
                r.nao_existem.push_back(k);
    return r;
}

}}} // namespace Slic3r::Filuna::Controles
