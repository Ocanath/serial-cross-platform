#include <cstdio>
#include <vector>
#include <string>
#include "serial.h"

int main()
{
    std::vector<std::string> ports;
    Serial s;
	s.list_ports(ports);
    if (ports.empty())
    {
        printf("No serial ports found\n");
        return 0;
    }
    for (const std::string & p : ports)
        printf("%s\n", p.c_str());
    return 0;
}
