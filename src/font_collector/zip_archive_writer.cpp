#include "zip_archive_writer.h"

#include <libaegisub/fs.h>
#include <libaegisub/fs_native.h>
#include <libaegisub/native_library.h>
#include <libaegisub/scope_exit.h>

#include <cstdint>
#include <cstdio>
#include <stdexcept>
#include <utility>

namespace {
// Private 64-bit C ABI, matching ZipExports in Aegisub.Runtime. All buffers
// are borrowed for one call. Both terminal operations consume the handle.
struct ZipApi {
	uint32_t size = sizeof(ZipApi), version = 0;
	int32_t (*open)(char const *, uint32_t, void **, uint32_t *);
	int32_t (*add_file)(void *, char const *, uint32_t, char const *, uint32_t);
	int32_t (*add_memory)(void *, char const *, uint32_t, char const *, uint64_t);
	int32_t (*finish)(void *);
	int32_t (*abort)(void *);
};

#ifdef AEGISUB_STATIC_RUNTIME
extern "C" int32_t aegisub_zip_get_api(uint32_t, ZipApi *);
#endif

ZipApi LoadZipApi() {
#ifdef AEGISUB_STATIC_RUNTIME
	auto get = aegisub_zip_get_api;
#else
	auto library = agi::native::Library::Load("Aegisub.Runtime");
	// NativeAOT modules cannot be unloaded, even after failed negotiation.
	auto pin = agi::make_scope_exit([&] { library.ReleaseHandle(); });
	auto get = library.ResolveSymbol<int32_t (*)(uint32_t, ZipApi *)>("aegisub_zip_get_api");
#endif
	ZipApi api{};
	if (get(1, &api) || api.size != sizeof(api) || api.version != 1 || !api.open || !api.add_file || !api.add_memory || !api.finish || !api.abort)
		throw std::runtime_error("Incompatible Aegisub.Runtime ZIP API");
	return api;
}

uint32_t Length(std::string const& text) {
	if (text.size() > UINT32_MAX) throw std::length_error("ZIP path too long");
	return static_cast<uint32_t>(text.size());
}

void Check(int32_t error, char const *operation) {
	if (error == 0) return;
	// The low byte identifies the first failure. Higher bits preserve cleanup errors.
	static constexpr char const *stages[] = {"unknown", "invalid input", "ABI", "handle", "create", "initialize",
											 "open source", "open entry", "transfer", "close entry", "close source",
											 "finalize", "flush", "close output", "runtime"};
	auto code = static_cast<unsigned>(error) & 0xffu;
	auto stage = code < std::size(stages) ? stages[code] : "unknown";
	throw std::runtime_error(std::string("ZIP ") + operation + " failed at " + stage + " (" + std::to_string(error) + ")");
}

class ZipWriter final : public FontCollectionArchiveWriter {
	ZipApi const& api;
	agi::fs::path destination;
	agi::fs::path stage;
	std::stop_token cancel;
	void *handle = nullptr;
	uint32_t created = 0;
	int32_t write_error = 0;

	public:
	ZipWriter(ZipApi const& api, agi::fs::path const& destination, std::stop_token cancel)
		: api(api), destination(destination), stage(destination.parent_path() / agi::fs::UniquePath(".aegisub-zip-%%%%%%%%%%%%%%%%.tmp")), cancel(std::move(cancel)) {}
	ZipWriter(ZipWriter const&) = delete;
	ZipWriter& operator=(ZipWriter const&) = delete;
	// Open only after construction. A failed open can still own an exclusive stage.
	void Open() {
#ifdef _WIN32
		// The random staging name can exceed MAX_PATH even for a short destination.
		std::error_code error;
		stage = agi::fs::detail::NativePath(stage, error);
		if (error) throw std::system_error(error);
#endif
		auto path = agi::fs::PathToString(stage);
		Check(api.open(path.data(), Length(path), &handle, &created), "open");
		if (!created || !handle) throw std::runtime_error("Invalid ZIP handle");
	}
	~ZipWriter() override {
		if (handle) {
			auto error = api.abort(std::exchange(handle, nullptr));
			// Abort repeats the write error unless closing the archive added a failure.
			if (error != 0 && error != write_error) {
				std::fprintf(stderr, "ZIP cleanup failed (%d)\n", error);
			}
		}
		if (created) {
			std::error_code ec;
			std::filesystem::remove(stage, ec);
			if (ec) std::fprintf(stderr, "ZIP stage cleanup failed (%d)\n", ec.value());
		}
	}
	[[nodiscard]] bool IsOk() const override { return handle && !cancel.stop_requested(); }
	bool AddFile(agi::fs::path const& source, agi::fs::path const& name) override {
		if (!IsOk()) return false;
		auto entry = agi::fs::PathToString(name);
		auto path = agi::fs::PathToString(source);
		write_error = api.add_file(handle, entry.data(), Length(entry), path.data(), Length(path));
		Check(write_error, "add file");
		return true;
	}
	bool AddMemory(agi::fs::path const& name, std::span<char const> data) override {
		if (!IsOk()) return false;
		auto entry = agi::fs::PathToString(name);
		write_error = api.add_memory(handle, entry.data(), Length(entry), data.data(), data.size());
		Check(write_error, "add memory");
		return true;
	}
	bool Finish() override {
		if (!IsOk()) return false;
		Check(api.finish(std::exchange(handle, nullptr)), "finish");
		if (cancel.stop_requested()) return false;
		agi::fs::Rename(stage, destination);
		created = 0;
		return true;
	}
};
}

std::unique_ptr<FontCollectionArchiveWriter> OpenFontArchive(agi::fs::path const& destination, std::stop_token cancel) {
	static auto const api = LoadZipApi();
	auto writer = std::make_unique<ZipWriter>(api, destination, std::move(cancel));
	writer->Open();
	return writer;
}
