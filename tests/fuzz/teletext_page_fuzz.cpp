/// @file Fuzzes the assembly and rendering of teletext pages.
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <optional>

#include "application/silent_diagnostics.hpp"
#include "application/teletext/page_assembler.hpp"

namespace {

/// @brief Stops the run when a page it is given is out of range.
class PageCounter final : public qvn::application::teletext::TeletextPageSink {
public:
    /// @inheritdoc
    void page(const qvn::application::teletext::TeletextPage& completed) override
    {
        for (std::size_t row = 0; row < qvn::application::teletext::TeletextPage::rows; ++row) {
            for (const auto& cell : completed.row(row)) {
                if (cell.character > 0x10FFFF) { std::abort(); }
            }
        }
        if (completed.header().magazine < 1 || completed.header().magazine > 8) { std::abort(); }
    }
};

} // namespace

/// @brief Runs one input of the fuzzer.
/// @param data The bytes of the input.
/// @param size The number of bytes.
/// @return Always 0.
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size)
{
    using namespace qvn::application::teletext;
    PageCounter sink;
    TeletextAssemblyStats assembly;
    TeletextRenderStats rendering;
    qvn::application::SilentDiagnostics diagnostics;
    TeletextPageAssembler assembler(sink, assembly, rendering, diagnostics);
    // A unit is magazine, row, flags and the data block.
    constexpr std::size_t unit = 3 + TeletextPacket::data_size;
    for (std::size_t at = 0; at + unit <= size; at += unit) {
        const std::uint8_t flags = data[at + 2];
        TeletextPacket packet{.magazine = static_cast<std::uint8_t>(1 + (data[at] & 7U)), .row = static_cast<std::uint8_t>(data[at + 1] & 31U),
            .subtitle = (flags & 1U) != 0, .data = {}, .pts = (flags & 2U) != 0 ? std::optional<std::uint64_t>(static_cast<std::uint64_t>(data[at]) << 25 | at) : std::nullopt};
        for (std::size_t each = 0; each < TeletextPacket::data_size; ++each) { packet.data[each] = data[at + 3 + each]; }
        assembler.packet(packet);
    }
    assembler.flush();
    return 0;
}