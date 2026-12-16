// Filuna: a Creator 5 responde a descoberta so na porta 19000 (grupo 225.0.0.9), nao na 48899.
#include <catch2/catch_all.hpp>

#include "slic3r/Utils/FilunaFlashforgeAgent.hpp"

#include <boost/asio.hpp>

#include <atomic>
#include <string>
#include <thread>

using namespace Slic3r;
namespace net = boost::asio;
using udp     = net::ip::udp;

namespace {

std::string resposta_creator5()
{
    std::string r(276, '\0');
    const std::string nome = "Creator 5 do Jeff", serie = "SNCR5TESTE01";
    std::copy(nome.begin(), nome.end(), r.begin());
    std::copy(serie.begin(), serie.end(), r.begin() + 0x92);
    r[0x8E] = char(0x22), r[0x8F] = char(0xC2); // 8898
    return r;
}

// Impressora falsa: so escuta na porta 19000, como a Creator 5.
struct ImpressoraFalsa
{
    net::io_context   ioc;
    udp::socket       s{ioc};
    std::atomic<bool> rodando{true};
    std::thread       t;
    bool              ok = false;
    ImpressoraFalsa()
    {
        boost::system::error_code ec;
        s.open(udp::v4(), ec);
        s.set_option(net::socket_base::reuse_address(true), ec);
        s.bind(udp::endpoint(net::ip::make_address_v4("127.0.0.1"), 19000), ec);
        ok = !ec;
        s.non_blocking(true, ec);
        t = std::thread([this] {
            char buf[256];
            while (rodando) {
                udp::endpoint             de;
                boost::system::error_code e;
                s.receive_from(net::buffer(buf), de, 0, e);
                if (e) { std::this_thread::sleep_for(std::chrono::milliseconds(20)); continue; }
                const std::string r = resposta_creator5();
                s.send_to(net::buffer(r), de, 0, e);
            }
        });
    }
    ~ImpressoraFalsa() { rodando = false; t.join(); }
};

} // namespace

TEST_CASE("Flashforge discovery reads the Creator 5 reply (276 bytes)", "[Filuna][Flashforge]")
{
    std::string nome, serie;
    REQUIRE(FilunaFlashforgeAgent::parse_discovery(resposta_creator5(), nome, serie));
    CHECK(nome == "Creator 5 do Jeff");
    CHECK(serie == "SNCR5TESTE01");
}

TEST_CASE("Flashforge direct question also reaches a printer that only answers on port 19000", "[Filuna][Flashforge]")
{
    ImpressoraFalsa f;
    if (!f.ok)
        SKIP("porta 19000 ocupada neste computador");
    std::string nome, serie;
    REQUIRE(FilunaFlashforgeAgent::perguntar("127.0.0.1", nome, serie, 2000));
    CHECK(serie == "SNCR5TESTE01");
}

TEST_CASE("Flashforge direct question still works on the old port 48899", "[Filuna][Flashforge]")
{
    std::string nome, serie;
    // ninguem responde: deve voltar false sem travar (o caminho antigo continua igual)
    CHECK_FALSE(FilunaFlashforgeAgent::perguntar("127.0.0.1", nome, serie, 300, 48899));
}
