#include "WinDivertUtils.h"
#include <TlHelp32.h>
#include <psapi.h>
#include <algorithm>
#include <format>


HANDLE WinDivert::networkHandle = INVALID_HANDLE_VALUE;
bool WinDivert::isInitialized = false;
std::vector<std::string> WinDivert::g_processNames;
CRITICAL_SECTION WinDivert::g_cacheLock;




static std::unordered_map<UINT8, std::unordered_set<UINT16>> g_targetPorts;
static std::unordered_map<UINT8, std::unordered_set<UINT16>> g_ignoredPorts;


std::string GetFileName(const std::string& path) {
    size_t pos = path.find_last_of("/\\");
    if (pos == std::string::npos) return path;
    return path.substr(pos + 1);
}

bool IsProcessNameMatch(const std::string& fullPath, const std::string& targetName) {
    if (targetName.empty()) return false;

    std::string fileName = GetFileName(fullPath);
    std::string target = targetName;

    std::transform(fileName.begin(), fileName.end(), fileName.begin(), ::tolower);
    std::transform(target.begin(), target.end(), target.begin(), ::tolower);

    return fileName == target;
}

std::string GetProcessNameByPid(DWORD pid) {
    if (pid == 0 || pid == 4) return ""; 

    std::string name = "";
    HANDLE hProcess = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (hProcess) {
        char buffer[MAX_PATH];
        DWORD size = MAX_PATH;
        if (QueryFullProcessImageNameA(hProcess, 0, buffer, &size)) {
            name = buffer;
        }
        CloseHandle(hProcess);
    }
    return name;
}


DWORD GetPidFromTcpPort(UINT16 port) {
    MIB_TCPTABLE_OWNER_PID* tcpTable = NULL;
    DWORD size = 0;
    DWORD pid = 0;

    if (GetExtendedTcpTable(NULL, &size, FALSE, AF_INET, TCP_TABLE_OWNER_PID_ALL, 0) != ERROR_INSUFFICIENT_BUFFER) return 0;
    tcpTable = (MIB_TCPTABLE_OWNER_PID*)malloc(size);
    if (tcpTable == NULL) return 0;

    if (GetExtendedTcpTable(tcpTable, &size, FALSE, AF_INET, TCP_TABLE_OWNER_PID_ALL, 0) == NO_ERROR) {
        for (DWORD i = 0; i < tcpTable->dwNumEntries; i++) {
            if (ntohs((UINT16)tcpTable->table[i].dwLocalPort) == port) {
                pid = tcpTable->table[i].dwOwningPid;
                break;
            }
        }
    }
    free(tcpTable);
    return pid;
}

DWORD GetPidFromUdpPort(UINT16 port) {
    MIB_UDPTABLE_OWNER_PID* udpTable = NULL;
    DWORD size = 0;
    DWORD pid = 0;

    if (GetExtendedUdpTable(NULL, &size, FALSE, AF_INET, UDP_TABLE_OWNER_PID, 0) != ERROR_INSUFFICIENT_BUFFER) return 0;
    udpTable = (MIB_UDPTABLE_OWNER_PID*)malloc(size);
    if (udpTable == NULL) return 0;

    if (GetExtendedUdpTable(udpTable, &size, FALSE, AF_INET, UDP_TABLE_OWNER_PID, 0) == NO_ERROR) {
        for (DWORD i = 0; i < udpTable->dwNumEntries; i++) {
            if (ntohs((UINT16)udpTable->table[i].dwLocalPort) == port) {
                pid = udpTable->table[i].dwOwningPid;
                break;
            }
        }
        if (pid == 0) {
            for (DWORD i = 0; i < udpTable->dwNumEntries; i++) {
                if (udpTable->table[i].dwLocalAddr == 0 && ntohs((UINT16)udpTable->table[i].dwLocalPort) == port) {
                    pid = udpTable->table[i].dwOwningPid;
                    break;
                }
            }
        }
    }
    free(udpTable);
    return pid;
}




int InitWinDivert() {
    InitializeCriticalSection(&WinDivert::g_cacheLock);
    if (OpenWinDivertNetwork() != 0) {
        Logger::log("Driver initialization failed");
        return -1;
    }
    WinDivert::isInitialized = true;
    return 0;
}

int OpenWinDivertNetwork() {
    WinDivert::networkHandle = WinDivertOpen("tcp || udp", WINDIVERT_LAYER_NETWORK, 0, 0);
    if (WinDivert::networkHandle == INVALID_HANDLE_VALUE) {
        Logger::log("Failed to open WinDivert: " + std::to_string(GetLastError()));
        return -1;
    }
    return 0;
}


