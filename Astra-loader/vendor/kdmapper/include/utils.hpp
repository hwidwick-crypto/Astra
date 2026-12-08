#pragma once

// Upstream kdmapper throws every diagnostic away; log_sink.hpp forwards the
// lines to the loader log instead.
#include <Windows.h>
#include <TlHelp32.h>
#include <psapi.h>
#include <stdint.h>
#include <vector>
#include <string>
#include <iostream>
#include <fstream>

#pragma comment(lib, "Psapi.lib")

#include "nt.hpp"
#include "log_sink.hpp"

namespace utils
{
	std::wstring GetFullTempPath();
	bool ReadFileToMemory(const std::wstring& file_path, std::vector<uint8_t>* out_buffer);
	bool CreateFileFromMemory(const std::wstring& desired_file_path, const char* address, size_t size);
	uint64_t GetKernelModuleAddress(const std::string& module_name);
	BOOLEAN bDataCompare(const BYTE* pData, const BYTE* bMask, const char* szMask);
	uintptr_t FindPattern(uintptr_t dwAddress, uintptr_t dwLen, BYTE* bMask, const char* szMask);
	PVOID FindSection(const char* sectionName, uintptr_t modulePtr, PULONG size);
}