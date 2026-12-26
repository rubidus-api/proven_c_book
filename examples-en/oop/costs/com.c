// COM: sizes of the tables. Compiled for Windows only to read the constants --- never run.
#define COBJMACROS
#include <windows.h>
#include <objidl.h>

const int com_head = sizeof(IUnknown);
const int com_iunknown_table = sizeof(IUnknownVtbl);
const int com_istream_table = sizeof(IStreamVtbl);
