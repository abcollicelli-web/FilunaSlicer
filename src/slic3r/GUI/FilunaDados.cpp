#include "FilunaDados.hpp"
#include "FilunaDispositivos.hpp"
#include "FilunaEstudio.hpp"
#include "DeviceManager.hpp"
#include "DeviceCore/DevManager.h"

#include "FilunaIdioma.hpp"
#include "FilunaImpressao.hpp"
#include "FilunaPanel.hpp"
#include "FilunaPerfilBobina.hpp"
#include "FilunaPerfisFabricante.hpp"
#include "FilunaSync.hpp"
#include "GUI.hpp"
#include "GUI_App.hpp"
#include "I18N.hpp"
#include "MainFrame.hpp"
#include "PartPlate.hpp"
#include "Plater.hpp"
#include "format.hpp"

#include "libslic3r/GCode/GCodeProcessor.hpp"
#include "libslic3r/Model.hpp"
#include "libslic3r/Preset.hpp"
#include "libslic3r/PresetBundle.hpp"
#include "libslic3r/Utils.hpp"
#include "slic3r/Filuna/FilunaCalculos.hpp"
#include "slic3r/Filuna/FilunaDb.hpp"
#include "slic3r/Filuna/FilunaGcodeResumo.hpp"
#include "slic3r/Filuna/FilunaProduto.hpp"
#include "slic3r/Filuna/FilunaRecursos.hpp"
#include "slic3r/Filuna/FilunaVersoes.hpp"
#include "libslic3r_version.h"
#include "slic3r/Utils/Http.hpp"

#include <boost/filesystem/operations.hpp>
#include <boost/filesystem/path.hpp>
#include <boost/log/trivial.hpp>
#include <boost/nowide/fstream.hpp>
#include <miniz.h>

#include <wx/base64.h>
#include <wx/button.h>
#include <wx/choice.h>
#include <wx/dialog.h>
#include <wx/msgdlg.h>
#include <wx/filedlg.h>
#include <wx/sizer.h>
#include <wx/stattext.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <ctime>
#include <iterator>
#include <map>
#include <memory>
#include <mutex>
#include <thread>
#include <stdexcept>
#include <utility>
#include <vector>

