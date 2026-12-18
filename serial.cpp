#include "serial.h"
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <chrono>
// #include <thread>

#ifdef _WIN32
#include <errno.h>
#include <initguid.h>
#include <devguid.h>
#include <setupapi.h>
#else
#include <fcntl.h>
#include <errno.h>
#include <asm/ioctls.h>
#include <asm/termbits.h>
#include <sys/ioctl.h>
#include <dirent.h>
#include <fstream>
#include <limits.h>
#include <algorithm>
#endif

#define READ_CHUNK_SIZE 128

Serial::Serial() 
{
    is_connected = false;
    baud_rate = 115200;
	_user_context = NULL;
	_frame_found_callback = NULL;

#ifdef _WIN32
    serial_handle = INVALID_HANDLE_VALUE;
#else
    serial_fd = -1;
#endif
}

Serial::~Serial() 
{
    disconnect();
}

bool Serial::autoconnect(unsigned long baudrate) 
{
    this->baud_rate = baudrate;
    
#ifdef _WIN32
    // Windows: Try COM1 through COM255
    for (int i = 1; i <= 255; i++) 
    {
        char port_name[16];
        sprintf_s(port_name, "\\\\.\\COM%d", i);
        
        if (connect_to_port(port_name)) 
        {
            printf("Connected to %s successfully\n", port_name);
            return true;
        }
    }
#else
    // Linux: Try /dev/ttyUSB0 through /dev/ttyUSB255
    for (int i = 0; i < 256; i++) 
    {
        char port_name[32];
        sprintf(port_name, "/dev/ttyUSB%d", i);
        
        if (connect_to_port(port_name)) 
        {
            printf("Connected to %s successfully\n", port_name);
            return true;
        }
    }
#endif

    printf("No serial ports found\n");
    return false;
}

bool Serial::connect(const char* port_name, unsigned long baudrate) 
{
    this->baud_rate = baudrate;
    return connect_to_port(port_name);
}

void Serial::disconnect() 
{
    if (is_connected) 
    {
#ifdef _WIN32
        if (serial_handle != INVALID_HANDLE_VALUE)
        {
            FlushFileBuffers(serial_handle);
            CloseHandle(serial_handle);
            serial_handle = INVALID_HANDLE_VALUE;
        }
#else
        if (serial_fd >= 0) 
        {
            close(serial_fd);
            serial_fd = -1;
        }
#endif
        is_connected = false;
    }
}

int Serial::write(uint8_t* data, int size) 
{
    if (!is_connected) 
    {
        return ERROR_DISCONNECTED;
    }

#ifdef _WIN32
    DWORD bytes_written = 0;
    if (WriteFile(serial_handle, data, size, &bytes_written, NULL)) 
    {
        return (int)bytes_written;
    }
    return ERROR_DISCONNECTED;
#else
    return ::write(serial_fd, data, size);
#endif
}

/** @brief Basic callback registration
 * @param cb, pointer to the callback function, must be: bool callback(bytestream_t* periph, void * user_context);
 * @param user_context optional context pointer which is passed to the callback when it is called.
 *
 */
int Serial::register_callback(frame_cb_t cb, void*user_context)
{
	if(cb == NULL)
	{
		return ERROR_INVALID_INPUT;
	}
	_user_context = user_context;
	_frame_found_callback = cb;
	return 0;
}

int Serial::read(uint8_t* buffer, int buffer_size)
{
	if (!is_connected)
    {
        return ERROR_DISCONNECTED;
    }

#ifdef _WIN32
    DWORD bytes_read = 0;
    if (ReadFile(serial_handle, buffer, buffer_size, &bytes_read, NULL))
    {
        return (int)bytes_read;
    }
    return ERROR_DISCONNECTED;
#else
    return ::read(serial_fd, buffer, buffer_size);
#endif
}

