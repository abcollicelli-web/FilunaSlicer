#include <catch2/catch_test_macros.hpp>

#include <string>
#include <thread>

#include <boost/asio.hpp>

#include <nlohmann/json.hpp>

#include "slic3r/Utils/FilunaAnycubicLanAgent.hpp"

using namespace Slic3r;
using json = nlohmann::json;

// Vetores gerados com a implementacao de referencia em Python (anycubic_ha_local, handshake.py).
TEST_CASE("Filuna Anycubic LAN: assinatura do pedido de controle", "[filuna][anycubic]")
{
    const std::string token = "0123456789abcdefFEDCBA9876543210zzzz";
    REQUIRE(FilunaAnycubicLanAgent::sign(token, 1763160000123LL, "aB3xY9") == "2274a70ff49047f5bfe7ba93f6640404");
}

TEST_CASE("Filuna Anycubic LAN: credenciais do broker decifradas", "[filuna][anycubic]")
{
    const std::string token = "0123456789abcdefFEDCBA9876543210zzzz";
    const std::string b64   = "iIHsGEPrcR01FRPj+pvoaE0TYYDiWSy6mLStBTwvgSRCCDRa09jjyQ+595bIFanmQjkYWoPrVehZ+HXCvnkDH1xg5wN92eYp7mJvxBhTlxW9qIQYB+mKCtrQ5nixpFg4";
    const std::string claro = FilunaAnycubicLanAgent::decrypt_ctrl(b64, token, "tok12345");
    const json        d     = json::parse(claro, nullptr, false);
    REQUIRE(d.is_object());
    REQUIRE(d.value("broker", std::string()) == "mqtts://192.168.1.77:9883");
    REQUIRE(d.value("username", std::string()) == "u1");
    REQUIRE(d.value("password", std::string()) == "p@ss");
    REQUIRE(d.value("deviceId", std::string()) == "dev123");
    // chave errada nao pode devolver texto
    REQUIRE(FilunaAnycubicLanAgent::decrypt_ctrl(b64, "curto", "tok12345").empty());
}

TEST_CASE("Filuna Anycubic LAN: estado traduzido para o DeviceManager", "[filuna][anycubic]")
{
    json e;
    e["info"]      = {{"state", "busy"},
                      {"temp", {{"curr_nozzle_temp", 210}, {"target_nozzle_temp", 215}, {"curr_hotbed_temp", 58}, {"target_hotbed_temp", 60}}},
                      {"project", {{"state", "printing"}, {"pause", 0}, {"progress", 10}, {"filename", "cubo.gcode"}, {"remain_time", 40}}}};
    e["tempature"] = {{"curr_nozzle_temp", 214}};
    e["print"]     = {{"progress", 37}, {"curr_layer", 12}, {"total_layers", 90}, {"remain_time", 33}};
    e["multiColorBox"] = {{"multi_color_box", json::array({{{"id", 0}, {"loaded_slot", 1},
                          {"slots", json::array({{{"index", 0}, {"type", "PLA"}, {"color", json::array({255, 0, 16})}},
                                                 {{"index", 1}, {"type", ""}}})}}})}};
    const json p = FilunaAnycubicLanAgent::to_push_status(e)["print"];
    REQUIRE(p.value("gcode_state", std::string()) == "RUNNING");
    REQUIRE(p.value("mc_percent", 0) == 37);
    REQUIRE(p.value("mc_remaining_time", 0) == 33);
    REQUIRE(p.value("layer_num", 0) == 12);
    REQUIRE(p.value("nozzle_temper", 0.0) == 214.0);
    REQUIRE(p.value("bed_target_temper", 0.0) == 60.0);
    REQUIRE(p["ams"]["ams"][0]["tray"][0].value("tray_color", std::string()) == "FF0010FF");
    REQUIRE(p["ams"]["ams"][0]["tray"][0].value("tray_type", std::string()) == "PLA");
    REQUIRE_FALSE(p["ams"]["ams"][0]["tray"][1].contains("tray_type"));
    REQUIRE(p["ams"].value("tray_now", std::string()) == "1");

    e["info"]["project"]["pause"] = 1;
    REQUIRE(FilunaAnycubicLanAgent::to_push_status(e)["print"].value("gcode_state", std::string()) == "PAUSE");
    e["info"]["state"] = "free";
    e["info"]["project"] = {{"state", "finished"}, {"pause", 0}};
    e.erase("print");
    REQUIRE(FilunaAnycubicLanAgent::to_push_status(e)["print"].value("gcode_state", std::string()) == "FINISH");
}

