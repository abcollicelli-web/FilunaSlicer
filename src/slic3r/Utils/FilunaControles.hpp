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
// Juntar a tela (2.5.120, seção 13.2 do plano): listas de cada marca, SO_IMPRIMINDO_HONESTO, Extras (Flashforge pelo
// /detail, Qidi pelo modelo, Klipper pelos objetos do Klipper), controle_permitido e so_imprimindo.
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

// E1 (chave motor_unico): a tabela honesta. Igual a CONTROLES, mais as marcas cujo agente devolvia sucesso sem fazer
// nada nos controles. 2.5.120 "juntar a tela" (FILUNA/MOTOR-ORCA-SEGUNDO-PLANO.md, seção 13.2): cada marca passou a ter
// a lista do próprio documento (FILUNA/MARCAS/*.md). Flashforge, Qidi e Klipper completam a lista com o que a
// impressora conectada tem (Extras). Bambu/bbl continuam no padrão (sem entrada aqui).
// Comuns do Klipper: o G-code de gcode_moonraker que todo Klipper entende.
const std::vector<std::string> KLIPPER_COMUNS = {"bico", "mesa", "home", "mover", "ventilador", "velocidade", "emergencia"};

const std::map<std::string, std::vector<std::string>> CONTROLES_HONESTOS = [] {
    std::map<std::string, std::vector<std::string>> m = CONTROLES;
    // Flashforge: a lista vem do agente pelo /detail (FilunaFlashforgeAgent::controles_existentes), por modelo
    m["filuna_flashforge_lan"] = {};
    // PrusaLink: só pausar/continuar/parar (Controle local) e a lista de arquivos (FILUNA/MARCAS/prusa.md)
    m["filuna_prusalink"] = {"arquivos"};
    // CC1 e Centauri pelo SDCP (FILUNA/MARCAS/elegoo-cc1-sdcp.md, pedido 2)
    m["filuna_elegoo_sdcp"] = {"bico", "mesa", "luz", "ventilador", "ventilador_aux", "ventilador_caixa", "velocidade", "arquivos"};
    // Creality (FILUNA/MARCAS/creality.md, pedido A): luz pela porta 9999, o resto com espera do Moonraker
    m["crealityprint"] = {"bico", "mesa", "home", "mover", "extrudar", "recuar", "luz", "ventilador", "ventilador_aux",
                         "ventilador_caixa", "velocidade", "emergencia"};
    // Qidi, Snapmaker, Klipper genérico: comuns + o que o modelo/Klipper conectado tem (Extras)
    m["qidi"]      = KLIPPER_COMUNS;
    m["snapmaker"] = KLIPPER_COMUNS;
    m["moonraker"] = KLIPPER_COMUNS;
    m["orca"]      = {};
    return m;
}();

// "Só imprimindo" com a chave: Anycubic (velocidade), Flashforge (ventiladores e velocidade, FilunaFlashforgeAgent::
// so_imprimindo) e CC1 (velocidade). Sem a chave vale SO_IMPRIMINDO (2.5.119).
const std::map<std::string, std::vector<std::string>> SO_IMPRIMINDO_HONESTO = {
    {"filuna_anycubic_lan", {"velocidade"}},
    {"filuna_flashforge_lan", {"ventilador", "ventilador_caixa", "velocidade"}},
    {"filuna_elegoo_sdcp", {"velocidade"}},
};

// O que a tela sabe desenhar no painel "Controles da impressora" (e a ordem da linha "Não existe nesta impressora").
// 2.5.120: extrudar e recuar entram (a tela tem os botões). "camara" não entra: só aparece onde existe (Qidi).
const std::vector<std::string> TODOS = {"bico",           "mesa",       "home",     "mover",       "extrudar", "recuar", "luz",
                                        "ventilador",     "ventilador_aux", "ventilador_caixa", "velocidade", "carregar", "descarregar"};

// Controles que dependem da impressora conectada (só com a chave). substitui = a lista do agente vale no lugar da
// tabela (Flashforge); senão os itens são acrescentados à tabela (Qidi, Klipper). so_imprimindo vazio = tabela.
struct Extras
{
    bool                     substitui = false;
    std::vector<std::string> lista;
    std::vector<std::string> so_imprimindo;
};

// Klipper conectado (MoonrakerPrinterAgent::capacidades_filuna): {"luz": "SET_LED…", "ventilador_caixa": "cavity_fan",
// "ventilador_aux": …, "extrudar": true} -> controles a acrescentar, na ordem da tela.
inline std::vector<std::string> extras_do_klipper(const nlohmann::json& caps)
{
    std::vector<std::string> r;
    if (!caps.is_object())
        return r;
    if (caps.contains("extrudar")) {
        r.push_back("extrudar");
        r.push_back("recuar");
    }
    for (const char* k : {"luz", "ventilador_aux", "ventilador_caixa"})
        if (caps.contains(k))
            r.push_back(k);
    return r;
}

