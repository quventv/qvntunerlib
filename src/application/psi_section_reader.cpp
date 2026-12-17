#include "application/psi_section_reader.hpp"

#include <utility>

#include "application/crc32_mpeg.hpp"

namespace qvn::application {

namespace {

/// @brief The value that fills what is left of a packet after the last section.
constexpr std::uint8_t stuffing_byte = 0xFF;
/// @brief The least a section length counts: the rest of the header, one byte of body and the checksum.
constexpr std::size_t least_length = 9;
/// @brief The bit of the second byte that marks a section with the long syntax.
constexpr std::uint8_t syntax_indicator = 0x80;
/// @brief The bit that marks a section as the current one.
constexpr std::uint8_t current_indicator = 0x01;
/// @brief The bytes of a section before the bytes its length counts.
constexpr std::size_t length_prefix_size = 3;
/// @brief The bits of a length byte that belong to the length.
constexpr std::uint8_t length_high_mask = 0x0F;
/// @brief Where the byte that holds the current indicator is in a section.
constexpr std::size_t current_offset = 5;

} // namespace

PsiSectionReader::PsiSectionReader(std::uint8_t table_id, std::string_view name, std::shared_ptr<Diagnostics> diagnostics)
    : table_id_(table_id), name_(name), diagnostics_(std::move(diagnostics))
{
}

void PsiSectionReader::reset() noexcept
{
    pending_.clear();
    last_counter_.reset();
}

std::span<const std::uint8_t> PsiSectionReader::section(std::size_t index) const noexcept
{
    const std::size_t begin = index == 0 ? 0 : ends_[index - 1];
    return std::span<const std::uint8_t>(done_).subspan(begin, ends_[index] - begin);
}

std::size_t PsiSectionReader::feed(Packet packet)
{
    done_.clear();
    ends_.clear();
    const auto header = domain::TransportPacketHeader::parse(packet);
    if (!header) { return 0; }
    if (header->transport_error()) {
        if (!pending_.empty()) { refuse("psi.transport_error", "A packet of the {} was flagged as an error and the section in progress was dropped.", name_); }
        pending_.clear();
        return 0;
    }
    const auto start = header->payload_offset(packet);
    if (!start) { return 0; }
    const auto counter = header->continuity_counter();
    if (last_counter_) {
        if (counter == *last_counter_) { return 0; }
        if (counter != ((*last_counter_ + 1) & domain::continuity_counter_mask) && !pending_.empty()) {
            refuse("psi.continuity", "A packet of the {} was lost and the section in progress was dropped.", name_);
            pending_.clear();
        }
    }
    last_counter_ = counter;
    const auto payload = std::span<const std::uint8_t>(packet).subspan(*start);
    if (header->payload_unit_start()) {
        const std::size_t pointer = payload[0];
        if (1 + pointer > payload.size()) {
            refuse("psi.pointer", "A packet of the {} has a pointer that leaves it and was dropped.", name_);
            pending_.clear();
            return 0;
        }
        if (!pending_.empty() && pointer > 0) {
            pending_.insert(pending_.end(), payload.begin() + 1, payload.begin() + 1 + static_cast<std::ptrdiff_t>(pointer));
            extract();
        }
        if (!pending_.empty()) { refuse("psi.cut_short", "A section of the {} was cut short by the start of the next one.", name_); }
        pending_.assign(payload.begin() + 1 + static_cast<std::ptrdiff_t>(pointer), payload.end());
    } else if (!pending_.empty()) {
        pending_.insert(pending_.end(), payload.begin(), payload.end());
    } else {
        return 0;
    }
    extract();
    return ends_.size();
}

void PsiSectionReader::extract()
{
    while (!pending_.empty()) {
        if (pending_[0] == stuffing_byte) {
            pending_.clear();
            return;
        }
        if (pending_.size() < length_prefix_size) { return; }
        const std::size_t length = (static_cast<std::size_t>(pending_[1] & length_high_mask) << 8) | pending_[2];
        if (pending_[0] != table_id_ || (pending_[1] & syntax_indicator) == 0 || length < least_length || length > most_length) {
            refuse("psi.malformed", "A section of the {} with table {} and length {} was dropped.", name_, pending_[0], length);
            pending_.clear();
            return;
        }
        const std::size_t total = length_prefix_size + length;
        if (pending_.size() < total) { return; }
        const std::span<const std::uint8_t> whole(pending_.data(), total);
        if (Crc32Mpeg().of(whole) != 0) {
            refuse("psi.checksum", "A section of the {} of {} bytes failed its checksum and was dropped.", name_, total);
        } else if ((whole[current_offset] & current_indicator) == 0) {
            diagnostics_->trace("psi.next", "A section of the {} that is not yet current was set aside.", name_);
        } else {
            if (damaged_) {
                damaged_ = false;
                diagnostics_->debug("psi.recovered", "The {} gave a whole section again.", name_);
            }
            done_.insert(done_.end(), whole.begin(), whole.end());
            ends_.push_back(done_.size());
        }
        pending_.erase(pending_.begin(), pending_.begin() + static_cast<std::ptrdiff_t>(total));
    }
}

} // namespace qvn::application