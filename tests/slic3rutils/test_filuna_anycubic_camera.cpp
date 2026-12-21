#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <memory>
#include <string>
#include <thread>

#include <boost/asio.hpp>

#include <nlohmann/json.hpp>

#include "slic3r/Utils/FilunaAnycubicLanAgent.hpp"

// Filuna 2.5.120 — câmera da Kobra X pelo endereço que a impressora informa no Modo LAN (decisão do dono de 21/12):
// info.urls.rtspUrl / relatório "video" = http://<ip>:18088/live/<código>. Usado como veio, só http:// no mesmo IP,
// tipo verificado pelos primeiros bytes e o código escondido em todo registro.

using namespace Slic3r;
using json = nlohmann::json;

namespace {
// Servidor HTTP de uma resposta só (a impressora falsa do teste).
unsigned short servidor_uma_vez(const std::string& resposta, std::string* pedido = nullptr)
{
    namespace net = boost::asio;
    auto ioc = std::make_shared<net::io_context>();
    auto ac  = std::make_shared<net::ip::tcp::acceptor>(*ioc, net::ip::tcp::endpoint(net::ip::make_address("127.0.0.1"), 0));
    const unsigned short porta = ac->local_endpoint().port();
    std::thread t([ioc, ac, resposta, pedido] {
        net::ip::tcp::socket c(*ioc);
        ac->accept(c);
        char                      buf[2048];
        boost::system::error_code ec;
        const std::size_t         n = c.read_some(net::buffer(buf), ec);
        if (pedido)
            *pedido = std::string(buf, n);
        net::write(c, net::buffer(resposta), ec);
        std::this_thread::sleep_for(std::chrono::milliseconds(200)); // vídeo "continua": não fecha logo
    });
    t.detach();
    return porta;
}
// Porta livre e fechada (ninguém escutando): para o "conexão recusada".
unsigned short porta_fechada()
{
    namespace net = boost::asio;
    net::io_context        ioc;
    net::ip::tcp::acceptor ac(ioc, net::ip::tcp::endpoint(net::ip::make_address("127.0.0.1"), 0));
    return ac.local_endpoint().port(); // fecha ao sair
}
} // namespace

TEST_CASE("Filuna Anycubic camera: mascarar_url esconde codigo e IP", "[filuna][anycubic][camera]")
{
    REQUIRE(FilunaAnycubicLanAgent::mascarar_url("http://192.168.1.50:18088/live/k5DawnaQ") == "http://<ip>:18088/live/***");
    REQUIRE(FilunaAnycubicLanAgent::mascarar_url("camera: initSuccess {\"urls\":{\"rtspUrl\":\"http://10.0.0.9:18088/live/Ab_c-9\"}}") ==
            "camera: initSuccess {\"urls\":{\"rtspUrl\":\"http://<ip>:18088/live/***\"}}");
    REQUIRE(FilunaAnycubicLanAgent::mascarar_url("http://192.168.0.7:18910/gcode_upload?s=SEGREDO123&x=1") ==
            "http://<ip>:18910/gcode_upload?s=***&x=1");
    REQUIRE(FilunaAnycubicLanAgent::mascarar_url("http://h/a?token=abc&sign=def") == "http://<ip>/a?token=***&sign=***");
    // dois endereços na mesma linha; texto comum fica igual
    REQUIRE(FilunaAnycubicLanAgent::mascarar_url("a http://1.2.3.4:1/live/X b rtsp://5.6.7.8/live/Y") ==
            "a http://<ip>:1/live/*** b rtsp://<ip>/live/***");
    REQUIRE(FilunaAnycubicLanAgent::mascarar_url("câmera sem vídeo (tentativa 2)") == "câmera sem vídeo (tentativa 2)");
    // JSON continua JSON
    const std::string bruto = json{{"info", {{"urls", {{"rtspUrl", "http://192.168.1.50:18088/live/TOKENX"}}}}}}.dump();
    const json        m     = json::parse(FilunaAnycubicLanAgent::mascarar_url(bruto), nullptr, false);
    REQUIRE(m.is_object());
    REQUIRE(m["info"]["urls"]["rtspUrl"] == "http://<ip>:18088/live/***");
    REQUIRE(FilunaAnycubicLanAgent::mascarar_url(bruto).find("TOKENX") == std::string::npos);
    REQUIRE(FilunaAnycubicLanAgent::mascarar_url(bruto).find("192.168") == std::string::npos);
}

