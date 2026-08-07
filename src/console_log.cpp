#include "console_log.h"

#include <cstdio>
#include <initializer_list>

#ifdef _WIN32
#include <windows.h>
#endif

namespace
{
constexpr const char* kReset = "\x1b[0m";
constexpr const char* kPurple = "\x1b[95m";
constexpr const char* kRed = "\x1b[91m";
constexpr const char* kYellow = "\x1b[93m";
constexpr const char* kGreen = "\x1b[92m";
constexpr const char* kWhite = "\x1b[97m";

void PrintLabel(const char* levelColour, const char* level, const std::string& message, FILE* stream)
{
    fluxerlog::EnableColours();
    if (level && *level)
        std::fprintf(stream, "%s[FLUXER - %s%s%s]%s %s\n",
            kPurple, levelColour, level, kPurple, kReset, message.c_str());
    else
        std::fprintf(stream, "%s[FLUXER]%s %s\n", kPurple, kReset, message.c_str());
    std::fflush(stream);
}
}

namespace fluxerlog
{
void EnableColours()
{
#ifdef _WIN32
    for (const DWORD identifier : {STD_OUTPUT_HANDLE, STD_ERROR_HANDLE})
    {
        const HANDLE output = GetStdHandle(identifier);
        if (output == INVALID_HANDLE_VALUE || output == nullptr) continue;
        DWORD mode = 0;
        if (GetConsoleMode(output, &mode))
            SetConsoleMode(output, mode | ENABLE_VIRTUAL_TERMINAL_PROCESSING);
    }
#endif
}

void Info(const std::string& message)
{
    PrintLabel(nullptr, nullptr, message, stdout);
}

void Warning(const std::string& message)
{
    PrintLabel(kYellow, "Warning", message, stderr);
}

void Error(const std::string& message)
{
    PrintLabel(kRed, "Error", message, stderr);
}

void StartupBanner()
{
    EnableColours();
    std::printf("\n%s+--------------------------------------------------+%s\n", kPurple, kReset);
    std::printf("%s|%s  %s[FLUXER]%s %sPlugin initialised successfully.%s       %s|%s\n",
        kPurple, kReset, kPurple, kReset, kGreen, kReset, kPurple, kReset);
    std::printf("%s|%s  %sVersion:%s   %s1.0.0%s                                %s|%s\n",
        kPurple, kReset, kYellow, kReset, kWhite, kReset, kPurple, kReset);
    std::printf("%s|%s  %sAuthor:%s    %s[LBR]Necroso%s                         %s|%s\n",
        kPurple, kReset, kYellow, kReset, kWhite, kReset, kPurple, kReset);
    std::printf("%s|%s  %sTransport:%s %sFluxer REST + Gateway WebSocket%s      %s|%s\n",
        kPurple, kReset, kYellow, kReset, kWhite, kReset, kPurple, kReset);
    std::printf("%s+--------------------------------------------------+%s\n\n", kPurple, kReset);
    std::fflush(stdout);
}
}