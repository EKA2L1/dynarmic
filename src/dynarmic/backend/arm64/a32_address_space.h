/* This file is part of the dynarmic project.
 * Copyright (c) 2022 MerryMage
 * SPDX-License-Identifier: 0BSD
 */

#pragma once

#include <array>

#include "dynarmic/backend/arm64/address_space.h"
#include "dynarmic/backend/block_range_information.h"
#include "dynarmic/interface/A32/config.h"

namespace Dynarmic::Backend::Arm64 {

struct EmittedBlockInfo;

class A32AddressSpace final : public AddressSpace {
public:
    explicit A32AddressSpace(const A32::UserConfig& conf);

    IR::Block GenerateIR(IR::LocationDescriptor) const override;

    void ClearCache() override {
        dispatch.fill({});
        block_ranges.ClearCache();
        AddressSpace::ClearCache();
    }

    void InvalidateBasicBlocks(const tsl::robin_set<IR::LocationDescriptor>& descriptors) override;
    void InvalidateCacheRanges(const boost::icl::interval_set<u32>& ranges);

protected:
    friend class A32Core;

    void EmitPrelude();
    EmitConfig GetEmitConfig() override;
    void RegisterNewBasicBlock(const IR::Block& block, const EmittedBlockInfo& block_info) override;

    struct DispatchEntry {
        u64 tag;
        CodePtr target;
    };
    static constexpr unsigned dispatch_bits = 15;
    static constexpr size_t DispatchIndex(u64 tag) {
        const auto pc = static_cast<u32>(tag);
        return ((pc ^ (pc >> dispatch_bits)) >> 1) & ((1u << dispatch_bits) - 1);
    }
    std::array<DispatchEntry, 1u << dispatch_bits> dispatch{};

    const A32::UserConfig conf;
    BlockRangeInformation<u32> block_ranges;
};

}  // namespace Dynarmic::Backend::Arm64
