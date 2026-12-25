// Copyright (c) 2005, Rodrigo Braz Monteiro
// All rights reserved.
//
// Redistribution and use in source and binary forms, with or without
// modification, are permitted provided that the following conditions are met:
//
//   * Redistributions of source code must retain the above copyright notice,
//     this list of conditions and the following disclaimer.
//   * Redistributions in binary form must reproduce the above copyright notice,
//     this list of conditions and the following disclaimer in the documentation
//     and/or other materials provided with the distribution.
//   * Neither the name of the Aegisub Group nor the names of its contributors
//     may be used to endorse or promote products derived from this software
//     without specific prior written permission.
//
// THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
// AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
// IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
// ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT OWNER OR CONTRIBUTORS BE
// LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
// CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
// SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
// INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
// CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
// ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
// POSSIBILITY OF SUCH DAMAGE.
//
// Aegisub Project http://www.aegisub.org/

#pragma once

/// @file ass_override.h
/// @see ass_override.cpp
/// @ingroup subs_storage
///

#include "ass/override_parameter.h"

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

class AssDialogueBlockOverride;

/// A single parameter to an override tag
class AssOverrideParameter {
	std::string value;
	mutable std::unique_ptr<AssDialogueBlockOverride> block;
	VariableDataType type;

	std::string_view TextForParsing(std::string& serialized) const;

public:
	AssOverrideParameter(VariableDataType type, AssParameterClass classification);
	AssOverrideParameter(AssOverrideParameter&&) = default;
	AssOverrideParameter& operator=(AssOverrideParameter&&) = default;
	~AssOverrideParameter();

	/// Type of parameter
	AssParameterClass classification;

	/// Is this parameter actually present?
	bool omitted = true;
	/// Was this parameter explicitly present as empty syntax, which renderers use as reset-to-style/current-default semantics?
	bool empty = false;

	VariableDataType GetType() const { return type; }
	void SetEmpty();
	template<class T> void Set(T param);
	template<class T> T Get() const;
	template<class T> T Get(T def) const {
		return !omitted && !empty ? Get<T>() : def;
	}
};

class AssOverrideTag {
	bool valid = false;
	// Most tags have no trailing text outside their editable slots.
	std::unique_ptr<std::string> suffix;

public:
	AssOverrideTag() = default;
	AssOverrideTag(std::string const& text);
	AssOverrideTag(AssOverrideTag&&) = default;
	AssOverrideTag& operator=(AssOverrideTag&&) = default;

	std::string Name;
	std::vector<AssOverrideParameter> Params;

	bool IsValid() const { return valid; }
	/// Includes padded reset commands kept verbatim by the mutable parser.
	[[nodiscard]] std::optional<std::string> ResetStyleName() const;
	void Clear();
	void SetText(const std::string &text);
	operator std::string() const;
};

/// Rewrite present leaf parameters of a freshly parsed block, preserving all other source bytes.
[[nodiscard]] std::string RewriteOverrideParameters(AssDialogueBlockOverride& block,
	std::function<void(AssOverrideTag const&, AssOverrideParameter&)> const& rewrite);
