#include "PrintHost.hpp"
#include "slic3r/GUI/DeviceManager.hpp"
#include "slic3r/GUI/DeviceCore/DevManager.h"
#include <boost/algorithm/string.hpp>
#include <regex>
#include "FilunaGCodeSafety.hpp"
#include "slic3r/GUI/FilunaChaves.hpp"
#include "libslic3r/miniz_extension.hpp"
#include "libslic3r/Format/bbs_3mf.hpp"
#include <boost/format.hpp>
#include <algorithm>

#include "libslic3r/Config.hpp"
#include <map>
#include <string>
#include <boost/algorithm/string/predicate.hpp>
#include "slic3r/GUI/Gizmos/GLGizmoBase.hpp"
#include <cstddef>
#include <boost/filesystem/path.hpp>
#include <utility>
#include <memory>
#include <boost/filesystem/operations.hpp>
#include "libslic3r/LifecycleEvents.hpp"
#include "slic3r/GUI/GUI_App.hpp"
#include <vector>
#include <thread>
#include <exception>
#include <sstream>
#include <boost/log/trivial.hpp>
#include <boost/filesystem.hpp>
#include <boost/filesystem/fstream.hpp>
#include <nlohmann/json.hpp>
#include <boost/property_tree/ptree.hpp>
#include <boost/property_tree/json_parser.hpp>

#include <wx/event.h>
#include <wx/string.h>
#include <wx/app.h>
#include <wx/arrstr.h>

#include "libslic3r/PrintConfig.hpp"
#include "libslic3r/Channel.hpp"
#include "OctoPrint.hpp"
#include "Duet.hpp"
#include "UltiMaker.hpp"
#include "FlashAir.hpp"
#include "AstroBox.hpp"
#include "Repetier.hpp"
#include "MKS.hpp"
#include "ESP3D.hpp"
#include "CrealityPrint.hpp"
#include "../GUI/PrintHostDialogs.hpp"
#include "../GUI/MainFrame.hpp"
#include "slic3r/plugin/PluginManager.hpp"
#include "Obico.hpp"
#include "Flashforge.hpp"
#include "SimplyPrint.hpp"
#include "ElegooLink.hpp"
#include "3DPrinterOS.hpp"
#include "Moonraker.hpp"
#include "slic3r/GUI/FilunaImpressao.hpp"

namespace fs = boost::filesystem;
using Slic3r::GUI::PrintHostQueueDialog;

