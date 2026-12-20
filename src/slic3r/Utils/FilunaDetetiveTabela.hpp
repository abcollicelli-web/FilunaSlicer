#pragma once

// Filuna — Detetive (2.5.118): a TABELA ÚNICA das portas e serviços que o Filuna conhece em cada marca de impressora,
// e as contas puras em cima dela (sem rede, sem tela): o que foi achado num endereço vira um MAPA simples com a marca
// provável, os serviços, por onde vêm o controle, a câmera e o arquivo, o que pede código e os problemas.
//
// O mapa é o MESMO objeto gravado na conexão da conta (conexao_json["detetive"]), devolvido às telas e mandado ao site.
// Ele nunca leva IP, MAC, número de série, nome da máquina, endereço de vídeo, código de acesso nem texto de resposta:
// `limpar` reconstrói qualquer mapa por lista branca.
//
// Regras do dono: só as portas desta tabela (nada de varrer a rede inteira), nunca contornar trava do fabricante (só
// detectar e avisar) e nunca tocar nas portas 6000, 322 e 990 da Bambu (não estão na tabela de propósito).
//
// Só <string>, <vector> e nlohmann: serve num programa de teste sem o resto do Filuna.

#include <string>
#include <vector>

#include <nlohmann/json.hpp>

namespace Slic3r { namespace Filuna { namespace Detetive {

// Uma linha da tabela. Várias linhas podem ter a mesma porta: vale a primeira que combina com a resposta.
struct Assinatura
{
    unsigned short porta;
    const char*    servico;            // id estável (lista fechada de SERVICOS)
    const char*    funcao;             // "controle" | "camera" | "arquivo" | "painel"
    const char*    marcas;             // marcas que usam, separadas por vírgula ("" = qualquer)
    const char*    sonda;              // "abre" | "http-get" | "moonraker-info" | "creality-webrtc" | "mjpeg-foto"
    const char*    caminho;            // caminho do GET de leitura ("" quando a sonda é só "abre")
    bool           precisa_codigo;     // o serviço só funciona com o código de acesso da impressora
    bool           so_se_desconectada; // só olhar quando o Filuna NÃO está conectado a esta impressora
};

// Números conferidos no código dos agentes (Utils/Filuna*Agent.cpp, CrealityPrintAgent.cpp, MoonrakerPrinterAgent.cpp):
// Moonraker 7125; Creality câmera MJPEG 8080 e WebRTC 8000; Bambu MQTT 8883; Elegoo CC2 MQTT 1883; Elegoo SDCP 3030;
// Anycubic Modo LAN 18910 e vídeo 18088; Flashforge 8898 (API) e 8899 (porta antiga de G-code); PrusaLink 80.
inline const std::vector<Assinatura>& tabela()
{
    static const std::vector<Assinatura> t = {
        {7125, "moonraker", "controle", "creality,qidi,snapmaker,klipper", "moonraker-info", "/printer/info", false, false},
        {80, "prusalink", "controle", "prusa", "http-get", "/api/version", true, false},
        {80, "octoprint", "controle", "klipper", "http-get", "/api/version", true, false},
        {80, "http", "painel", "", "http-get", "/api/version", false, false},
        {4408, "http", "painel", "", "abre", "", false, false},
        {5000, "octoprint", "controle", "klipper", "http-get", "/api/version", true, false},
        {5000, "http", "painel", "", "http-get", "/api/version", false, false},
        {8080, "mjpeg", "camera", "creality,qidi,snapmaker,klipper,anycubic", "mjpeg-foto", "/?action=snapshot", false, false},
        {8000, "creality-webrtc", "camera", "creality", "creality-webrtc", "/call/webrtc_local", false, false},
        {8883, "bambu-mqtt", "controle", "bambu", "abre", "", true, true},
        {1883, "elegoo-cc2", "controle", "elegoo", "abre", "", false, false},
        {3030, "elegoo-sdcp", "controle", "elegoo", "abre", "", false, false},
        {18910, "anycubic-lan", "controle", "anycubic", "abre", "", false, false},
        {18088, "anycubic-lan", "camera", "anycubic", "abre", "", false, false},
        {8898, "flashforge", "controle", "flashforge", "abre", "", true, false},
        {8899, "flashforge", "controle", "flashforge", "abre", "", true, false},
        {554, "rtsp", "camera", "", "abre", "", false, false},
        {8554, "rtsp", "camera", "", "abre", "", false, false},
    };
    return t;
}

// Listas fechadas (o site aceita só estes ids).
inline const std::vector<std::string>& servicos_conhecidos()
{
    static const std::vector<std::string> v = {"moonraker", "bambu-mqtt", "creality-webrtc", "mjpeg",      "rtsp",
                                               "ftps",      "elegoo-cc2", "elegoo-sdcp",     "anycubic-lan", "flashforge",
                                               "prusalink", "octoprint",  "http",            "ssh"};
    return v;
}
inline const std::vector<std::string>& funcoes_conhecidas()
{
    static const std::vector<std::string> v = {"controle", "camera", "arquivo", "painel"};
    return v;
}
// Na ordem em que aparecem no mapa.
inline const std::vector<std::string>& problemas_conhecidos()
{
    static const std::vector<std::string> v = {"nenhum_servico",        "controle_sem_resposta",         "controle_precisa_codigo",
                                               "camera_exige_senha_fabricante", "camera_sem_resposta", "camera_precisa_codigo",
                                               "camera_nao_encontrada"};
    return v;
}

// Marcas que o mapa pode levar (lista fechada, como os serviços: nada escrito por fora passa).
inline const std::vector<std::string>& marcas_conhecidas()
{
    static const std::vector<std::string> v = {"creality", "qidi",       "snapmaker", "klipper", "bambu",
                                               "elegoo",   "anycubic",   "flashforge", "prusa",  "desconhecida"};
    return v;
}

inline bool na_lista(const std::vector<std::string>& lista, const std::string& s)
{
    for (const std::string& x : lista)
        if (x == s)
            return true;
    return false;
}

// "creality,qidi" contém "qidi"?
inline bool marca_na_lista(const char* marcas, const std::string& marca)
{
    if (marca.empty())
        return false;
    const std::string l = std::string(",") + marcas + ",";
    return l.find("," + marca + ",") != std::string::npos;
}

// id do agente de rede do programa -> marca ("" quando o agente não é conhecido)
inline std::string marca_do_agente(const std::string& agente)
{
    if (agente == "crealityprint")
        return "creality";
    if (agente == "qidi")
        return "qidi";
    if (agente == "snapmaker")
        return "snapmaker";
    if (agente == "moonraker")
        return "klipper";
    if (agente == "filuna_bambu_lan" || agente == "bbl")
        return "bambu";
    if (agente == "filuna_elegoo_cc2" || agente == "filuna_elegoo_sdcp")
        return "elegoo";
    if (agente == "filuna_anycubic_lan")
        return "anycubic";
    if (agente == "filuna_flashforge_lan")
        return "flashforge";
    if (agente == "filuna_prusalink")
        return "prusa";
    return std::string();
}

// Agentes que falam com o Moonraker (Klipper): os únicos em que o Detetive pede uma foto à câmera MJPEG.
inline bool agente_moonraker(const std::string& agente)
{
    return agente == "snapmaker" || agente == "qidi" || agente == "crealityprint" || agente == "moonraker";
}

// Serviço de controle que cada agente usa ("" quando o agente não é conhecido).
inline std::string servico_do_agente(const std::string& agente)
{
    if (agente_moonraker(agente))
        return "moonraker";
    if (agente == "filuna_bambu_lan" || agente == "bbl")
        return "bambu-mqtt";
    if (agente == "filuna_elegoo_cc2")
        return "elegoo-cc2";
    if (agente == "filuna_elegoo_sdcp")
        return "elegoo-sdcp";
    if (agente == "filuna_anycubic_lan")
        return "anycubic-lan";
    if (agente == "filuna_flashforge_lan")
        return "flashforge";
    if (agente == "filuna_prusalink")
        return "prusalink";
    return std::string();
}

// Por onde o arquivo de impressão entra quando o controle é por este serviço.
inline std::string arquivo_do_servico(const std::string& servico)
{
    if (servico == "bambu-mqtt")
        return "ftps"; // a Bambu recebe o arquivo por FTPS; o Detetive não toca nessa porta, só sabe pela marca
    if (servico == "elegoo-cc2")
        return "http";
    if (servico == "moonraker" || servico == "elegoo-sdcp" || servico == "anycubic-lan" || servico == "flashforge" ||
        servico == "prusalink" || servico == "octoprint")
        return servico;
    return std::string();
}

// Serviço de câmera mais provável quando o cartão já mostra a câmera e não se sabe o tipo.
inline std::string camera_do_agente_padrao(const std::string& agente)
{
    if (agente == "filuna_bambu_lan" || agente == "bbl")
        return "rtsp";
    if (agente == "filuna_anycubic_lan")
        return "anycubic-lan";
    if (agente == "filuna_prusalink")
        return "prusalink";
    if (marca_do_agente(agente).empty())
        return std::string();
    return "mjpeg";
}

// O que o programa já sabe da impressora na hora de investigar (montado na linha da tela; a investigação não consulta
// mais nada do programa).
struct Retrato
{
    std::string dev_id;
    std::string ip;
    std::string agente;                          // id do agente de rede ("" = endereço digitado, marca não conhecida)
    bool        conectada{false};                // o agente está conectado agora
    bool        imprimindo_ou_desconhecido{true}; // imprimindo, pausada ou estado não conhecido: não sonda nada
    bool        camera_ja_no_cartao{false};      // o cartão já mostra a câmera
    std::string camera_servico;                  // tipo da câmera do cartão, quando se sabe ("creality-webrtc", "mjpeg"...)
    std::string camera_falhou;                   // "" | "exige_senha" | "sem_resposta": a tela pediu a câmera e não abriu
};

// O que a rede respondeu numa porta. A resposta serve só para classificar e é descartada em seguida.
struct Achado
{
    unsigned short porta{0};
    bool           aberta{false};
    bool           sondada{false}; // fez o GET de leitura (além de abrir a porta)
    int            status{0};      // código HTTP da resposta (0 = sem resposta)
    std::size_t    tamanho{0};     // tamanho do corpo recebido
    std::string    corpo;          // começo do corpo (no máximo 2 KB)
    std::string    cabecalho;      // cabeçalhos "Server" e "WWW-Authenticate"
};

struct Servico
{
    std::string servico;
    std::string funcao;
    int         porta{0};
    bool        aberta{false};
    bool        precisa_codigo{false};
    bool        sem_codigo_ok{false}; // respondeu e funciona sem código de acesso
};

struct Mapa
{
    std::string              marca{"desconhecida"};
    std::vector<Servico>     servicos;
    std::string              controle; // serviço por onde vai o controle ("" = não achou)
    std::string              camera;
    std::string              arquivo;
    std::vector<std::string> problemas;
    bool                     sondou{false}; // false: a impressora estava imprimindo; o mapa veio só do cartão (não vai ao JSON)
};

inline std::string minusculas(std::string s)
{
    for (char& c : s)
        if (c >= 'A' && c <= 'Z')
            c = char(c - 'A' + 'a');
    return s;
}

// A resposta combina com esta linha da tabela? `confirmada` diz se a resposta provou o serviço (não só a porta aberta).
inline bool combina(const Assinatura& a, const Achado& ac, bool& confirmada, bool& pede_codigo)
{
    confirmada  = false;
    pede_codigo = a.precisa_codigo;
    if (!ac.aberta || ac.porta != a.porta)
        return false;
    const std::string sonda   = a.sonda;
    const std::string servico = a.servico;
    if (sonda == "abre")
        return true;
    if (sonda == "moonraker-info") {
        if (!ac.sondada)
            return false;
        if (ac.status == 401 || ac.status == 403) { // Moonraker com chave de acesso ligada
            pede_codigo = true;
            return true;
        }
        confirmada = ac.status == 200 && ac.corpo.find("\"result\"") != std::string::npos &&
                     (ac.corpo.find("klippy") != std::string::npos || ac.corpo.find("hostname") != std::string::npos ||
                      ac.corpo.find("software_version") != std::string::npos);
        return confirmada;
    }
    if (sonda == "creality-webrtc") {
        confirmada = ac.sondada && ac.status == 200 && !ac.corpo.empty() && ac.corpo[0] == '{';
        return confirmada;
    }
    if (sonda == "mjpeg-foto") {
        if (!ac.sondada)
            return true; // só abriu a porta (agente que não é Moonraker): provável câmera, sem prova
        confirmada = ac.status == 200 && ac.tamanho > 500 && ac.corpo.size() >= 2 &&
                     static_cast<unsigned char>(ac.corpo[0]) == 0xFF && static_cast<unsigned char>(ac.corpo[1]) == 0xD8;
        return confirmada;
    }
    if (sonda == "http-get") {
        if (servico == "http")
            return true; // qualquer coisa aberta nesta porta é a página da impressora
        if (!ac.sondada)
            return false;
        const std::string tudo = minusculas(ac.corpo + " " + ac.cabecalho);
        if (servico == "prusalink")
            confirmada = tudo.find("prusalink") != std::string::npos || tudo.find("printer api") != std::string::npos;
        else if (servico == "octoprint")
            confirmada = tudo.find("octoprint") != std::string::npos;
        return confirmada;
    }
    return false;
}

inline bool tem_problema(const Mapa& m, const std::string& id) { return na_lista(m.problemas, id); }

// Põe os problemas na ordem da lista fechada, sem repetir.
inline void arrumar_problemas(Mapa& m)
{
    std::vector<std::string> v;
    for (const std::string& id : problemas_conhecidos())
        if (na_lista(m.problemas, id))
            v.push_back(id);
    m.problemas = v;
}

// Portas (sem repetir, na ordem da tabela) que a investigação pode olhar para este retrato. Vazio quando a impressora
// está imprimindo ou o estado não é conhecido. Com o agente conectado ficam de fora as portas de controle da marca
// dele (e as de câmera, se o cartão já mostra a câmera): para essas vale o que o cartão já sabe.
inline std::vector<unsigned short> portas_a_olhar(const Retrato& r)
{
    std::vector<unsigned short> v;
    if (r.imprimindo_ou_desconhecido)
        return v;
    const std::string marca = marca_do_agente(r.agente);
    for (const Assinatura& a : tabela()) {
        bool fora = false;
        for (const Assinatura& b : tabela()) {
            if (b.porta != a.porta)
                continue;
            const std::string f = b.funcao;
            if (b.so_se_desconectada && r.conectada)
                fora = true;
            if (r.conectada && f == "controle" && marca_na_lista(b.marcas, marca))
                fora = true;
            // ATENÇÃO (achado 7 da revisão, decidido: fica assim). O desenho v2 diz "com o agente conectado, não sondar a
            // porta de controle nem a de câmera desse agente". A de câmera só fica de fora quando o cartão JÁ mostra a
            // câmera. Conectada e SEM câmera no cartão, o Olheiro lê a porta da câmera (uma foto ou a pergunta da câmera
            // WebRTC, nunca vídeo contínuo): é essa leitura que permite achar a câmera que o agente não anunciou e
            // explicar ao cliente por que ela não aparece. Não trocar por (r.conectada || r.camera_ja_no_cartao).
            if (r.camera_ja_no_cartao && f == "camera" && marca_na_lista(b.marcas, marca))
                fora = true;
        }
        bool ja = false;
        for (unsigned short p : v)
            ja = ja || p == a.porta;
        if (!fora && !ja)
            v.push_back(a.porta);
    }
    return v;
}

// A sonda de leitura desta porta para este retrato (a primeira linha da tabela com a porta). "mjpeg-foto" só vale em
// agente Moonraker; nos outros a porta da câmera é só aberta.
inline const Assinatura* sonda_da_porta(unsigned short porta, const Retrato& r)
{
    for (const Assinatura& a : tabela())
        if (a.porta == porta) {
            static const Assinatura so_abre_8080 = {8080, "mjpeg", "camera", "", "abre", "", false, false};
            if (std::string(a.sonda) == "mjpeg-foto" && !agente_moonraker(r.agente))
                return &so_abre_8080;
            return &a;
        }
    return nullptr;
}

// O coração do Detetive: o que foi achado + o que o programa já sabia -> o mapa.
inline Mapa classificar(const std::vector<Achado>& achados, const Retrato& r)
{
    Mapa              m;
    const std::string marca_agente   = marca_do_agente(r.agente);
    const std::string servico_agente = servico_do_agente(r.agente);
    m.sondou                         = !r.imprimindo_ou_desconhecido;

    // 1. o que o cartão já sabe: o controle do agente conectado
    if (r.conectada && !servico_agente.empty())
        for (const Assinatura& a : tabela())
            if (servico_agente == a.servico && std::string(a.funcao) == "controle") {
                m.servicos.push_back({a.servico, a.funcao, int(a.porta), true, a.precisa_codigo, !a.precisa_codigo});
                break;
            }

    // 2. o que a rede respondeu, na ordem da tabela (uma linha por porta: a primeira que combina)
    std::vector<unsigned short> resolvidas;
    for (const Servico& s : m.servicos)
        resolvidas.push_back(static_cast<unsigned short>(s.porta)); // o que o cartão já disse não entra duas vezes
    for (const Assinatura& a : tabela()) {
        bool ja = false;
        for (unsigned short p : resolvidas)
            ja = ja || p == a.porta;
        if (ja)
            continue;
        for (const Achado& ac : achados) {
            if (ac.porta != a.porta)
                continue;
            bool confirmada = false, pede = false;
            if (!ac.aberta) {
                // porta fechada: só interessa quando é o controle ou a câmera da marca desta impressora
                const std::string f = a.funcao;
                if ((f == "controle" && servico_agente == a.servico) || (f == "camera" && marca_na_lista(a.marcas, marca_agente))) {
                    m.servicos.push_back({a.servico, a.funcao, int(a.porta), false, a.precisa_codigo, false});
                    resolvidas.push_back(a.porta);
                }
                break;
            }
            if (combina(a, ac, confirmada, pede)) {
                m.servicos.push_back({a.servico, a.funcao, int(a.porta), true, pede, confirmada && !pede});
                resolvidas.push_back(a.porta);
            }
            break;
        }
    }

    auto aberto = [&m](const std::string& servico, const std::string& funcao) -> const Servico* {
        for (const Servico& s : m.servicos)
            if (s.aberta && s.funcao == funcao && (servico.empty() || s.servico == servico))
                return &s;
        return nullptr;
    };
    bool algum_aberto = false;
    for (const Servico& s : m.servicos)
        algum_aberto = algum_aberto || s.aberta;
    for (const Achado& ac : achados) // porta aberta que não combinou com nada também prova que tem aparelho no endereço
        algum_aberto = algum_aberto || ac.aberta;

    // 3. marca provável: a do agente; sem agente, a do serviço mais característico que respondeu
    if (!marca_agente.empty())
        m.marca = marca_agente;
    else if (aberto("bambu-mqtt", "controle"))
        m.marca = "bambu";
    else if (aberto("creality-webrtc", "camera"))
        m.marca = "creality";
    else if (aberto("elegoo-cc2", "controle") || aberto("elegoo-sdcp", "controle"))
        m.marca = "elegoo";
    else if (aberto("anycubic-lan", "controle"))
        m.marca = "anycubic";
    else if (aberto("flashforge", "controle"))
        m.marca = "flashforge";
    else if (aberto("prusalink", "controle"))
        m.marca = "prusa";
    else if (aberto("moonraker", "controle") || aberto("octoprint", "controle"))
        m.marca = "klipper";

    // 4. rotas
    if (const Servico* s = !servico_agente.empty() ? aberto(servico_agente, "controle") : nullptr)
        m.controle = s->servico;
    else if (servico_agente.empty())
        if (const Servico* q = aberto(std::string(), "controle"))
            m.controle = q->servico;
    if (r.camera_ja_no_cartao)
        m.camera = na_lista(servicos_conhecidos(), r.camera_servico) ? r.camera_servico : camera_do_agente_padrao(r.agente);
    else {
        // câmera achada na rede: primeiro as que responderam de verdade, depois a que só abriu a porta
        const Servico* cam = nullptr;
        for (const Servico& s : m.servicos)
            if (s.aberta && s.funcao == "camera" && s.sem_codigo_ok && cam == nullptr)
                cam = &s;
        if (cam == nullptr)
            cam = aberto(std::string(), "camera");
        if (cam != nullptr)
            m.camera = cam->servico;
    }
    m.arquivo = arquivo_do_servico(m.controle);

    // 5. problemas (lista fechada)
    if (r.camera_falhou == "exige_senha")
        m.problemas.push_back("camera_exige_senha_fabricante");
    else if (r.camera_falhou == "sem_resposta")
        m.problemas.push_back("camera_sem_resposta");
    if (m.sondou) {
        if (!algum_aberto)
            m.problemas.push_back("nenhum_servico");
        else {
            if (!r.conectada && !servico_agente.empty()) {
                const Servico* c = aberto(servico_agente, "controle");
                if (c == nullptr)
                    m.problemas.push_back("controle_sem_resposta");
                else if (c->precisa_codigo)
                    m.problemas.push_back("controle_precisa_codigo");
            }
            // câmera: só quando o controle está de pé (com o controle caído, o problema é o controle)
            const bool controle_de_pe = r.conectada || aberto(servico_agente, "controle") != nullptr;
            if (!r.camera_ja_no_cartao && r.camera_falhou.empty() && controle_de_pe) {
                if (marca_agente == "bambu") {
                    if (!r.conectada)
                        m.problemas.push_back("camera_precisa_codigo");
                } else if (agente_moonraker(r.agente)) {
                    bool provada = false, porta_aberta = false;
                    for (const Servico& s : m.servicos)
                        if (s.funcao == "camera" && s.aberta)
                            provada = provada || s.sem_codigo_ok;
                    for (const Achado& ac : achados)
                        for (const Assinatura& a : tabela())
                            if (a.porta == ac.porta && std::string(a.funcao) == "camera" && marca_na_lista(a.marcas, marca_agente))
                                porta_aberta = porta_aberta || ac.aberta;
                    if (!provada)
                        m.problemas.push_back(porta_aberta ? "camera_sem_resposta" : "camera_nao_encontrada");
                }
            }
        }
    }
    arrumar_problemas(m);
    return m;
}

// Reconstrói um mapa por LISTA BRANCA: só as chaves, os ids e os tipos conhecidos passam; o resto some. Serve para o
// que vai ser gravado, mostrado e mandado ao site, e para um mapa lido de volta da conta.
inline nlohmann::json limpar(const nlohmann::json& j)
{
    using json = nlohmann::json;
    json r     = {{"v", 1},
                  {"marca", "desconhecida"},
                  {"servicos", json::array()},
                  {"rotas", {{"controle", ""}, {"camera", ""}, {"arquivo", ""}}},
                  {"problemas", json::array()}};
    if (!j.is_object())
        return r;
    if (j.contains("marca") && j["marca"].is_string()) {
        const std::string m = j["marca"].get<std::string>();
        if (na_lista(marcas_conhecidas(), m)) // lista fechada: um endereço escrito com traços ("192-168-1-50") não passa
            r["marca"] = m;
    }
    if (j.contains("servicos") && j["servicos"].is_array())
        for (const json& s : j["servicos"]) {
            if (r["servicos"].size() >= 40)
                break;
            if (!s.is_object() || !s.contains("servico") || !s["servico"].is_string() || !s.contains("funcao") || !s["funcao"].is_string())
                continue;
            const std::string id = s["servico"].get<std::string>(), fn = s["funcao"].get<std::string>();
            if (!na_lista(servicos_conhecidos(), id) || !na_lista(funcoes_conhecidas(), fn))
                continue;
            if (!s.contains("porta") || !s["porta"].is_number_integer())
                continue;
            const long long porta = s["porta"].get<long long>();
            if (porta < 1 || porta > 65535)
                continue;
            auto verdadeiro = [&s](const char* k) { return s.contains(k) && s[k].is_boolean() && s[k].get<bool>(); };
            r["servicos"].push_back({{"servico", id},
                                     {"funcao", fn},
                                     {"porta", int(porta)},
                                     {"aberta", verdadeiro("aberta")},
                                     {"precisa_codigo", verdadeiro("precisa_codigo")},
                                     {"sem_codigo_ok", verdadeiro("sem_codigo_ok")}});
        }
    if (j.contains("rotas") && j["rotas"].is_object())
        for (const char* k : {"controle", "camera", "arquivo"})
            if (j["rotas"].contains(k) && j["rotas"][k].is_string() && na_lista(servicos_conhecidos(), j["rotas"][k].get<std::string>()))
                r["rotas"][k] = j["rotas"][k].get<std::string>();
    if (j.contains("problemas") && j["problemas"].is_array())
        for (const std::string& id : problemas_conhecidos())
            for (const json& p : j["problemas"])
                if (p.is_string() && p.get<std::string>() == id) {
                    r["problemas"].push_back(id);
                    break;
                }
    return r;
}

inline nlohmann::json mapa_json(const Mapa& m)
{
    using json    = nlohmann::json;
    json servicos = json::array();
    for (const Servico& s : m.servicos)
        servicos.push_back({{"servico", s.servico},
                            {"funcao", s.funcao},
                            {"porta", s.porta},
                            {"aberta", s.aberta},
                            {"precisa_codigo", s.precisa_codigo},
                            {"sem_codigo_ok", s.sem_codigo_ok}});
    return limpar(json{{"v", 1},
                       {"marca", m.marca},
                       {"servicos", servicos},
                       {"rotas", {{"controle", m.controle}, {"camera", m.camera}, {"arquivo", m.arquivo}}},
                       {"problemas", m.problemas}});
}

// A impressora estava imprimindo (nada foi sondado): fica o mapa anterior, e só os problemas de câmera trocam pelos
// de agora. Sem mapa anterior, vale o pouco que o cartão sabe.
inline nlohmann::json juntar_sem_sonda(const nlohmann::json& anterior, const nlohmann::json& do_cartao)
{
    using json = nlohmann::json;
    if (!anterior.is_object() || !anterior.contains("servicos"))
        return limpar(do_cartao);
    json       r    = limpar(anterior);
    const json novo = limpar(do_cartao);
    json       prob = json::array();
    for (const json& p : r["problemas"])
        if (p.get<std::string>().rfind("camera_", 0) != 0)
            prob.push_back(p);
    for (const json& p : novo["problemas"])
        if (p.get<std::string>().rfind("camera_", 0) == 0)
            prob.push_back(p);
    r["problemas"] = prob;
    if (!novo["rotas"]["camera"].get<std::string>().empty())
        r["rotas"]["camera"] = novo["rotas"]["camera"];
    return limpar(r);
}

// Nome simples de cada serviço, para as frases.
inline std::string nome_servico_pt(const std::string& servico)
{
    if (servico == "moonraker")
        return "Klipper (Moonraker)";
    if (servico == "bambu-mqtt")
        return "rede local da Bambu Lab";
    if (servico == "creality-webrtc")
        return "câmera da Creality";
    if (servico == "mjpeg")
        return "câmera da impressora";
    if (servico == "rtsp")
        return "câmera de vídeo da impressora";
    if (servico == "ftps")
        return "envio de arquivos da impressora";
    if (servico == "elegoo-cc2")
        return "rede local da Elegoo";
    if (servico == "elegoo-sdcp")
        return "rede local da Elegoo";
    if (servico == "anycubic-lan")
        return "Modo LAN da Anycubic";
    if (servico == "flashforge")
        return "rede local da Flashforge";
    if (servico == "prusalink")
        return "PrusaLink";
    if (servico == "octoprint")
        return "OctoPrint";
    if (servico == "http")
        return "página da impressora";
    if (servico == "ssh")
        return "acesso técnico";
    return std::string();
}

// Frase simples de cada problema ("" quando o id não é da lista).
inline std::string texto_problema_pt(const std::string& id)
{
    if (id == "nenhum_servico")
        return "O Filuna não achou a impressora neste endereço. Ela pode estar desligada ou ter mudado de endereço.";
    if (id == "controle_sem_resposta")
        return "A impressora não respondeu ao Filuna.";
    if (id == "controle_precisa_codigo")
        return "A impressora respondeu, mas pede o código de acesso para conectar.";
    if (id == "camera_exige_senha_fabricante")
        return "A câmera desta impressora exige a senha de vídeo do fabricante. O Filuna ainda não abre essa câmera.";
    if (id == "camera_sem_resposta")
        return "A câmera da impressora não respondeu.";
    if (id == "camera_precisa_codigo")
        return "Esta marca precisa do código de acesso para mostrar a câmera.";
    if (id == "camera_nao_encontrada")
        return "O Filuna não achou câmera nesta impressora.";
    return std::string();
}

// O que o cliente faz em cada problema: passo a passo curto, em português simples ("" quando o id não é da lista).
// Regras: sem número de porta, sem endereço, "código de acesso" (nunca a palavra "token"); trava do fabricante não se
// contorna, só se explica. O aviso da caixa de mensagens leva este roteiro; o site e a Filuna usam o mesmo (FILUNA/DETETIVE.md).
// Decisão do dono (20/12/2026): o cliente não vê mais o painel nem o botão Investigar. Nenhum roteiro manda "tocar em
// Investigar": só diz o que o cliente consegue fazer e o que o Filuna faz de verdade (FilunaDetetive.cpp: confere de
// novo quando a impressora estava desligada e volta — gatilho "online" —, no máximo uma vez a cada 10 min por impressora).
inline std::string o_que_fazer_pt(const std::string& id)
{
    if (id == "nenhum_servico")
        return "Confira se a impressora está ligada e na mesma rede Wi-Fi do computador. Na tela da impressora, veja em Rede o endereço dela: se mudou, conecte de novo no Filuna pelo endereço novo. O Filuna confere a conexão de novo sozinho quando a impressora volta a aparecer ligada nele, no máximo uma vez a cada dez minutos.";
    if (id == "controle_sem_resposta")
        return "Confira se a impressora está ligada e na mesma rede do computador. Desligue e ligue a impressora e espere um minuto. Se continuar, desligue e ligue também o roteador. O Filuna confere a conexão de novo sozinho quando a impressora volta a aparecer ligada nele, no máximo uma vez a cada dez minutos.";
    if (id == "controle_precisa_codigo")
        return "Abra a tela da impressora, ache o código de acesso em Rede e digite no Filuna ao conectar. Se a impressora tiver o modo de rede local (LAN), ligue esse modo antes.";
    if (id == "camera_exige_senha_fabricante")
        return "Esta trava é do fabricante e o Filuna não contorna. A câmera continua disponível no aplicativo do fabricante. O resto funciona normal pelo Filuna: enviar, acompanhar e controlar a impressão.";
    if (id == "camera_sem_resposta")
        return "Confira na tela da impressora se a câmera está ligada e se o cabo dela está bem encaixado. Desligue e ligue a impressora, espere um minuto e abra a câmera de novo.";
    if (id == "camera_precisa_codigo")
        return "Abra a tela da impressora, ache o código de acesso em Rede e digite no Filuna. Depois de conectar, a câmera aparece no cartão da impressora.";
    if (id == "camera_nao_encontrada")
        return "Se a sua impressora tem câmera, confira na tela dela se a câmera está ligada. Depois, com a impressora parada, desligue e ligue a impressora: o Filuna confere de novo sozinho quando ela volta a aparecer ligada nele, no máximo uma vez a cada dez minutos. Se ela não tem câmera, não precisa fazer nada.";
    return std::string();
}

// Por que a câmera não abre, em uma frase ("" quando não há problema de câmera no mapa).
inline std::string camera_aviso_pt(const nlohmann::json& mapa)
{
    const nlohmann::json m = limpar(mapa);
    for (const auto& p : m["problemas"]) {
        const std::string id = p.get<std::string>();
        if (id.rfind("camera_", 0) == 0)
            return texto_problema_pt(id);
    }
    return std::string();
}

// Uma frase simples para o cliente, a partir do mapa.
inline std::string resumo_pt(const nlohmann::json& mapa)
{
    const nlohmann::json m = limpar(mapa);
    std::string          t;
    const std::string    controle = m["rotas"]["controle"].get<std::string>(), camera = m["rotas"]["camera"].get<std::string>();
    if (!controle.empty())
        t += "Controle por " + nome_servico_pt(controle) + ". ";
    if (!camera.empty())
        t += "Vídeo pela " + nome_servico_pt(camera) + ". ";
    if (m["problemas"].empty())
        return t.empty() ? std::string("Nada para mostrar ainda.") : t + "Tudo certo.";
    for (const auto& p : m["problemas"])
        t += texto_problema_pt(p.get<std::string>()) + " ";
    while (!t.empty() && t.back() == ' ')
        t.pop_back();
    return t;
}
inline std::string resumo_pt(const Mapa& m) { return resumo_pt(mapa_json(m)); }

}}} // namespace Slic3r::Filuna::Detetive
