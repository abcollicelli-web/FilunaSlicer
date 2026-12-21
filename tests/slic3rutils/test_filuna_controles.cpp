// Filuna 2.5.120 — fotografia dos controles da tela (plano FILUNA/MOTOR-ORCA-SEGUNDO-PLANO.md, etapas E0 e E1).
// [FilunaControles]: a lista do cartão por agente e o G-code do Klipper são os da 2.5.119 (honesto = false); com a
//                    chave motor_unico (honesto = true) as marcas que fingiam controles ficam sem botões e a linha
//                    "Não existe nesta impressora" recebe o que falta.
// [FilunaEixos]:     o G-code de mover da Bambu sai pelo command_axis_control padrão (Utils/IPrinterAgent.hpp), com a
//                    inversão de Y/Z nas máquinas i3 (A1, A1 mini, A2L) lida de resources/printers/<modelo>.json.
#include <catch2/catch_test_macros.hpp>

#include "slic3r/Utils/FilunaControles.hpp"
#include "slic3r/Utils/IPrinterAgent.hpp"
#include "slic3r/GUI/DeviceCore/DevConfigUtil.h"

#include <boost/filesystem/path.hpp>
#include <nlohmann/json.hpp>

#include <string>
#include <vector>

using namespace Slic3r;
using namespace Slic3r::Filuna::Controles;
using V = std::vector<std::string>;

namespace {

const V CC2     = {"bico", "mesa", "home", "mover", "luz", "ventilador", "ventilador_aux", "ventilador_caixa", "velocidade",
                   "carregar", "descarregar", "emergencia", "arquivos"};
const V ANY_PAR = {"bico", "mesa", "home", "mover", "luz", "ventilador", "ventilador_aux", "ventilador_caixa",
                   "carregar", "descarregar", "secar", "arquivos"};
const V ANY_IMP = {"bico", "mesa", "home", "mover", "luz", "ventilador", "ventilador_aux", "ventilador_caixa", "velocidade",
                   "carregar", "descarregar", "secar", "arquivos"};
const V KLIPPER = {"bico", "mesa", "home", "mover", "ventilador", "velocidade", "emergencia"};
const V PADRAO  = {"bico", "mesa", "home", "mover", "luz", "ventilador", "ventilador_aux", "ventilador_caixa", "velocidade"};
const V PADRAO_CORES = {"bico", "mesa", "home", "mover", "luz", "ventilador", "ventilador_aux", "ventilador_caixa", "velocidade",
                        "carregar", "descarregar"};
const V TODOS_13 = {"bico", "mesa", "home", "mover", "extrudar", "recuar", "luz", "ventilador", "ventilador_aux", "ventilador_caixa",
                    "velocidade", "carregar", "descarregar"};

std::string g(const nlohmann::json& f) { return gcode_moonraker(f); }

// Agente mínimo: implementa os métodos puros com retorno neutro e guarda o último json de send_message_to_printer.
class AgenteGravador : public IPrinterAgent
{
public:
    std::string ultimo;
    int         envios = 0;

    void set_cloud_agent(std::shared_ptr<ICloudServiceAgent>) override {}
    int  send_message(std::string, std::string, int, int) override { return 0; }
    int  connect_printer(const PrinterConnectionParams&) override { return 0; }
    int  disconnect_printer() override { return 0; }
    int  send_message_to_printer(std::string, std::string json_str, int, int) override
    {
        ultimo = json_str;
        ++envios;
        return 0;
    }
    bool        start_discovery(bool, bool) override { return true; }
    int         bind_detect(std::string, std::string, detectResult&) override { return 0; }
    int         set_server_callback(OnServerErrFn) override { return 0; }
    std::string get_user_selected_machine() override { return {}; }
    int         set_user_selected_machine(std::string) override { return 0; }
    int         start_print(PrintParams, OnUpdateStatusFn, WasCancelledFn, OnWaitFn) override { return 0; }
    int         start_local_print_with_record(PrintParams, OnUpdateStatusFn, WasCancelledFn, OnWaitFn) override { return 0; }
    int         start_send_gcode_to_sdcard(PrintParams, OnUpdateStatusFn, WasCancelledFn, OnWaitFn) override { return 0; }
    int         start_local_print(PrintParams, OnUpdateStatusFn, WasCancelledFn) override { return 0; }
    int         start_sdcard_print(PrintParams, OnUpdateStatusFn, WasCancelledFn) override { return 0; }
    int         set_on_ssdp_msg_fn(OnMsgArrivedFn) override { return 0; }
    int         set_on_printer_connected_fn(OnPrinterConnectedFn) override { return 0; }
    int         set_on_subscribe_failure_fn(GetSubscribeFailureFn) override { return 0; }
    int         set_on_message_fn(OnMessageFn) override { return 0; }
    int         set_on_user_message_fn(OnMessageFn) override { return 0; }
    int         set_on_local_connect_fn(OnLocalConnectedFn) override { return 0; }
    int         set_on_local_message_fn(OnMessageFn) override { return 0; }
    int         set_queue_on_main_fn(QueueOnMainFn) override { return 0; }
    AgentInfo   get_agent_info() override { return AgentInfo{"gravador", "gravador", "0", "teste"}; }

