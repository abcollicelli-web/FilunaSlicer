#pragma once

// Filuna — repasse local de câmera. Algumas marcas entregam o vídeo ao vivo como HTTP-FLV (Anycubic:
// http://<ip>:18088/flv), sem cabeçalho de permissão para páginas. A tela de Dispositivos (WebView) não pode
// ler esse endereço direto. Este repasse escuta só em 127.0.0.1, busca o vídeo na impressora e entrega os
// mesmos bytes com "Access-Control-Allow-Origin: *", para o tocador da tela (mpegts.js).
//
// Só repassa para endereços de rede local (10.x, 172.16-31.x, 192.168.x, 169.254.x) — não é um proxy aberto.
// Vale para qualquer marca: o agente só precisa informar o endereço da câmera (Filuna::set_camera_url).

#include <atomic>
#include <chrono>
#include <ctime>
#include <cstdint>
#include <cstring>
#include <map>
#include <cctype>
#include <istream>
#include <iterator>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

#include <boost/asio/connect.hpp>
#include <boost/asio/read.hpp>
#include <boost/asio/ssl.hpp>

#include "FilunaRtspFlv.hpp"
#include <boost/asio/io_context.hpp>
#include <boost/asio/ip/tcp.hpp>
#include <boost/asio/read_until.hpp>
#include <boost/asio/streambuf.hpp>
#include <boost/asio/write.hpp>

namespace Slic3r { namespace Filuna {

class CameraRelay
{
public:
    // Porta do repasse (0 se não conseguiu abrir). Sobe na primeira chamada.
    static int porta()
    {
        static CameraRelay r;
        return r.m_porta;
    }

    // "http://192.168.1.99:18088/flv" -> host, porta, caminho; false se não for http de rede local
    static bool destino_valido(const std::string& url, std::string& host, std::string& port, std::string& caminho)
    {
        const std::string p = "http://";
        if (url.compare(0, p.size(), p) != 0)
            return false;
        const std::size_t barra = url.find('/', p.size());
        std::string       hp    = url.substr(p.size(), barra == std::string::npos ? std::string::npos : barra - p.size());
        caminho                 = barra == std::string::npos ? "/" : url.substr(barra);
        const std::size_t dp    = hp.find(':');
        host                    = hp.substr(0, dp);
        port                    = dp == std::string::npos ? "80" : hp.substr(dp + 1);
        boost::system::error_code ec;
        const auto a = boost::asio::ip::make_address_v4(host, ec);
        if (ec)
            return false;
        const auto b = a.to_bytes();
        return b[0] == 10 || (b[0] == 172 && b[1] >= 16 && b[1] <= 31) || (b[0] == 192 && b[1] == 168) || (b[0] == 169 && b[1] == 254);
    }

    // Câmera da Bambu em modo LAN (A1, A1 mini, P1, A2): JPEG por TLS na porta 6000, com o código de acesso. O
    // agente registra IP e código aqui; a tela só recebe "/bambu?d=<serie>" (o código não vai para a página).
    static void set_bambu(const std::string& dev_id, const std::string& ip, const std::string& codigo)
    {
        std::lock_guard<std::mutex> l(bambu_mutex());
        AcessoBambu& a = bambu_map()[dev_id];
        a.ip           = ip;
        a.codigo       = codigo;
    }

    // P2S, X1, H2: vídeo RTSPS ("rtsps://<ip>:322/streaming/live/1", do relatório da impressora), entregue como FLV
    static void set_bambu_rtsp(const std::string& dev_id, const std::string& rtsp_url)
    {
        std::lock_guard<std::mutex> l(bambu_mutex());
        bambu_map()[dev_id].rtsp = rtsp_url;
    }

    static std::string url_decodificar(const std::string& s)
    {
        std::string o;
        for (std::size_t i = 0; i < s.size(); ++i) {
            if (s[i] == '%' && i + 2 < s.size()) {
                o += char(std::stoi(s.substr(i + 1, 2), nullptr, 16));
                i += 2;
            } else
                o += s[i] == '+' ? ' ' : s[i];
        }
        return o;
    }

private:
    CameraRelay()
    {
        namespace asio = boost::asio;
        using tcp      = asio::ip::tcp;
        try {
            m_acc = std::make_unique<tcp::acceptor>(m_ioc, tcp::endpoint(asio::ip::make_address_v4("127.0.0.1"), 0));
            m_porta = m_acc->local_endpoint().port();
        } catch (const std::exception&) {
            m_porta = 0;
            return;
        }
        std::thread([this] {
            for (;;) {
                auto s = std::make_shared<tcp::socket>(m_ioc);
                boost::system::error_code ec;
                m_acc->accept(*s, ec);
                if (ec)
                    continue;
                std::thread([s] { atender(*s); }).detach();
            }
        }).detach();
    }

