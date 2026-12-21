// Filuna: controles próprios da Qidi (FilunaQidi em QidiPrinterAgent.hpp). Só a tradução para o G-code da fábrica;
// nenhum teste fala com impressora. Fontes de cada comando em FILUNA/MARCAS/qidi.md.
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "slic3r/Utils/QidiPrinterAgent.hpp"

using namespace Slic3r;
using namespace Slic3r::FilunaQidi;
using nlohmann::json;

TEST_CASE("Os nomes dos 10 modelos liberados viram o modelo certo", "[FilunaQidi]")
{
    CHECK(modelo_de("Qidi Q1 Pro") == Modelo::q1_pro);
    CHECK(modelo_de("Qidi Q2") == Modelo::q2);
    CHECK(modelo_de("Qidi Q2 0.4 nozzle") == Modelo::q2);
    CHECK(modelo_de("Qidi Q2C") == Modelo::q2c); // Q2C não pode cair no Q2
    CHECK(modelo_de("Qidi Q2C 0.4 nozzle") == Modelo::q2c);
    CHECK(modelo_de("Qidi X-Max 3") == Modelo::x_max_3);
    CHECK(modelo_de("Qidi X-Max 4") == Modelo::x_max_4);
    CHECK(modelo_de("Qidi X-Plus 3") == Modelo::x_plus_3);
    CHECK(modelo_de("X-Plus 4 0.4 nozzle") == Modelo::x_plus_4);
    CHECK(modelo_de("Qidi X-Plus 5") == Modelo::x_plus_5);
    CHECK(modelo_de("Qidi X-Smart 3") == Modelo::x_smart_3);
    CHECK(modelo_de("xsmart5") == Modelo::x_smart_5);
}

TEST_CASE("Modelo fora do catalogo nao ganha controle proprio", "[FilunaQidi]")
{
    const std::string nome = GENERATE(as<std::string>{}, "", "Qidi X-Max", "Qidi X-Plus", "Qidi X-CF Pro", "Voron 2.4");
    CHECK(modelo_de(nome) == Modelo::desconhecido);
    CHECK(controles_proprios(modelo_de(nome)).empty());
    CHECK(traduzir(modelo_de(nome), json{{"command", "luz"}, {"ligar", true}}).gcode.empty());
}

TEST_CASE("Luz usa o mesmo comando do QIDIStudio", "[FilunaQidi]")
{
    CHECK(traduzir(Modelo::x_plus_4, json{{"command", "luz"}, {"ligar", true}}).gcode == "SET_PIN PIN=caselight VALUE=1");
    CHECK(traduzir(Modelo::q2, json{{"command", "luz"}, {"ligar", false}}).gcode == "SET_PIN PIN=caselight VALUE=0");
    // "ligar" que não é verdadeiro/falso não acende
    CHECK(traduzir(Modelo::q2, json{{"command", "luz"}, {"ligar", "sim"}}).gcode == "SET_PIN PIN=caselight VALUE=0");
}

TEST_CASE("Ventiladores auxiliar e da camara vao pelo M106 P2 e P3 da Qidi", "[FilunaQidi]")
{
    CHECK(traduzir(Modelo::x_max_4, json{{"command", "ventilador_aux"}, {"valor", 100}}).gcode == "M106 P2 S255");
    CHECK(traduzir(Modelo::x_max_4, json{{"command", "ventilador_aux"}, {"valor", 50}}).gcode == "M106 P2 S128");
    CHECK(traduzir(Modelo::q1_pro, json{{"command", "ventilador_caixa"}, {"valor", 0}}).gcode == "M106 P3 S0");
    CHECK(traduzir(Modelo::x_smart_3, json{{"command", "ventilador_caixa"}, {"valor", 30}}).gcode == "M106 P3 S77");
    // fora da faixa ou de tipo errado: nada sai
    CHECK(traduzir(Modelo::q2, json{{"command", "ventilador_aux"}, {"valor", 101}}).gcode.empty());
    CHECK(traduzir(Modelo::q2, json{{"command", "ventilador_aux"}, {"valor", -1}}).gcode.empty());
    CHECK(traduzir(Modelo::q2, json{{"command", "ventilador_aux"}, {"valor", "cem"}}).gcode.empty());
}

TEST_CASE("X-Smart 3 e X-Smart 5 nao tem ventilador auxiliar", "[FilunaQidi]")
{
    for (Modelo m : {Modelo::x_smart_3, Modelo::x_smart_5}) {
        const Traducao t = traduzir(m, json{{"command", "ventilador_aux"}, {"valor", 100}});
        CHECK(t.gcode.empty());
        CHECK_FALSE(t.existe);
        CHECK(t.erro == "Não existe nesta impressora.");
    }
}

