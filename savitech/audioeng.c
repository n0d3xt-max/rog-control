#include <windows.h>
#include <stdio.h>
#include <stdlib.h>

HRESULT WINAPI AERT_Allocate(size_t size, void **pMemory) {
    if (!pMemory) return E_POINTER;
    void *ptr = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, size);
    if (!ptr) return E_OUTOFMEMORY;
    *pMemory = ptr;
    return S_OK;
}

HRESULT WINAPI AERT_Free(void *pMemory) {
    if (pMemory) {
        HeapFree(GetProcessHeap(), 0, pMemory);
    }
    return S_OK;
}

BOOL WINAPI DllMain(HINSTANCE hinst, DWORD reason, LPVOID reserved) {
    (void)hinst; (void)reason; (void)reserved;
    return TRUE;
}
