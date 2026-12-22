#pragma once

// Filuna — regras puras da tela única (sem wx, sem rede, sem agente), testadas em tests/slic3rutils/test_filuna_tela.cpp.
// Plano FILUNA/MOTOR-ORCA-SEGUNDO-PLANO.md, seção 13 ("Juntar a tela", 2.5.120).
//
// - agente_da_marca / modulo_do_agente: qual motor de rede cada modelo usa (13.1).
// - distancia_bambu: o sinal do mover na Bambu i3 (13.4).
// - resultado_*: o resultado de um controle, do jeito de cada agente, numa forma só para a tela (13.3):
//   {"estado", "texto", "fim"}; estado = esperando | feito | enviado | recusou | incerto | sem_resposta | sem_conexao |
//   nao_existe. O texto é português simples e nunca leva número de código (sem_codigo).
// - print_host_vale: o endereço do perfil só vence a impressora conectada quando é de verdade (13.8).
// - aviso_controles: aviso fixo de um modelo (Qidi X-Max 4: ventilador da câmara x aquecedor).
//
// Quem usa: GUI/FilunaDispositivos.cpp (preparar, conectar, card, controle, resultado), GUI/FilunaImpressao.cpp
// (host_da_conectada).

#include <algorithm>
#include <cctype>
#include <map>
#include <regex>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

