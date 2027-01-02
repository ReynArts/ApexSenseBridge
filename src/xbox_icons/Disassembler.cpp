#include "Disassembler.h"

#include <windows.h>

#include <algorithm>

namespace asb::icons {
namespace {

struct Library {
    HMODULE module = LoadLibraryExW(L"capstone.dll", nullptr, LOAD_LIBRARY_SEARCH_APPLICATION_DIR);
    template <class F> F* get(const char* name) const {
        if (!module) throw std::runtime_error("capstone.dll is missing");
        auto* f = reinterpret_cast<F*>(reinterpret_cast<void*>(GetProcAddress(module, name)));
        if (!f) throw std::runtime_error(std::string("capstone.dll does not know ") + name);
        return f;
    }
    decltype(cs_open)* open = get<decltype(cs_open)>("cs_open");
    decltype(cs_close)* close = get<decltype(cs_close)>("cs_close");
    decltype(cs_option)* option = get<decltype(cs_option)>("cs_option");
    decltype(cs_malloc)* allocate = get<decltype(cs_malloc)>("cs_malloc");
    decltype(cs_free)* release = get<decltype(cs_free)>("cs_free");
    decltype(cs_disasm_iter)* next = get<decltype(cs_disasm_iter)>("cs_disasm_iter");
    decltype(cs_disasm)* all = get<decltype(cs_disasm)>("cs_disasm");
    decltype(cs_regs_access)* access = get<decltype(cs_regs_access)>("cs_regs_access");
};

const Library& library() { static const Library loaded; return loaded; }

} // namespace

Disassembler::Disassembler() {
    if (library().open(CS_ARCH_X86, CS_MODE_64, &handle_) != CS_ERR_OK) throw std::runtime_error("the disassembler does not start");
    library().option(handle_, CS_OPT_DETAIL, CS_OPT_ON);
    room_ = library().allocate(handle_);
}

Disassembler::~Disassembler() {
    if (room_) library().release(room_, 1);
    if (handle_) library().close(&handle_);
}

void Disassembler::each(std::span<const std::uint8_t> code, Address address, const std::function<bool(const Instruction&)>& each) const {
    const std::uint8_t* at = code.data(); std::size_t left = code.size(); Instruction out;
    while (left && library().next(handle_, &at, &left, &address, room_)) {
        out.address = room_->address; out.size = room_->size; out.id = room_->id; out.mnemonic = room_->mnemonic; out.x86 = room_->detail->x86;
        std::copy_n(room_->bytes, std::min<std::size_t>(room_->size, sizeof out.bytes), out.bytes);
        if (!each(out)) return;
    }
}

void Disassembler::registers(const Instruction& q, std::vector<x86_reg>& read, std::vector<x86_reg>& written) const {
    read.clear(); written.clear();
    const std::uint8_t* at = q.bytes; std::size_t left = q.size; Address address = q.address;
    if (!library().next(handle_, &at, &left, &address, room_)) return;
    cs_regs in{}, out{}; std::uint8_t ins = 0, outs = 0;
    if (library().access(handle_, room_, in, &ins, out, &outs) != CS_ERR_OK) return;
    for (int i = 0; i < ins; ++i) read.push_back(static_cast<x86_reg>(in[i]));
    for (int i = 0; i < outs; ++i) written.push_back(static_cast<x86_reg>(out[i]));
}

} // namespace asb::icons
