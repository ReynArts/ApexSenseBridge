#pragma once

#include "dualsense/VirtualDualSense.h"

#include <memory>

namespace asb::dualsense {

inline constexpr char kLibViiperCleanupFailedMessage[] =
    "The previous virtual controller could not be removed. Restart ApexSenseBridge.";

bool libViiperCleanupFailed() noexcept;
void reportLibViiperCleanupFailure() noexcept;

std::unique_ptr<VirtualDualSense> createLibViiperVirtualDualSense(
    VirtualDualSenseOptions options);

} // namespace asb::dualsense
