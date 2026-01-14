#pragma once
#include <ios>
#include "../windivert/WinDivertUtils.h"

bool registerProcessorProxy(std::string processorName)
{
	WinDivert::g_processNames.push_back(std::move(processorName));
	return true;
}
bool unregisterProcessorProxy()
{
}