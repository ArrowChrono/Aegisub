// Copyright (c) 2014, Thomas Goyne <plorkyeran@aegisub.org>
//
// Permission to use, copy, modify, and distribute this software for any
// purpose with or without fee is hereby granted, provided that the above
// copyright notice and this permission notice appear in all copies.
//
// THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES
// WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF
// MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR
// ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
// WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN
// ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF
// OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.
//
// Aegisub Project http://www.aegisub.org/

#include "include/aegisub/subtitles_provider.h"

#include "ass_dialogue.h"
#include "ass_time_projection.h"
#include "ass_attachment.h"
#include "ass_file.h"
#include "ass_info.h"
#include "ass_style.h"
#include "options.h"
#include "translation_service.h"
#include "provider_catalog_builder.h"
#include "provider_open_policy.h"
#include "subtitles_provider_csri.h"
#include "subtitles_provider_libass.h"

#include <libaegisub/log.h>
#include <libaegisub/string_utils.h>

#include <utility>

namespace {
	constexpr char kSubtitleProviderSelectLogTag[] = "subtitle/provider/select";

	struct factory {
		std::string name;
		std::string subtype;
		std::unique_ptr<SubtitlesProvider> (*create)(std::string const& subtype, SubtitleRenderEnvironment const& env);
		bool (*is_available)() = nullptr;
		std::string (*availability_error)() = nullptr;
		bool hidden = false;
	};

	std::vector<factory> ass_renderer_factories() {
		std::vector<factory> factories;
#ifdef WITH_CSRI
		for (auto const& subtype : csri::List())
			factories.push_back(factory{"CSRI/" + subtype, subtype, csri::Create, nullptr, nullptr, false});
#endif
		factories.push_back(factory{
			"libass",
			"",
			libass::Create,
			libass::IsAvailable,
			libass::GetAvailabilityError,
			false});
		return factories;
	}

	aegisub::provider_catalog::ProviderFactoryDescriptor DescribeProvider(factory const& provider) {
		return { provider.name.c_str(), provider.hidden, provider.is_available, provider.availability_error };
	}

	std::string GetConfiguredSubtitleProvider() {
		return config::GetStringOptionOrDefault("Subtitle/Provider", "libass");
	}
}

std::vector<std::string> SubtitlesProviderFactory::GetClasses() {
	auto available_factories = ass_renderer_factories();
	return aegisub::provider_catalog::VisibleFactoryNames(available_factories, DescribeProvider);
}

aegisub::provider_catalog::ProviderCatalog SubtitlesProviderFactory::GetCatalog(std::string const& preferred_provider) {
	auto available_factories = ass_renderer_factories();
	return aegisub::provider_catalog::BuildCatalog(
		aegisub::provider_catalog::ProviderKind::Subtitles,
		available_factories,
		preferred_provider,
		DescribeProvider);
}

std::unique_ptr<SubtitlesProvider> SubtitlesProviderFactory::GetProvider(SubtitleRenderEnvironment const& env) {
	auto preferred = env.preferred_provider.empty()
		? GetConfiguredSubtitleProvider()
		: env.preferred_provider;
	// A required selection (secondary subtitle previews) accepts only the
	// explicitly chosen registered provider and surfaces its failure instead of
	// silently falling back to another renderer.
	bool const required = env.require_preferred_provider && !preferred.empty();
	auto available_factories = ass_renderer_factories();
	auto sorted = aegisub::provider_catalog::SortFactories(available_factories, preferred, DescribeProvider);
	LOG_I(kSubtitleProviderSelectLogTag) << "Selecting subtitles provider"
										 << (preferred.empty() ? "" : ": preferred=" + preferred)
										 << (required ? " (required, no fallback)" : "");

	std::string error;
	bool required_found = false;
	for (auto factory : sorted) {
		if (required && !aegisub::provider_selection_diagnostics::SameProviderName(factory->name, preferred))
			continue;
		required_found = true;
		auto descriptor = DescribeProvider(*factory);
		if (auto unavailable_reason = aegisub::provider_catalog::ProviderUnavailableReason(descriptor)) {
			LOG_W(kSubtitleProviderSelectLogTag) << "Subtitle provider unavailable: "
				<< factory->name << ": " << *unavailable_reason;
			aegisub::provider_catalog::AppendAttemptErrorLine(error, factory->name.c_str(), *unavailable_reason);
			if (required)
				break;
			continue;
		}

		try {
			auto provider = factory->create(factory->subtype, env);
			if (provider) {
				LOG_I(kSubtitleProviderSelectLogTag) << "Selected subtitles provider: " << factory->name;
				return provider;
			}
			if (required) {
				aegisub::provider_catalog::AppendAttemptErrorLine(error, factory->name.c_str(), _("The provider did not initialize"));
				break;
			}
		}
		catch (agi::UserCancelException const&) { throw; }
		catch (agi::Exception const& err) {
			LOG_W(kSubtitleProviderSelectLogTag) << "Subtitle provider unavailable: "
				<< factory->name << ": " << err.GetMessage();
			aegisub::provider_catalog::AppendAttemptErrorLine(error, factory->name.c_str(), err.GetMessage());
			if (required)
				break;
		}
		catch (...) {
			LOG_W(kSubtitleProviderSelectLogTag) << "Subtitle provider unavailable: "
				<< factory->name << ": Unknown error";
			aegisub::provider_catalog::AppendAttemptErrorLine(error, factory->name.c_str(), "Unknown error");
			if (required)
				break;
		}
	}

	if (required && !required_found) {
		LOG_W(kSubtitleProviderSelectLogTag) << "Required subtitle provider is not registered: " << preferred;
		aegisub::provider_catalog::AppendAttemptErrorLine(error, preferred.c_str(),
														  _("The explicitly selected subtitles provider is not registered in this build"));
	}

	throw error;
}

