#include "stdafx.h"
#include <thread>
#include <chrono>
#include <vector>
#include <string>
#include <cwchar>
#include <winternl.h>
#include "../console.hpp"

// CBA to make this cleaner
namespace Map {
	namespace {
		std::string hex(unsigned __int64 value) {
			char buf[24];
			wsprintfA(buf, "%I64X", value);
			return std::string(buf);
		}

		// NTSTATUS из драйвера приходит 32-битным, в логе он нужен как есть
		std::string status_hex(NTSTATUS status) {
			return hex(static_cast<DWORD>(status));
		}

		// TlsSlots в TEB x64. Смещение стабильно на Win10/Win11 x64, поэтому
		// держимся первых 64 слотов и не связываемся с TlsExpansionSlots.
		constexpr DWORD k_teb_tls_slots = 0x1480;
		constexpr DWORD k_tls_slot_count = 64;
	}

	PIMAGE_SECTION_HEADER TranslateRawSection(PIMAGE_NT_HEADERS nt, DWORD rva) {
		auto section = IMAGE_FIRST_SECTION(nt);
		for (auto i = 0; i < nt->FileHeader.NumberOfSections; ++i, ++section) {
			if (rva >= section->VirtualAddress && rva < section->VirtualAddress + section->Misc.VirtualSize) {
				return section;
			}
		}

		return NULL;
	}

	PVOID TranslateRaw(PBYTE base, PIMAGE_NT_HEADERS nt, DWORD rva) {
		auto section = TranslateRawSection(nt, rva);
		if (!section) {
			return NULL;
		}

		return base + section->PointerToRawData + (rva - section->VirtualAddress);
	}

