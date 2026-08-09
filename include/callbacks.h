#pragma once

#include "vcmp/plugin_api.h"

namespace fluxerplugin
{
extern PluginFuncs* PluginFunctions;

uint8_t OnInitServer();
void OnServerShutdown();
void OnFrame(float elapsedTime);
uint8_t OnPluginCommand(uint32_t commandIdentifier, const char* message);
}
