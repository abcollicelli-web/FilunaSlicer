// Detetive do Filuna (2.5.118): a tabela de portas e o classificador (FilunaDetetiveTabela.hpp), sem rede.
// O que a rede respondeu em cada porta + o que o programa ja sabia -> o mapa gravado, mostrado e mandado ao site.
#include <catch2/catch_test_macros.hpp>

#include "slic3r/Utils/FilunaDetetiveTabela.hpp"

#include <set>
#include <string>
#include <vector>

using namespace Slic3r::Filuna::Detetive;
using json = nlohmann::json;

namespace {

Achado aberta(unsigned short porta)
{
    Achado a;
    a.porta  = porta;
    a.aberta = true;
    return a;
}

Achado fechada(unsigned short porta)
{
    Achado a;
    a.porta = porta;
    return a;
}

Achado respondeu(unsigned short porta, int status, const std::string& corpo, const std::string& cabecalho = std::string())
{
    Achado a    = aberta(porta);
    a.sondada   = true;
    a.status    = status;
    a.corpo     = corpo.substr(0, 2048);
    a.tamanho   = corpo.size();
    a.cabecalho = cabecalho;
    return a;
}

const char* const MOONRAKER_INFO = "{\"result\": {\"state\": \"ready\", \"hostname\": \"k1-1234\", \"klippy_state\": \"ready\", \"software_version\": \"v0.12\"}}";

std::string foto_jpeg()
{
    std::string f = "\xFF\xD8\xFF\xE0";
    f.resize(4000, 'x');
    return f;
}

// retrato de uma impressora livre (pode ser sondada)
Retrato retrato(const std::string& agente, bool conectada, bool camera_no_cartao = false)
{
    Retrato r;
    r.dev_id                     = "dev-1";
    r.ip                         = "192.168.1.50";
    r.agente                     = agente;
    r.conectada                  = conectada;
    r.imprimindo_ou_desconhecido = false;
    r.camera_ja_no_cartao        = camera_no_cartao;
    return r;
}

bool olha(const Retrato& r, unsigned short porta)
{
    for (unsigned short p : portas_a_olhar(r))
        if (p == porta)
            return true;
    return false;
}

const Servico* servico(const Mapa& m, const std::string& id, const std::string& funcao)
{
    for (const Servico& s : m.servicos)
        if (s.servico == id && s.funcao == funcao)
            return &s;
    return nullptr;
}

} // namespace

TEST_CASE("Detetive: a tabela so tem portas e servicos conhecidos", "[Filuna][Detetive]")
{
    std::set<unsigned short> portas;
    for (const Assinatura& a : tabela()) {
        portas.insert(a.porta);
        CHECK(na_lista(servicos_conhecidos(), a.servico));
        CHECK(na_lista(funcoes_conhecidas(), a.funcao));
        const std::string sonda = a.sonda;
        CHECK((sonda == "abre" || sonda == "http-get" || sonda == "moonraker-info" || sonda == "creality-webrtc" || sonda == "mjpeg-foto"));
        // GET de leitura so nos caminhos combinados; nunca caminho de video continuo
        const std::string caminho = a.caminho;
        CHECK(caminho.find("action=stream") == std::string::npos);
        CHECK(caminho.find("/flv") == std::string::npos);
        if (sonda == "abre")
            CHECK(caminho.empty());
    }
    // portas das marcas (conferidas nos agentes)
    for (unsigned short p : {7125, 80, 4408, 5000, 8080, 8000, 8883, 1883, 3030, 18910, 18088, 8898, 8899, 554, 8554})
        CHECK(portas.count(p) == 1);
    CHECK(portas.size() == 15);
    // Bambu: camera (6000, 322) e arquivos (990) nunca entram como sonda
    for (unsigned short p : {6000, 322, 990})
        CHECK(portas.count(p) == 0);
    // a 8883 da Bambu e so "abre" e so com a impressora desconectada
    for (const Assinatura& a : tabela())
        if (a.porta == 8883) {
            CHECK(std::string(a.sonda) == "abre");
            CHECK(a.so_se_desconectada);
            CHECK(a.precisa_codigo);
        }
}