int Serial::read_until_valid(unsigned char * buffer, size_t buffer_size, unsigned char delimiter, int timeout_ms)
{
	if (!is_connected)
    {
        return ERROR_DISCONNECTED;
    }
	if(_frame_found_callback == NULL)
	{
		return ERROR_UNREGISTERED_CALLBACK;
	}
	bytestream_t stream = {buffer, buffer_size, 0, 0};	//init stream container

    auto start_time = std::chrono::steady_clock::now();

	uint8_t read_buf[READ_CHUNK_SIZE];
	while(1)
	{
		auto current_time = std::chrono::steady_clock::now();
        auto elapsed_ms = std::chrono::duration_cast<std::chrono::milliseconds>(current_time - start_time).count();

        if (elapsed_ms >= timeout_ms)
        {
            return ERROR_READ_TIMEOUT;	//timeout
        }
        int bytes_read = read(read_buf, sizeof(read_buf));	//drain the kernel buffer into the read_buf stack buffer.
		if(bytes_read < 0)
		{
			return ERROR_READ_FAILURE;
		}

		// Check for delimiters in the newly read data
		for (int i = 0; i < bytes_read; i++)
		{
			int rc = bytestream(read_buf[i], &stream, delimiter);
			if(rc == BYTESTREAM_SUCCESS)	//contract is clear. If the function returns success, len is valid. Otherwise it is stale.
			{
				bool valid = _frame_found_callback(&stream, _user_context);
				if(valid)
				{
					return (int)stream.len;	//the check valid callback is responsible for extracting the decoded length and checking it on its end
				}
			}
		}
	}
}

int Serial::read_until_delimiter(uint8_t* buffer, size_t buffer_size, unsigned char delimiter, int timeout_ms)
{
	if (!is_connected)
    {
        return ERROR_DISCONNECTED;
    }
	bytestream_t stream = {buffer, buffer_size, 0, 0};	//init stream container

    auto start_time = std::chrono::steady_clock::now();
	
	uint8_t read_buf[READ_CHUNK_SIZE];
    while (1)
    {
        // Check timeout
        auto current_time = std::chrono::steady_clock::now();
        auto elapsed_ms = std::chrono::duration_cast<std::chrono::milliseconds>(current_time - start_time).count();

        if (elapsed_ms >= timeout_ms)
        {
            return ERROR_READ_TIMEOUT;	//timeout
        }

        int bytes_read = read(read_buf, sizeof(read_buf));	//drain the kernel buffer into the read_buf stack buffer. 
		if(bytes_read < 0)
		{
			return ERROR_READ_FAILURE;
		}

		// Check for delimiters in the newly read data
		for (int i = 0; i < bytes_read; i++)
		{
			int rc = bytestream(read_buf[i], &stream, delimiter);
			if(rc == BYTESTREAM_SUCCESS && stream.len != 0)	//contract is clear. If the function returns success, len is valid. Otherwise it is stale.
			{
				return (int)(stream.len);
			}
		}
    }
}

bool Serial::connected() 
{
    return is_connected;
}

unsigned long Serial::get_baud_rate() 
{
    return baud_rate;
}

bool Serial::set_baudrate(unsigned long baudrate)
{
    if (!is_connected)
    {
        return false;
    }
    baud_rate = baudrate;
    configure_port();
    return true;
}

bool Serial::connect_to_port(const char* port_name) 
{
#ifdef _WIN32
    serial_handle = CreateFileA(port_name, 
                               GENERIC_READ | GENERIC_WRITE, 
                               0, 0, OPEN_EXISTING, 
                               FILE_ATTRIBUTE_NORMAL, 0);
    
    if (serial_handle == INVALID_HANDLE_VALUE) 
    {
        return false;
    }
    
    configure_port();
    is_connected = true;
    return true;
#else
    serial_fd = open(port_name, O_RDWR);
    if (serial_fd < 0) 
    {
        return false;
    }
    
    configure_port();
    is_connected = true;
    return true;
#endif
}

