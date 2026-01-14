#pragma once
#include <winsock2.h>
#include <windows.h>
#include <iphlpapi.h>
#include <vector>
#include <string>
#include <unordered_set>
#include <unordered_map>
#include "windivert.h"
#include "../logger/logger.h"

#pragma comment(lib, "iphlpapi.lib")
#pragma comment(lib, "ws2_32.lib")
#pragma comment(lib, "version.lib")

class WinDivert {
public:
    static HANDLE networkHandle;
    static bool isInitialized;
    static std::vector<std::string> g_processNames;
    static CRITICAL_SECTION g_cacheLock;
};

int InitWinDivert();
int OpenWinDivertNetwork();
int run();
