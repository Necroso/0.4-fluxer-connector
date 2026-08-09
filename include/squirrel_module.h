#pragma once

#include <cstdint>

namespace fluxerplugin
{
bool AttachToSquirrel();
void DispatchFluxerEvents();
void DetachFromSquirrel();
uint8_t HandlePluginCommand(uint32_t commandIdentifier);
}
