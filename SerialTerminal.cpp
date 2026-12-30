#include <cstdlib>
#include <iostream>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <thread>
#include <Windows.h>


// error handling
[[noreturn]] void errHandle(int errNo , const char* errLocation)
{
	LPSTR errMsg;
	FormatMessageA(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS | FORMAT_MESSAGE_MAX_WIDTH_MASK , NULL , errNo , NULL , reinterpret_cast<LPSTR>(&errMsg) , NULL , NULL);

	std::cerr << "=== ERROR --- {" << errLocation << "} FAILED --- " << errNo << ": " << errMsg << "===" << std::endl << "=== PROGRAM TERMINATED {" << errNo << "} ===" << std::endl;


	LocalFree(errMsg);

	exit(errNo);
}


// stdout/stderr mutex for overlapping console outputs
std::mutex consoleMutex;


// endpoint
/*static*/struct Endpoint
{
	public:
		// attributes
		static inline int port; // COM port number
		static inline std::string COM; // COM port id
		static inline HANDLE handle; // handle to COM port


		// methods
		static inline void inputCOM() // input COM port number
		{
			while (true)
			{
				std::string input;
				std::cout << "Enter COM port number: COM";
				std::getline(std::cin , input);
				try
				{
					size_t size;
					port = std::stoi(input , &size);
					if (size != input.size())
					{
						throw std::invalid_argument("stoi");
					}
					if (port < 1 || port > 256)
					{
						throw std::range_error("stoi");
					}
				}
				catch (...)
				{
					std::cout << "Invalid input. Enter a valid COM port number between 1 and 256" << std::endl;
					continue;
				}

				COM = "\\\\.\\COM" + std::to_string(port);

				handle = CreateFileA(COM.c_str() , GENERIC_READ | GENERIC_WRITE , 0 , NULL , OPEN_EXISTING , NULL , NULL);
				if (handle == INVALID_HANDLE_VALUE)
				{
					std::cout << "Invalid input. Enter a valid open COM port" << std::endl;
					continue;
				}
				break;
			}
			std::cout << std::endl;


			return;
		}
};


struct Init
{
	public:
		// attributes
		DCB dcb
		{
			.DCBlength = sizeof(DCB)
		};

		COMMTIMEOUTS timeouts
		{
			.ReadIntervalTimeout = 20 ,
			.ReadTotalTimeoutMultiplier = 1 ,
			.ReadTotalTimeoutConstant = 100 ,
			.WriteTotalTimeoutMultiplier = 1 ,
			.WriteTotalTimeoutConstant = 100
		};


		// constructor
		Init() // default
		{
			// init dcb
			if (!GetCommState(Endpoint::handle , &dcb))
			{
				errHandle(GetLastError() , "GetCommState(handle , &dcb)");
			}

			dcb.BaudRate = CBR_115200;
			dcb.fOutxCtsFlow = TRUE;
			dcb.fRtsControl = RTS_CONTROL_HANDSHAKE;
			dcb.ByteSize = 8;
			dcb.Parity = NOPARITY;
			dcb.StopBits = ONESTOPBIT;

			if (!SetCommState(Endpoint::handle , &dcb))
			{
				errHandle(GetLastError() , "SetCommState(handle , &dcb)");
			}

			// init timeouts
			if (!SetCommTimeouts(Endpoint::handle , &timeouts))
			{
				errHandle(GetLastError() , "SetCommTimeouts(handle , &timeouts)");
			}
		}


		// rule of five
		Init(const Init&) = delete; // delete copy constructor
		Init(Init&&) = delete; // delete move constructor
		Init& operator=(const Init&) = delete; // delete copy assignment operator
		Init& operator=(Init&&) = delete; // delete move assignment operator


		// destructor
		~Init() noexcept
		{
			if (!CloseHandle(Endpoint::handle))
			{
				errHandle(GetLastError() , "CloseHandle(handle)");
			}
		}
};


// rx/tx
class RxTx
{
	public:
		// attributes
		std::string prompt = Endpoint::COM + "> ";


		// methods
		[[nodiscard]] std::string inputTx() // input command
		{
			std::string cmd;

			while (true)
			{
				{ // prevents prompt from overlapping
					std::lock_guard<std::mutex> consoleLock(consoleMutex); // mutex lock for overlapping console inputs

					std::cout << "\x1b[2K\r" << prompt;
				}

				std::getline(std::cin , cmd);
				if (!cmd.empty())
				{
					break;
				}
			}


			return cmd;
		}

		[[nodiscard]] std::string serialRx(HANDLE handle) // receives bytes
		{
			char buffer[512];
			DWORD bytesRead;

			if (!ReadFile(handle , buffer , sizeof(buffer) - 1 , &bytesRead , NULL))
			{
				errHandle(GetLastError() , "ReadFile(handle , buffer , sizeof(buffer) - 1 , &bytesRead , NULL)");
			}


			return std::string(buffer , bytesRead);
		}

		void serialRxLoop(HANDLE handle) // recv loop for multithreading
		{
			while (true)
			{
				std::string rx = serialRx(handle);
				if (rx.empty())
				{
					continue;
				}

				std::lock_guard<std::mutex> consoleLock(consoleMutex); // mutex lock for overlapping console outputs

				std::cout << "\x1b[2K\r" << rx << std::endl << prompt;
			}


			return;
		}

		void serialTx(HANDLE handle , std::optional<std::string> tx = std::nullopt) // send command
		{
			if (!tx)
			{
				tx = inputTx();
			}
			*tx += '\r'; // at commands must end with carriage return

			size_t bytesRemaining = tx->size();
			size_t bytesSentTotal = 0;
			while (bytesRemaining > 0)
			{
				DWORD bytesSent = 0;
				if (!WriteFile(handle , tx->c_str() + bytesSentTotal , bytesRemaining , &bytesSent , NULL))
				{
					errHandle(GetLastError() , "WriteFile(handle , tx->c_str() + bytesSentTotal , bytesRemaining , &bytesSent , NULL)");
				}
				if (bytesSent == 0)
				{
					break;
				}
				bytesSentTotal += bytesSent;
				bytesRemaining -= bytesSent;
			}


			return;
		}

		void serialTxLoop(HANDLE handle) // send loop for multithreading
		{
			while (true)
			{
				serialTx(handle);
			}


			return;
		}
};


int main()
{
	Endpoint::inputCOM(); // createfilea()
	Init init; // setcommstate()

	RxTx rxtx;
	std::thread rxThread(&RxTx::serialRxLoop , &rxtx , Endpoint::handle);
	std::thread txThread(&RxTx::serialTxLoop , &rxtx , Endpoint::handle);
	rxThread.join();
	txThread.join();


	return 0;
}