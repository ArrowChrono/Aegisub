#include "periodic_autosave.h"
#include "translation_service.h"

#include "ass_file.h"
#include "ass_io_core.h"
#include "options.h"
#include "project_save_references.h"
#include "subtitle_document.h"
#include "ui_timer.h"

#include <libaegisub/dispatch.h>
#include <libaegisub/exception.h>
#include <libaegisub/fs.h>
#include <libaegisub/format.h>
#include <libaegisub/path.h>
#include <libaegisub/util.h>
#include <libaegisub/vfr.h>

#include <filesystem>
#include <limits>
#include <utility>

namespace aegisub::gacui {
struct PeriodicAutosave::State {
	SubtitleDocument& document;
	std::function<void(std::string const&)> status;
	presentation::Revision last_saved;
	bool busy = false;
};

PeriodicAutosave::PeriodicAutosave(SubtitleDocument& document, std::shared_ptr<UiTimerHost> timers,
								   std::function<void(std::string const&)> status)
	: state(std::make_shared<State>(State{.document = document, .status = std::move(status), .last_saved = document.IsModified() ? 0 : document.CommittedRevision()})) {
	if (!timers)
		timers = GetUiTimerHost();
	if (timers)
		timer = timers->CreateTimer([this] { Tick(); });
	if (config::opt)
		for (auto const *key : {"App/Auto/Save", "App/Auto/Save Every Seconds", "Path/Auto/Save"})
			connections.emplace_back(OPT_SUB(key, [this](auto const&) { ResetTimer(); }));
	ResetTimer();
}

PeriodicAutosave::~PeriodicAutosave() {
	if (timer)
		timer->Stop();
	connections.clear();
	state.reset();
	if (worker.joinable())
		worker.join();
}

void PeriodicAutosave::ResetTimer() {
	if (!timer)
		return;
	timer->Stop();
	if (!config::opt)
		return;
	try {
		auto const seconds = OPT_GET("App/Auto/Save Every Seconds")->GetInt();
		if (OPT_GET("App/Auto/Save")->GetBool() && seconds > 0 && seconds <= std::numeric_limits<int>::max() / 1000)
			timer->StartRepeating(static_cast<int>(seconds * 1000));
	}
	catch (agi::Exception const& error) {
		if (state->status)
			state->status(agi::format(_("Invalid autosave configuration: %s").c_str(), error.GetMessage()));
	}
}

void PeriodicAutosave::Tick() {
	auto& document = state->document;
	if (state->busy || !document.HasDocument())
		return;
	auto const revision = document.CommittedRevision();
	if (!document.IsModified())
		return;
	if (revision == state->last_saved)
		return;
	auto const source = document.Path();
	try {
		auto const script_directory = source.empty() ? std::filesystem::current_path() : std::filesystem::absolute(source).parent_path();
		auto paths = config::path ? *config::path : agi::Path();
		paths.SetToken("?script", script_directory);
		auto directory = paths.Decode(OPT_GET("Path/Auto/Save")->GetString());
		if (directory.empty())
			directory = script_directory;
		directory = std::filesystem::absolute(directory);
		auto name = source.filename();
		if (name.empty())
			name = agi::fs::PathFromString("Untitled");
		auto destination = directory / agi::fs::PathFromString(agi::fs::PathToString(name) + "." + agi::util::strftime("%Y-%m-%d-%H-%M-%S") + ".AUTOSAVE.ass");
		auto snapshot = document.CreateSaveSnapshot();
		state->busy = true;
		worker = std::jthread([snapshot = std::move(snapshot), destination = std::move(destination), paths = std::move(paths), source, revision, weak = std::weak_ptr<State>(state)] {
			bool success = false;
			std::string message;
			try {
				aegisub::RelocateProjectReferences(snapshot->Properties, paths, destination.parent_path());
				agi::fs::CreateDirectory(destination.parent_path());
				AssWriteOptions options;
				options.write_project_garbage = true;
				options.write_ui_state = true;
				options.write_extradata = true;
				WriteAssFileForCore(snapshot.get(), destination, agi::vfr::Framerate(), "UTF-8", options);
				success = true;
				message = agi::format(_("File backup saved as \"%s\".").c_str(), agi::fs::PathToString(destination));
			}
			catch (agi::Exception const& error) {
				message = agi::format(_("Exception when attempting to autosave file: %s").c_str(), error.GetMessage());
			}
			catch (std::exception const& error) {
				message = agi::format(_("Exception when attempting to autosave file: %s").c_str(), error.what());
			}
			catch (...) {
				message = _("Unhandled exception when attempting to autosave file.");
			}
			if (!success)
				message += agi::format(_(" Destination: \"%s\".").c_str(), agi::fs::PathToString(destination));
			agi::dispatch::Main().Async([weak, source, revision, success, message = std::move(message)] {
				if (auto owner = weak.lock()) {
					owner->busy = false;
					if (success)
						owner->last_saved = revision;
					if (owner->status && owner->document.CommittedRevision() == revision && owner->document.Path() == source)
						owner->status(message);
				}
			});
		});
	}
	catch (agi::Exception const& error) {
		state->busy = false;
		if (state->status)
			state->status(agi::format(_("Exception when attempting to autosave file: %s").c_str(), error.GetMessage()));
	}
	catch (std::exception const& error) {
		state->busy = false;
		if (state->status)
			state->status(agi::format(_("Exception when attempting to autosave file: %s").c_str(), error.what()));
	}
}
}
