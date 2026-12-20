#ifndef __CREALITY_PRINT_AGENT_HPP__
#define __CREALITY_PRINT_AGENT_HPP__

#include "IPrinterAgent.hpp"
#include "MoonrakerPrinterAgent.hpp"

#include <string>
#include <vector>

namespace Slic3r {

class PresetCollection;

// Filament sync for Creality K-series printers with CFS.
//
// Inherits MoonrakerPrinterAgent for all communication / certificates / discovery /
// binding / print-job operations. Overrides fetch_filament_info() to query the
// K-series CFS over its port-9999 WebSocket, convert each loaded slot to an
// AmsTrayData entry, and publish via the base-class build_ams_payload() — the
// same shape used by QidiPrinterAgent and SnapmakerPrinterAgent.
//
// Model detection delegated to CrealityPrint::supports_multi_color_print() (PR #13291).
// For non-CFS K-series boards or when the WS query fails, falls back to the base
// MoonrakerPrinterAgent behaviour.

class CrealityPrintAgent final : public MoonrakerPrinterAgent
{
public:
    struct CFSSlot
    {
        int         box_id  = 0;   // CFS unit index (0 for first box, 1 for chained second box)
        int         slot_id = 0;   // Slot index within the box (0..3)
        std::string color_hex;     // "#RRGGBB"
        std::string filament_type; // "PLA", "ABS", "PETG", ... or "" if the printer cannot name the spool
        std::string brand_name;    // "Hyper PLA", ... or ""
        std::string vendor;        // "Creality", "eSUN", or "" if unknown
    };

    explicit CrealityPrintAgent(std::string log_dir);
    ~CrealityPrintAgent() override = default;

    static AgentInfo get_agent_info_static();
    AgentInfo        get_agent_info() override { return get_agent_info_static(); }

    bool fetch_filament_info(std::string dev_id, FilamentSyncMode sync_mode = FilamentSyncMode::pull) override;

    // Parse the boxsInfo JSON returned by CrealityPrint::query_boxes_info() into
    // a flat list of loaded slots, plus the count of CFS boxes the printer reports.
    static bool parse_cfs_response(const std::string&    response,
                                   std::vector<CFSSlot>& slots,
                                   int&                  box_count,
                                   std::string&          error);

    // Strip PLA/PETG/... subtype suffixes ("PLA Silk", "PLA+", "ABS Pro") to base
    // type so the preset_bundle->filaments.filament_id_by_type() lookup succeeds.
    static std::string normalize_filament_type(const std::string& filament_type);

    // Score visible compatible filament presets against the CFS spool metadata and
    // return the best-matching filament_id. See implementation for scoring details.
    static std::string match_filament_preset(const PresetCollection& filaments,
                                             const std::string&      vendor,
                                             const std::string&      brand_name,
                                             const std::string&      base_type);

protected:
    // Factory-firmware Creality boards (Ender-3 V3 KE and siblings) ship no Moonraker, so the base
    // class upload has nothing to talk to. These fall back to the vendor's own LAN transport, the
    // one the "Send to printer" dialog already uses: HTTP upload on port 80, start over the
    // port-9999 WebSocket. The base path is tried first and is left untouched when it works.
    bool upload_gcode(const std::string& local_path, const std::string& filename,
                      const std::string& base_url, const std::string& api_key,
                      OnUpdateStatusFn update_fn, WasCancelledFn cancel_fn) override;
    bool print_uploaded_file(const PrintParams& params, const std::string& filename) override;
    // Filuna: caminhos de câmera em paralelo para K2/K1 quando o Moonraker não lista a câmera.
    std::string camera_padrao(const std::string& base_url) const override;
    // Factory firmware without Moonraker: when /printer/gcode/script fails, the same line goes over the
    // port-9999 WebSocket (heater targets as nozzleTempControl / bedTempControl, the rest as gcodeCmd).
    void send_gcode_async(const std::string& dev_id, const std::string& gcode,
                          std::function<void(bool)> on_result = {}) const override;

private:
    // Set by upload_gcode when the vendor transport sent the file, which also starts the print.
    bool m_sent_over_lan_transport = false;
    // Filuna 2.5.117: o último arquivo enviado, para a segunda tentativa quando o Moonraker recusa começar.
    std::string m_ultimo_arquivo;
    std::string m_ultimo_nome;
    std::string m_ultima_chave;
    bool send_over_lan_transport(const std::string& local_path, const std::string& filename, const std::string& api_key,
                                 OnUpdateStatusFn update_fn, WasCancelledFn cancel_fn);
};

} // namespace Slic3r

#endif
