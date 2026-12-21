#pragma once

#include <cstdint>

/// Type of parameter
enum class AssParameterClass : std::uint8_t {
	NORMAL,
	ABSOLUTE_SIZE_X,
	ABSOLUTE_SIZE_Y,
	ABSOLUTE_SIZE_XY,
	ABSOLUTE_POS_X,
	ABSOLUTE_POS_Y,
	RELATIVE_SIZE_X,
	RELATIVE_SIZE_Y,
	RELATIVE_TIME_START,
	RELATIVE_TIME_END,
	KARAOKE_START,
	KARAOKE,
	DRAWING,
	ALPHA,
	COLOR
};

enum class VariableDataType : std::uint8_t {
	INT,
	FLOAT,
	TEXT,
	BOOL,
	BLOCK
};

namespace aegisub::ass {
struct EditorParameter {
	VariableDataType type;
	AssParameterClass classification = AssParameterClass::NORMAL;
	// Bit n-1 selects lists of n raw slots, including empty arguments.
	std::uint8_t arity_mask = 0xff;
};
}
