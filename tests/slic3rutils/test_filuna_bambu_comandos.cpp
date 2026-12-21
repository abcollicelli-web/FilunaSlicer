// Filuna — agente LAN da Bambu Lab: eixos iguais ao Bambu Studio, resposta real dos comandos (result/reason/err_code),
// trava do Modo Desenvolvedor só informada, pular peça repassado sem mudança e tipo da câmera por modelo.
// Tudo com um broker MQTT falso dentro do teste (sem TLS). O ensaio com TLS fica no caso escondido "[lab_bambu]", rodado
// contra o emulador /root/trabalho/lab-120-bambu/emu_bambu_comandos.py. Nenhuma impressora real.

#include <catch2/catch_test_macros.hpp>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdlib>
#include <future>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include <boost/asio/io_context.hpp>
#include <boost/asio/ip/tcp.hpp>
#include <boost/asio/write.hpp>
#include <nlohmann/json.hpp>

#include "slic3r/Utils/FilunaBambuLanAgent.hpp"
#include "slic3r/Utils/FilunaMqttClient.hpp"

using namespace Slic3r;
namespace mqtt = Slic3r::Filuna::mqtt;
namespace net  = boost::asio;
using tcp      = net::ip::tcp;
using json     = nlohmann::json;

namespace {

// Broker MQTT de teste (TCP sem TLS): um cliente, confere usuário/senha, guarda o que ele publica e manda mensagens
// no tópico device/<serial>/report quando o teste pede.
class BrokerComandos
{
public:
    explicit BrokerComandos(std::string code) : m_code(std::move(code)), m_acceptor(m_ioc, tcp::endpoint(net::ip::make_address("127.0.0.1"), 0))
    {
        m_thread = std::thread([this] { run(); });
    }
    ~BrokerComandos()
    {
        m_stop = true;
        boost::system::error_code ec;
        m_acceptor.close(ec);
        {
            std::lock_guard<std::mutex> l(m_mx);
            if (m_sock)
                m_sock->close(ec);
        }
        m_thread.join();
    }
    unsigned short port() const { return m_acceptor.local_endpoint().port(); }

    std::vector<std::pair<std::string, std::string>> published()
    {
        std::lock_guard<std::mutex> l(m_mx);
        return m_published;
    }
    void report(const std::string& serial, const std::string& js)
    {
        std::lock_guard<std::mutex> l(m_mx);
        if (m_sock) {
            boost::system::error_code ec;
            net::write(*m_sock, net::buffer(mqtt::publish_packet("device/" + serial + "/report", js)), ec);
        }
    }
    bool wait_published(std::size_t n, std::chrono::milliseconds t = std::chrono::seconds(5))
    {
        std::unique_lock<std::mutex> l(m_mx);
        return m_cv.wait_for(l, t, [&] { return m_published.size() >= n; });
    }

private:
    void run()
    {
        boost::system::error_code ec;
        auto                      sock = std::make_shared<tcp::socket>(m_ioc);
        m_acceptor.accept(*sock, ec);
        if (ec)
            return;
        {
            std::lock_guard<std::mutex> l(m_mx);
            m_sock = sock;
        }
        std::string buf;
        char        tmp[4096];
        while (!m_stop) {
            const std::size_t n = sock->read_some(net::buffer(tmp), ec);
            if (ec)
                return;
            buf.append(tmp, n);
            std::uint8_t tf;
            std::string  body;
            std::size_t  used;
            while (mqtt::decode_packet(buf, tf, body, used)) {
                buf.erase(0, used);
                handle(*sock, tf, body);
            }
        }
    }
    static std::string read_str(const std::string& b, std::size_t& p)
    {
        const std::size_t l = (std::size_t(std::uint8_t(b[p])) << 8) | std::uint8_t(b[p + 1]);
        std::string       s = b.substr(p + 2, l);
        p += 2 + l;
        return s;
    }
    void handle(tcp::socket& s, std::uint8_t tf, const std::string& body)
    {
        boost::system::error_code ec;
        switch (tf & 0xF0) {
        case 0x10: {
            std::size_t p = 0;
            read_str(body, p);
            const std::uint8_t flags = std::uint8_t(body[p + 1]);
            p += 4;
            read_str(body, p);
            std::string user, password;
            if (flags & 0x80) user = read_str(body, p);
            if (flags & 0x40) password = read_str(body, p);
            const char rc    = (user == "bblp" && password == m_code) ? 0 : 5;
            const char ack[] = {0x20, 0x02, 0x00, rc};
            std::lock_guard<std::mutex> l(m_mx);
            net::write(s, net::buffer(ack, 4), ec);
            break;
        }
        case 0x80: {
            const char ack[] = {char(0x90), 0x03, body[0], body[1], 0x00};
            std::lock_guard<std::mutex> l(m_mx);
            net::write(s, net::buffer(ack, 5), ec);
            break;
        }
        case 0x30: {
            std::string topic, payload;
            if (mqtt::decode_publish(tf, body, topic, payload)) {
                std::lock_guard<std::mutex> l(m_mx);
                m_published.emplace_back(topic, payload);
                m_cv.notify_all();
            }
            break;
        }
        case 0xC0: {
            const char pong[] = {char(0xD0), 0x00};
            std::lock_guard<std::mutex> l(m_mx);
            net::write(s, net::buffer(pong, 2), ec);
            break;
        }
        default: break;
        }
    }

