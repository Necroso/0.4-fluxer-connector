#include <cstdio>

#include "callbacks.h"
#include "console_log.h"
#include "squirrel_module.h"
#include "fluxer_connector.h"

namespace fluxerplugin
{
// This is a callback for when the server is initialised
uint8_t OnInitServer()
{
	fluxerlog::StartupBanner();
	return 1;
}

// This is a callback for when the server is shutting down
void OnServerShutdown()
{
	fluxer::Disconnect();
	DetachFromSquirrel();
}

void OnFrame(float elapsedTime)
{
	(void)elapsedTime;
	DispatchFluxerEvents();
}

uint8_t OnPluginCommand(uint32_t commandIdentifier, const char* message)
{
	(void)message;
	return HandlePluginCommand(commandIdentifier);
}
}