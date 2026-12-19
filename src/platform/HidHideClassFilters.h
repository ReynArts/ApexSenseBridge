#pragma once

#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace asb::platform::hidhide {

struct DeviceClass {
    std::string_view name;
    std::wstring_view guid;
};

inline constexpr DeviceClass kHidClass{
    "HIDClass", L"{745a17a0-74d3-11d0-b6fe-00a0c90f57da}"};
inline constexpr DeviceClass kXnaCompositeClass{
    "XnaComposite", L"{d61ca365-5af4-4486-998b-9db4734c6ca3}"};
inline constexpr DeviceClass kXboxCompositeClass{
    "XboxComposite", L"{05f5cfe2-4733-4950-a6bb-07aad01a3a84}"};

inline constexpr std::string_view kFilterMissingMarker = "HidHide filter missing: ";

enum class UpperFiltersKind { Absent, String, MultiString, Unsupported };

struct UpperFiltersValue {
    UpperFiltersKind kind = UpperFiltersKind::Absent;
    std::wstring data;
};

using UpperFiltersReader =
    std::function<std::optional<UpperFiltersValue>(std::wstring_view classGuid)>;

[[nodiscard]] std::vector<std::wstring> parseUpperFilters(
    const UpperFiltersValue& value);

[[nodiscard]] bool containsHidHide(
    const std::vector<std::wstring>& filters) noexcept;

[[nodiscard]] std::vector<DeviceClass> filteredClassesOf(
    const std::vector<std::wstring>& targetClassGuids);

[[nodiscard]] std::vector<std::string> classesMissingHidHide(
    const std::vector<DeviceClass>& classes,
    const UpperFiltersReader& readUpperFilters);

[[nodiscard]] std::string describeMissingHidHideFilter(
    const std::vector<std::string>& missingClasses);

}
