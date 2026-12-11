/// @file Fuzzes the body of a request to scan.
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <string_view>
#include <variant>

#include "delivery/scan_request_documents.hpp"

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size)
{
    using namespace qvn::delivery;
    const std::string_view body(reinterpret_cast<const char*>(data), size);
    const ScanRequestDocuments documents;
    const auto request = documents.request(body);
    const auto plan = documents.plan(body);
    // The two readers of one body agree: a plan reads as the plan, the configured scan as none, and carriers are no plan.
    if (!request) {
        if (plan) { std::abort(); }
        return 0;
    }
    if (const auto* named = std::get_if<NamedScanBody>(&*request)) {
        if (!plan || !plan->has_value() || **plan != named->plan) { std::abort(); }
    } else if (std::holds_alternative<ConfiguredScanBody>(*request)) {
        if (!plan || plan->has_value()) { std::abort(); }
    } else if (plan) {
        std::abort();
    }
    return 0;
}