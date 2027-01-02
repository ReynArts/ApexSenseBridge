#pragma once

#include "Common.h"

#include <capstone/capstone.h>

#include <functional>
#include <string>

namespace asb::icons {

struct Instruction {
    Address address = 0;
    std::uint16_t size = 0;
    unsigned id = 0;
    std::uint8_t bytes[24]{};
    std::string mnemonic;
    cs_x86 x86{};

    [[nodiscard]] Address end() const { return address + size; }
    [[nodiscard]] std::span<const cs_x86_op> operands() const { return {x86.operands, x86.op_count}; }
};

// x64 code to instructions. One object belongs to one thread.
class Disassembler {
public:
    Disassembler();
    ~Disassembler();
    Disassembler(const Disassembler&) = delete;
    Disassembler& operator=(const Disassembler&) = delete;

    // Calls each() for one instruction after the other until the code ends, does not make sense, or each() returns false.
    void each(std::span<const std::uint8_t> code, Address address, const std::function<bool(const Instruction&)>& each) const;
    // The registers an instruction reads and writes, those it does not name included (push, call, mul ...).
    void registers(const Instruction& instruction, std::vector<x86_reg>& read, std::vector<x86_reg>& written) const;

private:
    csh handle_ = 0;
    cs_insn* room_ = nullptr;
};

} // namespace asb::icons