    std::string                  m_code;
    net::io_context              m_ioc;
    tcp::acceptor                m_acceptor;
    std::thread                  m_thread;
    std::atomic<bool>            m_stop{false};
    std::mutex                   m_mx;
    std::condition_variable      m_cv;
    std::shared_ptr<tcp::socket> m_sock;
    std::vector<std::pair<std::string, std::string>> m_published;
};

// Série de teste (não é de impressora real). 01P = P1S (JPEG 6000); 00M = X1 Carbon (RTSPS 322).
PrinterConnectionParams conexao(unsigned short porta, const std::string& serie)
{
    PrinterConnectionParams p;
    p.dev_id   = serie;
    p.host     = "127.0.0.1";
    p.port     = std::to_string(porta);
    p.password = "12345678";
    return p;
}

json param_de(const std::string& cmd) { return json::parse(cmd)["print"]; }

} // namespace

TEST_CASE("Mover eixo sai igual ao Bambu Studio, com o sinal por arquitetura", "[FilunaBambuComandos]")
{
    // A1 (i3): o painel da Bambu manda -10 na seta "subir" do Z; a máquina recebe Z+10 (o bico sobe).
    auto z_a1 = param_de(FilunaBambuLanAgent::comando_eixo("Z", 1.0, -10.0, 900, false, false, 20001));
    CHECK(z_a1["command"] == "gcode_line");
    CHECK(z_a1["sequence_id"] == "20001");
    CHECK(z_a1["param"] == "M211 S \nM211 X1 Y1 Z1\nM1002 push_ref_mode\nG91 \nG1 Z10.0 F900\nM1002 pop_ref_mode\nM211 R\n");
    // A tela do Filuna manda "Z +" como +10: na A1 vira Z-10 (o bico desce). Fica registrado como está hoje.
    CHECK(param_de(FilunaBambuLanAgent::comando_eixo("Z", 1.0, 10.0, 900, false, false, 1))["param"].get<std::string>().find("G1 Z-10.0 F900") != std::string::npos);
    // CoreXY (X1, P1, P2S, H2, H3C, X2D): sem inversão.
    CHECK(param_de(FilunaBambuLanAgent::comando_eixo("Z", 1.0, 10.0, 900, true, false, 1))["param"].get<std::string>().find("G1 Z10.0 F900") != std::string::npos);
    CHECK(param_de(FilunaBambuLanAgent::comando_eixo("Y", 1.0, 10.0, 3000, true, false, 1))["param"].get<std::string>().find("G1 Y10.0 F3000") != std::string::npos);
    // i3: Y invertido, X nunca.
    CHECK(param_de(FilunaBambuLanAgent::comando_eixo("Y", 1.0, 10.0, 3000, false, false, 1))["param"].get<std::string>().find("G1 Y-10.0 F3000") != std::string::npos);
    CHECK(param_de(FilunaBambuLanAgent::comando_eixo("X", 1.0, -1.0, 3000, false, false, 1))["param"].get<std::string>().find("G1 X-1.0 F3000") != std::string::npos);
    // Extrudar / recuar: M83 + G0 E, sem inversão.
    CHECK(param_de(FilunaBambuLanAgent::comando_eixo("E", 1.0, 10.0, 900, false, false, 1))["param"] == "M83 \nG0 E10.0 F900\n");
    CHECK(param_de(FilunaBambuLanAgent::comando_eixo("E", 1.0, -10.0, 900, true, false, 1))["param"] == "M83 \nG0 E-10.0 F900\n");
    CHECK(FilunaBambuLanAgent::comando_eixo("A", 1.0, 1.0, 900, true, false, 1).empty());
}

