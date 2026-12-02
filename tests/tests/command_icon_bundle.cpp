#include "../../src/libresrc/libresrc.h"

#include <gtest/gtest.h>
#include <wx/bitmap.h>
#include <wx/imagpng.h>
#include <wx/init.h>
#include <wx/intl.h>
#include <wx/mstream.h>
#ifdef __WXMSW__
#include <libaegisub/scope_exit.h>
#include <wx/app.h>
#include <wx/frame.h>
#include <wx/toolbar.h>
#endif

#include <cstring>
#include <span>
#include <vector>

namespace {
class CountingPngHandler final : public wxPNGHandler {
	public:
	std::vector<int> widths;

	bool LoadFile(wxImage *image, wxInputStream& stream, bool verbose, int index) override {
		if (!wxPNGHandler::LoadFile(image, stream, verbose, index)) {
			return false;
		}
		widths.push_back(image->GetWidth());
		return true;
	}
};

wxBitmapBundle EagerUndoBundle(wxLayoutDirection direction) {
	std::span<const unsigned char> const pngs[] = {undo_button_16, undo_button_24, undo_button_32, undo_button_48, undo_button_64};
	wxVector<wxBitmap> bitmaps;
	for (auto png : pngs) {
		wxMemoryInputStream stream(png.data(), png.size());
		wxImage image(stream);
		wxBitmap bitmap(direction == wxLayout_RightToLeft ? image.Mirror() : image);
		bitmaps.push_back(bitmap);
	}
	return wxBitmapBundle::FromBitmaps(bitmaps);
}

void ExpectSameBitmap(wxBitmap const& actual, wxBitmap const& expected) {
	ASSERT_TRUE(actual.IsOk());
	ASSERT_TRUE(expected.IsOk());
	ASSERT_EQ(expected.GetSize(), actual.GetSize());
	EXPECT_EQ(expected.GetScaleFactor(), actual.GetScaleFactor());
	auto a = actual.ConvertToImage();
	auto e = expected.ConvertToImage();
	size_t const pixels = static_cast<size_t>(e.GetWidth()) * e.GetHeight();
	EXPECT_EQ(0, std::memcmp(e.GetData(), a.GetData(), pixels * 3));
	ASSERT_EQ(e.HasAlpha(), a.HasAlpha());
	if (e.HasAlpha()) {
		EXPECT_EQ(0, std::memcmp(e.GetAlpha(), a.GetAlpha(), pixels));
	}
	ASSERT_EQ(e.HasMask(), a.HasMask());
	if (e.HasMask()) {
		EXPECT_EQ(e.GetMaskRed(), a.GetMaskRed());
		EXPECT_EQ(e.GetMaskGreen(), a.GetMaskGreen());
		EXPECT_EQ(e.GetMaskBlue(), a.GetMaskBlue());
	}
}
}

TEST(command_icon_bundle, shares_by_resource_and_direction_and_decodes_requested_sources_once_per_wx_lifetime) {
	for (int lifetime = 0; lifetime < 2; ++lifetime) {
		SCOPED_TRACE(lifetime);
		wxInitializer wx;
		ASSERT_TRUE(wx.IsOk());
		ASSERT_EQ(nullptr, wxImage::FindHandler(wxBITMAP_TYPE_PNG));
		auto *decoder = new CountingPngHandler;
		wxImage::AddHandler(decoder);

		auto menu = GETIMAGEBUNDLE(undo_button, wxLayout_LeftToRight);
		auto toolbar = GETIMAGEBUNDLE(undo_button, wxLayout_Default);
		auto rtl = GETIMAGEBUNDLE(undo_button, wxLayout_RightToLeft);
		EXPECT_TRUE(menu.IsSameAs(toolbar));
		EXPECT_FALSE(menu.IsSameAs(rtl));
		EXPECT_FALSE(menu.IsSameAs(GETIMAGEBUNDLE(open_toolbutton, wxLayout_LeftToRight)));
		EXPECT_EQ(wxSize(32, 32), menu.GetPreferredBitmapSizeAtScale(2.0));
		EXPECT_TRUE(decoder->widths.empty());

		ASSERT_TRUE(menu.GetBitmap(wxSize(20, 20)).IsOk());
		ASSERT_TRUE(toolbar.GetBitmap(wxSize(24, 24)).IsOk());
		ASSERT_TRUE(toolbar.GetBitmap(wxSize(96, 96)).IsOk());
		ASSERT_TRUE(menu.GetBitmap(wxSize(20, 20)).IsOk());
		ASSERT_TRUE(rtl.GetBitmap(wxSize(24, 24)).IsOk());
		EXPECT_EQ((std::vector<int>{24, 48, 24}), decoder->widths);
	}
}

