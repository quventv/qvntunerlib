#include "server/satip_service.hpp"

namespace qvntuner {

namespace {

/// @brief Stands for the SAT>IP frontend in a build that does not hold it.
class AbsentSatIpService final : public SatIpService {
public:
    /// @inheritdoc
    std::expected<void, Error> start(const qvn::session::Roles& roles, const ServerOptions& options) override
    {
        if (!options.satip.has_value()) { return {}; }
        roles.diagnostics->error("server.satip", "This build does not contain the SAT>IP frontend.");
        return std::unexpected(Error::invalid_option);
    }
};

} // namespace

std::unique_ptr<SatIpService> SatIpServiceMaker::make() const
{
    return std::make_unique<AbsentSatIpService>();
}

} // namespace qvntuner
