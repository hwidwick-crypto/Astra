#pragma once
#include <Windows.h>
#include <string>

#include "intel_driver.hpp"

namespace service
{
	extern NTSTATUS last_status;
	bool RegisterAndStart(const std::wstring& driver_path);
	bool StopAndRemove(const std::wstring& driver_name);
};