TEST_CASE("Com o comando xyz_ctrl anunciado, o eixo vai por ele, com passo de 1 ou 10 mm", "[FilunaBambuComandos]")
{
    auto j = param_de(FilunaBambuLanAgent::comando_eixo("Z", 1.0, -10.0, 900, false, true, 7));
    CHECK(j["command"] == "xyz_ctrl");
    CHECK(j["axis"] == "Z");
    CHECK(j["dir"] == 1); // i3 inverte, como o Bambu Studio
    CHECK(j["mode"] == 1);
    auto k = param_de(FilunaBambuLanAgent::comando_eixo("Y", 1.0, 1.0, 3000, true, true, 8));
    CHECK(k["dir"] == 1);
    CHECK(k["mode"] == 0);
    // 50 mm vira passo de 10 mm: o comando só conhece 1 e 10.
    CHECK(param_de(FilunaBambuLanAgent::comando_eixo("X", 1.0, 50.0, 3000, true, true, 9))["mode"] == 1);
}

TEST_CASE("A resposta do comando é lida do report, e o relatório nunca vira resposta", "[FilunaBambuComandos]")
{
    auto ok = FilunaBambuLanAgent::ler_resposta(R"({"print":{"command":"gcode_line","param":"M83 \n","result":"success","sequence_id":"20005","reason":""}})");
    CHECK(ok.valida);
    CHECK(ok.ok);
    CHECK(ok.grupo == "print");
    CHECK(ok.comando == "gcode_line");
    CHECK(ok.sequence_id == "20005");
    CHECK(ok.texto() == "A impressora confirmou o comando.");

    auto trava = FilunaBambuLanAgent::ler_resposta(
        R"({"print":{"command":"gcode_line","result":"failed","reason":"mqtt message verify failed","err_code":84033543,"sequence_id":20006}})");
    CHECK(trava.valida);
    CHECK_FALSE(trava.ok);
    CHECK(trava.sequence_id == "20006");
    CHECK(trava.err_code == 0x05024007);
    CHECK(trava.precisa_modo_desenvolvedor);
    CHECK(trava.texto().find("Modo Desenvolvedor") != std::string::npos);
    CHECK(trava.texto().find("84033543") == std::string::npos); // código só no registro

    auto falha = FilunaBambuLanAgent::ler_resposta(R"({"print":{"command":"project_file","result":"FAIL","reason":"arquivo nao encontrado","sequence_id":"3"}})");
    CHECK(falha.valida);
    CHECK_FALSE(falha.ok);
    CHECK_FALSE(falha.precisa_modo_desenvolvedor);
    CHECK(falha.texto() == "A impressora recusou o comando: arquivo nao encontrado");

    CHECK_FALSE(FilunaBambuLanAgent::ler_resposta(R"({"print":{"command":"push_status","result":"success","sequence_id":"1"}})").valida);
    CHECK_FALSE(FilunaBambuLanAgent::ler_resposta(R"({"print":{"command":"push_status","nozzle_temper":25}})").valida);
    CHECK(FilunaBambuLanAgent::ler_resposta(R"({"system":{"command":"ledctrl","result":"success","sequence_id":"9"}})").grupo == "system");
}