    std::string param() const { return nlohmann::json::parse(ultimo)["print"]["param"].get<std::string>(); }
};

// Os mesmos valores que controle() usa (GUI/FilunaDispositivos.cpp): unidade 1.0, F3000 para X/Y, F900 para Z.
std::string mover(bool core_xy, const std::string& eixo, double dist)
{
    AgenteGravador a;
    REQUIRE(a.command_axis_control("dev", eixo, 1.0, dist, eixo == "Z" ? 900 : 3000, core_xy, false, 0, true) == 0);
    REQUIRE(a.envios == 1);
    return a.param();
}

} // namespace

TEST_CASE("Lista do cartao igual a 2.5.119", "[FilunaControles]")
{
    // sem a chave (honesto = false, o padrão) e com a chave desligada explícita: mesma saída
    for (const bool explicito : {false, true}) {
        auto lista = [&](const std::string& ag, bool cores, bool imp) {
            return explicito ? lista_do_cartao(ag, cores, imp, false) : lista_do_cartao(ag, cores, imp);
        };
        {
            const Lista l = lista("filuna_elegoo_cc2", false, false);
            CHECK(l.controles == CC2);
            CHECK(l.controles_impressao.empty());
            CHECK(l.nao_existem.empty());
        }
        {
            const Lista l = lista("filuna_anycubic_lan", false, false);
            CHECK(l.controles == ANY_PAR);
            CHECK(l.controles_impressao == V{"velocidade"});
            CHECK(l.nao_existem.empty());
        }
        {
            const Lista l = lista("filuna_anycubic_lan", false, true);
            CHECK(l.controles == ANY_IMP);
            CHECK(l.controles_impressao.empty());
        }
        for (const char* ag : {"snapmaker", "qidi", "crealityprint", "moonraker"}) {
            const Lista l = lista(ag, false, false);
            CHECK(l.controles == KLIPPER);
            CHECK(l.controles_impressao.empty());
            // Klipper tem tabela própria: sistema de cores não acrescenta carregar/descarregar
            CHECK(lista(ag, true, false).controles == KLIPPER);
        }
        for (const char* ag : {"filuna_bambu_lan", "bbl"}) {
            CHECK(lista(ag, false, false).controles == PADRAO);
            CHECK(lista(ag, true, false).controles == PADRAO_CORES);
            CHECK(lista(ag, true, true).controles == PADRAO_CORES);
            CHECK(lista(ag, true, false).controles_impressao.empty());
        }
        // a mentira de hoje, fotografada (muda de propósito na E1, com a chave ligada)
        for (const char* ag : {"filuna_flashforge_lan", "filuna_prusalink", "filuna_elegoo_sdcp", "orca"}) {
            CHECK(lista(ag, false, false).controles == PADRAO);
            CHECK(lista(ag, true, false).controles == PADRAO_CORES);
            CHECK(lista(ag, false, false).controles_impressao.empty());
            CHECK(lista(ag, true, false).nao_existem.empty());
        }
    }
    // as funções movidas continuam respondendo como antes
    CHECK(controles_do_agente("filuna_elegoo_cc2") == CC2);
    CHECK(controles_do_agente("qualquer") == PADRAO);
    CHECK(&controles_do_agente("qualquer") == &CONTROLES_PADRAO);
    CHECK(SO_IMPRIMINDO.size() == 1);
    CHECK(CONTROLES.size() == 6);
}

