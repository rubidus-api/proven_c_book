// COM: 표의 크기. 윈도용으로 컴파일만 하고 상수를 읽는다 --- 돌리지 않는다.
#define COBJMACROS
#include <windows.h>
#include <objidl.h>

const int com_head = sizeof(IUnknown);
const int com_iunknown_table = sizeof(IUnknownVtbl);
const int com_istream_table = sizeof(IStreamVtbl);
