#include "FilunaConexaoMapa.hpp"

#include <chrono>
#include <cctype>

#include <boost/asio.hpp>
#include <boost/beast/core.hpp>

namespace net   = boost::asio;
namespace beast = boost::beast;

namespace Slic3r { namespace Filuna {

const std::vector<PortaConhecida>& portas_conhecidas()
{
    // Tudo que a gente conhece hoje. "http" com caminho faz GET e confere 200; sem http, só confere se a porta abre.
    static const std::vector<PortaConhecida> tabela = {
        {7125,  "Moonraker (Klipper)",       "controle", "/printer/info",         true },
        {80,    "Web / LAN (HTTP)",          "controle", "/",                     true },
        {5000,  "OctoPrint",                 "controle", "/api/version",          true },
        {4408,  "Fluidd (Anycubic)",         "controle", "/",                     true },
        {8883,  "Bambu MQTT (TLS)",          "controle", "",                      false},
        {9999,  "Creality status",           "status",   "",                      false},
        {8080,  "Câmera MJPEG",              "camera",   "/?action=stream",       true },
        {8000,  "Câmera Creality (WebRTC)",  "camera",   "/",                     true },
        {18088, "Câmera Anycubic (FLV)",     "camera",   "/flv",                  true },
        {322,   "Câmera Bambu (RTSPS)",      "camera",   "",                      false},
        {554,   "Câmera RTSP",               "camera",   "",                      false},
        {8554,  "Câmera RTSP (alt)",         "camera",   "",                      false},
        {18910, "Anycubic envio de arquivo", "arquivo",  "",                      false},
        {990,   "FTPS",                      "arquivo",  "",                      false},
        {21,    "FTP",                       "arquivo",  "",                      false},
        {22,    "SSH",                       "ssh",      "",                      false},
    };
    return tabela;
}

ResultadoPorta testar_porta(const std::string& ip, const PortaConhecida& p, int timeout_ms)
{
    ResultadoPorta r;
    r.porta = p;
    try {
        net::io_context        ioc;
        net::ip::tcp::resolver res(ioc);
        beast::tcp_stream      s(ioc);
        s.expires_after(std::chrono::milliseconds(timeout_ms));
        s.connect(res.resolve(ip, std::to_string(p.porta)));

        if (!p.http) {
            // só precisamos saber se a porta abre
            beast::error_code ec;
            s.socket().shutdown(net::ip::tcp::socket::shutdown_both, ec);
            r.responde = true;
            r.detalhe  = "aberta";
            return r;
        }

        // HTTP: manda um GET e lê a linha de status
        s.expires_after(std::chrono::milliseconds(timeout_ms));
        const std::string get = "GET " + (p.caminho.empty() ? std::string("/") : p.caminho) +
                                " HTTP/1.1\r\nHost: " + ip + "\r\nAccept: */*\r\nConnection: close\r\n\r\n";
        net::write(s, net::buffer(get));

        std::string       dados;
        char              buf[2048];
        beast::error_code ec;
        while (dados.size() < 4096) {
            const std::size_t n = s.read_some(net::buffer(buf), ec);
            if (n)
                dados.append(buf, n);
            if (ec || dados.find("\r\n") != std::string::npos)
                break;
        }
        s.socket().shutdown(net::ip::tcp::socket::shutdown_both, ec);

        const std::string linha = dados.substr(0, dados.find("\r\n"));
        if (linha.find(" 200") != std::string::npos) {
            r.responde = true;
            r.detalhe  = "HTTP 200";
        } else if (linha.find("HTTP/") != std::string::npos) {
            // respondeu HTTP, mas não 200 (401, 404, 503...): a porta está viva, só não nesse caminho
            r.responde = true;
            r.detalhe  = linha;
        } else if (!dados.empty()) {
            r.responde = true;
            r.detalhe  = "aberta (sem HTTP)";
        } else {
            r.detalhe = "sem resposta";
        }
        return r;
    } catch (const std::exception& e) {
        const std::string msg = e.what();
        if (msg.find("refused") != std::string::npos)
            r.detalhe = "porta fechada";
        else if (msg.find("imeout") != std::string::npos || msg.find("expired") != std::string::npos)
            r.detalhe = "sem resposta (tempo esgotado)";
        else if (msg.find("resolve") != std::string::npos || msg.find("Host") != std::string::npos)
            r.detalhe = "endereço não encontrado";
        else
            r.detalhe = "sem conexão";
        return r;
    }
}

std::vector<ResultadoPorta> mapear(const std::string& ip, int timeout_ms)
{
    std::vector<ResultadoPorta> saida;
    for (const PortaConhecida& p : portas_conhecidas())
        saida.push_back(testar_porta(ip, p, timeout_ms));
    return saida;
}

nlohmann::json mapear_json(const std::string& ip, int timeout_ms)
{
    nlohmann::json portas = nlohmann::json::array();
    nlohmann::json chega = nlohmann::json::array(), nao = nlohmann::json::array();
    for (const ResultadoPorta& r : mapear(ip, timeout_ms)) {
        portas.push_back({{"porta", r.porta.porta}, {"nome", r.porta.nome}, {"tipo", r.porta.tipo},
                          {"responde", r.responde}, {"detalhe", r.detalhe}});
        (r.responde ? chega : nao).push_back(r.porta.nome);
    }
    return {{"ip", ip}, {"portas", portas}, {"resumo", {{"chega", chega}, {"nao_chega", nao}}}};
}

}} // namespace Slic3r::Filuna