TEST_CASE("Modo Desenvolvedor: lido do relatório como o ha-bambulab, só para avisar", "[FilunaBambuComandos]")
{
    CHECK(FilunaBambuLanAgent::ler_exige_assinatura("20000000", 0, false) == 1); // bit 29 ligado
    CHECK(FilunaBambuLanAgent::ler_exige_assinatura("3EC1DFFF9CFF", 0, false) == 0);
    CHECK(FilunaBambuLanAgent::ler_exige_assinatura("3EC1BFFF9CFF", 0, false) == 1);
    CHECK(FilunaBambuLanAgent::ler_exige_assinatura("", 0x229F, true) == 1); // A1 mini 01.07.02.00, Modo Desenvolvedor desligado
    CHECK(FilunaBambuLanAgent::ler_exige_assinatura("", 0x228F, true) == 0); // ligado
    CHECK(FilunaBambuLanAgent::ler_exige_assinatura("", 0, false) == -1);
}

TEST_CASE("Tipo da câmera por modelo do catálogo, sem o plug-in fechado", "[FilunaBambuComandos]")
{
    for (const char* m : {"N1", "N2S", "N9", "C11", "C12"})
        CHECK(FilunaBambuLanAgent::tipo_camera(m, "disable") == "jpeg_6000");
    for (const char* m : {"BL-P001", "BL-P002", "C13", "N7", "N6", "N10", "O1C", "O1C2", "O1D", "O1E", "O1S"})
        CHECK(FilunaBambuLanAgent::tipo_camera(m, "rtsps://10.0.0.5:322/streaming/live/1") == "rtsps_322");
    CHECK(FilunaBambuLanAgent::tipo_camera("O1D", "disable") == "desligada"); // H2: "LAN Only Liveview" desligado
    CHECK(FilunaBambuLanAgent::tipo_camera("ZZZ", "") == "");
}