namespace Slic3r {


PrintHost::~PrintHost() {}

// Capture selected profile identity at construction; passing a model name is
// NOT device attestation and cannot authorize bypass of the safety gate.
PrintHostJob::PrintHostJob(DynamicPrintConfig *config)
    : printhost(config ? PrintHost::get_print_host(config) : nullptr)
{
    if (config != nullptr) {
        if (const auto* model = config->option<ConfigOptionString>("printer_model"))
            filuna_effective_printer_model = model->value;
    }
}

std::string PrintHost::host_com_ip(const std::string& host)
{
    static const std::regex ip_entre_parenteses(R"(\((\d{1,3}(?:\.\d{1,3}){3})\))");
    static const std::regex tem_ip(R"((^|[/@])\d{1,3}(\.\d{1,3}){3}(:\d+)?(/|$))");
    std::smatch m;
    if (std::regex_search(host, m, ip_entre_parenteses))
        return m[1].str();
    if (host.empty() || std::regex_search(host, tem_ip))
        return host;
    // nome sem número: "lava", "lava.local", "http://lava:7125" → procura a impressora conectada com esse nome
    std::string esquema, nome = host, porta;
    if (const auto p = nome.find("://"); p != std::string::npos) { esquema = nome.substr(0, p + 3); nome = nome.substr(p + 3); }
    if (const auto p = nome.find('/'); p != std::string::npos) nome = nome.substr(0, p);
    if (const auto p = nome.rfind(':'); p != std::string::npos) { porta = nome.substr(p); nome = nome.substr(0, p); }
    std::string chave = boost::algorithm::to_lower_copy(nome);
    if (boost::algorithm::ends_with(chave, ".local")) chave.resize(chave.size() - 6);
    if (chave.find('.') != std::string::npos)
        return host;   // nome de domínio de verdade (ex.: octopi.minhacasa.com): fica como está
    if (auto* dev = GUI::wxGetApp().getDeviceManager()) {
        for (const auto& [id, o] : dev->get_local_machinelist()) {
            if (o == nullptr || o->get_dev_ip().empty()) continue;
            std::string n = boost::algorithm::to_lower_copy(o->get_dev_name());
            if (const auto p = n.find(" ("); p != std::string::npos) n = n.substr(0, p);
            if (n == chave) {
                BOOST_LOG_TRIVIAL(info) << "PrintHost: '" << host << "' trocado pelo IP da impressora " << o->get_dev_ip();
                return esquema + o->get_dev_ip() + porta;
            }
        }
    }
    return host;
}

PrintHost* PrintHost::get_print_host(DynamicPrintConfig *config)
{
    PrinterTechnology tech = ptFFF;

    {
        const auto opt = config->option<ConfigOptionEnum<PrinterTechnology>>("printer_technology");
        if (opt != nullptr) {
            tech = opt->value;
        }
    }

    if (tech == ptFFF) {
        const auto opt = config->option<ConfigOptionEnum<PrintHostType>>("host_type");
        const auto host_type = opt != nullptr ? opt->value : htOctoPrint;

        switch (host_type) {
            case htOctoPrint: return new OctoPrint(config);
            case htDuet:      return new Duet(config);
            case htUltiMaker: return new UltiMaker(config);
            case htFlashAir:  return new FlashAir(config);
            case htAstroBox:  return new AstroBox(config);
            case htRepetier:  return new Repetier(config);
            case htPrusaLink: return new PrusaLink(config);
            case htPrusaConnect: return new PrusaConnect(config);
            case htMKS:       return new MKS(config);
            case htESP3D:       return new ESP3D(config);
            case htCrealityPrint:    return new CrealityPrint(config);
            case htObico:     return new Obico(config);
            case htFlashforge: return new Flashforge(config);
            case htSimplyPrint: return new SimplyPrint(config);
            case htElegooLink: return new ElegooLink(config);
            case ht3DPrinterOS: return new C3DPrinterOS(config);
            case htMoonraker: return new Moonraker(config);
            default:          return nullptr;
        }
    } else {
        return new SL1Host(config);
    }
}

std::string PrintHost::get_print_host_webui(DynamicPrintConfig* config)
{
    if (config == nullptr)
        return {};

    std::string webui_url;
    const auto* host_type_opt = config->option<ConfigOptionEnum<PrintHostType>>("host_type");
    const auto  host_type     = host_type_opt != nullptr ? host_type_opt->value : htOctoPrint;

    switch (host_type) {
    case htElegooLink: {
        webui_url = ElegooLink::get_print_host_webui(config);
        break;
    }
    default: break;
    }

    if (webui_url.empty()) {
        webui_url = config->opt_string("print_host_webui");
        if (webui_url.empty())
            webui_url = config->opt_string("print_host");
        if (webui_url.empty())
            return webui_url;
    }

    const bool has_http_scheme = boost::algorithm::istarts_with(webui_url, "http");
    const bool has_file_scheme = boost::algorithm::istarts_with(webui_url, "file:");

    if (!has_http_scheme && !has_file_scheme)
        webui_url = "http://" + webui_url;

    return webui_url;
}

namespace {

// Moonraker (Klipper's API server) reports a raised exception as { "error": { "code", "message", "traceback" } }
// under every host type that connects to it, often with the cause only in the traceback. Returns the reason to show,
// or empty for any other body.
std::string moonraker_error_reason(const std::string &body)
{
    const auto root = nlohmann::json::parse(body, nullptr, false);
    const auto err  = root.find("error");
    if (err == root.end())
        return {};
    const auto message   = err->find("message");
    const auto traceback = err->find("traceback");
    if (message == err->end() || traceback == err->end() || !message->is_string() || !traceback->is_string())
        return {};

    const auto &msg = message->get_ref<const std::string &>();
    const auto &tb  = traceback->get_ref<const std::string &>();
    if (msg.empty())
        return {};
    const auto end = tb.find_last_not_of(" \t\r\n");
    if (end == std::string::npos)
        return msg;

    // Chained exceptions each start a new traceback; the one that failed the request is the last.
    const auto header = tb.rfind("Traceback (most recent call last):", end);

    // Tornado renders a raised HTTPError as "HTTP <code>: <reason>[ (<detail>)]", and the detail may span lines.
    const auto code = err->find("code");
    if (code != err->end() && code->is_number_integer()) {
        const std::string marker = "HTTP " + std::to_string(code->get<int>()) + ": ";
        const auto        pos    = tb.rfind(marker, end);
        if (pos != std::string::npos && (header == std::string::npos || pos > header) && pos + marker.size() <= end) {
            const std::string reason = tb.substr(pos + marker.size(), end + 1 - pos - marker.size());
            // An HTTPError whose detail equals its reason, like HTTPError(401, "Unauthorized"), renders the phrase twice.
            return reason == msg + " (" + msg + ")" ? msg : reason;
        }
    }

    // Any other exception's type and message are everything from the first unindented line after its frames.
    auto begin = (header == std::string::npos) ? std::string::npos : tb.find('\n', header);
    while (begin != std::string::npos && begin < end) {
        ++begin;
        if (tb[begin] != ' ' && tb[begin] != '\r' && tb[begin] != '\n')
            break;
        begin = tb.find('\n', begin);
    }
    if (begin == std::string::npos || begin > end) {
        const auto nl = tb.rfind('\n', end);
        begin         = (nl == std::string::npos) ? 0 : nl + 1;
    }
    return msg + " (" + tb.substr(begin, end + 1 - begin) + ")";
}

} // namespace

int PrintHost::get_err_code_from_body(const std::string &body)
{
    boost::property_tree::ptree root;
    std::istringstream iss(body);
    try {
        boost::property_tree::read_json(iss, root);
    } catch (const std::exception &ex) {
        BOOST_LOG_TRIVIAL(error) << "PrintHost: response is not valid JSON: " << ex.what();
        return -1;
    }

    return root.get<int>("err", 0);
}

wxString PrintHost::format_error(const std::string &body, const std::string &error, unsigned status) const
{
    if (status != 0) {
        const std::string reason = moonraker_error_reason(body);
        auto wxbody = wxString::FromUTF8(reason.empty() ? body : reason);
        return wxString::Format("HTTP %u: %s", status, wxbody);
    } else {
        if (error.find("curl:Timeout was reached") != std::string::npos) {
            return timed_out_message();
        }else if(error.find("curl:Couldn't resolve host name")!= std::string::npos){
            return _L("The Hostname/IP/URL could not be parsed, please check it and try again.");
        } else if (error.find("Connection was reset") != std::string::npos){
            return _L("File/data transfer interrupted. Please check the printer and network, then try it again.");
        }
        else {
            return wxString::FromUTF8(error.data());
        }
    }
}

wxString PrintHost::timed_out_message()
{
    return _L("Connection timed out. Please check if the printer and computer network are functioning properly, and confirm that they are on the same network.");
}


struct PrintHostJobQueue::priv
{
    // XXX: comment on how bg thread works

