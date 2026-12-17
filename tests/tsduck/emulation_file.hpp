#pragma once

#include <filesystem>
#include <fstream>
#include <string>

namespace qvn::testing {

/// @brief Writes the file that makes the tuner emulator of TSDuck replay a recording as one DVB-T2 channel at 546 MHz.
class EmulationFile final {
public:
    /// @brief Writes the file.
    /// @param xml Where the file is written.
    /// @param recording The transport stream to replay.
    /// @return True when the file was written.
    [[nodiscard]] bool write(const std::filesystem::path& xml, const std::filesystem::path& recording) const
    {
        std::string name;
        for (const auto each : recording.generic_u8string()) {
            if (each == u8'&') { name += "&amp;"; }
            else if (each == u8'"') { name += "&quot;"; }
            else if (each == u8'<') { name += "&lt;"; }
            else { name.push_back(static_cast<char>(each)); }
        }
        std::ofstream file(xml);
        file << "<tsduck><tuner type=\"DVB-T\"/><channel frequency=\"546000000\" delivery=\"DVB-T2\""
             << " bandwidth=\"8000000\" file=\"" << name << "\"/></tsduck>";
        return file.good();
    }
};

} // namespace qvn::testing