// Filuna 2.5.120 — "juntar a tela" (plano FILUNA/MOTOR-ORCA-SEGUNDO-PLANO.md, seção 13). Só funções puras.
// [FilunaTela]:      roteamento por modelo, listas por agente com Extras (Flashforge, Qidi, Klipper), sinal do eixo da
//                    Bambu, resultado de cada agente numa forma só (texto sem número de código), print_host de exemplo,
//                    aviso da Qidi X-Max 4, confirmação.
// [FilunaParaOSite]: nada sensível vai ao site (Raio X, Autoverificação, diagnóstico, Detetive) e a sincronização da
//                    conta continua com IP e código, sem o token do vídeo da Kobra X.
#include <catch2/catch_test_macros.hpp>

#include "slic3r/Utils/FilunaControles.hpp"
#include "slic3r/Utils/FilunaParaOSite.hpp"
#include "slic3r/Utils/FilunaTelaRegras.hpp"

#include <nlohmann/json.hpp>

#include <string>
#include <vector>

using namespace Slic3r;
using namespace Slic3r::Filuna;
using json = nlohmann::json;
using V    = std::vector<std::string>;

TEST_CASE("Roteamento da Elegoo e das outras marcas pelo modelo", "[FilunaTela]")
{
    using Tela::agente_da_marca;
    CHECK(agente_da_marca("elegoo", "Elegoo Centauri Carbon 2") == "filuna_elegoo_cc2");
    CHECK(agente_da_marca("elegoo", "Elegoo Centauri 2") == "filuna_elegoo_cc2");
    CHECK(agente_da_marca("Elegoo", "Elegoo Centauri 2  ") == "filuna_elegoo_cc2"); // espaço no fim e caixa do módulo
    CHECK(agente_da_marca("elegoo", "CC2") == "filuna_elegoo_cc2");
    CHECK(agente_da_marca("elegoo", "Elegoo Centauri Carbon") == "filuna_elegoo_sdcp");
    CHECK(agente_da_marca("elegoo", "Elegoo Centauri") == "filuna_elegoo_sdcp");
    for (const char* m : {"Elegoo Neptune 4", "Elegoo Neptune 4 Pro", "Elegoo Neptune 4 Plus", "Elegoo Neptune 4 Max",
                          "Elegoo OrangeStorm Giga"})
        CHECK(agente_da_marca("elegoo", m) == "moonraker");
    for (const char* m : {"Elegoo Neptune", "Elegoo Neptune 2", "Elegoo Neptune 2D", "Elegoo Neptune 2S", "Elegoo Neptune 3",
                          "Elegoo Neptune 3 Pro", "Elegoo Neptune 3 Plus", "Elegoo Neptune 3 Max", "Elegoo Neptune X"})
        CHECK(agente_da_marca("elegoo", m) == "orca"); // Marlin sem rede
    CHECK(agente_da_marca("bambu", "Bambu Lab A1") == "filuna_bambu_lan");
    CHECK(agente_da_marca("creality", "Creality K2 Plus") == "crealityprint");
    CHECK(agente_da_marca("flashforge", "Flashforge AD5X") == "filuna_flashforge_lan");
    CHECK(agente_da_marca("qidi", "Qidi X-Max 4") == "qidi");
    CHECK(agente_da_marca("prusa", "Prusa MK4") == "filuna_prusalink");
    CHECK(agente_da_marca("snapmaker", "Snapmaker U1") == "snapmaker");
    CHECK(agente_da_marca("anycubic", "Anycubic Kobra X") == "filuna_anycubic_lan");
    CHECK(agente_da_marca("desconhecida", "X") == "orca");

    using Tela::modulo_do_agente;
    CHECK(modulo_do_agente("filuna_elegoo_sdcp", "Elegoo Centauri Carbon") == "elegoo");
    CHECK(modulo_do_agente("filuna_elegoo_cc2", "Centauri Carbon 2") == "elegoo");
    CHECK(modulo_do_agente("moonraker", "Elegoo Neptune 4 Pro") == "elegoo");
    CHECK(modulo_do_agente("moonraker", "Voron 2.4") == "");
    CHECK(modulo_do_agente("crealityprint", "") == "creality");
    CHECK(modulo_do_agente("filuna_bambu_lan", "") == "bambu");
}