TEST_CASE("Detetive: imprimindo ou estado desconhecido nao olha porta nenhuma", "[Filuna][Detetive]")
{
    Retrato r = retrato("crealityprint", true, true);
    r.imprimindo_ou_desconhecido = true;
    CHECK(portas_a_olhar(r).empty());
    CHECK(portas_a_olhar(Retrato()).empty()); // retrato vazio = estado desconhecido
    const Mapa m = classificar({}, r);
    CHECK_FALSE(m.sondou);
    CHECK(m.marca == "creality");
    CHECK(m.controle == "moonraker");
    CHECK(m.camera == "mjpeg");
    CHECK(m.problemas.empty()); // sem sondar nao inventa "nenhum_servico"
}

TEST_CASE("Detetive: conectada nao olha o controle nem a camera do proprio agente", "[Filuna][Detetive]")
{
    const Retrato com_camera = retrato("crealityprint", true, true);
    CHECK_FALSE(olha(com_camera, 7125));
    CHECK_FALSE(olha(com_camera, 8080));
    CHECK_FALSE(olha(com_camera, 8000));
    CHECK_FALSE(olha(com_camera, 8883));
    const Retrato sem_camera = retrato("crealityprint", true, false);
    CHECK_FALSE(olha(sem_camera, 7125));
    CHECK(olha(sem_camera, 8080)); // o agente nao anunciou camera: o Detetive procura
    CHECK(olha(sem_camera, 8000));
    const Retrato bambu = retrato("filuna_bambu_lan", true, true);
    CHECK_FALSE(olha(bambu, 8883));
    CHECK(olha(retrato("filuna_bambu_lan", false), 8883));
    // a foto da camera MJPEG so e pedida em agente Moonraker
    CHECK(std::string(sonda_da_porta(8080, retrato("qidi", false))->sonda) == "mjpeg-foto");
    CHECK(std::string(sonda_da_porta(8080, retrato("filuna_anycubic_lan", false))->sonda) == "abre");
    CHECK(std::string(sonda_da_porta(8080, retrato("", false))->sonda) == "abre");
}

TEST_CASE("Detetive: Moonraker puro", "[Filuna][Detetive]")
{
    const Retrato r = retrato("", false); // endereco digitado, marca nao conhecida
    const Mapa    m = classificar({respondeu(7125, 200, MOONRAKER_INFO), fechada(80), fechada(8080), fechada(8000)}, r);
    CHECK(m.marca == "klipper");
    CHECK(m.controle == "moonraker");
    CHECK(m.arquivo == "moonraker");
    CHECK(m.camera.empty());
    REQUIRE(servico(m, "moonraker", "controle") != nullptr);
    CHECK(servico(m, "moonraker", "controle")->porta == 7125);
    CHECK(servico(m, "moonraker", "controle")->aberta);
    CHECK(servico(m, "moonraker", "controle")->sem_codigo_ok);
    CHECK(m.problemas.empty());
    // porta 7125 aberta que nao fala Moonraker nao vira controle
    const Mapa n = classificar({respondeu(7125, 404, "<html>nada</html>")}, retrato("moonraker", false));
    CHECK(n.controle.empty());
    CHECK(tem_problema(n, "controle_sem_resposta"));
    // Moonraker com chave de acesso ligada
    const Mapa k = classificar({respondeu(7125, 401, "{\"error\": {\"code\": 401, \"message\": \"Unauthorized\"}}")}, retrato("moonraker", false));
    CHECK(k.controle == "moonraker");
    CHECK(tem_problema(k, "controle_precisa_codigo"));
    CHECK_FALSE(servico(k, "moonraker", "controle")->sem_codigo_ok);
}

