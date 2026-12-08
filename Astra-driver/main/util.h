#pragma once
#include <ntifs.h>

#define nt NTSTATUS
#define pvoid PVOID
#define ext_c extern "C"
#define win_1803 17134
#define win_1809 17763
#define win_1903 18362
#define win_1909 18363
#define win_2004 19041
#define win_20H2 19569
#define win_21H1 20180
#define physical_read 0xa91f72c
#define physical_write 0xc19a341
#define virtual_read 0xb9210a3
#define virtual_write 0xa193f81
#define code_security 0xb91ac76
#define code_virtual CTL_CODE(FILE_DEVICE_UNKNOWN, 0xac23f19, METHOD_BUFFERED, FILE_SPECIAL_ACCESS)
#define code_physical CTL_CODE(FILE_DEVICE_UNKNOWN, 0xc3429b2, METHOD_BUFFERED, FILE_SPECIAL_ACCESS)
#define code_image CTL_CODE(FILE_DEVICE_UNKNOWN, 0x91bc7a2, METHOD_BUFFERED, FILE_SPECIAL_ACCESS)
#define this_process IoGetCurrentProcess()
#define ustring UNICODE_STRING

ext_c nt NTAPI MmCopyVirtualMemory(PEPROCESS SourceProcess, PVOID SourceAddress, PEPROCESS TargetProcess, PVOID TargetAddress, SIZE_T BufferSize, KPROCESSOR_MODE PreviousMode, PSIZE_T ReturnSize);
ext_c nt NTAPI IoCreateDriver(PUNICODE_STRING DriverName, PDRIVER_INITIALIZE InitializationFunction);
ext_c pvoid NTAPI PsGetProcessSectionBaseAddress(PEPROCESS Process);




typedef struct t_virtual {
	INT32 security_code;
	INT32 process_id;
	INT32 virtual_mode;
	ULONGLONG address;
	ULONGLONG buffer;
	ULONGLONG size;
} e_virtual, * s_virtual;

typedef struct t_physical {
	INT32 security_code;
	INT32 process_id;
	INT32 physical_mode;
	ULONGLONG address;
	ULONGLONG buffer;
	ULONGLONG size;
} e_physical, * s_physical;

typedef struct t_image {
	INT32 security_code;
	INT32 process_id;
	ULONGLONG* address;
} e_image, * s_image;