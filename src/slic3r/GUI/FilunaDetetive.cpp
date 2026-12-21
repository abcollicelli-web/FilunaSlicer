#include <boost/asio.hpp> // no Windows o boost precisa vir antes dos cabeçalhos do wxWidgets
#include "FilunaDetetive.hpp"

#include "FilunaAutoverificacao.hpp"
#include "FilunaChaves.hpp"
#include "FilunaDados.hpp"
#include "FilunaDispositivos.hpp"
#include "FilunaIdioma.hpp"
#include "FilunaManutencao.hpp"
#include "FilunaMensagens.hpp"
#include "FilunaPanel.hpp"
#include "FilunaVerificacao.hpp"
#include "GUI_App.hpp"
#include "MainFrame.hpp"
#include "libslic3r/AppConfig.hpp"
#include "libslic3r/Utils.hpp"
#include "libslic3r_version.h"
#include "slic3r/Filuna/FilunaDb.hpp"
#include "slic3r/Utils/FilunaCameraRelay.hpp"
#include "slic3r/Utils/FilunaCameraUrls.hpp"
#include "slic3r/Utils/FilunaDetetiveOlheiro.hpp"
#include "slic3r/Utils/FilunaDetetiveTabela.hpp"
#include "slic3r/Utils/Http.hpp"
#include "slic3r/Utils/FilunaParaOSite.hpp"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <ctime>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include <boost/log/trivial.hpp>

#include <wx/timer.h>
#include <wx/utils.h>