namespace Slic3r { namespace GUI {

using nlohmann::json;
namespace F = Slic3r::Filuna;

F::FilunaDb& filuna_db()
{
    static std::unique_ptr<F::FilunaDb> db;
    static std::mutex                   trava;
    std::lock_guard<std::mutex>         lock(trava);
    if (!db) {
        const boost::filesystem::path pasta = boost::filesystem::path(data_dir()) / "filuna";
        boost::filesystem::create_directories(pasta);
        db = F::FilunaDb::abrir((pasta / "filuna.db").string());
        BOOST_LOG_TRIVIAL(info) << "Filuna: banco local aberto, esquema " << db->versao_esquema();
        // Cópia no servidor (03-SERVIDOR §4): a sincronização usa uma conexão própria do mesmo arquivo.
        FilunaSync::instancia().iniciar((pasta / "filuna.db").string(), wxGetApp().app_config->get("filuna_token"),
                                        [] { wxGetApp().CallAfter([] {
                                            FilunaPanel::broadcast("estoque");
                                            // chegaram da conta impressoras salvas (Filuna reinstalado): voltam sem configurar
                                            if (FilunaDispositivos::restaurar_conexoes() > 0)
                                                FilunaPanel::broadcast("dispositivos");
                                        }); });
    }
    return *db;
}

void filuna_sync_avisar() { FilunaSync::instancia().avisar(wxGetApp().app_config->get("filuna_token")); }

namespace {

std::string minusculas(std::string s)
{
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

json tipo_json(const F::FilunaDb::TipoCadastrado& t)
{
    return {{"id", t.id},           {"marca", t.marca},       {"material", t.material}, {"nome_produto", t.nome_produto},
            {"cor_nome", t.cor_nome}, {"cor_hex", t.cor_hex}, {"diametro_mm", t.diametro_mm}, {"preset_orca", t.preset_orca}};
}

json bobina_json(const F::FilunaDb::Bobina& b, const std::map<std::string, json>& tipos)
{
    json j = {{"id", b.id},
              {"codigo", b.codigo},
              {"estado", b.estado},
              {"local", b.local},
              {"capacidade_g", b.capacidade_g},
              {"tara_g", b.tara_g},
              {"restante_g", b.restante_g},
              {"preco_centavos", b.preco_centavos},
              {"estimado", b.estimado},
              {"ultimo_uso_em", b.ultimo_uso_em},
              {"comprada_em", b.comprada_em}};
    const auto it = tipos.find(b.filamento_tipo_id);
    j["tipo"]     = it != tipos.end() ? it->second : json::object();
    return j;
}

std::map<std::string, json> mapa_tipos(const F::FilunaDb& db)
{
    std::map<std::string, json> m;
    for (const auto& t : db.tipos()) {
        m[t.id] = tipo_json(t);
        // selo "Perfil validado": a linha exata da bobina tem os números publicados pelo fabricante
        if (const auto item = FilunaPerfisFabricante::procurar(t.marca, t.material, t.nome_produto))
            m[t.id]["validado"] = FilunaPerfisFabricante::resumo(*item);
    }
    return m;
}

json opcional(const std::optional<std::int64_t>& v) { return v ? json(*v) : json(); }

F::FimTrabalho fim_de_texto(const std::string& s)
{
    if (s == "concluido")
        return F::FimTrabalho::Concluido;
    if (s == "cancelado")
        return F::FimTrabalho::Cancelado;
    if (s == "falhou")
        return F::FimTrabalho::Falhou;
    throw std::invalid_argument("fim inválido: use concluido, cancelado ou falhou");
}

std::string agora_menos_dias(int dias)
{
    std::time_t t = std::time(nullptr) - static_cast<std::time_t>(dias) * 86400;
    std::tm     tm{};
#ifdef _WIN32
    gmtime_s(&tm, &t);
#else
    gmtime_r(&t, &tm);
#endif
    char buf[32];
    std::strftime(buf, sizeof(buf), "%Y-%m-%dT%H:%M:%SZ", &tm);
    return buf;
}

void avisar_telas() { FilunaPanel::broadcast("estoque"); }

// Situação do arquivo do produto: "aqui" (abre), "ausente" (não está no caminho) ou "outro_pc".
json arquivo_json(F::FilunaDb& db, const std::string& produto_id)
{
    const auto a = produto_id.empty() ? std::nullopt : db.arquivo_do_produto(produto_id);
    if (!a)
        return json();
    std::string situacao = "outro_pc";
    if (a->pc_id == db.id_do_computador())
        situacao = boost::filesystem::exists(a->caminho) ? "aqui" : "ausente";
    return json{{"nome", a->nome}, {"situacao", situacao}};
}

} // namespace

namespace impressoes { json acao(const std::string& nome, const json& d); }

std::optional<json> filuna_dados_acao(const std::string& acao, const json& d)
{
    static const char* const PREFIXOS[] = {"estoque.", "bobina.", "historico.", "trabalho.", "produto.", "painel.", "previsao.", "manutencao.", "sync.", "arquivo.", "versoes.", "impressoes."};
    if (std::none_of(std::begin(PREFIXOS), std::end(PREFIXOS), [&acao](const char* p) { return acao.rfind(p, 0) == 0; }))
        return std::nullopt;

    if (acao.rfind("impressoes.", 0) == 0)
        return impressoes::acao(acao, d);
    F::FilunaDb& db = filuna_db();
    // Ações que gravam no banco: a sincronização sobe em 5 segundos (03-SERVIDOR §4).
    static const char* const GRAVAM[] = {"estoque.criar", "estoque.editar", "estoque.pesar", "estoque.arquivar", "estoque.abrir", "estoque.local",
                                         "trabalho.finalizar", "produto.unir", "manutencao.adicionar", "manutencao.registrar"};
    if (std::any_of(std::begin(GRAVAM), std::end(GRAVAM), [&acao](const char* g) { return acao == g; }))
        wxGetApp().CallAfter([] { filuna_sync_avisar(); });

    if (acao == "estoque.listar") {
        // Kobra X (ACE Gen2 com id -1, até 18/12/2026): as bobinas ficaram ligadas às entradas -3, -2, -1 e 0. A
        // unidade agora é a 0 e as entradas são 1 a 4: a mesma bobina passa para a entrada certa (N + 4).
        for (const auto& b : db.bobinas()) {
            const auto p = b.local.rfind(":slot:");
            if (b.local.rfind("impressora:", 0) != 0 || p == std::string::npos)
                continue;
            try {
                const int n = std::stoi(b.local.substr(p + 6));
                if (n >= -3 && n <= 0)
                    db.definir_local(b.id, b.local.substr(0, p + 6) + std::to_string(n + 4));
            } catch (...) {}
        }
        const auto tipos = mapa_tipos(db);
        json       lista = json::array();
        for (const auto& b : db.bobinas(d.value("incluir_arquivadas", false)))
            lista.push_back(bobina_json(b, tipos));
        json t = json::array();
        for (const auto& [id, j] : tipos)
            t.push_back(j);
        return json{{"bobinas", lista}, {"tipos", t}};
    }
    if (acao == "estoque.criar") {
        F::FilunaDb::FilamentoTipo t;
        t.marca       = d.value("marca", std::string());
        t.material    = d.value("material", std::string("PLA"));
        t.cor_nome    = d.value("cor_nome", std::string());
        t.cor_hex     = d.value("cor_hex", std::string());
        t.diametro_mm = d.value("diametro_mm", 1.75);
        t.preset_orca = d.value("preset_orca", std::string());
        const double capacidade = d.value("capacidade_g", 1000.);
        const double tara       = d.value("tara_g", 0.);
        // Preço digitado por kg (R$); o banco guarda o preço da bobina em centavos (02-DADOS §9).
        const std::int64_t preco = static_cast<std::int64_t>(std::llround(d.value("preco_kg", 0.) * 100. * capacidade / 1000.));
        const std::string  tipo  = db.tipo_igual_ou_novo(t);
        json ids = json::array();
        if (d.value("usada", false)) {
            ids.push_back(db.cadastrar_bobina_usada(tipo, capacidade, tara, d.value("restante_g", capacidade), d.value("estimado", false), preco));
        } else {
            for (const auto& id : db.cadastrar_bobinas(tipo, std::max(1, d.value("quantidade", 1)), capacidade, tara, preco,
                                                       d.value("comprada_em", std::string())))
                ids.push_back(id);
        }
        // Cadastro rápido na impressora: o tipo já sai ligado ao perfil certo (Silk, Matte, PLA+, HF…) para ela.
        if (d.value("resolver_perfil", false)) {
            const std::string dev = d.value("dev_id", std::string());
            wxGetApp().CallAfter([tipo, dev] { FilunaPerfilBobina::preencher_tipo(tipo, dev); });
        }
        avisar_telas();
        return json{{"ids", ids}, {"tipo", tipo}};
    }
    const std::string id = d.value("id", std::string());
    if (acao == "estoque.editar") {
        // Meu espaço › Filamentos › Editar: tipo (marca, material, cor), capacidade, preço e data da compra. O restante e
        // os eventos ficam como estão (o peso continua pelo Pesar).
        const auto b = db.bobina(id);
        if (!b)
            throw std::runtime_error(Filuna::tr("Bobina não encontrada no estoque."));
        const auto atual = db.tipo(b->filamento_tipo_id);
        F::FilunaDb::FilamentoTipo t;
        if (atual)
            t = *atual;
        t.marca    = d.value("marca", t.marca);
        t.material = d.value("material", t.material);
        t.cor_nome = d.value("cor_nome", t.cor_nome);
        t.cor_hex  = d.value("cor_hex", t.cor_hex);
        if (t.material.empty())
            throw std::runtime_error(Filuna::tr("Escolha o material."));
        const double capacidade = d.value("capacidade_g", b->capacidade_g);
        if (capacidade <= 0.)
            throw std::runtime_error(Filuna::tr("Informe o peso de filamento da bobina."));
        // valor pago pela bobina (R$); o banco guarda em centavos
        const std::int64_t preco = d.contains("preco") ? static_cast<std::int64_t>(std::llround(std::max(0., d.value("preco", 0.)) * 100.)) : b->preco_centavos;
        // igual sem diferenciar maiúsculas, como tipo_igual_ou_novo
        const bool mesmo = atual && minusculas(atual->marca) == minusculas(t.marca) && minusculas(atual->material) == minusculas(t.material) &&
                           minusculas(atual->cor_nome) == minusculas(t.cor_nome) && minusculas(atual->cor_hex) == minusculas(t.cor_hex);
        if (!mesmo)
            t.preset_orca.clear(); // marca, tipo ou cor novos: o perfil é refeito pela regra da bobina
        if (atual && (minusculas(atual->marca) != minusculas(t.marca) || minusculas(atual->material) != minusculas(t.material))) {
            t.nome_produto.clear(); // eram do produto antigo
            t.densidade_g_cm3 = 0.;
        }
        const std::string tipo = mesmo ? b->filamento_tipo_id : db.tipo_igual_ou_novo(t);
        db.editar_bobina(id, tipo, capacidade, preco, d.value("comprada_em", b->comprada_em));
        if (tipo != b->filamento_tipo_id)
            FilunaPerfilBobina::tipo_mudou(id);
        avisar_telas();
        return json{{"tipo", tipo}};
    }
    if (acao == "estoque.pesar") {
        db.pesar_bobina(id, d.value("peso_g", 0.));
        avisar_telas();
        return json::object();
    }
    if (acao == "estoque.arquivar") {
        db.descartar_bobina(id, d.value("obs", std::string()));
        avisar_telas();
        return json::object();
    }
    if (acao == "estoque.abrir") {
        db.abrir_bobina(id);
        avisar_telas();
        return json::object();
    }
    if (acao == "estoque.local") {
        const std::string local = d.value("local", std::string());
        db.definir_local(id, local);
        FilunaPerfilBobina::bobina_ligada(id, local); // o filamento daquela entrada passa a ser o da bobina
        avisar_telas();
        return json::object();
    }
    if (acao == "estoque.ultimo_uso") {
        // Para a pergunta "É esta bobina?" ao colocar um filamento: em que impressora e entrada ela estava e a
        // última impressão que a usou (nome, impressora e quando).
        std::map<std::string, std::string> nome_imp;
        for (const auto& i : db.impressoras())
            nome_imp[i.id] = i.nome;
        std::map<std::string, const F::FilunaDb::TrabalhoLista*> por_id;
        const auto trabalhos = db.trabalhos(300);
        for (const auto& t : trabalhos)
            por_id[t.id] = &t;
        json saida = json::object();
        for (const auto& bid : d.value("ids", json::array())) {
            if (!bid.is_string())
                continue;
            const auto b = db.bobina(bid.get<std::string>());
            if (!b)
                continue;
            json j = json::object();
            const std::string pre = "impressora:";
            if (b->local.rfind(pre, 0) == 0) {
                const auto fim = b->local.find(":slot:");
                const std::string cad = b->local.substr(pre.size(), fim == std::string::npos ? std::string::npos : fim - pre.size());
                j["impressora"] = nome_imp.count(cad) ? nome_imp[cad] : std::string();
                if (fim != std::string::npos)
                    j["entrada"] = b->local.substr(fim + 6);
            }
            const auto eventos = db.eventos_da_bobina(b->id);
            for (auto it = eventos.begin(); it != eventos.end(); ++it) { // o mais novo primeiro
                if (it->tipo != "consumo" || it->trabalho_id.empty())
                    continue;
                if (const auto t = por_id.find(it->trabalho_id); t != por_id.end()) {
                    j["impressao"]            = t->second->produto_nome;
                    j["impressao_impressora"] = t->second->impressora_nome;
                    j["quando"]               = t->second->terminado_em.empty() ? it->criado_em : t->second->terminado_em;
                }
                break;
            }
            saida[b->id] = j;
        }
        return saida;
    }
    if (acao == "bobina.eventos") {
        json l = json::array();
        for (const auto& e : db.eventos_da_bobina(id))
            l.push_back({{"id", e.id}, {"tipo", e.tipo}, {"delta_g", e.delta_g}, {"estimado", e.estimado}, {"quando", e.criado_em},
                         {"trabalho_id", e.trabalho_id}, {"obs", e.obs}});
        return json{{"eventos", l}};
    }
    if (acao == "bobina.etiqueta") {
        const auto b = db.bobina(id);
        if (!b)
            throw std::runtime_error("bobina não encontrada");
        const auto t = db.tipo(b->filamento_tipo_id);
        return json{{"codigo", b->codigo},
                    {"titulo", t ? t->material + " " + t->cor_nome : std::string()},
                    {"marca", t ? t->marca : std::string()},
                    {"cor_hex", t ? t->cor_hex : std::string()},
                    {"capacidade_g", b->capacidade_g},
                    // FLN-<id>: o mesmo texto que o app Filuna lê. A bobina vai para o servidor com este id,
                    // então a etiqueta impressa antes da sincronização continua valendo depois.
                    {"qr", "FLN-" + b->id}};
    }
    if (acao == "historico.listar") {
        json l = json::array();
        for (const auto& t : db.trabalhos(d.value("limite", 100)))
            l.push_back({{"id", t.id},
                         {"produto_id", t.produto_id},
                         {"produto", t.produto_nome},
                         {"impressora", t.impressora_nome},
                         {"estado", t.estado},
                         {"criado_em", t.criado_em},
                         {"terminado_em", t.terminado_em},
                         {"tempo_previsto_s", opcional(t.tempo_previsto_s)},
                         {"tempo_real_s", opcional(t.tempo_real_s)},
                         {"camadas_total", t.camadas_total ? json(*t.camadas_total) : json()},
                         {"previsto_g", t.previsto_g},
                         {"real_g", t.real_g},
                         {"estimado", t.estimado},
                         {"bobinas", t.bobinas},
                         {"arquivo", arquivo_json(db, t.produto_id)}});
        return json{{"trabalhos", l}};
    }
    if (acao == "trabalho.finalizar") {
        const F::FimTrabalho fim = fim_de_texto(d.value("fim", std::string()));
        std::optional<int>    camada, total;
        std::optional<double> progresso, resposta;
        if (d.contains("camada") && d["camada"].is_number()) camada = d["camada"].get<int>();
        if (d.contains("camadas_total") && d["camadas_total"].is_number()) total = d["camadas_total"].get<int>();
        if (d.contains("progresso") && d["progresso"].is_number()) progresso = d["progresso"].get<double>();
        if (d.contains("fracao") && d["fracao"].is_number()) resposta = d["fracao"].get<double>();
        const auto fracao = F::fracao_impressa(fim, camada, total, progresso, resposta);
        if (!fracao)
            return json{{"pergunta", "fracao"}}; // a tela pergunta "Quanto chegou a imprimir?"
        const auto r = db.finalizar_trabalho(id, fim, *fracao, std::nullopt, camada);
        avisar_telas();
        return json{{"tempo_real_s", r.tempo_real_s}, {"eventos", static_cast<int>(r.eventos.size())}};
    }
    if (acao == "produto.listar") {
        json l = json::array();
        for (const auto& p : db.produtos())
            l.push_back({{"id", p.id}, {"nome", p.nome}, {"concluidos", p.concluidos}, {"gramas", p.gramas}});
        return json{{"produtos", l}};
    }
    if (acao == "produto.lucro") {
        json l = json::array();
        for (const auto& p : db.lucro_produtos()) {
            if (p.concluidos == 0)
                continue;
            const double custo_peca = p.pecas > 0 ? p.custo_filamento_centavos / p.pecas : 0.;
            json         x          = {{"id", p.id}, {"nome", p.nome}, {"concluidos", p.concluidos}, {"pecas", p.pecas}, {"gramas", p.gramas},
                                       {"tempo_s", p.tempo_s}, {"custo_filamento_centavos", std::llround(p.custo_filamento_centavos)},
                                       {"custo_peca_centavos", std::llround(custo_peca)},
                                       {"preco_venda_centavos", p.preco_venda_centavos ? json(*p.preco_venda_centavos) : json()}};
            if (p.preco_venda_centavos) {
                x["lucro_peca_centavos"]  = std::llround(*p.preco_venda_centavos - custo_peca);
                x["lucro_total_centavos"] = std::llround((*p.preco_venda_centavos - custo_peca) * p.pecas);
            }
            l.push_back(x);
        }
        return json{{"produtos", l}};
    }
    if (acao == "produto.preco") {
        std::optional<std::int64_t> c;
        if (d.contains("centavos") && d["centavos"].is_number())
            c = d["centavos"].get<std::int64_t>();
        db.definir_preco_venda(id, c);
        return json{{"ok", true}};
    }
    if (acao == "produto.unir") {
        db.unir_produtos(d.value("de", std::string()), d.value("para", std::string()));
        return json::object();
    }
    if (acao == "painel.resumo") {
        const int  dias = std::max(1, d.value("dias", 30));
        const auto w    = db.desperdicio(agora_menos_dias(dias), agora_menos_dias(-1));
        json       top  = json::array();
        for (const auto& p : db.produtos())
            if (p.concluidos > 0 && top.size() < 5)
                top.push_back({{"nome", p.nome}, {"concluidos", p.concluidos}, {"gramas", p.gramas}});
        return json{{"dias", dias},
                    {"desperdicio_g", w.desperdicio_g},
                    {"consumo_g", w.consumo_total_g},
                    {"taxa", w.taxa ? json(*w.taxa) : json()},
                    {"produtos", top},
                    {"pendentes_sync", db.pendentes_sincronizacao()}};
    }
    if (acao == "previsao.filamentos") {
        json l = json::array();
        for (const auto& t : db.tipos()) {
            const auto p = db.previsao_tipo(t.id, d.value("limite_dias", 7.));
            l.push_back({{"tipo", tipo_json(t)},
                         {"dados_suficientes", p.dados_suficientes},
                         {"sem_consumo", p.sem_consumo},
                         {"media_diaria_g", p.media_diaria_g},
                         {"dias_de_estoque", p.dias_de_estoque},
                         {"falta_g", p.falta_g},
                         {"alerta", p.alerta}});
        }
        return json{{"previsoes", l}};
    }
    if (acao == "manutencao.listar") {
        json l = json::array();
        for (const auto& imp : db.impressoras()) {
            json regras = json::array();
            for (const auto& r : db.manutencao(imp.id))
                regras.push_back({{"id", r.id},
                                  {"nome", r.nome},
                                  {"intervalo_h", r.intervalo_h},
                                  {"feito_ate_h", r.feito_ate_h},
                                  {"usado_h", r.estado.usado_h},
                                  {"faltam_h", r.estado.faltam_h},
                                  {"situacao", F::situacao_manutencao_texto(r.estado.situacao)}});
            l.push_back({{"id", imp.id}, {"nome", imp.nome}, {"horas", imp.horas}, {"regras", regras}});
        }
        return json{{"impressoras", l}};
    }
    if (acao == "manutencao.adicionar") {
        const std::string r = db.adicionar_regra_manutencao(d.value("impressora_id", std::string()), d.value("nome", std::string()),
                                                            d.value("intervalo_h", 100.), d.value("feito_ate_h", 0.));
        return json{{"id", r}};
    }
    if (acao == "manutencao.registrar") {
        db.registrar_manutencao_feita(id, d.value("obs", std::string()));
        return json::object();
    }
    if (acao == "arquivo.abrir" || acao == "arquivo.localizar") {
        const auto a = db.arquivo_do_produto(d.value("produto_id", std::string()));
        if (!a)
            throw std::runtime_error("Este produto não tem arquivo ligado.");
        std::string caminho = a->caminho;
        if (acao == "arquivo.localizar") {
            wxFileDialog dlg(wxGetApp().mainframe, _L("Locate file"), wxEmptyString, from_u8(a->nome),
                             "3MF, STL, OBJ, STEP (*.3mf;*.stl;*.obj;*.step;*.stp)|*.3mf;*.3MF;*.stl;*.STL;*.obj;*.OBJ;*.step;*.STEP;*.stp;*.STP",
                             wxFD_OPEN | wxFD_FILE_MUST_EXIST);
            if (dlg.ShowModal() != wxID_OK)
                return json{{"aberto", false}};
            caminho = into_u8(dlg.GetPath());
            const std::string sha = F::sha256_de_arquivo(caminho);
            if (!a->sha256.empty() && sha != a->sha256 &&
                wxMessageDialog(wxGetApp().mainframe, _L("This file is different from the original one. Use it anyway?"), _L("Locate file"),
                                wxYES_NO | wxNO_DEFAULT | wxICON_QUESTION).ShowModal() != wxID_YES)
                return json{{"aberto", false}};
            db.relocalizar_arquivo(a->id, caminho);
            filuna_sync_avisar();
        } else if (a->pc_id != db.id_do_computador() || !boost::filesystem::exists(caminho)) {
            if (a->pc_id == db.id_do_computador())
                db.marcar_arquivo_ausente(a->id);
            return json{{"aberto", false}, {"situacao", a->pc_id == db.id_do_computador() ? "ausente" : "outro_pc"}};
        }
        wxGetApp().CallAfter([caminho] {
            Plater* plater = wxGetApp().plater();
            if (boost::filesystem::path(caminho).extension().string() == ".3mf")
                plater->load_project(from_u8(caminho));
            else
                plater->load_files(std::vector<boost::filesystem::path>{boost::filesystem::path(caminho)});
        });
        return json{{"aberto", true}};
    }
    if (acao == "versoes.listar") {
        // Identificação dos motores internos (FilunaVersoes.hpp): o suporte e a atualização por
        // pacotes usam estes ids e versões.
        json motores = json::array();
        for (const auto& m : F::motores_filuna())
            motores.push_back({{"id", m.id}, {"nome", m.nome}, {"versao", m.versao}});
        json recursos = json::object();
        for (const auto& [rid, rver] : F::Recursos::instalados((boost::filesystem::path(data_dir()) / "filuna" / "recursos").string()))
            recursos[rid] = rver;
        return json{{"produto", "Filuna Slicer"},
                    {"versao", F::VERSAO_FILUNA_SLICER},
                    {"base_orca", SoftFever_VERSION},
                    {"esquema_banco", db.versao_esquema()},
                    {"motores", motores},
                    {"recursos", recursos}};
    }
    if (acao == "sync.estado") {
        const FilunaSync::Estado e = FilunaSync::instancia().estado();
        return json{{"pendentes", db.pendentes_sincronizacao()}, {"ligado", e.ligado}, {"rev", e.rev},
                    {"ultimo_ok", e.ultimo_ok}, {"ultimo_erro", e.ultimo_erro}};
    }
    if (acao == "sync.agora") {
        filuna_sync_avisar();
        return json::object();
    }
    throw std::invalid_argument("ação de dados desconhecida: " + acao);
}

// --- Confirmar bobinas -------------------------------------------------------------------------------

namespace {

struct FilamentoUsado
{
    int         indice_filamento = 0; // índice do filamento no projeto (0 = primeiro)
    std::string preset;
    std::string material, cor_hex;
    double      gramas = 0., purga_g = 0.;
};

// Resumo da mesa atual a partir do fatiamento (mesmos números que o G-code exportado).
std::vector<FilamentoUsado> filamentos_do_fatiamento(std::optional<std::int64_t>& tempo_s)
{
    std::vector<FilamentoUsado> out;
    Plater*        plater = wxGetApp().plater();
    PresetBundle*  bundle = wxGetApp().preset_bundle;
    if (plater == nullptr || bundle == nullptr)
        return out;
    PartPlate* plate = plater->get_partplate_list().get_curr_plate();
    if (plate == nullptr || !plate->is_slice_result_valid() || plate->get_slice_result() == nullptr)
        return out;
    const auto& stats = plate->get_slice_result()->print_statistics;
    std::map<size_t, std::pair<double, double>> volumes; // filamento → (total mm³, torre mm³)
    for (const auto* m : {&stats.model_volumes_per_extruder, &stats.support_volumes_per_extruder})
        for (const auto& [id, v] : *m)
            volumes[id].first += v;
    for (const auto& [id, v] : stats.wipe_tower_volumes_per_extruder) {
        volumes[id].first += v;
        volumes[id].second += v;
    }
    for (const auto& [id, v] : volumes) {
        if (v.first <= 0.)
            continue;
        FilamentoUsado f;
        f.indice_filamento = static_cast<int>(id);
        double densidade   = 1.24;
        if (id < bundle->filament_presets.size()) {
            f.preset = bundle->filament_presets[id];
            if (const Preset* p = bundle->filaments.find_preset(f.preset)) {
                if (const auto* o = p->config.option<ConfigOptionFloats>("filament_density"); o && !o->values.empty() && o->values.front() > 0.)
                    densidade = o->values.front();
                if (const auto* o = p->config.option<ConfigOptionStrings>("filament_type"); o && !o->values.empty())
                    f.material = o->values.front();
            }
        }
        if (const auto* cores = bundle->project_config.option<ConfigOptionStrings>("filament_colour"); cores && id < cores->values.size())
            f.cor_hex = cores->values[id];
        f.gramas  = v.first * densidade / 1000.;
        f.purga_g = v.second * densidade / 1000.;
        out.push_back(f);
    }
    const float t = stats.modes[static_cast<size_t>(PrintEstimatedStatistics::ETimeMode::Normal)].time;
    if (t > 0.f)
        tempo_s = static_cast<std::int64_t>(std::llround(t));
    return out;
}

std::string tipo_para(const F::FilunaDb& db, const FilamentoUsado& f)
{
    const auto tipos = db.tipos();
    for (const auto& t : tipos)
        if (!t.preset_orca.empty() && t.preset_orca == f.preset)
            return t.id;
    for (const auto& t : tipos)
        if (minusculas(t.material) == minusculas(f.material) && !f.cor_hex.empty() && minusculas(t.cor_hex) == minusculas(f.cor_hex))
            return t.id;
    for (const auto& t : tipos)
        if (minusculas(t.material) == minusculas(f.material))
            return t.id;
    return {};
}

class ConfirmarBobinasDialog : public wxDialog
{
public:
    ConfirmarBobinasDialog(wxWindow* parent, const std::vector<FilamentoUsado>& usados, const std::vector<F::FilunaDb::Bobina>& bobinas,
                           const std::map<std::string, std::string>& nomes, const std::vector<std::string>& sugestoes)
        : wxDialog(parent, wxID_ANY, _L("Confirm spools"), wxDefaultPosition, wxDefaultSize, wxDEFAULT_DIALOG_STYLE)
        , m_bobinas(bobinas)
    {
        auto* raiz = new wxBoxSizer(wxVERTICAL);
        // TRN Dialog shown after exporting or sending a print, before the stock is updated.
        raiz->Add(new wxStaticText(this, wxID_ANY, _L("Which spool will each filament come from? The stock is updated when the print ends.")), 0,
                  wxALL, FromDIP(16));
        auto* grade = new wxFlexGridSizer(2, FromDIP(8), FromDIP(12));
        grade->AddGrowableCol(1);
        wxArrayString opcoes;
        opcoes.Add(_L("Do not take from any spool"));
        for (const auto& b : bobinas) {
            const auto it = nomes.find(b.filamento_tipo_id);
            // TRN Spool option: %1% code, %2% material and colour, %3% grams left.
            opcoes.Add(format_wxstr(_L("%1% · %2% · %3% g left"), b.codigo, it != nomes.end() ? it->second : std::string(),
                                    static_cast<int>(std::lround(b.restante_g))));
        }
        for (std::size_t i = 0; i < usados.size(); ++i) {
            // TRN %1% filament number in the project, %2% filament preset, %3% grams for this print.
            grade->Add(new wxStaticText(this, wxID_ANY, format_wxstr(_L("Filament %1% (%2%) — %3% g"), usados[i].indice_filamento + 1, usados[i].preset,
                                                                     static_cast<int>(std::lround(usados[i].gramas)))),
                       0, wxALIGN_CENTER_VERTICAL);
            auto* escolha = new wxChoice(this, wxID_ANY, wxDefaultPosition, wxSize(FromDIP(360), -1), opcoes);
            int   sel     = 0;
            for (std::size_t k = 0; k < bobinas.size(); ++k)
                if (bobinas[k].id == sugestoes[i])
                    sel = static_cast<int>(k) + 1;
            escolha->SetSelection(sel);
            grade->Add(escolha, 1, wxEXPAND);
            m_escolhas.push_back(escolha);
        }
        raiz->Add(grade, 0, wxEXPAND | wxLEFT | wxRIGHT, FromDIP(16));
        auto* botoes = new wxBoxSizer(wxHORIZONTAL);
        botoes->AddStretchSpacer();
        botoes->Add(new wxButton(this, wxID_CANCEL, _L("Do not record this print")), 0, wxRIGHT, FromDIP(8));
        auto* ok = new wxButton(this, wxID_OK, _L("Confirm"));
        ok->SetDefault();
        botoes->Add(ok);
        raiz->Add(botoes, 0, wxEXPAND | wxALL, FromDIP(16));
        SetSizerAndFit(raiz);
        CentreOnParent();
        wxGetApp().UpdateDlgDarkUI(this);
    }

