#include <catch2/catch_test_macros.hpp>

#include <string>
#include <vector>

#include "slic3r/Utils/FilunaCameraTeste.hpp"

// Filuna 2.5.122, item 26: a autoverificação dizia "câmera falhou" com a câmera da Kobra X (FLV) e da AD5X (MJPEG)
// funcionando.

using namespace Slic3r::Filuna::CameraTeste;

namespace {
const std::string IP = "192.168.1.50";

// Uma câmera falsa: só o endereço `certo` responde, com o tipo dado.
Testar camera(const std::string& certo, const std::string& tipo_da_camera, std::vector<std::string>* pedidos = nullptr)
{
    return [=](const std::string& url, std::string& tipo, std::string& motivo) {
        if (pedidos)
            pedidos->push_back(url);
        if (url == certo) {
            tipo = tipo_da_camera;
            return true;
        }
        motivo = "conexão recusada";
        return false;
    };
}
const auto nunca = [] { return false; };
} // namespace

TEST_CASE("Filuna camera teste: Kobra X com video FLV passa e o codigo nao e guardado", "[filuna][camera_teste]")
{
    const std::string        url = "http://" + IP + ":18088/live/k5DawnaQ";
    std::vector<std::string> pedidos;
    const auto r = avaliar(enderecos(url, url, IP), camera(url, "flv", &pedidos), nunca, true, "flv", false);
    REQUIRE(r.estado == "ok");
    REQUIRE(r.tipo == "flv");
    REQUIRE(pedidos.size() == 1); // o endereço conhecido vem primeiro
    REQUIRE(r.camera_url.empty());
    REQUIRE(r.detalhe.find("k5DawnaQ") == std::string::npos);
    REQUIRE(r.detalhe.find(IP) == std::string::npos);
}

TEST_CASE("Filuna camera teste: AD5X com video MJPEG so no cartao passa", "[filuna][camera_teste]")
{
    const std::string url = "http://" + IP + ":8080/?action=stream";
    const auto        r   = avaliar(enderecos(url, "", IP), camera(url, "mjpeg"), nunca, true, "", false);
    REQUIRE(r.estado == "ok");
    REQUIRE(r.tipo == "mjpeg");
    REQUIRE(r.camera_url.empty()); // o cartão já sabe; gravar trocaria o caminho da tela
}

TEST_CASE("Filuna camera teste: endereco comum achado por palpite e guardado", "[filuna][camera_teste]")
{
    const std::string url = "http://" + IP + "/webcam/?action=snapshot";
    const auto        r   = avaliar(enderecos("", "", IP), camera(url, "jpeg"), nunca, false, "", false);
    REQUIRE(r.estado == "ok");
    REQUIRE(r.camera_url == url);
}

TEST_CASE("Filuna camera teste: sem resposta nao vira falha falsa", "[filuna][camera_teste]")
{
    const auto  muda = camera("", "");
    const auto  url  = "http://" + IP + ":18088/live/abc";
    // já funcionou nesta conexão
    REQUIRE(avaliar(enderecos(url, url, IP), muda, nunca, true, "flv", false).estado == "atencao");
    // a impressora diz que tem câmera, mas não informa onde
    const auto sem = avaliar(enderecos("", "", IP), muda, nunca, true, "", false);
    REQUIRE(sem.estado == "pulado");
    REQUIRE(sem.detalhe.find("não testada") != std::string::npos);
    // sem câmera, sem rede, câmera vendida à parte
    REQUIRE(avaliar(enderecos("", "", IP), muda, nunca, false, "", false).estado == "pulado");
    REQUIRE(avaliar(enderecos("", "", ""), muda, nunca, true, "", false).estado == "pulado");
    REQUIRE(avaliar(enderecos("", "", IP), muda, nunca, false, "", true).estado == "pulado");
}

TEST_CASE("Filuna camera teste: camera informada que nao responde continua falha", "[filuna][camera_teste]")
{
    const std::string url = "http://" + IP + ":8080/?action=stream";
    const auto        r   = avaliar(enderecos(url, url, IP), camera("", ""), nunca, true, "", false);
    REQUIRE(r.estado == "falha");
    REQUIRE(r.detalhe.find("conexão recusada") != std::string::npos);
    REQUIRE(r.detalhe.find(IP) == std::string::npos);
}

TEST_CASE("Filuna camera teste: parar interrompe", "[filuna][camera_teste]")
{
    std::vector<std::string> pedidos;
    const auto r = avaliar(enderecos("", "", IP), camera("", "", &pedidos), [] { return true; }, true, "", false);
    REQUIRE(r.estado == "interrompido");
    REQUIRE(pedidos.empty());
}

TEST_CASE("Filuna camera teste: o que nao pode ser guardado e o que nao se abre", "[filuna][camera_teste]")
{
    REQUIRE(tem_codigo("http://10.0.0.2:18088/live/x"));
    REQUIRE(tem_codigo("http://10.0.0.2/v?token=1"));
    REQUIRE(tem_codigo("http://10.0.0.2/v?a=1&s=2"));
    REQUIRE(tem_codigo("http://u:p@10.0.0.2/v"));
    REQUIRE_FALSE(tem_codigo("http://10.0.0.2:8080/?action=stream"));
    REQUIRE_FALSE(tem_codigo("http://10.0.0.2/webcam/?action=snapshot"));
    for (const auto& e : enderecos("bambu-lan", "webrtc://10.0.0.2:8000/x", ""))
        FAIL(e.url);
    // sem repetir, e a foto do mesmo endereço do vídeo entra na lista
    const std::string v = "http://" + IP + ":8080/?action=stream";
    const auto        l = enderecos(v, v, IP);
    REQUIRE(l.size() == 6);
    REQUIRE(l[0].url == v);
    REQUIRE(l[1].url == "http://" + IP + ":8080/?action=snapshot");
}