    PrintHostJobQueue *q;

    Channel<PrintHostJob> channel_jobs;
    Channel<size_t> channel_cancels;
    size_t job_id = 0;
    int prev_progress = -1;
    fs::path source_to_remove;

    std::thread bg_thread;
    bool bg_exit = false;

    PrintHostQueueDialog *queue_dialog;

    priv(PrintHostJobQueue *q) : q(q) {}

    void emit_progress(int progress);
    void emit_error(wxString error);
    void emit_cancel(size_t id);
    void emit_info(wxString tag, wxString status);
    void start_bg_thread();
    void stop_bg_thread();
    void bg_thread_main();
    void progress_fn(Http::Progress progress, bool &cancel);
    void error_fn(wxString error);
    void info_fn(wxString tag, wxString status);
    void remove_source(const fs::path &path);
    void remove_source();
    void perform_job(PrintHostJob the_job);
};

PrintHostJobQueue::PrintHostJobQueue(PrintHostQueueDialog *queue_dialog)
    : p(new priv(this))
{
    p->queue_dialog = queue_dialog;
}

PrintHostJobQueue::~PrintHostJobQueue()
{
    if (p) { p->stop_bg_thread(); }
}

void PrintHostJobQueue::priv::emit_progress(int progress)
{
    auto evt = new PrintHostQueueDialog::Event(GUI::EVT_PRINTHOST_PROGRESS, queue_dialog->GetId(), job_id, progress);
    wxQueueEvent(queue_dialog, evt);
}

void PrintHostJobQueue::priv::emit_error(wxString error)
{
    auto evt = new PrintHostQueueDialog::Event(GUI::EVT_PRINTHOST_ERROR, queue_dialog->GetId(), job_id, std::move(error));
    wxQueueEvent(queue_dialog, evt);
}

void PrintHostJobQueue::priv::emit_info(wxString tag, wxString status)
{
    auto evt = new PrintHostQueueDialog::Event(GUI::EVT_PRINTHOST_INFO, queue_dialog->GetId(), job_id, std::move(tag), std::move(status));
    wxQueueEvent(queue_dialog, evt);
}

void PrintHostJobQueue::priv::emit_cancel(size_t id)
{
    auto evt = new PrintHostQueueDialog::Event(GUI::EVT_PRINTHOST_CANCEL, queue_dialog->GetId(), id);
    wxQueueEvent(queue_dialog, evt);
}

void PrintHostJobQueue::priv::start_bg_thread()
{
    if (bg_thread.joinable()) { return; }

    std::shared_ptr<priv> p2 = q->p;
    bg_thread = std::thread([p2]() {
        p2->bg_thread_main();
    });
}

void PrintHostJobQueue::priv::stop_bg_thread()
{
    if (bg_thread.joinable()) {
        bg_exit = true;
        channel_jobs.push(PrintHostJob()); // Push an empty job to wake up bg_thread in case it's sleeping
        bg_thread.detach();                // Let the background thread go, it should exit on its own
    }
}

void PrintHostJobQueue::priv::bg_thread_main()
{
    // bg thread entry point

    try {
        // Pick up jobs from the job channel:
        while (! bg_exit) {
            auto job = channel_jobs.pop();   // Sleeps in a cond var if there are no jobs
            if (job.empty()) {
                // This happens when the thread is being stopped
                break;
            }

            source_to_remove = job.upload_data.source_path;

            BOOST_LOG_TRIVIAL(debug) << boost::format("PrintHostJobQueue/bg_thread: Received job: [%1%]: `%2%` -> `%3%`, cancelled: %4%")
                % job_id
                % job.upload_data.upload_path
                % job.printhost->get_host()
                % job.cancelled;

            if (! job.cancelled) {
                perform_job(std::move(job));
            }

            remove_source();
            job_id++;
        }
    } catch (const std::exception &e) {
        emit_error(e.what());
    }

    // Cleanup leftover files, if any
    remove_source();
    auto jobs = channel_jobs.lock_rw();
    for (const PrintHostJob &job : *jobs) {
        remove_source(job.upload_data.source_path);
    }
}

void PrintHostJobQueue::priv::progress_fn(Http::Progress progress, bool &cancel)
{
    if (cancel) {
        // When cancel is true from the start, Http indicates request has been cancelled
        emit_cancel(job_id);
        return;
    }

    if (bg_exit) {
        cancel = true;
        return;
    }

    if (channel_cancels.size_hint() > 0) {
        // Lock both queues
        auto cancels = channel_cancels.lock_rw();
        auto jobs = channel_jobs.lock_rw();

        for (size_t cancel_id : *cancels) {
            if (cancel_id == job_id) {
                cancel = true;
            } else if (cancel_id > job_id) {
                const size_t idx = cancel_id - job_id - 1;
                if (idx < jobs->size()) {
                    jobs->at(idx).cancelled = true;
                    BOOST_LOG_TRIVIAL(debug) << boost::format("PrintHostJobQueue: Job id %1% cancelled") % cancel_id;
                    emit_cancel(cancel_id);
                }
            }
        }

        cancels->clear();
    }

    if (! cancel) {
        int gui_progress = progress.ultotal > 0 ? 100*progress.ulnow / progress.ultotal : 0;
        if (gui_progress != prev_progress) {
            emit_progress(gui_progress);
            prev_progress = gui_progress;
        }
    }
}

void PrintHostJobQueue::priv::error_fn(wxString error)
{
    // check if transfer was not canceled before error occured - than do not show the error
    bool do_emit_err = true;
    if (channel_cancels.size_hint() > 0) {
        // Lock both queues
        auto cancels = channel_cancels.lock_rw();
        auto jobs = channel_jobs.lock_rw();

        for (size_t cancel_id : *cancels) {
            if (cancel_id == job_id) {
                do_emit_err = false;
                emit_cancel(job_id);
            }
            else if (cancel_id > job_id) {
                const size_t idx = cancel_id - job_id - 1;
                if (idx < jobs->size()) {
                    jobs->at(idx).cancelled = true;
                    BOOST_LOG_TRIVIAL(debug) << boost::format("PrintHostJobQueue: Job id %1% cancelled") % cancel_id;
                    emit_cancel(cancel_id);
                }
            }
        }
        cancels->clear();
    }
    if (do_emit_err)
        emit_error(std::move(error));
}

void PrintHostJobQueue::priv::info_fn(wxString tag, wxString status)
{
    emit_info(tag, status);
}

void PrintHostJobQueue::priv::remove_source(const fs::path &path)
{
    if (! path.empty()) {
        boost::system::error_code ec;
        fs::remove(path, ec);
        if (ec) {
            BOOST_LOG_TRIVIAL(error) << boost::format("PrintHostJobQueue: Error removing file `%1%`: %2%") % path % ec;
        }
    }
}

void PrintHostJobQueue::priv::remove_source()
{
    remove_source(source_to_remove);
    source_to_remove.clear();
}

// Filuna U1 (2.5.120, etapa "Trava"): como o programa lê o arquivo para a conferência única
// (Utils/FilunaGCodeSafety.hpp): caminho UTF-8 pelo boost (nomes com acento no Windows) e, num 3MF, o G-code da placa
// (Metadata/plate_<n>.gcode; se não houver, o único plate_*.gcode). Nada é gravado em disco; o arquivo não muda.
namespace Filuna { namespace Safety {
Leitor leitor_do_programa()
{
    constexpr std::uintmax_t limite = 50u * 1024u * 1024u;
    Leitor l;
    l.arquivo = [limite](const std::string& caminho, std::string& conteudo, std::string& codigo) {
        const boost::filesystem::path p(caminho);
        boost::system::error_code     ec;
        const std::uintmax_t          tam = boost::filesystem::file_size(p, ec);
        if (!ec && tam > limite) {
            codigo = "GCODE_EMPTY_OR_TOO_LARGE";
            return false;
        }
        boost::filesystem::ifstream in(p, std::ios::binary);
        if (!in) {
            codigo = "GCODE_FILE_NOT_READABLE";
            return false;
        }
        std::ostringstream texto;
        texto << in.rdbuf();
        if (!in.good() && !in.eof()) {
            codigo = "GCODE_FILE_READ_ERROR";
            return false;
        }
        conteudo = texto.str();
        return true;
    };
    l.placa_3mf = [limite](const std::string& caminho, int placa, std::string& gcode, std::string& codigo) {
        static const std::regex plate_gcode(R"(Metadata/plate_\d+\.gcode)");
        mz_zip_archive zip;
        mz_zip_zero_struct(&zip);
        if (!open_zip_reader(&zip, caminho)) {
            codigo = "GCODE_FILE_NOT_READABLE";
            return false;
        }
        int indice = mz_zip_reader_locate_file(&zip, (boost::format(GCODE_FILE_FORMAT) % placa).str().c_str(), nullptr, 0);
        if (indice < 0) {
            int placas = 0;
            for (mz_uint i = 0, n = mz_zip_reader_get_num_files(&zip); i < n; ++i) {
                mz_zip_archive_file_stat st;
                if (mz_zip_reader_file_stat(&zip, i, &st) && std::regex_match(st.m_filename, plate_gcode))
                    indice = int(i), ++placas;
            }
            if (placas != 1) // o G-code de outra placa imprimiria outra peça
                indice = -1;
        }
        bool ok = false;
        mz_zip_archive_file_stat st;
        if (indice < 0 || !mz_zip_reader_file_stat(&zip, mz_uint(indice), &st))
            codigo = "PLATE_GCODE_NOT_IN_3MF";
        else if (st.m_uncomp_size > limite)
            codigo = "GCODE_EMPTY_OR_TOO_LARGE";
        else {
            size_t tam = 0;
            void*  dados = mz_zip_reader_extract_to_heap(&zip, mz_uint(indice), &tam, 0);
            if (dados == nullptr)
                codigo = "GCODE_FILE_READ_ERROR";
            else {
                gcode.assign(static_cast<const char*>(dados), tam);
                mz_free(dados);
                ok = true;
            }
        }
        close_zip_reader(&zip);
        return ok;
    };
    return l;
}
}} // namespace Filuna::Safety

bool PrintHostJobQueue::upload_job(PrintHostJob &job, PrintHost::ProgressFn progress_fn, PrintHost::ErrorFn error_fn, PrintHost::InfoFn info_fn)
{
    // Captured before upload_data is moved into upload() below.
    const std::string upload_filename = job.upload_data.source_path.filename().string();

    {
        LifecycleEventContext ctx;
        ctx.name = upload_filename;
        ctx.code = LifecycleEvtCode::Ok;
        fire_lifecycle_event(LifecycleEvent::UploadStarted, ctx);
    }

    bool success = false;
    std::string error;
    // A throwing upload must not stop the worker, or later jobs would stay queued forever.
    try {
        // Native Filuna U1 read-only safety gate is enforced directly before
        // the real PrintHost transport (not solely at UI/QA level).
        // This is an exact effective OEM *profile* scope, NOT proof of
        // hardware pairing. An unknown firmware/macro cannot be presumed safe.
        // Never repair/alter G-code, and never auto-accept a collision.
        // 2.5.120: conferência única (a mesma da Farm), regra pela chave filuna_u1_regra (padrão: nova) e um 3MF é
        // conferido pelo G-code da placa de dentro dele (antes era recusado). FILUNA/MOTOR-ORCA-SEGUNDO-PLANO.md seção 14.
        if (Filuna::Safety::eh_u1(job.filuna_effective_printer_model) && !job.filuna_u1_conferir)
            BOOST_LOG_TRIVIAL(warning) << "Filuna U1: conferência da geometria desligada pelo cliente; envio sem conferir";
        if (Filuna::Safety::eh_u1(job.filuna_effective_printer_model) && job.filuna_u1_conferir) {
            const Filuna::Safety::Regra regra = GUI::FilunaChaves::u1_regra_nova() ? Filuna::Safety::Regra::Nova :
                                                                                       Filuna::Safety::Regra::Antiga;
            int placa = 1;
            try {
                placa = std::max(1, std::stoi(job.upload_data.extended("plateindex", "1")));
            } catch (...) {}
            const Filuna::Safety::Conferencia conf =
                Filuna::Safety::conferir_envio(job.filuna_effective_printer_model, job.upload_data.source_path.string(), true,
                                               job.upload_data.use_3mf, regra, placa, Filuna::Safety::leitor_do_programa());
            BOOST_LOG_TRIVIAL(info) << "Filuna U1: conferência (regra " << (regra == Filuna::Safety::Regra::Nova ? "nova" : "antiga")
                                    << (job.upload_data.use_3mf ? ", 3MF placa " + std::to_string(placa) : std::string())
                                    << "): " << conf.codigo << ", deslocamentos conferidos " << conf.relatorio.checked_travels
                                    << ", colisões " << conf.relatorio.collisions.size();
            if (conf.decisao == Filuna::Safety::Report::Decision::Warn)
                // info_fn queues an asynchronous GUI event: it cannot obtain informed consent before upload() starts on
                // this worker. Fail closed. No OEM G-code is altered or re-exported.
                info_fn(wxString::FromUTF8("filuna_u1_safety_warning"), wxString::FromUTF8(conf.texto));
            if (!conf.liberado())
                throw std::runtime_error(conf.texto);
        }
        // Filuna (2.5.114): Creality de fábrica (Ender-3 V3 KE e irmãs) cadastrada como OctoPrint/Klipper ou Moonraker
        // recebe 404, porque a placa não tem essa API (só o caminho da Creality: HTTP /upload/ e WebSocket 9999). Nesse
        // caso o mesmo arquivo vai de novo pelo caminho da Creality, sem o cliente refazer o cadastro. O primeiro erro
        // só aparece se o segundo caminho também falhar.
        const std::string tipo_host = job.printhost ? job.printhost->get_name() : std::string();
        const bool        creality  = boost::icontains(job.filuna_effective_printer_model, "Creality") &&
                              (tipo_host == "OctoPrint" || tipo_host == "Moonraker");
        if (!creality) {
            success = job.printhost->upload(std::move(job.upload_data), std::move(progress_fn), error_fn, std::move(info_fn));
        } else {
            PrintHostUpload copia = job.upload_data;
            wxString        primeiro_erro;
            success = job.printhost->upload(std::move(job.upload_data), progress_fn, [&primeiro_erro](wxString e) { primeiro_erro = e; }, info_fn);
            if (!success && primeiro_erro.Contains("404")) {
                std::string host = job.printhost->get_host();
                for (const char* esquema : {"http://", "https://"})
                    if (boost::istarts_with(host, esquema))
                        host = host.substr(std::string(esquema).size());
                host = host.substr(0, host.find_first_of(":/"));
                BOOST_LOG_TRIVIAL(info) << "Filuna: " << tipo_host << " respondeu 404 numa Creality; tentando o caminho da Creality em " << host;
                DynamicPrintConfig cfg;
                cfg.set_key_value("print_host", new ConfigOptionString(host));
                cfg.set_key_value("print_host_webui", new ConfigOptionString(std::string()));
                cfg.set_key_value("printhost_cafile", new ConfigOptionString(std::string()));
                cfg.set_key_value("printhost_port", new ConfigOptionString(std::string()));
                cfg.set_key_value("printhost_apikey", new ConfigOptionString(std::string()));
                cfg.set_key_value("printhost_ssl_ignore_revoke", new ConfigOptionBool(false));
                success = CrealityPrint(&cfg).upload(std::move(copia), std::move(progress_fn), error_fn, std::move(info_fn));
            } else if (!success) {
                error_fn(primeiro_erro);
            }
        }
    } catch (const std::exception &e) {
        error = e.what();
        // As mensagens do Filuna vêm em UTF-8; a do sistema pode vir na página de código local.
        wxString texto = wxString::FromUTF8(error.c_str());
        if (texto.empty() && !error.empty())
            texto = wxString(error);
        error_fn(texto);
    }

    {
        LifecycleEventContext ctx;
        ctx.name  = upload_filename;
        ctx.code  = success ? LifecycleEvtCode::Ok : LifecycleEvtCode::Error;
        ctx.msg   = error;
        fire_lifecycle_event(LifecycleEvent::UploadFinished, ctx);
    }

    return success;
}

void PrintHostJobQueue::priv::perform_job(PrintHostJob the_job)
{
    emit_progress(0);   // Indicate the upload is starting
    const std::string nome_enviado = the_job.upload_data.upload_path.filename().string();   // Filuna: o envio pode esvaziar o caminho

    bool success = PrintHostJobQueue::upload_job(the_job,
        [this](Http::Progress progress, bool &cancel)   { this->progress_fn(std::move(progress), cancel); },
        [this](wxString error)                          { this->error_fn(std::move(error)); },
        [this](wxString tag, wxString host)             { this->info_fn(std::move(tag), std::move(host)); }
    );

    if (success) {
        emit_progress(100);
        // Filuna 2.5.109 (item 18): envio pelo Filuna (Klipper, OctoPrint, Creality...): o admin vê "Enviado pelo Filuna"
        if (the_job.printhost)
            GUI::FilunaImpressao::envio_marcar({}, the_job.printhost->get_host(),
                                               nome_enviado.empty() ? the_job.upload_data.upload_path.filename().string() : nome_enviado);
        if (the_job.switch_to_device_tab) {
            const auto mainframe = GUI::wxGetApp().mainframe;
            mainframe->request_select_tab(TAB_ID_MONITOR);
        }
    }
}

void PrintHostJobQueue::enqueue(PrintHostJob job)
{
    p->start_bg_thread();
    p->queue_dialog->append_job(job);
    p->channel_jobs.push(std::move(job));
}

void PrintHostJobQueue::cancel(size_t id)
{
    p->channel_cancels.push(id);
}

}