TEST_CASE("Listas com o que a impressora conectada tem (Extras)", "[FilunaTela]")
{
    using namespace Filuna::Controles;
    const V KL = {"bico", "mesa", "home", "mover", "ventilador", "velocidade", "emergencia"};
    // U1 (MoonrakerPrinterAgent::capacidades_dos_objetos da configuração de fábrica): luz e ventilador da câmara, extruder
    const json caps_u1 = {{"extrudar", true}, {"luz", "SET_LED LED=cavity_led WHITE=1"}, {"ventilador_caixa", "cavity_fan"}};
    Extras     ex;
    ex.lista = extras_do_klipper(caps_u1);
    CHECK(ex.lista == V{"extrudar", "recuar", "luz", "ventilador_caixa"});
    Lista l = lista_do_cartao("snapmaker", false, false, true, ex);
    CHECK(l.controles == V{"bico", "mesa", "home", "mover", "ventilador", "velocidade", "emergencia", "extrudar", "recuar", "luz",
                           "ventilador_caixa"});
    CHECK(l.nao_existem == V{"ventilador_aux", "carregar", "descarregar"});
    CHECK(extras_do_klipper(json::object()).empty());
    CHECK(extras_do_klipper(json()).empty());

    // Qidi X-Plus 4: comuns + controles próprios do modelo (FilunaQidi::controles_proprios) + extrudar do Klipper
    Extras q;
    q.lista = {"luz", "ventilador_aux", "ventilador_caixa", "camara", "extrudar", "recuar"};
    l       = lista_do_cartao("qidi", false, false, true, q);
    CHECK(l.controles == V{"bico", "mesa", "home", "mover", "ventilador", "velocidade", "emergencia", "luz", "ventilador_aux",
                           "ventilador_caixa", "camara", "extrudar", "recuar"});
    CHECK(l.nao_existem == V{"carregar", "descarregar"});
    bool padrao = true;
    CHECK(controle_permitido("qidi", "camara", true, q, padrao));
    CHECK_FALSE(padrao);
    CHECK_FALSE(controle_permitido("qidi", "camara", true, Extras{}, padrao)); // modelo sem aquecedor de câmara
    CHECK_FALSE(controle_permitido("qidi", "luz", false, q, padrao));           // sem a chave: tabela da 2.5.119

    // Flashforge AD5X parada (FilunaFlashforgeAgent::controles_existentes): a lista do agente substitui a tabela
    Extras ff;
    ff.substitui     = true;
    ff.lista         = {"bico", "mesa", "home", "mover", "luz", "ventilador", "velocidade", "carregar", "descarregar", "extrudar",
                        "recuar", "emergencia", "arquivos"};
    ff.so_imprimindo = {"ventilador", "ventilador_caixa", "velocidade"};
    l                = lista_do_cartao("filuna_flashforge_lan", false, false, true, ff);
    CHECK(l.controles == V{"bico", "mesa", "home", "mover", "luz", "carregar", "descarregar", "extrudar", "recuar", "emergencia",
                           "arquivos"});
    CHECK(l.controles_impressao == V{"ventilador", "velocidade"});
    CHECK(l.nao_existem == V{"ventilador_aux", "ventilador_caixa"});
    CHECK(controle_permitido("filuna_flashforge_lan", "extrudar", true, ff, padrao));
    CHECK_FALSE(controle_permitido("filuna_flashforge_lan", "ventilador_aux", true, ff, padrao));
    CHECK(so_imprimindo("filuna_flashforge_lan", "ventilador", true, ff));
    CHECK_FALSE(so_imprimindo("filuna_flashforge_lan", "ventilador", false, ff)); // sem a chave: 2.5.119
    CHECK(so_imprimindo("filuna_elegoo_sdcp", "velocidade", true, Extras{}));
    CHECK(so_imprimindo("filuna_anycubic_lan", "velocidade", false, Extras{}));

    // CC2: extrudar, recuar e pular peça não existem (FILUNA/MARCAS/elegoo-cc2.md)
    for (const char* t : {"extrudar", "recuar", "pular_peca"})
        CHECK_FALSE(controle_permitido("filuna_elegoo_cc2", t, true, Extras{}, padrao));
    // PrusaLink: só arquivos
    CHECK(controle_permitido("filuna_prusalink", "arquivos", true, Extras{}, padrao));
    CHECK_FALSE(controle_permitido("filuna_prusalink", "bico", true, Extras{}, padrao));
    // Bambu: padrão do programa
    CHECK(controle_permitido("filuna_bambu_lan", "mover", true, Extras{}, padrao));
    CHECK(padrao);
    (void) KL;
}

