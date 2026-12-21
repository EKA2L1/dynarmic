/* This file is part of the dynarmic project.
 * Copyright (c) 2026 MerryMage
 * SPDX-License-Identifier: 0BSD
 */

#include <algorithm>
#include <array>
#include <random>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <mcl/bit/rotate.hpp>
#include <mcl/stdint.hpp>

#include "./testenv.h"
#include "dynarmic/interface/A32/a32.h"

using namespace Dynarmic;

namespace {

// Straightforward model of ARM data processing and B<cond>.
struct Model {
    std::array<u32, 16> r{};
    bool n = false, z = false, c = false, v = false;

    u32 Cpsr() const {
        return u32(n) << 31 | u32(z) << 30 | u32(c) << 29 | u32(v) << 28 | 0x1d0;
    }

    bool Passed(u32 cond) const {
        bool result = true;
        switch (cond >> 1) {
        case 0: result = z; break;
        case 1: result = c; break;
        case 2: result = n; break;
        case 3: result = v; break;
        case 4: result = c && !z; break;
        case 5: result = n == v; break;
        case 6: result = n == v && !z; break;
        default: return true;
        }
        return result != bool(cond & 1);
    }

    u32 Read(u32 reg) const { return reg == 15 ? r[15] + 8 : r[reg]; }

    u32 Shifter(u32 op, bool& carry) const {
        if (op & 0x02000000) {
            const u32 rot = (op >> 8 & 15) * 2;
            const u32 value = mcl::bit::rotate_right<u32>(op & 0xff, rot);
            if (rot)
                carry = value >> 31;
            return value;
        }
        const u32 value = Read(op & 15);
        const u32 type = op >> 5 & 3;
        u32 amount;
        if (op & 0x10) {
            amount = r[op >> 8 & 15] & 0xff;
            if (amount == 0)
                return value;
        } else {
            amount = op >> 7 & 31;
            if (amount == 0) {
                if (type == 0)
                    return value;
                if (type == 3) {  // RRX
                    const u32 result = u32(carry) << 31 | value >> 1;
                    carry = value & 1;
                    return result;
                }
                amount = 32;
            }
        }
        const u64 wide = value;
        switch (type) {
        case 0:
            carry = amount <= 32 && (wide << amount >> 32 & 1);
            return amount < 32 ? value << amount : 0;
        case 1:
            carry = amount <= 32 && (wide >> (amount - 1) & 1);
            return amount < 32 ? value >> amount : 0;
        case 2:
            if (amount > 32)
                amount = 32;
            carry = s64(s32(value)) >> (amount - 1) & 1;
            return u32(s64(s32(value)) >> amount);
        default: {
            const u32 result = mcl::bit::rotate_right<u32>(value, amount & 31);
            carry = result >> 31;
            return result;
        }
        }
    }

    void Step(u32 op) {
        const u32 pc = r[15];
        r[15] = pc + 4;
        if (!Passed(op >> 28))
            return;
        if ((op & 0x0f000000) == 0x0a000000) {
            r[15] = pc + 8 + u32(s32(op << 8) >> 6);
            return;
        }
        r[15] = pc;
        const u32 a = Read(op >> 16 & 15);
        bool carry = c;
        const u32 b = Shifter(op, carry);
        r[15] = pc + 4;

        u32 result = 0;
        bool overflow = v;
        const auto add = [&](u32 x, u32 y, bool in) {
            const u64 sum = u64(x) + y + in;
            result = u32(sum);
            carry = sum >> 32;
            overflow = ((x ^ result) & (y ^ result)) >> 31;
        };
        const u32 opcode = op >> 21 & 15;
        switch (opcode) {
        case 0: case 8: result = a & b; break;
        case 1: case 9: result = a ^ b; break;
        case 2: case 10: add(a, ~b, true); break;
        case 3: add(b, ~a, true); break;
        case 4: case 11: add(a, b, false); break;
        case 5: add(a, b, c); break;
        case 6: add(a, ~b, c); break;
        case 7: add(b, ~a, c); break;
        case 12: result = a | b; break;
        case 13: result = b; break;
        case 14: result = a & ~b; break;
        case 15: result = ~b; break;
        }
        if (opcode < 8 || opcode > 11)
            r[op >> 12 & 15] = result;
        if (op & 1 << 20) {
            n = result >> 31;
            z = result == 0;
            c = carry;
            v = overflow;
        }
    }
};

struct ReadOnlyEnv final : ArmTestEnv {
    u32 read_only_begin = 0;
    u32 read_only_end = 0;
    bool IsReadOnlyMemory(u32 vaddr) override { return vaddr >= read_only_begin && vaddr < read_only_end; }
};

}  // namespace