TEST_CASE("Detetive: Creality K1 com camera MJPEG", "[Filuna][Detetive]")
{
    const Retrato r = retrato("crealityprint", true, false);
    const Mapa    m = classificar({respondeu(8080, 200, foto_jpeg()), fechada(8000), aberta(80), aberta(4408)}, r);
    CHECK(m.marca == "creality");
    CHECK(m.controle == "moonraker");
    CHECK(m.camera == "mjpeg");
    REQUIRE(servico(m, "mjpeg", "camera") != nullptr);
    CHECK(servico(m, "mjpeg", "camera")->sem_codigo_ok);
    CHECK(servico(m, "http", "painel") != nullptr);
    CHECK(m.problemas.empty());
    // porta 8080 aberta sem foto de verdade (pagina qualquer): nao e camera
    const Mapa n = classificar({respondeu(8080, 200, "<html>pagina</html>"), fechada(8000)}, r);
    CHECK(n.camera.empty());
    CHECK(servico(n, "mjpeg", "camera") == nullptr);
    CHECK(tem_problema(n, "camera_sem_resposta"));
    // resposta pequena demais com cara de JPEG tambem nao vale
    const Mapa p = classificar({respondeu(8080, 200, "\xFF\xD8\xFF"), fechada(8000)}, r);
    CHECK(p.camera.empty());
    // nenhuma porta de camera aberta
    const Mapa q = classificar({fechada(8080), fechada(8000)}, r);
    CHECK(tem_problema(q, "camera_nao_encontrada"));
    REQUIRE(servico(q, "mjpeg", "camera") != nullptr);
    CHECK_FALSE(servico(q, "mjpeg", "camera")->aberta);
}

TEST_CASE("Detetive: Creality K2 com camera WebRTC", "[Filuna][Detetive]")
{
    const Retrato r = retrato("crealityprint", true, false);
    const Mapa    m = classificar({fechada(8080), respondeu(8000, 200, "{}")}, r);
    CHECK(m.marca == "creality");
    CHECK(m.camera == "creality-webrtc");
    REQUIRE(servico(m, "creality-webrtc", "camera") != nullptr);
    CHECK(servico(m, "creality-webrtc", "camera")->porta == 8000);
    CHECK(m.problemas.empty());
    // endereco digitado: a camera WebRTC denuncia a marca
    const Mapa d = classificar({respondeu(7125, 200, MOONRAKER_INFO), respondeu(8000, 200, "{}")}, retrato("", false));
    CHECK(d.marca == "creality");
    // a tela pediu a camera e a impressora exige a senha de video do fabricante
    Retrato s = retrato("crealityprint", true, true);
    s.camera_servico = "creality-webrtc";
    s.camera_falhou  = "exige_senha";
    const Mapa e = classificar({}, s);
    CHECK(e.camera == "creality-webrtc");
    REQUIRE(e.problemas.size() == 1);
    CHECK(e.problemas[0] == "camera_exige_senha_fabricante");
    CHECK(camera_aviso_pt(mapa_json(e)).find("senha de v") != std::string::npos);
}

TEST_CASE("Detetive: Bambu so pela porta 8883 e so desconectada", "[Filuna][Detetive]")
{
    const Retrato r = retrato("filuna_bambu_lan", false);
    const Mapa    m = classificar({aberta(8883), fechada(7125), fechada(80)}, r);
    CHECK(m.marca == "bambu");
    CHECK(m.controle == "bambu-mqtt");
    CHECK(m.arquivo == "ftps");
    REQUIRE(servico(m, "bambu-mqtt", "controle") != nullptr);
    CHECK(servico(m, "bambu-mqtt", "controle")->precisa_codigo);
    CHECK_FALSE(servico(m, "bambu-mqtt", "controle")->sem_codigo_ok);
    CHECK(tem_problema(m, "controle_precisa_codigo"));
    CHECK(tem_problema(m, "camera_precisa_codigo"));
    // conectada e com camera no cartao: nada a reclamar, e a rota de arquivo vem da marca (990 nunca e tocada)
    const Mapa c = classificar({fechada(7125)}, retrato("filuna_bambu_lan", true, true));
    CHECK(c.controle == "bambu-mqtt");
    CHECK(c.camera == "rtsp");
    CHECK(c.arquivo == "ftps");
    CHECK(c.problemas.empty());
    for (const Servico& s : c.servicos)
        CHECK((s.porta != 6000 && s.porta != 322 && s.porta != 990));
    // endereco digitado com a 8883 aberta: marca provavel Bambu
    CHECK(classificar({aberta(8883)}, retrato("", false)).marca == "bambu");
}