TEST_CASE("Comando e resposta real pelo MQTT: pular peça, extrudar e a recusa sem janela do Orca", "[FilunaBambuComandos]")
{
    const std::string   serie = "01P00A000000001";
    BrokerComandos      broker("12345678");
    FilunaBambuLanAgent agent("");
    agent.set_ports({broker.port(), 990, 2021, false});
    std::mutex                                        mx;
    std::vector<std::string>                          ao_device_manager;
    std::vector<FilunaBambuLanAgent::RespostaComando> respostas;
    agent.set_on_local_message_fn([&](std::string, std::string m) { std::lock_guard<std::mutex> l(mx); ao_device_manager.push_back(m); });
    agent.set_on_resposta_fn([&](const std::string&, const FilunaBambuLanAgent::RespostaComando& r) { std::lock_guard<std::mutex> l(mx); respostas.push_back(r); });
    REQUIRE(agent.connect_printer(conexao(broker.port(), serie)) == BAMBU_NETWORK_SUCCESS);
    REQUIRE(broker.wait_published(1)); // pushall

    SECTION("pular peça: o JSON do MachineObject passa sem mudança e a confirmação volta pelo sequence_id")
    {
        const std::string pular = R"({"print":{"command":"skip_objects","obj_list":[206,318],"sequence_id":"20010"}})";
        auto fut = std::async(std::launch::async, [&] { return agent.enviar_e_esperar(serie, pular, 3000); });
        REQUIRE(broker.wait_published(2));
        const auto pub = broker.published().back();
        CHECK(pub.first == "device/" + serie + "/request");
        CHECK(json::parse(pub.second) == json::parse(pular));
        broker.report(serie, R"({"print":{"command":"skip_objects","obj_list":[206,318],"result":"success","sequence_id":"20010"}})");
        const auto r = fut.get();
        CHECK(r.valida);
        CHECK(r.ok);
        CHECK(r.comando == "skip_objects");
        FilunaBambuLanAgent::RespostaComando guardada;
        CHECK(agent.resposta_de("20010", guardada));
        CHECK(guardada.ok);
        std::lock_guard<std::mutex> l(mx);
        REQUIRE(respostas.size() == 1);
        CHECK(respostas[0].sequence_id == "20010");
    }

    SECTION("extrudar pelo método do Orca sai pelo tópico de pedido e a recusa da trava é reconhecida")
    {
        REQUIRE(agent.command_axis_control(serie, "E", 1.0, 10.0, 900, true, false, 20011, true) == BAMBU_NETWORK_SUCCESS);
        REQUIRE(broker.wait_published(2));
        const json e = json::parse(broker.published().back().second)["print"];
        CHECK(e["command"] == "gcode_line");
        CHECK(e["param"] == "M83 \nG0 E10.0 F900\n");
        broker.report(serie, R"({"print":{"command":"gcode_line","result":"failed","reason":"mqtt message verify failed","err_code":84033543,"sequence_id":"20011"}})");
        FilunaBambuLanAgent::RespostaComando r;
        for (int i = 0; i < 100 && !agent.resposta_de("20011", r); ++i)
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
        CHECK(r.valida);
        CHECK(r.precisa_modo_desenvolvedor);
        // Desligado (padrão): o DeviceManager recebe a resposta inteira, como antes.
        std::lock_guard<std::mutex> l(mx);
        REQUIRE_FALSE(ao_device_manager.empty());
        CHECK(json::parse(ao_device_manager.back())["print"].contains("err_code"));
    }

    SECTION("com o erro só no Filuna, o err_code não chega ao DeviceManager (não abre a janela do Orca)")
    {
        FilunaBambuLanAgent::set_erro_so_no_filuna(true);
        broker.report(serie, R"({"print":{"command":"gcode_line","result":"failed","reason":"x","err_code":84033543,"err_index":1,"sequence_id":"20012"}})");
        FilunaBambuLanAgent::RespostaComando r;
        for (int i = 0; i < 100 && !agent.resposta_de("20012", r); ++i)
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
        FilunaBambuLanAgent::set_erro_so_no_filuna(false);
        CHECK(r.err_code == 84033543);
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        std::lock_guard<std::mutex> l(mx);
        REQUIRE_FALSE(ao_device_manager.empty());
        const json p = json::parse(ao_device_manager.back())["print"];
        CHECK(p["result"] == "failed");
        CHECK_FALSE(p.contains("err_code"));
        CHECK_FALSE(p.contains("err_index"));
    }

    SECTION("sem resposta no prazo: diz que não respondeu, sem fingir sucesso")
    {
        const auto r = agent.enviar_e_esperar(serie, R"({"print":{"command":"gcode_line","param":"M400\n"}})", 300);
        CHECK_FALSE(r.valida);
        CHECK_FALSE(r.sequence_id.empty()); // ganhou um número
        CHECK(r.texto() == "A impressora não respondeu ao comando a tempo.");
    }

    SECTION("o relatório informa a trava do Modo Desenvolvedor e não vira resposta")
    {
        CHECK(agent.exige_assinatura() == -1);
        broker.report(serie, R"({"print":{"command":"push_status","fun":"3EC1BFFF9CFF","ipcam":{"rtsp_url":"disable"},"sequence_id":"0"}})");
        for (int i = 0; i < 100 && agent.exige_assinatura() == -1; ++i)
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
        CHECK(agent.exige_assinatura() == 1);
        CHECK(agent.tipo_camera() == "jpeg_6000"); // 01P = P1S
        broker.report(serie, R"({"print":{"command":"push_status","flag3":8847,"sequence_id":"0"}})"); // sem fun: só o que mudou
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        CHECK(agent.exige_assinatura() == 1); // o último fun continua valendo
        std::lock_guard<std::mutex> l(mx);
        CHECK(respostas.empty());
    }
    agent.disconnect_printer();
}