void Serial::configure_port() 
{
#ifdef _WIN32
    DCB serial_params = { 0 };
    serial_params.DCBlength = sizeof(serial_params);
    serial_params.BaudRate = baud_rate;
    serial_params.ByteSize = 8;
    serial_params.StopBits = ONESTOPBIT;
    serial_params.Parity = NOPARITY;
    
    if (SetCommState(serial_handle, &serial_params)) 
    {
        COMMTIMEOUTS timeouts = { 0 };
        timeouts.ReadIntervalTimeout = MAXDWORD;
        timeouts.ReadTotalTimeoutConstant = 0;
        timeouts.ReadTotalTimeoutMultiplier = 0;
        timeouts.WriteTotalTimeoutConstant = 0;
        timeouts.WriteTotalTimeoutMultiplier = 0;
        SetCommTimeouts(serial_handle, &timeouts);
    }
#else
    struct termios2 tty;
    ioctl(serial_fd, TCGETS2, &tty);
    
    // Configure the port
    tty.c_cflag &= ~CSIZE;
    tty.c_cflag |= CS8;
    tty.c_cflag &= ~PARENB;
    tty.c_cflag &= ~CSTOPB;
    tty.c_cflag &= ~CRTSCTS;
    tty.c_cflag |= CREAD | CLOCAL;
    
    tty.c_oflag = 0;
    tty.c_oflag &= ~OPOST;
    tty.c_iflag &= ~(IXON | IXOFF | IXANY);
    tty.c_iflag &= ~(IGNBRK|BRKINT|PARMRK|ISTRIP|INLCR|IGNCR|ICRNL);
    tty.c_lflag &= ~ICANON;
    tty.c_lflag &= ~ECHO;
    tty.c_lflag &= ~ECHOE;
    tty.c_lflag &= ~ECHONL;
    tty.c_lflag &= ~ISIG;
    
    // Custom baud rate
    tty.c_cflag &= ~CBAUD;
    tty.c_cflag |= CBAUDEX;
    tty.c_ispeed = baud_rate;
    tty.c_ospeed = baud_rate;
    
    // Timeout = 0
    tty.c_cc[VTIME] = 0;
    tty.c_cc[VMIN] = 0;
    
    ioctl(serial_fd, TCSETS2, &tty);
#endif
}

#ifndef _WIN32
// Walk sysfs parent dirs (following symlinks) to find the named attribute file.
static std::string find_sysfs_attr(const std::string& sysfs_path, const std::string& attr)
{
    char resolved[PATH_MAX];
    if (!realpath(sysfs_path.c_str(), resolved))
        return "";

    std::string path = resolved;
    for (int i = 0; i < 8; i++)
    {
        std::ifstream f(path + "/" + attr);
        if (f.good())
        {
            std::string val;
            if (std::getline(f, val))
                return val;
        }
        size_t slash = path.rfind('/');
        if (slash == std::string::npos || slash == 0)
            break;
        path = path.substr(0, slash);
    }
    return "";
}
#endif

static std::string to_upper(std::string s)
{
    for (char& c : s) c = (char)toupper((unsigned char)c);
    return s;
}