TEST_CASE("Detetive: Elegoo CC2 e SDCP", "[Filuna][Detetive]")
{
    const Mapa cc2 = classificar({aberta(1883), aberta(80), fechada(3030)}, retrato("filuna_elegoo_cc2", false));
    CHECK(cc2.marca == "elegoo");
    CHECK(cc2.controle == "elegoo-cc2");
    CHECK(cc2.arquivo == "http");
    CHECK(cc2.problemas.empty());
    const Mapa sdcp = classificar({aberta(3030), fechada(1883)}, retrato("filuna_elegoo_sdcp", false));
    CHECK(sdcp.marca == "elegoo");
    CHECK(sdcp.controle == "elegoo-sdcp");
    CHECK(sdcp.problemas.empty());
    const Mapa caiu = classificar({fechada(1883), aberta(80)}, retrato("filuna_elegoo_cc2", false));
    CHECK(caiu.controle.empty());
    CHECK(tem_problema(caiu, "controle_sem_resposta"));
    CHECK(classificar({aberta(3030)}, retrato("", false)).marca == "elegoo");
}

TEST_CASE("Detetive: Anycubic no Modo LAN", "[Filuna][Detetive]")
{
    const Mapa m = classificar({aberta(18910), aberta(18088)}, retrato("filuna_anycubic_lan", false));
    CHECK(m.marca == "anycubic");
    CHECK(m.controle == "anycubic-lan");
    CHECK(m.camera == "anycubic-lan");
    REQUIRE(servico(m, "anycubic-lan", "camera") != nullptr);
    CHECK(servico(m, "anycubic-lan", "camera")->porta == 18088);
    CHECK_FALSE(servico(m, "anycubic-lan", "camera")->sem_codigo_ok); // so abriu a porta: sem prova
    CHECK(m.problemas.empty());
}

TEST_CASE("Detetive: Flashforge", "[Filuna][Detetive]")
{
    const Mapa m = classificar({aberta(8898), fechada(8899)}, retrato("filuna_flashforge_lan", false));
    CHECK(m.marca == "flashforge");
    CHECK(m.controle == "flashforge");
    CHECK(tem_problema(m, "controle_precisa_codigo"));
    const Mapa c = classificar({}, retrato("filuna_flashforge_lan", true, true));
    CHECK(c.controle == "flashforge");
    CHECK(c.problemas.empty());
    CHECK(classificar({aberta(8899)}, retrato("", false)).marca == "flashforge");
}

TEST_CASE("Detetive: PrusaLink e OctoPrint pela pagina", "[Filuna][Detetive]")
{
    const Mapa p = classificar({respondeu(80, 401, "", "Digest realm=\"Printer API\"")}, retrato("", false));
    CHECK(p.marca == "prusa");
    CHECK(p.controle == "prusalink");
    const Mapa p2 = classificar({respondeu(80, 200, "{\"api\":\"2.0.0\",\"text\":\"PrusaLink\"}")}, retrato("filuna_prusalink", false));
    CHECK(p2.controle == "prusalink");
    CHECK(tem_problema(p2, "controle_precisa_codigo"));
    const Mapa o = classificar({respondeu(5000, 200, "{\"api\":\"0.1\",\"server\":\"1.9.0\",\"text\":\"OctoPrint 1.9.0\"}")}, retrato("", false));
    CHECK(o.controle == "octoprint");
    CHECK(o.marca == "klipper");
}

TEST_CASE("Detetive: nada aberto", "[Filuna][Detetive]")
{
    std::vector<Achado> nada;
    for (unsigned short p : portas_a_olhar(retrato("crealityprint", false)))
        nada.push_back(fechada(p));
    const Mapa m = classificar(nada, retrato("crealityprint", false));
    REQUIRE(m.problemas.size() == 1);
    CHECK(m.problemas[0] == "nenhum_servico");
    CHECK(m.controle.empty());
    CHECK(m.camera.empty());
    CHECK(m.arquivo.empty());
    const json j = mapa_json(m);
    CHECK(j["problemas"] == json::array({"nenhum_servico"}));
    CHECK(j["marca"] == "creality");
    const Mapa d = classificar({}, retrato("", false));
    CHECK(d.marca == "desconhecida");
    CHECK(tem_problema(d, "nenhum_servico"));
}