// A lista base de um agente com a chave (tabela honesta + Extras). Usada pelo cartão e por controle() (o que pode).
inline std::vector<std::string> honesta_do_agente(const std::string& agente, const Extras& ex, bool& tem_entrada)
{
    auto ctl    = CONTROLES_HONESTOS.find(agente);
    tem_entrada = ctl != CONTROLES_HONESTOS.end();
    if (!tem_entrada)
        return CONTROLES_PADRAO;
    std::vector<std::string> l = ex.substitui ? ex.lista : ctl->second;
    if (!ex.substitui)
        for (const std::string& k : ex.lista)
            if (std::find(l.begin(), l.end(), k) == l.end())
                l.push_back(k);
    return l;
}

struct Lista
{
    std::vector<std::string> controles;           // botões que a tela mostra agora
    std::vector<std::string> controles_impressao; // existem, mas só durante uma impressão
    std::vector<std::string> nao_existem;         // E1: só com honesto = true e agente com entrada em CONTROLES_HONESTOS
};

// A lista do cartão (GUI/FilunaDispositivos.cpp, card). honesto = false é a regra da 2.5.119 sem mudança (Extras é
// ignorado).
inline Lista lista_do_cartao(const std::string& agente, bool tem_cores, bool imprimindo, bool honesto, const Extras& ex)
{
    Lista r;
    bool                     entrada = false;
    std::vector<std::string> lista;
    if (honesto)
        lista = honesta_do_agente(agente, ex, entrada);
    else {
        auto ctl = CONTROLES.find(agente);
        entrada  = ctl != CONTROLES.end();
        lista    = entrada ? ctl->second : CONTROLES_PADRAO;
    }
    if (!entrada && tem_cores) { // padrão + sistema de cores: carregar/descarregar
        lista.push_back("carregar");
        lista.push_back("descarregar");
    }
    const std::map<std::string, std::vector<std::string>>& so_tab = honesto ? SO_IMPRIMINDO_HONESTO : SO_IMPRIMINDO;
    std::vector<std::string> so;
    if (auto it = so_tab.find(agente); it != so_tab.end())
        so = it->second;
    if (honesto && !ex.so_imprimindo.empty())
        so = ex.so_imprimindo;
    for (const std::string& k : lista) {
        const bool precisa = std::find(so.begin(), so.end(), k) != so.end();
        (precisa && !imprimindo ? r.controles_impressao : r.controles).push_back(k);
    }
    if (honesto && entrada)
        for (const std::string& k : TODOS)
            if (std::find(r.controles.begin(), r.controles.end(), k) == r.controles.end() &&
                std::find(r.controles_impressao.begin(), r.controles_impressao.end(), k) == r.controles_impressao.end())
                r.nao_existem.push_back(k);
    return r;
}

inline Lista lista_do_cartao(const std::string& agente, bool tem_cores, bool imprimindo, bool honesto = false)
{
    return lista_do_cartao(agente, tem_cores, imprimindo, honesto, Extras{});
}

// O controle pode ser pedido a este agente? (controle(): com a chave, a tabela honesta + Extras; sem, a da 2.5.119).
// "padrao" = o agente não tem entrada (comandos padrão do programa, Bambu).
inline bool controle_permitido(const std::string& agente, const std::string& tipo, bool honesto, const Extras& ex, bool& padrao)
{
    if (honesto) {
        bool                           entrada = false;
        const std::vector<std::string> l       = honesta_do_agente(agente, ex, entrada);
        padrao                                 = !entrada;
        return padrao || std::find(l.begin(), l.end(), tipo) != l.end();
    }
    auto ctl = CONTROLES.find(agente);
    padrao   = ctl == CONTROLES.end();
    return padrao || std::find(ctl->second.begin(), ctl->second.end(), tipo) != ctl->second.end();
}

// Só imprimindo (para controle() recusar com a impressora parada).
inline bool so_imprimindo(const std::string& agente, const std::string& tipo, bool honesto, const Extras& ex)
{
    std::vector<std::string> so;
    const auto&              tab = honesto ? SO_IMPRIMINDO_HONESTO : SO_IMPRIMINDO;
    if (auto it = tab.find(agente); it != tab.end())
        so = it->second;
    if (honesto && !ex.so_imprimindo.empty())
        so = ex.so_imprimindo;
    return std::find(so.begin(), so.end(), tipo) != so.end();
}

}}} // namespace Slic3r::Filuna::Controles
