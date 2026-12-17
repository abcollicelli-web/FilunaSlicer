#pragma once

#include "FilunaCalculos.hpp"
#include "FilunaGcodeResumo.hpp"

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

struct sqlite3;

namespace Slic3r::Filuna {

// Banco local único do Filuna (guia-v1/02-DADOS §1–§2): <data_dir>/filuna/filuna.db.
// É a única porta de acesso ao SQLite; nenhuma tela faz SQL direto. Cada gravação entra na
// fila de sincronização (sync_fila). Erros de banco viram std::runtime_error.
class FilunaDb
{
public:
    using Relogio = std::function<std::string()>; // agora em UTC ISO-8601 ("2026-11-12T21:40:00Z")

    // Abre ou cria o banco e aplica as migrações pendentes. ":memory:" serve para testes.
    static std::unique_ptr<FilunaDb> abrir(const std::string& caminho_utf8, Relogio relogio = {});
    ~FilunaDb();
    FilunaDb(const FilunaDb&)            = delete;
    FilunaDb& operator=(const FilunaDb&) = delete;

    static int versao_esquema_atual();
    int        versao_esquema() const;
    static std::string novo_uuid();
    static std::string agora_utc();

    // --- Impressoras e manutenção (§8) ---
    std::string criar_impressora(const std::string& nome, const std::string& fabricante, const std::string& modelo,
                                 const std::string& numero_serie = {}, const std::string& modulo_id = {});
    // Tira a impressora do cadastro (excluido = 1); a sincronia leva a exclusão para a conta.
    bool excluir_impressora(const std::string& id);
    // Conexão da impressora salva na conta (migração 3): o Filuna reinstalado traz a impressora de volta sozinho.
    struct ConexaoImpressora
    {
        std::string impressora_id; // id do cadastro em `impressora`
        std::string dev_id;        // id de rede (número de série, quase sempre)
        std::string nome_rede;
        std::string ip;
        std::string agente;        // printer_agent_id do programa
        std::string printer_type;
        std::string codigo;        // último código de acesso (LAN); vazio = mantém o que estava
        std::string conexao_json;  // o que a autoverificação descobriu (câmera, protocolos...); vazio = mantém
    };
    // Grava (só se mudou) e leva para a conta.
    void                           gravar_conexao(const ConexaoImpressora& c);
    std::vector<ConexaoImpressora> conexoes() const;
    // Cadastro ativo com este número de série (ou id de rede da impressora); vazio se não houver.
    std::string impressora_por_serie(const std::string& numero_serie) const;
    bool        impressora_ativa(const std::string& id) const;
    // Atualiza o cadastro (campo vazio fica como está) e leva a mudança para a conta.
    bool atualizar_impressora(const std::string& id, const std::string& nome, const std::string& fabricante,
                              const std::string& modelo, const std::string& numero_serie, const std::string& modulo_id);
    // Junta cadastros repetidos da mesma impressora (mesma série): fica o mais antigo; trabalhos, manutenção e horas
    // passam para ele e os outros saem do cadastro. Devolve {removido -> mantido}.
    std::map<std::string, std::string> juntar_impressoras_repetidas();
    // Bobinas que ficaram no local de um cadastro excluído ("impressora:<id>:slot:N") passam para o cadastro ativo da
    // mesma impressora (mesma série). Sem isso, recadastrar a impressora deixava o estoque dela sem baixa. Devolve quantas.
    int religar_bobinas_de_cadastros_excluidos();
    std::string adicionar_regra_manutencao(const std::string& impressora_id, const std::string& nome, double intervalo_h,
                                           double feito_ate_h = 0.);
    double      horas_maquina(const std::string& impressora_id) const;
    struct RegraManutencao
    {
        std::string      id;
        std::string      nome;
        double           intervalo_h = 0.;
        double           feito_ate_h = 0.;
        EstadoManutencao estado;
    };
    std::vector<RegraManutencao> manutencao(const std::string& impressora_id) const;
    void                         registrar_manutencao_feita(const std::string& regra_id, const std::string& obs = {});

    // --- Filamentos e bobinas (§4, §5) ---
    struct FilamentoTipo
    {
        std::string marca, material, nome_produto, cor_nome, cor_hex, preset_orca;
        double      diametro_mm     = 1.75;
        double      densidade_g_cm3 = 0.;
    };
    std::string criar_filamento_tipo(const FilamentoTipo& t);
    // Reaproveita o tipo com a mesma marca, material, cor e diâmetro (sem diferenciar maiúsculas) ou cria um.
    std::string tipo_igual_ou_novo(const FilamentoTipo& t);
    struct TipoCadastrado : FilamentoTipo
    {
        std::string id;
    };
    std::vector<TipoCadastrado>   tipos() const;
    std::optional<TipoCadastrado> tipo(const std::string& id) const;
    // Perfil de filamento do Orca ligado ao tipo (o da bobina na Preparação e o que a calibração grava).
    void definir_preset_orca(const std::string& tipo_id, const std::string& preset);

