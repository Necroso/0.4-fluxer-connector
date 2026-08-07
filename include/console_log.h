#pragma once

#include <string>

namespace fluxerlog
{
void EnableColours();
void Info(const std::string& message);
void Warning(const std::string& message);
void Error(const std::string& message);
void StartupBanner();
}