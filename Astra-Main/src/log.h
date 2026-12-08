#pragma once
// Small file logger: the module runs inside the game and has no console.
namespace module_log {
void Init();
void Line(const char* format, ...);
} // namespace module_log