    // Cadastro em lote: N bobinas 'lacrada', cada uma com código B-0001… e evento 'entrada'.
    std::vector<std::string> cadastrar_bobinas(const std::string& filamento_tipo_id, int quantidade, double capacidade_g,
                                               double tara_g = 0., std::int64_t preco_centavos = 0,
                                               const std::string& comprada_em = {});
    // Bobina já usada sem histórico: restante pela balança ou pela fração (estimado).
    std::string cadastrar_bobina_usada(const std::string& filamento_tipo_id, double capacidade_g, double tara_g,
                                       double restante_g, bool estimado, std::int64_t preco_centavos = 0);
    void abrir_bobina(const std::string& bobina_id);
    void definir_local(const std::string& bobina_id, const std::string& local);
    // Editar a bobina (Meu espaço › Filamentos): tipo, capacidade, preço e data da compra. O restante e os eventos
    // não mudam (o peso continua pelo Pesar).
    void editar_bobina(const std::string& bobina_id, const std::string& filamento_tipo_id, double capacidade_g,
                       std::int64_t preco_centavos, const std::string& comprada_em);
    void pesar_bobina(const std::string& bobina_id, double peso_balanca_g);
    void registrar_evento(const std::string& bobina_id, const std::string& tipo, double delta_g,
                          const std::string& trabalho_id = {}, bool estimado = false, const std::string& obs = {});

    struct Bobina
    {
        std::string  id, filamento_tipo_id, codigo, estado, local, ultimo_uso_em, comprada_em;
        double       capacidade_g = 0., tara_g = 0., restante_g = 0.;
        std::int64_t preco_centavos = 0;
        bool         estimado       = false;
    };
    std::optional<Bobina> bobina(const std::string& bobina_id) const;
    // Todas as bobinas não excluídas; com incluir_inativas=false ficam só 'lacrada' e 'em_uso'.
    std::vector<Bobina>   bobinas(bool incluir_inativas = false) const;
    // Arquivar: estado 'descartada' e evento 'descarte' com o que restava.
    void                  descartar_bobina(const std::string& bobina_id, const std::string& obs = {});
    struct Evento
    {
        std::string id, tipo, criado_em, trabalho_id, obs;
        double      delta_g  = 0.;
        bool        estimado = false;
    };
    std::vector<Evento> eventos_da_bobina(const std::string& bobina_id) const;
    std::vector<Bobina>   bobinas_do_tipo(const std::string& filamento_tipo_id) const;
    // Sugestão do diálogo "Confirmar bobinas".
    std::optional<std::string> sugerir_bobina(const std::string& filamento_tipo_id, const std::string& local_do_slot) const;

    // --- Produtos e trabalhos (§3, §6, §7) ---
    // Reutiliza o produto com a mesma assinatura ou cria um novo.
    std::string produto_por_assinatura(const std::string& assinatura, const std::string& nome);
    // Une o produto 'de' ao 'para': trabalhos passam a apontar para 'para' e 'de' fica excluído.
    void unir_produtos(const std::string& de, const std::string& para);
    int  trabalhos_concluidos_do_produto(const std::string& produto_id) const;
    struct ProdutoRanking
    {
        std::string id, nome;
        int         concluidos = 0;
        double      gramas     = 0.;
    };
    std::vector<ProdutoRanking> produtos() const; // mais impressos primeiro
    // Lucro por produto: impressões concluídas, peças (cópias), filamento real e o custo dele pelo preço de cada bobina.
    struct ProdutoLucro
    {
        std::string                 id, nome;
        int                         concluidos = 0, pecas = 0;
        double                      gramas = 0., custo_filamento_centavos = 0.;
        std::int64_t                tempo_s = 0;
        std::optional<std::int64_t> preco_venda_centavos;
    };
    std::vector<ProdutoLucro> lucro_produtos() const; // mais impressos primeiro
    // Preço de venda de uma peça do produto (vazio = sem preço). Vai para a conta na sincronização.
    void definir_preco_venda(const std::string& produto_id, std::optional<std::int64_t> centavos);
    struct TrabalhoLista
    {
        std::string                 id, produto_id, produto_nome, impressora_id, impressora_nome, estado, criado_em, terminado_em;
        std::optional<std::int64_t> tempo_previsto_s, tempo_real_s;
        std::optional<int>          camadas_total;
        double                      previsto_g = 0., real_g = 0.;
        bool                        estimado   = false;
        std::vector<std::string>    bobinas; // id por índice de filamento ('' = sem bobina)
    };
    std::vector<TrabalhoLista> trabalhos(int limite = 100) const;
    struct ImpressoraCadastrada
    {
        std::string id, nome, fabricante, modelo;
        double      horas = 0.;
    };
    std::vector<ImpressoraCadastrada> impressoras() const;
    // Reaproveita a impressora com o mesmo nome ou cria uma.
    std::string impressora_por_nome(const std::string& nome, const std::string& fabricante = {}, const std::string& modelo = {});