TEST_CASE("Sinal do mover na Bambu: Z + sobe o bico na i3", "[FilunaTela]")
{
    using Tela::distancia_bambu;
    // i3 (A1, A1 mini, A2L): o agente inverte Y e Z; a tela manda o contrário para a soma dar a coordenada da máquina
    CHECK(distancia_bambu("Z", 10, false) == -10);
    CHECK(distancia_bambu("z", -10, false) == 10);
    CHECK(distancia_bambu("Y", 1, false) == -1);
    CHECK(distancia_bambu("X", 10, false) == 10);
    // CoreXY: nada muda
    for (const char* e : {"X", "Y", "Z"})
        CHECK(distancia_bambu(e, 10, true) == 10);
    // composição com a regra do agente (FilunaBambuLanAgent::comando_eixo / IPrinterAgent: inverte Y/Z em i3): o G-code
    // final sai com o sinal do botão da tela
    auto agente = [](const std::string& e, double d, bool core) { return (!core && (e == "Y" || e == "Z")) ? -d : d; };
    for (const bool core : {false, true})
        for (const char* e : {"X", "Y", "Z"})
            for (const double d : {1.0, -1.0, 10.0, -10.0})
                CHECK(agente(e, distancia_bambu(e, d, core), core) == d);
}

TEST_CASE("Resultado de cada agente numa forma so, sem numero de codigo", "[FilunaTela]")
{
    using namespace Filuna::Tela;
    CHECK(sem_codigo("A impressora está ocupada (código 1009)") == "A impressora está ocupada");
    CHECK(sem_codigo("A impressora não aceitou o comando (-7010).") == "A impressora não aceitou o comando.");
    CHECK(sem_codigo("Falhou [código 0x0500400E]") == "Falhou");
    CHECK(sem_codigo("Zere os eixos antes (botão Home).") == "Zere os eixos antes (botão Home).");

    // Klipper / Qidi / Snapmaker
    CHECK(resultado_klipper(json::object())["estado"] == "esperando");
    CHECK(resultado_klipper(json::object())["fim"] == false);
    json r = resultado_klipper({{"estado", "recusou"}, {"motivo", "Zere os eixos antes (botão Home)."}});
    CHECK(r["texto"] == "A impressora recusou: Zere os eixos antes (botão Home).");
    CHECK(r["fim"] == true);
    CHECK(resultado_klipper({{"estado", "feito"}, {"ok", true}})["texto"] == "Feito.");
    CHECK(resultado_klipper({{"estado", "recusou"}, {"motivo", "A impressora recusou o comando."}})["texto"] ==
          "A impressora recusou o comando.");
    CHECK(resultado_klipper({{"estado", "sem_resposta"}})["texto"] == "A impressora não respondeu. Confira na tela dela.");
    CHECK(resultado_klipper({{"estado", "nao_existe"}})["texto"] == "Este controle não existe nesta impressora.");

    // CC2: lista do agente, mais novo primeiro
    const json cc2 = json::array({{{"pedido", 12}, {"controle", "luz"}, {"estado", "feito"}, {"motivo", "Feito."}, {"codigo", 0}},
                                  {{"pedido", 11},
                                   {"controle", "bico"},
                                   {"estado", "recusou"},
                                   {"motivo", "A impressora está ocupada agora. Espere ela terminar o que está fazendo e tente de novo."},
                                   {"codigo", 1009}}});
    CHECK(resultado_cc2(cc2, 12)["estado"] == "feito");
    r = resultado_cc2(cc2, 11);
    CHECK(r["texto"] == "A impressora recusou: A impressora está ocupada agora. Espere ela terminar o que está fazendo e tente de novo.");
    CHECK(r["texto"].get<std::string>().find("1009") == std::string::npos);
    CHECK(resultado_cc2(cc2, 99)["estado"] == "sem_resposta");
    CHECK(resultado_cc2(json::array({{{"pedido", 5}, {"estado", "esperando"}}}), 5)["fim"] == false);

    // Flashforge
    CHECK(resultado_flashforge("conferindo", "Pedido aceito; conferindo na impressora.")["estado"] == "esperando");
    CHECK(resultado_flashforge("feito", "")["texto"] == "Feito.");
    CHECK(resultado_flashforge("aceito", "")["estado"] == "enviado");
    CHECK(resultado_flashforge("recusado", "Espere o comando anterior terminar.")["texto"] ==
          "A impressora recusou: Espere o comando anterior terminar.");
    CHECK(resultado_flashforge("sem_confirmacao", "")["estado"] == "incerto");
    CHECK(resultado_flashforge("nao_existe", "x")["estado"] == "nao_existe");

    // CC1 / SDCP (o agente já esperou)
    CHECK(resultado_sdcp({{"ok", true}}, 0)["estado"] == "feito");
    CHECK(resultado_sdcp({{"ok", false}, {"motivo", "A impressora está ocupada."}}, -4)["estado"] == "recusou");
    CHECK(resultado_sdcp(json::object(), -7010)["estado"] == "nao_existe");

    // Creality
    CHECK(resultado_creality(false, false, false, "")["estado"] == "esperando");
    CHECK(resultado_creality(true, true, true, "")["estado"] == "feito");
    CHECK(resultado_creality(true, true, false, "")["texto"] == "Enviado. A impressora não confirma quando termina.");
    CHECK(resultado_creality(true, false, false, "Aqueça o bico antes de extrudar (mínimo de 170 °C).")["texto"] ==
          "A impressora recusou: Aqueça o bico antes de extrudar (mínimo de 170 °C).");

    // PrusaLink
    CHECK(resultado_prusa(true, 200, "")["estado"] == "feito");
    CHECK(resultado_prusa(false, 0, "")["estado"] == "sem_resposta");
    CHECK(resultado_prusa(false, 409, "A impressora está ocupada.")["estado"] == "recusou");

    // retorno imediato do agente: nunca o número
    for (int rc : {-7010, -2, -1, -4, -19})
        CHECK(erro_do_retorno(rc)["erro"].get<std::string>().find(std::to_string(rc)) == std::string::npos);
    CHECK(erro_do_retorno(-7010)["nao_existe"] == true);

    // todo estado tem frase
    for (const char* e : {"esperando", "feito", "enviado", "recusou", "incerto", "sem_resposta", "sem_conexao", "nao_existe"})
        CHECK_FALSE(texto_do_estado(e, "").empty());
}