TEST_CASE("Camara aquece so com confirmacao e dentro do limite do modelo", "[FilunaQidi]")
{
    CHECK(traduzir(Modelo::x_plus_4, json{{"command", "camara"}, {"valor", 50}, {"confirmado", true}}).gcode == "M141 S50");
    CHECK(traduzir(Modelo::q1_pro, json{{"command", "camara"}, {"valor", 60}, {"confirmado", true}}).gcode == "M141 S60");
    // sem confirmação: não aquece
    const Traducao sem = traduzir(Modelo::x_plus_4, json{{"command", "camara"}, {"valor", 50}});
    CHECK(sem.gcode.empty());
    CHECK(sem.erro == "Confirme antes de aquecer a câmara.");
    // "confirmado" de tipo errado não vale como sim
    CHECK(traduzir(Modelo::x_plus_4, json{{"command", "camara"}, {"valor", 50}, {"confirmado", 1}}).gcode.empty());
    // desligar não precisa de confirmação
    CHECK(traduzir(Modelo::q2, json{{"command", "camara"}, {"valor", 0}}).gcode == "M141 S0");
    // acima do limite: recusa com o limite, não corta sozinho
    const Traducao alto = traduzir(Modelo::q1_pro, json{{"command", "camara"}, {"valor", 61}, {"confirmado", true}});
    CHECK(alto.gcode.empty());
    CHECK(alto.erro == "A câmara desta impressora vai até 60 °C.");
    CHECK(traduzir(Modelo::q2, json{{"command", "camara"}, {"valor", -5}, {"confirmado", true}}).gcode.empty());
}

TEST_CASE("Modelos sem aquecedor de camara confirmado nao aquecem", "[FilunaQidi]")
{
    for (Modelo m : {Modelo::q2c, Modelo::x_smart_5, Modelo::x_smart_3, Modelo::x_max_3, Modelo::x_plus_3}) {
        const Traducao t = traduzir(m, json{{"command", "camara"}, {"valor", 40}, {"confirmado", true}});
        CHECK(t.gcode.empty());
        CHECK_FALSE(t.existe);
    }
}

TEST_CASE("Qidi Box: carregar e descarregar pelo espaco, so com confirmacao", "[FilunaQidi]")
{
    CHECK(traduzir(Modelo::q2, json{{"command", "carregar"}, {"unidade", 0}, {"slot", 2}, {"confirmado", true}}).gcode ==
          "LOAD_FILAMENT_CONTROL SLOT=2");
    CHECK(traduzir(Modelo::x_max_4, json{{"command", "descarregar"}, {"unidade", 3}, {"slot", 3}, {"confirmado", true}}).gcode ==
          "UNLOAD_FILAMENT_CONTROL SLOT=15");
    CHECK(traduzir(Modelo::x_plus_4, json{{"command", "carregar"}, {"unidade", 1}, {"slot", 0}}).gcode.empty());
    CHECK(traduzir(Modelo::q2, json{{"command", "carregar"}, {"unidade", 4}, {"slot", 0}, {"confirmado", true}}).gcode.empty());
    CHECK(traduzir(Modelo::q2, json{{"command", "carregar"}, {"unidade", 0}, {"slot", -1}, {"confirmado", true}}).gcode.empty());
    // Q1 Pro e a série X-3 não usam a Qidi Box
    for (Modelo m : {Modelo::q1_pro, Modelo::x_max_3, Modelo::x_plus_3, Modelo::x_smart_3})
        CHECK_FALSE(traduzir(m, json{{"command", "carregar"}, {"confirmado", true}}).existe);
}

TEST_CASE("Carregar e descarregar ficam fora da lista da tela ate o teste na impressora real", "[FilunaQidi]")
{
    for (Modelo m : {Modelo::q2, Modelo::q2c, Modelo::x_max_4, Modelo::x_plus_4, Modelo::x_plus_5, Modelo::x_smart_5}) {
        const auto c = controles_proprios(m);
        CHECK(std::find(c.begin(), c.end(), "carregar") == c.end());
        CHECK(std::find(c.begin(), c.end(), "descarregar") == c.end());
    }
}

TEST_CASE("Lista de controles proprios por modelo", "[FilunaQidi]")
{
    using V = std::vector<std::string>;
    CHECK(controles_proprios(Modelo::q1_pro) == V{"luz", "ventilador_aux", "ventilador_caixa", "camara"});
    CHECK(controles_proprios(Modelo::x_plus_4) == V{"luz", "ventilador_aux", "ventilador_caixa", "camara"});
    CHECK(controles_proprios(Modelo::q2c) == V{"luz", "ventilador_aux", "ventilador_caixa"});
    CHECK(controles_proprios(Modelo::x_smart_3) == V{"luz", "ventilador_caixa"});
    CHECK(controles_proprios(Modelo::x_smart_5) == V{"luz", "ventilador_caixa"});
}

TEST_CASE("Pedido que nao e controle da Qidi nao e traduzido", "[FilunaQidi]")
{
    // o Raio X e os comandos comuns seguem para o agente Moonraker
    for (const char* tipo : {"diagnostico", "bico", "mesa", "home", ""}) {
        const Traducao t = traduzir(Modelo::q2, json{{"command", tipo}});
        CHECK(t.gcode.empty());
        CHECK(t.erro.empty());
    }
    CHECK(traduzir(Modelo::q2, json::array()).erro.empty());
}

TEST_CASE("Camera padrao da Qidi fica no servidor web da impressora", "[FilunaQidi]")
{
    CHECK(camera_padrao("http://192.168.1.50:7125") == "http://192.168.1.50/webcam/?action=stream");
    CHECK(camera_padrao("http://192.168.1.50") == "http://192.168.1.50/webcam/?action=stream");
    CHECK(camera_padrao("https://qidi.local:7125/") == "http://qidi.local/webcam/?action=stream");
    CHECK(camera_padrao("http://[fe80::1]:7125") == "http://[fe80::1]/webcam/?action=stream");
    CHECK(camera_padrao("").empty());
}