void SubtitlesProvider::LoadSubtitles(AssFile *subs, int time, agi::vfr::Framerate const* fps) {
	buffer.clear();

	auto push_header = [&](const char *str) {
		buffer.insert(buffer.end(), str, str + strlen(str));
	};
	auto push_line = [&](std::string const& str) {
		buffer.insert(buffer.end(), &str[0], &str[0] + str.size());
		buffer.push_back('\n');
	};

	push_header("\xEF\xBB\xBF[Script Info]\n");
	for (auto const& line : subs->Info)
		push_line(line.GetEntryData());

	// libass requires PlayRes for all coordinate mapping (\pos, \move, \fs,
	// margins). If only LayoutRes is set, libass falls back to PlayRes=384x288
	// (Gabest default), which causes a preview mismatch with Aegisub's visual
	// tools that use LayoutRes as the effective resolution. Inject synthetic
	// PlayRes headers so libass renders with the correct coordinate space.
	// See libass ass_render.c: init_font_scale() — screen_scale always uses
	// PlayRes; x2scr_pos/y2scr_pos always use PlayRes.
	if (subs->GetScriptInfo("PlayResX").empty() && subs->GetScriptInfo("PlayResY").empty()) {
		int w = 0, h = 0;
		// Prefer LayoutRes if available, otherwise use effective resolution
		if (subs->GetScriptInfoAsInt("LayoutResX") > 0 && subs->GetScriptInfoAsInt("LayoutResY") > 0) {
			w = subs->GetScriptInfoAsInt("LayoutResX");
			h = subs->GetScriptInfoAsInt("LayoutResY");
		} else {
			subs->GetResolution(ScriptResolutionType::PlayRes, w, h);
		}
		if (w > 0 && h > 0) {
			push_line("PlayResX: " + std::to_string(w));
			push_line("PlayResY: " + std::to_string(h));
		}
	}

	push_header("[V4+ Styles]\n");
	for (auto const& line : subs->Styles)
		push_line(line.GetEntryData());

	if (!subs->Attachments.empty()) {
		// TODO: some scripts may have a lot of attachments, 
		// so ideally we'd want to write only those actually used on the requested video frame,
		// but this would require some pre-parsing of the attached font files with FreeType,
		// which isn't probably trivial.
		push_header("[Fonts]\n");
		for (auto const& attachment : subs->Attachments)
			if (attachment.Group() == AssEntryGroup::FONT)
				push_line(attachment.GetEntryData());
	}

	push_header("[Events]\n");
	for (auto const& line : subs->Events) {
		if (!line.Comment && (time < 0 || IsAssDialogueVisibleAtTimeForOutput(line.Start, line.End, time, AssTimeOutputMode::LegacyRounding, fps)))
			push_line(SerializeAssDialogueForOutput(line, AssTimeOutputMode::LegacyRounding, fps));
	}

	LoadSubtitles(&buffer[0], buffer.size());
}
