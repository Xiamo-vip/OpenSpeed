
#include <iostream>
#include "utils/windivert/WinDivertUtils.h"
#include "utils/network/NetworkUtils.h"

int main()
{
    std::cout << "Hello World!\n";
    if (InitWinDivert() == 0) {
		std::cout << "WinDivert opened successfully.\n";
    }

	registerProcessorProxy("cxstudy.exe");
    run();

    
    while (true) {
    
    }
    return 0;
}
