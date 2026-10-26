#pragma once

#include <string>
#include <vector>

namespace aegisub::process_entry {

std::vector<std::string> CurrentProcessArgs();

class ScopedParentConsoleAttachment final {
	bool attached;

	public:
	ScopedParentConsoleAttachment();
	~ScopedParentConsoleAttachment();
	ScopedParentConsoleAttachment(ScopedParentConsoleAttachment const&) = delete;
	ScopedParentConsoleAttachment& operator=(ScopedParentConsoleAttachment const&) = delete;
};

}