TEST_CASE("Detetive: so a pagina http", "[Filuna][Detetive]")
{
    const Mapa m = classificar({respondeu(80, 200, "<html><title>Impressora</title></html>")}, retrato("", false));
    CHECK(m.marca == "desconhecida");
    CHECK(m.controle.empty());
    REQUIRE(m.servicos.size() == 1);
    CHECK(m.servicos[0].servico == "http");
    CHECK(m.servicos[0].funcao == "painel");
    CHECK(m.problemas.empty());
    // com agente conhecido e desconectado, so a pagina aberta = o controle nao respondeu
    const Mapa n = classificar({aberta(80), fechada(7125)}, retrato("qidi", false));
    CHECK(tem_problema(n, "controle_sem_resposta"));
    CHECK_FALSE(tem_problema(n, "nenhum_servico"));
}

TEST_CASE("Detetive: o mapa tem formato fixo e nao leva nada da rede", "[Filuna][Detetive]")
{
    const Retrato r = retrato("crealityprint", true, false);
    const json    j = mapa_json(classificar({respondeu(8080, 200, foto_jpeg()), respondeu(80, 200, "segredo-da-pagina k1-1234 192.168.1.50")}, r));
    CHECK(j["v"] == 1);
    CHECK(j.size() == 5);
    CHECK(j["rotas"].size() == 3);
    for (const json& s : j["servicos"])
        CHECK(s.size() == 6);
    const std::string texto = j.dump();
    CHECK(texto.find("192.168") == std::string::npos);
    CHECK(texto.find("dev-1") == std::string::npos);
    CHECK(texto.find("k1-1234") == std::string::npos);
    CHECK(texto.find("segredo") == std::string::npos);
    CHECK(limpar(j) == j); // limpar nao muda um mapa bom
}

TEST_CASE("Detetive: limpar reconstroi um mapa envenenado por lista branca", "[Filuna][Detetive]")
{
    json ruim = {{"v", 99},
                 {"marca", "192.168.1.50"},
                 {"ip", "192.168.1.50"},
                 {"mac", "AA:BB:CC:DD:EE:FF"},
                 {"codigo", "12345678"},
                 {"camera_url", "http://admin:senha@192.168.1.50:8080/?action=stream"},
                 {"servicos",
                  {{{"servico", "moonraker"}, {"funcao", "controle"}, {"porta", 7125}, {"aberta", true}, {"precisa_codigo", false}, {"sem_codigo_ok", true}, {"hostname", "k1-1234"}, {"resposta", "texto da impressora"}},
                   {{"servico", "telnet"}, {"funcao", "controle"}, {"porta", 23}, {"aberta", true}},
                   {{"servico", "mjpeg"}, {"funcao", "espiar"}, {"porta", 8080}, {"aberta", true}},
                   {{"servico", "mjpeg"}, {"funcao", "camera"}, {"porta", 70000}, {"aberta", true}},
                   {{"servico", "mjpeg"}, {"funcao", "camera"}, {"porta", "8080"}, {"aberta", true}},
                   {{"servico", "rtsp"}, {"funcao", "camera"}, {"porta", 554}, {"aberta", "sim"}, {"url", "rtsp://192.168.1.50/live"}},
                   "texto solto",
                   7}},
                 {"rotas", {{"controle", "moonraker"}, {"camera", "http://192.168.1.50:8080/"}, {"arquivo", 5}, {"extra", "x"}}},
                 {"problemas", {"camera_sem_resposta", "apagar_tudo", 3, "nenhum_servico", "camera_sem_resposta"}},
                 {"outros_aparelhos", {"192.168.1.1", "192.168.1.7"}}};
    const json j = limpar(ruim);
    CHECK(j.size() == 5);
    CHECK(j["v"] == 1);
    CHECK(j["marca"] == "desconhecida");
    REQUIRE(j["servicos"].size() == 2);
    CHECK(j["servicos"][0] == json({{"servico", "moonraker"}, {"funcao", "controle"}, {"porta", 7125}, {"aberta", true}, {"precisa_codigo", false}, {"sem_codigo_ok", true}}));
    CHECK(j["servicos"][1] == json({{"servico", "rtsp"}, {"funcao", "camera"}, {"porta", 554}, {"aberta", false}, {"precisa_codigo", false}, {"sem_codigo_ok", false}}));
    CHECK(j["rotas"] == json({{"controle", "moonraker"}, {"camera", ""}, {"arquivo", ""}}));
    CHECK(j["problemas"] == json::array({"nenhum_servico", "camera_sem_resposta"}));
    const std::string texto = j.dump();
    for (const char* proibido : {"192.168", "AA:BB", "12345678", "senha", "k1-1234", "texto da impressora", "telnet", "apagar_tudo", "outros"})
        CHECK(texto.find(proibido) == std::string::npos);
    // entradas que nao sao objeto viram o mapa vazio; lista enorme e cortada
    CHECK(limpar(json("texto"))["servicos"].empty());
    CHECK(limpar(json::array())["problemas"].empty());
    json grande = {{"servicos", json::array()}};
    for (int i = 0; i < 200; ++i)
        grande["servicos"].push_back({{"servico", "http"}, {"funcao", "painel"}, {"porta", 80}});
    CHECK(limpar(grande)["servicos"].size() == 40);
    CHECK(limpar(json{{"marca", "Creality K1; DROP"}})["marca"] == "desconhecida");
    CHECK(limpar(json{{"marca", "creality"}})["marca"] == "creality");
    // marca e lista fechada: endereco, numero de serie ou nome de maquina escritos so com letras, numeros e tracos nao passam
    for (const char* ruim_marca : {"192-168-1-50", "10_0_0_7", "k1-1234", "aabbccddeeff", "01p00a123456789", "", "CREALITY"})
        CHECK(limpar(json{{"marca", ruim_marca}})["marca"] == "desconhecida");
    for (const std::string& boa : marcas_conhecidas())
        CHECK(limpar(json{{"marca", boa}})["marca"] == boa);
    // tudo o que o classificador devolve como marca esta na lista fechada
    for (const char* ag : {"crealityprint", "qidi", "snapmaker", "moonraker", "filuna_bambu_lan", "bbl", "filuna_elegoo_cc2", "filuna_elegoo_sdcp",
                           "filuna_anycubic_lan", "filuna_flashforge_lan", "filuna_prusalink", "", "agente-que-nao-existe"})
        CHECK(na_lista(marcas_conhecidas(), classificar({}, retrato(ag, true, false)).marca));
}

