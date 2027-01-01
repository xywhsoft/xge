/* Run against the Android static engine without creating a window. */
#include "xge.h"
#include <string.h>

int main(void)
{
	xge_graphics_backend_t backend = xgeGraphicsBackendDefault();
	xge_gpu_caps_t caps;
	if (backend.iType != XGE_GPU_BACKEND_GLES30 || !backend.sName || strcmp(backend.sName, "gles30")) return 1;
	if (xgeGpuCapsGet(&caps) != XGE_OK || caps.iBackend != backend.iType) return 2;
	if (caps.iMajorVersion != 3 || caps.iMinorVersion != 0) return 3;
	return 0;
}
