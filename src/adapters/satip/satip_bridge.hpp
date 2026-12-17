#pragma once

#include "adapters/native_bridge_library.hpp"
#include "adapters/satip/satip_c.h"
#include "adapters/native_diagnostic_text.hpp"
#include "application/diagnostics.hpp"

#include <cstdint>
#include <string>

namespace qvn::adapters {

/// @brief Resolves the two roles of the SAT>IP C ABI and retains their module.
class SatIpBridge final {
public:
// Each procedure is declared and resolved from this one list.
#define QVN_SI_PROCEDURES(X) \
    X(source_commit) X(client_create) X(client_destroy) X(client_present) X(client_start) X(client_packets) \
    X(client_signal) X(client_stop) X(client_dropped_frames) X(server_create) X(server_start) X(server_stop) X(server_destroy) X(last_error)

    /// @brief Loads the bridge and resolves every procedure.
    /// @param diagnostics Receives a warning when the bridge came from the folder of the executable; it outlives the call.
    /// @exception std::runtime_error The module is absent, of another version, or lacks a procedure.
    explicit SatIpBridge(application::Diagnostics& diagnostics)
    {
        if (library_.beside_executable()) {
            diagnostics.warning("satip.bridge_folder", "The folder of the library could not be read; {} was loaded from the folder of the executable.", library_.label());
        }
        library_.require_minor("qvn_si_minor_version", QVN_SI_ABI_MINOR);
#define QVN_RESOLVE(name) name = library_.load<decltype(name)>("qvn_si_" #name);
        QVN_SI_PROCEDURES(QVN_RESOLVE)
#undef QVN_RESOLVE
    }

#define QVN_DECLARE(name) decltype(&qvn_si_##name) name = nullptr;
    QVN_SI_PROCEDURES(QVN_DECLARE)
#undef QVN_DECLARE
#undef QVN_SI_PROCEDURES
    /// @brief Reads the safe diagnostic of one handle or the caller-thread create operation.
    /// @param client The client handle, or null.
    /// @param server The server handle, or null.
    /// @return The diagnostic, with any unknown text replaced by a fixed code.
    [[nodiscard]] std::string diagnostic(qvn_si_client* client, qvn_si_server* server) const
    {
        return NativeDiagnosticText().read([&](char* bytes, std::uint64_t capacity) {
            return last_error(client, server, bytes, capacity);
        });
    }

private:
    NativeBridgeLibrary library_{"qvn_satip_bridge", QVN_SI_ABI_VERSION, "qvn_si_version"};
};

} // namespace qvn::adapters