TEST_CASE("Filuna Anycubic camera: endereco informado pela impressora", "[filuna][anycubic][camera]")
{
    const std::string ip = "192.168.1.50";
    // info.urls.rtspUrl (tspi.at, firmware 1.1.5.3)
    json e = {{"info", {{"urls", {{"rtspUrl", "http://192.168.1.50:18088/live/k5DawnaQ"}}}}}};
    REQUIRE(FilunaAnycubicLanAgent::video_informado(e, ip) == "http://192.168.1.50:18088/live/k5DawnaQ");
    // o relatório "video" (sessão nova) vence o info
    e["video"] = {{"urls", {{"rtspUrl", "http://192.168.1.50:18088/live/NOVO"}}}};
    REQUIRE(FilunaAnycubicLanAgent::video_informado(e, ip) == "http://192.168.1.50:18088/live/NOVO");
    // outro IP, https, rtsp ou caractere estranho: não vale
    for (const char* ruim : {"http://192.168.1.99:18088/live/x", "https://192.168.1.50:18088/live/x", "rtsp://192.168.1.50/live/x",
                             "http://192.168.1.50:18088/live/x\r\nHost: mal", "http://192.168.1.500:18088/live/x",
                             "http://192.168.1.50.mal.com:18088/live/x", "http://192.168.1.50:18088/live/x y"}) {
        json r = {{"info", {{"urls", {{"rtspUrl", ruim}}}}}};
        INFO(ruim);
        REQUIRE(FilunaAnycubicLanAgent::video_informado(r, ip).empty());
    }
    REQUIRE(FilunaAnycubicLanAgent::video_informado(json::object(), ip).empty());
    REQUIRE(FilunaAnycubicLanAgent::video_informado(e, "").empty());
    // a Kobra 3 informa o /flv de sempre: vale igual
    json k3 = {{"info", {{"urls", {{"rtspUrl", "http://192.168.1.50:18088/flv"}}}}}};
    REQUIRE(FilunaAnycubicLanAgent::video_informado(k3, ip) == "http://192.168.1.50:18088/flv");
}

TEST_CASE("Filuna Anycubic camera: tipo do video pelos primeiros bytes", "[filuna][anycubic][camera]")
{
    REQUIRE(FilunaAnycubicLanAgent::tipo_do_video("HTTP/1.1 200 OK\r\nContent-Type: video/x-flv\r\n\r\nFLV\x01\x05") == "flv");
    REQUIRE(FilunaAnycubicLanAgent::tipo_do_video("HTTP/1.1 206 Partial Content\r\n\r\nFLV\x01") == "flv");
    REQUIRE(FilunaAnycubicLanAgent::tipo_do_video("HTTP/1.1 200 OK\r\nContent-Type: video/x-flv\r\n\r\n") == "flv");
    REQUIRE(FilunaAnycubicLanAgent::tipo_do_video(
                "HTTP/1.1 200 OK\r\nContent-Type: multipart/x-mixed-replace;boundary=b\r\n\r\n--b\r\nContent-Type: image/jpeg") == "mjpeg");
    REQUIRE(FilunaAnycubicLanAgent::tipo_do_video(std::string("HTTP/1.1 200 OK\r\nContent-Type: image/jpeg\r\n\r\n\xFF\xD8\xFF", 47)) == "jpeg");
    // o que diz ser FLV mas não é: não vale
    REQUIRE(FilunaAnycubicLanAgent::tipo_do_video("HTTP/1.1 200 OK\r\nContent-Type: video/x-flv\r\n\r\n<html>").empty());
    REQUIRE(FilunaAnycubicLanAgent::tipo_do_video("HTTP/1.1 404 Not Found\r\n\r\nFLV").empty());
    REQUIRE(FilunaAnycubicLanAgent::tipo_do_video("lixo").empty());
}

