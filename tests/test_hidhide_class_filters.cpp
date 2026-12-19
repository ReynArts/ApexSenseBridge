#ifdef NDEBUG
#undef NDEBUG
#endif

#include "platform/HidHideClassFilters.h"

#include <cassert>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace {

using asb::platform::hidhide::UpperFiltersKind;
using asb::platform::hidhide::UpperFiltersValue;

UpperFiltersValue multiString(std::wstring data) {
    return UpperFiltersValue{UpperFiltersKind::MultiString, std::move(data)};
}

std::wstring withNuls(std::initializer_list<std::wstring_view> parts) {
    std::wstring data;
    for (const auto part : parts) {
        data.append(part);
        data.push_back(L'\0');
    }
    data.push_back(L'\0');
    return data;
}

}

int main() {
    using namespace asb::platform::hidhide;
    using Filters = std::vector<std::wstring>;

    assert(parseUpperFilters(UpperFiltersValue{}).empty());
    assert(parseUpperFilters(multiString(L"")).empty());
    assert((parseUpperFilters(multiString(withNuls({L"HidHide"}))) == Filters{L"HidHide"}));
    assert((parseUpperFilters(multiString(withNuls({L"kbdclass", L"HidHide"}))) ==
            Filters{L"kbdclass", L"HidHide"}));
    assert((parseUpperFilters(multiString(withNuls({L"", L"HidHide"}))) ==
            Filters{L"HidHide"}));
    assert((parseUpperFilters(multiString(withNuls({L"A", L"", L"HidHide"}))) ==
            Filters{L"A", L"HidHide"}));
    assert((parseUpperFilters(multiString(std::wstring(L"one\0HidHide", 11))) ==
            Filters{L"one", L"HidHide"}));
    assert((parseUpperFilters(UpperFiltersValue{
                UpperFiltersKind::String, std::wstring(L"HidHide\0\0", 9)}) ==
            Filters{L"HidHide"}));
    assert((parseUpperFilters(UpperFiltersValue{
                UpperFiltersKind::String, std::wstring(L"A\0HidHide\0", 10)}) ==
            Filters{L"A"}));
    assert(parseUpperFilters(UpperFiltersValue{
               UpperFiltersKind::Unsupported, withNuls({L"HidHide"})}).empty());

    assert(!containsHidHide({}));
    assert(!containsHidHide({L"kbdclass", L"mouclass"}));
    assert(containsHidHide({L"HidHide"}));
    assert(containsHidHide({L"OtherFilter", L"hidhide"}));
    assert(containsHidHide({L"HIDHIDE"}));
    assert(!containsHidHide({L"HidHide2", L"MyHidHide", L"HidHide "}));

    assert(filteredClassesOf({}).empty());
    assert(filteredClassesOf({L"{4d36e97d-e325-11ce-bfc1-08002be10318}",
                              L"{36fc9e60-c465-11cf-8056-444553540000}"})
               .empty());
    const auto apex6 = filteredClassesOf(
        {L"{745A17A0-74D3-11D0-B6FE-00A0C90F57DA}",
         L"{D61CA365-5AF4-4486-998B-9DB4734C6CA3}",
         L"{745a17a0-74d3-11d0-b6fe-00a0c90f57da}",
         L"{4D36E97D-E325-11CE-BFC1-08002BE10318}"});
    assert(apex6.size() == 2);
    assert(apex6[0].name == "HIDClass" && apex6[1].name == "XnaComposite");
    const auto apex4 = filteredClassesOf({L"{745A17A0-74D3-11D0-B6FE-00A0C90F57DA}"});
    assert(apex4.size() == 1 && apex4[0].name == "HIDClass");
    const auto gip = filteredClassesOf({L"{05F5CFE2-4733-4950-A6BB-07AAD01A3A84}"});
    assert(gip.size() == 1 && gip[0].name == "XboxComposite");

    std::map<std::wstring, std::optional<UpperFiltersValue>> registry;
    std::vector<std::wstring> queried;
    const UpperFiltersReader reader =
        [&registry, &queried](std::wstring_view guid) -> std::optional<UpperFiltersValue> {
        queried.emplace_back(guid);
        const auto found = registry.find(std::wstring(guid));
        if (found == registry.end()) return std::nullopt;
        return found->second;
    };
    const std::wstring hid(kHidClass.guid);
    const std::wstring xna(kXnaCompositeClass.guid);
    const std::vector<DeviceClass> both{kHidClass, kXnaCompositeClass};

    registry[hid] = multiString(withNuls({L"HidHide"}));
    registry[xna] = multiString(withNuls({L"HidHide"}));
    assert(classesMissingHidHide(both, reader).empty());
    assert((queried == std::vector<std::wstring>{hid, xna}));

    registry[xna] = UpperFiltersValue{};
    assert((classesMissingHidHide(both, reader) == std::vector<std::string>{"XnaComposite"}));

    registry[hid] = multiString(withNuls({L"kbdclass"}));
    assert((classesMissingHidHide(both, reader) ==
            std::vector<std::string>{"HIDClass", "XnaComposite"}));

    registry.erase(xna);
    assert((classesMissingHidHide(both, reader) == std::vector<std::string>{"HIDClass"}));

    registry[hid] = std::nullopt;
    assert(classesMissingHidHide(both, reader).empty());

    registry[hid] = UpperFiltersValue{UpperFiltersKind::Unsupported, L""};
    assert(classesMissingHidHide(both, reader).empty());

    registry[hid] = UpperFiltersValue{UpperFiltersKind::String, L"hidhide"};
    registry[xna] = multiString(withNuls({L"", L"HIDHIDE"}));
    assert(classesMissingHidHide(both, reader).empty());

    registry[hid] = UpperFiltersValue{};
    registry[xna] = UpperFiltersValue{};
    queried.clear();
    assert(classesMissingHidHide({}, reader).empty());
    assert(queried.empty());
    assert(classesMissingHidHide(both, UpperFiltersReader{}).empty());
    assert((classesMissingHidHide({kHidClass}, reader) == std::vector<std::string>{"HIDClass"}));

    const auto two = describeMissingHidHideFilter({"HIDClass", "XnaComposite"});
    assert(two.rfind(kFilterMissingMarker, 0) == 0);
    assert(two.find("HIDClass, XnaComposite device classes") != std::string::npos);
    assert(two.find("Repair or reinstall HidHide") != std::string::npos);
    assert(two.find("1.5.") == std::string::npos);
    const auto one = describeMissingHidHideFilter({"XnaComposite"});
    assert(one.find("XnaComposite device class,") != std::string::npos);
    assert(describeMissingHidHideFilter({}).rfind(kFilterMissingMarker, 0) == 0);
    return 0;
}
