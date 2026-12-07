#ifndef XUI_XGE_FEATURES_H
#define XUI_XGE_FEATURES_H

#include "xui.h"

int xuiInternalCreateXgeContext(xui_proxy proxy,xui_context* output);
int xuiInternalXgeZstdDecompress(xui_proxy proxy,void* output,int capacity,
    const void* input,int size,int* outputSize);

#endif
