#include <cstdio>
#include <vector>
#include "serial.h"

void print_port_info(const Serial::PortInfo & p)
{
    printf("Port: %s\n", p.port_name.c_str());
    if (!p.serial_number.empty()) 
        printf("  SN:   %s\n", p.serial_number.c_str());
    if (!p.vid.empty())
        printf("  VID:  %s\n", p.vid.c_str());
    if (!p.pid.empty()) 
        printf("  PID:  %s\n", p.pid.c_str());
    if (!p.description.empty()) 
        printf("  Desc: %s\n", p.description.c_str());

}

int main()
{
    std::vector<Serial::PortInfo> ports;
    Serial s;
    s.list_ports(ports);
    if (ports.empty())
    {
        printf("No serial ports found\n");
        return 0;
    }
    for (const Serial::PortInfo & p : ports)
    {
        print_port_info(p);
    }

    Serial::PortInfo filter = {
        "",
        "0001",
        "10c4",
        "ea60",
        ""
    };

    Serial anotherserial;
    bool connected = anotherserial.connect_by_attribute(filter, 460800);
    if(connected == false)
    {
        printf("Failed to connect by attr\n");
    }
    anotherserial.write((uint8_t*)"Hello World\n", 12);
    printf("Wrote bytes\n");

    return 0;
}