namespace Slic3r { namespace GUI { namespace FilunaDetetive {

using json    = nlohmann::json;
namespace Det = Slic3r::Filuna::Detetive;

namespace {

using Relogio = std::chrono::steady_clock;

// Limites (desenho do Detetive, correções v2).
const std::chrono::seconds ESPERA_INICIAL(90);        // nenhuma investigação automática nos primeiros 90 s do programa
const std::chrono::seconds GATILHO_REPETIDO(60);      // gatilhos iguais (impressora + motivo) em 60 s contam como um
const std::chrono::minutes ENTRE_INVESTIGACOES(10);   // no máximo uma investigação automática por impressora a cada 10 min
const std::chrono::minutes ENTRE_ENVIOS(10);          // no máximo um envio ao site por impressora a cada 10 min (salvo mapa diferente)
const std::chrono::seconds ADIAMENTO(60);             // espera a autoverificação ou a verificação terminar (até 3 vezes)
const int                  MAX_ADIAMENTOS = 3;
const std::chrono::minutes CAMERA_FALHA_VALE(15);     // a câmera que não abriu só conta como problema enquanto a falha é recente
const std::size_t          MAX_AO_MESMO_TEMPO = 2;    // investigações ao mesmo tempo (e nunca duas no mesmo endereço)
const std::size_t          MAX_FILA = 20;

const Relogio::time_point g_inicio = Relogio::now();

// FILUNA_DETETIVE=0 desliga tudo (lido uma vez).
bool desligado()
{
    static const bool d = [] {
        wxString v;
        return wxGetEnv("FILUNA_DETETIVE", &v) && v == "0";
    }();
    return d;
}

struct Pedido
{
    std::string         dev_id; // vazio = endereço digitado (o resultado só vai para a tela)
    std::string         ip;
    std::string         motivo; // nova | online | camera_falhou | comando_falhou | manual | suporte
    Relogio::time_point nao_antes;
    int                 adiamentos{0};
};

bool        automatico(const std::string& motivo) { return motivo != "manual" && motivo != "suporte"; }
std::string alvo_de(const std::string& dev_id, const std::string& ip) { return dev_id.empty() ? "ip:" + ip : dev_id; }
std::string alvo_de(const Pedido& p) { return alvo_de(p.dev_id, p.ip); }

// ---- Estado do Detetive. Tudo só na linha da tela, menos o aviso da câmera (g_trava). ----
std::vector<Pedido>                        g_fila;
std::vector<Pedido>                        g_ativos;
std::map<std::string, json>                g_cartoes;      // dev_id -> o que o Detetive precisa do cartão da impressora
std::map<std::string, Relogio::time_point> g_ultima;       // alvo -> última investigação na rede
std::map<std::string, Relogio::time_point> g_gatilhos;     // alvo|motivo -> último gatilho automático
std::set<std::string>                      g_vistas;       // já apareceram ligadas nesta execução (gatilho "nova")
std::set<std::string>                      g_carregadas;   // mapa gravado na conta já foi lido nesta execução
struct FalhaCamera
{
    std::string         tipo; // "exige_senha" | "sem_resposta"
    Relogio::time_point quando;
};
std::map<std::string, FalhaCamera>         g_camera_falha; // dev_id -> a última vez que a tela pediu a câmera e ela não abriu
std::map<std::string, json>                g_mapas;        // dev_id -> último mapa (memória)
std::map<std::string, json>                g_gravado;      // dev_id -> mapa gravado na conexão da conta
std::set<std::string>                      g_a_gravar;     // impressora ainda sem cadastro: grava quando houver
std::map<std::string, json>                g_resultados;   // alvo -> o que as telas mostram
std::set<std::string>                      g_mensagens;    // chaves de mensagem que o Detetive pôs na caixa nesta execução
std::string                                g_aviso_fila;   // última investigação que não pôde rodar (frase simples)
wxTimer*                                   g_relogio = nullptr;
std::set<std::string>                      g_conferidas;   // chaves de aviso já conferidas na caixa nesta execução
std::atomic<bool>                          g_parar{false}; // o programa está fechando: o Olheiro para entre uma porta e outra

struct Envio
{
    Relogio::time_point quando;
    json                mapa;
};
std::map<std::string, Envio> g_enviado;

std::mutex& g_trava()
{
    static std::mutex m;
    return m;
}
std::map<std::string, std::string>& avisos_camera() // dev_id -> id do problema de câmera (sob g_trava)
{
    static std::map<std::string, std::string> m;
    return m;
}

// Leitura segura de um JSON que veio de fora (cartão, dados da tela): tipo errado vira vazio/falso.
std::string txt(const json& j, const char* k)
{
    return j.is_object() && j.contains(k) && j[k].is_string() ? j[k].get<std::string>() : std::string();
}
bool sim(const json& j, const char* k) { return j.is_object() && j.contains(k) && j[k].is_boolean() && j[k].get<bool>(); }

std::string minusculas(std::string s)
{
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    return s;
}

// Do cartão inteiro da impressora fica só o que o Detetive usa (nada de endereço de vídeo nem código).
json resumo_do_cartao(const json& c)
{
    const std::string url = minusculas(txt(c, "camera_url"));
    std::string       camera_servico;
    if (sim(c, "camera_webrtc"))
        camera_servico = "creality-webrtc";
    else if (url.find("rtsp") != std::string::npos)
        camera_servico = "rtsp";
    else if (url.find("action=stream") != std::string::npos || url.find("snapshot") != std::string::npos ||
             url.find("/webcam") != std::string::npos)
        camera_servico = "mjpeg";
    return {{"dev_id", txt(c, "dev_id")},
            {"nome", txt(c, "nome")},
            {"modelo", txt(c, "modelo_nome")},
            {"agente", txt(c, "agente")},
            {"ip", txt(c, "ip")},
            {"estado", txt(c, "estado")},
            {"ligada", sim(c, "ligada")},
            {"camera", sim(c, "camera") || !url.empty()},
            {"camera_servico", camera_servico},
            {"cadastro_id", txt(c, "cadastro_id")}};
}

// Cartão de uma impressora: o que o vigia guardou ou, se ela ainda não passou pelo vigia, uma leitura agora.
json cartao_de(const std::string& dev_id)
{
    if (dev_id.empty())
        return json::object();
    auto it = g_cartoes.find(dev_id);
    if (it != g_cartoes.end())
        return it->second;
    try {
        const json e = FilunaDispositivos::estado();
        if (e.is_object() && e.contains("impressoras") && e["impressoras"].is_array())
            for (const json& c : e["impressoras"])
                if (!txt(c, "dev_id").empty())
                    g_cartoes[txt(c, "dev_id")] = resumo_do_cartao(c);
    } catch (const std::exception& ex) {
        BOOST_LOG_TRIVIAL(warning) << "Filuna Detetive: não deu para ler as impressoras: " << ex.what();
    }
    it = g_cartoes.find(dev_id);
    return it != g_cartoes.end() ? it->second : json::object();
}

// Impressora conhecida neste endereço ("" quando não há).
std::string dev_do_ip(const std::string& ip)
{
    for (const auto& [dev, c] : g_cartoes)
        if (txt(c, "ip") == ip)
            return dev;
    return std::string();
}

// O retrato que o Olheiro recebe pronto (ele não consulta nada do programa).
Det::Retrato retrato_de(const Pedido& p, const json& c)
{
    Det::Retrato r;
    r.dev_id = p.dev_id;
    r.ip     = p.ip;
    if (!p.dev_id.empty() && c.is_object() && !c.empty()) {
        const std::string estado     = txt(c, "estado");
        r.agente                     = txt(c, "agente");
        r.conectada                  = sim(c, "ligada") && estado != "desligada";
        r.imprimindo_ou_desconhecido = !(estado == "livre" || estado == "concluida" || estado == "falhou" || estado == "desligada");
        r.camera_ja_no_cartao        = sim(c, "camera");
        r.camera_servico             = txt(c, "camera_servico");
    } else if (p.dev_id.empty()) {
        // endereço digitado pelo cliente, sem impressora conhecida nele: olhar o endereço é o próprio pedido
        r.imprimindo_ou_desconhecido = false;
    } // impressora que saiu da lista do programa: estado desconhecido, não sonda nada
    const auto f = g_camera_falha.find(p.dev_id);
    if (!p.dev_id.empty() && f != g_camera_falha.end()) {
        // falha antiga não vale mais: senão uma câmera que falhou uma vez ficaria "com problema" até fechar o programa
        if (Relogio::now() - f->second.quando < CAMERA_FALHA_VALE)
            r.camera_falhou = f->second.tipo;
        else
            g_camera_falha.erase(f);
    }
    return r;
}

// Mapa gravado na conexão da conta (conexao_json["detetive"]); objeto vazio quando não há.
json mapa_gravado(const std::string& dev_id)
{
    auto it = g_gravado.find(dev_id);
    if (it != g_gravado.end())
        return it->second;
    json m = json::object();
    try {
        for (const auto& x : filuna_db().conexoes()) {
            if (x.dev_id != dev_id)
                continue;
            const json j = json::parse(x.conexao_json.empty() ? std::string("{}") : x.conexao_json, nullptr, false);
            if (j.is_object() && j.contains("detetive") && j["detetive"].is_object())
                m = Det::limpar(j["detetive"]);
        }
    } catch (const std::exception& e) {
        BOOST_LOG_TRIVIAL(warning) << "Filuna Detetive: não deu para ler a conexão gravada: " << e.what();
    }
    g_gravado[dev_id] = m;
    return m;
}

// Operador (1): grava o mapa na conexão da conta. Só o mapa (lista branca); nunca endereço de câmera nem código.
bool gravar(const std::string& dev_id, const json& mapa)
{
    json extra         = json::object();
    extra["detetive"]  = Det::limpar(mapa);
    const json r       = FilunaDispositivos::salvar_autoconfig(dev_id, extra);
    const bool gravou  = sim(r, "ok");
    if (gravou)
        g_gravado[dev_id] = extra["detetive"];
    return gravou;
}

// Operador (2): o motivo da câmera que o cartão mostra.
void guardar_aviso_camera(const std::string& dev_id, const json& mapa)
{
    std::string id;
    const json  m = Det::limpar(mapa);
    for (const json& p : m["problemas"])
        if (id.empty() && p.get<std::string>().rfind("camera_", 0) == 0)
            id = p.get<std::string>();
    std::lock_guard<std::mutex> l(g_trava());
    if (id.empty())
        avisos_camera().erase(dev_id);
    else
        avisos_camera()[dev_id] = id;
}

// "20/12 14:32", para a tela dizer quando foi a última investigação (fica só na memória; o mapa não leva data).
std::string dia_e_hora()
{
    const std::time_t t = std::time(nullptr);
    std::tm           tm{};
#ifdef _WIN32
    localtime_s(&tm, &t);
#else
    localtime_r(&t, &tm);
#endif
    char buf[32] = {0};
    std::strftime(buf, sizeof(buf), "%d/%m %H:%M", &tm);
    return buf;
}

json problemas_com_texto(const json& mapa)
{
    json lista = json::array();
    for (const json& p : mapa["problemas"])
        lista.push_back({{"id", p},
                         {"texto", Filuna::tr(Det::texto_problema_pt(p.get<std::string>()))},
                         {"o_que_fazer", Filuna::tr(Det::o_que_fazer_pt(p.get<std::string>()))}});
    return lista;
}

void guardar_resultado(const Pedido& p, const json& c, const json& mapa, const json& feito, bool sondou)
{
    json r = {{"dev_id", p.dev_id},
              {"nome", txt(c, "nome")},
              {"mapa", mapa},
              {"problemas", problemas_com_texto(mapa)},
              {"feito", feito},
              {"motivo", p.motivo},
              {"sondou", sondou},
              {"em", sondou || p.motivo != "gravado" ? dia_e_hora() : std::string()}};
    if (p.dev_id.empty()) {
        r["ip"] = p.ip; // endereço digitado: volta só para a tela deste computador (não é gravado nem mandado ao site)
        std::size_t soltos = 0;
        for (const auto& [k, v] : g_resultados)
            soltos += k.rfind("ip:", 0) == 0 ? 1 : 0;
        if (soltos >= 20)
            for (auto it = g_resultados.begin(); it != g_resultados.end();)
                it = it->first.rfind("ip:", 0) == 0 ? g_resultados.erase(it) : std::next(it);
    }
    g_resultados[alvo_de(p)] = r;
}

// O que as telas leem ("detetive.estado", ação e evento), no formato combinado com a tela detetive.js:
//   {"ligado":bool, "automatico":bool, "fila":["<dev_id>"...],
//    "impressoras":{"<dev_id>":{"mapa":{...}, "feito":["<id>"...], "em":"<dia e hora ou vazio>", "investigando":bool,
//                               "aviso_camera":"<frase ou vazio>", "nome", "motivo", "sondou",
//                               "problemas":[{"id","texto","o_que_fazer"}]}},   (texto = o que é; o_que_fazer = o passo a
//                               passo para o cliente; os dois já no idioma do programa, sem número de porta nem endereço)
//    "enderecos":{"<ip digitado>":{o mesmo, sem gravar nem mandar ao site}}, "aviso":"<frase ou vazio>"}
json estado_json()
{
    json impressoras = json::object(), enderecos = json::object(), fila = json::array();
    for (const auto& [k, v] : g_resultados) {
        json r            = v;
        r["investigando"] = false;
        if (k.rfind("ip:", 0) == 0)
            enderecos[k.substr(3)] = r;
        else {
            r["aviso_camera"] = camera_aviso(k);
            impressoras[k]    = r;
        }
    }
    for (const Pedido& p : g_ativos) {
        json& alvo = p.dev_id.empty() ? enderecos[p.ip] : impressoras[p.dev_id];
        if (!alvo.is_object())
            alvo = {{"mapa", nullptr}, {"feito", json::array()}, {"problemas", json::array()}, {"em", ""}, {"aviso_camera", ""}};
        alvo["investigando"] = true;
    }
    for (const Pedido& p : g_fila)
        if (!p.dev_id.empty())
            fila.push_back(p.dev_id);
    return {{"ligado", !desligado()},
            {"automatico", !desligado() && FilunaChaves::ligada("detetive")},
            {"fila", fila},
            {"impressoras", impressoras},
            {"enderecos", enderecos},
            {"aviso", g_aviso_fila}};
}

void publicar() { FilunaPanel::broadcast("detetive.estado", estado_json()); }

// Tira da caixa um aviso do Detetive. A caixa de mensagens fica gravada no computador e sobrevive ao reinício do
// programa, então isto vale também para o aviso posto numa execução anterior. FilunaMensagens::tem_local só consulta
// (não mexe na tela) e o aviso só é retirado quando existe. Para não ler a configuração a cada volta do vigia, cada
// chave é conferida uma vez por execução (e de novo depois que o Detetive põe o aviso outra vez).
void retirar_aviso(const std::string& chave)
{
    const bool posta_agora = g_mensagens.erase(chave) > 0;
    const bool primeira    = g_conferidas.insert(chave).second;
    if ((posta_agora || primeira) && FilunaMensagens::tem_local(chave))
        FilunaMensagens::retirar(chave);
}

// Operador (5): avisos ao cliente na caixa de mensagens. Só problema novo (que o mapa anterior não tinha); a chave é
// única por impressora e assunto, então o mesmo aviso nunca repete. Problema que sumiu sai da caixa.
bool avisar_cliente(const Pedido& p, const Det::Retrato& r, const json& c, const json& mapa, const json& anterior, bool sondou)
{
    bool              avisou = false;
    const std::string nome   = txt(c, "nome").empty() ? Filuna::tr("Impressora") : txt(c, "nome");
    auto tinha = [&anterior](const std::string& id) {
        if (anterior.is_object() && anterior.contains("problemas") && anterior["problemas"].is_array())
            for (const json& x : anterior["problemas"])
                if (x.is_string() && x.get<std::string>() == id)
                    return true;
        return false;
    };
    auto tem = [&mapa](const std::string& id) {
        for (const json& x : mapa["problemas"])
            if (x.get<std::string>() == id)
                return true;
        return false;
    };
    auto por = [&](const std::string& chave, const std::string& titulo, const std::string& texto, const std::string& botao,
                   const std::string& link) {
        if (g_mensagens.count(chave))
            return; // já posto nesta execução: não repete nem conta como aviso novo
        const bool ja_estava = FilunaMensagens::tem_local(chave);
        FilunaMensagens::local(chave, "aviso", titulo, texto, botao, link);
        g_mensagens.insert(chave);
        g_conferidas.erase(chave);
        // só conta como "avisou" quando o aviso entrou mesmo na caixa (a caixa não repete o que o cliente já leu)
        if (!ja_estava && FilunaMensagens::tem_local(chave))
            avisou = true;
    };
    auto tirar = [](const std::string& chave) { retirar_aviso(chave); };
    for (const char* id : {"nenhum_servico", "controle_sem_resposta", "controle_precisa_codigo", "camera_exige_senha_fabricante"}) {
        const std::string chave = "detetive:" + p.dev_id + ":" + id;
        if (!tem(id))
            tirar(chave);
        else if (!tinha(id))
            por(chave, Filuna::tr_valores("{0}: o Filuna achou um problema na conexão", {nome}),
                // O aviso da caixa leva o que aconteceu e, logo depois, o que fazer (o mesmo roteiro do painel).
                Filuna::tr(Det::texto_problema_pt(id)) + " " + Filuna::tr(Det::o_que_fazer_pt(id)), std::string(), std::string());
    }
    // O controle caiu e a impressora responde: o Detetive não reconecta sozinho, oferece o botão (o clique usa a ação
    // "reconectar" que já existe).
    const std::string chave_reconectar = "detetive:" + p.dev_id + ":reconectar";
    const bool        responde         = sondou && !r.conectada && !mapa["rotas"]["controle"].get<std::string>().empty() &&
                                         !tem("controle_precisa_codigo");
    if (responde)
        por(chave_reconectar, Filuna::tr_valores("{0} está ligada, mas o Filuna não está conectado a ela", {nome}),
            Filuna::tr("A impressora respondeu na rede. Clique em Reconectar para o Filuna tentar de novo."), Filuna::tr("Reconectar"),
            "filuna:reconectar:" + p.dev_id);
    else if (r.conectada)
        tirar(chave_reconectar);
    return avisou;
}

// Aviso ao site (a Filuna e o dono veem): o mapa e o que foi feito. Sem endereço, sem código, sem resposta da impressora.
void avisar_site(const Pedido& p, const json& c, const json& mapa, const json& feito)
{
    AppConfig*        cfg   = wxGetApp().app_config;
    const std::string token = cfg != nullptr ? cfg->get("filuna_token") : std::string();
    if (token.empty())
        return;
    const auto agora = Relogio::now();
    const auto it    = g_enviado.find(p.dev_id);
    // piso de 60 s entre dois envios da mesma impressora, mesmo com mapa diferente; mapa igual, só a cada 10 min
    if (it != g_enviado.end() && (agora - it->second.quando < std::chrono::seconds(60) ||
                                  (it->second.mapa == mapa && agora - it->second.quando < ENTRE_ENVIOS)))
        return;
    g_enviado[p.dev_id] = Envio{agora, mapa};
    // "versao" é a do Filuna Slicer que o cliente vê ("2.5.118" na Store; a do build fora dela), a mesma fonte do
    // FilunaAdmin. SLIC3R_VERSION é o número do motor ("02.08.01.55") e só entra quando não há nenhuma das duas.
    const std::string versao = FilunaManutencao::versao_para_mostrar();
    const json corpo    = {{"dev_id", p.dev_id},
                           {"cadastro_id", txt(c, "cadastro_id")},
                           {"nome", txt(c, "nome")},
                           {"modelo", txt(c, "modelo")},
                           {"agente", txt(c, "agente")},
                           {"motivo", p.motivo},
                           {"mapa", mapa},
                           {"feito", feito},
                           {"versao", versao.empty() ? std::string(SLIC3R_VERSION) : versao},
                           {"build", FilunaManutencao::build_local()}};
    const std::string url   = filuna_site_base() + "/api/slicer/v1/detetive";
    // 2.5.120 (E1b, plano seção 13.7): nome com IP, endereços e chaves não vão ao site
    const std::string texto = ::Slic3r::Filuna::para_o_site(corpo).dump(-1, ' ', false, json::error_handler_t::replace);
    std::thread([url, token, texto] {
        Http::post(url)
            .header("Authorization", "Bearer " + token)
            .header("Content-Type", "application/json")
            .set_post_body(texto)
            .timeout_connect(5)
            .timeout_max(20)
            .on_error([](std::string, std::string erro, unsigned st) {
                BOOST_LOG_TRIVIAL(debug) << "Filuna Detetive: o site não recebeu o mapa: " << erro << " (" << st << ")";
            })
            .perform_sync();
    }).detach();
}

// O OPERADOR: recebe o mapa do Olheiro e faz só o que está na lista fechada. Linha da tela.
void concluir(const Pedido& p, const Det::Retrato& r, const json& c, json mapa)
{
    const bool tem_dev  = !p.dev_id.empty();
    const bool sondou   = !r.imprimindo_ou_desconhecido;
    json       feito    = json::array();
    json       anterior = json::object();
    if (tem_dev) {
        const auto m = g_mapas.find(p.dev_id);
        anterior     = m != g_mapas.end() ? m->second : mapa_gravado(p.dev_id);
    }
    // impressora imprimindo: nada foi sondado; fica o mapa anterior e só os problemas de câmera trocam
    mapa = sondou ? Det::limpar(mapa) : Det::juntar_sem_sonda(anterior, mapa);

    // (3) câmera que o agente não anunciou: só com a chave "detetive_operador", nunca a pedido do suporte, só em agente
    // Moonraker, só endereço http de rede local, e só se o agente ainda não tem câmera (testa e grava sob a mesma trava).
    if (tem_dev && sondou && p.motivo != "suporte" && !r.camera_ja_no_cartao && Det::agente_moonraker(r.agente) &&
        FilunaChaves::ligada("detetive_operador")) {
        std::string marcador, conferir, h, pt, cm;
        if (Det::mapa_tem_camera_provada(mapa, "mjpeg")) { // só depois da foto de verdade
            marcador = "http://" + r.ip + ":8080/?action=stream";
            conferir = marcador;
        } else if (Det::mapa_tem_camera_provada(mapa, "creality-webrtc")) {
            marcador = "webrtc://" + r.ip + ":8000/call/webrtc_local";
            conferir = "http://" + r.ip + "/";
        }
        if (!marcador.empty() && Filuna::CameraRelay::destino_valido(conferir, h, pt, cm) &&
            Filuna::set_camera_url_se_vazia(p.dev_id, marcador)) {
            feito.push_back("camera_registrada");
            BOOST_LOG_TRIVIAL(info) << "Filuna Detetive: câmera que o agente não anunciou registrada para " << p.dev_id;
        }
    }

    if (tem_dev) {
        g_mapas[p.dev_id] = mapa;
        guardar_aviso_camera(p.dev_id, mapa); // (2)
        // (1) grava só se mudou em relação ao gravado; sem cadastro, fica na memória e grava quando houver. Mapa feito
        // só com o cartão (impressora imprimindo) não inaugura a gravação: a primeira gravada é sempre uma olhada de verdade.
        const json gravado = mapa_gravado(p.dev_id);
        const bool mudou   = mapa != gravado;
        if (mudou && (sondou || !gravado.empty())) {
            if (gravar(p.dev_id, mapa)) {
                feito.push_back("mapa_gravado");
                g_a_gravar.erase(p.dev_id);
            } else
                g_a_gravar.insert(p.dev_id);
        }
        // (5) avisos ao cliente: só com a chave "detetive" e nunca por pedido do suporte
        if (p.motivo != "suporte" && FilunaChaves::ligada("detetive") && avisar_cliente(p, r, c, mapa, anterior, sondou))
            feito.push_back("aviso_cliente");
        // o site só recebe quando há novidade (mapa diferente do gravado ou algo feito) ou quando alguém pediu (botão,
        // suporte): gatilho automático com o mesmo mapa de sempre (abrir o programa, o Wi-Fi cair e voltar) não envia
        if (!automatico(p.motivo) || mudou || !feito.empty())
            avisar_site(p, c, mapa, feito);
    }
    guardar_resultado(p, c, mapa, feito, sondou);
    BOOST_LOG_TRIVIAL(info) << "Filuna Detetive: " << (tem_dev ? p.dev_id : std::string("endereço digitado")) << " (" << p.motivo
                            << "): " << mapa["servicos"].size() << " serviço(s), " << mapa["problemas"].size() << " problema(s)";
}

void bombear();

void ligar_relogio()
{
    if (g_relogio == nullptr) {
        g_relogio = new wxTimer();
        g_relogio->Bind(wxEVT_TIMER, [](wxTimerEvent&) {
            if (wxGetApp().is_closing()) {
                g_parar = true; // o Olheiro que estiver olhando para na próxima porta
                g_relogio->Stop();
                return;
            }
            bombear();
        });
    }
    if (!g_relogio->IsRunning())
        g_relogio->Start(5000);
}

// Começa uma investigação: monta o retrato aqui (linha da tela) e manda o Olheiro olhar fora dela.
void iniciar(const Pedido& p)
{
    const json         c = cartao_de(p.dev_id);
    const Det::Retrato r = retrato_de(p, c);
    g_ativos.push_back(p);
    g_ultima[alvo_de(p)] = Relogio::now();
    std::thread([p, r, c] {
        json mapa;
        try {
            mapa = Det::investigar(r, &g_parar);
        } catch (const std::exception& e) {
            BOOST_LOG_TRIVIAL(warning) << "Filuna Detetive: a investigação parou: " << e.what();
        } catch (...) {
            BOOST_LOG_TRIVIAL(warning) << "Filuna Detetive: a investigação parou";
        }
        if (g_parar.load() || wxGetApp().is_closing())
            return; // o programa está fechando: o resultado não interessa mais e nada da tela é tocado
        wxGetApp().CallAfter([p, r, c, mapa] {
            if (wxGetApp().is_closing())
                return;
            const std::string alvo = alvo_de(p);
            g_ativos.erase(std::remove_if(g_ativos.begin(), g_ativos.end(), [&alvo](const Pedido& x) { return alvo_de(x) == alvo; }),
                           g_ativos.end());
            try {
                if (mapa.is_object())
                    concluir(p, r, c, mapa);
            } catch (const std::exception& e) {
                BOOST_LOG_TRIVIAL(warning) << "Filuna Detetive: não deu para guardar o resultado: " << e.what();
            }
            bombear();
            publicar();
        });
    }).detach();
}

// Anda com a fila: no máximo 2 investigações ao mesmo tempo e nunca duas no mesmo endereço; espera a autoverificação e
// a verificação das impressoras terminarem (60 s, até 3 vezes; depois desiste desse pedido).
void bombear()
{
    if (wxGetApp().is_closing()) {
        g_parar = true;
        g_fila.clear();
        return;
    }
    const auto agora = Relogio::now();
    for (std::size_t i = 0; i < g_fila.size();) {
        if (g_ativos.size() >= MAX_AO_MESMO_TEMPO)
            break;
        Pedido& p = g_fila[i];
        if (agora < p.nao_antes) {
            ++i;
            continue;
        }
        const bool ocupado = std::any_of(g_ativos.begin(), g_ativos.end(), [&p](const Pedido& x) { return x.ip == p.ip; });
        if (ocupado) {
            ++i;
            continue;
        }
        if (FilunaAutoverificacao::rodando() || FilunaVerificacao::rodando()) {
            if (p.adiamentos >= MAX_ADIAMENTOS) {
                BOOST_LOG_TRIVIAL(info) << "Filuna Detetive: pedido (" << p.motivo << ") deixado de lado: outra verificação não terminou";
                if (!automatico(p.motivo))
                    g_aviso_fila = Filuna::tr("O Filuna está fazendo outra verificação nesta hora. Tente de novo daqui a pouco.");
                g_fila.erase(g_fila.begin() + i);
                continue;
            }
            ++p.adiamentos;
            p.nao_antes = agora + ADIAMENTO;
            ++i;
            continue;
        }
        const Pedido pedido = p;
        g_fila.erase(g_fila.begin() + i);
        iniciar(pedido);
    }
    // o relógio fica ligado enquanto houver investigação em andamento: é ele que percebe o programa fechando e manda o
    // Olheiro parar
    if (g_fila.empty() && g_ativos.empty() && g_relogio != nullptr)
        g_relogio->Stop();
}

// Põe um pedido na fila (nunca bloqueia). false = não entrou (repetido, cedo demais, endereço fora da rede local...).
bool enfileirar(const std::string& dev_id, const std::string& ip, const std::string& motivo)
{
    if (wxGetApp().is_closing())
        g_parar = true;
    if (desligado() || wxGetApp().is_closing())
        return false;
    if (!FilunaDispositivos::ip_da_rede_local(ip))
        return false;
    const std::string alvo  = alvo_de(dev_id, ip);
    const auto        agora = Relogio::now();
    const bool        aut   = automatico(motivo);
    const auto mesmo = [&alvo](const Pedido& x) { return alvo_de(x) == alvo; };
    if (std::any_of(g_fila.begin(), g_fila.end(), mesmo) || std::any_of(g_ativos.begin(), g_ativos.end(), mesmo))
        return true; // já está na fila ou sendo investigada: um pedido só
    if (aut) {
        if (g_gatilhos.size() > 400)
            g_gatilhos.clear();
        const auto g = g_gatilhos.find(alvo + "|" + motivo);
        if (g != g_gatilhos.end() && agora - g->second < GATILHO_REPETIDO)
            return false;
        g_gatilhos[alvo + "|" + motivo] = agora;
        const auto u = g_ultima.find(alvo);
        if (u != g_ultima.end() && agora - u->second < ENTRE_INVESTIGACOES)
            return false;
    }
    if (g_fila.size() >= MAX_FILA)
        return false;
    Pedido p;
    p.dev_id    = dev_id;
    p.ip        = ip;
    p.motivo    = motivo;
    p.nao_antes = aut && agora < g_inicio + ESPERA_INICIAL ? g_inicio + ESPERA_INICIAL : agora;
    g_fila.push_back(p);
    if (!aut)
        g_aviso_fila.clear();
    ligar_relogio();
    bombear();
    publicar();
    return true;
}

// Sem ir à rede: refaz o mapa só com o que o cartão sabe (a câmera acabou de falhar e a impressora foi investigada há pouco).
void so_do_cartao(const std::string& dev_id, const std::string& motivo)
{
    const json c = cartao_de(dev_id);
    if (c.empty())
        return;
    Pedido p;
    p.dev_id                     = dev_id;
    p.ip                         = txt(c, "ip");
    p.motivo                     = motivo;
    Det::Retrato r               = retrato_de(p, c);
    r.imprimindo_ou_desconhecido = true; // garante que nada é sondado
    try {
        concluir(p, r, c, Det::mapa_json(Det::classificar({}, r)));
    } catch (const std::exception& e) {
        BOOST_LOG_TRIVIAL(warning) << "Filuna Detetive: não deu para guardar o resultado: " << e.what();
    }
    publicar();
}

json recusa(const std::string& frase_pt) { return {{"ok", false}, {"na_fila", false}, {"erro", Filuna::tr(frase_pt)}}; }

json investigar_pedido(const json& d)
{
    if (desligado())
        return recusa("A investigação das conexões está desligada neste computador.");
    const std::string origem = txt(d, "origem") == "suporte" ? "suporte" : "manual";
    std::string       dev    = txt(d, "dev_id"), ip;
    if (!dev.empty()) {
        const json c = cartao_de(dev);
        if (c.empty())
            return recusa("Impressora não encontrada.");
        ip = txt(c, "ip");
        if (!FilunaDispositivos::ip_da_rede_local(ip))
            return recusa("Esta impressora não tem endereço na rede local.");
    } else {
        if (origem == "suporte") // o suporte remoto só investiga impressora conhecida, nunca um endereço solto
            return recusa("Informe a impressora.");
        ip = txt(d, "ip");
        if (!FilunaDispositivos::ip_da_rede_local(ip))
            return recusa("Esse endereço não é de um aparelho da sua rede.");
        dev = dev_do_ip(ip); // impressora conhecida neste endereço: vale o cartão dela (não olha se estiver imprimindo)
    }
    if (!enfileirar(dev, ip, origem))
        return recusa("Não deu para investigar agora. Tente de novo daqui a pouco.");
    return {{"ok", true}, {"na_fila", true}};
}

} // namespace

void vigia(const json& cartao, const std::string& estado_antes, const std::string& estado_agora)
{
    if (desligado() || !cartao.is_object())
        return;
    try {
        const std::string dev = txt(cartao, "dev_id");
        if (dev.empty())
            return;
        g_cartoes[dev] = resumo_do_cartao(cartao);
        const json c   = g_cartoes[dev];
        // mapa que esperava o cadastro da impressora
        if (g_a_gravar.count(dev) && !txt(c, "cadastro_id").empty()) {
            // uma tentativa só: se gravar falhar com o cadastro presente, não repete a cada volta do vigia (a próxima
            // investigação com mapa diferente do gravado tenta de novo)
            const auto m = g_mapas.find(dev);
            if (m != g_mapas.end())
                gravar(dev, m->second);
            g_a_gravar.erase(dev);
        }
        if (estado_agora.empty() || estado_agora == "desligada")
            return;
        // primeira vez ligada nesta execução: o mapa gravado na conta volta para o cartão e para as telas
        if (g_carregadas.insert(dev).second) {
            const json g = mapa_gravado(dev);
            if (g.is_object() && !g.empty() && !g_resultados.count(dev)) {
                Pedido p;
                p.dev_id = dev;
                p.motivo = "gravado";
                g_mapas.emplace(dev, g);
                guardar_aviso_camera(dev, g);
                guardar_resultado(p, c, g, json::array(), false);
            }
        }
        // conectou de novo: o convite para reconectar sai da caixa
        // (também o convite que ficou de uma execução anterior do programa)
        retirar_aviso("detetive:" + dev + ":reconectar");
        if (!FilunaChaves::ligada("detetive"))
            return; // gatilhos automáticos só com a chave ligada (sem ela o programa fica igual à 2.5.117)
        const std::string ip = txt(c, "ip");
        const bool parada = estado_agora == "livre" || estado_agora == "concluida" || estado_agora == "falhou";
        if (estado_antes == "desligada")
            enfileirar(dev, ip, "online");
        else if (parada && g_vistas.insert(dev).second) {
            // primeira vez que aparece ligada (e parada) nesta execução e ainda sem mapa gravado
            const json g = mapa_gravado(dev);
            if (!g.is_object() || g.empty())
                enfileirar(dev, ip, "nova");
        }
    } catch (const std::exception& e) {
        BOOST_LOG_TRIVIAL(warning) << "Filuna Detetive (vigia): " << e.what();
    }
}

void acao_falhou(const std::string& acao, const json& dados)
{
    static const char* const VIGIADAS[] = {"dispositivos.conectar", "dispositivos.conectar_ip", "dispositivos.endereco",
                                           "dispositivos.controle", "dispositivos.comando",     "dispositivos.reconectar"};
    if (desligado())
        return;
    bool vigiada = false;
    for (const char* a : VIGIADAS)
        vigiada = vigiada || acao == a;
    if (!vigiada)
        return;
    try {
        if (!FilunaChaves::ligada("detetive"))
            return;
        std::string dev = txt(dados, "dev_id"), ip;
        if (acao == "dispositivos.conectar_ip" || acao == "dispositivos.endereco") {
            // o endereço que o cliente digitou é o que falhou: olha esse endereço (o resultado só vai para a tela)
            ip  = txt(dados, "ip");
            ip  = ip.substr(0, ip.find(':'));
            dev = dev_do_ip(ip);
        } else {
            const json c = cartao_de(dev);
            if (c.empty())
                return;
            ip = txt(c, "ip");
        }
        // impressora imprimindo: o Olheiro não sonda nada (retrato), só registra o que o cartão sabe
        enfileirar(dev, ip, "comando_falhou");
    } catch (const std::exception& e) {
        BOOST_LOG_TRIVIAL(warning) << "Filuna Detetive (ação com erro): " << e.what();
    }
}

void camera_falhou(const std::string& dev_id, const std::string& motivo)
{
    if (desligado() || dev_id.empty())
        return;
    try {
        const std::string m = minusculas(motivo);
        if (m == "ok" || m == "abriu") { // a tela avisa que a câmera abriu: o motivo antigo não vale mais
            g_camera_falha.erase(dev_id);
            return;
        }
        // recusas que não são defeito da câmera (pedido repetido em seguida, pedido da tela fora do tamanho)
        if (m.find("aguarde") != std::string::npos || m.find("acabou de ser pedida") != std::string::npos ||
            m.find("tamanho esperado") != std::string::npos)
            return;
        if (!FilunaChaves::ligada("detetive"))
            return;
        const json c = cartao_de(dev_id);
        if (c.empty())
            return;
        // A mesma câmera avisa duas vezes: a ponte de vídeo diz "exige senha" e, uns segundos depois, o tocador comum da
        // tela desiste sem dizer por quê. A falha sem motivo não pode apagar o motivo "exige senha" que acabou de chegar:
        // senão o mapa ficaria trocando de problema (e gravando, avisando o site e o cliente) a cada tentativa.
        const bool senha = m.find("senha") != std::string::npos || m.find("password") != std::string::npos ||
                           m.find("contrase") != std::string::npos;
        const std::string tipo   = senha ? "exige_senha" : "sem_resposta";
        const auto        ant    = g_camera_falha.find(dev_id);
        const bool        manter = !senha && ant != g_camera_falha.end() && ant->second.tipo == "exige_senha" &&
                                   Relogio::now() - ant->second.quando < CAMERA_FALHA_VALE;
        const bool        igual  = manter || (ant != g_camera_falha.end() && ant->second.tipo == tipo);
        if (manter)
            ant->second.quando = Relogio::now();
        else
            g_camera_falha[dev_id] = FalhaCamera{tipo, Relogio::now()};
        // freio: a tela da câmera chama isto a cada tentativa; o mesmo motivo para a mesma impressora em menos de 30 s
        // não faz nada (motivo novo passa na hora)
        static std::map<std::string, Relogio::time_point> ultima_falha;
        const auto uf = ultima_falha.find(dev_id);
        if (igual && uf != ultima_falha.end() && Relogio::now() - uf->second < std::chrono::seconds(30))
            return;
        ultima_falha[dev_id] = Relogio::now();
        if (!enfileirar(dev_id, txt(c, "ip"), "camera_falhou"))
            so_do_cartao(dev_id, "camera_falhou");
    } catch (const std::exception& e) {
        BOOST_LOG_TRIVIAL(warning) << "Filuna Detetive (câmera): " << e.what();
    }
}

std::string camera_aviso(const std::string& dev_id)
{
    std::string id;
    {
        std::lock_guard<std::mutex> l(g_trava());
        const auto                  it = avisos_camera().find(dev_id);
        if (it != avisos_camera().end())
            id = it->second;
    }
    return id.empty() ? std::string() : Filuna::tr(Det::texto_problema_pt(id));
}

std::optional<json> acao(const std::string& nome, const json& d)
{
    if (nome == "detetive.estado")
        return estado_json();
    if (nome == "detetive.investigar")
        return investigar_pedido(d);
    if (nome == "detetive.camera_falhou") {
        camera_falhou(txt(d, "dev_id"), txt(d, "motivo"));
        return json{{"ok", true}};
    }
    return std::nullopt;
}

}}} // namespace Slic3r::GUI::FilunaDetetive
