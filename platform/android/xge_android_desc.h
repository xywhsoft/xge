#ifndef XGE_ANDROID_DESC_H
#define XGE_ANDROID_DESC_H

#include "../../extlibs/sokol/sokol_app.h"

extern sapp_desc __xgeMakeSokolDesc(void);

/* Both Android entry points advertise GLES 3.0. Sokol's implicit 3.1
 * request fails on EGL implementations limited to GLES 3.0. */
static inline sapp_desc __xgeMakeAndroidSokolDesc(void)
{
	sapp_desc desc = __xgeMakeSokolDesc();
	desc.gl.major_version = 3;
	desc.gl.minor_version = 0;
	return desc;
}

#endif