TEST_CASE("G-code do Klipper igual a 2.5.119", "[FilunaControles]")
{
    CHECK(g({{"command", "mover"}, {"eixo", "z"}, {"distancia", 10.0}}) == "G91\nG1 Z10 F600\nG90");
    CHECK(g({{"command", "mover"}, {"eixo", "x"}, {"distancia", -1.0}}) == "G91\nG1 X-1 F3000\nG90");
    CHECK(g({{"command", "mover"}, {"eixo", "y"}, {"distancia", 50.0}}) == "G91\nG1 Y50 F3000\nG90");
    CHECK(g({{"command", "home"}, {"eixos", "xyz"}}) == "G28");
    CHECK(g({{"command", "home"}, {"eixos", "xy"}}) == "G28 X Y");
    CHECK(g({{"command", "bico"}, {"valor", 210}}) == "M104 S210");
    CHECK(g({{"command", "mesa"}, {"valor", 60}}) == "M140 S60");
    CHECK(g({{"command", "ventilador"}, {"valor", 50}}) == "M106 S127");
    CHECK(g({{"command", "velocidade"}, {"valor", 0}}) == "M220 S50");
    CHECK(g({{"command", "velocidade"}, {"valor", 1}}) == "M220 S100");
    CHECK(g({{"command", "velocidade"}, {"valor", 2}}) == "M220 S124");
    CHECK(g({{"command", "velocidade"}, {"valor", 3}}) == "M220 S166");
    CHECK(g({{"command", "emergencia"}}) == "M112");
    CHECK(g({{"command", "luz"}, {"ligar", true}}) == ""); // não existe no Klipper
}

TEST_CASE("Botoes honestos com a chave motor_unico", "[FilunaControles]")
{
    // 2.5.120 "juntar a tela" (plano, seção 13.2): extrudar e recuar entram em TODOS; cada marca com a lista do documento
    CHECK(TODOS == TODOS_13);
    for (const char* ag : {"filuna_flashforge_lan", "orca"}) // Flashforge sem o /detail ainda: nada (a lista vem do agente)
        for (const bool cores : {false, true})
            for (const bool imp : {false, true}) {
                const Lista l = lista_do_cartao(ag, cores, imp, true);
                CHECK(l.controles.empty());
                CHECK(l.controles_impressao.empty());
                CHECK(l.nao_existem == TODOS_13);
            }
    {
        const Lista l = lista_do_cartao("filuna_prusalink", false, false, true);
        CHECK(l.controles == V{"arquivos"});
        CHECK(l.nao_existem == TODOS_13); // arquivos não é de TODOS
    }
    {
        const Lista l = lista_do_cartao("filuna_elegoo_sdcp", false, false, true);
        CHECK(l.controles == V{"bico", "mesa", "luz", "ventilador", "ventilador_aux", "ventilador_caixa", "arquivos"});
        CHECK(l.controles_impressao == V{"velocidade"});
        CHECK(l.nao_existem == V{"home", "mover", "extrudar", "recuar", "carregar", "descarregar"});
        CHECK(lista_do_cartao("filuna_elegoo_sdcp", false, true, true).controles ==
              V{"bico", "mesa", "luz", "ventilador", "ventilador_aux", "ventilador_caixa", "velocidade", "arquivos"});
    }
    {
        const Lista l = lista_do_cartao("filuna_elegoo_cc2", false, false, true);
        CHECK(l.controles == CC2);
        CHECK(l.nao_existem == V{"extrudar", "recuar"}); // a CC2 não tem extrusão por distância
    }
    {
        const Lista l = lista_do_cartao("filuna_anycubic_lan", false, false, true);
        CHECK(l.controles == ANY_PAR);
        CHECK(l.controles_impressao == V{"velocidade"});
        CHECK(l.nao_existem == V{"extrudar", "recuar"}); // velocidade existe (só imprimindo): não entra em "não existe"
        CHECK(lista_do_cartao("filuna_anycubic_lan", false, true, true).controles == ANY_IMP);
    }
    for (const char* ag : {"snapmaker", "qidi", "moonraker"}) { // sem o Klipper conectado: só os comuns
        const Lista l = lista_do_cartao(ag, false, false, true);
        CHECK(l.controles == KLIPPER);
        CHECK(l.nao_existem == V{"extrudar", "recuar", "luz", "ventilador_aux", "ventilador_caixa", "carregar", "descarregar"});
    }
    {
        const Lista l = lista_do_cartao("crealityprint", false, false, true);
        CHECK(l.controles == V{"bico", "mesa", "home", "mover", "extrudar", "recuar", "luz", "ventilador", "ventilador_aux",
                               "ventilador_caixa", "velocidade", "emergencia"});
        CHECK(l.nao_existem == V{"carregar", "descarregar"});
    }
    for (const char* ag : {"filuna_bambu_lan", "bbl"}) {
        CHECK(lista_do_cartao(ag, false, false, true).controles == PADRAO);
        CHECK(lista_do_cartao(ag, true, false, true).controles == PADRAO_CORES);
        CHECK(lista_do_cartao(ag, true, false, true).nao_existem.empty());
    }
    // a tabela honesta é a antiga mais quatro entradas; CC2 e Anycubic sem mudança
    CHECK(CONTROLES_HONESTOS.size() == CONTROLES.size() + 4);
    CHECK(CONTROLES_HONESTOS.at("filuna_elegoo_cc2") == CONTROLES.at("filuna_elegoo_cc2"));
    CHECK(CONTROLES_HONESTOS.at("filuna_anycubic_lan") == CONTROLES.at("filuna_anycubic_lan"));
    // sem a chave, Extras não muda nada (2.5.119)
    Extras ex;
    ex.lista = {"luz", "extrudar"};
    CHECK(lista_do_cartao("snapmaker", false, false, false, ex).controles == KLIPPER);
    CHECK(lista_do_cartao("snapmaker", false, false, false, ex).nao_existem.empty());
}

