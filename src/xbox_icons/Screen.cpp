#include "Screen.h"

#include "PadRouter.h"

#include <d3d11.h>
#include <dxgi1_2.h>
#include <wrl/client.h>

#include <algorithm>
#include <cstring>
#include <format>

#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dxgi.lib")

namespace asb::icons {

using Microsoft::WRL::ComPtr;

struct Screen::Duplication {
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    ComPtr<IDXGIOutputDuplication> output;
    ComPtr<ID3D11Texture2D> copy;
    RECT monitor{};
};

Screen::Screen(HWND window) : window_(window) {
    if (const long r = open()) throw std::runtime_error(std::format("screen capture failed: {:#x}", static_cast<unsigned long>(r)));
    const RECT& m = duplication_->monitor; RECT w{}; GetWindowRect(window, &w); width_ = m.right - m.left; height_ = m.bottom - m.top;
    if (w.right - w.left <= 300) throw std::runtime_error("no game window");
    box_ = {std::max(0L, w.left - m.left), std::max(0L, w.top - m.top), std::min<long>(width_, w.right - m.left), std::min<long>(height_, w.bottom - m.top)};
    picture_.width = std::max(0L, box_.right - box_.left); picture_.height = std::max(0L, box_.bottom - box_.top); picture_.pixels.resize(picture_.points() * 4);
}

Screen::~Screen() = default;

// The monitor that shows the window.
long Screen::open() {
    duplication_.reset(); duplication_ = std::make_unique<Duplication>(); any_ = false; Duplication& d = *duplication_; // the old one first: a program gets each monitor only once
    const HMONITOR wanted = MonitorFromWindow(window_, MONITOR_DEFAULTTOPRIMARY); ComPtr<IDXGIFactory1> factory; HRESULT r = CreateDXGIFactory1(IID_PPV_ARGS(&factory));
    if (FAILED(r)) return r;
    r = DXGI_ERROR_NOT_FOUND; ComPtr<IDXGIAdapter1> adapter;
    for (UINT i = 0; !d.output && factory->EnumAdapters1(i, adapter.ReleaseAndGetAddressOf()) == S_OK; ++i) {
        ComPtr<IDXGIOutput> output;
        for (UINT j = 0; !d.output && adapter->EnumOutputs(j, output.ReleaseAndGetAddressOf()) == S_OK; ++j) {
            DXGI_OUTPUT_DESC about{}; output->GetDesc(&about); ComPtr<IDXGIOutput1> newer;
            if (about.Monitor != wanted || FAILED(output.As(&newer))) continue;
            r = D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, d.device.ReleaseAndGetAddressOf(), nullptr, d.context.ReleaseAndGetAddressOf());
            if (SUCCEEDED(r)) { r = newer->DuplicateOutput(d.device.Get(), &d.output); d.monitor = about.DesktopCoordinates; }
        }
    }
    return r;
}

// 1 = a new picture, 0 = nothing changed since the last one, -1 = none so far, -2 = a format nobody knows, else the error.
long Screen::take(int wait) {
    Duplication& d = *duplication_; bool fresh = false; HRESULT r = S_OK; const ULONGLONG end = GetTickCount64() + static_cast<ULONGLONG>(wait);
    if (!d.output) return DXGI_ERROR_ACCESS_LOST;
    do {
        const ULONGLONG now = GetTickCount64(); DXGI_OUTDUPL_FRAME_INFO info{}; ComPtr<IDXGIResource> resource; ComPtr<ID3D11Texture2D> texture;
        r = d.output->AcquireNextFrame(fresh || now >= end ? 0 : static_cast<UINT>(end - now), &info, &resource);
        if (FAILED(r)) break;
        if (info.LastPresentTime.QuadPart && SUCCEEDED(resource.As(&texture))) { // else only the mouse has moved
            D3D11_TEXTURE2D_DESC about{}; texture->GetDesc(&about);
            if (about.Format != DXGI_FORMAT_B8G8R8A8_UNORM) { d.output->ReleaseFrame(); return -2; }
            if (!d.copy) {
                about.Usage = D3D11_USAGE_STAGING; about.BindFlags = 0; about.MiscFlags = 0; about.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
                if (FAILED(r = d.device->CreateTexture2D(&about, nullptr, &d.copy))) { d.output->ReleaseFrame(); return r; }
            }
            d.context->CopyResource(d.copy.Get(), texture.Get()); fresh = true;
        }
        d.output->ReleaseFrame();
    } while (GetTickCount64() < end || !fresh);
    if (FAILED(r) && r != DXGI_ERROR_WAIT_TIMEOUT) return r;
    if (fresh) {
        D3D11_MAPPED_SUBRESOURCE map{}; D3D11_TEXTURE2D_DESC about{}; d.copy->GetDesc(&about);
        if (FAILED(r = d.context->Map(d.copy.Get(), 0, D3D11_MAP_READ, 0, &map))) return r;
        const long right = std::min<long>(box_.right, static_cast<long>(about.Width)), bottom = std::min<long>(box_.bottom, static_cast<long>(about.Height));
        for (long y = box_.top; y < bottom && right > box_.left; ++y)
            std::memcpy(picture_.pixels.data() + static_cast<std::size_t>(y - box_.top) * static_cast<std::size_t>(picture_.width) * 4, static_cast<const std::uint8_t*>(map.pData) + static_cast<std::size_t>(y) * map.RowPitch + static_cast<std::size_t>(box_.left) * 4, static_cast<std::size_t>(right - box_.left) * 4);
        d.context->Unmap(d.copy.Get(), 0); any_ = true;
    }
    return any_ ? fresh : -1;
}

