#include "stdafx.h"
#include "prot_defines.h"

PVOID(NTAPI *NtConvertBetweenAuxiliaryCounterAndPerformanceCounter)(PVOID, PVOID, PVOID, PVOID);

namespace Comm {
	BOOL Setup() {
		vm_lite_start;
		auto module = LoadLibrary("ntdll.dll");
		if (!module) {
			return FALSE;
		}

		*reinterpret_cast<PVOID *>(&NtConvertBetweenAuxiliaryCounterAndPerformanceCounter) = GetProcAddress(module, "NtConvertBetweenAuxiliaryCounterAndPerformanceCounter");
		if (!NtConvertBetweenAuxiliaryCounterAndPerformanceCounter) {
			return FALSE;
		}
		vm_lite_end;
		return TRUE;
	}

	NTSTATUS SendRequest(REQUEST_TYPE type, PVOID args, SIZE_T argsSize) {
		vm_hard2_start("comm_req");
		REQUEST_DATA request = { 0 };
		request.Unique = DATA_UNIQUE;
		request.Type = type;
		request.Arguments = args;

		auto requestPtr = &request;

		auto status = 0ULL;
		NtConvertBetweenAuxiliaryCounterAndPerformanceCounter(0, &requestPtr, &status, 0);
		return static_cast<NTSTATUS>(status);
		vm_hard2_end;
	}

	Process::Process(LPCWSTR processName) {
		vm_lite_start;
		auto snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
		if (snapshot == INVALID_HANDLE_VALUE) {
			return;
		}

		PROCESSENTRY32 entry = { 0 };
		entry.dwSize = sizeof(entry);
		if (Process32First(snapshot, &entry)) {
			do {
				if (_wcsicmp(StrToWStr(entry.szExeFile), processName) == 0) {
					this->ProcessId = entry.th32ProcessID;
					break;
				}
			} while (Process32Next(snapshot, &entry));
		}

		CloseHandle(snapshot);
		vm_lite_end;
	}

	BOOLEAN Process::Valid() {
		return this->ProcessId != 0;
	}

	NTSTATUS Process::Extend(LPCWSTR moduleName, DWORD size) {
		REQUEST_EXTEND req = { 0 };
		req.ProcessId = this->ProcessId;
		req.Size = size;
		if (moduleName) {
			wcscpy_s(req.Module, _countof(req.Module), moduleName);
		}

		return SendRequest(REQUEST_TYPE::EXTEND, &req, sizeof(req));
	}

	NTSTATUS Process::ExtendAt(PVOID address, DWORD size) {
		REQUEST_EXTEND req = { 0 };
		req.ProcessId = this->ProcessId;
		req.Size = size;
		req.Address = address;

		return SendRequest(REQUEST_TYPE::EXTEND, &req, sizeof(req));
	}

	NTSTATUS Process::Write(PVOID dest, PVOID src, DWORD size) {
		REQUEST_WRITE req = { 0 };
		req.ProcessId = this->ProcessId;
		req.Dest = dest;
		req.Src = src;
		req.Size = size;

		return SendRequest(REQUEST_TYPE::WRITE, &req, sizeof(req));
	}

	NTSTATUS Process::Read(PVOID dest, PVOID src, DWORD size) {
		REQUEST_READ req = { 0 };
		req.ProcessId = this->ProcessId;
		req.Dest = dest;
		req.Src = src;
		req.Size = size;

		return SendRequest(REQUEST_TYPE::READ, &req, sizeof(req));
	}

	NTSTATUS Process::Protect(PVOID address, DWORD size, PDWORD inOutProtect) {
		REQUEST_PROTECT req = { 0 };
		req.ProcessId = this->ProcessId;
		req.Address = address;
		req.Size = size;
		req.InOutProtect = inOutProtect;

		return SendRequest(REQUEST_TYPE::PROTECT, &req, sizeof(req));
	}

	PVOID Process::Alloc(DWORD size, DWORD protect) {
		PVOID outAddress = NULL;

		REQUEST_ALLOC req = { 0 };
		req.ProcessId = this->ProcessId;
		req.OutAddress = &outAddress;
		req.Size = size;
		req.Protect = protect;

		SendRequest(REQUEST_TYPE::ALLOC, &req, sizeof(req));

		return outAddress;
	}

	NTSTATUS Process::Free(PVOID address) {
		REQUEST_FREE req = { 0 };
		req.ProcessId = this->ProcessId;
		req.Address = address;

		return SendRequest(REQUEST_TYPE::FREE, &req, sizeof(req));
	}

	NTSTATUS Process::Module(LPCWSTR moduleName, PBYTE *base, PDWORD size) {
		REQUEST_MODULE req = { 0 };
		req.ProcessId = this->ProcessId;
		req.OutAddress = base;
		req.OutSize = size;
		if (moduleName) {
			wcscpy_s(req.Module, _countof(req.Module), moduleName);
		}

		return SendRequest(REQUEST_TYPE::MODULE, &req, sizeof(req));
	}

	NTSTATUS Process::Status(DRIVER_STATUS* out) {
		REQUEST_STATUS req = { 0 };
		req.ProcessId = this->ProcessId;
		req.Out = out;

		return SendRequest(REQUEST_TYPE::STATUS, &req, sizeof(req));
	}

	NTSTATUS Process::KDump(PVOID src, PVOID dest, DWORD size) {
		REQUEST_KDUMP req = { 0 };
		req.ProcessId = this->ProcessId;
		req.Src = src;
		req.Dest = dest;
		req.Size = size;

		return SendRequest(REQUEST_TYPE::KDUMP, &req, sizeof(req));
	}
}
