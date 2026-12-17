// The place of Barrier in the command list's function table, from the SDK's C
// declarations, so that no number is typed by hand.
#define COBJMACROS
#include <windows.h>
#include <d3d12.h>
#include <stddef.h>

const size_t kBarrierSlot = offsetof(ID3D12GraphicsCommandList7Vtbl, Barrier) / sizeof(void *);