TEST_CASE("print_host de exemplo, aviso da X-Max 4 e confirmacao", "[FilunaTela]")
{
    using namespace Filuna::Tela;
    CHECK_FALSE(print_host_vale("", false, true));
    CHECK_FALSE(print_host_vale("http://172.23.209.71:4408/", false, true)); // IP de exemplo da Creality
    CHECK_FALSE(print_host_vale("http://172.23.209.71:4408/", true, false));
    CHECK_FALSE(print_host_vale("10.0.0.51", true, false)); // perfil de sistema sem edição
    CHECK(print_host_vale("192.168.1.20", true, true));      // o cliente editou
    CHECK(print_host_vale("192.168.1.20", false, false));    // perfil do cliente

    CHECK(aviso_controles("qidi", "Qidi X-Max 4") == "Nesta impressora, ligar o ventilador da câmara desliga o aquecimento da câmara.");
    CHECK(aviso_controles("qidi", "Qidi X-Plus 4").empty());
    CHECK(aviso_controles("snapmaker", "X-Max 4").empty());

    CHECK(precisa_confirmar("extrudar", 0));
    CHECK(precisa_confirmar("recuar", 0));
    CHECK(precisa_confirmar("camara", 45));
    CHECK_FALSE(precisa_confirmar("camara", 0)); // desligar não pede
    CHECK_FALSE(precisa_confirmar("luz", 1));
}