namespace Slic3r { namespace Filuna { namespace Tela {

// ---------------------------------------------------------------------------------------------------------------
// 13.1 Roteamento

// módulo do catálogo -> agente de rede da marca (ids em NetworkAgentFactory::register_all_agents). A Elegoo é decidida
// pelo modelo (agente_da_marca).
inline const std::map<std::string, std::string>& AGENTE_DA_MARCA()
{
    static const std::map<std::string, std::string> m = {
        {"anycubic", "filuna_anycubic_lan"}, // Modo LAN de fábrica (porta 18910 + MQTT/TLS); Moonraker só existe com Rinkhals
        {"bambu", "filuna_bambu_lan"},       // LAN aberto (MQTT/FTPS), sem plug-in fechado
        {"creality", "crealityprint"},
        {"elegoo", "filuna_elegoo_cc2"}, // Centauri Carbon 2 / Centauri 2; o resto da Elegoo: ver agente_da_marca
        {"flashforge", "filuna_flashforge_lan"},
        {"qidi", "qidi"},
        {"prusa", "filuna_prusalink"},
        {"snapmaker", "snapmaker"},
    };
    return m;
}

inline std::string minusculas(std::string s)
{
    for (auto& c : s)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

// Elegoo pelo nome do modelo (mesma regra do classify_printer_model do ElegooLink do Orca, Utils/ElegooLink.cpp):
// Centauri que termina em 2 (Centauri 2, Centauri Carbon 2) ou "CC2" = CC2 (MQTT); outra Centauri = SDCP;
// Neptune 4 (4, 4 Pro, 4 Plus, 4 Max) e OrangeStorm Giga = Klipper/Moonraker; o resto (Neptune 1/2/3/X) = sem rede.
inline std::string agente_elegoo(std::string m)
{
    while (!m.empty() && std::isspace(static_cast<unsigned char>(m.back())))
        m.pop_back();
    const bool centauri = m.find("Centauri") != std::string::npos;
    if (m.find("CC2") != std::string::npos || (centauri && !m.empty() && m.back() == '2'))
        return "filuna_elegoo_cc2";
    if (centauri)
        return "filuna_elegoo_sdcp";
    if (m.find("Neptune 4") != std::string::npos || m.find("OrangeStorm") != std::string::npos)
        return "moonraker";
    return "orca"; // Marlin sem rede: a tela não mostra controles
}

inline std::string agente_da_marca(const std::string& modulo_id, const std::string& modelo)
{
    const std::string id = minusculas(modulo_id);
    if (id == "elegoo")
        return agente_elegoo(modelo);
    auto it = AGENTE_DA_MARCA().find(id);
    return it == AGENTE_DA_MARCA().end() ? std::string("orca") : it->second;
}

// O caminho de volta: de que módulo do catálogo é esta impressora? ("" = desconhecido). O "moonraker" só é da Elegoo
// quando o modelo é uma Neptune 4/OrangeStorm (o Klipper genérico não tem módulo).
inline std::string modulo_do_agente(const std::string& agente, const std::string& modelo)
{
    if (agente == "filuna_elegoo_sdcp" || agente == "filuna_elegoo_cc2")
        return "elegoo";
    if (agente == "moonraker")
        return agente_elegoo(modelo) == "moonraker" ? "elegoo" : std::string();
    for (const auto& [mid, ag] : AGENTE_DA_MARCA())
        if (ag == agente)
            return mid;
    return {};
}

// ---------------------------------------------------------------------------------------------------------------
// 13.4 Bambu: o agente segue o painel da Bambu, que inverte Y e Z em máquina que não é CoreXY (A1, A1 mini, A2L). A tela
// usa a coordenada da máquina ("Z +" = afastar bico e mesa, igual ao Klipper). Aqui se desfaz a inversão do agente:
// na A1, "Z +" (+10) vira -10 para o agente, que inverte de novo e manda G1 Z+10 (o bico sobe).
inline double distancia_bambu(const std::string& eixo, double distancia, bool core_xy)
{
    const std::string e = minusculas(eixo);
    return (!core_xy && (e == "y" || e == "z")) ? -distancia : distancia;
}

// ---------------------------------------------------------------------------------------------------------------
// 13.3 Resultado de um controle

// Tira número de código de uma frase para a tela ("… (código 1009)", "(-7010)", "[código 0x0500400E]").
inline std::string sem_codigo(std::string t)
{
    static const std::regex padroes[] = {
        std::regex(R"(\s*\((?:c(?:o|ó)digo|code|cod\.?)\s*[^)]*\))", std::regex::icase),
        std::regex(R"(\s*\[(?:c(?:o|ó)digo|code)[^\]]*\])", std::regex::icase),
        std::regex(R"(\s*\(\s*-?(?:0x)?[0-9a-fA-F]+\s*\))"),
        std::regex(R"(\s*(?:c(?:o|ó)digo|code)\s+-?(?:0x)?[0-9a-fA-F]+)", std::regex::icase),
    };
    for (const auto& r : padroes)
        t = std::regex_replace(t, r, "");
    while (!t.empty() && std::isspace(static_cast<unsigned char>(t.back())))
        t.pop_back();
    return t;
}

inline bool estado_final(const std::string& estado) { return estado != "esperando"; }

// Frase da tela para cada estado. motivo vem do agente (já em português simples).
inline std::string texto_do_estado(const std::string& estado, const std::string& motivo_bruto)
{
    const std::string motivo = sem_codigo(motivo_bruto);
    if (estado == "esperando")
        return "Pedido enviado — esperando a impressora…";
    if (estado == "feito")
        return "Feito.";
    if (estado == "enviado")
        return "Enviado. A impressora não confirma quando termina.";
    if (estado == "recusou") {
        if (motivo.empty())
            return "A impressora recusou o comando. Olhe a tela dela para ver o motivo.";
        if (motivo.rfind("A impressora recusou", 0) == 0)
            return motivo;
        return "A impressora recusou: " + motivo;
    }
    if (estado == "incerto")
        return motivo.empty() ? "A impressora respondeu, mas não disse se fez. Confira na tela dela." : motivo;
    if (estado == "sem_conexao")
        return "A impressora não está conectada agora. Confira se ela está ligada e na rede.";
    if (estado == "nao_existe")
        return "Este controle não existe nesta impressora.";
    return "A impressora não respondeu. Confira na tela dela."; // sem_resposta e qualquer outro
}

inline nlohmann::json resultado(const std::string& estado, const std::string& motivo = std::string())
{
    return {{"estado", estado}, {"texto", texto_do_estado(estado, motivo)}, {"fim", estado_final(estado)}};
}

// Klipper/Qidi/Snapmaker (MoonrakerPrinterAgent::resultado_do_pedido): {} (ainda não guardado), {"estado":"esperando"} ou
// {"estado": "feito"|"recusou"|"sem_resposta"|"sem_conexao"|"nao_existe", "motivo"}.
inline nlohmann::json resultado_klipper(const nlohmann::json& r)
{
    if (!r.is_object() || r.empty())
        return resultado("esperando");
    const std::string e = r.value("estado", std::string("esperando"));
    const std::string m = r.value("motivo", std::string());
    if (e == "feito" || e == "recusou" || e == "sem_resposta" || e == "sem_conexao" || e == "nao_existe" || e == "esperando")
        return resultado(e, m);
    return resultado(r.value("ok", false) ? "feito" : "recusou", m);
}

// CC2 (FilunaElegooCC2Agent::resultados): lista [{"pedido": n, "controle", "estado", "motivo", "codigo"}], mais novo
// primeiro. Estados do agente: esperando, feito, recusou, incerto, sem_resposta, sem_conexao.
inline nlohmann::json resultado_cc2(const nlohmann::json& lista, long long pedido)
{
    if (lista.is_array())
        for (const auto& x : lista)
            if (x.is_object() && x.value("pedido", -1LL) == pedido)
                return resultado(x.value("estado", std::string("esperando")), x.value("motivo", std::string()));
    return resultado("sem_resposta");
}

// Flashforge (FilunaFlashforgeAgent::resultado_de): estado feito | aceito | conferindo | recusado | sem_resposta |
// sem_confirmacao | nao_existe; motivo em português.
inline nlohmann::json resultado_flashforge(const std::string& estado, const std::string& motivo)
{
    if (estado == "feito")
        return resultado("feito");
    if (estado == "aceito")
        return resultado("enviado");
    if (estado == "conferindo" || estado.empty())
        return resultado("esperando");
    if (estado == "recusado")
        return resultado("recusou", motivo);
    if (estado == "sem_confirmacao")
        return resultado("incerto", motivo.empty() ? "A impressora aceitou, mas não mostrou a mudança. Confira na tela dela." : motivo);
    if (estado == "nao_existe")
        return resultado("nao_existe");
    return resultado("sem_resposta");
}

// CC1/Centauri pelo SDCP (FilunaElegooSDCPAgent::resultado_de): {"pedido","ok","motivo","em"}; o agente já esperou a
// resposta (até 3 s) antes de voltar.
inline nlohmann::json resultado_sdcp(const nlohmann::json& u, int retorno)
{
    if (retorno == -7010)
        return resultado("nao_existe");
    if (!u.is_object() || u.empty())
        return resultado(retorno == 0 ? "enviado" : "sem_resposta");
    if (u.value("ok", false))
        return resultado("feito");
    const std::string m = u.value("motivo", std::string());
    if (m.find("não respondeu") != std::string::npos)
        return resultado("sem_resposta");
    return resultado("recusou", m);
}

// Creality (CrealityPrintAgent::ultimo_resultado): pronto=false enquanto espera; ok e confirmado (só o Moonraker confirma;
// o canal 9999 não).
inline nlohmann::json resultado_creality(bool pronto, bool ok, bool confirmado, const std::string& motivo)
{
    if (!pronto)
        return resultado("esperando");
    if (ok)
        return resultado(confirmado ? "feito" : "enviado");
    return resultado("recusou", motivo);
}

// PrusaLink (FilunaPrusaLinkAgent::ultimo_resultado): http 0 = sem resposta; -1 = nada foi enviado.
inline nlohmann::json resultado_prusa(bool ok, int http, const std::string& motivo)
{
    if (ok)
        return resultado("feito");
    if (http == 0)
        return resultado("sem_resposta");
    return resultado("recusou", motivo);
}

// Bambu LAN (FilunaBambuLanAgent::resposta_de, 2.5.121 / pendência E3): o comando do painel sai pelo MachineObject com
// sequence_id; a impressora devolve o mesmo sequence_id com result success/fail. Um controle pode sair em mais de uma
// mensagem (a luz manda chamber_light e chamber_light2; a impressora com uma luz só pode recusar ou calar a segunda).
// total = quantas mensagens saíram; respondidas = quantas já voltaram; aceitas = quantas voltaram com success;
// motivo = a frase da primeira recusa (RespostaComando::texto(), já em português, sem código).
// Regra: uma aceita basta (feito); recusou só quando todas voltaram e nenhuma foi aceita; senão esperando (o prazo do
// pedido vira sem_resposta). confirma_fim: true quando o success quer dizer que já está feito (temperatura alvo, luz,
// ventilador, velocidade); false quando a impressora só aceitou e continua mexendo (home, mover, carregar,
// descarregar) -- aí a tela diz "Enviado".
inline nlohmann::json resultado_bambu(int total, int respondidas, int aceitas, const std::string& motivo, bool confirma_fim)
{
    if (aceitas > 0 || total <= 0)
        return resultado(confirma_fim && aceitas > 0 ? "feito" : "enviado");
    if (respondidas >= total)
        return resultado("recusou", motivo);
    return resultado("esperando");
}

// Bambu: o sucesso do comando quer dizer "já está feito"? (ver resultado_bambu)
inline bool bambu_confirma_fim(const std::string& tipo)
{
    return !(tipo == "home" || tipo == "mover" || tipo == "carregar" || tipo == "descarregar");
}

// ---------------------------------------------------------------------------------------------------------------
// 2.5.121 (defeito 8): a impressora ativa que cai continua lembrada. O programa (GUI_App, DevManager) tira a seleção
// quando a conexão cai; antes disso o Filuna perdia qual era a impressora do cartão aberto e a tela respondia "Abra o
// cartão da impressora antes de comandar" (9 de 14 erros). Regra:
// - escolhida(dev): o cliente abriu o cartão (selecionar/conectar) -> lembra essa.
// - viu_selecionada(dev): a seleção que o programa tem agora (vazio = nenhuma). Outra impressora selecionada passa a
//   ser a lembrada; seleção vazia NÃO apaga (é a queda).
// - removida(dev): o cliente excluiu a impressora (ou o suporte a esqueceu) -> só aí a lembrada é apagada.
// - caiu(sel): há lembrada e o programa está sem seleção.
// - religar_agora(sel, ligada, agora_s): caiu e o acompanhamento em segundo plano já vê a impressora ligada ->
//   religar; no máximo uma tentativa a cada 30 s (a tentativa que falha não vira janela).
class SelecaoLembrada
{
public:
    void escolhida(const std::string& dev)
    {
        if (dev != m_dev)
            m_ultima_tentativa = 0;
        m_dev = dev;
    }
    void viu_selecionada(const std::string& dev)
    {
        if (!dev.empty())
            escolhida(dev);
    }
    void removida(const std::string& dev)
    {
        if (!dev.empty() && dev == m_dev) {
            m_dev.clear();
            m_ultima_tentativa = 0;
        }
    }
    const std::string& dev() const { return m_dev; }
    bool caiu(const std::string& selecionada) const { return !m_dev.empty() && selecionada.empty(); }
    bool religar_agora(const std::string& selecionada, bool lembrada_ligada, long long agora_s)
    {
        if (!caiu(selecionada) || !lembrada_ligada)
            return false;
        if (m_ultima_tentativa != 0 && agora_s - m_ultima_tentativa < 30)
            return false;
        m_ultima_tentativa = agora_s;
        return true;
    }

private:
    std::string m_dev;
    long long   m_ultima_tentativa = 0;
};

// Frase de controle()/comando() quando não há impressora selecionada. A lembrada que caiu não é "abra o cartão": o
// cartão está aberto, a impressora é que saiu da rede.
inline std::string texto_sem_selecao(bool e_a_lembrada, bool ja_voltou)
{
    if (!e_a_lembrada)
        return "Abra o cartão da impressora antes de comandar.";
    if (ja_voltou)
        return "A impressora voltou e o Filuna está ligando de novo. Tente daqui a alguns segundos.";
    return "A impressora não está conectada agora. Confira se ela está ligada e na rede; o Filuna liga de novo sozinho "
           "quando ela voltar.";
}

// Retorno imediato de um agente (send_message) que não é sucesso -> frase para a tela, sem número.
inline nlohmann::json erro_do_retorno(int retorno)
{
    if (retorno == -7010)
        return {{"erro", "Este controle não existe nesta impressora."}, {"nao_existe", true}};
    if (retorno == -2 || retorno == -1)
        return {{"erro", "A impressora não está conectada agora. Confira se ela está ligada e na rede."}};
    return {{"erro", "A impressora não aceitou o comando."}};
}

// ---------------------------------------------------------------------------------------------------------------
// 13.8 Envio: o print_host do perfil só vence a impressora conectada quando é de verdade. O IP de exemplo da Creality
// (perfis de fábrica Hi e Ender-3 V3/V3 Plus 0.8) e o de um perfil de sistema que o cliente não editou não valem.
inline bool print_host_vale(const std::string& host, bool perfil_de_sistema, bool editado)
{
    if (host.empty())
        return false;
    if (host.find("172.23.209.71") != std::string::npos)
        return false;
    if (perfil_de_sistema && !editado)
        return false;
    return true;
}

// ---------------------------------------------------------------------------------------------------------------
// Aviso fixo do painel de controles por modelo ("" = nenhum). Qidi X-Max 4: o firmware desliga o aquecedor da câmara
// quando o ventilador da câmara liga (FILUNA/MARCAS/qidi.md, pedido 2).
inline std::string aviso_controles(const std::string& agente, const std::string& modelo)
{
    if (agente != "qidi")
        return {};
    std::string k;
    for (unsigned char c : modelo)
        if (std::isalnum(c))
            k.push_back(static_cast<char>(std::tolower(c)));
    if (k.find("xmax4") != std::string::npos)
        return "Nesta impressora, ligar o ventilador da câmara desliga o aquecimento da câmara.";
    return {};
}

// Controles que só saem com a confirmação do cliente (a tela pergunta e manda "confirmado": true). Aquecer a câmara só
// quando o valor é maior que zero (desligar não precisa).
inline bool precisa_confirmar(const std::string& tipo, double valor)
{
    if (tipo == "extrudar" || tipo == "recuar")
        return true;
    if (tipo == "camara")
        return valor > 0;
    return false;
}

// ---------------------------------------------------------------------------------------------------------------
// 2.5.122 (FILUNA/MARCAS/elegoo-cc2.md seção 9): estado da tela a partir do relatório no formato Bambu ("print").
// PREPARE com filuna_incerto = a impressora disse que está ocupada (ou não disse o que faz) SEM impressão em andamento:
// "ocupada", nunca "imprimindo" — a volta para "livre" disparava aviso de concluída, som e baixa no estoque. No meio de
// uma impressão o agente manda RUNNING/PAUSE (não PREPARE), então nada muda lá.
inline std::string estado_do_relatorio(const std::string& gcode_state, bool incerto)
{
    if (gcode_state == "PREPARE" && incerto)
        return "ocupada";
    if (gcode_state == "RUNNING" || gcode_state == "PREPARE" || gcode_state == "SLICING")
        return "imprimindo";
    if (gcode_state == "PAUSE")
        return "pausada";
    if (gcode_state == "FINISH")
        return "concluida";
    if (gcode_state == "FAILED")
        return "falhou";
    return "livre";
}

}}} // namespace Slic3r::Filuna::Tela
