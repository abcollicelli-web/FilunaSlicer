#include "slic3r/GUI/CAD/CadTestes.hpp"

#include "slic3r/GUI/CAD/DesignPanel.hpp"
#include "slic3r/GUI/CAD/McpControl.hpp"
#include "slic3r/GUI/GUI_App.hpp"
#include "slic3r/GUI/Plater.hpp"

#include "libslic3r/CAD/CadDocument.hpp"
#include "libslic3r/CAD/CadEscultura.hpp"
#include "libslic3r/CAD/CadMecanica.hpp"
#include "libslic3r/CAD/CadRaster.hpp"
#include "libslic3r/PrintConfig.hpp"

#include <BRepBuilderAPI_Transform.hxx>
#include <gp_Trsf.hxx>

#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <stdexcept>
#include <utility>

namespace Slic3r { namespace GUI {

using json = nlohmann::json;

namespace {

double ar(double v, double passo = 0.01) { return std::isfinite(v) ? std::round(v / passo) * passo : 0.0; }
json   ponto(const Vec3d& p, double passo = 0.01) { return json::array({ar(p.x(), passo), ar(p.y(), passo), ar(p.z(), passo)}); }

Vec3d ler_ponto(const json& j, const char* nome)
{
    if (!j.is_array() || j.size() != 3 || !j[0].is_number() || !j[1].is_number() || !j[2].is_number())
        throw std::runtime_error(std::string("'") + nome + "' precisa ser [x, y, z]");
    return Vec3d(j[0].get<double>(), j[1].get<double>(), j[2].get<double>());
}

std::string nome_do_corpo(const CadDocument& doc, int i)
{
    const CadBody& b = doc.bodies[size_t(i)];
    return b.has_user_name ? b.user_name : b.name;
}

int corpo_pedido(DesignPanel* panel, const json& params)
{
    const int n = int(panel->mcp_doc().bodies.size());
    if (n == 0) throw std::runtime_error("o Design está vazio: modele a peça antes de testar");
    if (!params.contains("corpo") && n > 1) throw std::runtime_error("há mais de um corpo: diga 'corpo' (o índice em describe_scene)");
    const int c = params.value("corpo", 0);
    if (c < 0 || c >= n) throw std::runtime_error("corpo fora da lista (há " + std::to_string(n) + ")");
    return c;
}

std::vector<bool> a_vista(DesignPanel* panel)
{
    std::vector<bool> v = panel->filuna_body_visible();
    v.resize(panel->mcp_doc().bodies.size(), true);
    return v;
}

// The display mesh of a body where it stands on the plate.
indexed_triangle_set malha_na_mesa(DesignPanel* panel, int b)
{
    const CadDocument& doc = panel->mcp_doc();
    if (size_t(b) >= doc.display_body_meshes.size()) return {};
    indexed_triangle_set           its = doc.display_body_meshes[size_t(b)].its;
    const std::vector<Transform3d> xf  = panel->filuna_body_xforms();
    if (size_t(b) < xf.size()) for (stl_vertex& v : its.vertices) v = (xf[size_t(b)] * v.cast<double>()).cast<float>();
    return its;
}

json par(const char* nome, const char* tipo, const char* descricao) { return json{{"name", nome}, {"type", tipo}, {"description", descricao}}; }
json par(const char* nome, const char* tipo, const char* descricao, double min, double max)
{
    json j = par(nome, tipo, descricao);
    j["min"] = min; j["max"] = max;
    return j;
}
json lados(const char* nome, const char* descricao, const char* padrao)
{
    json j = par(nome, "string", descricao);
    j["enum"]    = json::array({"base", "topo", "esquerda", "direita", "frente", "tras"});
    j["default"] = padrao;
    return j;
}
json ferramenta(const char* nome, const char* resumo, json params) { return json{{"name", nome}, {"summary", resumo}, {"params", std::move(params)}}; }

void por_imagem(json& out, const std::vector<uint8_t>& rgb, int w, int h, const std::string& vista)
{
    if (w <= 0 || h <= 0) return;
    out["imagens"].push_back(json{{"vista", vista}, {"png_base64", filuna_png_base64(rgb, w, h)}, {"largura", w}, {"altura", h}});
}

// ---- organic shapes --------------------------------------------------------------------------------------------

json esculpir(DesignPanel* panel, const json& params)
{
    CadEscultura::Pedido p;
    if (!params.contains("formas") || !params["formas"].is_array()) throw std::runtime_error("esculpir precisa de 'formas': [{tipo, ...}]");
    static const std::set<std::string> aceitos{"tipo", "centro", "tamanho", "raio", "raio2", "altura", "canto", "pontos", "raios", "giro", "misturar", "corta", "espelhar"};
    for (const json& j : params["formas"]) {
        if (!j.is_object()) throw std::runtime_error("cada forma é um objeto {tipo, ...}");
        for (auto it = j.begin(); it != j.end(); ++it)
            if (aceitos.count(it.key()) == 0) throw std::runtime_error("forma não conhece '" + it.key() + "' (aceitos: tipo, centro, tamanho, raio, raio2, altura, canto, pontos, raios, giro, misturar, corta, espelhar)");
        CadEscultura::Forma f;
        if (!CadEscultura::tipo_de_nome(j.value("tipo", std::string("bola")), f.tipo)) throw std::runtime_error(std::string("tipo de forma: ") + CadEscultura::nomes_dos_tipos());
        if (j.contains("centro")) f.centro = ler_ponto(j["centro"], "centro");
        if (j.contains("tamanho")) f.tamanho = ler_ponto(j["tamanho"], "tamanho");
        if (j.contains("giro")) f.giro = ler_ponto(j["giro"], "giro");
        f.raio     = j.value("raio", 0.0);
        f.raio2    = j.value("raio2", 0.0);
        f.altura   = j.value("altura", 0.0);
        f.canto    = j.value("canto", 0.0);
        f.misturar = j.value("misturar", 0.0);
        f.corta    = j.value("corta", false);
        f.espelhar = j.value("espelhar", false);
        if (j.contains("pontos")) for (const json& q : j["pontos"]) f.pontos.push_back(ler_ponto(q, "pontos"));
        if (j.contains("raios")) for (const json& q : j["raios"]) f.raios.push_back(q.get<double>());
        else if (f.raio > 0) f.raios = {f.raio};
        p.formas.push_back(std::move(f));
    }
    p.detalhe    = params.value("detalhe", 0.0);
    p.base_plana = params.value("base_plana", true);
    p.triangulos = params.value("triangulos", p.triangulos);
    const std::string modo = params.value("boolean", std::string("new"));

    CadEscultura::Resultado r;
    TopoDS_Shape            solido;
    const Vec3d             origem = panel->mcp_doc().modeling_origin;
    DesignPanel::fora_da_tela([&] {
        r = CadEscultura::esculpir(p);
        if (!r.ok) return;
        gp_Trsf t;
        t.SetTranslation(gp_Vec(origem.x(), origem.y(), origem.z()));
        solido = BRepBuilderAPI_Transform(CadEscultura::corpo(r.malha), t, true).Shape();
    });
    if (!r.ok) return json{{"ok", false}, {"error", r.erro}};

    json out = filuna_um_passo(panel, [&](CadDocument& doc) {
        const int n    = int(doc.bodies.size());
        const int alvo = params.value("body", n - 1);
        if (modo != "new" && (alvo < 0 || alvo >= n)) throw std::runtime_error("'body' fora da lista: não há corpo para unir ou cortar");
        CadFeature f;
        f.type           = CadFeatureType::Import;
        f.name           = params.value("nome", std::string("Escultura"));
        f.imported_solid = solido;
        f.mode           = BooleanMode::New;
        doc.features.push_back(f);
        json j{{"feature_index", int(doc.features.size()) - 1}};
        if (modo != "new")
            j["boolean_index"] = doc.add_boolean(modo == "subtract" ? BooleanMode::Cut : BooleanMode::Add, alvo, n, false, 0.0, -1, -1, "Boolean");
        return j;
    });
    out["volume_mm3"] = ar(r.volume, 0.1);
    out["triangulos"] = int(r.malha.indices.size());
    out["detalhe_mm"] = ar(r.detalhe);
    if (!r.avisos.empty()) out["avisos"] = r.avisos;
    return out;
}

// ---- drop, heat, balance ---------------------------------------------------------------------------------------

std::string material_de(const json& params)
{
    const std::string m = params.value("material", std::string());
    return m.empty() ? filuna_material_do_preparar() : m;
}

json teste_de_queda(DesignPanel* panel, const json& params)
{
    CadForca::PedidoQueda p;
    p.altura_mm = params.value("altura_m", 1.0) * 1000;
    p.bate_em   = params.value("bate_em", std::string("base"));
    p.material  = material_de(params);
    p.elementos = params.value("elementos", p.elementos);
    const CadForca::Queda q = filuna_testar_queda(panel, corpo_pedido(panel, params), p);
    const CadForca::Resultado& r = q.r;
    if (!r.ok) return json{{"ok", false}, {"error", r.erro}};
    json out{{"ok", true}, {"veredito", r.veredito}, {"material", CadForca::material_de(p.material).nome}, {"massa_macica_g", ar(r.massa_g, 0.1)},
             {"velocidade_m_s", ar(q.velocidade_m_s)}, {"tensao_mpa", ar(r.tensao_mpa)},
             {"tensao_onde", ponto(r.tensao_onde)}, {"limite_mpa", CadForca::material_de(p.material).limite_mpa}, {"cede_mm", ar(r.desloc_max_mm, 0.001)},
             {"fator_de_seguranca", ar(r.fator)}, {"fator_pedido", r.fator_pedido}, {"altura_maxima_m", ar(q.altura_maxima_mm / 1000)}, {"avisos", r.avisos},
             {"limites", "estimativa pela energia da queda: cai reta sobre esse lado, em chão duro, sem quicar, peça maciça. Cair de quina é pior; chão macio é melhor. "
                         "Serve para comparar versões e achar o ponto fraco, não como garantia."}};
    if (r.fator_camada > 0) out["fator_entre_camadas"] = ar(r.fator_camada);
    if (params.value("imagem", true)) {
        int  w = 0, h = 0;
        auto rgb = filuna_imagem_da_forca(r, 640, w, h);
        por_imagem(out, rgb, w, h, "queda");
        out["cores"] = "azul = folgado, vermelho = onde sofre mais no baque";
    }
    return out;
}

json teste_de_calor(DesignPanel* panel, const json& params)
{
    CadForca::PedidoCalor p;
    p.quente.lado = params.value("quente", std::string("base"));
    if (params.contains("quente_faces")) for (const json& f : params["quente_faces"]) p.quente.faces.push_back(f.get<int>());
    p.quente_c   = params.value("temperatura_c", 0.0);
    p.potencia_w = params.value("potencia_w", 0.0);
    if ((p.quente_c > 0) == (p.potencia_w > 0)) throw std::runtime_error("diga 'temperatura_c' (a face fica nessa temperatura) ou 'potencia_w' (calor que entra), uma das duas");
    p.ambiente_c = params.value("ambiente_c", 25.0);
    p.troca      = params.value("ventilador", false) ? 30 : 10;
    p.material   = material_de(params);
    p.elementos  = params.value("elementos", p.elementos);
    const CadForca::Calor r = filuna_testar_calor(panel, corpo_pedido(panel, params), p);
    if (!r.ok) return json{{"ok", false}, {"error", r.erro}};
    json out{{"ok", true}, {"veredito", r.veredito}, {"material", CadForca::material_de(p.material).nome}, {"mais_quente_c", ar(r.max_c, 0.1)}, {"mais_quente_onde", ponto(r.max_onde)},
             {"mais_frio_c", ar(r.min_c, 0.1)}, {"amolece_c", r.amolece_c}, {"parte_que_amolece_pct", ar(r.parte_mole * 100, 0.1)}, {"calor_que_passa_w", ar(r.potencia_w, 0.001)}, {"avisos", r.avisos},
             {"limites", "conta de peça maciça depois de horas ligada, com ar parado (ou ventilador) em volta e valores típicos do material. Não vale para fogo nem para peça ligada na tomada sem proteção."}};
    if (p.potencia_w > 0) out["potencia_maxima_w"] = ar(r.potencia_maxima_w);
    if (params.value("imagem", true)) {
        int  w = 0, h = 0;
        auto rgb = filuna_imagem_das_faixas(r.xyz, r.faixas, 640, w, h);
        por_imagem(out, rgb, w, h, "calor");
        out["cores"] = "azul = mais frio, vermelho = mais quente";
    }
    return out;
}

const char* lado_de(const Vec3d& d)
{
    int e = 0;
    d.cwiseAbs().maxCoeff(&e);
    static const char* const n[] = {"esquerda", "direita", "frente", "tras", "base", "topo"};
    return n[2 * e + (d[e] > 0 ? 1 : 0)];
}

json equilibrio(DesignPanel* panel, const json& params)
{
    const int corpo = params.contains("corpo") ? corpo_pedido(panel, params) : -1;
    Vec3d     onde;
    if (params.contains("carga_em")) onde = ler_ponto(params["carga_em"], "carga_em");
    const CadMundo::Equilibrio e = filuna_equilibrio(panel, corpo, material_de(params), params.value("massa_g", 0.0), params.value("carga_kg", 0.0) * 1000,
                                                     params.contains("carga_em") ? &onde : nullptr);
    if (!e.ok) return json{{"ok", false}, {"error", e.erro}};
    json pousos = json::array();
    for (size_t i = 0; i < e.pousos.size() && i < 6; ++i) {
        const CadMundo::Pouso& p = e.pousos[i];
        pousos.push_back(json{{"lado_para_baixo", lado_de(p.baixo)}, {"direcao", ponto(p.baixo)}, {"chance_pct", ar(p.chance * 100, 0.1)}, {"apoio_mm2", ar(p.apoio_mm2, 0.1)}, {"inclina_graus", ar(p.inclina_graus, 0.1)}});
    }
    return json{{"ok", true}, {"fica_em_pe", e.em_pe}, {"veredito", !e.em_pe ? "tomba" : e.inclina_graus < 10 ? "instavel" : "firme"}, {"massa_g", ar(e.massa_g, 0.1)},
                {"centro_de_massa", ponto(e.centro)}, {"inclina_antes_de_tombar_graus", ar(e.inclina_graus, 0.1)}, {"tomba_para", lado_de(e.lado_fraco)},
                {"empurrao_no_topo_g", ar(e.empurrao_n / 9.80665 * 1000, 0.1)}, {"altura_mm", ar(e.altura_mm)}, {"onde_para_se_cair", pousos},
                {"limites", "peça maciça, chão plano e que não escorrega. 'onde_para_se_cair' é a chance de parar em cada lado ao rolar devagar, sem a carga."}};
}

// ---- mechanisms ------------------------------------------------------------------------------------------------

json mecanismo(DesignPanel* panel, const json& params)
{
    json&             notas = panel->filuna_notas();
    const std::string nome  = params.value("nome", std::string());
    if (params.value("apagar", false)) {
        filuna_mecanismo_salvo(panel, nome);
        json fica = json::array();
        for (const json& m : notas["mecanismos"]) if (m.value("nome", std::string()) != nome) fica.push_back(m);
        notas["mecanismos"] = fica;
        panel->filuna_guardar_notas();
        return json{{"ok", true}, {"apagado", nome}};
    }
    json m = params.contains("movimentos") ? json{{"nome", nome.empty() ? std::string("Mecanismo") : nome}, {"movimentos", params["movimentos"]}} : filuna_mecanismo_salvo(panel, nome);
    const std::vector<CadMundo::Mexe> mexes = filuna_movimentos_do(panel, m);
    const std::vector<bool>           vis   = a_vista(panel);
    std::vector<indexed_triangle_set> corpos(vis.size());
    for (size_t b = 0; b < vis.size(); ++b) if (vis[b]) corpos[b] = malha_na_mesa(panel, int(b));
    CadMundo::Movimento r;
    DesignPanel::fora_da_tela([&] { r = CadMundo::testar_movimento(corpos, mexes, params.value("passos", 72)); });
    if (!r.ok) return json{{"ok", false}, {"error", r.erro}};
    const CadDocument& doc = panel->mcp_doc();
    json               bat = json::array();
    for (const CadMundo::Batida& b : r.batidas)
        bat.push_back(json{{"corpos", json::array({b.a, b.b})}, {"nomes", json::array({nome_do_corpo(doc, b.a), nome_do_corpo(doc, b.b)})}, {"momento", ar(b.t, 0.001)},
                           {"fundo_mm", ar(b.fundo_mm)}, {"onde", ponto(b.onde)}});
    json out{{"ok", true}, {"nome", m["nome"]}, {"livre", r.batidas.empty() && r.completo}, {"batidas", bat}, {"momentos_olhados", r.passos}, {"completo", r.completo},
             {"aviso", "'momento' vai de 0 (como está) a 1 (fim do movimento). Veja a peça nele com 'ver' {mecanismo, momento}. Encostar até 0,08 mm não conta como batida."}};
    if (params.contains("movimentos") && params.value("guardar", true)) {
        filuna_guardar_mecanismo(panel, m);
        out["guardado"] = true;
    }
    return out;
}

// ---- assembly guide --------------------------------------------------------------------------------------------

std::string texto_de(const json& j, const char* k, size_t max)
{
    if (!j.contains(k)) return {};
    std::string s = j[k].is_string() ? j[k].get<std::string>() : j[k].is_number() ? j[k].dump() : std::string();
    if (s.size() > max) { s.resize(max); while (!s.empty() && (static_cast<unsigned char>(s.back()) & 0xC0) == 0x80) s.pop_back(); if (!s.empty() && static_cast<unsigned char>(s.back()) >= 0xC0) s.pop_back(); }
    return s;
}

json guia_de_montagem(DesignPanel* panel, const json& params)
{
    const CadDocument& doc = panel->mcp_doc();
    if (doc.bodies.empty()) throw std::runtime_error("o Design está vazio: modele a peça antes do guia");
    json& notas = panel->filuna_notas();
    if (params.value("apagar", false)) {
        notas.erase("guia");
        panel->filuna_guardar_notas();
        return json{{"ok", true}, {"apagado", true}};
    }
    if (params.contains("passos")) {
        json g{{"titulo", texto_de(params, "titulo", 200)}, {"resumo", texto_de(params, "resumo", 2000)}, {"compras", json::array()}, {"ferramentas", json::array()}, {"passos", json::array()}};
        if (params.contains("compras")) for (const json& c : params["compras"]) {
            if (!c.is_object() || texto_de(c, "item", 200).empty()) throw std::runtime_error("cada compra é {item, quantidade, para_que}");
            g["compras"].push_back(json{{"item", texto_de(c, "item", 200)}, {"quantidade", texto_de(c, "quantidade", 50)}, {"para_que", texto_de(c, "para_que", 300)}});
        }
        if (params.contains("ferramentas")) for (const json& f : params["ferramentas"]) if (f.is_string()) g["ferramentas"].push_back(f.get<std::string>().substr(0, 200));
        if (params["passos"].empty() || params["passos"].size() > 60) throw std::runtime_error("o guia tem de 1 a 60 passos");
        for (const json& s : params["passos"]) {
            if (!s.is_object() || texto_de(s, "texto", 2000).empty()) throw std::runtime_error("cada passo é {titulo, texto, corpos:[índices], cuidado}");
            json corpos = json::array();
            if (s.contains("corpos")) for (const json& c : s["corpos"]) {
                const int b = c.is_number_integer() ? c.get<int>() : -1;
                if (b < 0 || b >= int(doc.bodies.size())) throw std::runtime_error("passo com corpo fora da lista (há " + std::to_string(doc.bodies.size()) + ")");
                corpos.push_back(b);
            }
            g["passos"].push_back(json{{"titulo", texto_de(s, "titulo", 200)}, {"texto", texto_de(s, "texto", 2000)}, {"cuidado", texto_de(s, "cuidado", 500)}, {"corpos", corpos}});
        }
        notas["guia"] = g;
        panel->filuna_guardar_notas();
    }
    const json     g = filuna_guia(panel);
    std::set<int>  usados;
    for (const json& s : g["passos"]) for (const json& c : s["corpos"]) usados.insert(c.get<int>());
    json               fora = json::array();
    const std::vector<bool> vis = a_vista(panel);
    for (int b = 0; b < int(doc.bodies.size()); ++b) if (vis[size_t(b)] && usados.count(b) == 0) fora.push_back(b);
    json out{{"ok", true}, {"guia", g}, {"escrito_pela_ia", notas.contains("guia")}, {"onde_o_cliente_ve", "Visualizar > Guia de montagem (ele também salva o guia com as figuras)"}};
    if (!fora.empty()) out["corpos_sem_passo"] = fora;
    if (params.contains("figura")) {
        int       w = 0, h = 0;
        const int k   = params["figura"].get<int>();
        if (k < 1 || k > int(g["passos"].size())) throw std::runtime_error("'figura' é o número do passo, de 1 a " + std::to_string(g["passos"].size()));
        auto rgb = filuna_imagem_do_passo(panel, g, k - 1, 640, w, h);
        por_imagem(out, rgb, w, h, "passo " + std::to_string(k));
    }
    return out;
}

std::string html(const std::string& s)
{
    std::string o;
    for (char c : s) {
        if (c == '&') o += "&amp;"; else if (c == '<') o += "&lt;"; else if (c == '>') o += "&gt;"; else if (c == '"') o += "&quot;"; else if (c == '\n') o += "<br>"; else o += c;
    }
    return o;
}

} // namespace

json filuna_testes_descricao()
{
    json detalhe = par("elementos", "integer", "detalhe da conta (padrão 40000)", 500, 200000);
    json corpo   = par("corpo", "integer", "índice do corpo (pode faltar se houver um só)");
    corpo["min"] = 0;
    json modo = par("boolean", "string", "new = corpo novo; union ou subtract = junta ou tira do 'body'");
    modo["enum"] = json::array({"new", "union", "subtract"});
    modo["default"] = "new";
    const json material = par("material", "string", "PLA, PETG, ABS, ASA, Nylon, PC ou TPU (padrão: o do Preparar)");
    const json imagem   = par("imagem", "boolean", "manda a imagem colorida (padrão true)");
    return json::array({
        ferramenta("esculpir", "Forma orgânica: volumes simples que derretem um no outro (bichos, vasos, cabos anatômicos, bonecos, pedras). As formas entram na ordem; "
                               "'misturar' arredonda a emenda. Vira um corpo de verdade: depois dá para furar, cortar e medir.",
                   json::array({par("formas", "array", "lista de {tipo: bola|elipsoide|caixa|cilindro|cone|toro|tubo, centro [x,y,z] mm (0,0 = centro da mesa, z = altura), "
                                                       "bola: raio; elipsoide e caixa: tamanho [x,y,z]; cilindro: raio, altura; cone: raio (embaixo), raio2 (em cima), altura; "
                                                       "toro: raio (do anel), raio2 (metade da grossura); tubo: pontos [[x,y,z],...], raios [um por ponto] ou raio; "
                                                       "canto (arredonda caixa e cilindro), giro [graus x,y,z], misturar (mm), corta: true tira material, espelhar: true repete em -X}"),
                                par("base_plana", "boolean", "corta reto em Z = 0 para apoiar na mesa (padrão true)"),
                                par("detalhe", "number", "tamanho do grão, mm (0 = automático)", 0, 20),
                                par("triangulos", "integer", "limite de faces (padrão 6000; mais = mais liso e mais lento)", 200, 40000),
                                modo, par("body", "integer", "corpo que recebe union ou subtract (padrão: o último)"), par("nome", "string", "nome do recurso")})),
        ferramenta("teste_de_queda", "Teste de queda de um corpo (só leitura): cai de uma altura sobre um lado e diz se quebra, onde sofre mais e de que altura aguenta. Estimativa, com imagem.",
                   json::array({corpo, lados("bate_em", "lado que bate no chão", "base"), par("altura_m", "number", "altura da queda em metros (padrão 1)", 0.001, 100), material, detalhe, imagem})),
        ferramenta("teste_de_calor", "Teste de calor de um corpo (só leitura): uma face esquenta (LED, motor, chip, xícara) e a conta diz a temperatura da peça e se ela amolece.",
                   json::array({corpo, lados("quente", "lado que esquenta", "base"), par("quente_faces", "array", "faces que esquentam (query_topology), no lugar de quente; mande generation"),
                                par("temperatura_c", "number", "temperatura da face quente", 0, 1000), par("potencia_w", "number", "ou o calor que entra, em watts", 0, 10000),
                                par("ambiente_c", "number", "ar em volta (padrão 25)", -50, 200), par("ventilador", "boolean", "ar soprando na peça"), material, detalhe, imagem})),
        ferramenta("equilibrio", "Equilíbrio (só leitura): fica em pé? Quanto inclina antes de tombar, que empurrão derruba e em que lado para se cair. Sem 'corpo', testa todos os corpos à vista juntos.",
                   json::array({corpo, material, par("massa_g", "number", "peso de verdade da peça (padrão: maciça)", 0, 1e6), par("carga_kg", "number", "o que ela vai segurar", 0, 10000),
                                par("carga_em", "array", "[x,y,z] de onde fica a carga, mm (padrão: centro do topo)")})),
        ferramenta("mecanismo", "Peças que se mexem juntas (engrenagens, alavancas, portas, gavetas): testa se algo bate no caminho e guarda o movimento no projeto; o cliente vê em Visualizar > "
                                "Movimento e vista explodida. Sem 'movimentos', testa de novo o que já está guardado.",
                   json::array({par("nome", "string", "nome do movimento"),
                                par("movimentos", "array", "lista de {junta: índice do mate, giro (graus), curso (mm)} ou {corpos: [índices], origem [x,y,z], eixo [x,y,z], giro, curso}, todos ao mesmo tempo, do começo ao fim. "
                                                           "Engrenagens: o giro da segunda = -giro da primeira x dentes1 / dentes2"),
                                par("passos", "integer", "momentos olhados (padrão 72)", 2, 720), par("guardar", "boolean", "guarda no projeto (padrão true)"), par("apagar", "boolean", "apaga o movimento 'nome'")})),
        ferramenta("guia_de_montagem", "Guia de montagem do projeto: você escreve os passos, a lista de compras e as ferramentas; o programa desenha a figura de cada passo e o cliente lê e salva. "
                                       "Sem 'passos', devolve o guia atual.",
                   json::array({par("titulo", "string", "nome do projeto"), par("resumo", "string", "o que é e para que serve"),
                                par("compras", "array", "o que não é impresso: [{item, quantidade, para_que}] (parafusos, cola, ímãs, rolamentos, com a medida)"),
                                par("ferramentas", "array", "lista de textos"), par("passos", "array", "[{titulo, texto, corpos: [índices que entram neste passo], cuidado}] na ordem"),
                                par("figura", "integer", "devolve a imagem deste passo (1, 2, ...)", 1, 60), par("apagar", "boolean", "apaga o guia escrito")}))});
}

bool filuna_testes_so_olha(const std::string& m)
{
    return m == "teste_de_queda" || m == "teste_de_calor" || m == "equilibrio" || m == "mecanismo" || m == "guia_de_montagem";
}

bool filuna_testes_rodar(DesignPanel* panel, const std::string& m, const json& params, json& saida)
{
    if (m == "esculpir")              saida = esculpir(panel, params);
    else if (m == "teste_de_queda")   saida = teste_de_queda(panel, params);
    else if (m == "teste_de_calor")   saida = teste_de_calor(panel, params);
    else if (m == "equilibrio")       saida = equilibrio(panel, params);
    else if (m == "mecanismo")        saida = mecanismo(panel, params);
    else if (m == "guia_de_montagem") saida = guia_de_montagem(panel, params);
    else return false;
    return true;
}

std::string filuna_material_do_preparar()
{
    if (const Plater* pl = wxGetApp().plater())
        if (const DynamicPrintConfig* cfg = pl->config())
            if (const auto* t = cfg->opt<ConfigOptionStrings>("filament_type"); t != nullptr && !t->values.empty() && !t->values[0].empty()) return t->values[0];
    return "pla";
}

CadForca::Queda filuna_testar_queda(DesignPanel* panel, int corpo, CadForca::PedidoQueda p)
{
    p.corpo = filuna_corpo_na_mesa(panel, corpo);
    CadForca::Queda q;
    DesignPanel::fora_da_tela([&] { q = CadForca::testar_queda(p); });
    return q;
}

CadForca::Calor filuna_testar_calor(DesignPanel* panel, int corpo, CadForca::PedidoCalor p)
{
    p.corpo = filuna_corpo_na_mesa(panel, corpo);
    CadForca::Calor c;
    DesignPanel::fora_da_tela([&] { c = CadForca::testar_calor(p); });
    return c;
}

CadMundo::Equilibrio filuna_equilibrio(DesignPanel* panel, int corpo, const std::string& material, double massa_g, double carga_g, const Vec3d* carga_em)
{
    indexed_triangle_set    tudo;
    const std::vector<bool> vis = a_vista(panel);
    for (int b = 0; b < int(vis.size()); ++b)
        if (corpo >= 0 ? b == corpo : vis[size_t(b)]) its_merge(tudo, malha_na_mesa(panel, b));
    if (tudo.indices.empty()) { CadMundo::Equilibrio e; e.erro = "nenhum corpo à vista para testar"; return e; }
    BoundingBoxf3 bb;
    for (const stl_vertex& v : tudo.vertices) bb.merge(v.cast<double>());
    const Vec3d onde = carga_em != nullptr ? *carga_em : Vec3d(bb.center().x(), bb.center().y(), bb.max.z());
    return CadMundo::equilibrio(tudo, CadForca::material_de(material).densidade, massa_g, carga_g, onde);
}

std::vector<CadMundo::Mexe> filuna_movimentos_do(DesignPanel* panel, const json& mec)
{
    const CadDocument&             doc = panel->mcp_doc();
    const std::vector<Transform3d> xf  = panel->filuna_body_xforms();
    const auto                     js  = CadMecanica::juntas_do_documento(doc, xf);
    const json                     ms  = mec.value("movimentos", json::array());
    if (!ms.is_array() || ms.empty() || ms.size() > 100) throw std::runtime_error("'movimentos' é uma lista de 1 a 100 itens");
    std::vector<CadMundo::Mexe> out;
    for (const json& m : ms) {
        if (!m.is_object()) throw std::runtime_error("cada movimento é {junta, giro, curso} ou {corpos, origem, eixo, giro, curso}");
        CadMundo::Mexe x;
        x.giro  = m.value("giro", 0.0);
        x.curso = m.value("curso", 0.0);
        if (x.giro == 0 && x.curso == 0) throw std::runtime_error("cada movimento precisa de 'giro' (graus) ou 'curso' (mm)");
        if (m.contains("junta")) {
            const int  f = m["junta"].get<int>();
            const auto j = std::find_if(js.begin(), js.end(), [f](const CadMecanica::Junta& q) { return q.feature == f; });
            if (j == js.end()) throw std::runtime_error("não há junta no recurso " + std::to_string(f) + " (veja describe_scene, tipo Mate)");
            if ((x.giro != 0 && j->tipo != 2 && j->tipo != 4) || (x.curso != 0 && j->tipo != 3 && j->tipo != 4)) throw std::runtime_error("a junta " + std::to_string(f) + " não se mexe desse jeito");
            x.corpos = CadMecanica::corpos_levados(js, j->corpo_movel);
            x.origem = j->origem;
            x.eixo   = j->eixo;
        } else {
            if (!m.contains("corpos") || !m["corpos"].is_array() || m["corpos"].empty()) throw std::runtime_error("diga 'junta' ou 'corpos' em cada movimento");
            for (const json& c : m["corpos"]) {
                const int b = c.get<int>();
                if (b < 0 || b >= int(doc.bodies.size())) throw std::runtime_error("o movimento fala de um corpo que não existe mais: refaça o mecanismo");
                x.corpos.push_back(b);
            }
            const Transform3d t = size_t(x.corpos.front()) < xf.size() ? xf[size_t(x.corpos.front())] : Transform3d::Identity();
            x.origem = t * (m.contains("origem") ? ler_ponto(m["origem"], "origem") : Vec3d(Vec3d::Zero()));
            x.eixo   = t.linear() * (m.contains("eixo") ? ler_ponto(m["eixo"], "eixo") : Vec3d(Vec3d::UnitZ()));
            if (x.eixo.norm() < 1e-9) throw std::runtime_error("'eixo' não pode ser zero");
        }
        out.push_back(std::move(x));
    }
    return out;
}

json filuna_mecanismo_salvo(DesignPanel* panel, const std::string& nome)
{
    const json& n = panel->filuna_notas();
    if (n.contains("mecanismos"))
        for (const json& m : n["mecanismos"]) if (nome.empty() || m.value("nome", std::string()) == nome) return m;
    throw std::runtime_error(nome.empty() ? "nenhum mecanismo guardado: mande 'movimentos'" : "não há mecanismo com o nome \"" + nome + "\"");
}

void filuna_guardar_mecanismo(DesignPanel* panel, const json& mec)
{
    json& n = panel->filuna_notas();
    if (!n.contains("mecanismos") || !n["mecanismos"].is_array()) n["mecanismos"] = json::array();
    json fica = json::array();
    for (const json& m : n["mecanismos"]) if (m.value("nome", std::string()) != mec.value("nome", std::string())) fica.push_back(m);
    fica.push_back(mec);
    n["mecanismos"] = fica;
    panel->filuna_guardar_notas();
}

std::vector<uint8_t> filuna_imagem_das_faixas(const std::vector<float>& xyz, const std::array<std::vector<int32_t>, 6>& faixas, int tamanho, int& largura, int& altura)
{
    CadForca::Resultado r;   // same picture as the strength test
    r.xyz    = xyz;
    r.faixas = faixas;
    return filuna_imagem_da_forca(r, tamanho, largura, altura);
}

json filuna_guia(DesignPanel* panel)
{
    const CadDocument& doc = panel->mcp_doc();
    const json&        n   = panel->filuna_notas();
    if (n.contains("guia") && n["guia"].is_object()) {
        json g = n["guia"];
        for (json& s : g["passos"]) {   // bodies deleted since then
            json c = json::array();
            for (const json& b : s["corpos"]) if (b.get<int>() < int(doc.bodies.size())) c.push_back(b);
            s["corpos"] = c;
        }
        return g;
    }
    // No guide written: the bodies in the order of the joints, whoever holds the others first.
    const auto              js  = CadMecanica::juntas_do_documento(doc, panel->filuna_body_xforms());
    const std::vector<bool> vis = a_vista(panel);
    std::set<int>           movel, feito;
    for (const auto& j : js) movel.insert(j.corpo_movel);
    json passos = json::array();
    auto por    = [&](int b, const std::string& texto) {
        if (b < 0 || !vis[size_t(b)] || !feito.insert(b).second) return;
        passos.push_back(json{{"titulo", nome_do_corpo(doc, b)}, {"texto", texto}, {"cuidado", ""}, {"corpos", json::array({b})}});
    };
    for (const auto& j : js) if (movel.count(j.corpo_fixo) == 0) por(j.corpo_fixo, "Comece por esta peça.");
    for (size_t volta = 0; volta < js.size(); ++volta)
        for (const auto& j : js)
            if (j.corpo_fixo < 0 || feito.count(j.corpo_fixo))
                por(j.corpo_movel, j.corpo_fixo < 0 ? std::string("Coloque esta peça no lugar.") : "Encaixe em " + nome_do_corpo(doc, j.corpo_fixo) + (j.tipo == 2 || j.tipo == 4 ? ": ela deve girar solta." : j.tipo == 3 ? ": ela deve correr solta." : "."));
    for (int b = 0; b < int(doc.bodies.size()); ++b) por(b, passos.empty() ? "Comece por esta peça." : "Coloque esta peça como na figura.");
    return json{{"titulo", ""}, {"resumo", ""}, {"compras", json::array()}, {"ferramentas", json::array()}, {"passos", passos}};
}

std::vector<uint8_t> filuna_imagem_do_passo(DesignPanel* panel, const json& guia, int passo, int tamanho, int& largura, int& altura)
{
    const CadDocument& doc = panel->mcp_doc();
    std::map<int, bool> mostra;   // body -> enters in this step
    for (int k = 0; k <= passo && k < int(guia["passos"].size()); ++k)
        for (const json& c : guia["passos"][size_t(k)]["corpos"]) {
            const int b = c.get<int>();
            if (b >= 0 && b < int(doc.bodies.size())) mostra.emplace(b, k == passo);
        }
    const std::vector<Transform3d>  xf = panel->filuna_body_xforms();
    std::vector<CadMecanica::Caixa> caixas(doc.bodies.size());
    std::vector<indexed_triangle_set> malhas(doc.bodies.size());
    bool antigos = false;
    for (const auto& [b, novo] : mostra) {
        malhas[size_t(b)] = malha_na_mesa(panel, b);
        antigos = antigos || !novo;
        for (const stl_vertex& v : malhas[size_t(b)].vertices) {
            CadMecanica::Caixa& c = caixas[size_t(b)];
            const Vec3d         p = v.cast<double>();
            c.min = c.vazia ? p : Vec3d(c.min.cwiseMin(p)); c.max = c.vazia ? p : Vec3d(c.max.cwiseMax(p)); c.vazia = false;
        }
    }
    // The part that enters stands a little away from its place, on the side it comes from.
    const std::vector<Vec3d> fora = antigos ? CadMecanica::explodir(caixas, CadMecanica::juntas_do_documento(doc, xf), 0.6) : std::vector<Vec3d>(doc.bodies.size(), Vec3d::Zero());
    std::vector<CadRaster::Malha> ms;
    for (const auto& [b, novo] : mostra) {
        indexed_triangle_set& m = malhas[size_t(b)];
        if (m.indices.empty()) continue;
        if (novo && size_t(b) < fora.size()) for (stl_vertex& v : m.vertices) v += fora[size_t(b)].cast<float>();
        CadRaster::Malha r;
        r.xyz = m.vertices.front().data(); r.n_vertices = m.vertices.size();
        r.tri = reinterpret_cast<const int32_t*>(m.indices.data()); r.n_tri = m.indices.size();
        r.cor = novo ? std::array<uint8_t, 3>{{255, 46, 138}} : std::array<uint8_t, 3>{{190, 194, 204}};
        ms.push_back(r);
    }
    static_assert(sizeof(stl_vertex) == 3 * sizeof(float), "vertex = 3 floats");
    CadRaster::Imagem im = CadRaster::desenhar(ms, CadRaster::Vista::Iso, tamanho, CadRaster::Mesa{});
    largura = im.largura; altura = im.altura;
    return std::move(im.rgb);
}

std::string filuna_guia_html(DesignPanel* panel, const json& g)
{
    const CadDocument& doc    = panel->mcp_doc();
    const std::string  titulo = g.value("titulo", std::string()).empty() ? std::string("Guia de montagem") : g["titulo"].get<std::string>();
    std::string h = "<!DOCTYPE html>\n<html lang=\"pt-BR\"><head><meta charset=\"utf-8\"><meta name=\"viewport\" content=\"width=device-width,initial-scale=1\"><title>" + html(titulo) + "</title><style>\n"
        "body{font:16px/1.5 system-ui,Segoe UI,Arial,sans-serif;color:#22252b;max-width:820px;margin:0 auto;padding:24px}h1{color:#FF2E8A;margin:0 0 8px}h2{margin:28px 0 8px;border-bottom:2px solid #FF6B1A;padding-bottom:4px}"
        "table{border-collapse:collapse;width:100%}td,th{border:1px solid #ddd;padding:6px 10px;text-align:left}.p{break-inside:avoid;border:1px solid #e3e3ea;border-radius:12px;padding:14px;margin:14px 0}"
        ".p img{display:block;max-width:100%;width:420px;margin:0 auto}.p h3{margin:0 0 6px;color:#7B4BFF}.c{background:#fff3ea;border-left:4px solid #FF6B1A;padding:6px 10px;margin-top:8px}footer{color:#777;font-size:13px;margin-top:30px}\n"
        "</style></head><body>\n<h1>" + html(titulo) + "</h1>\n";
    if (const std::string r = g.value("resumo", std::string()); !r.empty()) h += "<p>" + html(r) + "</p>\n";
    h += "<h2>Peças impressas</h2><table><tr><th>Peça</th><th>Medidas (L × P × A)</th></tr>\n";
    const std::vector<bool> vis = a_vista(panel);
    for (int b = 0; b < int(doc.bodies.size()); ++b) {
        if (!vis[size_t(b)]) continue;
        const Vec3d t = doc.display_body_meshes.size() > size_t(b) ? doc.display_body_meshes[size_t(b)].bounding_box().size() : Vec3d(Vec3d::Zero());
        char        m[96];
        std::snprintf(m, sizeof m, "%.1f × %.1f × %.1f mm", t.x(), t.y(), t.z());
        std::string s = m;
        std::replace(s.begin(), s.end(), '.', ',');
        h += "<tr><td>" + html(nome_do_corpo(doc, b)) + "</td><td>" + s + "</td></tr>\n";
    }
    h += "</table>\n";
    if (!g["compras"].empty()) {
        h += "<h2>Comprar ou separar</h2><table><tr><th>Item</th><th>Quantidade</th><th>Para quê</th></tr>\n";
        for (const json& c : g["compras"]) h += "<tr><td>" + html(c.value("item", std::string())) + "</td><td>" + html(c.value("quantidade", std::string())) + "</td><td>" + html(c.value("para_que", std::string())) + "</td></tr>\n";
        h += "</table>\n";
    }
    if (!g["ferramentas"].empty()) {
        h += "<h2>Ferramentas</h2><ul>";
        for (const json& f : g["ferramentas"]) h += "<li>" + html(f.get<std::string>()) + "</li>";
        h += "</ul>\n";
    }
    h += "<h2>Montagem</h2>\n";
    for (int k = 0; k < int(g["passos"].size()); ++k) {
        const json& s = g["passos"][size_t(k)];
        int         w = 0, a = 0;
        const auto  rgb = filuna_imagem_do_passo(panel, g, k, 560, w, a);
        h += "<div class=\"p\"><h3>" + std::to_string(k + 1) + ". " + html(s.value("titulo", std::string())) + "</h3><img alt=\"Passo " + std::to_string(k + 1) + "\" src=\"data:image/png;base64," +
             filuna_png_base64(rgb, w, a) + "\"><p>" + html(s.value("texto", std::string())) + "</p>";
        if (const std::string c = s.value("cuidado", std::string()); !c.empty()) h += "<div class=\"c\"><b>Cuidado:</b> " + html(c) + "</div>";
        h += "</div>\n";
    }
    h += "<footer>Feito no Filuna. Em cada figura, a peça rosa é a que entra naquele passo.</footer></body></html>\n";
    return h;
}

}} // namespace Slic3r::GUI
