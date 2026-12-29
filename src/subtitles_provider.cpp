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

#include "options.h"
#include "provider_catalog_builder.h"
#include "provider_open_policy.h"
#include "subtitles_provider_csri.h"
#include "subtitles_provider_libass.h"
#include "translation_service.h"

#include <libaegisub/exception.h>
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
	auto available_factories = ass_renderer_factories();
	auto sorted = aegisub::provider_catalog::SortFactories(available_factories, preferred, DescribeProvider);
	LOG_I(kSubtitleProviderSelectLogTag) << "Selecting subtitles provider"
		<< (preferred.empty() ? "" : ": preferred=" + preferred);

	std::string error;
	for (auto factory : sorted) {
		auto descriptor = DescribeProvider(*factory);
		if (auto unavailable_reason = aegisub::provider_catalog::ProviderUnavailableReason(descriptor)) {
			LOG_W(kSubtitleProviderSelectLogTag) << "Subtitle provider unavailable: "
				<< factory->name << ": " << *unavailable_reason;
			// The loader diagnostic lists every attempted path and can exceed the screen height.
			aegisub::provider_catalog::AppendAttemptErrorLine(error, factory->name.c_str(),
				_("Check the runtimes directory and the renderer dependencies. See the log for details."));
			continue;
		}

		try {
			auto provider = factory->create(factory->subtype, env);
			if (provider) {
				LOG_I(kSubtitleProviderSelectLogTag) << "Selected subtitles provider: " << factory->name;
				return provider;
			}
		}
		catch (agi::UserCancelException const&) { throw; }
		catch (agi::Exception const& err) {
			LOG_W(kSubtitleProviderSelectLogTag) << "Subtitle provider unavailable: "
				<< factory->name << ": " << err.GetMessage();
			aegisub::provider_catalog::AppendAttemptErrorLine(error, factory->name.c_str(), err.GetMessage());
		}
		catch (...) {
			LOG_W(kSubtitleProviderSelectLogTag) << "Subtitle provider unavailable: "
				<< factory->name << ": Unknown error";
			aegisub::provider_catalog::AppendAttemptErrorLine(error, factory->name.c_str(), "Unknown error");
		}
	}

	throw agi::EnvironmentError(_("No subtitles provider.") + "\n" + error);
}

void SubtitlesProvider::LoadSubtitles(AssFile *subs, int time, agi::vfr::Framerate const* fps) {
	auto const& buffer = SerializeInput(subs, time, fps);
	LoadSubtitles(buffer.data(), buffer.size());
}
