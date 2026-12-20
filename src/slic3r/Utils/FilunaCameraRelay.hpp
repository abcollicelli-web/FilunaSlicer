#pragma once

// Filuna — repasse local de câmera. Algumas marcas entregam o vídeo ao vivo como HTTP-FLV (Anycubic:
// http://<ip>:18088/flv), sem cabeçalho de permissão para páginas. A tela de Dispositivos (WebView) não pode
// ler esse endereço direto. Este repasse escuta só em 127.0.0.1, busca o vídeo na impressora e entrega os
// mesmos bytes com "Access-Control-Allow-Origin: *", para o tocador da tela (mpegts.js).
//
// Só repassa para endereços de rede local (10.x, 172.16-31.x, 192.168.x, 169.254.x) — não é um proxy aberto.
// Vale para qualquer marca: o agente só precisa informar o endereço da câmera (Filuna::set_camera_url).
//
// Câmera WebRTC (Creality K2, K1C novo, Hi): quem conversa em WebRTC com a impressora é o navegador embutido (tela
// camera-webrtc.js). Ele entrega aqui cada quadro H.264 pronto, por WebSocket ("/webrtc-in"), e este repasse distribui
// como FLV ("/webrtc") para quem estiver vendo: a tela, o site e o app, igual às outras câmeras. As duas rotas exigem
// o código desta execução (token), que só as telas do próprio programa recebem e que nunca sai do computador.

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <ctime>
#include <cstdint>
#include <cstring>
#include <deque>
#include <functional>
#include <map>
#include <cctype>
#include <istream>
#include <iterator>
#include <memory>
#include <mutex>
#include <random>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include <boost/asio/connect.hpp>
#include <boost/asio/read.hpp>
#include <boost/asio/ssl.hpp>

#include "FilunaRtspFlv.hpp"
#include "AsioUtils.hpp"
#include <boost/asio/buffers_iterator.hpp>
#include <boost/asio/io_context.hpp>
#include <boost/asio/ip/tcp.hpp>
#include <boost/asio/read_until.hpp>
#include <boost/asio/steady_timer.hpp>
#include <boost/asio/streambuf.hpp>
#include <boost/asio/write.hpp>
#include <boost/beast/core/flat_buffer.hpp>
#include <boost/beast/websocket.hpp>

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

    // ---- Câmera WebRTC (Creality) ----

    // Código desta execução (128 bits ao acaso, em hexadecimal). Sem ele as rotas "/webrtc-in" e "/webrtc" recusam.
    static const std::string& token()
    {
        static const std::string t = [] {
            static const char  hx[] = "0123456789abcdef";
            std::random_device rd;
            std::string        s;
            for (int i = 0; i < 4; ++i) {
                const std::uint32_t v = static_cast<std::uint32_t>(rd());
                for (int j = 28; j >= 0; j -= 4)
                    s += hx[(v >> j) & 15];
            }
            return s;
        }();
        return t;
    }

    // O cartão da impressora registra aqui o IP da câmera WebRTC; só impressora registrada tem as rotas abertas.
    static void set_webrtc(const std::string& dev_id, const std::string& ip)
    {
        std::lock_guard<std::mutex> l(webrtc_estado().m);
        webrtc_estado().ips[dev_id] = ip;
    }
    static std::string webrtc_ip(const std::string& dev_id)
    {
        std::lock_guard<std::mutex> l(webrtc_estado().m);
        auto it = webrtc_estado().ips.find(dev_id);
        return it == webrtc_estado().ips.end() ? std::string() : it->second;
    }

    // O repasse avisa a tela: "pedir" (alguém quer ver e a câmera não está vindo), "parar" (ninguém vê há 45 s) e
    // "chave" (entrou alguém: pede um quadro inteiro à impressora). Chamado fora da linha da tela.
    static void set_webrtc_aviso(std::function<void(const std::string& evento, const std::string& dev_id)> f)
    {
        std::lock_guard<std::mutex> l(webrtc_estado().m);
        webrtc_estado().aviso = std::move(f);
    }

    // Lê do socket com tempo limite (o read_some comum espera para sempre). No fim do prazo devolve 0 e 'ec' =
    // timed_out. O socket precisa ter o seu próprio io_context, sem outra operação em andamento.
    template<class Buffers>
    static std::size_t ler_com_prazo(boost::asio::ip::tcp::socket& s, const Buffers& b, std::chrono::milliseconds prazo,
                                     boost::system::error_code& ec)
    {
        namespace asio = boost::asio;
        auto&              ioc = static_cast<asio::io_context&>(s.get_executor().context());
        std::size_t        n   = 0;
        bool               feito = false, venceu = false;
        asio::steady_timer t(ioc);
        t.expires_after(prazo);
        t.async_wait([&](const boost::system::error_code& e) {
            if (!e && !feito) {
                venceu = true;
                boost::system::error_code ig;
                s.cancel(ig);
            }
        });
        s.async_read_some(b, [&](const boost::system::error_code& e, std::size_t lidos) {
            feito = true;
            ec    = e;
            n     = lidos;
            t.cancel();
        });
        ioc.restart();
        ioc.run();
        if (venceu && ec)
            ec = asio::error::timed_out;
        return n;
    }

    // Escreve tudo com tempo limite (quem recebe pode ter parado de ler); false = erro ou fim do prazo.
    template<class Buffers>
    static bool escrever_com_prazo(boost::asio::ip::tcp::socket& s, const Buffers& b, std::chrono::milliseconds prazo)
    {
        namespace asio = boost::asio;
        auto&                     ioc = static_cast<asio::io_context&>(s.get_executor().context());
        boost::system::error_code ec  = asio::error::timed_out;
        bool                      feito = false;
        asio::steady_timer        t(ioc);
        t.expires_after(prazo);
        t.async_wait([&](const boost::system::error_code& e) {
            if (!e && !feito) {
                boost::system::error_code ig;
                s.cancel(ig);
            }
        });
        asio::async_write(s, b, [&](const boost::system::error_code& e, std::size_t) {
            feito = true;
            ec    = e;
            t.cancel();
        });
        ioc.restart();
        ioc.run();
        return !ec;
    }