int CheckPortCache(UINT8 protocol, UINT16 port) {
    EnterCriticalSection(&WinDivert::g_cacheLock);

   
    if (g_targetPorts[protocol].count(port)) {
        LeaveCriticalSection(&WinDivert::g_cacheLock);
        return 1; 
    }

    if (g_ignoredPorts[protocol].count(port)) {
        LeaveCriticalSection(&WinDivert::g_cacheLock);
        return 0; 
    }

    LeaveCriticalSection(&WinDivert::g_cacheLock);
    return 2; 
}

void UpdateCache(UINT8 protocol, UINT16 port, bool isTarget) {
    EnterCriticalSection(&WinDivert::g_cacheLock);
    if (isTarget) {
        g_targetPorts[protocol].insert(port);
    }
    else {
        g_ignoredPorts[protocol].insert(port);
    }
    LeaveCriticalSection(&WinDivert::g_cacheLock);
}

DWORD WINAPI NetWorkMonitor(LPVOID param) {
    char packet[65535];
    UINT packetLen;
    WINDIVERT_ADDRESS addr;

    PWINDIVERT_IPHDR ipHdr = NULL;
    PWINDIVERT_TCPHDR tcpHdr = NULL;
    PWINDIVERT_UDPHDR udpHdr = NULL;
    UINT8 proto = 0;

    Logger::log("Network Monitor started.");

    while (WinDivert::isInitialized) {
        if (!WinDivertRecv(WinDivert::networkHandle, packet, sizeof(packet), &packetLen, &addr)) {
            continue;
        }

        ipHdr = NULL; tcpHdr = NULL; udpHdr = NULL;
        WinDivertHelperParsePacket(packet, packetLen, &ipHdr, NULL, &proto, NULL, NULL, &tcpHdr, &udpHdr, NULL, NULL, NULL, NULL);

        if (ipHdr == NULL || (tcpHdr == NULL && udpHdr == NULL)) {
            WinDivertSend(WinDivert::networkHandle, packet, packetLen, NULL, &addr);
            continue;
        }

        UINT16 srcPort, dstPort;
        UINT8 protocol;
        if (tcpHdr) { srcPort = tcpHdr->SrcPort; dstPort = tcpHdr->DstPort; protocol = IPPROTO_TCP; }
        else { srcPort = udpHdr->SrcPort; dstPort = udpHdr->DstPort; protocol = IPPROTO_UDP; }

        UINT32 srcIpHost = WinDivertHelperNtohl(ipHdr->SrcAddr);
        UINT32 dstIpHost = WinDivertHelperNtohl(ipHdr->DstAddr);
        UINT16 srcPortHost = WinDivertHelperNtohs(srcPort);
        UINT16 dstPortHost = WinDivertHelperNtohs(dstPort);

        bool shouldCapture = false;

        if (addr.Outbound) {
            int cacheStatus = CheckPortCache(protocol, srcPortHost);

            if (cacheStatus == 1) {
                shouldCapture = true;
            }
            else if (cacheStatus == 0) {
                shouldCapture = false;
            }
            else {
                DWORD pid = 0;
                if (protocol == IPPROTO_TCP) pid = GetPidFromTcpPort(srcPortHost);
                else pid = GetPidFromUdpPort(srcPortHost);

                if (pid > 0) {
                    std::string procName = GetProcessNameByPid(pid);
                    bool isMatch = false;

                  
                    for (const auto& target : WinDivert::g_processNames) {
                        if (IsProcessNameMatch(procName, target)) {
                            isMatch = true;
                            Logger::log(std::format("[New Connection] Matched: PID={} Name={} Port={}", pid, procName, srcPortHost));
                            break;
                        }
                    }

                    
                    UpdateCache(protocol, srcPortHost, isMatch);
                    shouldCapture = isMatch;
                }
                else {
                    shouldCapture = false;
                }
            }
        }
        else {
            int cacheStatus = CheckPortCache(protocol, dstPortHost);
            if (cacheStatus == 1) {
                shouldCapture = true;
            }
     
        }
        if (shouldCapture) {
            char srcStr[32], dstStr[32];
            WinDivertHelperFormatIPv4Address(srcIpHost, srcStr, sizeof(srcStr));
            WinDivertHelperFormatIPv4Address(dstIpHost, dstStr, sizeof(dstStr));

            Logger::log(std::format("[CAPTURED] [{}] {}:{} -> {}:{} Len={}",
                (protocol == IPPROTO_TCP ? "TCP" : "UDP"), srcStr, srcPortHost, dstStr, dstPortHost, packetLen));

            // send()
            
            
            // WinDivertHelperCalcChecksums(packet, packetLen, &addr, 0);
        }

        WinDivertSend(WinDivert::networkHandle, packet, packetLen, NULL, &addr);
    }

    WinDivertClose(WinDivert::networkHandle);
    Logger::log("Network Monitor stopped.");
    return 0;
}

int run() {
    CreateThread(NULL, 0, NetWorkMonitor, NULL, 0, NULL);
    return 0;
}