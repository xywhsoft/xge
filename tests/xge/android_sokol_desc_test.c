/* Standalone descriptor regression. No GL driver or Android headers needed. */
#include "../../platform/android/xge_android_desc.h"

static void frame(void) {}

sapp_desc __xgeMakeSokolDesc(void)
{
	sapp_desc desc = {0};
	desc.frame_cb = frame;
	desc.sample_count = 4;
	return desc;
}

int main(void)
{
	sapp_desc desc = __xgeMakeAndroidSokolDesc();
	if (desc.gl.major_version != 3 || desc.gl.minor_version != 0) return 1;
	if (desc.frame_cb != frame || desc.sample_count != 4) return 2;
	return 0;
}