private:
    // Cada ligação tem o seu próprio io_context: as rotas da câmera WebRTC usam operações com tempo limite (as
    // demais continuam lendo e escrevendo direto, como antes).
    struct Ligacao
    {
        boost::asio::io_context      ioc;
        boost::asio::ip::tcp::socket s{ioc};
    };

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
                std::shared_ptr<Ligacao> l;
                try {
                    l = std::make_shared<Ligacao>();
                } catch (const std::exception&) { // sem recursos agora: espera um pouco e tenta de novo
                    std::this_thread::sleep_for(std::chrono::milliseconds(200));
                    continue;
                }
                boost::system::error_code ec;
                m_acc->accept(l->s, ec);
                if (ec)
                    continue;
                std::thread([l] { atender(l->s); }).detach();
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
            // tudo o que já foi lido: a entrada da câmera WebRTC (WebSocket) precisa do pedido inteiro
            const std::string bruto(asio::buffers_begin(pedido.data()), asio::buffers_end(pedido.data()));
            std::istream is(&pedido);
            std::string  metodo, alvo;
            is >> metodo >> alvo;
            auto responder = [&](const std::string& estado) {
                const std::string r = "HTTP/1.1 " + estado + "\r\nAccess-Control-Allow-Origin: *\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
                asio::write(cli, asio::buffer(r), ec);
            };
            const std::string chave_wrtc_in = "/webrtc-in?";
            if (metodo == "GET" && alvo.compare(0, chave_wrtc_in.size(), chave_wrtc_in) == 0) {
                webrtc_entrada(cli, alvo, bruto, responder);
                cli.close(ec);
                return;
            }
            const std::string chave_wrtc = "/webrtc?";
            if (metodo == "GET" && alvo.compare(0, chave_wrtc.size(), chave_wrtc) == 0) {
                camera_webrtc(cli, alvo, responder);
                cli.close(ec);
                return;
            }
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

    // ---------------------------------------------------------------------------------------------------------------
    // Câmera WebRTC (Creality): distribuidor por impressora. Guarda quadros (lista de NAL), não etiquetas FLV: cada
    // pessoa que assiste tem o seu próprio Rtsp::Flv e começa pelo último quadro inteiro (quadro-chave) em memória.
    using Relogio = std::chrono::steady_clock;
    static constexpr std::size_t W_TETO_QUADRO = 2u * 1024u * 1024u; // um quadro
    static constexpr std::size_t W_TETO_GRUPO  = 4u * 1024u * 1024u; // do quadro-chave até o próximo; e a fila de quem assiste

    struct QuadroW
    {
        std::vector<std::string> nals; // sem o prefixo 00 00 01
        std::uint64_t            ms    = 0;
        bool                     chave = false; // tem IDR (NAL 5)
        std::size_t              bytes = 0;
    };
    struct ConsumidorW
    {
        std::deque<std::shared_ptr<const QuadroW>> fila;
        std::size_t                                bytes  = 0;
        bool                                       ver    = true;  // false = só uma foto (não liga a câmera)
        bool                                       fechar = false; // lento demais: o distribuidor mandou sair
    };
    struct CanalW
    {
        std::mutex              m;
        std::condition_variable cv;
        bool                    produtor = false, tem_chave = false, grupo_fora = false;
        Relogio::time_point     produtor_inicio{}, ultimo_quadro{}, grupo_inicio{}, ultimo_pedir{}, sem_consumidor{};
        std::uint64_t           ms_base = 0, ultimo_ms = 0;
        std::vector<std::shared_ptr<const QuadroW>> grupo; // do último quadro-chave para cá
        std::size_t                                 grupo_bytes = 0;
        std::string                                 sps, pps;
        std::set<std::shared_ptr<ConsumidorW>>      consumidores;
    };
    struct EstadoW
    {
        std::mutex                                                  m;
        std::map<std::string, std::string>                          ips;
        std::map<std::string, std::shared_ptr<CanalW>>              canais;
        std::function<void(const std::string&, const std::string&)> aviso;
    };
    static EstadoW& webrtc_estado()
    {
        static EstadoW e;
        return e;
    }
    // nulo quando a impressora não foi registrada por set_webrtc
    static std::shared_ptr<CanalW> webrtc_canal(const std::string& dev_id)
    {
        EstadoW&                    e = webrtc_estado();
        std::lock_guard<std::mutex> l(e.m);
        if (dev_id.empty() || e.ips.find(dev_id) == e.ips.end())
            return nullptr;
        std::shared_ptr<CanalW>& c = e.canais[dev_id];
        if (!c)
            c = std::make_shared<CanalW>();
        return c;
    }
    static void webrtc_avisar(const char* evento, const std::string& dev_id)
    {
        std::function<void(const std::string&, const std::string&)> f;
        {
            std::lock_guard<std::mutex> l(webrtc_estado().m);
            f = webrtc_estado().aviso;
        }
        if (f) {
            try {
                f(evento, dev_id);
            } catch (const std::exception&) {}
        }
    }
    // "/rota?a=1&b=2" -> {a: 1, b: 2}
    static std::map<std::string, std::string> consulta(const std::string& alvo)
    {
        std::map<std::string, std::string> m;
        std::size_t                        i = alvo.find('?');
        while (i != std::string::npos && i + 1 < alvo.size()) {
            const std::size_t fim = alvo.find('&', i + 1);
            const std::string par = alvo.substr(i + 1, fim == std::string::npos ? std::string::npos : fim - i - 1);
            const std::size_t ig  = par.find('=');
            if (ig != std::string::npos)
                m[par.substr(0, ig)] = url_decodificar(par.substr(ig + 1));
            i = fim;
        }
        return m;
    }
    // Separa um quadro H.264 em Annex-B (cada NAL vem depois de 00 00 01 ou 00 00 00 01) e chama 'f' com cada NAL,
    // sem o prefixo.
    template<class F> static void anexo_b(const unsigned char* p, std::size_t n, F&& f)
    {
        const std::size_t nada = std::string::npos;
        std::size_t       ini  = nada, i = 0;
        auto              nal  = [&](std::size_t fim) {
            while (fim > ini && p[fim - 1] == 0) // zeros de enchimento (e o primeiro zero do prefixo de 4 bytes)
                --fim;
            if (fim > ini)
                f(p + ini, fim - ini);
        };
        while (i + 3 <= n) {
            if (p[i + 2] > 1) { // nenhum prefixo começa nestes 3 bytes
                i += 3;
                continue;
            }
            if (p[i] == 0 && p[i + 1] == 0 && p[i + 2] == 1) {
                if (ini != nada)
                    nal(i);
                ini = i + 3;
                i += 3;
            } else
                ++i;
        }
        if (ini != nada)
            nal(n);
    }
    // Com o mutex do canal preso. Alguém quer ver (m=ver) e a câmera não está vindo (sem a tela ligada na entrada, ou
    // sem quadro há 8 s): true no máximo uma vez a cada 5 s.
    static bool webrtc_deve_pedir(CanalW& c, Relogio::time_point agora)
    {
        bool ver = false;
        for (const auto& x : c.consumidores)
            ver = ver || x->ver;
        if (!ver)
            return false;
        const auto desde  = c.ultimo_quadro > c.produtor_inicio ? c.ultimo_quadro : c.produtor_inicio;
        const bool parado = !c.produtor || agora - desde > std::chrono::seconds(8);
        if (!parado || agora - c.ultimo_pedir < std::chrono::seconds(5))
            return false;
        c.ultimo_pedir = agora;
        return true;
    }
    // Com o mutex do canal preso: quem assistia saiu.
    static void webrtc_sair(CanalW& c, const std::shared_ptr<ConsumidorW>& quem)
    {
        if (c.consumidores.erase(quem) > 0 && c.consumidores.empty())
            c.sem_consumidor = Relogio::now();
    }

    // Um quadro que a tela entregou: guarda no grupo atual e põe na fila de cada pessoa que assiste.
    static void webrtc_quadro(const std::string& dev_id, CanalW& c, const unsigned char* p, std::size_t n)
    {
        auto q = std::make_shared<QuadroW>();
        bool tem_sps = false, tem_pps = false;
        std::string sps, pps;
        anexo_b(p, n, [&](const unsigned char* d, std::size_t len) {
            const int t = d[0] & 0x1f;
            if (t == 9 || t == 6) // delimitador e dados extras: o tocador não precisa
                return;
            if (t == 5)
                q->chave = true;
            q->nals.emplace_back(reinterpret_cast<const char*>(d), len);
            q->bytes += len;
            if (t == 7) {
                tem_sps = true;
                sps     = q->nals.back();
            } else if (t == 8) {
                tem_pps = true;
                pps     = q->nals.back();
            }
        });
        if (q->nals.empty())
            return;
        const auto agora = Relogio::now();
        bool       parar = false;
        {
            std::lock_guard<std::mutex> l(c.m);
            if (tem_sps)
                c.sps = sps;
            if (tem_pps)
                c.pps = pps;
            c.ultimo_quadro = agora;
            if (q->chave) {
                // o quadro-chave leva junto os parâmetros do vídeo (SPS/PPS), para quem entrar agora
                if (!tem_pps && !c.pps.empty()) {
                    q->nals.insert(q->nals.begin(), c.pps);
                    q->bytes += c.pps.size();
                }
                if (!tem_sps && !c.sps.empty()) {
                    q->nals.insert(q->nals.begin(), c.sps);
                    q->bytes += c.sps.size();
                }
                c.grupo.clear();
                c.grupo_bytes  = 0;
                c.grupo_fora   = false;
                c.grupo_inicio = agora;
                c.tem_chave    = true;
            }
            if (c.tem_chave) { // antes do primeiro quadro-chave desta transmissão nada é distribuído
                std::uint64_t ms = c.ms_base + std::uint64_t(std::chrono::duration_cast<std::chrono::milliseconds>(agora - c.produtor_inicio).count());
                if (ms <= c.ultimo_ms)
                    ms = c.ultimo_ms + 1; // sempre crescente
                c.ultimo_ms = ms;
                q->ms       = ms;
                if (!c.grupo_fora) {
                    c.grupo.push_back(q);
                    c.grupo_bytes += q->bytes;
                    if (c.grupo_bytes > W_TETO_GRUPO) { // grande demais: sai inteiro; o próximo quadro-chave recomeça
                        c.grupo.clear();
                        c.grupo_bytes = 0;
                        c.grupo_fora  = true;
                    }
                }
                for (auto it = c.consumidores.begin(); it != c.consumidores.end();) {
                    ConsumidorW& x = **it;
                    if (x.bytes + q->bytes > W_TETO_GRUPO) { // não está dando conta: fecha (a tela abre de novo)
                        x.fechar = true;
                        x.fila.clear();
                        x.bytes = 0;
                        it      = c.consumidores.erase(it);
                        if (c.consumidores.empty())
                            c.sem_consumidor = agora;
                        continue;
                    }
                    x.fila.push_back(q);
                    x.bytes += q->bytes;
                    ++it;
                }
            }
            // ninguém vendo há 45 s: pede à tela para desligar a câmera (repete enquanto ela continuar mandando)
            if (c.consumidores.empty() && agora - c.sem_consumidor > std::chrono::seconds(45)) {
                c.sem_consumidor = agora;
                parar            = true;
            }
        }
        c.cv.notify_all();
        if (parar)
            webrtc_avisar("parar", dev_id);
    }

    // Entrada: "GET /webrtc-in?d=<impressora>&k=<token>" vira WebSocket; cada mensagem binária é um quadro H.264 em
    // Annex-B. Uma tela por impressora. 20 s sem mensagem: fecha (a tela abre de novo se alguém ainda quiser ver).
    template<class Responder>
    static void webrtc_entrada(boost::asio::ip::tcp::socket& cli, const std::string& alvo, const std::string& pedido, Responder& responder)
    {
        namespace asio      = boost::asio;
        namespace beast     = boost::beast;
        namespace websocket = boost::beast::websocket;
        std::map<std::string, std::string> q = consulta(alvo);
        if (q["k"] != token()) {
            responder("403 Forbidden");
            return;
        }
        const std::string             dev_id = q["d"];
        const std::shared_ptr<CanalW> canal  = webrtc_canal(dev_id);
        if (!canal) {
            responder("404 Not Found");
            return;
        }
        {
            std::unique_lock<std::mutex> l(canal->m);
            if (canal->produtor) { // já tem uma tela mandando esta câmera
                l.unlock();
                responder("409 Conflict");
                return;
            }
            canal->produtor        = true;
            canal->tem_chave       = false;
            canal->produtor_inicio = Relogio::now();
            if (canal->consumidores.empty())
                canal->sem_consumidor = canal->produtor_inicio;
        }
        try {
            auto& ioc = static_cast<asio::io_context&>(cli.get_executor().context());
            websocket::stream<asio::ip::tcp::socket&> ws(cli);
            websocket::stream_base::timeout          prazo;
            prazo.handshake_timeout = std::chrono::seconds(10);
            prazo.idle_timeout      = std::chrono::seconds(20);
            prazo.keep_alive_pings  = false;
            ws.set_option(prazo);
            ws.read_message_max(W_TETO_QUADRO);
            beast::error_code ec = Slic3r::run_until_done(ioc, [&](auto&& h) { ws.async_accept(asio::buffer(pedido), h); });
            beast::flat_buffer buf;
            while (!ec) {
                buf.consume(buf.size());
                ec = Slic3r::run_until_done(ioc, [&](auto&& h) { ws.async_read(buf, h); });
                if (!ec && ws.got_binary())
                    webrtc_quadro(dev_id, *canal, static_cast<const unsigned char*>(buf.data().data()), buf.size());
            }
        } catch (const std::exception&) {}
        {
            std::lock_guard<std::mutex> l(canal->m);
            canal->produtor  = false;
            canal->tem_chave = false;
            canal->grupo.clear();
            canal->grupo_bytes = 0;
            canal->sps.clear();
            canal->pps.clear();
            canal->ms_base = canal->ultimo_ms + 1; // a próxima transmissão continua a contagem
        }
        canal->cv.notify_all();
    }

    // Saída: "GET /webrtc?d=<impressora>&k=<token>&m=ver|foto" responde FLV: cabeçalho, o grupo em memória e os
    // quadros ao vivo. m=ver liga a câmera (aviso "pedir"); m=foto só aproveita a câmera que já está ligada.
    template<class Responder> static void camera_webrtc(boost::asio::ip::tcp::socket& cli, const std::string& alvo, Responder& responder)
    {
        namespace asio = boost::asio;
        std::map<std::string, std::string> q = consulta(alvo);
        if (q["k"] != token()) {
            responder("403 Forbidden");
            return;
        }
        const std::string             dev_id = q["d"];
        const bool                    ver    = q["m"] != "foto";
        const std::shared_ptr<CanalW> canal  = webrtc_canal(dev_id);
        if (!canal) {
            responder("404 Not Found");
            return;
        }
        const auto eu     = std::make_shared<ConsumidorW>();
        eu->ver           = ver;
        const auto inicio = Relogio::now();
        bool       pedir = false, chave = false, sem_foto = false;
        {
            std::lock_guard<std::mutex> l(canal->m);
            // a tela pode continuar ligada na entrada com a câmera parada (a impressora sumiu da rede): mais de 2 s
            // sem quadro não conta como câmera viva. A foto não espera e quem entra não recebe imagem velha.
            const auto desde = canal->ultimo_quadro > canal->produtor_inicio ? canal->ultimo_quadro : canal->produtor_inicio;
            const bool vivo  = canal->produtor && inicio - desde <= std::chrono::seconds(2);
            if (!ver && !vivo)
                sem_foto = true;
            else {
                if (vivo) {
                    eu->fila.assign(canal->grupo.begin(), canal->grupo.end());
                    // sem quadro inteiro recente: pede um à impressora, para a imagem aparecer logo
                    chave = canal->grupo.empty() || inicio - canal->grupo_inicio > std::chrono::seconds(2);
                } else
                    chave = canal->produtor; // câmera parada: se voltar, começa por um quadro inteiro
                canal->consumidores.insert(eu);
                pedir = ver && webrtc_deve_pedir(*canal, inicio);
            }
        }
        if (sem_foto) { // a câmera não está ligada e foto não liga a câmera
            responder("204 No Content");
            return;
        }
        if (pedir)
            webrtc_avisar("pedir", dev_id);
        if (chave)
            webrtc_avisar("chave", dev_id);
        try {
            Rtsp::Flv     flv;
            bool          comecou = false, tem_base = false;
            std::uint64_t base    = 0;
            auto          ultimo  = inicio;
            auto          pediu_chave = inicio;
            for (;;) {
                std::deque<std::shared_ptr<const QuadroW>> lote;
                bool                                       fechar;
                {
                    std::unique_lock<std::mutex> l(canal->m);
                    canal->cv.wait_for(l, std::chrono::milliseconds(500), [&] { return !eu->fila.empty() || eu->fechar; });
                    fechar = eu->fechar;
                    lote.swap(eu->fila);
                    eu->bytes = 0;
                    pedir     = ver && !fechar && webrtc_deve_pedir(*canal, Relogio::now());
                }
                if (pedir)
                    webrtc_avisar("pedir", dev_id);
                if (fechar)
                    break;
                const auto  agora = Relogio::now();
                std::string out;
                for (const auto& x : lote) {
                    if (!tem_base) { // começa sempre num quadro-chave
                        if (!x->chave)
                            continue;
                        base     = x->ms;
                        tem_base = true;
                    }
                    out += flv.quadro(x->nals, std::uint32_t(x->ms - base));
                }
                if (!lote.empty())
                    ultimo = agora;
                // chegam quadros mas nenhum inteiro (o pedido se perdeu): pede de novo a cada 2 s
                if (!tem_base && !lote.empty() && agora - pediu_chave > std::chrono::seconds(2)) {
                    pediu_chave = agora;
                    webrtc_avisar("chave", dev_id);
                }
                if (out.empty()) {
                    if (!comecou && agora - inicio > std::chrono::seconds(15)) { // a câmera não veio
                        responder("504 Gateway Timeout");
                        break;
                    }
                    if (comecou && agora - ultimo > std::chrono::seconds(10)) // a câmera parou
                        break;
                    continue;
                }
                if (!comecou) { // os mesmos cabeçalhos da câmera RTSP da Bambu
                    out = "HTTP/1.1 200 OK\r\nContent-Type: video/x-flv\r\nAccess-Control-Allow-Origin: *\r\n"
                          "Cache-Control: no-store\r\nConnection: close\r\n\r\n" +
                          flv.cabecalho() + out;
                    comecou = true;
                }
                // nunca com o mutex preso; quem parou de ler não segura a linha para sempre
                if (!escrever_com_prazo(cli, asio::buffer(out), std::chrono::seconds(20)))
                    break;
            }
        } catch (const std::exception&) {}
        std::lock_guard<std::mutex> l(canal->m);
        webrtc_sair(*canal, eu);
    }

    boost::asio::io_context                         m_ioc;
    std::unique_ptr<boost::asio::ip::tcp::acceptor> m_acc;
    int                                             m_porta{0};
};

}} // namespace Slic3r::Filuna
