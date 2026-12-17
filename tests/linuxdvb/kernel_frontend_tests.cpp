#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <sys/ioctl.h>

#include <linux/dvb/frontend.h>

#include "adapters/linuxdvb/kernel_frontend.hpp"

using namespace qvn::adapters::linuxdvb;

namespace {

/// @brief Stands for the kernel: answers each control request from a script and records what was asked.
class ScriptedKernel final : public KernelCalls {
public:
    /// @inheritdoc
    int open_frontend(std::size_t adapter, std::size_t frontend) noexcept override
    {
        opened.emplace_back(adapter, frontend);
        return open_result;
    }

    /// @inheritdoc
    int control(int descriptor, unsigned long request, void* argument) noexcept override
    {
        used.push_back(descriptor);
        requests.push_back(request);
        return answer ? answer(request, argument) : 0;
    }

    /// @inheritdoc
    void close(int descriptor) noexcept override { closed.push_back(descriptor); }

    /// @brief What opening a frontend gives: a descriptor, or a negative error number.
    int open_result = 7;
    /// @brief The answer to a control request; empty for success.
    std::function<int(unsigned long, void*)> answer;
    /// @brief The adapters and frontends opened, in order.
    std::vector<std::pair<std::size_t, std::size_t>> opened;
    /// @brief The descriptors control requests were made on.
    std::vector<int> used;
    /// @brief The control requests made.
    std::vector<unsigned long> requests;
    /// @brief The descriptors closed.
    std::vector<int> closed;
};

/// @brief Opens the frontend 3 of the adapter 2 over a scripted kernel.
/// @param kernel The kernel.
/// @return The session.
std::unique_ptr<FrontendSession> open(ScriptedKernel& kernel)
{
    auto session = KernelFrontendOpener(kernel).open(3, 2);
    REQUIRE(session);
    return std::move(*session);
}

} // namespace

TEST_CASE("The opener opens the node it is given and a session closes it once", "[linuxdvb][kernel]")
{
    ScriptedKernel kernel;
    {
        const auto session = open(kernel);
        CHECK(kernel.closed.empty());
    }
    CHECK(kernel.opened == std::vector<std::pair<std::size_t, std::size_t>>{{3, 2}});
    CHECK(kernel.closed == std::vector<int>{7});
}

TEST_CASE("A frontend that cannot be opened gives its fault and closes nothing", "[linuxdvb][kernel]")
{
    ScriptedKernel kernel;
    for (const auto& [code, fault] : {std::pair{-ENOENT, FrontendFault::gone}, std::pair{-EBUSY, FrontendFault::busy},
             std::pair{-EACCES, FrontendFault::failed}}) {
        kernel.open_result = code;
        const auto session = KernelFrontendOpener(kernel).open(0, 0);
        REQUIRE_FALSE(session);
        CHECK(session.error() == fault);
    }
    CHECK(kernel.closed.empty());
}

TEST_CASE("The frontend description is read with the info request", "[linuxdvb][kernel]")
{
    ScriptedKernel kernel;
    kernel.answer = [](unsigned long request, void* argument) {
        CHECK(request == FE_GET_INFO);
        auto& info = *static_cast<dvb_frontend_info*>(argument);
        std::strncpy(info.name, "Scripted Frontend", sizeof info.name);
        info.frequency_min = 47'000'000;
        info.frequency_max = 862'000'000;
        info.symbol_rate_min = 1;
        info.symbol_rate_max = 2;
        info.caps = static_cast<fe_caps>(FE_CAN_QPSK | FE_CAN_MULTISTREAM);
        return 0;
    };

    const auto info = open(kernel)->info();

    REQUIRE(info);
    CHECK(info->name == "Scripted Frontend");
    CHECK(info->frequency_min == 47'000'000);
    CHECK(info->frequency_max == 862'000'000);
    CHECK(info->symbol_rate_min == 1);
    CHECK(info->symbol_rate_max == 2);
    CHECK(info->caps == static_cast<std::uint32_t>(FE_CAN_QPSK | FE_CAN_MULTISTREAM));
    CHECK(kernel.used == std::vector<int>{7});
}

