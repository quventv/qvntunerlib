#include "adapters/bda/bda_driver.hpp"

#include <algorithm>
#include <cwctype>
#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <string_view>

#include <windows.h>
#include <setupapi.h>
#include <initguid.h>
#include <devpkey.h>

#include "adapters/bda/bda_device_path.hpp"

namespace qvn::adapters {
namespace {

constexpr DWORD longest_property = 4096;

/// @brief Closes a device information set.
class InformationSet final {
public:
    InformationSet() : set_(SetupDiCreateDeviceInfoList(nullptr, nullptr)) {}
    ~InformationSet() { if (set_ != INVALID_HANDLE_VALUE) { SetupDiDestroyDeviceInfoList(set_); } }
    InformationSet(const InformationSet&) = delete;
    InformationSet& operator=(const InformationSet&) = delete;

    [[nodiscard]] bool valid() const noexcept { return set_ != INVALID_HANDLE_VALUE; }
    [[nodiscard]] HDEVINFO get() const noexcept { return set_; }

private:
    HDEVINFO set_;
};

/// @brief Names a failure at a step.
/// @param step The step.
/// @param code The error code of the call.
/// @return The error, ready to be returned.
std::unexpected<BdaDriverError> failed_at(BdaDriverStep step, DWORD code)
{
    return std::unexpected(BdaDriverError{step, static_cast<std::uint32_t>(code)});
}

/// @brief Reads a text property of a device.
/// @param set The information set that holds the device.
/// @param device The device.
/// @param key The property.
/// @return The text, empty when the device has no such text or it is longer than a driver text can be.
std::wstring text_property(HDEVINFO set, SP_DEVINFO_DATA& device, const DEVPROPKEY& key)
{
    DEVPROPTYPE type = 0;
    DWORD size = 0;
    SetupDiGetDevicePropertyW(set, &device, &key, &type, nullptr, 0, &size, 0);
    if (GetLastError() != ERROR_INSUFFICIENT_BUFFER || type != DEVPROP_TYPE_STRING || size < sizeof(wchar_t) || size > longest_property) { return {}; }
    std::wstring text(size / sizeof(wchar_t), L'\0');
    if (!SetupDiGetDevicePropertyW(set, &device, &key, &type, reinterpret_cast<PBYTE>(text.data()), size, nullptr, 0)) { return {}; }
    while (!text.empty() && text.back() == L'\0') { text.pop_back(); }
    return text;
}

/// @brief Tells whether an instance identifier names a function of a composite device.
/// @param instance The instance identifier.
/// @return True when it carries a `&MI_` interface number.
bool is_function(const std::wstring& instance)
{
    std::wstring upper(instance);
    std::ranges::transform(upper, upper.begin(), [](wchar_t each) { return static_cast<wchar_t>(std::towupper(each)); });
    return upper.find(L"&MI_") != std::wstring::npos;
}

} // namespace

std::expected<BdaDriver, BdaDriverError> BdaDriverReader::read(std::string_view path) const
{
    const BdaDevicePath names;
    const auto link = names.interface_path(path);
    if (link.empty()) { return failed_at(BdaDriverStep::interface_path, ERROR_BAD_PATHNAME); }
    InformationSet set;
    if (!set.valid()) { return failed_at(BdaDriverStep::device_set, GetLastError()); }
    SP_DEVICE_INTERFACE_DATA interface_data{};
    interface_data.cbSize = sizeof(interface_data);
    if (!SetupDiOpenDeviceInterfaceW(set.get(), link.c_str(), 0, &interface_data)) {
        const DWORD refused = GetLastError();
        const auto without_reference = names.interface_class_path(path);
        if (without_reference == link || !SetupDiOpenDeviceInterfaceW(set.get(), without_reference.c_str(), 0, &interface_data)) {
            return failed_at(BdaDriverStep::open_interface, refused);
        }
    }
    SP_DEVINFO_DATA device{};
    device.cbSize = sizeof(device);
    DWORD needed = 0;
    // Fails for want of a buffer; fills the device.
    SetupDiGetDeviceInterfaceDetailW(set.get(), &interface_data, nullptr, 0, &needed, &device);
    if (const DWORD answered = GetLastError(); answered != ERROR_INSUFFICIENT_BUFFER || device.DevInst == 0) {
        return failed_at(BdaDriverStep::device_node, answered);
    }
    BdaDriver driver;
    driver.provider = names.narrow(text_property(set.get(), device, DEVPKEY_Device_DriverProvider));
    driver.version = names.narrow(text_property(set.get(), device, DEVPKEY_Device_DriverVersion));
    const auto instance = text_property(set.get(), device, DEVPKEY_Device_InstanceId);
    driver.family = names.narrow(is_function(instance) ? text_property(set.get(), device, DEVPKEY_Device_Parent) : instance);
    return driver;
}
} // namespace qvn::adapters
