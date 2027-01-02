#include "Words.h"

#include <windows.h>

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Globalization.h>
#include <winrt/Windows.Graphics.Imaging.h>
#include <winrt/Windows.Media.Ocr.h>
#include <winrt/Windows.Storage.Streams.h>

#include <algorithm>
#include <bit>
#include <chrono>
#include <cmath>
#include <functional>
#include <iterator>
#include <optional>
#include <stdexcept>
#include <utility>

namespace asb::icons {
namespace {

using namespace winrt::Windows::Graphics::Imaging;
using winrt::Windows::Media::Ocr::OcrEngine;
using Clock = std::chrono::steady_clock;

// --- words in a text. std::regex knows neither the letters nor the word borders of Cyrillic, so this is a small matcher of its own.

WORD kindOf(wchar_t c) { WORD kind = 0; GetStringTypeW(CT_CTYPE1, &c, 1, &kind); return kind; }
bool isSpace(wchar_t c) { return (kindOf(c) & C1_SPACE) != 0; }
bool isWord(wchar_t c) {
    if (c == L'_' || (kindOf(c) & (C1_ALPHA | C1_DIGIT))) return true;
    static constexpr std::pair<int, int> numbers[] = {{0xBC, 0xBE}, {0x2070, 0x2070}, {0x2074, 0x2079}, {0x2080, 0x2089}, {0x2095, 0x209C}, {0x2150, 0x215F}, {0x2189, 0x2189}, {0x2460, 0x249B}, {0x24EA, 0x24FF}, {0x2776, 0x2793}};
    return std::ranges::any_of(numbers, [c](const auto& q) { return c >= q.first && c <= q.second; }); // fractions, small and circled numbers: part of a word here, not for Windows
}
std::size_t letters(std::wstring_view text) { return static_cast<std::size_t>(std::ranges::count_if(text, isWord)); }

std::wstring lower(std::wstring_view text) {
    std::wstring out(text.size(), L'\0');
    if (!text.empty()) LCMapStringEx(LOCALE_NAME_INVARIANT, LCMAP_LOWERCASE, text.data(), static_cast<int>(text.size()), out.data(), static_cast<int>(out.size()), nullptr, nullptr, 0);
    return out;
}

struct Found { std::size_t at = 0, size = 0; };

// The first place where one of the words stands by itself. "звук*" = the word may go on, "^game" = nothing else in the text.
std::optional<Found> find(std::wstring_view text, std::span<const std::wstring_view> ways) {
    for (std::size_t at = 0; at < text.size(); ++at) {
        if (at && isWord(text[at - 1])) continue;
        for (std::wstring_view way : ways) {
            const bool alone = way.front() == L'^', open = way.back() == L'*'; way.remove_prefix(alone); way.remove_suffix(open);
            if (!text.substr(at).starts_with(way)) continue;
            std::size_t end = at + way.size();
            if (open) while (end < text.size() && isWord(text[end])) ++end;
            if (alone ? at == 0 && end == text.size() : end == text.size() || !isWord(text[end])) return Found{at, end - at};
        }
    }
    return std::nullopt;
}

// One line for one thing. The place in the list is the bit in Entries::which.
const std::vector<std::wstring_view> kinds[] = {
    {L"sound", L"audio", L"volume", L"music", L"звук*", L"аудио", L"громкост*", L"музык*"},
    {L"video", L"graphics", L"display", L"screen", L"visuals", L"видео", L"график*", L"экран*", L"диспле*", L"изображени*"},
    {L"controls", L"control", L"controller", L"gamepad", L"управлени*", L"контроллер*", L"геймпад*", L"джойстик*"},
    {L"keyboard", L"mouse", L"key bindings", L"клавиатур*", L"мышь", L"мыши", L"назначение клавиш"},
    {L"language", L"язык*"},
    {L"gameplay", L"game options", L"game settings", L"^game", L"геймпле*", L"игровой процесс", L"^игра", L"^игры"},
    {L"accessibility", L"доступност*", L"специальные возможности"},
    {L"brightness", L"gamma", L"яркост*", L"гамма"},
    {L"resolution", L"разрешени*"},
    {L"subtitles", L"субтитр*"},
    {L"difficulty", L"сложност*"},
    {L"vibration", L"rumble", L"вибраци*"},
    {L"sensitivity", L"чувствительност*"},
    {L"camera", L"камера", L"камеры"},
    {L"interface", L"hud", L"интерфейс*"},
    {L"v-sync", L"vsync", L"hdr", L"синхронизаци*"},
    {L"quality", L"качеств*", L"текстур*"},
};
const std::vector<std::wstring_view> mainMenu = {L"new game", L"quit", L"exit", L"выход", L"выйти"};

// Without the signs in front and one word of a heading: "Настройки звука" speaks of the sound.
std::wstring_view withoutHeading(std::wstring_view text) {
    while (!text.empty() && !isWord(text.front())) text.remove_prefix(1);
    for (std::wstring_view word : {L"настройк*", L"параметр*", L"выбор", L"settings", L"options"}) {
        const bool open = word.back() == L'*'; word.remove_suffix(open);
        if (!text.starts_with(word)) continue;
        std::size_t end = word.size();
        if (open) { while (end < text.size() && isWord(text[end])) ++end; if (end == word.size()) break; }
        const std::size_t gap = end; while (end < text.size() && isSpace(text[end])) ++end;
        if (end > gap) text.remove_prefix(end);
        break;
    }
    constexpr std::wstring_view signs = L" .:>|"; const std::size_t first = text.find_first_not_of(signs);
    return first == text.npos ? std::wstring_view{} : text.substr(first, text.find_last_not_of(signs) - first + 1);
}

// --- the text recognition

std::vector<TextLine> read(const OcrEngine& engine, const SoftwareBitmap& picture, Clock::time_point until) {
    const auto work = engine.RecognizeAsync(picture);
    const auto patience = std::chrono::duration_cast<winrt::Windows::Foundation::TimeSpan>(std::max(until - Clock::now(), Clock::duration::zero()));
    if (work.wait_for(patience) == winrt::Windows::Foundation::AsyncStatus::Started) throw std::runtime_error("the text recognition of Windows does not answer");
    std::vector<TextLine> out;
    for (const auto& line : work.GetResults().Lines()) {
        double left = 1e9, top = 1e9, right = -1e9, bottom = -1e9; // a line has no place of its own, its words have
        for (const auto& word : line.Words()) {
            const auto r = word.BoundingRect(); const double x = r.X, y = r.Y;
            left = std::min(left, x); top = std::min(top, y); right = std::max(right, x + r.Width); bottom = std::max(bottom, y + r.Height);
        }
        std::wstring text(line.Text());
        if (text.empty() || isSpace(text.front())) continue;
        while (isSpace(text.back())) text.pop_back();
        const auto whole = [](double v) { return static_cast<int>(std::lround(v)); };
        out.push_back({whole(left), whole(top), whole(right - left), whole(bottom - top), std::move(text)});
    }
    return out;
}

} // namespace

std::vector<TextLine> words(std::span<const std::uint8_t> bgra, int width, int height) {
    try {
        std::vector<OcrEngine> engines;
        for (const wchar_t* const language : {L"en-US", L"ru"}) if (const auto engine = OcrEngine::TryCreateFromLanguage(winrt::Windows::Globalization::Language(language))) engines.push_back(engine);
        const winrt::Windows::Storage::Streams::Buffer buffer(static_cast<std::uint32_t>(bgra.size())); buffer.Length(buffer.Capacity());
        const std::span<std::uint8_t> pixels(buffer.data(), bgra.size()); std::ranges::copy(bgra, pixels.begin());
        std::vector<TextLine> out; const auto until = Clock::now() + std::chrono::seconds(30);
        for (const bool bright : {false, true}) { // text on a wild background is only read when the background is gone
            for (std::size_t i = 0; i + 4 <= pixels.size(); i += 4) {
                std::uint8_t* const p = &pixels[i]; p[3] = 255;
                if (bright) p[0] = p[1] = p[2] = (p[2] * 19595 + p[1] * 38470 + p[0] * 7471 + 0x8000) >> 16 > 140 ? 0 : 255;
            }
            SoftwareBitmap picture(BitmapPixelFormat::Bgra8, width, height, BitmapAlphaMode::Straight); picture.CopyFromBuffer(buffer);
            for (const OcrEngine& engine : engines) {
                try { std::ranges::move(read(engine, picture, until), std::back_inserter(out)); }
                catch (const winrt::hresult_error&) {} // what cannot be read has no lines, the other readings go on
            }
        }
        return out;
    } catch (const winrt::hresult_error& e) { throw std::runtime_error("the text recognition of Windows: " + winrt::to_string(e.message())); }
}

// The words of entries begin the line or make up half of it at least. A hint that speaks of them (Use the mouse to control the camera) stands for none.
Entries entries(std::wstring_view text) {
    const std::wstring low = lower(text); const std::wstring_view t = withoutHeading(low); const std::size_t all = letters(t);
    std::uint32_t hit = 0, good = 0; std::size_t sum = 0;
    for (std::size_t i = 0; i < std::size(kinds); ++i) {
        const auto found = find(t, kinds[i]);
        if (!found) continue;
        const std::size_t size = letters(t.substr(found->at, found->size)); hit |= 1u << i; sum += size;
        if (found->at == 0 || 2 * size >= all) good |= 1u << i;
    }
    if (std::popcount(hit) >= 3 && 4 * sum > 3 * all) return {hit, std::popcount(hit)}; // a row of tabs
    return {t.size() <= 40 ? good : 0, 1};
}

// As many different entries on as many lines: two, or three where a main menu is on the screen as well.
bool settings(std::span<const TextLine> lines) {
    struct Spot { double middle; int left, right; std::uint32_t which; int count; };
    std::vector<Spot> spots; bool menu = false; // a line is read up to four times (two languages, two pictures)
    for (const TextLine& q : lines) {
        const Entries e = entries(q.text); const double middle = q.y + q.height / 2.0;
        const auto at = std::ranges::find_if(spots, [&](const Spot& s) { return std::abs(middle - s.middle) < 14 && q.x < s.right && s.left < q.x + q.width; });
        if (at != spots.end()) { at->which |= e.which; at->count = std::max(at->count, e.count); }
        else spots.push_back({middle, q.x, q.x + q.width, e.which, e.count});
        const std::wstring low = lower(q.text); menu |= find(low, mainMenu).has_value() || low.find(L"новая игра") != low.npos;
    }
    // Every line gets an entry of its own, a row of tabs as many as it has.
    const Spot* who[std::size(kinds)]{};
    const std::function<bool(const Spot&, std::uint32_t&)> seat = [&](const Spot& s, std::uint32_t& seen) {
        for (std::size_t i = 0; i < std::size(kinds); ++i) {
            if (!(s.which & ~seen & 1u << i)) continue;
            seen |= 1u << i;
            if (!who[i] || seat(*who[i], seen)) { who[i] = &s; return true; }
        }
        return false;
    };
    int seated = 0;
    for (const Spot& s : spots) for (int j = 0; j < s.count; ++j) { std::uint32_t seen = 0; seated += seat(s, seen); }
    return seated >= (menu ? 3 : 2);
}

} // namespace asb::icons