    static void atender(boost::asio::ip::tcp::socket& cli)
    {
        namespace asio = boost::asio;
        using tcp      = asio::ip::tcp;
        boost::system::error_code ec;
        try {
            asio::streambuf pedido;
            asio::read_until(cli, pedido, "\r\n\r\n");
            std::istream is(&pedido);
            std::string  metodo, alvo;
            is >> metodo >> alvo;
            auto responder = [&](const std::string& estado) {
                const std::string r = "HTTP/1.1 " + estado + "\r\nAccess-Control-Allow-Origin: *\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
                asio::write(cli, asio::buffer(r), ec);
            };
            const std::string chave_rtsp = "/bambu-rtsp?d=";
            if (metodo == "GET" && alvo.compare(0, chave_rtsp.size(), chave_rtsp) == 0) {
                camera_bambu_rtsp(cli, url_decodificar(alvo.substr(chave_rtsp.size())), responder);
                cli.close(ec);
                return;
            }
            const std::string chave_bambu = "/bambu?d=";
            if (metodo == "GET" && alvo.compare(0, chave_bambu.size(), chave_bambu) == 0) {
                camera_bambu(cli, url_decodificar(alvo.substr(chave_bambu.size())), responder);
                cli.close(ec);
                return;
            }
            const std::string chave = "/cam?u=";
            std::string       host, port, caminho;
            if (metodo != "GET" || alvo.compare(0, chave.size(), chave) != 0 ||
                !destino_valido(url_decodificar(alvo.substr(chave.size())), host, port, caminho)) {
                responder("400 Bad Request");
                return;
            }
            if (caminho.compare(0, 32, "/server/files/camera/monitor.jpg") == 0) {
                camera_snapmaker(cli, host, port);
                cli.close(ec);
                return;
            }
            asio::io_context ioc;
            tcp::resolver    res(ioc);
            tcp::socket      imp(ioc);
            asio::connect(imp, res.resolve(host, port), ec);
            if (ec) {
                responder("502 Bad Gateway");
                return;
            }
            const std::string get = "GET " + caminho + " HTTP/1.1\r\nHost: " + host + ":" + port + "\r\nAccept: */*\r\nConnection: close\r\n\r\n";
            asio::write(imp, asio::buffer(get));
            // cabeçalho da impressora: só interessa saber se o corpo vem em pedaços (chunked); o que sobrar
            // depois dele já é vídeo
            asio::streambuf resposta;
            asio::read_until(imp, resposta, "\r\n\r\n");
            bool        pedacos = false;
            std::string sobra, tipo = "video/x-flv";
            {
                std::istream rs(&resposta);
                std::string  linha;
                while (std::getline(rs, linha) && linha != "\r") {
                    std::string l = linha;
                    for (char& c : l)
                        c = char(std::tolower(static_cast<unsigned char>(c)));
                    if (l.find("transfer-encoding:") == 0 && l.find("chunked") != std::string::npos)
                        pedacos = true;
                    if (l.find("content-type:") == 0) { // MJPEG (multipart) ou FLV: repassa como veio
                        tipo = linha.substr(13);
                        while (!tipo.empty() && (tipo.back() == '\r' || tipo.back() == ' '))
                            tipo.pop_back();
                        while (!tipo.empty() && tipo.front() == ' ')
                            tipo.erase(0, 1);
                    }
                }
                sobra.assign(std::istreambuf_iterator<char>(rs), std::istreambuf_iterator<char>());
            }
            const std::string cab = "HTTP/1.1 200 OK\r\nContent-Type: " + tipo + "\r\nAccess-Control-Allow-Origin: *\r\n"
                                    "Cache-Control: no-store\r\nConnection: close\r\n\r\n";
            asio::write(cli, asio::buffer(cab));
            char buf[16384];
            auto ler_mais = [&]() { // acrescenta bytes da impressora em `sobra`; false = acabou
                const std::size_t n = imp.read_some(asio::buffer(buf), ec);
                if (ec || n == 0)
                    return false;
                sobra.append(buf, n);
                return true;
            };
            if (!pedacos) {
                for (;;) {
                    if (!sobra.empty()) {
                        asio::write(cli, asio::buffer(sobra), ec);
                        if (ec)
                            break; // a tela fechou o vídeo
                        sobra.clear();
                    }
                    if (!ler_mais())
                        break;
                }
            } else {
                // "<tamanho em hex>\r\n<dados>\r\n" repetido; entrega só os dados
                for (;;) {
                    std::size_t fim;
                    while ((fim = sobra.find("\r\n")) == std::string::npos)
                        if (!ler_mais())
                            goto fim_do_video;
                    {
                        const std::size_t tam = std::stoul(sobra.substr(0, fim), nullptr, 16);
                        if (tam == 0)
                            break;
                        sobra.erase(0, fim + 2);
                        while (sobra.size() < tam + 2)
                            if (!ler_mais())
                                goto fim_do_video;
                        asio::write(cli, asio::buffer(sobra.data(), tam), ec);
                        if (ec)
                            break;
                        sobra.erase(0, tam + 2);
                    }
                }
            fim_do_video:;
            }
        } catch (const std::exception&) {}
        cli.close(ec);
    }

