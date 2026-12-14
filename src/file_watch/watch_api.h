#pragma once
#include <stdint.h>

#ifdef _WIN32
#define AGI_WATCH_CALL __cdecl
#else
#define AGI_WATCH_CALL
#endif

// Private ABI v1. All input spans and callback buffers are borrowed only for
// the call. Zero means success, 1 invalid argument, 2 ABI mismatch, 3 failure.
struct WatchInput {
	char const *data;
	uint32_t length, kind; // 0 file, 1 directory, 2 explicitly scoped tree
};
struct WatchOutput {
	uint64_t id, revision;
	uint32_t dirty, unavailable, offset, length;
};
using WatchCallback = void(AGI_WATCH_CALL *)(void *, WatchOutput const *, uint32_t, char const *);
struct WatchApi {
	uint32_t size = sizeof(WatchApi), version = 0, input_size = sizeof(WatchInput), output_size = sizeof(WatchOutput);
	int32_t(AGI_WATCH_CALL *create)(WatchCallback, void *, void **);
	int32_t(AGI_WATCH_CALL *set)(void *, uint64_t, uint64_t, WatchInput const *, uint32_t, uint32_t, uint32_t *);
	int32_t(AGI_WATCH_CALL *cancel)(void *, uint64_t);
	int32_t(AGI_WATCH_CALL *close)(void *);
};
using GetWatchApi = int32_t(AGI_WATCH_CALL *)(uint32_t, WatchApi *);