TEST_CASE("Detetive: imprimindo guarda o mapa anterior e troca so os problemas de camera", "[Filuna][Detetive]")
{
    const json anterior = mapa_json(classificar({respondeu(8080, 200, foto_jpeg()), fechada(8000)}, retrato("crealityprint", true, false)));
    Retrato r = retrato("crealityprint", true, true);
    r.imprimindo_ou_desconhecido = true;
    r.camera_falhou              = "sem_resposta";
    const json agora = mapa_json(classificar({}, r));
    const json junto = juntar_sem_sonda(anterior, agora);
    CHECK(junto["servicos"] == anterior["servicos"]);
    CHECK(junto["rotas"]["controle"] == "moonraker");
    CHECK(junto["problemas"] == json::array({"camera_sem_resposta"}));
    // sem mapa anterior vale o do cartao
    CHECK(juntar_sem_sonda(json(), agora) == agora);
    // problema de controle antigo fica; o de camera antigo sai quando a camera nao reclama mais
    json velho = anterior;
    velho["problemas"] = json::array({"controle_sem_resposta", "camera_nao_encontrada"});
    r.camera_falhou = "";
    CHECK(juntar_sem_sonda(velho, mapa_json(classificar({}, r)))["problemas"] == json::array({"controle_sem_resposta"}));
}

