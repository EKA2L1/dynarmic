/* This file is part of the dynarmic project.
 * Copyright (c) 2018 MerryMage
 * SPDX-License-Identifier: 0BSD
 */

#pragma once

#include <map>

#include <boost/icl/discrete_interval.hpp>
#include <boost/icl/interval_set.hpp>
#include <tsl/robin_set.h>

#include "dynarmic/ir/location_descriptor.h"

namespace Dynarmic::Backend {

template<typename ProgramCounterType>
class BlockRangeInformation {
public:
    void AddRange(boost::icl::discrete_interval<ProgramCounterType> range, IR::LocationDescriptor location);
    void ClearCache();
    tsl::robin_set<IR::LocationDescriptor> InvalidateRanges(const boost::icl::interval_set<ProgramCounterType>& ranges);

private:
    // A block can overlap any number of previously compiled blocks. Keep
    // individual extents, including different execution modes at one PC.
    struct Extent {
        ProgramCounterType last;
        IR::LocationDescriptor descriptor;
    };
    std::multimap<ProgramCounterType, Extent> block_ranges;
    ProgramCounterType max_span = 0;
};

}  // namespace Dynarmic::Backend