TEST_CASE("Eixos da Bambu pelo comando padrao", "[FilunaEixos]")
{
    // CoreXY (X1, P1, H2D)
    CHECK(mover(true, "Z", 10) == "G91 \nG1 Z10.0 F900\nG90 \n");
    CHECK(mover(true, "X", -1) == "G91 \nG1 X-1.0 F3000\nG90 \n");
    // i3 (A1, A1 mini): Y e Z invertidos, como a 2.5.119 e o Bambu Studio
    CHECK(mover(false, "Z", 10) == "G91 \nG1 Z-10.0 F900\nG90 \n");
    CHECK(mover(false, "Y", 10) == "G91 \nG1 Y-10.0 F3000\nG90 \n");
    CHECK(mover(false, "X", 10) == "G91 \nG1 X10.0 F3000\nG90 \n");
    // extrusão (qualquer máquina)
    {
        AgenteGravador a;
        CHECK(a.command_axis_control("dev", "E", 1.0, 10, 900, true, false, 0, true) == 0);
        CHECK(a.param() == "M83 \nG0 E10.0 F900\n");
        AgenteGravador b;
        CHECK(b.command_axis_control("dev", "E", 1.0, 10, 900, false, false, 0, true) == 0);
        CHECK(b.param() == "M83 \nG0 E10.0 F900\n");
    }
    // eixo inválido: -1 e nada enviado
    {
        AgenteGravador a;
        CHECK(a.command_axis_control("dev", "Q", 1.0, 10, 3000, true, false, 0, true) == -1);
        CHECK(a.envios == 0);
        CHECK(a.ultimo.empty());
    }
}

TEST_CASE("Arquitetura de cada Bambu lida de resources/printers", "[FilunaEixos]")
{
    DevPrinterConfigUtil::InitFilePath(boost::filesystem::path(PROFILES_DIR).parent_path().string());
    // códigos de modelo_pela_serie (Utils/FilunaBambuLanAgent.cpp)
    CHECK(DevPrinterConfigUtil::get_printer_arch("N1") == PrinterArch::ARCH_I3);  // A1 mini
    CHECK(DevPrinterConfigUtil::get_printer_arch("N2S") == PrinterArch::ARCH_I3); // A1
    CHECK(DevPrinterConfigUtil::get_printer_arch("N9") == PrinterArch::ARCH_I3);  // A2L
    // N10 = H3C (resources/printers/N10.json copiado do Bambu Studio, AGPL, 2.5.120)
    for (const char* m : {"BL-P001", "BL-P002", "C11", "C12", "C13", "O1D", "N7", "N10"}) // X1C, X1, P1P, P1S, X1E, H2D, P2S, H3C
        CHECK(DevPrinterConfigUtil::get_printer_arch(m) == PrinterArch::ARCH_CORE_XY);
    // modelo desconhecido (série fora da tabela): o programa trata como CoreXY, sem inverter
    CHECK(DevPrinterConfigUtil::get_printer_arch("") == PrinterArch::ARCH_CORE_XY);
}