	// Модуль, которому реально принадлежит адрес: kernel32 отдаёт половину своих
	// экспортов форвардерами в kernelbase/ntdll, и смещение от kernel32 даёт мусор
	HMODULE OwnerOf(PVOID fn) {
		HMODULE owner = NULL;
		GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
			reinterpret_cast<LPCSTR>(fn), &owner);
		return owner;
	}

	BOOLEAN ResolveImports(Comm::Process &process, PBYTE base, PIMAGE_NT_HEADERS nt) {
		auto rva = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress;
		if (!rva) {
			return TRUE;
		}

		auto importDescriptor = reinterpret_cast<PIMAGE_IMPORT_DESCRIPTOR>(TranslateRaw(base, nt, rva));
		if (!importDescriptor) {
			return TRUE;
		}

		for (; importDescriptor->FirstThunk; ++importDescriptor) {
			auto moduleName = reinterpret_cast<PCHAR>(TranslateRaw(base, nt, importDescriptor->Name));
			if (!moduleName || !moduleName[0]) {
				break;
			}

			console << "  import: " + std::string(moduleName);

			auto module = LoadLibraryA(moduleName);
			if (!module) {
				console << "  import module wont load locally";
				return FALSE;
			}

			auto thunk = reinterpret_cast<PIMAGE_THUNK_DATA>(TranslateRaw(base, nt, importDescriptor->FirstThunk));
			if (!thunk) {
				return FALSE;
			}

			for (; thunk->u1.AddressOfData; ++thunk) {
				FARPROC fn = NULL;
				const char *importName = nullptr;

				if (thunk->u1.Ordinal & IMAGE_ORDINAL_FLAG64) {
					fn = GetProcAddress(module, reinterpret_cast<LPCSTR>(thunk->u1.Ordinal & 0xFFFF));
				}
				else {
					auto importByName = reinterpret_cast<PIMAGE_IMPORT_BY_NAME>(TranslateRaw(base, nt, static_cast<DWORD>(thunk->u1.AddressOfData)));
					if (!importByName) {
						continue;
					}

					importName = importByName->Name;
					fn = GetProcAddress(module, importByName->Name);
				}

				if (!fn) {
					console << "  import miss: " + std::string(importName ? importName : "?");
					continue;
				}

				// считаем адрес по модулю-владельцу, а не по запрошенному: иначе
				// форвард (kernel32 -> kernelbase/ntdll) уезжает на десятки мегабайт
				// и первый же вызов HeapAlloc прыгает в пустоту
				auto owner = OwnerOf(reinterpret_cast<PVOID>(fn));
				if (!owner) {
					console << "  import owner nf: " + std::string(importName ? importName : "?");
					continue;
				}

				wchar_t ownerPath[MAX_PATH] = { 0 };
				if (!GetModuleFileNameW(owner, ownerPath, MAX_PATH)) {
					continue;
				}

				const wchar_t *ownerName = wcsrchr(ownerPath, L'\\');
				ownerName = ownerName ? ownerName + 1 : ownerPath;

				PBYTE processOwnerBase = NULL;
				DWORD processOwnerSize = 0;
				if (process.Module(ownerName, &processOwnerBase, &processOwnerSize) != ERROR_SUCCESS || !processOwnerBase) {
					console << "  import owner missing in target: " + std::string(importName ? importName : "?");
					continue;
				}

				thunk->u1.Function = reinterpret_cast<UINT_PTR>(processOwnerBase + (reinterpret_cast<PBYTE>(fn) - reinterpret_cast<PBYTE>(owner)));
			}
		}

		return TRUE;
	}

	VOID ResolveRelocations(PBYTE base, PIMAGE_NT_HEADERS nt, PBYTE mapped) {
		auto &baseRelocDir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_BASERELOC];
		if (!baseRelocDir.VirtualAddress) {
			return;
		}

		auto reloc = reinterpret_cast<PIMAGE_BASE_RELOCATION>(TranslateRaw(base, nt, baseRelocDir.VirtualAddress));
		if (!reloc) {
			return;
		}

		for (auto currentSize = 0UL; currentSize < baseRelocDir.Size; ) {
			auto relocCount = (reloc->SizeOfBlock - sizeof(IMAGE_BASE_RELOCATION)) / sizeof(WORD);
			auto relocData = reinterpret_cast<PWORD>(reinterpret_cast<PBYTE>(reloc) + sizeof(IMAGE_BASE_RELOCATION));
			auto relocBase = reinterpret_cast<PBYTE>(TranslateRaw(base, nt, reloc->VirtualAddress));
			if (!relocBase) {
				break;
			}

			for (auto i = 0UL; i < relocCount; ++i, ++relocData) {
				auto data = *relocData;
				auto type = data >> 12;
				auto offset = data & 0xFFF;

				if (type == IMAGE_REL_BASED_DIR64) {
					*reinterpret_cast<PBYTE *>(relocBase + offset) += (mapped - reinterpret_cast<PBYTE>(nt->OptionalHeader.ImageBase));
				}
			}

			currentSize += reloc->SizeOfBlock;
			reloc = reinterpret_cast<PIMAGE_BASE_RELOCATION>(relocData);
		}
	}

	BOOLEAN MapHeaders(Comm::Process &process, PBYTE base, PIMAGE_NT_HEADERS nt, PBYTE mapped) {
		// пишем заголовки целиком (DOS + NT + OptionalHeader), иначе в памяти
		// остаётся только DOS-шапка до 0x108 байт, а DataDirectory туда не
		// попадает: модуль не находит свою .pdata и TLS, SEH не работает
		// и первая же раскрутка стека через кадры чита валит игру.
		// сигнатуры MZ/PE к этому моменту уже занулены (см. ExtendMap), так что
		// память по-прежнему не светит PE-шапкой при сканировании
		DWORD headersSize = nt->OptionalHeader.SizeOfHeaders;
		if (headersSize < 0x400 || headersSize > 0x10000) {
			headersSize = 0x1000;
		}

		return process.Write(mapped, base, headersSize) == ERROR_SUCCESS;
	}

	BOOLEAN MapSections(Comm::Process &process, PBYTE base, PIMAGE_NT_HEADERS nt, PBYTE mapped) {
		auto section = IMAGE_FIRST_SECTION(nt);
		for (auto i = 0; i < nt->FileHeader.NumberOfSections; ++i, ++section) {
			auto sectionSize = min(section->SizeOfRawData, section->Misc.VirtualSize);
			if (!sectionSize) {
				continue;
			}

			auto mappedSection = mapped + section->VirtualAddress;
			if (process.Write(mappedSection, base + section->PointerToRawData, sectionSize) != ERROR_SUCCESS) {
				return FALSE;
			}
		}

		return TRUE;
	}

	// Регистрируем .pdata: без этого __try/__except модуля не работают (на x64
	// обработчик ищется через RtlLookupFunctionEntry по таблице), и любая
	// раскрутка стека через кадры чита валит игру. RtlAddFunctionTable работает
	// с адресами текущего процесса, поэтому его зовёт сам модуль (см.
	// artemfatality2008.cpp), а не лоадер.

	// Выбираем свободный TLS-слот в target: смотрим слоты всех потоков и берём
	// индекс, который не занят ни одним из них.
	std::vector<DWORD> CollectThreads(DWORD processId) {
		std::vector<DWORD> threads;

		auto snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
		if (snapshot == INVALID_HANDLE_VALUE) {
			return threads;
		}

		THREADENTRY32 entry = { 0 };
		entry.dwSize = sizeof(entry);
		if (Thread32First(snapshot, &entry)) {
			do {
				if (entry.th32OwnerProcessID == processId) {
					threads.push_back(entry.th32ThreadID);
				}
			} while (Thread32Next(snapshot, &entry));
		}

		CloseHandle(snapshot);
		return threads;
	}

	PVOID ThreadTeb(DWORD threadId) {
		HANDLE thread = OpenThread(THREAD_QUERY_INFORMATION, FALSE, threadId);
		if (!thread) {
			return NULL;
		}

		typedef struct {
			NTSTATUS ExitStatus;
			PVOID TebBaseAddress;
			CLIENT_ID ClientId;
			KAFFINITY AffinityMask;
			KPRIORITY Priority;
			KPRIORITY BasePriority;
		} thread_basic_information;

		thread_basic_information info = { 0 };
		ULONG returned = 0;

		auto query = reinterpret_cast<NTSTATUS(NTAPI*)(HANDLE, ULONG, PVOID, ULONG, PULONG)>(GetProcAddress(LoadLibraryA("ntdll.dll"), "NtQueryInformationThread"));
		NTSTATUS status = static_cast<NTSTATUS>(0xC0000001L); // STATUS_UNSUCCESSFUL
		if (query) {
			status = query(thread, 0 /*ThreadBasicInformation*/, &info, sizeof(info), &returned);
		}

		CloseHandle(thread);

		if (status != 0 || !info.TebBaseAddress) {
			return NULL;
		}

		return info.TebBaseAddress;
	}

	PVOID ProcessPeb(HANDLE process) {
		if (!process) {
			return NULL;
		}

		typedef struct {
			NTSTATUS ExitStatus;
			PVOID PebBaseAddress;
			ULONGLONG AffinityMask;
			KPRIORITY BasePriority;
			ULONG_PTR UniqueProcessId;
			ULONG_PTR InheritedFromUniqueProcessId;
		} process_basic_information;

		auto query = reinterpret_cast<NTSTATUS(NTAPI*)(HANDLE, ULONG, PVOID, ULONG, PULONG)>(GetProcAddress(LoadLibraryA("ntdll.dll"), "NtQueryInformationProcess"));
		if (!query) {
			return NULL;
		}

		process_basic_information info = { 0 };
		ULONG returned = 0;
		if (query(process, 0 /*ProcessBasicInformation*/, &info, sizeof(info), &returned) != 0) {
			return NULL;
		}

		return info.PebBaseAddress;
	}

	// Биты занятых TLS-слотов из PEB->TlsBitmap: там ровно то, что знает сам
	// загрузчик, а не догадки по содержимому TEB
	BOOLEAN ReadTlsBitmap(Comm::Process &process, PBYTE peb, ULONGLONG &used) {
		// PEB->TlsBitmap: RTL_BITMAP { SizeOfBitMap, Buffer; }
		struct {
			ULONG size;
			ULONG pad;
			ULONG64 buffer;
		} bitmap = { 0 };

		if (!peb || process.Read(&bitmap, peb + 0x78, sizeof(bitmap)) != ERROR_SUCCESS) {
			return FALSE;
		}

		if (bitmap.size < k_tls_slot_count || !bitmap.buffer) {
			return FALSE;
		}

		// буфер битовой карты живёт прямо в PEB
		if (bitmap.buffer < reinterpret_cast<ULONG64>(peb) || bitmap.buffer > reinterpret_cast<ULONG64>(peb) + 0x200) {
			return FALSE;
		}

		ULONG words[2] = { 0 };
		if (process.Read(words, reinterpret_cast<PVOID>(bitmap.buffer), sizeof(words)) != ERROR_SUCCESS) {
			return FALSE;
		}

		used = (static_cast<ULONGLONG>(words[1]) << 32) | words[0];
		return TRUE;
	}

	// Помечаем слот занятым: иначе следующий TlsAlloc в игре выдаст этот же
	// индекс другому модулю и наши блоки начнут перетираться
	VOID MarkTlsSlotUsed(Comm::Process &process, PBYTE peb, DWORD index) {
		struct {
			ULONG size;
			ULONG pad;
			ULONG64 buffer;
		} bitmap = { 0 };

		if (!peb || process.Read(&bitmap, peb + 0x78, sizeof(bitmap)) != ERROR_SUCCESS) {
			return;
		}

		if (bitmap.size < k_tls_slot_count || !bitmap.buffer) {
			return;
		}

		auto word = reinterpret_cast<PVOID>(bitmap.buffer + (index / 32) * sizeof(ULONG));
		ULONG value = 0;
		if (process.Read(&value, word, sizeof(value)) != ERROR_SUCCESS) {
			return;
		}

		value |= 1UL << (index % 32);
		process.Write(word, &value, sizeof(value));
	}

	// У модуля есть TLS-директория, а машины загрузчика нет: выдаём слот и блок
	// TLS каждому живому потоку. Иначе _tls_index остаётся 0 и __declspec(thread)
	// читает слот главного exe, а по факту - чужой TLS-блок.
	BOOLEAN InitTls(Comm::Process &process, HANDLE target, PBYTE base, PIMAGE_NT_HEADERS nt, PBYTE mapped) {
		auto &tlsDir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_TLS];
		if (!tlsDir.VirtualAddress) {
			return TRUE;
		}

		// после релокаций поля директории - уже адреса в памяти игры
		auto dir = reinterpret_cast<PIMAGE_TLS_DIRECTORY>(TranslateRaw(base, nt, tlsDir.VirtualAddress));
		if (!dir) {
			return FALSE;
		}

		const auto start = static_cast<UINT_PTR>(dir->StartAddressOfRawData);
		const auto end = static_cast<UINT_PTR>(dir->EndAddressOfRawData);
		if (!dir->AddressOfIndex) {
			return TRUE;
		}

		const DWORD size = (end > start) ? static_cast<DWORD>(end - start > 0x1000 ? 0x1000 : end - start) : 0;
		const DWORD blockSize = size ? size : 8;

		auto templateRva = static_cast<DWORD>(start - reinterpret_cast<UINT_PTR>(mapped));
		auto templateRaw = TranslateRaw(base, nt, templateRva);

		auto threads = CollectThreads(process.Id());
		if (threads.empty()) {
			console << "  tls: no threads";
			return TRUE;
		}

		auto peb = reinterpret_cast<PBYTE>(ProcessPeb(target));

		std::vector<PVOID> tebs;
		ULONGLONG used = 0;
		if (ReadTlsBitmap(process, peb, used)) {
			console << "  tls: bitmap 0x" + hex(used);
		}

		for (auto id : threads) {
			auto teb = ThreadTeb(id);
			if (!teb) {
				continue;
			}

			ULONGLONG slots[k_tls_slot_count / 8] = { 0 };
			if (process.Read(slots, reinterpret_cast<PBYTE>(teb) + k_teb_tls_slots, sizeof(slots)) != ERROR_SUCCESS) {
				continue;
			}

			// занятость берём и из потоков: битовая карта могла не прочитаться
			used |= slots[0];
			tebs.push_back(teb);
		}

		if (tebs.empty()) {
			console << "  tls: no readable teb";
			return TRUE;
		}

		DWORD index = k_tls_slot_count;
		for (DWORD i = 0; i < k_tls_slot_count; ++i) {
			if (!(used & (1ULL << i))) {
				index = i;
				break;
			}
		}

		if (index == k_tls_slot_count) {
			console << "  tls: all " + std::to_string(k_tls_slot_count) + " slots busy";
			return TRUE;
		}

		if (process.Write(reinterpret_cast<PVOID>(dir->AddressOfIndex), &index, sizeof(index)) != ERROR_SUCCESS) {
			console << "  tls: index write failed";
			return TRUE;
		}

		MarkTlsSlotUsed(process, peb, index);

		DWORD blocks = 0;
		for (auto teb : tebs) {
			auto block = reinterpret_cast<PBYTE>(process.Alloc(blockSize, PAGE_READWRITE));
			if (!block) {
				continue;
			}

			if (size && templateRaw) {
				process.Write(block, templateRaw, size);
			}

			if (process.Write(reinterpret_cast<PBYTE>(teb) + k_teb_tls_slots + index * sizeof(PVOID), &block, sizeof(block)) != ERROR_SUCCESS) {
				process.Free(block);
				continue;
			}

			++blocks;
		}

		console << "  tls: slot " + std::to_string(index) + ", blocks " + std::to_string(blocks) + "/" + std::to_string(tebs.size());
		return TRUE;
	}

	// ???????? ?????????????????? ???????????? ?????????????? ??????????????, ?????? ???????? ???? ?????????????? ASLR-??????????????,
	// ?????????? ?????????? ?????? ???????????????? ???? ?????????????? dll, ?? ???? ???? ?????????? ?????????? ?????????????????? ????????????????????????
	PBYTE FindFreeRegion(HANDLE target, SIZE_T needed, int &scanned) {
		scanned = 0;
		if (!target) {
			return NULL;
		}

		SYSTEM_INFO si = { 0 };
		GetSystemInfo(&si);

		// стартовая точка: первая, по которой VirtualQueryEx вообще отвечает.
		// иначе один неудачный запрос у самого верха адресного пространства
		// ронял весь поиск (в логе это выглядело как "scanned 0 regions")
		static const ULONGLONG starts[] = { 0x7FFF00000000ULL, 0x7FF000000000ULL, 0x700000000000ULL, 0x100000000ULL };
		PBYTE address = NULL;
		for (auto candidate : starts) {
			MEMORY_BASIC_INFORMATION probe = { 0 };
			if (VirtualQueryEx(target, reinterpret_cast<PBYTE>(candidate), &probe, sizeof(probe))) {
				address = reinterpret_cast<PBYTE>(candidate);
				break;
			}
		}

		if (!address) {
			return NULL;
		}

		while (address > reinterpret_cast<PBYTE>(si.lpMinimumApplicationAddress)) {
			MEMORY_BASIC_INFORMATION info = { 0 };
			if (!VirtualQueryEx(target, address, &info, sizeof(info))) {
				break;
			}

			++scanned;

			if (info.State == MEM_FREE && info.RegionSize >= needed) {
				// ???????????? ???????????? ?????????????????????? ???? 64 ???? ?? ??????????????????, ?????? ???????????? ??????????????
				PBYTE aligned = reinterpret_cast<PBYTE>((reinterpret_cast<uintptr_t>(info.BaseAddress) + 0xFFFF) & ~0xFFFFULL);
				size_t available = reinterpret_cast<PBYTE>(info.BaseAddress) + info.RegionSize - aligned;
				if (available >= needed) {
					return aligned;
				}
			}

			// ???????????? ?? ???????????? ????????; ???????? ???????????? ?????????????????? ???? ?????????????? ?????????????? - ???????? ???? ???????????????? ????????
			PBYTE previous = reinterpret_cast<PBYTE>(info.BaseAddress);
			if (previous >= address) {
				previous = address - 0x1000;
			}
			else {
				previous = reinterpret_cast<PBYTE>(info.BaseAddress) - 0x1000;
			}

			if (previous >= address) {
				break;
			}

			address = previous;
		}

		return NULL;
	}

	// Подгоняем заголовок модуля-хозяина под новый размер, иначе VirtualQuery и
	// всё, что читает SizeOfImage из шапки, видит старый диапазон и region за
	// границей образа выглядит чужим.
	VOID PatchHostHeaders(Comm::Process &process, PBYTE moduleBase, DWORD oldSize, DWORD added) {
		IMAGE_DOS_HEADER dos = { 0 };
		if (process.Read(&dos, moduleBase, sizeof(dos)) != ERROR_SUCCESS || dos.e_magic != IMAGE_DOS_SIGNATURE) {
			return;
		}

		IMAGE_NT_HEADERS nt = { 0 };
		if (process.Read(&nt, moduleBase + dos.e_lfanew, sizeof(nt)) != ERROR_SUCCESS || nt.Signature != IMAGE_NT_SIGNATURE) {
			return;
		}

		const DWORD newSize = oldSize + added;
		if (process.Write(moduleBase + dos.e_lfanew + offsetof(IMAGE_NT_HEADERS, OptionalHeader) + offsetof(IMAGE_OPTIONAL_HEADER, SizeOfImage),
			const_cast<DWORD*>(&newSize), sizeof(newSize)) == ERROR_SUCCESS) {
			console << "  host header: SizeOfImage -> 0x" + hex(newSize);
		}

		// заголовков хватает не всегда, добавляем секцию только если есть место
		const DWORD headerRoom = nt.OptionalHeader.SizeOfHeaders;
		const DWORD sectionTableEnd = dos.e_lfanew + sizeof(DWORD) + sizeof(IMAGE_FILE_HEADER) + nt.FileHeader.SizeOfOptionalHeader +
			(nt.FileHeader.NumberOfSections + 1) * sizeof(IMAGE_SECTION_HEADER);
		if (sectionTableEnd > headerRoom) {
			console << "  host header: no room for a section";
			return;
		}

		IMAGE_SECTION_HEADER added_section = { 0 };
		memcpy(added_section.Name, ".text", 5);
		added_section.Misc.VirtualSize = added;
		added_section.VirtualAddress = oldSize;
		added_section.SizeOfRawData = added;
		added_section.Characteristics = IMAGE_SCN_CNT_CODE | IMAGE_SCN_MEM_EXECUTE | IMAGE_SCN_MEM_READ | IMAGE_SCN_MEM_WRITE;

		if (process.Write(moduleBase + sectionTableEnd - sizeof(IMAGE_SECTION_HEADER), &added_section, sizeof(added_section)) != ERROR_SUCCESS) {
			return;
		}

		WORD sections = static_cast<WORD>(nt.FileHeader.NumberOfSections + 1);
		process.Write(moduleBase + dos.e_lfanew + offsetof(IMAGE_NT_HEADERS, FileHeader) + offsetof(IMAGE_FILE_HEADER, NumberOfSections),
			&sections, sizeof(sections));
		console << "  host header: section added, total " + std::to_string(sections);
	}

	PBYTE ExtendModule(Comm::Process &process, HANDLE target, PIMAGE_NT_HEADERS nt) {
		struct candidate_t { const wchar_t* name; const char* tag; };

		// ???? ?????????? ?????????????? ?????????????? ??????????; ?????????????? = ??????????????????
		static const candidate_t candidates[] = {
			{ L"d3d11.dll",  "d3d11.dll"  },
			{ L"dxgi.dll",   "dxgi.dll"   },
			{ L"d3d9.dll",   "d3d9.dll"   },
			{ L"dxcore.dll", "dxcore.dll" },
			{ L"win32u.dll", "win32u.dll" },
			{ L"user32.dll", "user32.dll" },
			{ L"winmm.dll",  "winmm.dll"  },
			{ L"ole32.dll",  "ole32.dll"  },
			{ L"ws2_32.dll", "ws2_32.dll" },
			{ L"bcrypt.dll", "bcrypt.dll" },
			{ L"crypt32.dll","crypt32.dll"},
			{ L"libcef.dll", "libcef.dll" },
			{ L"dbgcore.dll","dbgcore.dll"},
			{ L"dbghelp.dll","dbghelp.dll"},
		};
		static int next = 0;
		static int passes = 0;

		// ?????????????????????? ???????????????? ???????????? ???? ???????????? ????????????????, ?????????? ?????????????? ????????????????
		const bool verbose = passes++ < 3;

		const DWORD needed = nt->OptionalHeader.SizeOfImage;

		// ???????????????? ???????????? ?? ?????????????? ?????????????????? ?????????????????????? ?????????? ???? ??????:
		// ???????????????? ?????????? ?????????????????????? MEM_FREE ???? ?????????? ???????????? ???? ???????? ??????????
		const candidate_t *best = nullptr;
		PBYTE bestBase = NULL;
		DWORD bestSize = 0;
		SIZE_T bestGap = 0;

		for (int tried = 0; tried < _countof(candidates); ++tried) {
			const candidate_t &candidate = candidates[next];
			next = (next + 1) % _countof(candidates);

			PBYTE moduleBase = NULL;
			DWORD moduleSize = 0;
			auto status = process.Module(candidate.name, &moduleBase, &moduleSize);
			if (status != ERROR_SUCCESS || !moduleBase) {
				if (verbose) console << "  " + std::string(candidate.tag) + ": not loaded (0x" + status_hex(status) + ")";
				continue;
			}

			SIZE_T gap = needed;
			if (target) {
				MEMORY_BASIC_INFORMATION info = { 0 };
				auto start = moduleBase + moduleSize;
				if (VirtualQueryEx(target, start, &info, sizeof(info)) &&
					info.State == MEM_FREE && info.BaseAddress == start) {
					gap = info.RegionSize;
				}
				else {
					gap = 0;
				}
			}

			if (gap < needed) {
				if (verbose) console << "  " + std::string(candidate.tag) + ": no room (" + hex(gap) + " < " + hex(needed) + ")";
				continue;
			}

			if (gap > bestGap) {
				best = &candidate;
				bestBase = moduleBase;
				bestSize = moduleSize;
				bestGap = gap;
			}
		}

		if (!best) {
			int scanned = 0;
			PBYTE anywhere = FindFreeRegion(target, needed, scanned);
			if (!anywhere) {
				// последний шанс: обычное ZwAllocateVirtualMemory. регион не будет
				// записью в таблицах (заметнее для сканера), зато образ всё равно
				// ляжет и чит поедет; защита сразу RWX, иначе вызов кода упадёт
				auto raw = reinterpret_cast<PBYTE>(process.Alloc(needed, PAGE_EXECUTE_READWRITE));
				if (!raw) {
					console << "  no free region of " + hex(needed) + " bytes (scanned " + std::to_string(scanned) + " regions)";
					return NULL;
				}

				console << "  alloc fallback 0x" + hex(reinterpret_cast<uintptr_t>(raw)) + " (scanned " + std::to_string(scanned) + " regions)";
				return raw;
			}

			console << "  no room after modules, using free region 0x" + hex(reinterpret_cast<uintptr_t>(anywhere));
			auto status = process.ExtendAt(anywhere, needed);
			if (status != ERROR_SUCCESS) {
				console << "  extend at free region failed (0x" + status_hex(status) + "), scanned " + std::to_string(scanned);
				return NULL;
			}

			return anywhere;
		}

		console << "  extend after " + std::string(best->tag) + " (gap " + hex(bestGap) + " >= " + hex(needed) + ")";
		auto status = process.Extend(best->name, needed);
		if (status != ERROR_SUCCESS) {
			console << "  extend failed (0x" + status_hex(status) + ")";
			return NULL;
		}

		PatchHostHeaders(process, bestBase, bestSize, needed);

		return bestBase + bestSize;
	}

	bool ExtendMap(Comm::Process &process, PBYTE base, PBYTE &mapped_entry, PBYTE &mapped_base) {
		auto dos = reinterpret_cast<PIMAGE_DOS_HEADER>(base);
		// ?????????????? ???????????????? ?????? ????????????????????, ?????????????? ???? ?????????????????? ???????????????? ?????? ?????? ????????
		if (dos->e_magic != IMAGE_DOS_SIGNATURE && dos->e_magic != 0) {
			return false;
		}

		auto nt = reinterpret_cast<PIMAGE_NT_HEADERS>(base + dos->e_lfanew);
		if (nt->Signature != IMAGE_NT_SIGNATURE && nt->Signature != 0) {
			return false;
		}

		nt->Signature = dos->e_magic = 0;

		console << "  image: " + hex(nt->OptionalHeader.SizeOfImage) + " bytes, sections " + std::to_string(nt->FileHeader.NumberOfSections);

		HANDLE target = OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ | PROCESS_VM_OPERATION | PROCESS_VM_WRITE,
			FALSE, process.Id());
		if (!target) {
			target = OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ, FALSE, process.Id());
		}

		// ???????? ???????????? ???? ????????????????????; ???????????? ??? ???? ?????????????? ?????????????????????? ??????????,
		// ?????????? ???????????? ???????? ???????????????????? ???????????????? ?????????? ??????????
		auto mapped = ExtendModule(process, target, nt);
		if (!mapped) {
			if (target) CloseHandle(target);
			return false;
		}

		console << "  base: 0x" + hex(reinterpret_cast<uintptr_t>(mapped));

		// порядок как у загрузчика: сначала релокации, потом импорты. Наоборот
		// нельзя - релокации добавляют дельту ко всем DIR64, включая уже
		// записанные абсолютные адреса импортов, и каждый вызов уезжает в мусор
		ResolveRelocations(base, nt, mapped);

		if (!ResolveImports(process, base, nt)) {
			if (target) CloseHandle(target);
			return false;
		}

		console << "  imports resolved";

		if (!MapHeaders(process, base, nt, mapped)) {
			console << "  header write failed";
			if (target) CloseHandle(target);
			return false;
		}

		console << "  headers written: " + hex(nt->OptionalHeader.SizeOfHeaders) + " bytes";

		if (!MapSections(process, base, nt, mapped)) {
			console << "  section write failed";
			if (target) CloseHandle(target);
			return false;
		}

		console << "  sections mapped";

		InitTls(process, target, base, nt, mapped);

		if (target) {
			FlushInstructionCache(target, mapped, nt->OptionalHeader.SizeOfImage);
			CloseHandle(target);
		}

		mapped_entry = mapped + nt->OptionalHeader.AddressOfEntryPoint;
		mapped_base = mapped;

		return true;
	}
}