TEST_CASE("Detetive: frases simples para o cliente", "[Filuna][Detetive]")
{
    for (const std::string& id : problemas_conhecidos())
        CHECK_FALSE(texto_problema_pt(id).empty());
    CHECK(texto_problema_pt("qualquer_coisa").empty());
    for (const std::string& s : servicos_conhecidos())
        CHECK_FALSE(nome_servico_pt(s).empty());
    const Mapa bom = classificar({respondeu(8080, 200, foto_jpeg()), fechada(8000)}, retrato("crealityprint", true, false));
    CHECK(resumo_pt(bom).find("Tudo certo.") != std::string::npos);
    CHECK(camera_aviso_pt(mapa_json(bom)).empty());
    const Mapa sem = classificar({fechada(8080), fechada(8000)}, retrato("crealityprint", true, false));
    CHECK(camera_aviso_pt(mapa_json(sem)) == texto_problema_pt("camera_nao_encontrada"));
    // nenhuma frase mostra numero de porta nem endereco
    for (const std::string& id : problemas_conhecidos())
        for (char c : texto_problema_pt(id))
            CHECK_FALSE((c >= '0' && c <= '9'));
    // v3: cada problema da lista fechada tem o passo a passo "o que fazer", sem numero nenhum (porta, endereco) e
    // sem as palavras que a tela do cliente nao usa
    for (const std::string& id : problemas_conhecidos()) {
        const std::string f = o_que_fazer_pt(id);
        INFO(id);
        CHECK_FALSE(texto_problema_pt(id).empty());
        CHECK(f.size() > 40);
        CHECK(f.back() == '.');
        CHECK(f != texto_problema_pt(id));
        for (char c : f)
            CHECK_FALSE((c >= '0' && c <= '9'));
        for (const char* proibida : {"porta", "token", "http", "://", "IP ", "MQTT", "Moonraker", "WebRTC", "dev_id"})
            CHECK(f.find(proibida) == std::string::npos);
    }
    CHECK(o_que_fazer_pt("qualquer_coisa").empty());
    CHECK(o_que_fazer_pt("").empty());
    // trava do fabricante: o roteiro diz que e do fabricante e que o Filuna nao contorna
    CHECK(o_que_fazer_pt("camera_exige_senha_fabricante").find("fabricante") != std::string::npos);
    CHECK(o_que_fazer_pt("camera_exige_senha_fabricante").find("n\xC3\xA3" "o contorna") != std::string::npos);
    // ... e nao promete opcao na tela da impressora que ninguem conferiu
    CHECK(o_que_fazer_pt("camera_exige_senha_fabricante").find("liberar") == std::string::npos);
    CHECK(o_que_fazer_pt("camera_exige_senha_fabricante").find("Investigar") == std::string::npos);
    // decisao do dono (20/12/2026): o cliente nao ve mais o painel nem o botao Investigar. Nenhum roteiro manda tocar
    // em botao que ele nao tem; os tres que mandavam dizem agora quando o Filuna confere de novo sozinho
    for (const std::string& id : problemas_conhecidos()) {
        INFO(id);
        CHECK(o_que_fazer_pt(id).find("Investigar") == std::string::npos);
        CHECK(o_que_fazer_pt(id).find("toque em") == std::string::npos);
        CHECK(o_que_fazer_pt(id).find("painel") == std::string::npos);
    }
    for (const char* id : {"nenhum_servico", "controle_sem_resposta", "camera_nao_encontrada"}) {
        INFO(id);
        CHECK(o_que_fazer_pt(id).find("de novo sozinho quando") != std::string::npos);
        CHECK(o_que_fazer_pt(id).find("no m\xC3\xA1ximo uma vez a cada dez minutos") != std::string::npos);
    }
    // so manda desligar e ligar a impressora por causa da camera com ela parada
    CHECK(o_que_fazer_pt("camera_nao_encontrada").find("com a impressora parada") != std::string::npos);
    // o texto do problema diz so o que aconteceu: a orientacao fica no roteiro, para nao aparecer duas vezes na tela
    CHECK(texto_problema_pt("controle_sem_resposta") == "A impressora n\xC3\xA3" "o respondeu ao Filuna.");
    CHECK(texto_problema_pt("camera_sem_resposta") == "A c\xC3\xA2" "mera da impressora n\xC3\xA3" "o respondeu.");
    for (const std::string& id : problemas_conhecidos())
        CHECK(texto_problema_pt(id).find("Confira") == std::string::npos);
    // os dois problemas de codigo mandam achar o codigo de acesso na tela da impressora
    for (const char* id : {"controle_precisa_codigo", "camera_precisa_codigo"})
        CHECK(o_que_fazer_pt(id).find("c\xC3\xB3" "digo de acesso") != std::string::npos);
    CHECK(marca_do_agente("filuna_elegoo_sdcp") == "elegoo");
    CHECK(marca_do_agente("orca").empty());
}
