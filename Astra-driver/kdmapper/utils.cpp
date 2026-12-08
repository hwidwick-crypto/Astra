#include "utils.hpp"

std::wstring utils::GetFullTempPath() {
	wchar_t temp_directory[MAX_PATH + 1] = { 0 };
	const uint32_t get_temp_path_ret = GetTempPathW(sizeof(temp_directory) / 2, temp_directory);
	if (!get_temp_path_ret || get_temp_path_ret > MAX_PATH + 1) {
		Log(L"[-] Failed to get temp path" << std::endl);
		return L"";
	}
	if (temp_directory[wcslen(temp_directory) - 1] == L'\\')
		temp_directory[wcslen(temp_directory) - 1] = 0x0;

	return std::wstring(temp_directory);
}

bool utils::ReadFileToMemory(const std::wstring& file_path, std::vector<uint8_t>* out_buffer) {
	std::ifstream file_ifstream(file_path, std::ios::binary);

	if (!file_ifstream)
		return false;

	out_buffer->assign((std::istreambuf_iterator<char>(file_ifstream)), std::istreambuf_iterator<char>());
	file_ifstream.close();

	return true;
}

bool utils::CreateFileFromMemory(const std::wstring& desired_file_path, const char* address, size_t size) {
	std::ofstream file_ofstream(desired_file_path.c_str(), std::ios_base::out | std::ios_base::binary);

	if (!file_ofstream.write(address, size)) {
		file_ofstream.close();
		return false;
	}

	file_ofstream.close();
	return true;
}

uint64_t utils::GetKernelModuleAddress(const std::string& module_name) {
	void* buffer = nullptr;
	DWORD buffer_size = 0x20000;

	buffer = VirtualAlloc(nullptr, buffer_size, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
	if (!buffer)
		return 0;

	NTSTATUS status = NtQuerySystemInformation(static_cast<SYSTEM_INFORMATION_CLASS>(nt::SystemModuleInformation), buffer, buffer_size, &buffer_size);

	while (status == nt::STATUS_INFO_LENGTH_MISMATCH) {
		if (buffer != nullptr)
			VirtualFree(buffer, 0, MEM_RELEASE);

		buffer_size += 0x10000;
		buffer = VirtualAlloc(nullptr, buffer_size, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
		if (!buffer)
			break;

		status = NtQuerySystemInformation(static_cast<SYSTEM_INFORMATION_CLASS>(nt::SystemModuleInformation), buffer, buffer_size, &buffer_size);
	}

	if (NT_SUCCESS(status) && buffer != nullptr) {
		const auto modules = static_cast<nt::PRTL_PROCESS_MODULES>(buffer);
		if (modules) {
			for (auto i = 0u; i < modules->NumberOfModules; ++i) {
				const std::string current_module_name = std::string(reinterpret_cast<char*>(modules->Modules[i].FullPathName) + modules->Modules[i].OffsetToFileName);

				bool is_match = (_stricmp(current_module_name.c_str(), module_name.c_str()) == 0);

				// Handle Windows 11 kernel module aliases (ntkrnlmp.exe, ntkrla57.exe, ntkrnlpa.exe) and index 0
				if (!is_match && _stricmp(module_name.c_str(), "ntoskrnl.exe") == 0) {
					if (i == 0 ||
						_stricmp(current_module_name.c_str(), "ntkrnlmp.exe") == 0 ||
						_stricmp(current_module_name.c_str(), "ntkrla57.exe") == 0 ||
						_stricmp(current_module_name.c_str(), "ntkrnlpa.exe") == 0) {
						is_match = true;
					}
				}

				if (is_match) {
					const uint64_t result = reinterpret_cast<uint64_t>(modules->Modules[i].ImageBase);
					VirtualFree(buffer, 0, MEM_RELEASE);
					return result;
				}
			}
		}
	}

	if (buffer != nullptr)
		VirtualFree(buffer, 0, MEM_RELEASE);

	// Fallback to EnumDeviceDrivers if NtQuerySystemInformation didn't find the module
	LPVOID drivers[1024];
	DWORD cbNeeded = 0;
	if (EnumDeviceDrivers(drivers, sizeof(drivers), &cbNeeded) && cbNeeded > 0) {
		int cDrivers = cbNeeded / sizeof(drivers[0]);
		for (int i = 0; i < cDrivers; i++) {
			char szDriver[MAX_PATH] = { 0 };
			if (GetDeviceDriverBaseNameA(drivers[i], szDriver, sizeof(szDriver))) {
				bool is_match = (_stricmp(szDriver, module_name.c_str()) == 0);
				if (!is_match && _stricmp(module_name.c_str(), "ntoskrnl.exe") == 0) {
					if (i == 0 ||
						_stricmp(szDriver, "ntkrnlmp.exe") == 0 ||
						_stricmp(szDriver, "ntkrla57.exe") == 0 ||
						_stricmp(szDriver, "ntkrnlpa.exe") == 0) {
						is_match = true;
					}
				}
				if (is_match) {
					return (uint64_t)drivers[i];
				}
			}
		}
		if (_stricmp(module_name.c_str(), "ntoskrnl.exe") == 0 && cDrivers > 0) {
			return (uint64_t)drivers[0];
		}
	}

	return 0;
}

BOOLEAN utils::bDataCompare(const BYTE* pData, const BYTE* bMask, const char* szMask) {
	for (; *szMask; ++szMask, ++pData, ++bMask)
		if (*szMask == 'x' && *pData != *bMask)
			return 0;
	return (*szMask) == 0;
}

uintptr_t utils::FindPattern(uintptr_t dwAddress, uintptr_t dwLen, BYTE* bMask, const char* szMask) {
	size_t max_len = dwLen - strlen(szMask);
	for (uintptr_t i = 0; i < max_len; i++)
		if (bDataCompare((BYTE*)(dwAddress + i), bMask, szMask))
			return (uintptr_t)(dwAddress + i);
	return 0;
}

PVOID utils::FindSection(const char* sectionName, uintptr_t modulePtr, PULONG size) {
	size_t namelength = strlen(sectionName);
	PIMAGE_NT_HEADERS headers = (PIMAGE_NT_HEADERS)(modulePtr + ((PIMAGE_DOS_HEADER)modulePtr)->e_lfanew);
	PIMAGE_SECTION_HEADER sections = IMAGE_FIRST_SECTION(headers);
	for (DWORD i = 0; i < headers->FileHeader.NumberOfSections; ++i) {
		PIMAGE_SECTION_HEADER section = &sections[i];
		if (memcmp(section->Name, sectionName, namelength) == 0 &&
			namelength == strlen((char*)section->Name)) {
			if (!section->VirtualAddress) {
				return 0;
			}
			if (size) {
				*size = section->Misc.VirtualSize;
			}
			return (PVOID)(modulePtr + section->VirtualAddress);
		}
	}
	return 0;
}