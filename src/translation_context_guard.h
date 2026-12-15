/// @file translation_context_guard.h
/// @brief RAII guard for setting/resetting TranslationContext
/// @ingroup utility

#pragma once

#include "translation_service.h"

/// Temporarily override this thread's translation service. Restore the previous
/// override on exit, or resume following the process default if there was none.
class TranslationContextGuard {
	TranslationService const* previous = nullptr;

public:
	explicit TranslationContextGuard(TranslationService const* service)
		: previous(TranslationContext::CurrentThreadServiceOverride()) {
		TranslationContext::Set(service);
	}

	~TranslationContextGuard() {
		if (previous)
			TranslationContext::Set(previous);
		else
			TranslationContext::Reset();
	}

	TranslationContextGuard(TranslationContextGuard const&) = delete;
	TranslationContextGuard& operator=(TranslationContextGuard const&) = delete;
};
