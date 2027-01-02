#include "Toast.h"

#include "Common.h"
#include "GameProcess.h"
#include "Search.h"

#include <d2d1.h>
#include <dwmapi.h>
#include <dwrite.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <cmath>

namespace asb::icons {

using Microsoft::WRL::ComPtr;

namespace {

// In points of a screen at 100 %.
constexpr float kCardWidth = 372, kCardHeight = 88, kRadius = 16, kShadow = 26, kMargin = 18, kLogo = 52, kRing = 34;
static_assert(kCardTitleWidth == kCardWidth - 18 - kLogo - 15 - 12 - kRing - 18 && kCardHintWidth == kCardWidth - 18 - kLogo - 15 - 16);
constexpr double kIn = .32, kOut = .24, kStay = 6;

D2D1_COLOR_F color(std::uint32_t rgb, float alpha = 1) { return D2D1::ColorF(rgb, alpha); }

void must(HRESULT r) { if (FAILED(r)) throw std::runtime_error(std::format("the card could not be drawn: {:#x}", static_cast<unsigned>(r))); }

// The window of the card and everything it is drawn with. Lives in the thread of the Toast.
class Card {
public:
    explicit Card(bool hidden) {
        WNDCLASSW c{}; c.lpfnWndProc = DefWindowProcW; c.lpszClassName = L"ApexSenseBridge.Toast"; c.hInstance = GetModuleHandleW(nullptr); RegisterClassW(&c);
        window_ = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOPMOST | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, c.lpszClassName, L"Apex Sense Bridge", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, c.hInstance, nullptr);
        if (!window_) throw std::runtime_error("no window for the card");
        if (hidden) SetWindowDisplayAffinity(window_, WDA_EXCLUDEFROMCAPTURE);
        must(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, factory_.GetAddressOf()));
        must(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(write_.GetAddressOf())));
        speak("en");
    }
    void speak(const std::string& language) { // the letters of Chinese and Japanese look different, though they have the same numbers
        if (std::exchange(language_, language) == language) return;
        const auto format = [&](float size, DWRITE_FONT_WEIGHT weight, ComPtr<IDWriteTextFormat>& out) {
            must(write_->CreateTextFormat(L"Segoe UI", nullptr, weight, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, size, language == "zh" ? L"zh-Hans" : wide(language).c_str(), out.ReleaseAndGetAddressOf())); out->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
            ComPtr<IDWriteInlineObject> dots; const DWRITE_TRIMMING trim{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0}; if (SUCCEEDED(write_->CreateEllipsisTrimmingSign(out.Get(), &dots))) out->SetTrimming(&trim, dots.Get());
        };
        format(kCardTitleSize, DWRITE_FONT_WEIGHT_SEMI_BOLD, title_); format(kCardTextSize, DWRITE_FONT_WEIGHT_NORMAL, text_); format(12, DWRITE_FONT_WEIGHT_SEMI_BOLD, number_);
        number_->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER); number_->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    }
    ~Card() { release(); DestroyWindow(window_); }
    Card(const Card&) = delete;
    Card& operator=(const Card&) = delete;

    void place(const Notice& notice, SIZE screen) { // the corner of the monitor the game is on; the game may change its resolution at any time
        MONITORINFO monitor{sizeof monitor}; GetMonitorInfoW(MonitorFromWindow(notice.window ? notice.window : GetForegroundWindow(), MONITOR_DEFAULTTOPRIMARY), &monitor); RECT all = monitor.rcMonitor;
        if (screen.cx) all = {all.left, all.top, all.left + screen.cx, all.top + screen.cy};
        const auto [window, scale] = cardPlace(all); const int width = window.right - window.left, height = window.bottom - window.top; at_ = {window.left, window.top};
        if (width != width_ || height != height_ || scale != scale_) { release(); width_ = width; height_ = height; scale_ = scale; create(); }
        SetWindowPos(window_, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOACTIVATE | SWP_NOMOVE | SWP_NOSIZE); // a game that comes back to the front lies over it otherwise
    }

    // shown: 0 = below the edge of the screen .. 1 = in its place. seconds: since the search began, or since the card came.
    void draw(const Notice& notice, double shown, double seconds) {
        target_->BeginDraw(); target_->Clear(color(0, 0)); const float down = static_cast<float>(1 - shown) * (kCardHeight + kMargin + 10);
        target_->SetTransform(D2D1::Matrix3x2F::Scale(scale_, scale_, {0, 0}) * D2D1::Matrix3x2F::Translation(0, down * scale_));
        const D2D1_RECT_F card = D2D1::RectF(kShadow, kShadow, kShadow + kCardWidth, kShadow + kCardHeight);
        for (int i = 0; i < 13; ++i) { const float grow = 1.9f * static_cast<float>(13 - i); fill(D2D1::RoundedRect(D2D1::RectF(card.left - grow, card.top - grow + 5, card.right + grow, card.bottom + grow + 3), kRadius + grow, kRadius + grow), color(0, .028f)); }
        const D2D1_GRADIENT_STOP stops[] = {{0, color(0x14275A)}, {.5f, color(0x0B1633)}, {1, color(0x070B18)}}; ComPtr<ID2D1GradientStopCollection> collection; ComPtr<ID2D1LinearGradientBrush> back; // ConsoleBackdrop of the tray, a little lighter: here it lies on a dark game
        must(target_->CreateGradientStopCollection(stops, 3, &collection)); must(target_->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties({card.left, card.top}, {card.right, card.bottom + 60}), collection.Get(), &back));
        target_->FillRoundedRectangle(D2D1::RoundedRect(card, kRadius, kRadius), back.Get());
        brush_->SetColor(color(0xFFFFFF, .10f)); target_->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(card.left + .5f, card.top + .5f, card.right - .5f, card.bottom - .5f), kRadius, kRadius), brush_.Get(), 1);

        const float middle = (card.top + card.bottom) / 2; const D2D1_RECT_F logo = D2D1::RectF(card.left + 18, middle - kLogo / 2, card.left + 18 + kLogo, middle + kLogo / 2);
        if (logo_) target_->DrawBitmap(logo_.Get(), logo, 1, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
        const float left = logo.right + 15, right = card.right - 18 - kRing - 12; const CardText words = cardText(notice); speak(notice.language);
        write(words.title, title_.Get(), D2D1::RectF(left, card.top + 13, right, card.top + 35), color(0xF4F6FB));
        write(wide(notice.game), text_.Get(), D2D1::RectF(left, card.top + 35, right, card.top + 53), color(0xAAB4CC));
        write(words.hint, text_.Get(), D2D1::RectF(left, card.top + 53, card.right - 16, card.top + 72), color(0x7F8BAA));
        sign(notice.kind, {card.right - 18 - kRing / 2, card.top + 13 + kRing / 2}, seconds);
        target_->SetTransform(D2D1::Matrix3x2F::Identity()); must(target_->EndDraw());

        SIZE size{width_, height_}; POINT zero{}; BLENDFUNCTION blend{AC_SRC_OVER, 0, static_cast<BYTE>(255 * std::min(1., shown * 2)), AC_SRC_ALPHA};
        UpdateLayeredWindow(window_, nullptr, &at_, &size, memory_, &zero, 0, &blend, ULW_ALPHA);
        if (!IsWindowVisible(window_)) ShowWindow(window_, SW_SHOWNOACTIVATE);
    }
    void hide() const { ShowWindow(window_, SW_HIDE); }

