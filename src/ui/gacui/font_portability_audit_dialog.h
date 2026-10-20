#pragma once
#include "font_portability_audit.h"
#include "subtitle_document.h"
#include "ui_dispatch.h"
#include <GacUI.h>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>
namespace agi {
class NotificationSink;
}
namespace aegisub::gacui {
class FontPortabilityAuditDialog {
	struct VisibleFinding {
		bool name;
		std::size_t index;
	};
	std::unique_ptr<vl::presentation::controls::GuiWindow> window;
	vl::presentation::controls::GuiWindow *owner = nullptr;
	vl::presentation::compositions::GuiGraphicsComposition *previous_focus = nullptr;
	SubtitleDocument& document;
	std::shared_ptr<AssFile const> snapshot;
	std::shared_ptr<FontFamilyCatalog const> catalog;
	std::shared_ptr<agi::NotificationSink> notifications;
	std::function<void()> completed;
	std::function<bool()> can_apply;
	FontPortabilityAuditPlan plan;
	FontPortabilityAuditSelection selection;
	presentation::Revision expected_revision = 0;
	std::vector<VisibleFinding> visible;
	std::vector<std::string> rows;
	std::string details_text, summary_text;
	std::map<std::string, vl::presentation::controls::GuiControl *, std::less<>> controls;
	std::vector<std::function<void()>> disconnect;
	agi::ui::UiActivationScope activation;
	bool open = false, pending = false, syncing = false;
	template <typename Event, typename Callback>
	void Listen(Event& event, Callback callback) {
		auto handler = event.AttachLambda(callback);
		disconnect.emplace_back([event = &event, handler] { event->Detach(handler); });
	}
	FontPortabilityAuditOptions CurrentOptions() const;
	FontFamilyCatalog const& CurrentCatalog() const;
	[[nodiscard]] FontPortabilityAuditPlan BuildPlan() const;
	void BuildInitialPlan();
	void RebuildNames();
	void RebuildVariants();
	void RebuildVisibleFindings();
	void UpdateDetails();
	void UpdateSummary();
	void SelectSafe(bool selected);
	void Apply();

	public:
	FontPortabilityAuditDialog(SubtitleDocument& document, FontPortabilityAuditFilter filter, std::function<bool()> can_apply, std::function<void()> completed);
	~FontPortabilityAuditDialog();
	void Show(vl::presentation::controls::GuiWindow& owner);
	auto *GetWindow() const { return window.get(); }
	bool IsOpen() const { return open || pending; }
	auto *GetControl(std::string_view name) const { return controls.at(std::string(name)); }
	FontPortabilityAuditPlan const& Plan() const { return plan; }
	FontPortabilityAuditSelection const& Selection() const { return selection; }
	FontPortabilityAuditFilter CurrentFilter() const;
	std::string const& DetailsText() const { return details_text; }
	std::string const& SummaryText() const { return summary_text; }
	std::vector<std::string> const& FindingsText() const { return rows; }
};
}
