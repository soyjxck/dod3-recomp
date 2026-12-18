/* A dxgi.dll that is not Windows': DllMain only. test_dxgi_pin loads a copy
 * of it under the name dxgi.dll and checks that a Vulkan run would refuse it.
 */
#include <windows.h>

BOOL WINAPI DllMain(HINSTANCE module, DWORD reason, LPVOID reserved)
{
    (void)module;
    (void)reason;
    (void)reserved;
    return TRUE;
}