    struct AcessoBambu
    {
        std::string ip, codigo, rtsp;
    };

    template<class Responder> static void camera_bambu_rtsp(boost::asio::ip::tcp::socket& cli, const std::string& dev_id, Responder& responder)
    {
        AcessoBambu a;
        {
            std::lock_guard<std::mutex> l(bambu_mutex());
            auto it = bambu_map().find(dev_id);
            if (it != bambu_map().end())
                a = it->second;
        }
        // "rtsps://ip:322/caminho" -> ip, porta, caminho (só rede local, como o resto do repasse)
        const std::string pre = "rtsps://";
        std::string       host, porta, caminho, h, pt, cm;
        if (a.rtsp.compare(0, pre.size(), pre) == 0) {
            const std::size_t barra = a.rtsp.find('/', pre.size());
            const std::string hp    = a.rtsp.substr(pre.size(), barra == std::string::npos ? std::string::npos : barra - pre.size());
            caminho                 = barra == std::string::npos ? std::string("/streaming/live/1") : a.rtsp.substr(barra);
            const std::size_t dp    = hp.find(':');
            host                    = hp.substr(0, dp);
            porta                   = dp == std::string::npos ? std::string("322") : hp.substr(dp + 1);
        }
        if (host.empty() || a.codigo.empty() || !destino_valido("http://" + host + "/", h, pt, cm)) {
            responder("404 Not Found");
            return;
        }
        bool                      comecou = false;
        boost::system::error_code ec;
        const std::string erro = Rtsp::tocar(host, porta, caminho, "bblp", a.codigo, [&](const std::string& bytes) {
            if (!comecou) {
                const std::string cab = "HTTP/1.1 200 OK\r\nContent-Type: video/x-flv\r\nAccess-Control-Allow-Origin: *\r\n"
                                        "Cache-Control: no-store\r\nConnection: close\r\n\r\n";
                boost::asio::write(cli, boost::asio::buffer(cab), ec);
                comecou = true;
            }
            if (!ec)
                boost::asio::write(cli, boost::asio::buffer(bytes), ec);
            return !ec; // false = a tela fechou o vídeo
        });
        if (!comecou)
            responder("502 Bad Gateway");
        (void) erro;
    }
    static std::mutex& bambu_mutex()
    {
        static std::mutex m;
        return m;
    }
    static std::map<std::string, AcessoBambu>& bambu_map()
    {
        static std::map<std::string, AcessoBambu> m;
        return m;
    }