void Serial::list_ports(std::vector<PortInfo>& ports)
{
    ports.clear();

#ifdef _WIN32
    HDEVINFO dev_info = SetupDiGetClassDevsA(
        &GUID_DEVCLASS_PORTS, NULL, NULL, DIGCF_PRESENT);
    if (dev_info == INVALID_HANDLE_VALUE)
        return;

    SP_DEVINFO_DATA dev_data = {};
    dev_data.cbSize = sizeof(SP_DEVINFO_DATA);

    for (DWORD i = 0; SetupDiEnumDeviceInfo(dev_info, i, &dev_data); i++)
    {
        char port_name[32] = {};
        HKEY key = SetupDiOpenDevRegKey(
            dev_info, &dev_data, DICS_FLAG_GLOBAL, 0, DIREG_DEV, KEY_READ);
        if (key != INVALID_HANDLE_VALUE)
        {
            DWORD size = sizeof(port_name);
            RegQueryValueExA(key, "PortName", NULL, NULL, (LPBYTE)port_name, &size);
            RegCloseKey(key);
        }
        if (strlen(port_name) == 0)
            continue;

        char instance_id[256] = {};
        SetupDiGetDeviceInstanceIdA(
            dev_info, &dev_data, instance_id, sizeof(instance_id), NULL);

        char friendly_name[256] = {};
        SetupDiGetDeviceRegistryPropertyA(
            dev_info, &dev_data, SPDRP_FRIENDLYNAME,
            NULL, (PBYTE)friendly_name, sizeof(friendly_name), NULL);

        // Serial number is the last backslash-delimited component of the instance ID
        // e.g. "USB\VID_10C4&PID_EA60\0001" -> "0001"
        std::string iid = instance_id;
        size_t sn_pos = iid.rfind('\\');
        std::string sn = (sn_pos != std::string::npos) ? iid.substr(sn_pos + 1) : "";

        // VID/PID from instance ID: "VID_10C4&PID_EA60"
        std::string vid, pid;
        size_t vid_pos = iid.find("VID_");
        size_t pid_pos = iid.find("PID_");
        if (vid_pos != std::string::npos)
            vid = iid.substr(vid_pos + 4, 4);
        if (pid_pos != std::string::npos)
            pid = iid.substr(pid_pos + 4, 4);

        PortInfo info;
        info.port_name     = port_name;
        info.serial_number = to_upper(sn);
        info.vid           = to_upper(vid);
        info.pid           = to_upper(pid);
        info.description   = friendly_name;
        ports.push_back(info);
    }

    SetupDiDestroyDeviceInfoList(dev_info);

#else
    const std::string sys_tty = "/sys/class/tty/";
    DIR* dir = opendir(sys_tty.c_str());
    if (!dir)
        return;

    std::vector<std::string> names;
    struct dirent* ent;
    while ((ent = readdir(dir)) != nullptr)
    {
        std::string name = ent->d_name;
        if (name.rfind("ttyUSB", 0) == 0 || name.rfind("ttyACM", 0) == 0)
            names.push_back(name);
    }
    closedir(dir);
    std::sort(names.begin(), names.end());

    for (const auto& name : names)
    {
        std::string sysfs = sys_tty + name;
        PortInfo info;
        info.port_name     = "/dev/" + name;
        info.serial_number = to_upper(find_sysfs_attr(sysfs, "serial"));
        info.vid           = to_upper(find_sysfs_attr(sysfs, "idVendor"));
        info.pid           = to_upper(find_sysfs_attr(sysfs, "idProduct"));
        info.description   = find_sysfs_attr(sysfs, "product");
        ports.push_back(info);
    }
#endif
}

/**
 * @brief Connect to the first available port matching all specified attributes.
 *
 * Each non-empty field in @p filter is used as a match criterion. Empty fields
 * are treated as wildcards and ignored. port_name is never used as a filter
 * criterion; use connect() directly if the port name is already known.
 *
 * @param filter   PortInfo with one or more fields set to narrow the search.
 *                 Fields: serial_number, vid, pid, description. All non-empty
 *                 fields must match for a port to be selected.
 * @param baudrate Baud rate to configure on the matched port.
 * @return true if a matching port was found and successfully opened, false otherwise.
 */
bool Serial::connect_by_attribute(const PortInfo& filter, unsigned long baudrate)
{
    this->baud_rate = baudrate;

    std::vector<PortInfo> ports;
    list_ports(ports);

    for (const auto& info : ports)
    {
        if (!filter.serial_number.empty() && info.serial_number != filter.serial_number)
		{
			continue;
		}
        if (!filter.vid.empty()           && info.vid           != filter.vid)
		{
			continue;
		}
        if (!filter.pid.empty()           && info.pid           != filter.pid)
		{
			continue;
		}
        if (!filter.description.empty()   && info.description   != filter.description)
		{
			continue;
		}

#ifdef _WIN32
        std::string full_port = "\\\\.\\" + info.port_name;
        return connect_to_port(full_port.c_str());
#else
        return connect_to_port(info.port_name.c_str());
#endif
    }
    return false;
}
