#include <aegisub/core_c_api.h>
#include <stdio.h>

int main(void) {
	unsigned version = aegisub_core_abi_version();
	printf("Core ABI %u (header %u)\n", version, (unsigned)AEGISUB_CORE_ABI_VERSION);
	return version != AEGISUB_CORE_ABI_VERSION;
}
