#pragma once
#include <windows.h>
#include <objidl.h>

namespace aldibas {
// Owns a duplicate. The caller retains ownership of the original handle.
HRESULT createHandleStream(HANDLE handle,IStream** result);
// Flushes and closes the duplicated handle before publishing its owner.
HRESULT finishHandleStream(IStream* stream);
}
