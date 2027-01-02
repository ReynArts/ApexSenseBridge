#pragma once

#include <windows.h>

#include <condition_variable>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace asb::icons {

// What the player is told about a search.
struct Notice {
    enum class Kind { Searching, Found, NotFound, Stopped, Failed, Original }; // Original: the icons of the game itself are back
    enum class Why { Nothing, AntiCheat, NoGame, Asleep, NoBridge, Gone, Error }; // for Failed
    Kind kind = Kind::Searching;
    std::string game;      // its name, as the player knows it
    HWND window = nullptr; // the card appears on the monitor of this window
    Why why = Why::Nothing;
    std::string language; // one of cardLanguages()
    std::string keys;     // that start a search, as the player reads them
};

// The words of a card: what has happened, and what the player can do now (CardTexts.cpp).
struct CardText { std::wstring title, hint; };
[[nodiscard]] CardText cardText(const Notice& notice); // in English where the language is an unknown one
[[nodiscard]] std::vector<std::string> cardLanguages();
[[nodiscard]] std::string windowsLanguage(); // the one of these that the player reads, by the settings of Windows
[[nodiscard]] std::wstring wide(const std::string& text);

// The room for them, in points of a screen with 1080 lines, and the size of the letters. A longer text is written smaller.
inline constexpr float kCardTitleWidth = 223, kCardTitleSize = 15.5f, kCardHintWidth = 271, kCardTextSize = 12.5f;

// Where the window of the card lies on a monitor. The card takes the same share of every screen, whatever its resolution and the scaling of Windows: 1920 x 1080 is scale 1.
struct CardPlace { RECT window; float scale; };
[[nodiscard]] CardPlace cardPlace(const RECT& monitor);

// A small card in the lower right corner over the game, like the notifications of Steam, in the look of Apex Sense Bridge. It takes neither focus nor clicks, and it is not in the pictures that
// the search takes of the screen. "Searching" stays until the next one, all others leave by themselves.
class Toast {
public:
    explicit Toast(bool hidden = true, SIZE screen = {}); // for a look at the design: false = pictures of the screen show it too; as if the monitor had this resolution
    ~Toast();
    Toast(const Toast&) = delete;
    Toast& operator=(const Toast&) = delete;
    void show(Notice notice); // from any thread, returns at once

private:
    void run();

    bool hidden_;
    SIZE screen_;
    std::mutex mutex_;
    std::condition_variable changed_;
    std::optional<Notice> next_;
    bool end_ = false;
    std::thread thread_;
};

} // namespace asb::icons
