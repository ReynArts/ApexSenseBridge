#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace asb::icons {

// One line of text on a picture, in the pixels of the picture.
struct TextLine {
    int x = 0, y = 0, width = 0, height = 0;
    std::wstring text;
};

// The text on a picture (BGRA, rows without gaps, the fourth byte does not matter), by the text recognition of Windows.
// A line can come up to four times: two languages, two pictures. Nothing readable or no language installed: no lines. Throws std::runtime_error when Windows does not answer.
[[nodiscard]] std::vector<TextLine> words(std::span<const std::uint8_t> bgra, int width, int height);

// What a line stands for on a screen of settings.
struct Entries {
    std::uint32_t which = 0; // one bit for each kind of entry: sound, picture, controls ...
    int count = 1;           // more than one: a row of tabs that was read as one line
};
[[nodiscard]] Entries entries(std::wstring_view text);

// Is the screen of the settings open? The player goes there once in a new game, the search starts by itself. Nothing is pressed for it.
[[nodiscard]] bool settings(std::span<const TextLine> lines);

} // namespace asb::icons
