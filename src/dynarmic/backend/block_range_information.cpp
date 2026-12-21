/* This file is part of the dynarmic project.
 * Copyright (c) 2018 MerryMage
 * SPDX-License-Identifier: 0BSD
 */

#include "dynarmic/backend/block_range_information.h"

#include <algorithm>
#include <boost/icl/interval_set.hpp>
#include <mcl/stdint.hpp>
#include <tsl/robin_set.h>

namespace Dynarmic::Backend {

template<typename ProgramCounterType>
void BlockRangeInformation<ProgramCounterType>::AddRange(boost::icl::discrete_interval<ProgramCounterType> range, IR::LocationDescriptor location) {
    if (boost::icl::is_empty(range)) {
        return;
    }
    const auto first = boost::icl::first(range);
    const auto last = boost::icl::last(range);
    max_span = std::max(max_span, last - first);

    // A block that is recompiled after only one of its extents was
    // invalidated registers the others again. Keep a single copy.
    const auto [begin, end] = block_ranges.equal_range(first);
    if (std::any_of(begin, end, [&](const auto& entry) {
            return entry.second.last == last && entry.second.descriptor == location;
        })) {
        return;
    }
    block_ranges.emplace(first, Extent{last, location});
}

template<typename ProgramCounterType>
void BlockRangeInformation<ProgramCounterType>::ClearCache() {
    block_ranges.clear();
    max_span = 0;
}

template<typename ProgramCounterType>
tsl::robin_set<IR::LocationDescriptor> BlockRangeInformation<ProgramCounterType>::InvalidateRanges(const boost::icl::interval_set<ProgramCounterType>& ranges) {
    tsl::robin_set<IR::LocationDescriptor> erase_locations;
    for (const auto& range : ranges) {
        const auto first = boost::icl::first(range);
        const auto last = boost::icl::last(range);
        // Include translations whose first byte precedes the write. The
        // maximum span bounds the search even for a one-byte invalidation.
        auto it = block_ranges.lower_bound(first > max_span ? first - max_span : 0);
        while (it != block_ranges.end() && it->first <= last) {
            if (it->second.last < first) {
                ++it;
                continue;
            }
            erase_locations.insert(it->second.descriptor);
            it = block_ranges.erase(it);
        }
    }
    return erase_locations;
}

template class BlockRangeInformation<u32>;
template class BlockRangeInformation<u64>;

}  // namespace Dynarmic::Backend