const Picture& Screen::grab(int wait) {
    long r = take(wait);
    if (r == DXGI_ERROR_ACCESS_LOST) { // the display mode changed
        for (int i = 0;; ++i) { if (i == 25) throw Lost(); sleepExactly(.2); if (open() == S_OK) break; }
        const RECT& m = duplication_->monitor;
        if (m.right - m.left != width_ || m.bottom - m.top != height_) throw std::runtime_error("the screen size changed, start again");
        r = take(500);
    }
    if (r == -1) r = take(2000); // no picture at all so far: a busy computer can take longer for the first one
    if (r < 0) throw std::runtime_error(std::format("grab failed: {:#x}", static_cast<unsigned long>(r)));
    return picture_;
}

namespace {

// The darkest and the brightest value of each byte over some pictures.
struct Limits {
    Bytes low, high;
    void add(const Picture& p) {
        if (low.empty()) { low = high = p.pixels; return; }
        if (p.pixels.size() != low.size()) throw std::runtime_error("the screen size changed, start again");
        const std::uint8_t* const in = p.pixels.data(); std::uint8_t *const l = low.data(), *const h = high.data();
        for (std::size_t i = 0, n = low.size(); i < n; ++i) { l[i] = std::min(l[i], in[i]); h[i] = std::max(h[i], in[i]); }
    }
};

} // namespace

int Eye::learn(std::span<const Shot> shots, const Bytes* area) {
    Limits xbox, dual;
    for (const Shot& s : shots) { (s.side == Pad::Xbox ? xbox : dual).add(s.picture); width_ = s.picture.width; height_ = s.picture.height; }
    const std::size_t size = xbox.low.size(); int points = 0; std::size_t values = 0;
    if (!size || size != dual.low.size()) throw std::runtime_error("the icons cannot be learnt: a picture with each pad is needed");
    mask_.resize(size); still_.resize(size); std::uint8_t *const mask = mask_.data(), *const still = still_.data();
    const std::uint8_t *const xl = xbox.low.data(), *const xh = xbox.high.data(), *const dl = dual.low.data(), *const dh = dual.high.data();
    for (std::size_t i = 0; i < size; ++i) mask[i] = static_cast<std::uint8_t>((dl[i] - xh[i] > 24) | (xl[i] - dh[i] > 24));
    for (std::size_t i = 0; i < size; ++i) still[i] = std::max(dh[i], xh[i]) - std::min(dl[i], xl[i]) < 12;
    for (std::size_t p = 0; p < size / 4; ++p) {
        std::uint8_t* const m = mask + 4 * p; m[3] = 0; still[4 * p + 3] = 1;
        if (area && !(*area)[p]) m[0] = m[1] = m[2] = 0;
        const int n = m[0] + m[1] + m[2]; values += static_cast<std::size_t>(n); points += n != 0;
    }
    some_.clear(); const std::size_t step = std::max<std::size_t>(1, values / 6000); std::size_t turn = 0; // enough for a score, and ten times faster
    for (std::size_t i = 0; i < size && values; ++i) {
        if (!mask[i] || turn++ % step) continue;
        const bool up = dl[i] - xh[i] > 24;
        some_.push_back({static_cast<std::uint32_t>(i), static_cast<std::uint8_t>((up ? dl[i] + xh[i] : xl[i] + dh[i]) / 2), up});
    }
    reference_ = std::move(xbox.low); return points;
}

Eye::Score Eye::score(const Picture& picture) const {
    if (picture.pixels.size() != still_.size()) throw std::runtime_error("the screen size changed, start again");
    Score out; const std::uint8_t* const q = picture.pixels.data(); std::size_t hits = 0, all = 0, same = 0;
    for (const Point& p : some_) hits += p.up ? q[p.at] < p.cut : q[p.at] > p.cut;
    if (!some_.empty()) out.xbox = static_cast<double>(hits) / static_cast<double>(some_.size());
    if (reference_.empty()) return out;
    for (int y = 0; y < height_; y += 8) for (int x = 0; x < width_; x += 8) for (std::size_t c = 0; c < 3; ++c) { // one point in 64 is enough for that
        const std::size_t i = (static_cast<std::size_t>(y) * static_cast<std::size_t>(width_) + static_cast<std::size_t>(x)) * 4 + c;
        if (still_[i]) { ++all; same += std::abs(q[i] - reference_[i]) < 24; }
    }
    if (all) out.same = static_cast<double>(same) / static_cast<double>(all);
    return out;
}

void Eye::learnStill(std::span<const Picture> pictures) {
    Limits seen; for (const Picture& p : pictures) seen.add(p);
    mask_.clear(); some_.clear(); reference_.clear(); still_.assign(seen.low.size(), 1);
    for (std::size_t i = 0; i < still_.size(); ++i) still_[i] = i % 4 == 3 || seen.high[i] - seen.low[i] < 12;
}

} // namespace asb::icons
