#pragma once

// Filuna — câmera WebRTC das Creality (K2, K1C novo, Hi): a conversa de abertura com a impressora.
// O navegador embutido (tela camera-webrtc.js) monta o pedido de vídeo (SDP "offer") e recebe o vídeo; aqui o programa
// só leva esse pedido até a impressora e traz a resposta ("answer"), porque a página não pode falar direto com ela:
//   POST http://<ip>:8000/call/webrtc_local, "Content-Type: plain/text", corpo = base64 de {"type":"offer","sdp":...};
//   a resposta vem em base64 de {"type":"answer","sdp":...}.
// Cuidados da impressora: ela não entende endereços "<código>.local" (precisa do IPv4 deste computador), só fala UDP,
// e um pedido com fim de linha só "\n" pode derrubar o servidor dela (vai sempre "\r\n").
// O vídeo em si chega ao repasse local pela tela (FilunaCameraRelay.hpp, rotas "/webrtc-in" e "/webrtc").

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <map>
#include <mutex>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include <boost/asio/io_context.hpp>
#include <boost/asio/ip/tcp.hpp>
#include <boost/asio/ip/udp.hpp>
#include <boost/beast/core/flat_buffer.hpp>
#include <boost/beast/core/tcp_stream.hpp>
#include <boost/beast/http.hpp>
#include <boost/log/trivial.hpp>
#include <nlohmann/json.hpp>

#include "AsioUtils.hpp"
#include "FilunaCameraRelay.hpp"