private:
    void create() {
        BITMAPINFO info{}; info.bmiHeader = {sizeof info.bmiHeader, width_, -height_, 1, 32, BI_RGB, 0, 0, 0, 0, 0}; void* bits = nullptr;
        memory_ = CreateCompatibleDC(nullptr); bitmap_ = CreateDIBSection(memory_, &info, DIB_RGB_COLORS, &bits, nullptr, 0); old_ = SelectObject(memory_, bitmap_);
        const auto how = D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96, 96); // in software: the graphics card belongs to the game
        must(factory_->CreateDCRenderTarget(&how, &target_));
        const RECT all{0, 0, width_, height_}; must(target_->BindDC(memory_, &all)); target_->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE); must(target_->CreateSolidColorBrush(color(0), &brush_)); loadLogo();
    }
    void release() {
        logo_.Reset(); brush_.Reset(); target_.Reset();
        if (memory_) { SelectObject(memory_, old_); DeleteObject(bitmap_); DeleteDC(memory_); memory_ = nullptr; }
    }
    void loadLogo() { // the icon of this program
        wchar_t path[1024]; GetModuleFileNameW(nullptr, path, 1024); const int size = static_cast<int>(std::lround(kLogo * scale_)); HICON icon = nullptr; UINT id = 0;
        if (PrivateExtractIconsW(path, 0, size, size, &icon, &id, 1, 0) != 1 || !icon) return;
        ComPtr<IWICImagingFactory> wic; ComPtr<IWICBitmap> image; ComPtr<IWICFormatConverter> premultiplied;
        if (SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic))) && SUCCEEDED(wic->CreateBitmapFromHICON(icon, &image)) && SUCCEEDED(wic->CreateFormatConverter(&premultiplied))
            && SUCCEEDED(premultiplied->Initialize(image.Get(), GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom))) target_->CreateBitmapFromWicBitmap(premultiplied.Get(), nullptr, &logo_);
        DestroyIcon(icon);
    }
    void fill(const D2D1_ROUNDED_RECT& shape, const D2D1_COLOR_F& c) { brush_->SetColor(c); target_->FillRoundedRectangle(shape, brush_.Get()); }
    void write(const std::wstring& text, IDWriteTextFormat* format, const D2D1_RECT_F& box, const D2D1_COLOR_F& c) { // a little smaller when it is too long, and cut off only when that is not enough
        const auto length = static_cast<UINT32>(text.size()); const float room = box.right - box.left; ComPtr<IDWriteTextLayout> layout; must(write_->CreateTextLayout(text.c_str(), length, format, 4096, box.bottom - box.top, &layout)); DWRITE_TEXT_METRICS m{}; must(layout->GetMetrics(&m));
        if (m.width > room) layout->SetFontSize(format->GetFontSize() * std::max(.8f, room / m.width), {0, length});
        layout->SetMaxWidth(room);
        brush_->SetColor(c); target_->DrawTextLayout({box.left, box.top}, layout.Get(), brush_.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
    }
    void line(std::initializer_list<D2D1_POINT_2F> points, D2D1_POINT_2F c, const D2D1_COLOR_F& with) {
        ComPtr<ID2D1PathGeometry> path; ComPtr<ID2D1GeometrySink> sink; must(factory_->CreatePathGeometry(&path)); must(path->Open(&sink)); bool first = true;
        for (const auto& p : points) { const D2D1_POINT_2F at{c.x + p.x, c.y + p.y}; if (std::exchange(first, false)) sink->BeginFigure(at, D2D1_FIGURE_BEGIN_HOLLOW); else sink->AddLine(at); }
        sink->EndFigure(D2D1_FIGURE_END_OPEN); must(sink->Close()); brush_->SetColor(with); target_->DrawGeometry(path.Get(), brush_.Get(), 2.4f, round());
    }
    ID2D1StrokeStyle* round() {
        if (!round_) factory_->CreateStrokeStyle(D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_LINE_JOIN_ROUND), nullptr, 0, &round_);
        return round_.Get();
    }
    void sign(Notice::Kind kind, D2D1_POINT_2F c, double seconds) {
        constexpr float r = kRing / 2 - 1.5f;
        if (kind == Notice::Kind::Searching) { // a ring that turns, with the seconds in it
            brush_->SetColor(color(0x2A3552)); target_->DrawEllipse(D2D1::Ellipse(c, r, r), brush_.Get(), 2.6f);
            const float from = static_cast<float>(std::fmod(seconds * 4.2, 6.2831853)); std::vector<D2D1_POINT_2F> arc; for (int i = 0; i <= 24; ++i) { const float a = from + 1.7f * static_cast<float>(i) / 24; arc.push_back({r * std::cos(a), r * std::sin(a)}); }
            ComPtr<ID2D1PathGeometry> path; ComPtr<ID2D1GeometrySink> sink; must(factory_->CreatePathGeometry(&path)); must(path->Open(&sink)); sink->BeginFigure({c.x + arc[0].x, c.y + arc[0].y}, D2D1_FIGURE_BEGIN_HOLLOW);
            for (std::size_t i = 1; i < arc.size(); ++i) sink->AddLine({c.x + arc[i].x, c.y + arc[i].y});
            sink->EndFigure(D2D1_FIGURE_END_OPEN); must(sink->Close()); brush_->SetColor(color(0x5B8CFF)); target_->DrawGeometry(path.Get(), brush_.Get(), 2.6f, round());
            write(std::to_wstring(static_cast<int>(seconds)), number_.Get(), D2D1::RectF(c.x - r, c.y - r, c.x + r, c.y + r - 1), color(0xC6D3F2)); return;
        }
        const bool good = kind == Notice::Kind::Found, bad = kind == Notice::Kind::Failed; const std::uint32_t c1 = good ? 0x34D399 : bad ? 0xFF6B81 : kind == Notice::Kind::Original ? 0x8DB7FF : 0xFBBF4D;
        brush_->SetColor(color(c1, .16f)); target_->FillEllipse(D2D1::Ellipse(c, r + 1.5f, r + 1.5f), brush_.Get());
        if (good || kind == Notice::Kind::Original) line({{-6, .5f}, {-1.8f, 4.8f}, {6.4f, -4.4f}}, c, color(c1));
        else if (bad) { line({{-4.6f, -4.6f}, {4.6f, 4.6f}}, c, color(c1)); line({{4.6f, -4.6f}, {-4.6f, 4.6f}}, c, color(c1)); }
        else { line({{0, -6.5f}, {0, 1.5f}}, c, color(c1)); line({{0, 6.2f}, {0, 6.3f}}, c, color(c1)); }
    }

    std::string language_;
    HWND window_ = nullptr;
    HDC memory_ = nullptr;
    HBITMAP bitmap_ = nullptr;
    HGDIOBJ old_ = nullptr;
    POINT at_{};
    int width_ = 0, height_ = 0;
    float scale_ = 1;
    ComPtr<ID2D1Factory> factory_;
    ComPtr<IDWriteFactory> write_;
    ComPtr<IDWriteTextFormat> title_, text_, number_;
    ComPtr<ID2D1DCRenderTarget> target_;
    ComPtr<ID2D1SolidColorBrush> brush_;
    ComPtr<ID2D1StrokeStyle> round_;
    ComPtr<ID2D1Bitmap> logo_;
};

} // namespace