TEST_CASE("Câmera RTSPS do X1 Carbon pelo relatório da impressora conectada", "[FilunaBambuComandos]")
{
    const std::string   serie = "00M00A000000001";
    BrokerComandos      broker("12345678");
    FilunaBambuLanAgent agent("");
    agent.set_ports({broker.port(), 990, 2021, false});
    REQUIRE(agent.connect_printer(conexao(broker.port(), serie)) == BAMBU_NETWORK_SUCCESS);
    REQUIRE(broker.wait_published(1));
    broker.report(serie, R"({"print":{"command":"push_status","ipcam":{"rtsp_url":"rtsps://127.0.0.1:322/streaming/live/1"},"sequence_id":"0"}})");
    for (int i = 0; i < 100 && agent.tipo_camera() != "rtsps_322"; ++i)
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    CHECK(agent.tipo_camera() == "rtsps_322");
    agent.disconnect_printer();
}

// Ensaio com TLS contra o emulador do laboratório (escondido: só roda com "[lab_bambu]" e as variáveis abaixo).
// FILUNA_LAB_BAMBU_PORTA, FILUNA_LAB_BAMBU_SERIE, FILUNA_LAB_BAMBU_CODIGO, FILUNA_LAB_BAMBU_TRAVA (1 = emulador com trava)
TEST_CASE("Laboratório TLS: comando, resposta e trava contra o emulador", "[.][lab_bambu]")
{
    const char* porta  = std::getenv("FILUNA_LAB_BAMBU_PORTA");
    const char* serie  = std::getenv("FILUNA_LAB_BAMBU_SERIE");
    const char* codigo = std::getenv("FILUNA_LAB_BAMBU_CODIGO");
    const bool  trava  = std::getenv("FILUNA_LAB_BAMBU_TRAVA") && std::string(std::getenv("FILUNA_LAB_BAMBU_TRAVA")) == "1";
    REQUIRE(porta);
    REQUIRE(serie);
    REQUIRE(codigo);
    FilunaBambuLanAgent agent("");
    agent.set_ports({static_cast<unsigned short>(std::atoi(porta)), 990, 2021, true});
    PrinterConnectionParams p;
    p.dev_id   = serie;
    p.host     = "127.0.0.1";
    p.port     = porta;
    p.password = codigo;
    REQUIRE(agent.connect_printer(p) == BAMBU_NETWORK_SUCCESS);
    for (int i = 0; i < 150 && agent.exige_assinatura() == -1; ++i)
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    CHECK(agent.exige_assinatura() == (trava ? 1 : 0));

    const auto pular = agent.enviar_e_esperar(serie, R"({"print":{"command":"skip_objects","obj_list":[206]}})", 3000);
    const auto eixo  = agent.enviar_e_esperar(serie, FilunaBambuLanAgent::comando_eixo("Z", 1.0, -10.0, 900, false, false, 20100), 3000);
    const auto extr  = agent.enviar_e_esperar(serie, R"({"print":{"command":"set_extrusion_length","extruder_index":0,"length":10}})", 3000);
    for (const auto* r : {&pular, &eixo, &extr}) {
        INFO(r->comando << " " << r->texto());
        CHECK(r->valida);
        CHECK(r->ok == !trava);
        CHECK(r->precisa_modo_desenvolvedor == trava);
    }
    agent.disconnect_printer();
}
