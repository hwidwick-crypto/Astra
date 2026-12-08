#include <windows.h>
#include "log.h"
#include "overlay.h"

// Exported for diagnostics: lets a test host run the overlay init outside
// DllMain (where the loader lock is not held).
extern "C" __declspec(dllexport) int AstraMainStart() {
    const bool hooked = overlay::Start();
    module_log::Line("AstraMainStart: overlay %s", hooked ? "ok" : "failed");
    return hooked ? 1 : 0;
}

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID reserved) {
    UNREFERENCED_PARAMETER(reserved);
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(module);
        module_log::Init();
        module_log::Line("DLL_PROCESS_ATTACH (module %p)", module);

        // The image is manually mapped: it is not registered in the loader's
        // module list, so a thread created here would not get TLS for our
        // static CRT. Everything runs on the hijacked game thread instead.
        const bool hooked = overlay::Start();
        module_log::Line("overlay start %s", hooked ? "ok" : "failed");
    }
    return TRUE;
}