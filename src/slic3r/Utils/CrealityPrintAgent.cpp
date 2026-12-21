#include "CrealityPrintAgent.hpp"

#include <boost/filesystem.hpp>

#include <thread>
#include "CrealityPrint.hpp"
#include "PrintHost.hpp"
#include "Http.hpp"
#include "slic3r/GUI/GUI.hpp"
#include "slic3r/GUI/I18N.hpp"
#include "MoonrakerPrinterAgent.hpp"
#include "IPrinterAgent.hpp"
#include "libslic3r/PresetBundle.hpp"
#include "libslic3r/PrintConfig.hpp"
#include "slic3r/GUI/GUI_App.hpp"

#include <boost/log/trivial.hpp>
#include "libslic3r/Config.hpp"
#include <exception>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <map>
#include <set>
#include <string>
#include <vector>
#include <utility>

using json = nlohmann::json;

namespace Slic3r {

namespace {

constexpr const char* CrealityPrintAgent_VERSION = "0.1.0";

std::string to_lower(std::string s)
{
    for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

bool has_visible_base_preset(const PresetCollection& filaments, const std::string& filament_id)
{
    for (const auto& p : filaments.get_presets()) {
        if (p.is_visible && p.is_compatible
            && filaments.get_preset_base(p) == &p
            && p.filament_id == filament_id)
            return true;
    }
    return false;
}

// Lower-case words of a preset name with the "@scope" suffix dropped:
// "Generic PLA Matte @Creality K2-all" -> {"generic", "pla", "matte"}.
std::vector<std::string> name_words(const std::string& name)
{
    std::vector<std::string> words;
    std::string              word;
    for (char c : name.substr(0, name.find('@'))) {
        if (std::isalnum(static_cast<unsigned char>(c))) {
            word += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        } else if (!word.empty()) {
            words.push_back(word);
            word.clear();
        }
    }
    if (!word.empty())
        words.push_back(word);
    return words;
}

} // namespace

// Score visible compatible filament presets against the CFS spool metadata and
// return the best-matching filament_id. Scoring:
//   +20  preset name contains brand_name as a substring
//        (e.g. "Hyper PLA" in "Hyper PLA @Creality K2 0.4 nozzle")
//   +10  the preset belongs to the spool's vendor - by its owning VendorProfile OR by
//        its name. The profile test is what finds the vendor's own generics, which are
//        named "Generic <material> @<scope>" and do not repeat the vendor; the name test
//        still finds a third party filament shipped inside that vendor's bundle, which
//        carries the bundle owner's profile but names its real brand.
//    -5  per word of the preset name the spool never mentioned ("generic" excepted -
//        it marks the unbranded base product rather than a qualifier), so the least
//        specific preset that still explains the spool wins. Without it a spool
//        reporting only "PLA" scores "Generic PLA High Speed" and "Generic PLA Matte"
//        exactly as high as "Generic PLA"; those are three products with three
//        filament_ids, so whichever sorted first won and the printer got the wrong
//        one. Applied after the score gate, so it only reorders genuine matches.
//   Tiebreak: prefer the SYSTEM (shipped) preset over user copies, then by name so the
//   winner never depends on how std::sort leaves equal elements. User copies of generic
//   presets inherit a generic filament_id from their parent, so preferring the user copy
//   can collapse a brand-specific match back to "Generic PLA" via the inherited id.
// Requires the preset's declared filament_type to equal the spool's base type
// (PLA/PETG/ABS/...) so we never auto-pick a PETG preset for a PLA spool.
// Falls back to a visible system base of the same type when nothing scores.
std::string CrealityPrintAgent::match_filament_preset(const PresetCollection& filaments,
                                                      const std::string&      vendor,
                                                      const std::string&      brand_name,
                                                      const std::string&      base_type)
{
    if (base_type.empty()) return {}; // a spool the printer could not name has no preset

    const std::string vendor_lower = to_lower(vendor);
    const std::string brand_lower  = to_lower(brand_name);
    const std::string type_lower   = to_lower(base_type);

    // Everything the spool told us about itself, as words. A word in a preset's name
    // that is not in here is a qualifier the spool never claimed.
    std::set<std::string> spool_words{"generic"};
    for (const std::string& src : {brand_lower, vendor_lower, type_lower})
        for (auto& w : name_words(src))
            spool_words.insert(std::move(w));

    struct Match {
        const Preset* preset;
        int           score;
        bool          is_user;
    };
    std::vector<Match> matches;

    int considered = 0;
    for (const auto& p : filaments.get_presets()) {
        if (!p.is_visible || !p.is_compatible) continue;
        // Note: we deliberately do NOT filter on get_preset_base(p) == &p.
        // K2 owners frequently keep tweaked copies of system presets
        // (e.g. "Creality Hyper PLA @K2 (Harky)" with their per-spool PA),
        // which are derived presets — filtering to bases-only would skip
        // exactly the presets users care about most.
        ++considered;

        std::string preset_type;
        if (const auto* ft = p.config.option<ConfigOptionStrings>("filament_type"))
            if (!ft->values.empty()) preset_type = ft->values.front();
        if (to_lower(preset_type) != type_lower) continue;

        const std::string name_lower = to_lower(p.name);
        int score = 0;
        if (!brand_lower.empty() && name_lower.find(brand_lower) != std::string::npos)
            score += 20;
        // Profile OR name - neither alone covers both the vendor's own generics and the
        // third party filaments shipped inside its bundle. See the header comment.
        if (!vendor_lower.empty()
            && ((p.vendor != nullptr && to_lower(p.vendor->name) == vendor_lower)
                || name_lower.find(vendor_lower) != std::string::npos))
            score += 10;

        if (score == 0) continue;

        for (const auto& w : name_words(p.name))
            if (spool_words.count(w) == 0)
                score -= 5;

        matches.push_back({&p, score, !p.is_system && !p.is_default});
    }

    if (matches.empty()) {
        // first_visible_idx_by_type() returns any visible preset when no base of this
        // type exists. Never sync an unrelated material to the CFS.
        const auto&       fallback_preset = filaments.preset(filaments.first_visible_idx_by_type(base_type));
        const std::string fallback        = fallback_preset.filament_id;
        const bool        fallback_ok     = fallback_preset.config.opt_string("filament_type", 0u) == base_type &&
                                    has_visible_base_preset(filaments, fallback);
        BOOST_LOG_TRIVIAL(info)
            << "CrealityPrintAgent: no preset scored for spool {" << vendor << " "
            << brand_name << " (" << base_type << ")} after considering " << considered
            << " presets; falling back to generic preset id \"" << fallback << "\""
            << (fallback_ok ? "" : " (no visible base of this type; returning empty)");
        return fallback_ok ? fallback : std::string();
    }

    std::sort(matches.begin(), matches.end(),
              [](const Match& a, const Match& b) {
                  if (a.score   != b.score)   return a.score > b.score;
                  if (a.is_user != b.is_user) return !a.is_user; // prefer system over user
                  return a.preset->name < b.preset->name;        // keep the winner deterministic
              });

    BOOST_LOG_TRIVIAL(info)
        << "CrealityPrintAgent: matched spool {" << vendor << " " << brand_name
        << " (" << base_type << ")} -> preset \"" << matches.front().preset->name
        << "\" (score=" << matches.front().score
        << ", " << matches.size() << " candidate(s) of " << considered << " considered)";

    return matches.front().preset->filament_id;
}

CrealityPrintAgent::CrealityPrintAgent(std::string log_dir)
    : MoonrakerPrinterAgent(std::move(log_dir))
{
}

AgentInfo CrealityPrintAgent::get_agent_info_static()
{
    return AgentInfo{
        "crealityprint",
        "CrealityPrint",
        CrealityPrintAgent_VERSION,
        "Creality K-series printer agent (CFS-aware filament sync)"
    };
}

std::string CrealityPrintAgent::normalize_filament_type(const std::string& filament_type)
{
    static const std::vector<std::string> bases = {
        "PETG", "PET", "PLA", "ABS", "ASA", "TPU", "PC", "PA", "PVA", "HIPS"
    };
    for (const auto& base : bases) {
        if (filament_type.rfind(base, 0) == 0) return base;
    }
    return filament_type;
}

// Parse the boxsInfo JSON returned by CrealityPrint::query_boxes_info().
// Schema (verified 2026-05-06 against K2 Combo F021 firmware v1.1.260206):
//   { "boxsInfo": { "materialBoxs": [
//     { "id": int, "state": int, "type": int,    // type 0 = CFS, 1 = single-spool external
//       "materials": [
//         { "id": int, "state": int,             // state 1 = loaded
//           "vendor": str, "type": str, "name": str, // all "" for an unknown RFID tag
//           "color": "#dRRGGBB" }, ...
//       ]}, ...
//   ]}}
bool CrealityPrintAgent::parse_cfs_response(const std::string&    response,
                                            std::vector<CFSSlot>& slots,
                                            int&                  box_count,
                                            std::string&          error)
{

    slots.clear();
    box_count = 0;

    if (response.empty()) {
        error = "empty response";
        return false;
    }

    json resp;
    try {
        resp = json::parse(response);
    } catch (const std::exception& e) {
        error = std::string("JSON parse error: ") + e.what();
        return false;
    }

    if (!resp.contains("boxsInfo") || !resp["boxsInfo"].contains("materialBoxs")) {
        error = "invalid schema (missing boxsInfo.materialBoxs)";
        return false;
    }

    // Sequential AMS-style index for accepted CFS boxes. The K2's raw box.id has
    // gaps (id 0 is the external spool holder, type=1, skipped) — using the raw id
    // would publish phantom slots for the gap. Renumber accepted boxes 0,1,2,...
    int cfs_count = 0;
    for (const auto& box : resp["boxsInfo"]["materialBoxs"]) {
        const int box_st   = safe_json_int(box, "state");
        const int box_type = safe_json_int(box, "type");
        if (box_st != 1)   continue; // inactive boxes
        if (box_type != 0) continue; // non-CFS (external spool holder, handled separately by upload dialog)

        const int cfs_index = cfs_count++;

        if (!box.contains("materials") || !box["materials"].is_array())
            continue;

        for (const auto& mat : box["materials"]) {
            // CFS slot state encoding observed across K2 family firmwares:
            //   * K2 (base) / K2 Pro    : 0 = empty, 1 = loaded.
            //   * K2 Plus (1.1.5.5/CFS 1.4.2 onwards): 0 = empty,
            //                                          1 = loaded AND currently
            //                                              selected as the active
            //                                              spool for printing,
            //                                          2 = loaded but not selected.
            // We treat anything non-zero as loaded. A loaded spool with an unknown RFID
            // tag reports only its colour, so only an entry with no colour either is blank.
            const int s_state = safe_json_int(mat, "state");
            const std::string s_vendor = safe_json_string(mat, "vendor");
            const std::string s_type   = safe_json_string(mat, "type");
            const std::string s_color  = safe_json_string(mat, "color");
            if (s_state == 0)                                          continue; // explicitly empty
            if (s_vendor.empty() && s_type.empty() && s_color.empty()) continue; // blank entry

            CFSSlot s;
            s.box_id        = cfs_index;
            s.slot_id       = safe_json_int(mat, "id");
            s.vendor        = s_vendor;
            s.brand_name    = safe_json_string(mat, "name");
            s.filament_type = s_type;
            s.color_hex     = s_color.empty() ? "#FFFFFF" : s_color;

            // Creality reports colour as "#" + a digit + "RRGGBB". Drop the digit,
            // as Creality Print does, to get a standard "#RRGGBB".
            if (s.color_hex.size() == 8 && s.color_hex[0] == '#')
                s.color_hex = "#" + s.color_hex.substr(2);

            slots.push_back(std::move(s));
        }
    }

    box_count = cfs_count;
    return true;
}

bool CrealityPrintAgent::fetch_filament_info(std::string dev_id, FilamentSyncMode /*sync_mode*/)
{
    if (device_info.dev_ip.empty()) {
        BOOST_LOG_TRIVIAL(warning)
            << "CrealityPrintAgent::fetch_filament_info: no device IP, falling back to base agent";
        return MoonrakerPrinterAgent::fetch_filament_info(std::move(dev_id));
    }

    // Build a CrealityPrint helper so we can use its model detection + WS helpers
    // (added in upstream PR #13291).
    DynamicPrintConfig cfg;
    cfg.set_key_value("print_host",                  new ConfigOptionString("http://" + device_info.dev_ip));
    cfg.set_key_value("print_host_webui",            new ConfigOptionString(""));
    cfg.set_key_value("printhost_cafile",            new ConfigOptionString(""));
    cfg.set_key_value("printhost_port",              new ConfigOptionString(""));
    cfg.set_key_value("printhost_apikey",            new ConfigOptionString(device_info.api_key));
    cfg.set_key_value("printhost_ssl_ignore_revoke", new ConfigOptionBool(false));

    CrealityPrint             host(&cfg);
    const CrealityPrinterInfo info = host.read_printer_info();

    // Defer to base if this isn't a K-series board with CFS firmware support.
    if (!info.multi_color) {
        BOOST_LOG_TRIVIAL(info)
            << "CrealityPrintAgent: " << (info.reachable ? info.model_name : std::string("unreachable"))
            << " is not CFS-capable, deferring to base Moonraker agent";
        return MoonrakerPrinterAgent::fetch_filament_info(std::move(dev_id));
    }

    if (info.no_cfs) {
        BOOST_LOG_TRIVIAL(info) << "CrealityPrintAgent: " << info.model_name << " reports no CFS connected, deferring to base agent";
        return MoonrakerPrinterAgent::fetch_filament_info(std::move(dev_id));
    }

    BOOST_LOG_TRIVIAL(info)
        << "CrealityPrintAgent: read CFS slots from " << info.model_name;

    std::vector<CFSSlot> slots;
    int                  box_count = 0;
    std::string          parse_err;
    if (!parse_cfs_response(info.boxes_json, slots, box_count, parse_err)) {
        BOOST_LOG_TRIVIAL(warning)
            << "CrealityPrintAgent: CFS query failed (" << parse_err << "), "
            << "falling back to base agent";
        return MoonrakerPrinterAgent::fetch_filament_info(std::move(dev_id));
    }

    if (box_count == 0) {
        // No active CFS boxes attached — printer is in direct-spool mode. Let the
        // base agent take over so the user still gets whatever filament info
        // Moonraker exposes.
        BOOST_LOG_TRIVIAL(info)
            << "CrealityPrintAgent: no active CFS boxes, deferring to base agent";
        return MoonrakerPrinterAgent::fetch_filament_info(std::move(dev_id));
    }

    BOOST_LOG_TRIVIAL(info)
        << "CrealityPrintAgent: " << box_count << " CFS box(es), "
        << slots.size() << " loaded slot(s)";

    // Index loaded slots by (box, slot) for O(1) lookup as we walk the full
    // box_count * 4 grid, emitting an AmsTrayData entry for each physical slot.
    std::map<std::pair<int, int>, const CFSSlot*> by_position;
    for (const auto& s : slots)
        by_position[{s.box_id, s.slot_id}] = &s;

    auto* bundle = (wxTheApp ? GUI::wxGetApp().preset_bundle : nullptr);

    const int max_slots = box_count * 4;
    std::vector<AmsTrayData> trays;
    trays.reserve(max_slots);

    for (int box = 0; box < box_count; ++box) {
        for (int idx = 0; idx < 4; ++idx) {
            AmsTrayData tray;
            tray.slot_index = box * 4 + idx;

            auto it = by_position.find({box, idx});
            if (it == by_position.end()) {
                tray.has_filament = false;
                trays.push_back(std::move(tray));
                continue;
            }

            const CFSSlot& s = *it->second;
            tray.has_filament = true;
            tray.tray_type    = normalize_filament_type(s.filament_type);
            tray.tray_color   = s.color_hex;

            if (bundle) {
                tray.tray_info_idx = match_filament_preset(
                    bundle->filaments, s.vendor, s.brand_name, tray.tray_type);
            }

            trays.push_back(std::move(tray));
        }
    }

    build_ams_payload(box_count, max_slots - 1, trays);
    return true;
}

bool CrealityPrintAgent::upload_gcode(const std::string& local_path, const std::string& filename,
                                      const std::string& base_url, const std::string& api_key,
                                      OnUpdateStatusFn update_fn, WasCancelledFn cancel_fn)
{
    m_sent_over_lan_transport = false;
    // Filuna 2.5.117: guarda o arquivo para a segunda tentativa de print_uploaded_file.
    m_ultimo_arquivo = local_path;
    m_ultimo_nome    = filename;
    m_ultima_chave   = api_key;
    if (MoonrakerPrinterAgent::upload_gcode(local_path, filename, base_url, api_key, update_fn, cancel_fn))
        return true;

    // No Moonraker on the printer: use the vendor's own LAN transport instead of failing the job.
    BOOST_LOG_TRIVIAL(info) << "CrealityPrintAgent: Moonraker upload failed, falling back to the Creality LAN transport";
    return send_over_lan_transport(local_path, filename, api_key, update_fn, cancel_fn);
}

bool CrealityPrintAgent::send_over_lan_transport(const std::string& local_path, const std::string& filename,
                                                 const std::string& api_key, OnUpdateStatusFn update_fn, WasCancelledFn cancel_fn)
{
    const std::string ip = device_info.dev_ip;
    if (ip.empty()) {
        BOOST_LOG_TRIVIAL(error) << "CrealityPrintAgent: no address for the LAN transport fallback";
        return false;
    }

    DynamicPrintConfig cfg;
    cfg.set_key_value("print_host", new ConfigOptionString(ip));
    cfg.set_key_value("print_host_webui", new ConfigOptionString(std::string()));
    cfg.set_key_value("printhost_cafile", new ConfigOptionString(std::string()));
    cfg.set_key_value("printhost_port", new ConfigOptionString(std::string()));
    cfg.set_key_value("printhost_apikey", new ConfigOptionString(api_key));
    cfg.set_key_value("printhost_ssl_ignore_revoke", new ConfigOptionBool(false));

    PrintHostUpload upload_data;
    upload_data.source_path = local_path;
    upload_data.upload_path = filename + ".gcode";
    upload_data.post_action = PrintHostPostUploadAction::StartPrint;

    std::string error_text;
    const bool  ok = CrealityPrint(&cfg).upload(
        upload_data,
        [update_fn, cancel_fn](Http::Progress progress, bool& cancel) {
            if (cancel_fn && cancel_fn())
                cancel = true;
            if (update_fn && progress.ultotal > 0)
                update_fn(PrintingStageUpload, static_cast<int>((progress.ulnow * 100) / progress.ultotal), _u8L("Uploading..."));
        },
        [&error_text](wxString error) { error_text = GUI::into_u8(error); },
        [](wxString, wxString) {});

    if (!ok) {
        BOOST_LOG_TRIVIAL(error) << "CrealityPrintAgent: the Creality LAN transport refused the file: " << error_text;
        return false;
    }
    m_sent_over_lan_transport = true;
    return true;
}

bool CrealityPrintAgent::print_uploaded_file(const PrintParams& params, const std::string& filename)
{
    // The vendor transport starts the print as part of the upload, so there is nothing left to send.
    if (m_sent_over_lan_transport)
        return true;
    if (MoonrakerPrinterAgent::print_uploaded_file(params, filename))
        return true;

    // Filuna 2.5.117 (caso K2 do Jeff, key60 SDCARD_PRINT_FILE): o Moonraker recebeu o arquivo mas recusou começar.
    // Em vez de parar, tenta uma vez pelo caminho da própria Creality (porta 80 + início pela 9999), o mesmo da
    // janela "Enviar para a impressora". O caminho de hoje continua sendo o primeiro.
    boost::system::error_code ec;
    if (m_ultimo_arquivo.empty() || !boost::filesystem::exists(boost::filesystem::path(m_ultimo_arquivo), ec)) {
        BOOST_LOG_TRIVIAL(warning) << "CrealityPrintAgent: Moonraker refused to start and the local file is gone, no second try";
        return false;
    }
    BOOST_LOG_TRIVIAL(info) << "CrealityPrintAgent: Moonraker refused to start the print, trying the Creality LAN transport once";
    return send_over_lan_transport(m_ultimo_arquivo, m_ultimo_nome.empty() ? filename : m_ultimo_nome, m_ultima_chave, nullptr, nullptr);
}

// Filuna 2.5.117 (método do Anderson, muitos caminhos em paralelo para a câmera da K2/K1).
// O Moonraker da K-series nem sempre lista a câmera em /server/webcams/list. Então, quando a lista não dá nada, a
// gente tenta os caminhos conhecidos e fica com o primeiro que responder 200 (a tela do Filuna mostra MJPEG).
// A K2 de firmware novo (e K1C novo, Hi) usa WebRTC próprio na porta 8000: essa câmera abre pela ponte do navegador
// embutido (creality_webrtc_responde, mais abaixo). Aqui a gente pega os caminhos MJPEG (K1 e K2 com stream aberto) e,
// se só a página da porta 8000 responder, não anuncia câmera. Não quebra nada: só roda quando a lista veio vazia.
static bool creality_cam_responde(const std::string& url)
{
    bool ok = false;
    Http::get(url)
        .timeout_max(3)
        .on_complete([&](std::string body, unsigned status) { ok = (status == 200) && !body.empty(); })
        .on_error([&](std::string, std::string, unsigned) { ok = false; })
        .perform_sync();
    return ok;
}

// Câmera WebRTC (K2, K1C novo, Hi): a impressora atende em /call/webrtc_local na porta 8000; um GET devolve 200 com
// um JSON ("{}"). O vídeo abre pela ponte do navegador embutido (FilunaCameraWebrtc.hpp e tela camera-webrtc.js).
static bool creality_webrtc_responde(const std::string& host)
{
    bool ok = false;
    Http::get("http://" + host + ":8000/call/webrtc_local")
        .timeout_connect(2)
        .timeout_max(2)
        .on_complete([&](std::string body, unsigned status) { ok = (status == 200) && !body.empty() && body[0] == '{'; })
        .on_error([&](std::string, std::string, unsigned) { ok = false; })
        .perform_sync();
    return ok;
}

std::string CrealityPrintAgent::camera_padrao(const std::string& base_url) const
{
    const std::size_t ini = base_url.find("://");
    std::string host = ini == std::string::npos ? base_url : base_url.substr(ini + 3);
    host = host.substr(0, host.find('/'));
    host = host.substr(0, host.find(':'));
    if (host.empty())
        return {};
    // caminhos MJPEG primeiro (o painel mostra); a página WebRTC da 8000 por último (sinal de que a câmera existe)
    const std::vector<std::string> candidatos = {
        "http://" + host + ":8080/?action=stream",
        "http://" + host + "/webcam/?action=stream",
        "http://" + host + ":8000/?action=stream",
        "http://" + host + ":8000/",
    };
    for (std::size_t i = 0; i < candidatos.size(); ++i) {
        const std::string& url = candidatos[i];
        // depois das MJPEG da 8080 e de /webcam, antes da porta 8000: a câmera WebRTC, que a tela abre pela ponte.
        // O marcador "webrtc://" não é um endereço de vídeo; o cartão da impressora troca pelo repasse local.
        if (i == 2 && creality_webrtc_responde(host)) {
            BOOST_LOG_TRIVIAL(info) << "CrealityPrintAgent: câmera: WebRTC respondeu em " << host << ":8000";
            return "webrtc://" + host + ":8000/call/webrtc_local";
        }
        if (creality_cam_responde(url)) {
            BOOST_LOG_TRIVIAL(info) << "CrealityPrintAgent: câmera: respondeu em " << url;
            // a página WebRTC pura (8000/) ainda não renderiza no painel; não anuncia como câmera pronta
            if (url.rfind("http://" + host + ":8000/", 0) == 0 && url.find("action=stream") == std::string::npos)
                return {};
            return url;
        }
    }
    return {};
}

// Filuna 2.5.120: comando com resposta real. Antes: 10 s de espera para tudo e, em qualquer falha (até recusa do Klipper
// ou home demorado), o mesmo G-code ia de novo pela porta 9999 — podia zerar duas vezes. Agora quem decide é
// creality_regras::executar (CrealityPrintAgent.hpp): Moonraker primeiro; 9999 só quando não há Moonraker na impressora.
void CrealityPrintAgent::send_gcode_async(const std::string& /*dev_id*/, const std::string& gcode,
                                          std::function<void(bool)> on_result) const
{
    executar_async(gcode, gcode, nlohmann::json(), std::move(on_result));
}

namespace {

std::string juntar_url(std::string base, const std::string& caminho)
{
    while (!base.empty() && base.back() == '/')
        base.pop_back();
    return base + caminho;
}

creality_regras::RespostaHttp http_sync(Http http, const std::string& api_key, int tempo_s)
{
    creality_regras::RespostaHttp r;
    if (!api_key.empty())
        http.header("X-Api-Key", api_key);
    http.timeout_connect(5)
        .timeout_max(tempo_s)
        .on_complete([&r](std::string body, unsigned status) {
            r.status = status;
            r.corpo  = std::move(body);
        })
        .on_error([&r](std::string body, std::string err, unsigned status) {
            r.status    = status;
            r.corpo     = std::move(body);
            r.erro_rede = std::move(err);
        })
        .perform_sync();
    return r;
}

DynamicPrintConfig config_9999(const std::string& ip, const std::string& api_key)
{
    DynamicPrintConfig cfg;
    cfg.set_key_value("print_host", new ConfigOptionString(ip));
    cfg.set_key_value("print_host_webui", new ConfigOptionString(std::string()));
    cfg.set_key_value("printhost_cafile", new ConfigOptionString(std::string()));
    cfg.set_key_value("printhost_port", new ConfigOptionString(std::string()));
    cfg.set_key_value("printhost_apikey", new ConfigOptionString(api_key));
    cfg.set_key_value("printhost_ssl_ignore_revoke", new ConfigOptionBool(false));
    return cfg;
}

} // namespace

void CrealityPrintAgent::executar_async(const std::string& comando, const std::string& gcode, const nlohmann::json& params_9999,
                                        std::function<void(bool)> on_result) const
{
    const std::string ip       = device_info.dev_ip;
    const std::string base_url = device_info.base_url;
    const std::string api_key  = device_info.api_key;
    auto              guarda   = m_resultado;
    {
        std::lock_guard<std::mutex> lk(guarda->mtx);
        guarda->ultimo = UltimoComando{comando, creality_regras::Resultado{}, false};
    }
    // Uma linha por comando: o Moonraker só responde quando o Klipper termina (home pode levar um minuto).
    std::thread([=]() {
        creality_regras::Canal9999 canal = [&ip, &api_key](const std::string& g, std::string& erro) {
            if (ip.empty()) {
                erro = "sem endereço";
                return false;
            }
            DynamicPrintConfig cfg = config_9999(ip, api_key);
            return CrealityPrint(&cfg).send_set_command(CrealityPrint::set_params_for_gcode(g), &erro);
        };
        creality_regras::Resultado res;
        if (!params_9999.is_null()) {
            // pedido que só existe no canal da Creality (luz): vai direto, sem confirmação de execução
            std::string erro;
            DynamicPrintConfig cfg = config_9999(ip, api_key);
            res.ok      = !ip.empty() && CrealityPrint(&cfg).send_set_command(params_9999, &erro);
            res.caminho = res.ok ? "9999" : "nenhum";
            if (!res.ok) {
                res.motivo  = "A impressora não respondeu pelo canal da Creality (porta 9999). Confira se ela está ligada e na mesma rede.";
                res.detalhe = ip.empty() ? std::string("sem endereço") : erro;
            }
        } else {
            creality_regras::PostFn post = [&base_url, &api_key](const std::string& caminho, const std::string& corpo, int tempo_s) {
                if (base_url.empty())
                    return creality_regras::RespostaHttp{0, {}, "sem endereço do Moonraker [Error 3]"};
                Http http = Http::post(juntar_url(base_url, caminho));
                http.header("Content-Type", "application/json");
                if (!corpo.empty())
                    http.set_post_body(corpo);
                return http_sync(std::move(http), api_key, tempo_s);
            };
            creality_regras::GetFn get = [&base_url, &api_key](const std::string& caminho, int tempo_s) {
                if (base_url.empty())
                    return creality_regras::RespostaHttp{0, {}, "sem endereço do Moonraker [Error 3]"};
                return http_sync(Http::get(juntar_url(base_url, caminho)), api_key, tempo_s);
            };
            res = creality_regras::executar(gcode, post, get, canal);
        }
        // registro: o comando, o caminho e o motivo; nunca a chave
        BOOST_LOG_TRIVIAL(info) << "CrealityPrintAgent: comando \"" << comando << "\" -> "
                                << (res.ok ? (res.confirmado ? "feito" : "enviado sem confirmação") : "não feito: " + res.motivo)
                                << " (caminho " << res.caminho << (res.detalhe.empty() ? std::string() : ", impressora: " + res.detalhe) << ")";
        {
            std::lock_guard<std::mutex> lk(guarda->mtx);
            guarda->ultimo = UltimoComando{comando, res, true};
        }
        // 2.5.120 (plano 13.9; klipper-snapmaker.md 2.3): quem pediu com RetornoDetalhado (gcode_line da tela) recebe o
        // motivo da Creality, não só sim/não
        if (const auto* d = on_result.target<RetornoDetalhado>(); d != nullptr && d->fn && *d->fn) {
            RespostaKlipper rk;
            rk.estado = res.ok ? RespostaKlipper::Estado::Feito
                               : (res.caminho == "nenhum" ? RespostaKlipper::Estado::SemResposta : RespostaKlipper::Estado::Recusou);
            rk.http   = res.caminho == "nenhum" ? 0 : 200;
            rk.motivo = res.motivo;
            (*d->fn)(rk);
        } else if (on_result)
            on_result(res.ok);
    }).detach();
}

CrealityPrintAgent::UltimoComando CrealityPrintAgent::ultimo_resultado() const
{
    std::lock_guard<std::mutex> lk(m_resultado->mtx);
    return m_resultado->ultimo;
}

bool CrealityPrintAgent::atender_pedido_filuna(const std::string& json_str)
{
    const auto j = nlohmann::json::parse(json_str, nullptr, false);
    if (!j.is_object() || !j.contains("filuna") || !creality_regras::pedido_e_do_agente(j["filuna"]))
        return false; // "diagnostico" do Raio X e o resto: agente Moonraker, como antes
    const auto&                    f = j["filuna"];
    const creality_regras::Pedido  p = creality_regras::pedido_da_tela(f);
    const std::string              tipo = f.value("command", std::string());
    if (!p.recusa.empty()) {
        std::lock_guard<std::mutex> lk(m_resultado->mtx);
        m_resultado->ultimo = UltimoComando{tipo, creality_regras::Resultado{false, false, p.recusa, {}, "nenhum"}, true};
        BOOST_LOG_TRIVIAL(info) << "CrealityPrintAgent: pedido \"" << tipo << "\" recusado: " << p.recusa;
        return true;
    }
    executar_async(tipo, p.gcode, p.params_9999, {});
    return true;
}

int CrealityPrintAgent::send_message(std::string dev_id, std::string json_str, int qos, int flag)
{
    if (atender_pedido_filuna(json_str))
        return BAMBU_NETWORK_SUCCESS;
    return MoonrakerPrinterAgent::send_message(std::move(dev_id), std::move(json_str), qos, flag);
}

int CrealityPrintAgent::send_message_to_printer(std::string dev_id, std::string json_str, int qos, int flag)
{
    if (atender_pedido_filuna(json_str))
        return BAMBU_NETWORK_SUCCESS;
    return MoonrakerPrinterAgent::send_message_to_printer(std::move(dev_id), std::move(json_str), qos, flag);
}

} // namespace Slic3r
