#include "application/band_plan_data.hpp"

namespace qvn::application {

std::string_view embedded_band_plan_text() noexcept
{
    // Channel centres follow the TSDuck HF band table (BSD-2-Clause).
    // UHF stops at channel 48 where the 700 MHz band is no longer broadcast.
    return R"(europe terrestrial 177500000/7000000*8 474000000/8000000*28
uk terrestrial 474000000/8000000*28
france terrestrial 474000000/8000000*28
botswana terrestrial 474000000/8000000*28
usa atsc 57000000/6000000*3 79000000/6000000*2 177000000/6000000*7 473000000/6000000*23
)";
}

} // namespace qvn::application