TEST_CASE("A frontend name with no terminator is read to its last byte and no further", "[linuxdvb][kernel]")
{
    ScriptedKernel kernel;
    kernel.answer = [](unsigned long, void* argument) {
        auto& info = *static_cast<dvb_frontend_info*>(argument);
        std::memset(info.name, 'n', sizeof info.name);
        return 0;
    };

    const auto info = open(kernel)->info();

    REQUIRE(info);
    CHECK(info->name == std::string(sizeof(dvb_frontend_info::name), 'n'));
}

TEST_CASE("The delivery systems are the bytes the enumeration property reports", "[linuxdvb][kernel]")
{
    ScriptedKernel kernel;
    kernel.answer = [](unsigned long request, void* argument) {
        CHECK(request == FE_GET_PROPERTY);
        const auto& set = *static_cast<dtv_properties*>(argument);
        CHECK(set.num == 1);
        CHECK(set.props[0].cmd == DTV_ENUM_DELSYS);
        set.props[0].u.buffer.len = 2;
        set.props[0].u.buffer.data[0] = SYS_DVBT;
        set.props[0].u.buffer.data[1] = SYS_DVBT2;
        return 0;
    };

    const auto systems = open(kernel)->delivery_systems();

    REQUIRE(systems);
    CHECK(*systems == std::vector<std::uint32_t>{SYS_DVBT, SYS_DVBT2});
}

TEST_CASE("A length past the buffer is cut to the buffer", "[linuxdvb][kernel]")
{
    ScriptedKernel kernel;
    kernel.answer = [](unsigned long, void* argument) {
        auto& property = *static_cast<dtv_properties*>(argument)->props;
        property.u.buffer.len = 255;
        std::memset(property.u.buffer.data, 3, sizeof property.u.buffer.data);
        return 0;
    };

    const auto systems = open(kernel)->delivery_systems();

    REQUIRE(systems);
    CHECK(systems->size() == sizeof(dtv_property::u.buffer.data));
}

TEST_CASE("Each statistic is read in the scale its first measure reports", "[linuxdvb][kernel]")
{
    ScriptedKernel kernel;
    kernel.answer = [](unsigned long request, void* argument) {
        CHECK(request == FE_GET_PROPERTY);
        const auto& set = *static_cast<dtv_properties*>(argument);
        CHECK(set.num == 3);
        CHECK(set.props[0].cmd == DTV_STAT_SIGNAL_STRENGTH);
        CHECK(set.props[1].cmd == DTV_STAT_CNR);
        CHECK(set.props[2].cmd == DTV_STAT_PRE_ERROR_BIT_COUNT);
        set.props[0].u.st.len = 1;
        set.props[0].u.st.stat[0].scale = FE_SCALE_DECIBEL;
        set.props[1].u.st.len = 1;
        set.props[1].u.st.stat[0].scale = FE_SCALE_RELATIVE;
        set.props[2].u.st.len = 1;
        set.props[2].u.st.stat[0].scale = FE_SCALE_COUNTER;
        return 0;
    };

    const auto offer = open(kernel)->statistics();

    REQUIRE(offer);
    CHECK(offer->signal_strength == StatisticScale::decibel);
    CHECK(offer->carrier_noise == StatisticScale::relative);
    CHECK(offer->error_bits == StatisticScale::counter);
}

TEST_CASE("A statistic with no measure or with a scale the kernel does not define is not available", "[linuxdvb][kernel]")
{
    ScriptedKernel kernel;
    kernel.answer = [](unsigned long, void* argument) {
        const auto& set = *static_cast<dtv_properties*>(argument);
        set.props[0].u.st.len = 0;
        set.props[0].u.st.stat[0].scale = FE_SCALE_DECIBEL;
        set.props[1].u.st.len = 1;
        set.props[1].u.st.stat[0].scale = 7;
        set.props[2].u.st.len = 1;
        set.props[2].u.st.stat[0].scale = FE_SCALE_NOT_AVAILABLE;
        return 0;
    };

    const auto offer = open(kernel)->statistics();

    REQUIRE(offer);
    CHECK(offer->signal_strength == StatisticScale::not_available);
    CHECK(offer->carrier_noise == StatisticScale::unrecognised);
    CHECK(offer->error_bits == StatisticScale::not_available);
}