#ifdef __WXMSW__
TEST(command_icon_bundle, toolbar_reloads_its_bundle_on_dpi_changes) {
	class DpiToolbar final : public wxToolBar {
		public:
		using wxToolBar::wxToolBar;
		int dpi = 96;
		[[nodiscard]] double GetDPIScaleFactor() const override { return dpi / 96.0; }
	};

	auto initialize = wxApp::GetInitializerFunction();
	wxApp::SetInitializerFunction([]() -> wxAppConsole * { return new wxApp; });
	auto restore = agi::make_scope_exit([&] { wxApp::SetInitializerFunction(initialize); });
	wxInitializer wx;
	ASSERT_TRUE(wx.IsOk());
	wxImage::AddHandler(new wxPNGHandler);
	wxFrame parent(nullptr, wxID_ANY, wxString{});
	DpiToolbar toolbar(&parent, wxID_ANY);
	toolbar.SetLayoutDirection(wxLayout_RightToLeft);
	ASSERT_EQ(wxLayout_RightToLeft, toolbar.GetLayoutDirection());
	toolbar.AddTool(wxID_UNDO, wxS("Undo"), GETIMAGEBUNDLE(undo_button, toolbar.GetLayoutDirection()));
	ASSERT_TRUE(toolbar.Realize());
	ASSERT_EQ(wxSize(16, 16), toolbar.GetToolBitmapSize());

	for (auto [dpi, width] : {std::pair{144, 24}, {192, 32}, {96, 16}}) {
		SCOPED_TRACE(dpi);
		wxDPIChangedEvent change({toolbar.dpi, toolbar.dpi}, {dpi, dpi});
		toolbar.dpi = dpi;
		change.SetEventObject(&toolbar);
		toolbar.GetEventHandler()->ProcessEvent(change);
		wxTheApp->ProcessPendingEvents();
		EXPECT_EQ(wxSize(width, width), toolbar.GetToolBitmapSize());
	}
}
#endif

TEST(command_icon_bundle, matches_native_selection_and_pixels_across_dpi_and_direction_changes) {
	wxInitializer wx;
	ASSERT_TRUE(wx.IsOk());
	wxImage::AddHandler(new wxPNGHandler);
	for (auto direction : {wxLayout_LeftToRight, wxLayout_RightToLeft}) {
		SCOPED_TRACE(direction);
		auto expected = EagerUndoBundle(direction);
		auto actual = GETIMAGEBUNDLE(undo_button, direction);
		EXPECT_EQ(expected.GetDefaultSize(), actual.GetDefaultSize());
		for (double scale : {1.0, 1.25, 1.5, 2.0, 1.75, 3.0, 4.0, 4.5, 0.75, 6.0, 7.5, 1.0}) {
			SCOPED_TRACE(scale);
			auto size = expected.GetPreferredBitmapSizeAtScale(scale);
			EXPECT_EQ(size, actual.GetPreferredBitmapSizeAtScale(scale));
			ExpectSameBitmap(actual.GetBitmap(size), expected.GetBitmap(size));
		}
		// Request the upscales before inserting smaller generated entries. Old wx
		// versions can assert inside the reference bundle in the reverse order.
		for (auto size : {wxDefaultSize, wxSize(72, 72), wxSize(96, 96), wxSize(12, 12), wxSize(20, 20), wxSize(28, 28), wxSize(40, 40), wxSize(20, 16), wxSize(32, 24), wxSize(16, 20), wxSize(65, 64), wxSize(21, 19), wxSize(51, 72), wxSize(33, 19), wxSize(18, 12), wxSize(11, 12), wxSize(16, 16)}) {
			SCOPED_TRACE(::testing::Message() << size.x << " x " << size.y);
			ExpectSameBitmap(actual.GetBitmap(size), expected.GetBitmap(size));
		}
	}
}