// Kobra X do Joel (18/12/2026): ACE Gen2 com id -1 e um estado de preparo fora da lista.
TEST_CASE("Filuna Anycubic LAN: Kobra X com a unidade de cores -1", "[filuna][anycubic]")
{
    json e;
    e["info"] = {{"state", "busy"}, {"project", {{"state", "printing"}, {"pause", 0}, {"progress", 0}, {"filename", "a.gcode"}}}};
    e["multiColorBox"] = {{"multi_color_box", json::array({{{"id", -1}, {"loaded_slot", 2},
                          {"slots", json::array({{{"index", 0}, {"type", "PLA"}, {"color", json::array({242, 169, 0})}, {"status", 4}},
                                                 {{"index", 1}, {"type", "PLA"}, {"color", json::array({33, 39, 33})}, {"status", 4}},
                                                 {{"index", 2}, {"type", "PLA"}, {"color", json::array({239, 240, 241})}, {"status", 5}},
                                                 {{"index", 3}, {"type", "PLA"}, {"color", json::array({225, 6, 0})}, {"status", 4}}})}}})}};
    const json p = FilunaAnycubicLanAgent::to_push_status(e)["print"];
    // para o Orca a unidade é a primeira (0), nunca -1: o mapa de cores da impressão não pode cair
    REQUIRE(p["ams"]["ams"][0].value("id", std::string()) == "0");
    REQUIRE(p["ams"].value("tray_now", std::string()) == "2");
    REQUIRE(p["ams"]["ams"][0]["tray"][1].value("tray_color", std::string()) == "212721FF");
    // e o id real volta nos comandos para a impressora
    REQUIRE(FilunaAnycubicLanAgent::id_real_da_unidade(e, 0) == -1);
    json kobra3 = e;
    kobra3["multiColorBox"]["multi_color_box"][0]["id"] = 0;
    REQUIRE(FilunaAnycubicLanAgent::id_real_da_unidade(kobra3, 0) == 0);
    REQUIRE(FilunaAnycubicLanAgent::id_real_da_unidade(json::object(), 1) == 1);

    // estado de preparo que o Filuna não conhece: continua em andamento, nunca "livre"
    e["print_estado"] = "ace_preparing";
    REQUIRE(FilunaAnycubicLanAgent::to_push_status(e)["print"].value("gcode_state", std::string()) == "RUNNING");
    e["print_estado"] = "finished";
    REQUIRE(FilunaAnycubicLanAgent::to_push_status(e)["print"].value("gcode_state", std::string()) == "FINISH");
    e["print_estado"] = "stoped";
    REQUIRE(FilunaAnycubicLanAgent::to_push_status(e)["print"].value("gcode_state", std::string()) == "IDLE");
}

TEST_CASE("Filuna Anycubic LAN: video FLV com 200 (Kobra 3) e 206 (Kobra X)", "[filuna][anycubic]")
{
    REQUIRE(FilunaAnycubicLanAgent::resposta_e_flv("HTTP/1.1 200 OK\r\nContent-Type: video/x-flv\r\n\r\nFLV\x01\x05"));
    REQUIRE(FilunaAnycubicLanAgent::resposta_e_flv("HTTP/1.1 206 Partial Content\r\nContent-Type: video/x-flv\r\n\r\nFLV\x01"));
    REQUIRE(FilunaAnycubicLanAgent::resposta_e_flv("HTTP/1.1 206 Partial Content\r\nContent-Type: video/x-flv\r\n\r\n"));
    REQUIRE_FALSE(FilunaAnycubicLanAgent::resposta_e_flv("HTTP/1.1 404 Not Found\r\n\r\nnada"));
    REQUIRE_FALSE(FilunaAnycubicLanAgent::resposta_e_flv("HTTP/1.1 200 OK\r\nContent-Type: text/html\r\n\r\n<html>"));
    REQUIRE_FALSE(FilunaAnycubicLanAgent::resposta_e_flv("lixo"));
}

