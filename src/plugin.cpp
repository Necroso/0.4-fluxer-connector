/*
 * fluxer_connector - Fluxer bot connector for VC:MP/Squirrel
 * Developed by [LBR]Necroso
 */

#include "vcmp/plugin_api.h"
#include "callbacks.h"

#include <algorithm>
#include <cstring>

#ifdef _WIN32
#define EXPORT __declspec(dllexport)
#else
#define EXPORT __attribute__((visibility("default")))
#endif

namespace fluxerplugin
{
PluginFuncs* PluginFunctions = nullptr;
}

namespace
{
constexpr char kPluginName[] = "fluxer_connector";
constexpr uint32_t kVersionMajor = 1;
constexpr uint32_t kVersionMinor = 0;
constexpr uint32_t kVersionPatch = 0;
constexpr uint32_t kPluginVersion = (kVersionMajor << 8) | (kVersionMinor << 4) | kVersionPatch;
}

extern "C" EXPORT unsigned int VcmpPluginInit(PluginFuncs* pluginFuncs, PluginCallbacks* pluginCalls, PluginInfo* pluginInfo)
{
	// Plugin information for the server
	pluginInfo->apiMajorVersion = PLUGIN_API_MAJOR;
	pluginInfo->apiMinorVersion = PLUGIN_API_MINOR;
	pluginInfo->pluginVersion = kPluginVersion;

	// The plugin name buffer has room for 31 visible characters and a null terminator.
	std::memset(pluginInfo->name, 0, sizeof(pluginInfo->name));
	std::memcpy(pluginInfo->name, kPluginName, std::min(sizeof(kPluginName) - 1, sizeof(pluginInfo->name) - 1));
	
	// For callbacks important stuff..
	fluxerplugin::PluginFunctions = pluginFuncs;

	// When adding a callback you will need to add it here
	pluginCalls->OnServerInitialise = fluxerplugin::OnInitServer;
	pluginCalls->OnServerShutdown = fluxerplugin::OnServerShutdown;
	pluginCalls->OnServerFrame = fluxerplugin::OnFrame;
	pluginCalls->OnPluginCommand = fluxerplugin::OnPluginCommand;

	return 1; // returns 1 (bool,true) which means success for the server, otherwise for failure.
}