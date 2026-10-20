#pragma once
#include "font_usage_inventory.h"
#include <GacUI.h>
#include <cstdint>
#include <exception>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>
namespace aegisub::gacui {
class FontUsageInventoryDialog final {
	struct Impl;
	std::unique_ptr<Impl> impl;

	public:
	explicit FontUsageInventoryDialog(std::function<void(std::exception_ptr)> report_error);
	~FontUsageInventoryDialog();
	void Show(vl::presentation::controls::GuiWindow& owner);
	void Close();
	void ReplaceSources(std::vector<agi::fs::path> paths);
	void Refresh();
	void NotifySystemFontsChanged();
	[[nodiscard]] vl::presentation::controls::GuiWindow *GetWindow() const;
	[[nodiscard]] vl::presentation::controls::GuiControl *GetControl(std::string_view name) const;
	[[nodiscard]] vl::presentation::controls::GuiDocumentLabel *GetField(std::size_t row, bool summary = false) const;
	[[nodiscard]] bool IsOpen() const;
	[[nodiscard]] bool IsRunning() const;
	[[nodiscard]] bool CanCopyList() const;
	[[nodiscard]] std::uint64_t Generation() const;
	[[nodiscard]] std::uint64_t ScanCount() const;
	[[nodiscard]] std::uint64_t PublishedGeneration() const;
	[[nodiscard]] font_usage_inventory::Result const *Result() const;
	[[nodiscard]] std::string const& SourceText() const;
	[[nodiscard]] std::string const& StatusText() const;
};
}