TEST_CASE("Filuna Anycubic LAN: descreve o comeco do FLV (audio anunciado e codec)", "[filuna][anycubic]")
{
    const std::string cab = "HTTP/1.1 206 Partial Content\r\nContent-Type: video/x-flv\r\n\r\n";
    // cabecalho FLV com audio+video (5), tamanho anterior 0, pacote de video (9) com 5 bytes: 0x17 = quadro-chave H.264
    const std::string flv = std::string("FLV\x01\x05\x00\x00\x00\x09", 9) + std::string(4, '\0') +
                            std::string("\x09\x00\x00\x05\x00\x00\x00\x00\x00\x00\x00\x17\x00\x00\x00\x00", 16);
    REQUIRE(FilunaAnycubicLanAgent::descrever_flv(cab + flv) == "diz ter áudio: sim, vídeo: sim, codec H.264");
    std::string hevc = flv; hevc[13 + 11] = '\x1c';
    REQUIRE(FilunaAnycubicLanAgent::descrever_flv(cab + hevc) == "diz ter áudio: sim, vídeo: sim, codec H.265");
    REQUIRE(FilunaAnycubicLanAgent::descrever_flv(cab) == "sem cabeçalho FLV");
}

TEST_CASE("Filuna Anycubic LAN: sonda da camera pela rede (206 da Kobra X)", "[filuna][anycubic]")
{
    namespace net = boost::asio;
    auto servidor = [](const std::string& resposta) {
        auto ioc = std::make_shared<net::io_context>();
        auto ac  = std::make_shared<net::ip::tcp::acceptor>(*ioc, net::ip::tcp::endpoint(net::ip::make_address("127.0.0.1"), 0));
        const unsigned short porta = ac->local_endpoint().port();
        std::thread t([ioc, ac, resposta] {
            net::ip::tcp::socket c(*ioc);
            ac->accept(c);
            char buf[1024];
            boost::system::error_code ec;
            c.read_some(net::buffer(buf), ec);
            net::write(c, net::buffer(resposta), ec);
            std::this_thread::sleep_for(std::chrono::milliseconds(200)); // o vídeo "continua": não fecha logo
        });
        t.detach();
        return porta;
    };
    REQUIRE(FilunaAnycubicLanAgent::video_responde("127.0.0.1",
                                                   servidor("HTTP/1.1 206 Partial Content\r\nContent-Type: video/x-flv\r\n\r\nFLV\x01\x05\x00")));
    REQUIRE_FALSE(FilunaAnycubicLanAgent::video_responde("127.0.0.1", servidor("HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\n\r\n")));
}

TEST_CASE("Filuna Anycubic LAN: resposta do info vira descoberta", "[filuna][anycubic]")
{
    const json info = {{"cn", "SERIE123"}, {"modelId", "20025"}, {"modelName", "Anycubic Kobra 3 V2"}, {"ctrlType", "lan"}};
    const json d    = json::parse(FilunaAnycubicLanAgent::info_to_discovery_json(info, "192.168.1.50"), nullptr, false);
    REQUIRE(d.value("dev_id", std::string()) == "SERIE123");
    REQUIRE(d.value("dev_ip", std::string()) == "192.168.1.50");
    REQUIRE(d.value("dev_type", std::string()) == "Anycubic Kobra 3 V2");
    REQUIRE(FilunaAnycubicLanAgent::info_to_discovery_json(json::object(), "192.168.1.50").empty());
}