    // Bobina escolhida por filamento ('' = não descontar).
    std::vector<std::string> escolhidas() const
    {
        std::vector<std::string> out;
        for (const wxChoice* c : m_escolhas) {
            const int s = c->GetSelection();
            out.push_back(s > 0 ? m_bobinas[static_cast<std::size_t>(s - 1)].id : std::string());
        }
        return out;
    }

private:
    std::vector<F::FilunaDb::Bobina> m_bobinas;
    std::vector<wxChoice*>           m_escolhas;
};

} // namespace

void filuna_registrar_envio(wxWindow* parent)
{
    try {
        F::FilunaDb& db      = filuna_db();
        const auto   bobinas = db.bobinas();
        if (bobinas.empty())
            return; // estoque não usado: nada a perguntar
        std::optional<std::int64_t> tempo_s;
        const auto                  usados = filamentos_do_fatiamento(tempo_s);
        if (usados.empty())
            return;

        std::map<std::string, std::string> nomes;
        for (const auto& t : db.tipos())
            nomes[t.id] = t.material + " " + t.cor_nome + (t.marca.empty() ? std::string() : " (" + t.marca + ")");
        std::vector<std::string> sugestoes;
        for (const auto& f : usados) {
            const std::string tipo = tipo_para(db, f);
            const auto        s    = tipo.empty() ? std::nullopt : db.sugerir_bobina(tipo, std::string());
            sugestoes.push_back(s ? *s : std::string());
        }

        ConfirmarBobinasDialog dlg(parent, usados, bobinas, nomes, sugestoes);
        if (dlg.ShowModal() != wxID_OK)
            return;
        const auto escolhidas = dlg.escolhidas();

        Plater*           plater = wxGetApp().plater();
        const std::string assinatura = F::assinatura_do_modelo(plater->model());
        std::string       nome_produto = into_u8(plater->get_project_name());
        if (nome_produto.empty() && !plater->model().objects.empty())
            nome_produto = plater->model().objects.front()->name;
        const std::string produto = assinatura.empty() ? std::string() : db.produto_por_assinatura(assinatura, nome_produto);
        // Vínculo com o arquivo do projeto (ou do primeiro modelo): só caminho, nome, tamanho e SHA-256.
        std::string arquivo = into_u8(plater->get_project_filename(".3mf"));
        if ((arquivo.empty() || !boost::filesystem::exists(arquivo)) && !plater->model().objects.empty())
            arquivo = plater->model().objects.front()->input_file;
        if (!produto.empty() && !arquivo.empty() && boost::filesystem::exists(arquivo)) {
            F::FilunaDb::ArquivoLocal a;
            a.caminho       = arquivo;
            a.nome          = boost::filesystem::path(arquivo).filename().string();
            a.tamanho_bytes = static_cast<std::int64_t>(boost::filesystem::file_size(arquivo));
            a.sha256        = F::sha256_de_arquivo(arquivo);
            db.vincular_arquivo_produto(produto, db.registrar_arquivo(a));
        }

        std::string impressora_nome = wxGetApp().preset_bundle->physical_printers.get_selected_printer_name();
        if (impressora_nome.empty())
            impressora_nome = wxGetApp().preset_bundle->printers.get_edited_preset().name;
        // 2.5.110: com uma impressora conectada no Dispositivo e já cadastrada, o trabalho vai para ela (antes criava uma
        // impressora com o nome do perfil, que aparecia "desligada" no Dispositivo)
        std::string impressora;
        if (DeviceManager* dev = wxGetApp().getDeviceManager())
            if (MachineObject* o = dev->get_selected_machine(); o != nullptr && o->is_online())
                impressora = FilunaDispositivos::cadastro_de(o->get_dev_id());
        if (impressora.empty())
            impressora = db.impressora_por_nome(impressora_nome);

        F::GcodeResumo resumo;
        for (const auto& f : usados) {
            resumo.filamento_g.push_back(f.gramas);
            resumo.purga_g.push_back(f.purga_g);
        }
        resumo.tempo_previsto_s = tempo_s;
        const std::string trabalho = db.criar_trabalho(produto, impressora, resumo);
        for (std::size_t i = 0; i < escolhidas.size(); ++i)
            if (!escolhidas[i].empty())
                db.confirmar_bobina(trabalho, static_cast<int>(i), escolhidas[i]);
        db.marcar_estado(trabalho, "enviado");
        avisar_telas();
        filuna_sync_avisar();
    } catch (const std::exception& e) {
        BOOST_LOG_TRIVIAL(error) << "Filuna: registrar envio: " << e.what();
    }
}

namespace {

// Material base: "PLA Silk", "PLA+" e "pla-cf" são PLA; a impressora quase sempre só diz o base.
std::string material_base(std::string m)
{
    std::transform(m.begin(), m.end(), m.begin(), [](unsigned char c) { return char(std::toupper(c)); });
    std::size_t n = 0;
    while (n < m.size() && std::isalpha(static_cast<unsigned char>(m[n])))
        ++n;
    m.resize(n);
    return m == "NYLON" ? std::string("PA") : m;
}

// Cores parecidas (distância RGB < 60, a mesma régua da tela Dispositivo).
bool cores_perto(std::string a, std::string b)
{
    const auto rgb = [](std::string c, int out[3]) {
        c.erase(std::remove(c.begin(), c.end(), '#'), c.end());
        if (c.size() < 6)
            return false;
        try {
            for (int k = 0; k < 3; ++k)
                out[k] = std::stoi(c.substr(k * 2, 2), nullptr, 16);
        } catch (...) {
            return false;
        }
        return true;
    };
    int x[3], y[3];
    if (!rgb(std::move(a), x) || !rgb(std::move(b), y))
        return false;
    const double d = std::sqrt(double((x[0] - y[0]) * (x[0] - y[0]) + (x[1] - y[1]) * (x[1] - y[1]) + (x[2] - y[2]) * (x[2] - y[2])));
    return d < 60.;
}

} // namespace

bool filuna_entrada_tem_mesma_bobina(const std::string& dev_id, int entrada, const std::string& material, const std::string& cor_hex)
{
    try {
        F::FilunaDb&      db    = filuna_db();
        const std::string cad   = FilunaDispositivos::cadastro_de(dev_id);
        if (cad.empty())
            return false;
        const std::string local = "impressora:" + cad + ":slot:" + std::to_string(entrada);
        std::map<std::string, F::FilunaDb::TipoCadastrado> tipos;
        for (const auto& t : db.tipos())
            tipos[t.id] = t;
        for (const auto& b : db.bobinas())
            if (b.local == local) {
                const auto t = tipos.find(b.filamento_tipo_id);
                return t != tipos.end() && material_base(t->second.material) == material_base(material) && cores_perto(t->second.cor_hex, cor_hex);
            }
    } catch (const std::exception& e) {
        BOOST_LOG_TRIVIAL(warning) << "Filuna estoque: conferir bobina da entrada: " << e.what();
    }
    return false;
}

// ---------------------------------------------------------------------------------------------------------------
// Homologação automática (regra do dono, 06/12/2026): cada impressão que sai do Filuna guarda as medidas do
// fatiamento; quando termina, o Filuna manda ao site SÓ se o cliente ligou "Ajudar a homologar impressoras" na conta
// (desligado de fábrica). O servidor só observa; nada aqui comanda a impressora. Sem resposta do site, fica guardado e
// vai na próxima impressão que terminar. Arquivo: <dados>/filuna/homologacao-pendentes.json.
namespace homolog {

std::mutex& mtx()
{
    static std::mutex m;
    return m;
}

boost::filesystem::path arquivo()
{
    return boost::filesystem::path(data_dir()) / "filuna" / "homologacao-pendentes.json";
}

json ler()
{
    boost::nowide::ifstream f(arquivo().string());
    if (!f)
        return json::object();
    const json j = json::parse(f, nullptr, false);
    return j.is_object() ? j : json::object();
}

void gravar(const json& j)
{
    boost::system::error_code ec;
    boost::filesystem::create_directories(arquivo().parent_path(), ec);
    boost::nowide::ofstream f(arquivo().string());
    if (f)
        f << j.dump();
}

// Medidas da mesa fatiada agora (as mesmas do G-code que vai para a impressora).
json medidas(const std::vector<FilamentoUsado>& usados)
{
    json m = json::object();
    PresetBundle* bundle = wxGetApp().preset_bundle;
    Plater*       plater = wxGetApp().plater();
    if (bundle == nullptr || plater == nullptr)
        return m;
    const Preset& impressora = bundle->printers.get_edited_preset();
    m["modelo"]        = impressora.config.has("printer_model") ? impressora.config.opt_string("printer_model") : impressora.name;
    m["perfil"]        = impressora.name;
    m["perfil_versao"] = impressora.vendor != nullptr ? impressora.vendor->config_version.to_string() : std::string();
    const DynamicPrintConfig& proc = bundle->prints.get_edited_preset().config;
    const double altura = proc.has("layer_height") ? proc.opt_float("layer_height") : 0.;
    int    cores = 0, bico = 0;
    double gramas = 0.;
    for (const auto& f : usados) {
        ++cores;
        gramas += f.gramas;
        if (const Preset* p = bundle->filaments.find_preset(f.preset))
            if (const auto* o = p->config.option<ConfigOptionInts>("nozzle_temperature"); o != nullptr && !o->values.empty())
                bico = std::max(bico, o->values.front());
    }
    bool suporte = false;
    if (PartPlate* plate = plater->get_partplate_list().get_curr_plate();
        plate != nullptr && plate->is_slice_result_valid() && plate->get_slice_result() != nullptr)
        for (const auto& [id, v] : plate->get_slice_result()->print_statistics.support_volumes_per_extruder)
            if (v > 0.)
                suporte = true;
    m["suporte"]       = suporte;                   // suporte de verdade no G-code, não só a opção ligada
    m["trocas"]        = cores > 1 ? cores - 1 : 0; // pelo menos uma troca por cor a mais
    m["metricas"]      = {{"altura_camada", altura}, {"temp_bico", bico}, {"filamento_g", gramas}, {"cores", cores}};
    m["filuna_versao"] = std::string(SLIC3R_VERSION);
    return m;
}

void guardar(const std::string& trabalho, const std::string& dev_id, const std::vector<FilamentoUsado>& usados)
{
    json m = medidas(usados);
    if (m.empty())
        return;
    m["registro_id"] = trabalho;
    m["serial"]      = dev_id;
    m["maquina"]     = filuna_db().id_do_computador(); // o servidor guarda só o resumo (hash), nunca o id
    std::lock_guard<std::mutex> l(mtx());
    json j      = ler();
    j[trabalho] = m;
    gravar(j);
}

// Impressão terminou: marca o resultado e manda (em segundo plano) tudo o que já terminou, se o cliente deixou.
void terminou(const std::string& trabalho, bool concluida)
{
    {
        std::lock_guard<std::mutex> l(mtx());
        json j = ler();
        if (!j.contains(trabalho))
            return;
        j[trabalho]["resultado"] = concluida ? "concluida" : "cancelada";
        gravar(j);
    }
    AppConfig*        cfg = wxGetApp().app_config;
    const std::string tk  = cfg != nullptr ? cfg->get("filuna_token") : std::string();
    if (tk.empty())
        return;
    std::thread([tk] {
        const std::string base   = filuna_site_base() + "/api/slicer/v1";
        bool              deixou = false;
        Http::get(base + "/homologacao/permissao")
            .header("Authorization", "Bearer " + tk)
            .timeout_connect(5)
            .timeout_max(15)
            .on_complete([&](std::string b, unsigned) {
                const json r = json::parse(b, nullptr, false);
                deixou       = r.is_object() && r.value("ligada", false) && r.value("servico", false);
            })
            .perform_sync();
        std::lock_guard<std::mutex> l(mtx());
        json j = ler();
        if (!deixou) { // sem permissão: nada sai do computador e o que terminou não fica guardado
            json resto = json::object();
            for (auto& [id, m] : j.items())
                if (!m.contains("resultado"))
                    resto[id] = m;
            gravar(resto);
            return;
        }
        json resto = json::object();
        int  n     = 0;
        for (auto& [id, m] : j.items()) {
            if (!m.contains("resultado")) {
                resto[id] = m; // ainda imprimindo
                continue;
            }
            bool ok = false;
            Http::post(base + "/impressoes")
                .header("Authorization", "Bearer " + tk)
                .header("Content-Type", "application/json")
                .set_post_body(m.dump())
                .timeout_connect(5)
                .timeout_max(20)
                .on_complete([&](std::string, unsigned) { ok = true; })
                .on_error([&](std::string, std::string, unsigned st) { ok = st == 400 || st == 403; }) // recusado: não insiste
                .perform_sync();
            if (ok)
                ++n;
            else
                resto[id] = m;
        }
        gravar(resto);
        BOOST_LOG_TRIVIAL(info) << "Filuna homologação: " << n << " impressão(ões) enviadas";
    }).detach();
}

} // namespace homolog

// Minhas impressões (2.5.114): o que cada envio levou — perfis, filamentos com metros e custo, a miniatura da mesa —
// num arquivo deste computador ao lado do banco (sem mudar o esquema). A lista junta isto com o trabalho do banco.
namespace impressoes {

std::mutex& mtx()
{
    static std::mutex m;
    return m;
}

boost::filesystem::path pasta() { return boost::filesystem::path(data_dir()) / "filuna" / "impressoes"; }
boost::filesystem::path arquivo() { return pasta() / "impressoes.json"; }
boost::filesystem::path miniatura(const std::string& trabalho) { return pasta() / (trabalho + ".png"); }

json ler()
{
    boost::nowide::ifstream f(arquivo().string());
    if (!f)
        return json::object();
    const json j = json::parse(f, nullptr, false);
    return j.is_object() ? j : json::object();
}

void gravar(json j)
{
    // guarda as 500 mais novas (o id do trabalho começa pela data, então a ordem do nome é a ordem do tempo)
    if (j.size() > 500) {
        std::vector<std::string> ids;
        for (auto it = j.begin(); it != j.end(); ++it)
            ids.push_back(it.key());
        std::sort(ids.begin(), ids.end(), [&j](const std::string& a, const std::string& b) {
            return j[a].value("criado_em", std::string()) < j[b].value("criado_em", std::string());
        });
        for (std::size_t i = 0; i + 500 < ids.size(); ++i) {
            boost::system::error_code ec;
            boost::filesystem::remove(miniatura(ids[i]), ec);
            j.erase(ids[i]);
        }
    }
    boost::system::error_code ec;
    boost::filesystem::create_directories(pasta(), ec);
    const auto tmp = arquivo().string() + ".tmp";
    {
        boost::nowide::ofstream f(tmp);
        if (!f)
            return;
        f << j.dump();
    }
    boost::filesystem::rename(tmp, arquivo(), ec);
}

std::string agora_iso()
{
    std::time_t t = std::time(nullptr);
    char        b[32];
    std::strftime(b, sizeof(b), "%Y-%m-%dT%H:%M:%SZ", std::gmtime(&t));
    return b;
}

// Metros de filamento de um peso: volume = g / densidade; comprimento = volume / área do fio.
double metros(double gramas, double densidade, double diametro_mm)
{
    if (gramas <= 0. || densidade <= 0. || diametro_mm <= 0.)
        return 0.;
    const double area_mm2 = 3.14159265358979 * diametro_mm * diametro_mm / 4.;
    return gramas / densidade * 1000. / area_mm2 / 1000.;
}

void pedir_video(const std::string& trabalho, const json& ficha);
void guardar_projeto(const std::string& trabalho, const json& ficha);

void guardar(const std::string& trabalho, const std::string& dev_id, const std::vector<FilamentoUsado>& usados,
             const std::vector<std::string>& bobina_por_uso, std::optional<std::int64_t> tempo_s)
{
    PresetBundle* bundle = wxGetApp().preset_bundle;
    Plater*       plater = wxGetApp().plater();
    if (bundle == nullptr || plater == nullptr)
        return;
    F::FilunaDb& db = filuna_db();
    json         r  = json::object();
    r["criado_em"]  = agora_iso();
    r["dev_id"]     = dev_id;
    const Preset& imp = bundle->printers.get_edited_preset();
    r["impressora_modelo"] = imp.config.has("printer_model") ? imp.config.opt_string("printer_model") : std::string();
    const Preset& proc = bundle->prints.get_edited_preset();
    r["perfis"] = {{"impressora", imp.name}, {"processo", proc.name}};
    if (proc.config.has("layer_height"))
        r["altura_camada"] = proc.config.opt_float("layer_height");
    if (tempo_s)
        r["tempo_previsto_s"] = *tempo_s;
    json         fil   = json::array();
    std::int64_t total = 0;
    bool         custo_conhecido = false;
    for (std::size_t i = 0; i < usados.size(); ++i) {
        const FilamentoUsado& u = usados[i];
        double densidade = 1.24, diametro = 1.75, custo_kg = 0.;
        if (const Preset* p = bundle->filaments.find_preset(u.preset)) {
            if (const auto* o = p->config.option<ConfigOptionFloats>("filament_density"); o && !o->values.empty() && o->values.front() > 0.)
                densidade = o->values.front();
            if (const auto* o = p->config.option<ConfigOptionFloats>("filament_diameter"); o && !o->values.empty() && o->values.front() > 0.)
                diametro = o->values.front();
            if (const auto* o = p->config.option<ConfigOptionFloats>("filament_cost"); o && !o->values.empty())
                custo_kg = o->values.front();
        }
        json f = {{"indice", u.indice_filamento}, {"preset", u.preset}, {"material", u.material}, {"cor_hex", u.cor_hex},
                  {"gramas", std::round(u.gramas * 10.) / 10.}, {"purga_g", std::round(u.purga_g * 10.) / 10.},
                  {"metros", std::round(metros(u.gramas, densidade, diametro) * 100.) / 100.}};
        // custo: o preço da bobina ligada (o que o cliente pagou); sem bobina, o custo por kg do perfil do filamento
        std::optional<std::int64_t> custo;
        const std::string bid = i < bobina_por_uso.size() ? bobina_por_uso[i] : std::string();
        if (!bid.empty()) {
            f["bobina_id"] = bid;
            if (const auto b = db.bobina(bid); b && b->preco_centavos > 0 && b->capacidade_g > 0.) {
                custo       = std::llround(u.gramas * double(b->preco_centavos) / b->capacidade_g);
                f["custo_de"] = "bobina";
            }
        }
        if (!custo && custo_kg > 0.) {
            custo         = std::llround(u.gramas / 1000. * custo_kg * 100.);
            f["custo_de"] = "perfil";
        }
        if (custo) {
            f["custo_centavos"] = *custo;
            total += *custo;
            custo_conhecido = true;
        }
        fil.push_back(f);
    }
    r["filamentos"] = fil;
    if (custo_conhecido)
        r["custo_centavos"] = total;
    // miniatura: a imagem que o próprio fatiamento gerou para a mesa (não desenha nada novo)
    if (PartPlate* plate = plater->get_partplate_list().get_curr_plate(); plate != nullptr && plate->thumbnail_data.is_valid()) {
        const ThumbnailData& t    = plate->thumbnail_data;
        size_t               size = 0;
        if (void* png = tdefl_write_image_to_png_file_in_memory_ex(t.pixels.data(), t.width, t.height, 4, &size, MZ_DEFAULT_LEVEL, 1)) {
            boost::system::error_code ec;
            boost::filesystem::create_directories(pasta(), ec);
            boost::nowide::ofstream o(miniatura(trabalho).string(), std::ios::binary | std::ios::trunc);
            o.write(static_cast<const char*>(png), std::streamsize(size));
            mz_free(png);
            r["miniatura"] = true;
        }
    }
    {
        std::lock_guard<std::mutex> l(mtx());
        json j      = ler();
        j[trabalho] = r;
        gravar(j);
    }
    pedir_video(trabalho, r);
    guardar_projeto(trabalho, r);
}

// Projetos impressos guardados (2.5.116, pedido do dono depois do caso da Luara: imprimiu e não salvou o projeto).
// O projeto da Preparação vira um 3MF e vai ao servidor Filuna, que guarda cifrado (Cloudflare R2 e cópia na nuvem do
// cliente) e só devolve ao Filuna Slicer da mesma conta. Só com conta; o cliente desliga na preferência
// "filuna_guardar_projetos" = 0. Modelos do catálogo Filuna não vão (já estão no catálogo). Nunca segura o envio.
void guardar_projeto(const std::string& trabalho, const json& ficha)
{
    AppConfig*        cfg = wxGetApp().app_config;
    const std::string tk  = cfg != nullptr ? cfg->get("filuna_token") : std::string();
    Plater*           pl  = wxGetApp().plater();
    if (tk.empty() || pl == nullptr || pl->model().objects.empty() || (cfg != nullptr && cfg->get("filuna_guardar_projetos") == "0") ||
        FilunaImpressao::modelo_protegido())
        return;
    boost::system::error_code ec;
    const boost::filesystem::path dir = boost::filesystem::path(data_dir()) / "filuna" / "projetos-impressos";
    boost::filesystem::create_directories(dir, ec);
    const boost::filesystem::path arq = dir / ((trabalho.empty() ? std::string("projeto") : trabalho) + ".3mf");
    try {
        if (pl->export_3mf(arq, SaveStrategy::Silence) < 0 || !boost::filesystem::exists(arq, ec))
            return;
    } catch (const std::exception& e) {
        BOOST_LOG_TRIVIAL(warning) << "Filuna projetos: não foi possível gerar o 3MF (" << e.what() << ")";
        return;
    }
    std::string nome = std::string(pl->get_project_name().ToUTF8().data());
    if (nome.empty())
        nome = "Projeto";
    std::thread([tk, arq, nome, trabalho, impressora = ficha.value("impressora_modelo", std::string())] {
        Http::post(filuna_site_base() + "/api/slicer/v1/projetos-impressos")
            .header("Authorization", "Bearer " + tk)
            .header("Content-Type", "application/octet-stream")
            .header("X-Filuna-Nome", Http::url_encode(nome))
            .header("X-Filuna-Impressora", Http::url_encode(impressora))
            .header("X-Filuna-Trabalho", trabalho)
            .set_post_body(arq)
            .timeout_connect(10)
            .timeout_max(600)
            .on_complete([arq](std::string, unsigned st) {
                BOOST_LOG_TRIVIAL(info) << "Filuna projetos: projeto impresso guardado (" << st << ")";
                boost::system::error_code e2;
                boost::filesystem::remove(arq, e2);
            })
            .on_error([](std::string, std::string e, unsigned st) {
                BOOST_LOG_TRIVIAL(warning) << "Filuna projetos: o servidor não recebeu o projeto: " << e << " (" << st << ")";
            })
            .perform_sync();
    }).detach();
}

// Timelapse do Filuna (2.5.114): a mesa vai para o servidor montar o vídeo do estúdio desta impressão (a peça
// nascendo camada por camada, com a logo da empresa como letreiro). Só com conta; o cliente desliga na preferência
// "filuna_timelapse" = 0. Roda em segundo plano: nunca segura o envio para a impressora.
void pedir_video(const std::string& trabalho, const json& ficha)
{
    AppConfig*        cfg = wxGetApp().app_config;
    const std::string tk  = cfg != nullptr ? cfg->get("filuna_token") : std::string();
    if (tk.empty() || (cfg != nullptr && cfg->get("filuna_timelapse") == "0"))
        return;
    json peca;
    try {
        if (auto p = FilunaEstudio::acao("estudio.peca", json::object()))
            peca = *p;
    } catch (const std::exception& e) {
        BOOST_LOG_TRIVIAL(info) << "Filuna timelapse: sem a peça da mesa (" << e.what() << ")";
        return;
    }
    if (!peca.is_object() || !peca.contains("stl"))
        return;
    double gramas = 0.;
    for (const auto& f : ficha.value("filamentos", json::array()))
        gramas += f.value("gramas", 0.);
    peca["trabalho_id"] = trabalho;
    peca["gramas"]      = gramas;
    peca["tempo_s"]     = ficha.value("tempo_previsto_s", 0);
    peca["impressora"]  = ficha.value("impressora_modelo", std::string());
    std::thread([tk, corpo = peca.dump()] {
        Http::post(filuna_site_base() + "/api/slicer/v1/timelapses")
            .header("Authorization", "Bearer " + tk)
            .header("Content-Type", "application/json")
            .set_post_body(corpo)
            .timeout_connect(10)
            .timeout_max(180)
            .on_complete([](std::string, unsigned st) { BOOST_LOG_TRIVIAL(info) << "Filuna timelapse: pedido do vídeo enviado (" << st << ")"; })
            .on_error([](std::string b, std::string e, unsigned st) {
                BOOST_LOG_TRIVIAL(warning) << "Filuna timelapse: o servidor não recebeu o pedido do vídeo: " << e << " (" << st << ")";
            })
            .perform_sync();
    }).detach();
}

json miniatura_json(const std::string& trabalho)
{
    const std::string caminho = miniatura(trabalho).string();
    boost::nowide::ifstream f(caminho, std::ios::binary);
    if (!f)
        return json{{"imagem", nullptr}};
    std::string png((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    if (png.empty() || png.size() > 4 * 1024 * 1024)
        return json{{"imagem", nullptr}};
    return json{{"imagem", "data:image/png;base64," + std::string(wxBase64Encode(png.data(), png.size()).ToUTF8())}};
}

// Ações da tela Minhas impressões.
json acao(const std::string& nome, const json& d)
{
    F::FilunaDb& db = filuna_db();
    if (nome == "impressoes.miniatura")
        return miniatura_json(d.value("id", std::string()));
    if (nome == "impressoes.listar") {
        json detalhes;
        {
            std::lock_guard<std::mutex> l(mtx());
            detalhes = ler();
        }
        const auto tipos = mapa_tipos(db);
        std::map<std::string, json> bobinas;
        for (const auto& b : db.bobinas(true))
            bobinas[b.id] = bobina_json(b, tipos);
        json l = json::array();
        for (const auto& t : db.trabalhos(d.value("limite", 100))) {
            json x = {{"id", t.id},
                      {"produto_id", t.produto_id},
                      {"produto", t.produto_nome},
                      {"impressora", t.impressora_nome},
                      {"estado", t.estado},
                      {"criado_em", t.criado_em},
                      {"terminado_em", t.terminado_em},
                      {"tempo_previsto_s", t.tempo_previsto_s ? json(*t.tempo_previsto_s) : json()},
                      {"tempo_real_s", t.tempo_real_s ? json(*t.tempo_real_s) : json()},
                      {"previsto_g", t.previsto_g},
                      {"real_g", t.real_g},
                      {"estimado", t.estimado},
                      {"arquivo", arquivo_json(db, t.produto_id)}};
            json bl = json::array();
            for (const auto& id : t.bobinas)
                bl.push_back(!id.empty() && bobinas.count(id) ? bobinas[id] : json());
            x["bobinas"] = bl;
            if (detalhes.contains(t.id))
                x["detalhe"] = detalhes[t.id];
            l.push_back(x);
        }
        return json{{"impressoes", l}};
    }
    if (nome == "impressoes.comunidade_publicar") {
        // Arquivos da comunidade (19/12/2026): o projeto da Preparação vai para o site com o nome que o cliente escolheu.
        // O envio roda em segundo plano; o fim chega à tela pelo evento "comunidade.publicado".
        AppConfig*        cfg = wxGetApp().app_config;
        const std::string tk  = cfg != nullptr ? cfg->get("filuna_token") : std::string();
        Plater*           pl  = wxGetApp().plater();
        if (tk.empty())
            throw std::runtime_error("Entre na sua conta Filuna para publicar.");
        if (pl == nullptr || pl->model().objects.empty())
            throw std::runtime_error("Não há nada na Preparação. Abra o projeto lá, fatie e volte aqui.");
        if (FilunaImpressao::modelo_protegido())
            throw std::runtime_error("Modelos do catálogo Filuna não podem ser publicados na comunidade.");
        if (!d.value("licenca", false))
            throw std::runtime_error("Confirme que o arquivo é seu ou que você pode compartilhar.");
        boost::system::error_code ec;
        const boost::filesystem::path dir = boost::filesystem::path(data_dir()) / "filuna" / "comunidade";
        boost::filesystem::create_directories(dir, ec);
        const boost::filesystem::path arq = dir / ("publicar-" + std::to_string((long long) std::time(nullptr)) + ".3mf");
        if (pl->export_3mf(arq, SaveStrategy::Silence) < 0 || !boost::filesystem::exists(arq, ec))
            throw std::runtime_error("Não foi possível preparar o projeto para publicar.");
        auto campo = [&d](const char* k) { return Http::url_encode(d.value(k, std::string())); };
        std::thread([tk, arq, titulo = campo("titulo"), categoria = campo("categoria"), descricao = campo("descricao"),
                     autor = campo("autor"), material = campo("material")] {
            json fim = {{"ok", false}};
            Http::post(filuna_site_base() + "/api/slicer/v1/comunidade")
                .header("Authorization", "Bearer " + tk)
                .header("Content-Type", "application/octet-stream")
                .header("X-Filuna-Titulo", titulo)
                .header("X-Filuna-Categoria", categoria)
                .header("X-Filuna-Descricao", descricao)
                .header("X-Filuna-Autor", autor)
                .header("X-Filuna-Material", material)
                .header("X-Filuna-Licenca", "sim")
                .set_post_body(arq)
                .timeout_connect(10)
                .timeout_max(600)
                .on_complete([&fim](std::string b, unsigned) {
                    const json r = json::parse(b, nullptr, false);
                    fim          = r.is_object() ? r : json{{"ok", false}};
                })
                .on_error([&fim](std::string b, std::string e, unsigned st) {
                    const json r = json::parse(b, nullptr, false);
                    fim = {{"ok", false}, {"erro", r.is_object() && r.contains("erro") ? r["erro"] : json(st == 0 ? "Sem conexão com o site Filuna." : e)}};
                })
                .perform_sync();
            boost::system::error_code e2;
            boost::filesystem::remove(arq, e2);
            wxGetApp().CallAfter([fim] { FilunaPanel::broadcast("comunidade.publicado", fim); });
        }).detach();
        return json{{"enviando", true}};
    }
    if (nome == "impressoes.do_cofre") {
        // 2.5.116: reimprimir quando o arquivo não está neste computador — o projeto guardado no servidor Filuna
        // (cifrado; só o programa desta conta recebe) é baixado e aberto na Preparação.
        AppConfig*        cfg      = wxGetApp().app_config;
        const std::string tk       = cfg != nullptr ? cfg->get("filuna_token") : std::string();
        const std::string trabalho = d.value("trabalho", std::string());
        if (tk.empty())
            throw std::runtime_error("Entre na sua conta Filuna para abrir o projeto guardado.");
        std::string lista_corpo;
        unsigned    st = 0;
        Http::get(filuna_site_base() + "/api/slicer/v1/projetos-impressos")
            .header("Authorization", "Bearer " + tk)
            .timeout_connect(10)
            .timeout_max(30)
            .on_complete([&](std::string b, unsigned s) { lista_corpo = std::move(b); st = s; })
            .on_error([&](std::string, std::string, unsigned s) { st = s; })
            .perform_sync();
        std::string pid;
        const json  lista = st == 200 ? json::parse(lista_corpo, nullptr, false) : json();
        if (lista.is_object())
            for (const auto& p : lista.value("projetos", json::array()))
                if (p.value("trabalho_id", std::string()) == trabalho) {
                    pid = p.value("id", std::string());
                    break;
                }
        if (pid.empty() || pid.find_first_not_of("0123456789abcdef") != std::string::npos)
            return json{{"aberto", false}, {"situacao", "sem_copia"}};
        boost::system::error_code ec;
        const boost::filesystem::path arq = boost::filesystem::path(data_dir()) / "filuna" / "projetos-impressos" / (pid + ".3mf");
        boost::filesystem::create_directories(arq.parent_path(), ec);
        bool ok = false;
        Http::get(filuna_site_base() + "/api/slicer/v1/projetos-impressos/" + pid)
            .header("Authorization", "Bearer " + tk)
            .timeout_connect(10)
            .timeout_max(300)
            .on_complete([&](std::string b, unsigned s) {
                if (s != 200 || b.size() < 4 || b.compare(0, 2, "PK") != 0)
                    return;
                boost::nowide::ofstream o(arq.string(), std::ios::binary | std::ios::trunc);
                o.write(b.data(), std::streamsize(b.size()));
                ok = bool(o);
            })
            .perform_sync();
        if (!ok)
            return json{{"aberto", false}, {"situacao", "falhou"}};
        wxGetApp().CallAfter([caminho = arq.string()] { wxGetApp().plater()->load_project(from_u8(caminho)); });
        return json{{"aberto", true}};
    }
    throw std::runtime_error("Ação desconhecida: " + nome);
}

} // namespace impressoes

void filuna_estoque_envio(const std::string& dev_id, const std::map<int, int>& entrada_por_filamento)
{
    try {
        F::FilunaDb&      db  = filuna_db();
        const std::string cad = FilunaDispositivos::cadastro_de(dev_id);
        if (cad.empty())
            return; // impressora sem cadastro: não há bobinas ligadas a ela
        std::optional<std::int64_t> tempo_s;
        const auto                  usados = filamentos_do_fatiamento(tempo_s);
        if (usados.empty())
            return;
        // bobina ligada a cada entrada desta impressora ("impressora:<cadastro>:slot:N")
        std::map<int, std::string> bobina_da_entrada;
        const std::string          prefixo = "impressora:" + cad + ":slot:";
        for (const auto& b : db.bobinas())
            if (b.local.rfind(prefixo, 0) == 0)
                try {
                    bobina_da_entrada[std::stoi(b.local.substr(prefixo.size()))] = b.id;
                } catch (...) {}

        Plater*           plater       = wxGetApp().plater();
        const std::string assinatura   = F::assinatura_do_modelo(plater->model());
        std::string       nome_produto = into_u8(plater->get_project_name());
        if (nome_produto.empty() && !plater->model().objects.empty())
            nome_produto = plater->model().objects.front()->name;
        const std::string produto = assinatura.empty() ? std::string() : db.produto_por_assinatura(assinatura, nome_produto);

        F::GcodeResumo resumo;
        for (const auto& f : usados) {
            resumo.filamento_g.push_back(f.gramas);
            resumo.purga_g.push_back(f.purga_g);
        }
        resumo.tempo_previsto_s = tempo_s;
        const std::string trabalho = db.criar_trabalho(produto, cad, resumo);
        int                      ligadas = 0;
        std::vector<std::string> bobina_por_uso(usados.size());
        for (std::size_t i = 0; i < usados.size(); ++i) {
            const auto e = entrada_por_filamento.find(usados[i].indice_filamento);
            if (e == entrada_por_filamento.end())
                continue;
            const auto b = bobina_da_entrada.find(e->second);
            if (b == bobina_da_entrada.end())
                continue;
            db.confirmar_bobina(trabalho, static_cast<int>(i), b->second);
            bobina_por_uso[i] = b->second;
            ++ligadas;
        }
        db.marcar_estado(trabalho, "enviado");
        homolog::guardar(trabalho, dev_id, usados);
        try {
            impressoes::guardar(trabalho, dev_id, usados, bobina_por_uso, tempo_s);
        } catch (const std::exception& e) {
            BOOST_LOG_TRIVIAL(error) << "Filuna impressões: guardar o envio: " << e.what(); // não atrapalha a baixa do estoque
        }
        BOOST_LOG_TRIVIAL(info) << "Filuna estoque: envio registrado (" << usados.size() << " filamento(s), " << ligadas
                                << " com bobina) na impressora " << cad;
        avisar_telas();
        filuna_sync_avisar();
    } catch (const std::exception& e) {
        BOOST_LOG_TRIVIAL(error) << "Filuna estoque: registrar envio automático: " << e.what();
    }
}

void filuna_estoque_fim(const std::string& dev_id, bool concluida, double progresso)
{
    try {
        F::FilunaDb&      db  = filuna_db();
        const std::string cad = FilunaDispositivos::cadastro_de(dev_id);
        if (cad.empty())
            return;
        // o trabalho mais novo desta impressora que ainda não terminou (enviado nos últimos 3 dias)
        const std::string limite = [] {
            std::time_t t = std::time(nullptr) - 3 * 24 * 3600;
            char        b[32];
            std::strftime(b, sizeof(b), "%Y-%m-%dT%H:%M:%SZ", std::gmtime(&t));
            return std::string(b);
        }();
        std::optional<F::FilunaDb::TrabalhoLista> aberto;
        for (const auto& t : db.trabalhos(50))
            if (t.impressora_id == cad && (t.estado == "enviado" || t.estado == "imprimindo") && t.criado_em >= limite &&
                (!aberto || t.criado_em > aberto->criado_em))
                aberto = t;
        if (!aberto)
            return; // impressão que não saiu do Filuna (sem as gramas do G-code): fica sem baixa
        const F::FimTrabalho fim = concluida ? F::FimTrabalho::Concluido : F::FimTrabalho::Cancelado;
        F::FracaoImpressa    fracao;
        if (!concluida) {
            const auto f = F::fracao_impressa(fim, std::nullopt, aberto->camadas_total, progresso, std::nullopt);
            if (!f)
                return; // sem como saber quanto imprimiu: o cliente fecha pelo Histórico
            fracao = *f;
        }
        db.finalizar_trabalho(aberto->id, fim, fracao);
        homolog::terminou(aberto->id, concluida);
        BOOST_LOG_TRIVIAL(info) << "Filuna estoque: baixa automática do trabalho " << aberto->id << (concluida ? " (concluído)" : " (parado em ")
                                << (concluida ? "" : std::to_string(int(progresso)) + "%)");
        avisar_telas();
        filuna_sync_avisar();
    } catch (const std::exception& e) {
        BOOST_LOG_TRIVIAL(error) << "Filuna estoque: baixa automática: " << e.what();
    }
}

}} // namespace Slic3r::GUI
