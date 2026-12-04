#pragma once

#include <cstddef>

namespace st80::detail {

// Returns the object size without allocating storage and rejects unrepresentable layouts.
[[nodiscard]] std::size_t checkedHeapObjectSize(std::size_t headerSize, std::size_t slotCount,
                                               std::size_t byteCount);

} // namespace st80::detail