TEST_CASE("Every scale the kernel may add later reads as unrecognised in all three statistics", "[linuxdvb][kernel]")
{
    const auto scale = GENERATE(4, 7, 0x80, 0xFF);
    INFO(scale);
    ScriptedKernel kernel;
    kernel.answer = [scale](unsigned long, void* argument) {
        const auto& set = *static_cast<dtv_properties*>(argument);
        for (std::size_t at = 0; at < 3; ++at) {
            set.props[at].u.st.len = 1;
            set.props[at].u.st.stat[0].scale = static_cast<__u8>(scale);
        }
        return 0;
    };

    const auto offer = open(kernel)->statistics();

    REQUIRE(offer);
    CHECK(offer->signal_strength == StatisticScale::unrecognised);
    CHECK(offer->carrier_noise == StatisticScale::unrecognised);
    CHECK(offer->error_bits == StatisticScale::unrecognised);
}

TEST_CASE("A control call that fails gives the fault its error number stands for", "[linuxdvb][kernel]")
{
    ScriptedKernel kernel;
    const auto session = open(kernel);
    for (const auto& [code, fault] : {std::pair{-ENOTTY, FrontendFault::unsupported}, std::pair{-ENODEV, FrontendFault::gone},
             std::pair{-EBUSY, FrontendFault::busy}, std::pair{-EIO, FrontendFault::failed}}) {
        kernel.answer = [code](unsigned long, void*) { return code; };
        CHECK(session->info().error() == fault);
        CHECK(session->delivery_systems().error() == fault);
        CHECK(session->statistics().error() == fault);
    }
}

TEST_CASE("A session only reads: it asks no request that tunes or writes", "[linuxdvb][kernel]")
{
    ScriptedKernel kernel;
    {
        const auto session = open(kernel);
        static_cast<void>(session->info());
        static_cast<void>(session->delivery_systems());
        static_cast<void>(session->statistics());
    }
    CHECK(kernel.requests == std::vector<unsigned long>{FE_GET_INFO, FE_GET_PROPERTY, FE_GET_PROPERTY});
}

TEST_CASE("An enumeration the kernel did not support is unsupported even though the call succeeded", "[linuxdvb][kernel]")
{
    ScriptedKernel kernel;
    kernel.answer = [](unsigned long, void* argument) {
        static_cast<dtv_properties*>(argument)->props[0].result = -EINVAL;
        return 0;
    };

    const auto systems = open(kernel)->delivery_systems();

    REQUIRE_FALSE(systems);
    CHECK(systems.error() == FrontendFault::unsupported);
}

TEST_CASE("An enumeration that failed in the property is its own fault", "[linuxdvb][kernel]")
{
    ScriptedKernel kernel;
    kernel.answer = [](unsigned long, void* argument) {
        static_cast<dtv_properties*>(argument)->props[0].result = -ENODEV;
        return 0;
    };

    const auto systems = open(kernel)->delivery_systems();

    REQUIRE_FALSE(systems);
    CHECK(systems.error() == FrontendFault::gone);
}

TEST_CASE("A statistic the kernel did not support is not available while the others are read", "[linuxdvb][kernel]")
{
    ScriptedKernel kernel;
    kernel.answer = [](unsigned long, void* argument) {
        const auto& set = *static_cast<dtv_properties*>(argument);
        set.props[0].result = -EINVAL;
        set.props[0].u.st.len = 1;
        set.props[0].u.st.stat[0].scale = FE_SCALE_DECIBEL;
        set.props[1].result = 0;
        set.props[1].u.st.len = 1;
        set.props[1].u.st.stat[0].scale = FE_SCALE_DECIBEL;
        set.props[2].result = -EOPNOTSUPP;
        set.props[2].u.st.len = 1;
        set.props[2].u.st.stat[0].scale = FE_SCALE_COUNTER;
        return 0;
    };

    const auto offer = open(kernel)->statistics();

    REQUIRE(offer);
    CHECK(offer->signal_strength == StatisticScale::not_available);
    CHECK(offer->carrier_noise == StatisticScale::decibel);
    CHECK(offer->error_bits == StatisticScale::not_available);
}