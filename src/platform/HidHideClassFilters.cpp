#include "platform/HidHideClassFilters.h"

#include <algorithm>
#include <array>
#include <cwctype>

namespace asb::platform::hidhide {
namespace {

constexpr std::wstring_view kHidHideService = L"HidHide";

constexpr std::array<DeviceClass, 3> kFilteredClasses{
    kHidClass, kXnaCompositeClass, kXboxCompositeClass};

bool equalsIgnoringCase(std::wstring_view left, std::wstring_view right) noexcept {
    return left.size() == right.size() &&
           std::equal(left.begin(), left.end(), right.begin(),
                      [](wchar_t a, wchar_t b) {
                          return std::towlower(a) == std::towlower(b);
                      });
}

}

std::vector<std::wstring> parseUpperFilters(const UpperFiltersValue& value) {
    std::vector<std::wstring> filters;
    if (value.kind == UpperFiltersKind::String) {
        const std::wstring_view data(value.data);
        const auto end = data.find(L'\0');
        const auto entry = data.substr(0, end);
        if (!entry.empty()) filters.emplace_back(entry);
        return filters;
    }
    if (value.kind != UpperFiltersKind::MultiString) return filters;
    std::size_t start = 0;
    for (std::size_t index = 0; index <= value.data.size(); ++index) {
        if (index < value.data.size() && value.data[index] != L'\0') continue;
        if (index > start) filters.emplace_back(value.data, start, index - start);
        start = index + 1;
    }
    return filters;
}

bool containsHidHide(const std::vector<std::wstring>& filters) noexcept {
    return std::any_of(filters.begin(), filters.end(), [](const std::wstring& entry) {
        return equalsIgnoringCase(entry, kHidHideService);
    });
}

std::vector<DeviceClass> filteredClassesOf(
    const std::vector<std::wstring>& targetClassGuids) {
    std::vector<DeviceClass> classes;
    for (const auto& filtered : kFilteredClasses) {
        const bool targeted = std::any_of(
            targetClassGuids.begin(), targetClassGuids.end(),
            [&filtered](const std::wstring& guid) {
                return equalsIgnoringCase(guid, filtered.guid);
            });
        if (targeted) classes.push_back(filtered);
    }
    return classes;
}

std::vector<std::string> classesMissingHidHide(
    const std::vector<DeviceClass>& classes,
    const UpperFiltersReader& readUpperFilters) {
    std::vector<std::string> missing;
    if (!readUpperFilters) return missing;
    for (const auto& deviceClass : classes) {
        const auto value = readUpperFilters(deviceClass.guid);
        if (!value || value->kind == UpperFiltersKind::Unsupported) continue;
        if (!containsHidHide(parseUpperFilters(*value))) {
            missing.emplace_back(deviceClass.name);
        }
    }
    return missing;
}

std::string describeMissingHidHideFilter(
    const std::vector<std::string>& missingClasses) {
    std::string joined;
    for (const auto& name : missingClasses) {
        if (!joined.empty()) joined += ", ";
        joined += name;
    }
    if (joined.empty()) joined = "controller";
    return std::string(kFilterMissingMarker) +
           "HidHide is not registered as an upper filter of the " + joined +
           (missingClasses.size() > 1 ? " device classes" : " device class") +
           ", so it cannot hide the APEX from games. Repair or reinstall "
           "HidHide, then restart Windows.";
}

}