CardPlace cardPlace(const RECT& monitor) {
    const float scale = std::max(.5f, std::min(static_cast<float>(monitor.right - monitor.left) / 1920, static_cast<float>(monitor.bottom - monitor.top) / 1080)); // the smaller one: a very wide or an upright screen
    const auto pixels = [&](float points) { return static_cast<LONG>(std::ceil(points * scale)); }; // it ends at the edges of the monitor: nothing of the shadow on the one beside it
    return {{monitor.right - pixels(kShadow + kCardWidth + kMargin), monitor.bottom - pixels(kShadow + kCardHeight + kMargin), monitor.right, monitor.bottom}, scale};
}

std::wstring wide(const std::string& text) {
    std::wstring out(static_cast<std::size_t>(MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0)), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(), static_cast<int>(out.size())); return out;
}

Toast::Toast(bool hidden, SIZE screen) : hidden_(hidden), screen_(screen), thread_([this] { run(); }) {}
Toast::~Toast() { { const std::lock_guard lock(mutex_); end_ = true; } changed_.notify_one(); thread_.join(); }
void Toast::show(Notice notice) { { const std::lock_guard lock(mutex_); next_ = std::move(notice); } changed_.notify_one(); }

void Toast::run() {
    SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2); const bool com = SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)); std::unique_ptr<Card> card;
    const auto ease = [](double x) { return 1 - std::pow(1 - std::clamp(x, 0., 1.), 3); };
    try {
        for (std::unique_lock lock(mutex_);;) {
            changed_.wait(lock, [&] { return end_ || next_; }); // no card: no work at all
            if (end_) break;
            Notice now = *std::exchange(next_, {}); lock.unlock();
            if (!card) card = std::make_unique<Card>(hidden_);
            card->place(now, screen_); double begin = clockSeconds(), leave = 0, placed = begin; const double came = begin;
            for (;;) { // until the card is gone again
                const double t = clockSeconds();
                { const std::lock_guard look(mutex_);
                  if (end_) break;
                  if (next_) { now = *std::exchange(next_, {}); begin = t; leave = 0; placed = 0; } } // the next state takes the place of this one, without a new way in
                if (now.kind != Notice::Kind::Searching && !leave && t - begin > kStay) leave = t;
                if (t - placed > 1) { card->place(now, screen_); placed = t; }
                const double shown = std::min(ease((t - came) / kIn), leave ? 1 - ease((t - leave) / kOut) : 1.);
                if (leave && t - leave >= kOut) break;
                card->draw(now, shown, t - begin); MSG m; while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&m);
                if (t - came < kIn || leave) DwmFlush(); else Sleep(now.kind == Notice::Kind::Searching ? 30 : 60); // as smooth as the screen on the way in and out, easy on the processor in between
            }
            card->hide(); lock.lock();
        }
    } catch (const std::exception&) {} // no card is no reason to stop a search
    card.reset(); if (com) CoUninitialize();
}

} // namespace asb::icons