TEST_CASE("Nada sensivel vai ao site", "[FilunaParaOSite]")
{
    // Kobra X com o endereço de vídeo informado (info.urls.rtspUrl) e o envio assinado
    const std::string kobra = "http://192.168.1.50:18088/live/k5DawnaQ";
    CHECK(mascarar_texto(kobra) == "http://<ip>:18088/live/***");
    CHECK(mascarar_texto("http://192.168.1.50:18910/upload?s=abc123&x=1") == "http://<ip>:18910/upload?s=***&x=1");
    CHECK(mascarar_texto("rtsps://bblp:12345678@192.168.0.7:322/streaming/live/1") == "rtsps://***@<ip>:322/streaming/live/***");
    CHECK(mascarar_texto("cam?token=XYZ&sign=abc") == "cam?token=***&sign=***");
    CHECK(mascarar_texto("conectado a 10.0.0.5 porta 8883") == "conectado a <ip> porta 8883");
    CHECK(mascarar_texto("K2-48A7 (192.168.1.3)") == "K2-48A7 (<ip>)");
    CHECK(mascarar_texto("MAC aa:bb:cc:dd:ee:0f ok") == "MAC <mac> ok");
    // versões de firmware e do programa não são IP
    CHECK(mascarar_texto("firmware 01.08.05.00") == "firmware 01.08.05.00");
    CHECK(mascarar_texto("versão 2.5.120") == "versão 2.5.120");
    CHECK(mascarar_texto("motor 02.08.01.55") == "motor 02.08.01.55");
    // o repasse local fica (não sai do computador, mas também não identifica a impressora)
    CHECK(mascarar_texto("http://127.0.0.1:5123/cam?u=x").find("127.0.0.1") != std::string::npos);

    // cartões falsos de cada marca, como o Raio X manda (cartão + relatório bruto)
    const json cartoes = json::array({
        {{"dev_id", "SN-ANY-1"}, {"agente", "filuna_anycubic_lan"}, {"ip", "192.168.1.50"}, {"camera", true}, {"camera_tipo", "flv"},
         {"camera_url", kobra}, {"camera_repasse", "http://127.0.0.1:5123/cam?u=" + kobra}, {"camera_flv", "http://127.0.0.1:5123/cam?u=x"},
         {"nome", "Kobra X (192.168.1.50)"}},
        {{"dev_id", "01P00A0BAMBU01"}, {"agente", "filuna_bambu_lan"}, {"ip", "192.168.1.60"}, {"codigo", "12345678"},
         {"camera_url", "bambu-lan"}, {"camera_repasse", "http://127.0.0.1:5123/bambu?d=01P00A0BAMBU01"}},
        {{"dev_id", "ip-192.168.1.3"}, {"agente", "crealityprint"}, {"ip", "192.168.1.3:7125"}, {"camera_url", "creality-webrtc/flv"}},
        {{"dev_id", "SNFF"}, {"agente", "filuna_flashforge_lan"}, {"ip", "192.168.1.70"}, {"codigo", "lan"}},
        {{"dev_id", "SN-CC2"}, {"agente", "filuna_elegoo_cc2"}, {"ip", "192.168.1.80"}, {"codigo", "123456"},
         {"camera_url", "http://192.168.1.80:8080/?action=stream"}},
    });
    const json bruto_anycubic = {{"info", {{"urls", {{"rtspUrl", kobra}, {"fileUploadurl", "http://192.168.1.50:18910/upload?s=abc"}}},
                                           {"ip", "192.168.1.50"}}},
                                 {"video", {{"data", {{"url", kobra}}}}},
                                 {"macAddr", "AA:BB:CC:DD:EE:FF"},
                                 {"serialNumber", "SN123"},
                                 {"MainboardID", "MB1"},
                                 {"checkCode", "x"},
                                 {"cameraStreamUrl", "http://192.168.1.70:8080/?action=stream"}};
    const json raiox = {{"dev_id", "SN-ANY-1"},
                        {"cadastro_id", "imp-1"},
                        {"dados", {{"cartao", cartoes[0]}, {"cartoes", cartoes}, {"relatorio", bruto_anycubic},
                                   {"rede", {{"ip", "192.168.1.50"}, {"saida", "via 192.168.1.1"}}},
                                   {"log", "Filuna: conectado a 192.168.1.50; video http://192.168.1.50:18088/live/k5DawnaQ"}}}};
    const json limpo = para_o_site(raiox);
    const std::string txt = limpo.dump();
    for (const char* proibido : {"/live/k5", "k5DawnaQ", "192.168.", "abc123", "s=abc", "12345678", "123456\"", "AA:BB", "SN123", "MB1",
                                 "\"ip\"", "\"codigo\"", "camera_url", "camera_repasse", "camera_flv", "rtspUrl", "\"urls\"",
                                 "macAddr", "serialNumber", "checkCode", "cameraStreamUrl"})
    {
        INFO(proibido);
        CHECK(txt.find(proibido) == std::string::npos);
    }
    // o que o site precisa continua
    CHECK(limpo["dev_id"] == "SN-ANY-1");
    CHECK(limpo["cadastro_id"] == "imp-1");
    CHECK(limpo["dados"]["cartao"]["camera"] == true);
    CHECK(limpo["dados"]["cartao"]["camera_tipo"] == "flv");
    CHECK(limpo["dados"]["cartao"]["agente"] == "filuna_anycubic_lan");
    CHECK(limpo["dados"]["cartoes"][2]["dev_id"] == "ip-<ip>");

    // Detetive: só o tipo do serviço (FilunaDetetive.cpp), e continua igual depois do filtro
    const json detetive = {{"dev_id", "SN-ANY-1"}, {"agente", "filuna_anycubic_lan"}, {"mapa", {{"camera", "flv"}, {"porta_18088", true}}}};
    CHECK(para_o_site(detetive) == detetive);
}

TEST_CASE("Sincronizacao da conta continua com IP e codigo, sem o token do video", "[FilunaParaOSite]")
{
    const json conexao = {{"camera_url", "http://192.168.1.50:18088/live/k5DawnaQ"},
                          {"camera_antiga", "http://192.168.1.50:18088/flv"},
                          {"ip", "192.168.1.50"},
                          {"codigo", "12345678"},
                          {"lista", json::array({"http://192.168.1.50:18088/live/abc", "ok"})}};
    const json c = para_a_conta(conexao);
    CHECK_FALSE(c.contains("camera_url"));
    CHECK(c["camera_antiga"] == "http://192.168.1.50:18088/flv");
    CHECK(c["ip"] == "192.168.1.50");     // decisão do dono: vai para a conta
    CHECK(c["codigo"] == "12345678");     // idem
    CHECK(c["lista"] == json::array({"ok"}));
    CHECK(c.dump().find("/live/") == std::string::npos);
}