TEST_CASE("arm: Random conditional data processing and branches", "[arm][A32]") {
    std::mt19937 rng{0x0ddba11};
    const auto pick = [&](u32 bound) { return u32(rng() % bound); };

    const OptimizationFlag optimizations = GENERATE(no_optimizations, all_safe_optimizations);

    ArmTestEnv env;
    A32::UserConfig config;
    config.callbacks = &env;
    config.optimizations = optimizations;
    A32::Jit jit{config};

    for (size_t iteration = 0; iteration < 20000; iteration++) {
        constexpr u32 length = 24;
        env.code_mem.clear();
        for (u32 i = 0; i < length; i++) {
            const u32 cond = pick(3) ? pick(14) : 14;
            if (pick(6) == 0) {
                const u32 skip = pick(std::min<u32>(4, length - i));
                env.code_mem.push_back((cond << 28 | 0x0a000000) | ((skip - 1) & 0xffffff));
                continue;
            }
            const u32 opcode = pick(16);
            const bool compare = opcode >= 8 && opcode <= 11;
            const u32 s = compare || pick(4) == 0;
            const u32 rd = compare ? 0 : pick(4) ? pick(4) : pick(15);
            const u32 form = pick(3);
            // PC is only a predictable operand without a register shift.
            const u32 rn = opcode == 13 || opcode == 15 ? 0 : pick(form == 2 ? 15 : 16);
            u32 op = cond << 28 | opcode << 21 | s << 20 | rn << 16 | rd << 12;
            if (form == 0)
                op |= 0x02000000 | pick(0x1000);
            else if (form == 1)
                op |= pick(32) << 7 | pick(4) << 5 | pick(16);
            else
                op |= pick(15) << 8 | pick(4) << 5 | 0x10 | pick(15);
            env.code_mem.push_back(op);
        }
        env.PadCodeMem();

        Model model;
        for (u32 i = 0; i < 15; i++)
            model.r[i] = pick(4) ? rng() : pick(40);
        model.n = pick(2);
        model.z = pick(2);
        model.c = pick(2);
        model.v = pick(2);

        jit.ClearCache();
        jit.Regs() = model.r;
        jit.SetCpsr(model.Cpsr());

        u32 slots = 0;
        while (model.r[15] < length * 4 && slots < 200) {
            model.Step(env.code_mem[model.r[15] / 4]);
            slots++;
        }
        // Forward branches of at least one word always terminate, a skip of
        // zero is a branch to itself.
        if (slots == 200)
            continue;

        env.ticks_left = slots;
        jit.Run();

        INFO("iteration " << iteration);
        for (u32 i = 0; i < 15; i++) {
            INFO("r" << i);
            REQUIRE(jit.Regs()[i] == model.r[i]);
        }
        REQUIRE(jit.Regs()[15] == length * 4);
        REQUIRE(jit.Cpsr() == model.Cpsr());
        REQUIRE(env.ticks_left == 0);
    }
}

TEST_CASE("arm: Invalidating a folded constant read drops the block", "[arm][A32]") {
    ReadOnlyEnv env;
    env.read_only_begin = 0x100;
    env.read_only_end = 0x108;
    A32::UserConfig config;
    config.callbacks = &env;
    A32::Jit jit{config};

    env.code_mem = {
        0xe59f00f8,  // ldr r0, [pc, #0xf8]  @ 0x100
        0xe59f10f8,  // ldr r1, [pc, #0xf8]  @ 0x104
        0xeafffffe,  // b .
    };
    env.code_mem.resize(0x108 / 4, 0xeafffffe);

    const auto run = [&](u32 first, u32 second) {
        jit.Regs()[15] = 0;
        jit.SetCpsr(0x1d0);
        env.ticks_left = 3;
        jit.Run();
        REQUIRE(jit.Regs()[0] == first);
        REQUIRE(jit.Regs()[1] == second);
    };

    env.code_mem[0x100 / 4] = 1;
    env.code_mem[0x104 / 4] = 2;
    run(1, 2);

    // Repeat, so ranges registered by a recompiled block are covered too.
    u32 second = 2;
    for (u32 i = 0; i < 3; i++) {
        env.code_mem[0x100 / 4] = 10 + i;
        jit.InvalidateCacheRange(0x100, 4);
        run(10 + i, second);
        second = 19 + i;
        env.code_mem[0x104 / 4] = second;
        jit.InvalidateCacheRange(0x107, 1);
        run(10 + i, second);
    }
}
