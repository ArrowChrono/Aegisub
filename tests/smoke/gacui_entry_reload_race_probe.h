#pragma once

#include "ui/gacui/external_file_changes.h"
#include "ui/gacui/secondary_subtitle_loader.h"
#include "ui/gacui/workspace_window.h"

#include <libaegisub/cajun/elements.h>
#include <libaegisub/dispatch.h>

#include <windows.h>

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>

namespace aegisub::gacui::smoke {

// Hold actual dispatch deliveries, not fabricated loading flags. Workers finish
// normally; only UI publication is deferred, so cancellation never waits on us.
class EntryReloadRaceProbe {
	using Post = std::function<void(agi::dispatch::Thunk)>;
	enum class Arm { None,
					 Restore,
					 Advanced };
	enum class Held { None,
					  Restore,
					  Advanced };
	std::thread::id const ui_thread = std::this_thread::get_id();
	WorkspaceWindow *workspace = nullptr;
	Arm armed = Arm::None;
	Held held_kind = Held::None;
	agi::dispatch::Thunk held;
	Post held_post;
	std::uint64_t command_sequence = 0, holds = 0, releases = 0, scan_completions = 0;
	std::uint64_t held_generation = 0, held_intent = 0;
	Held last_scan_held = Held::None;
	DWORD held_post_thread = 0, last_scan_post_thread = 0;

	void RequireUi() const {
		if (std::this_thread::get_id() != ui_thread)
			throw std::logic_error("Reload-race state must be observed on its owning UI thread");
	}
	static std::string Name(Held value) {
		switch (value) {
			case Held::None: return "none";
			case Held::Restore: return "restore";
			case Held::Advanced: return "advanced";
		}
		throw std::logic_error("Unknown reload-race delivery phase");
	}
	void Hold(Post const& post, agi::dispatch::Thunk task, Held kind, DWORD thread) {
		if (held || held_kind != Held::None || !task)
			throw std::logic_error("Reload-race delivery ownership is inconsistent");
		held = std::move(task);
		held_post = post;
		held_kind = kind;
		held_post_thread = thread;
		held_generation = workspace->timeline_document_generation;
		held_intent = workspace->secondary_intent;
		++holds;
	}
	bool HoldRestore(Post const& post, agi::dispatch::Thunk& task, DWORD thread) {
		RequireUi();
		if (!workspace || armed != Arm::Restore || held)
			return false;
		if (!workspace->secondary_restore || !workspace->timeline_queued || !workspace->SecondaryInputReady())
			return false;
		Hold(post, std::move(task), Held::Restore, thread);
		return true;
	}
	void Deliver(Post const& post, agi::dispatch::Thunk task, std::thread::id origin, DWORD thread) {
		RequireUi();
		if (workspace && armed == Arm::Advanced && !held && workspace->secondary_loader->IsLoading() &&
			origin == workspace->secondary_loader->worker.get_id()) {
			Hold(post, std::move(task), Held::Advanced, thread);
			return;
		}
		bool const scan = workspace && workspace->external_file_changes &&
						  origin == workspace->external_file_changes->worker.get_id();
		task();
		if (scan && workspace) {
			++scan_completions;
			last_scan_held = held_kind;
			last_scan_post_thread = thread;
		}
	}

	public:
	void Bind(WorkspaceWindow& owner) {
		RequireUi();
		if (workspace)
			throw std::logic_error("Reload-race probe already has a workspace");
		workspace = &owner;
	}
	void Unbind() noexcept {
		workspace = nullptr;
		held = {};
		held_post = {};
		held_kind = Held::None;
		armed = Arm::None;
	}
	static void Queue(std::shared_ptr<EntryReloadRaceProbe> self, Post const& post, agi::dispatch::Thunk task) {
		auto const origin = std::this_thread::get_id();
		auto const thread = GetCurrentThreadId();
		if (origin == self->ui_thread && self->HoldRestore(post, task, thread))
			return;
		post([self = std::move(self), post, task = std::move(task), origin, thread]() mutable {
			self->Deliver(post, std::move(task), origin, thread);
		});
	}
	void ProcessCommand(std::filesystem::path const& directory) {
		RequireUi();
		auto const path = directory / "reload-race.command";
		if (!std::filesystem::exists(path))
			return;
		if (!workspace || std::filesystem::file_size(path) > 128)
			throw std::runtime_error("Invalid reload-race command owner or size");
		std::ifstream input(path);
		std::uint64_t sequence = 0;
		std::string action, extra;
		if (!(input >> sequence >> action) || input >> extra || input.bad() || sequence != command_sequence + 1)
			throw std::runtime_error("Reload-race command requires its exact next sequence and action");
		input.close();
		if (action == "arm-restore") {
			if (armed != Arm::None || held || holds || releases)
				throw std::logic_error("Reload-race restore may only be armed once");
			armed = Arm::Restore;
		}
		else if (action == "release") {
			if (!held || held_kind == Held::None || !held_post)
				throw std::logic_error("Reload-race release has no owned pending delivery");
			armed = held_kind == Held::Restore ? Arm::Advanced : Arm::None;
			held_kind = Held::None;
			auto deliver = std::move(held_post);
			auto task = std::move(held);
			++releases;
			deliver(std::move(task));
		}
		else {
			throw std::runtime_error("Unknown reload-race command action");
		}
		command_sequence = sequence;
		if (!std::filesystem::remove(path))
			throw std::runtime_error("Could not consume the reload-race command");
	}
	[[nodiscard]] json::Object Observe() const {
		RequireUi();
		if (!workspace || !workspace->external_file_changes || !workspace->external_file_changes->ready)
			throw std::logic_error("Reload-race observation has no live readiness owner");
		json::Object result;
		result["command_sequence"] = static_cast<json::Integer>(command_sequence);
		result["holds"] = static_cast<json::Integer>(holds);
		result["releases"] = static_cast<json::Integer>(releases);
		result["held"] = Name(held_kind);
		result["held_post_thread"] = static_cast<json::Integer>(held_post_thread);
		result["held_generation"] = static_cast<json::Integer>(held_generation);
		result["held_intent"] = static_cast<json::Integer>(held_intent);
		result["scan_completions"] = static_cast<json::Integer>(scan_completions);
		result["last_scan_held"] = Name(last_scan_held);
		result["last_scan_post_thread"] = static_cast<json::Integer>(last_scan_post_thread);
		result["scan_current_changed"] = workspace->external_file_changes->ScanMatchesChangedFile();
		result["secondary_restore"] = workspace->secondary_restore.has_value();
		result["secondary_loading"] = workspace->secondary_loader->IsLoading();
		result["primary_reader_loading"] = workspace->subtitle_loader.IsLoading();
		result["editor_ready"] = workspace->editor->ReadyForExternalFilePrompt();
		result["external_ready"] = workspace->external_file_changes->ready();
		result["associated_complete"] = workspace->IsAssociatedMediaComplete();
		result["owner_enabled"] = workspace->window.GetEnabled();
		result["document_generation"] = static_cast<json::Integer>(workspace->timeline_document_generation);
		result["secondary_intent"] = static_cast<json::Integer>(workspace->secondary_intent);
		result["timeline_pending"] = workspace->timeline_pending;
		result["timeline_loading"] = workspace->timeline_loading;
		result["timeline_queued"] = workspace->timeline_queued;
		return result;
	}
};

}
