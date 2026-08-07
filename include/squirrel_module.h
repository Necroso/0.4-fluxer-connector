#pragma once

#include <cstdint>

bool AttachToSquirrel();
void DispatchFluxerEvents();
void DetachFromSquirrel();
uint8_t HandlePluginCommand(uint32_t commandIdentifier);