    // Cria o trabalho 'fatiado' com uma linha por filamento a partir do resumo do G-code.
    // A purga rateada só é gravada quando o G-code informou o total (senão fica desconhecida).
    std::string criar_trabalho(const std::string& produto_id, const std::string& impressora_id, const GcodeResumo& resumo,
                               int copias = 1, const std::string& gcode_sha256 = {});
    void        confirmar_bobina(const std::string& trabalho_id, int indice, const std::string& bobina_id);
    void        marcar_estado(const std::string& trabalho_id, const std::string& estado);
    // Fecha o trabalho e grava os eventos nas bobinas confirmadas (tudo em uma transação).
    ResultadoFimTrabalho finalizar_trabalho(const std::string& trabalho_id, FimTrabalho fim, const FracaoImpressa& fracao,
                                            std::optional<std::int64_t> tempo_informado_s = std::nullopt,
                                            std::optional<int>          camada_parada     = std::nullopt);

    // --- Vínculo de arquivos (03-SERVIDOR §3): o arquivo 3D nunca sobe, só esta linha ---
    struct ArquivoLocal
    {
        std::string  id, pc_id, caminho, nome, sha256, modificado_em;
        std::int64_t tamanho_bytes = 0;
        bool         encontrado    = true;
    };
    // Reaproveita a linha do mesmo arquivo neste computador (caminho e SHA-256) ou cria uma.
    std::string registrar_arquivo(const ArquivoLocal& a);
    std::optional<ArquivoLocal> arquivo(const std::string& id) const;
    // Arquivo do produto (o último usado para imprimi-lo).
    std::optional<ArquivoLocal> arquivo_do_produto(const std::string& produto_id) const;
    void                        vincular_arquivo_produto(const std::string& produto_id, const std::string& arquivo_id);
    // O cliente apontou onde o arquivo está agora (neste computador).
    void relocalizar_arquivo(const std::string& id, const std::string& caminho);
    void marcar_arquivo_ausente(const std::string& id);

    // --- Painel (§9, §10) ---
    struct Desperdicio
    {
        double                desperdicio_g   = 0.;
        double                consumo_total_g = 0.;
        std::optional<double> taxa;
    };
    // Período [desde, ate) em ISO-8601 UTC.
    Desperdicio desperdicio(const std::string& desde, const std::string& ate) const;
    Previsao    previsao_tipo(const std::string& filamento_tipo_id, double limite_dias = 7.) const;

    // --- Sincronização (03-SERVIDOR §4) ---
    int pendentes_sincronizacao() const;
    struct ItemFila
    {
        std::int64_t seq = 0;
        std::string  tabela, id, payload_json; // payload_json: a linha inteira, como objeto JSON
    };
    std::vector<ItemFila> fila_para_enviar(int limite = 200) const;
    void                  marcar_enviados(const std::vector<std::int64_t>& seqs);
    struct ItemRemoto
    {
        std::string tabela, id, dados_json;
    };
    // Aplica linhas vindas do servidor sem pô-las na fila: só inserção nas tabelas de eventos, e nas outras
    // vence o atualizado_em mais novo. Recalcula o restante das bobinas tocadas. Devolve quantas mudaram algo.
    int aplicar_remotos(const std::vector<ItemRemoto>& itens);
    // Chave e valor guardados no próprio banco (pc_id, rev da sincronização).
    std::string config_local(const std::string& chave) const;
    void        gravar_config_local(const std::string& chave, const std::string& valor);
    // UUID do computador, criado na primeira vez (03-SERVIDOR §3).
    std::string id_do_computador();

private:
    explicit FilunaDb(sqlite3* db, Relogio relogio);
    void        executar(const std::string& sql) const;
    void        migrar();
    std::string agora() const;
    void        enfileirar(const std::string& tabela, const std::string& id, const std::string& op);
    void        recalcular_bobina(const std::string& bobina_id);
    void        inserir_evento(const std::string& bobina_id, const std::string& tipo, double delta_g,
                               const std::string& trabalho_id, bool estimado, const std::string& obs);
    std::string proximo_codigo_bobina() const;

    class Transacao;
    sqlite3* m_db = nullptr;
    Relogio  m_relogio;
};

} // namespace Slic3r::Filuna