namespace Slic3r { namespace Filuna {

// GET curto de LEITURA a um aparelho da rede (identificação de serviço; nunca caminho de vídeo contínuo). Guarda o
// código da resposta, o tamanho do corpo, o começo dele (até 2 KB) e os cabeçalhos "Server" e "WWW-Authenticate".
// Sem depender do resto do programa: serve também nos programas de teste. false quando não houve resposta.
struct LeituraHttp
{
    unsigned    status{0};
    std::size_t tamanho{0};
    std::string corpo;
    std::string cabecalho;
};
inline bool http_ler(const std::string& host, unsigned short porta, const std::string& caminho, std::chrono::milliseconds prazo_conexao,
                     std::chrono::milliseconds prazo_total, LeituraHttp& r, std::size_t limite = 4u * 1024u * 1024u)
{
    namespace asio  = boost::asio;
    namespace beast = boost::beast;
    namespace http  = boost::beast::http;
    r               = LeituraHttp();
    try {
        const auto                inicio = std::chrono::steady_clock::now();
        asio::io_context          ioc;
        boost::system::error_code ec;
        asio::ip::tcp::resolver   res(ioc);
        const auto                destinos = res.resolve(host, std::to_string(porta), ec);
        if (ec)
            return false;
        beast::tcp_stream       s(ioc);
        const std::atomic<bool> nunca{false};
        ec = Slic3r::connect_until_done(ioc, s, destinos, prazo_conexao, nunca);
        if (ec)
            return false;
        auto resta = std::chrono::duration_cast<std::chrono::milliseconds>(inicio + prazo_total - std::chrono::steady_clock::now());
        if (resta < std::chrono::milliseconds(200))
            resta = std::chrono::milliseconds(200);
        s.expires_after(resta);
        http::request<http::empty_body> pedido{http::verb::get, caminho.empty() ? std::string("/") : caminho, 11};
        pedido.set(http::field::host, host + ":" + std::to_string(porta));
        pedido.set(http::field::accept, "*/*");
        pedido.set(http::field::connection, "close");
        ec = Slic3r::run_until_done(ioc, [&](auto&& h) { http::async_write(s, pedido, h); });
        if (ec)
            return false;
        beast::flat_buffer                       buf;
        http::response_parser<http::string_body> resposta;
        resposta.body_limit(limite);
        ec = Slic3r::run_until_done(ioc, [&](auto&& h) { http::async_read(s, buf, resposta, h); });
        // algumas respondem sem dizer o tamanho e fecham (ou passam do limite): o que chegou vale
        if (ec && !resposta.is_header_done())
            return false;
        r.status  = resposta.get().result_int();
        r.tamanho = resposta.get().body().size();
        r.corpo   = resposta.get().body().substr(0, 2048);
        for (const auto campo : {http::field::server, http::field::www_authenticate}) {
            const auto it = resposta.get().find(campo);
            if (it != resposta.get().end())
                r.cabecalho += std::string(it->value()).substr(0, 120) + " ";
        }
        beast::error_code ig;
        s.socket().shutdown(asio::ip::tcp::socket::shutdown_both, ig);
        return true;
    } catch (const std::exception&) {
        return false;
    }
}

// Câmera WebRTC (K2, K1C novo, Hi): a impressora atende em /call/webrtc_local na porta 8000; um GET devolve 200 com
// um JSON ("{}"). O vídeo abre pela ponte do navegador embutido (tela camera-webrtc.js). Usada SÓ pelo Detetive
// (FilunaDetetiveOlheiro.hpp): só lê, não abre vídeo. O agente da Creality (CrealityPrintAgent.cpp) continua com a
// função dele, igual à da 2.5.117 (mesma pergunta, feita pelo Http do programa): o agente não muda por causa do Detetive.
inline bool creality_webrtc_responde(const std::string& host)
{
    LeituraHttp r;
    if (!http_ler(host, 8000, "/call/webrtc_local", std::chrono::milliseconds(2000), std::chrono::milliseconds(2000), r, 64u * 1024u))
        return false;
    return r.status == 200 && !r.corpo.empty() && r.corpo[0] == '{';
}

// Frase pronta para a tela (as demais falhas viram uma frase geral em webrtc_negociar).
struct WebrtcFrase : std::runtime_error
{
    using std::runtime_error::runtime_error;
};

// linhas do SDP, sem "\r" e sem linhas vazias
inline std::vector<std::string> webrtc_linhas(const std::string& sdp)
{
    std::vector<std::string> v;
    std::size_t              i = 0;
    while (i < sdp.size()) {
        std::size_t fim = sdp.find('\n', i);
        if (fim == std::string::npos)
            fim = sdp.size();
        std::string l = sdp.substr(i, fim - i);
        while (!l.empty() && (l.back() == '\r' || l.back() == ' '))
            l.pop_back();
        if (!l.empty())
            v.push_back(std::move(l));
        i = fim + 1;
    }
    return v;
}

inline std::string webrtc_juntar(const std::vector<std::string>& linhas)
{
    std::string s;
    for (const std::string& l : linhas)
        s += l + "\r\n";
    return s;
}

// "a=candidate:<base> <componente> <transporte> <prioridade> <endereço> <porta> typ <tipo> ..." em pedaços
inline std::vector<std::string> webrtc_pedacos(const std::string& linha)
{
    std::vector<std::string> v;
    std::size_t              i = 0;
    while (i < linha.size()) {
        std::size_t fim = linha.find(' ', i);
        if (fim == std::string::npos)
            fim = linha.size();
        if (fim > i)
            v.push_back(linha.substr(i, fim - i));
        i = fim + 1;
    }
    return v;
}

inline bool webrtc_e_candidato(const std::string& linha) { return linha.compare(0, 12, "a=candidate:") == 0; }

// Pedido que vai para a impressora: só caminhos UDP diretos ("typ host") com IPv4. O Chromium esconde o endereço do
// computador atrás de um nome "<código>.local", que a impressora não resolve: troca pelo IPv4 deste computador na
// rede dela ('ip_local'; vazio = não descobriu, e esses caminhos saem). IPv6 e TCP saem. Fim de linha sempre "\r\n".
// Com o IP à mostra, o navegador anuncia só o endereço da saída para a internet; num computador com duas redes (ou
// VPN) esse pode não ser o da rede da impressora: nesse caso entra na frente o mesmo caminho com o 'ip_local'.
inline std::string webrtc_preparar_offer(const std::string& sdp, const std::string& ip_local, int* caminhos = nullptr)
{
    std::vector<std::string> saida;
    int                      n = 0;
    bool                     tem_ip_local = false;
    std::vector<std::pair<std::size_t, std::string>> gemeos; // posição em 'saida' e a linha com o 'ip_local'
    for (const std::string& l : webrtc_linhas(sdp)) {
        if (!webrtc_e_candidato(l)) {
            saida.push_back(l);
            continue;
        }
        std::vector<std::string> p = webrtc_pedacos(l);
        if (p.size() < 8)
            continue;
        std::string transporte = p[2];
        for (char& c : transporte)
            c = char(std::tolower(static_cast<unsigned char>(c)));
        if (transporte != "udp" || p[6] != "typ" || p[7] != "host")
            continue;
        std::string& endereco = p[4];
        const bool   local    = endereco.size() > 6 && endereco.compare(endereco.size() - 6, 6, ".local") == 0;
        if (local) {
            if (ip_local.empty())
                continue;
            endereco = ip_local;
        } else {
            boost::system::error_code ec;
            boost::asio::ip::make_address_v4(endereco, ec);
            if (ec) // IPv6 ou nome que a impressora não entende
                continue;
        }
        auto montar = [&p] {
            std::string nova;
            for (const std::string& x : p)
                nova += (nova.empty() ? "" : " ") + x;
            return nova;
        };
        const std::string nova = montar();
        if (endereco == ip_local)
            tem_ip_local = true;
        else if (!ip_local.empty()) {
            endereco = ip_local;
            gemeos.emplace_back(saida.size(), montar());
        }
        saida.push_back(nova);
        ++n;
    }
    if (!tem_ip_local) // nenhum caminho anunciado na rede da impressora
        for (auto it = gemeos.rbegin(); it != gemeos.rend(); ++it)
            saida.insert(saida.begin() + std::ptrdiff_t(it->first), it->second);
    if (caminhos != nullptr)
        *caminhos = n;
    return webrtc_juntar(saida);
}

// Resposta da impressora: só valem os caminhos no IP dela mesma (ela também anuncia outras redes e nomes).
inline std::string webrtc_limpar_answer(const std::string& sdp, const std::string& ip_impressora)
{
    std::vector<std::string> saida;
    for (const std::string& l : webrtc_linhas(sdp)) {
        if (webrtc_e_candidato(l)) {
            const std::vector<std::string> p = webrtc_pedacos(l);
            if (p.size() < 6 || p[4] != ip_impressora)
                continue;
        }
        saida.push_back(l);
    }
    return webrtc_juntar(saida);
}

// IPv4 deste computador na rede que alcança a impressora (nada é enviado: o sistema só escolhe a saída). Vazio se
// não descobriu.
inline std::string webrtc_ip_local_para(const std::string& ip_impressora)
{
    namespace asio = boost::asio;
    boost::system::error_code ec;
    const auto                destino = asio::ip::make_address_v4(ip_impressora, ec);
    if (ec)
        return {};
    asio::io_context     ioc;
    asio::ip::udp::socket s(ioc);
    s.connect(asio::ip::udp::endpoint(destino, 8000), ec);
    if (ec)
        return {};
    const asio::ip::udp::endpoint aqui = s.local_endpoint(ec);
    if (ec || !aqui.address().is_v4() || aqui.address().is_unspecified() || aqui.address().is_loopback())
        return {};
    return aqui.address().to_string();
}

// O corpo que a impressora devolveu -> o SDP da resposta. Aceita base64 de JSON (o normal), JSON puro e SDP puro.
inline std::string webrtc_ler_resposta(const std::string& corpo, unsigned status)
{
    using json = nlohmann::json;
    const char* const sem_senha = "Esta impressora exige a senha de vídeo do fabricante; o Filuna ainda não abre essa câmera.";
    std::string t = corpo;
    while (!t.empty() && std::isspace(static_cast<unsigned char>(t.back())))
        t.pop_back();
    while (!t.empty() && std::isspace(static_cast<unsigned char>(t.front())))
        t.erase(0, 1);
    if (status == 401 || status == 403)
        throw WebrtcFrase(sem_senha);
    if (t.compare(0, 3, "v=0") == 0)
        return t;
    json j = json::parse(t, nullptr, false);
    if (!j.is_object()) {
        const std::string aberto = Rtsp::base64_decodificar(t);
        if (aberto.compare(0, 3, "v=0") == 0)
            return aberto;
        j = json::parse(aberto, nullptr, false);
    }
    if (j.is_object()) {
        if (j.contains("sdp") && j["sdp"].is_string() && j["sdp"].get<std::string>().find("v=0") != std::string::npos)
            return j["sdp"].get<std::string>();
        if (j.contains("code") || j.contains("message")) {
            // recusa da impressora. Com senha de vídeo ligada ela responde um erro de "token"
            std::string msg = j.contains("message") && j["message"].is_string() ? j["message"].get<std::string>() : std::string();
            for (char& c : msg)
                c = char(std::tolower(static_cast<unsigned char>(c)));
            const long long code = j.contains("code") && j["code"].is_number_integer() ? j["code"].get<long long>() : 0;
            bool            senha = code == 401 || code == 403;
            for (const char* palavra : {"token", "auth", "passw", "senha", "permission", "forbidden"})
                senha = senha || msg.find(palavra) != std::string::npos;
            if (senha)
                throw WebrtcFrase(sem_senha);
            throw WebrtcFrase("A impressora recusou abrir a câmera agora. Tente de novo em instantes.");
        }
    }
    if (status != 200)
        throw WebrtcFrase("A câmera da impressora não aceitou o pedido (resposta " + std::to_string(status) + ").");
    throw WebrtcFrase("A câmera da impressora respondeu de um jeito que o Filuna não entendeu.");
}

// Leva o pedido até a impressora e traz o corpo da resposta. Tudo em até 8 s.
inline std::string webrtc_postar(const std::string& ip, const std::string& corpo, unsigned& status)
{
    namespace asio  = boost::asio;
    namespace beast = boost::beast;
    namespace http  = boost::beast::http;
    const char* const sem_resposta = "A câmera da impressora não respondeu. Confira se a impressora está ligada e na mesma rede.";
    asio::io_context  ioc;
    beast::tcp_stream s(ioc);
    s.expires_after(std::chrono::seconds(8));
    const asio::ip::tcp::endpoint destino(asio::ip::make_address_v4(ip), 8000);
    beast::error_code ec = Slic3r::run_until_done(ioc, [&](auto&& h) { s.async_connect(destino, h); });
    if (ec)
        throw WebrtcFrase(sem_resposta);
    http::request<http::string_body> pedido{http::verb::post, "/call/webrtc_local", 11};
    pedido.set(http::field::host, ip + ":8000");
    pedido.set(http::field::accept, "*/*");
    pedido.set(http::field::content_type, "plain/text"); // é assim mesmo que a impressora espera
    pedido.set(http::field::connection, "close");
    pedido.body() = corpo;
    pedido.prepare_payload();
    ec = Slic3r::run_until_done(ioc, [&](auto&& h) { http::async_write(s, pedido, h); });
    if (ec)
        throw WebrtcFrase(sem_resposta);
    beast::flat_buffer                         buf;
    http::response_parser<http::string_body> resposta;
    resposta.body_limit(256 * 1024);
    ec = Slic3r::run_until_done(ioc, [&](auto&& h) { http::async_read(s, buf, resposta, h); });
    // algumas respondem sem dizer o tamanho e fecham: o que chegou vale
    if (ec && !(resposta.is_header_done() && !resposta.get().body().empty()))
        throw WebrtcFrase(sem_resposta);
    status = resposta.get().result_int();
    beast::error_code ig;
    s.socket().shutdown(asio::ip::tcp::socket::shutdown_both, ig);
    return resposta.get().body();
}

// A tela pede: abre a câmera WebRTC da impressora 'dev_id' com este pedido (SDP "offer"). Devolve {"sdp": resposta}
// ou lança std::runtime_error com uma frase simples, pronta para a tela. No máximo uma vez a cada 4 s por impressora:
// o repasse repete o aviso "pedir" a cada 5 s e, com 5 s aqui também, o pedido seguinte chegava uns milésimos antes
// do prazo e era recusado (uma tentativa perdida a cada duas).
inline nlohmann::json webrtc_negociar(const std::string& dev_id, const std::string& sdp_offer)
{
    try {
        const std::string ip = CameraRelay::webrtc_ip(dev_id);
        std::string       h, pt, cm;
        if (ip.empty() || !CameraRelay::destino_valido("http://" + ip + "/", h, pt, cm))
            throw WebrtcFrase("Esta impressora não tem câmera WebRTC conhecida pelo Filuna.");
        if (sdp_offer.empty() || sdp_offer.size() > 32u * 1024u)
            throw WebrtcFrase("O pedido de vídeo da tela veio fora do tamanho esperado.");
        {
            static std::mutex                                                   m;
            static std::map<std::string, std::chrono::steady_clock::time_point> ultima;
            std::lock_guard<std::mutex>                                         l(m);
            const auto agora = std::chrono::steady_clock::now();
            auto       it    = ultima.find(dev_id);
            if (it != ultima.end() && agora - it->second < std::chrono::seconds(4))
                throw WebrtcFrase("A câmera desta impressora acabou de ser pedida. Aguarde alguns segundos.");
            ultima[dev_id] = agora;
        }
        int               caminhos = 0;
        const std::string offer    = webrtc_preparar_offer(sdp_offer, webrtc_ip_local_para(ip), &caminhos);
        if (caminhos == 0)
            throw WebrtcFrase("Não deu para achar o caminho de rede deste computador até a impressora.");
        nlohmann::ordered_json envio;
        envio["type"] = "offer";
        envio["sdp"]  = offer;
        unsigned          status = 0;
        const std::string corpo  = webrtc_postar(ip, Rtsp::base64_codificar(envio.dump()), status);
        const std::string answer = webrtc_limpar_answer(webrtc_ler_resposta(corpo, status), ip);
        for (unsigned char ch : answer) // byte fora do texto simples derrubaria a tela ao montar a resposta
            if (ch >= 0x80 || (ch < 0x20 && ch != '\r' && ch != '\n' && ch != '\t'))
                throw WebrtcFrase("A câmera da impressora respondeu de um jeito que o Filuna não entendeu.");
        BOOST_LOG_TRIVIAL(info) << "Filuna câmera WebRTC " << ip << ": a impressora aceitou o pedido de vídeo";
        return {{"sdp", answer}};
    } catch (const WebrtcFrase& e) {
        BOOST_LOG_TRIVIAL(warning) << "Filuna câmera WebRTC (" << dev_id << "): " << e.what();
        throw std::runtime_error(e.what());
    } catch (const std::exception& e) {
        BOOST_LOG_TRIVIAL(warning) << "Filuna câmera WebRTC (" << dev_id << "): " << e.what();
        throw std::runtime_error("Não deu para abrir a câmera da impressora agora. Tente de novo.");
    }
}

}} // namespace Slic3r::Filuna