    // Lê os quadros da câmera da Bambu (cabeçalho de 16 bytes com o tamanho em little-endian + JPEG) e entrega
    // como MJPEG (multipart/x-mixed-replace), que o <img> da tela mostra direto.
    template<class Responder> static void camera_bambu(boost::asio::ip::tcp::socket& cli, const std::string& dev_id, Responder& responder)
    {
        namespace asio = boost::asio;
        namespace ssl  = asio::ssl;
        using tcp      = asio::ip::tcp;
        AcessoBambu a;
        {
            std::lock_guard<std::mutex> l(bambu_mutex());
            auto it = bambu_map().find(dev_id);
            if (it != bambu_map().end())
                a = it->second;
        }
        std::string h, pt, cm;
        if (a.ip.empty() || a.codigo.empty() || !destino_valido("http://" + a.ip + "/", h, pt, cm)) {
            responder("404 Not Found");
            return;
        }
        boost::system::error_code ec;
        asio::io_context          ioc;
        ssl::context              ctx(ssl::context::tls_client);
        ctx.set_verify_mode(ssl::verify_none); // certificado próprio da impressora
        ssl::stream<tcp::socket> imp(ioc, ctx);
        tcp::resolver            res(ioc);
        asio::connect(imp.next_layer(), res.resolve(a.ip, "6000", ec), ec);
        if (!ec)
            imp.handshake(ssl::stream_base::client, ec);
        if (ec) {
            responder("502 Bad Gateway");
            return;
        }
        unsigned char auth[80] = {0};
        auto le32 = [&auth](int pos, std::uint32_t v) {
            for (int i = 0; i < 4; ++i)
                auth[pos + i] = static_cast<unsigned char>((v >> (8 * i)) & 0xff);
        };
        le32(0, 0x40);
        le32(4, 0x3000);
        std::memcpy(auth + 16, "bblp", 4);
        std::memcpy(auth + 48, a.codigo.data(), std::min<std::size_t>(32, a.codigo.size()));
        asio::write(imp, asio::buffer(auth), ec);
        if (ec) {
            responder("502 Bad Gateway");
            return;
        }
        const std::string cab = "HTTP/1.1 200 OK\r\nContent-Type: multipart/x-mixed-replace; boundary=filunaquadro\r\n"
                                "Access-Control-Allow-Origin: *\r\nCache-Control: no-store\r\nConnection: close\r\n\r\n";
        asio::write(cli, asio::buffer(cab), ec);
        std::string jpg;
        while (!ec) {
            unsigned char q[16];
            asio::read(imp, asio::buffer(q), ec);
            if (ec)
                break;
            const std::uint32_t n = std::uint32_t(q[0]) | (std::uint32_t(q[1]) << 8) | (std::uint32_t(q[2]) << 16) | (std::uint32_t(q[3]) << 24);
            if (n == 0 || n > 8u * 1024u * 1024u)
                break;
            jpg.resize(n);
            asio::read(imp, asio::buffer(&jpg[0], n), ec);
            if (ec)
                break;
            const std::string parte = "--filunaquadro\r\nContent-Type: image/jpeg\r\nContent-Length: " + std::to_string(n) + "\r\n\r\n";
            asio::write(cli, asio::buffer(parte), ec);
            if (!ec)
                asio::write(cli, asio::buffer(jpg), ec);
            if (!ec)
                asio::write(cli, asio::buffer(std::string("\r\n")), ec);
        }
        imp.next_layer().close(ec);
    }

    // Snapmaker U1 (firmware de fábrica): a câmera grava uma foto em /server/files/camera/monitor.jpg, mas só enquanto
    // alguém pede "camera.start_monitor" pelo websocket do Moonraker; sem isso a foto para. O repasse acorda a câmera a
    // cada 10 s e entrega a foto mais recente como MJPEG (multipart/x-mixed-replace), que o <img> da tela mostra direto.
    static void acordar_snapmaker(const std::string& host, const std::string& port)
    {
        namespace asio = boost::asio;
        using tcp      = asio::ip::tcp;
        boost::system::error_code ec;
        asio::io_context          ioc;
        tcp::resolver             res(ioc);
        tcp::socket               s(ioc);
        asio::connect(s, res.resolve(host, port, ec), ec);
        if (ec)
            return;
        const std::string up = "GET /websocket HTTP/1.1\r\nHost: " + host + ":" + port +
                               "\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Key: ZmlsdW5hY2FtZXJhMDAxMg==\r\n"
                               "Sec-WebSocket-Version: 13\r\n\r\n";
        asio::write(s, asio::buffer(up), ec);
        asio::streambuf r;
        if (!ec)
            asio::read_until(s, r, "\r\n\r\n", ec);
        std::string linha;
        std::istream rs(&r);
        std::getline(rs, linha);
        if (ec || linha.find(" 101") == std::string::npos)
            return;
        const std::string msg = "{\"jsonrpc\":\"2.0\",\"method\":\"camera.start_monitor\",\"params\":{\"domain\":\"lan\",\"interval\":0},\"id\":"
                                + std::to_string(std::time(nullptr) % 100000) + "}";
        // quadro de texto do cliente: sempre mascarado (RFC 6455)
        // tamanho no menor formato (RFC 6455 5.2): até 125 bytes cabe no próprio cabeçalho
        std::string q;
        q += char(0x81);
        if (msg.size() < 126)
            q += char(0x80 | msg.size());
        else {
            q += char(0x80 | 126);
            q += char((msg.size() >> 8) & 0xff);
            q += char(msg.size() & 0xff);
        }
        const unsigned char m[4] = {0x46, 0x69, 0x6c, 0x75};
        q.append(reinterpret_cast<const char*>(m), 4);
        for (std::size_t i = 0; i < msg.size(); ++i)
            q += char(msg[i] ^ m[i % 4]);
        asio::write(s, asio::buffer(q), ec);
        std::this_thread::sleep_for(std::chrono::milliseconds(300)); // deixa o pedido chegar antes de fechar
        s.close(ec);
    }

