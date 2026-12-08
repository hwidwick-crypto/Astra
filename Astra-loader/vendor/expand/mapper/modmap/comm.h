#pragma once

namespace Comm {
	const auto DATA_UNIQUE = 0x1234UL;

	enum class REQUEST_TYPE {
		EXTEND,
		WRITE,
		READ,
		PROTECT,
		ALLOC,
		FREE,
		MODULE,
		STATUS,
		KDUMP,
	};

	// должно совпадать с kernel-mode\core.h
#define DRIVER_VERSION 7

	typedef struct _DRIVER_STATUS {
		DWORD Version;
		DWORD BuildNumber;
		DWORD HookInstalled;
		DWORD PatternsFound;
		DWORD MiResolved;
		PVOID KernelBase;
		PVOID MiAllocateVadAddress;
		PVOID MiInsertVadChargesAddress;
		PVOID MiInsertVadAddress;
	} DRIVER_STATUS;

	typedef struct _REQUEST_KDUMP {
		DWORD ProcessId;
		PVOID Src;
		PVOID Dest;
		DWORD Size;
	} REQUEST_KDUMP, *PREQUEST_KDUMP;

	typedef struct _REQUEST_STATUS {
		DWORD ProcessId;
		PVOID Out;
	} REQUEST_STATUS, *PREQUEST_STATUS;

	typedef struct _REQUEST_DATA {
		DWORD Unique;
		REQUEST_TYPE Type;
		PVOID Arguments;
	} REQUEST_DATA, *PREQUEST_DATA;

	typedef struct _REQUEST_EXTEND {
		DWORD ProcessId;
		WCHAR Module[0xFF];
		DWORD Size;
		PVOID Address;   // если задан - работаем по конкретному адресу, а не за модулем
	} REQUEST_EXTEND, *PREQUEST_EXTEND;

	typedef struct _REQUEST_WRITE {
		DWORD ProcessId;
		PVOID Dest;
		PVOID Src;
		DWORD Size;
	} REQUEST_WRITE, *PREQUEST_WRITE;

	typedef struct _REQUEST_READ {
		DWORD ProcessId;
		PVOID Dest;
		PVOID Src;
		DWORD Size;
	} REQUEST_READ, *PREQUEST_READ;

	typedef struct _REQUEST_PROTECT {
		DWORD ProcessId;
		PVOID Address;
		DWORD Size;
		PDWORD InOutProtect;
	} REQUEST_PROTECT, *PREQUEST_PROTECT;

	typedef struct _REQUEST_ALLOC {
		DWORD ProcessId;
		PVOID OutAddress;
		DWORD Size;
		DWORD Protect;
	} REQUEST_ALLOC, *PREQUEST_ALLOC;

	typedef struct _REQUEST_FREE {
		DWORD ProcessId;
		PVOID Address;
	} REQUEST_FREE, *PREQUEST_FREE;

	typedef struct _REQUEST_MODULE {
		DWORD ProcessId;
		WCHAR Module[0xFF];
		PBYTE *OutAddress;
		PDWORD OutSize;
	} REQUEST_MODULE, *PREQUEST_MODULE;

	BOOL Setup();

	class Process {
	private:
		DWORD ProcessId = 0;

	public:
		Process(DWORD processId) : ProcessId{ processId } {}
		Process(LPCWSTR processName);

		BOOLEAN Valid();
		DWORD Id() const { return ProcessId; }
		NTSTATUS Extend(LPCWSTR module, DWORD size);
		NTSTATUS ExtendAt(PVOID address, DWORD size);
		NTSTATUS Write(PVOID dest, PVOID src, DWORD size);
		NTSTATUS Read(PVOID dest, PVOID src, DWORD size);
		NTSTATUS Protect(PVOID address, DWORD size, PDWORD inOutProtect);
		PVOID Alloc(DWORD size, DWORD protect);
		NTSTATUS Free(PVOID address);
		NTSTATUS Module(LPCWSTR moduleName, PBYTE *base, PDWORD size);
		NTSTATUS Status(DRIVER_STATUS* out);
		NTSTATUS KDump(PVOID src, PVOID dest, DWORD size);
	};
}