TEST_CASE("Filuna Anycubic camera: motivo quando nao ha video", "[filuna][anycubic][camera]")
{
    REQUIRE(FilunaAnycubicLanAgent::motivo_sem_video("HTTP/1.1 404 Not Found\r\nContent-Type: text/html\r\n\r\n<ht") ==
            "HTTP/1.1 404 Not Found; Content-Type text/html; primeiros bytes 3c6874");
    REQUIRE(FilunaAnycubicLanAgent::motivo_sem_video("HTTP/1.1 200 OK\r\n\r\n") == "HTTP/1.1 200 OK; sem Content-Type; sem corpo");
    REQUIRE(FilunaAnycubicLanAgent::motivo_sem_video("") == "sem resposta");
}

TEST_CASE("Filuna Anycubic camera: teste pela rede (FLV em /live, 404 em /flv, porta fechada)", "[filuna][anycubic][camera]")
{
    std::string tipo, motivo, pedido;
    // o caminho com código vai exatamente como veio
    const unsigned short p1 = servidor_uma_vez("HTTP/1.1 200 OK\r\nContent-Type: video/x-flv\r\n\r\nFLV\x01\x05\x00", &pedido);
    REQUIRE(FilunaAnycubicLanAgent::testar_video("127.0.0.1", p1, "/live/k5DawnaQ", tipo, motivo));
    REQUIRE(tipo == "flv");
    REQUIRE(pedido.rfind("GET /live/k5DawnaQ HTTP/1.1\r\n", 0) == 0);
    // a Kobra X responde 404 no /flv de sempre
    const unsigned short p2 = servidor_uma_vez("HTTP/1.1 404 Not Found\r\nContent-Type: text/plain\r\nContent-Length: 3\r\n\r\nnao");
    REQUIRE_FALSE(FilunaAnycubicLanAgent::testar_video("127.0.0.1", p2, "/flv", tipo, motivo));
    REQUIRE(tipo.empty());
    REQUIRE(motivo == "HTTP/1.1 404 Not Found; Content-Type text/plain; primeiros bytes 6e616f");
    // ninguém na porta
    REQUIRE_FALSE(FilunaAnycubicLanAgent::testar_video("127.0.0.1", porta_fechada(), "/flv", tipo, motivo));
    REQUIRE(motivo == "conexão recusada");
    // MJPEG
    const unsigned short p3 = servidor_uma_vez("HTTP/1.1 200 OK\r\nContent-Type: multipart/x-mixed-replace; boundary=x\r\n\r\n--x\r\n");
    REQUIRE(FilunaAnycubicLanAgent::testar_video("127.0.0.1", p3, "/?action=stream", tipo, motivo));
    REQUIRE(tipo == "mjpeg");
}

TEST_CASE("Filuna Anycubic camera: controle sem conexao responde na hora quando nao ha conexao em andamento",
          "[filuna][anycubic][luz]")
{
    // Sem conexão e sem aperto de mão em andamento: -2 na hora (nada de espera), como antes.
    FilunaAnycubicLanAgent a("");
    const auto t0 = std::chrono::steady_clock::now();
    REQUIRE(a.send_message_to_printer("SERIE", json{{"filuna", {{"command", "luz"}, {"ligar", true}}}}.dump(), 0, 0) ==
            BAMBU_NETWORK_ERR_CONNECT_FAILED);
    REQUIRE(std::chrono::steady_clock::now() - t0 < std::chrono::milliseconds(500));
    REQUIRE(a.camera_tipo().empty());
}