    static bool foto_snapmaker(const std::string& host, const std::string& port, std::string& jpg)
    {
        namespace asio = boost::asio;
        using tcp      = asio::ip::tcp;
        boost::system::error_code ec;
        asio::io_context          ioc;
        tcp::resolver             res(ioc);
        tcp::socket               s(ioc);
        asio::connect(s, res.resolve(host, port, ec), ec);
        if (ec)
            return false;
        const std::string get = "GET /server/files/camera/monitor.jpg HTTP/1.1\r\nHost: " + host + ":" + port +
                                "\r\nAccept: image/jpeg\r\nConnection: close\r\n\r\n";
        asio::write(s, asio::buffer(get), ec);
        std::string tudo;
        char        buf[16384];
        while (!ec && tudo.size() < 8u * 1024u * 1024u) {
            const std::size_t n = s.read_some(asio::buffer(buf), ec);
            tudo.append(buf, n);
        }
        const std::size_t fim = tudo.find("\r\n\r\n");
        if (fim == std::string::npos || tudo.substr(0, tudo.find("\r\n")).find(" 200") == std::string::npos)
            return false;
        jpg = tudo.substr(fim + 4);
        return jpg.size() > 2 && static_cast<unsigned char>(jpg[0]) == 0xFF && static_cast<unsigned char>(jpg[1]) == 0xD8;
    }

    static void camera_snapmaker(boost::asio::ip::tcp::socket& cli, const std::string& host, const std::string& port)
    {
        namespace asio = boost::asio;
        boost::system::error_code ec;
        const std::string cab = "HTTP/1.1 200 OK\r\nContent-Type: multipart/x-mixed-replace; boundary=filunaquadro\r\n"
                                "Access-Control-Allow-Origin: *\r\nCache-Control: no-store\r\nConnection: close\r\n\r\n";
        asio::write(cli, asio::buffer(cab), ec);
        auto acordado = std::chrono::steady_clock::time_point{};
        const auto inicio = std::chrono::steady_clock::now();
        auto        ultima_foto = inicio;
        std::string jpg;
        // até 2 h por tela aberta; sem nenhuma foto por 1 min, desiste (a tela mostra "sem câmera")
        while (!ec && std::chrono::steady_clock::now() - inicio < std::chrono::hours(2) &&
               std::chrono::steady_clock::now() - ultima_foto < std::chrono::minutes(1)) {
            if (std::chrono::steady_clock::now() - acordado > std::chrono::seconds(10)) {
                acordar_snapmaker(host, port);
                acordado = std::chrono::steady_clock::now();
            }
            if (foto_snapmaker(host, port, jpg)) {
                ultima_foto = std::chrono::steady_clock::now();
                const std::string parte = "--filunaquadro\r\nContent-Type: image/jpeg\r\nContent-Length: " + std::to_string(jpg.size()) + "\r\n\r\n";
                asio::write(cli, asio::buffer(parte), ec);
                if (!ec)
                    asio::write(cli, asio::buffer(jpg), ec);
                if (!ec)
                    asio::write(cli, asio::buffer(std::string("\r\n")), ec);
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(700));
        }
    }

    boost::asio::io_context                         m_ioc;
    std::unique_ptr<boost::asio::ip::tcp::acceptor> m_acc;
    int                                             m_porta{0};
};

}} // namespace Slic3r::Filuna
