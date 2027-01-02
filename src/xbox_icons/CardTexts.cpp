// The words of the cards, in the languages of Apex Sense Bridge. tests/watch: every language has every text, and each of them fits on the card.
#include "Common.h"
#include "Toast.h"

#include <array>
#include <filesystem>

namespace asb::icons {

namespace {

// The program that searches never speaks of itself ("I am searching").
enum Text { Searching, SearchingHint, Found, FoundHint, NotFound, NotFoundHint, Stopped, StoppedHint, Original, OriginalHint, Refused, RefusedHint, Failed, NoGame, Asleep, NoBridge, Gone, Error, Texts };

struct Language { std::string_view code; std::array<const wchar_t*, Texts> texts; }; // {}: the keys that start a search

constexpr Language kLanguages[] = {
    {"en", {L"Searching for Xbox icons", L"Leave the controller alone for about a minute", L"Xbox icons are on", L"Saved: next time they come by themselves", L"No icons found", L"Open the settings of the game and try again",
            L"Search stopped", L"Something was pressed. Again: {}", L"Original icons are back", L"Until the game is closed", L"Icons can't be changed", L"This game has anti-cheat protection",
            L"The search did not work", L"The game has to fill the whole screen", L"The controller is asleep: wake it and try again", L"The bridge with virtual controllers is off", L"The game was closed or minimized", L"An error, more about it in the log"}},
    {"fr", {L"Recherche des icônes Xbox", L"Ne touchez pas la manette pendant une minute", L"Icônes Xbox activées", L"Enregistré : automatique la prochaine fois", L"Aucune icône trouvée", L"Ouvrez les réglages du jeu et réessayez",
            L"Recherche arrêtée", L"Touche pressée. Relancer : {}", L"Icônes d’origine rétablies", L"Jusqu’à la fermeture du jeu", L"Icônes non modifiables", L"Ce jeu a une protection anti-triche",
            L"La recherche a échoué", L"Le jeu doit occuper tout l’écran", L"Manette en veille : réveillez-la et réessayez", L"Le pont des manettes virtuelles est arrêté", L"Le jeu a été fermé ou réduit", L"Une erreur, détails dans le journal"}},
    {"es", {L"Buscando iconos de Xbox", L"No toques el mando durante un minuto", L"Iconos de Xbox activados", L"Guardado: la próxima vez, automático", L"No se encontraron iconos", L"Abre los ajustes del juego e inténtalo otra vez",
            L"Búsqueda detenida", L"Se pulsó algo. Repetir: {}", L"Iconos originales de vuelta", L"Hasta que se cierre el juego", L"Iconos no modificables", L"Este juego tiene protección antitrampas",
            L"La búsqueda ha fallado", L"El juego debe ocupar toda la pantalla", L"El mando está en reposo: actívalo y repite", L"El puente con mandos virtuales está apagado", L"El juego se cerró o se minimizó", L"Un error, detalles en el registro"}},
    {"pt", {L"Buscando ícones do Xbox", L"Não toque no controle por um minuto", L"Ícones do Xbox ativados", L"Salvo: na próxima vez, automático", L"Nenhum ícone encontrado", L"Abra as configurações do jogo e repita",
            L"Busca interrompida", L"Algo foi pressionado. Repetir: {}", L"Ícones originais de volta", L"Até o jogo ser fechado", L"Ícones não modificáveis", L"Este jogo tem proteção antitrapaça",
            L"A busca falhou", L"O jogo precisa ocupar a tela inteira", L"O controle está em repouso: acorde-o e repita", L"A ponte com controles virtuais está desligada", L"O jogo foi fechado ou minimizado", L"Um erro, detalhes no registro"}},
    {"ru", {L"Поиск значков Xbox", L"Не трогайте геймпад около минуты", L"Значки Xbox включены", L"Сохранено: дальше включатся сами", L"Значки не нашлись", L"Откройте настройки в меню игры и повторите",
            L"Поиск остановлен", L"Было нажатие. Ещё раз: {}", L"Обычные значки включены", L"До закрытия игры", L"Нельзя заменить значки", L"В этой игре стоит защита от читов",
            L"Поиск не получился", L"Игра должна быть открыта на весь экран", L"Геймпад спит: разбудите его и повторите", L"Не работает мост с виртуальными геймпадами", L"Игра закрылась или свернулась", L"Ошибка, подробности в журнале"}},
    {"vi", {L"Đang tìm biểu tượng Xbox", L"Đừng chạm vào tay cầm trong khoảng một phút", L"Đã bật biểu tượng Xbox", L"Đã lưu: lần sau sẽ tự động bật", L"Không tìm thấy biểu tượng", L"Mở phần cài đặt của trò chơi rồi thử lại",
            L"Đã dừng tìm kiếm", L"Có phím được nhấn. Thử lại: {}", L"Đã trả lại biểu tượng gốc", L"Cho đến khi đóng trò chơi", L"Không thể đổi biểu tượng", L"Trò chơi này có hệ thống chống gian lận",
            L"Tìm kiếm không thành công", L"Trò chơi phải chiếm toàn màn hình", L"Tay cầm đang ngủ: hãy đánh thức rồi thử lại", L"Cầu nối với tay cầm ảo đang tắt", L"Trò chơi đã đóng hoặc bị thu nhỏ", L"Có lỗi, xem chi tiết trong nhật ký"}},
    {"ja", {L"Xboxアイコンを検索中", L"約1分間、コントローラーに触れないでください", L"Xboxアイコンが有効です", L"保存済み：次回から自動で切り替わります", L"アイコンが見つかりません", L"ゲームの設定画面を開いて再試行してください",
            L"検索を停止しました", L"入力がありました。再開：{}", L"元のアイコンに戻しました", L"ゲームを終了するまで", L"アイコンを変更できません", L"このゲームにはチート対策があります",
            L"検索に失敗しました", L"ゲームを全画面で表示してください", L"コントローラーがスリープ中です", L"仮想コントローラーのブリッジが停止中です", L"ゲームが終了または最小化されました", L"エラー：詳細はログをご覧ください"}},
    {"ko", {L"Xbox 아이콘 검색 중", L"약 1분간 컨트롤러를 만지지 마세요", L"Xbox 아이콘 켜짐", L"저장됨: 다음부터 자동으로 켜집니다", L"아이콘을 찾지 못했습니다", L"게임 설정을 열고 다시 시도하세요",
            L"검색이 중지되었습니다", L"입력이 있었습니다. 다시: {}", L"원래 아이콘으로 복원됨", L"게임을 닫을 때까지", L"아이콘을 바꿀 수 없음", L"이 게임에는 치트 방지 기능이 있습니다",
            L"검색하지 못했습니다", L"게임이 전체 화면이어야 합니다", L"컨트롤러가 절전 상태입니다. 깨운 후 다시 시도", L"가상 컨트롤러 브리지가 꺼져 있습니다", L"게임이 종료되었거나 최소화되었습니다", L"오류: 자세한 내용은 로그 참조"}},
    {"zh", {L"正在查找 Xbox 图标", L"请在约一分钟内不要触碰手柄", L"Xbox 图标已启用", L"已保存：下次会自动启用", L"未找到图标", L"请打开游戏的设置菜单后重试",
            L"查找已停止", L"检测到按键。重试：{}", L"已恢复原始图标", L"直到游戏关闭", L"无法更换图标", L"此游戏带有反作弊保护",
            L"查找失败", L"游戏必须占满整个屏幕", L"手柄已休眠：请唤醒后重试", L"虚拟手柄桥接未运行", L"游戏已关闭或最小化", L"出现错误，详情请查看日志"}},
};

const Language* languageOf(std::string_view code) {
    for (const Language& l : kLanguages) if (code.starts_with(l.code)) return &l; // also "pt-BR"
    return nullptr;
}

} // namespace

std::vector<std::string> cardLanguages() { std::vector<std::string> out; for (const Language& l : kLanguages) out.emplace_back(l.code); return out; }

std::string windowsLanguage() {
    wchar_t name[LOCALE_NAME_MAX_LENGTH]{}; if (LCIDToLocaleName(MAKELCID(GetUserDefaultUILanguage(), SORT_DEFAULT), name, LOCALE_NAME_MAX_LENGTH, 0)) if (const auto l = languageOf(std::filesystem::path(name).string()); l && l->code != "en") return std::string(l->code);
    wchar_t list[512]{}; DWORD bytes = sizeof list - 4; // the languages the player has added in Windows: the one of its menus is often English all the same
    if (RegGetValueW(HKEY_CURRENT_USER, L"Control Panel\\International\\User Profile", L"Languages", RRF_RT_REG_MULTI_SZ, nullptr, list, &bytes) != ERROR_SUCCESS) return "en";
    for (const wchar_t* p = list; *p; p += wcslen(p) + 1) if (const auto l = languageOf(std::filesystem::path(p).string()); l && l->code != "en") return std::string(l->code);
    return "en";
}

CardText cardText(const Notice& n) {
    using K = Notice::Kind; using W = Notice::Why; const Language* language = languageOf(n.language); if (!language) language = &kLanguages[0];
    const auto say = [&](Text title, Text hint) {
        CardText out{language->texts[title], language->texts[hint]}; if (const auto at = out.hint.find(L"{}"); at != std::wstring::npos) out.hint.replace(at, 2, wide(n.keys));
        return out;
    };
    switch (n.kind) {
    case K::Searching: return say(Searching, SearchingHint);
    case K::Found: return say(Found, FoundHint);
    case K::NotFound: return say(NotFound, NotFoundHint);
    case K::Stopped: return say(Stopped, StoppedHint);
    case K::Original: return say(Original, OriginalHint);
    case K::Failed: break;
    }
    return n.why == W::AntiCheat ? say(Refused, RefusedHint) : say(Failed, n.why == W::NoGame ? NoGame : n.why == W::Asleep ? Asleep : n.why == W::NoBridge ? NoBridge : n.why == W::Gone ? Gone : Error);
}

} // namespace asb::icons
