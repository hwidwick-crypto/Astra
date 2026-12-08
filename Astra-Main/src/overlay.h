#pragma once
// DXGI Present hook + Dear ImGui overlay for the injected module.
namespace overlay {
// Installs the hook. Returns false when a swapchain could not be created.
bool Start();
void Stop();
} // namespace overlay