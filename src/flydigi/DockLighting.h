#pragma once

#include "flydigi/ChargingDock.h"

#include <filesystem>
#include <span>

namespace asb::flydigi {

using DockBytes = std::vector<std::uint8_t>;

// CD2 command 20 returns mode, brightness, period, direction, palette length
// and RGB entries. It never includes the frame buffer.
DockBytes renderDockEffect(std::span<const std::uint8_t> config);
DockBytes readDockMapping(std::span<const std::uint8_t> mapping,
                          std::span<const std::uint8_t> config);
bool dockSyncDisabled();
bool showDockLighting(DockLightingTransport& dock, const DockBytes& blob, bool preview,
                      std::string& error);
bool restoreDockLighting(DockLightingTransport& dock, std::string& error,
                         const DockLightingTransport::UploadProgress& progress = {});

} // namespace asb::flydigi
