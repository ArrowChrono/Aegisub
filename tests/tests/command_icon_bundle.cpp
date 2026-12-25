#include "../../src/libresrc/libresrc.h"

#include <gtest/gtest.h>
#include <wx/bitmap.h>
#include <wx/imagpng.h>
#include <wx/init.h>
#include <wx/intl.h>
#include "theme/theme_palette.h"
#ifdef __WXMSW__
#include <libaegisub/scope_exit.h>
#include <wx/app.h>
#include <wx/frame.h>
#include <wx/toolbar.h>
#endif

#include <cmath>
#include <cstring>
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

double InkCenter(wxBitmap const& bitmap) {
	auto image = bitmap.ConvertToImage();
	if (!image.HasAlpha()) {
		ADD_FAILURE() << "Expected an alpha channel";
		return 0;
	}
	double mass = 0, moment = 0;
	for (int y = 0; y < image.GetHeight(); ++y)
		for (int x = 0; x < image.GetWidth(); ++x) {
			auto alpha = image.GetAlpha(x, y);
			mass += alpha;
			moment += alpha * (x + 0.5);
		}
	EXPECT_GT(mass, 0);
	return moment / mass;
}
}

TEST(command_icon_bundle, shares_by_resource_and_direction_without_png_decoding_across_wx_lifetimes) {
	for (int lifetime = 0; lifetime < 2; ++lifetime) {
		SCOPED_TRACE(lifetime);
		wxInitializer wx;
		ASSERT_TRUE(wx.IsOk());
		ASSERT_EQ(nullptr, wxImage::FindHandler(wxBITMAP_TYPE_PNG));
		auto *decoder = new CountingPngHandler;
		wxImage::AddHandler(decoder);

		auto menu = CMD_ICON_BUNDLE_GET(undo_button, wxLayout_LeftToRight);
		auto toolbar = CMD_ICON_BUNDLE_GET(undo_button, wxLayout_Default);
		auto rtl = CMD_ICON_BUNDLE_GET(undo_button, wxLayout_RightToLeft);
		EXPECT_TRUE(menu.IsSameAs(toolbar));
		EXPECT_FALSE(menu.IsSameAs(rtl));
		EXPECT_FALSE(menu.IsSameAs(CMD_ICON_BUNDLE_GET(open_toolbutton, wxLayout_LeftToRight)));
		EXPECT_EQ(wxSize(32, 32), menu.GetPreferredBitmapSizeAtScale(2.0));
		EXPECT_TRUE(decoder->widths.empty());

		ASSERT_TRUE(menu.GetBitmap(wxSize(20, 20)).IsOk());
		ASSERT_TRUE(toolbar.GetBitmap(wxSize(24, 24)).IsOk());
		ASSERT_TRUE(toolbar.GetBitmap(wxSize(96, 96)).IsOk());
		ASSERT_TRUE(menu.GetBitmap(wxSize(20, 20)).IsOk());
		ASSERT_TRUE(rtl.GetBitmap(wxSize(24, 24)).IsOk());
		EXPECT_TRUE(decoder->widths.empty());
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
	toolbar.AddTool(wxID_UNDO, wxS("Undo"), CMD_ICON_BUNDLE_GET(undo_button, toolbar.GetLayoutDirection()));
	ASSERT_TRUE(toolbar.Realize());
	ASSERT_EQ(wxSize(16, 16), toolbar.GetToolBitmapSize());

	for (auto [dpi, width] : {std::pair{120, 16}, {144, 24}, {168, 24}, {192, 32}, {240, 32}, {288, 48}, {96, 16}}) {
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

TEST(command_icon_bundle, svg_scales_and_mirrors_at_requested_sizes) {
	wxInitializer wx;
	ASSERT_TRUE(wx.IsOk());
	auto *decoder = new CountingPngHandler;
	wxImage::AddHandler(decoder);
	auto left = CMD_ICON_BUNDLE_GET(button_play, wxLayout_LeftToRight);
	auto right = CMD_ICON_BUNDLE_GET(button_play, wxLayout_RightToLeft);
	EXPECT_EQ(wxSize(16, 16), left.GetDefaultSize());
	for (auto [width, preferred] : {std::pair{16, 16}, {20, 16}, {24, 24}, {32, 32}, {40, 32}, {48, 48}, {64, 64}, {96, 64}, {16, 16}}) {
		SCOPED_TRACE(width);
		wxSize size(width, width);
		EXPECT_EQ(wxSize(preferred, preferred), left.GetPreferredBitmapSizeAtScale(width / 16.0));
		auto a = left.GetBitmap(size), b = right.GetBitmap(size);
		ASSERT_EQ(size, a.GetSize());
		ASSERT_EQ(size, b.GetSize());
		EXPECT_NEAR(width / 16.0, a.GetScaleFactor(), 0.001);
		EXPECT_LT(InkCenter(a), InkCenter(b));
		EXPECT_NEAR(width, InkCenter(a) + InkCenter(b), 0.15);
	}
	EXPECT_TRUE(decoder->widths.empty());
}

TEST(command_icon_bundle, disabled_artwork_keeps_size_scale_and_transparency) {
	wxInitializer wx;
	ASSERT_TRUE(wx.IsOk());
	auto normal = IconProvider::Bundle(svg_zoom_in_button, wxLayout_Default);
	auto disabled = IconProvider::Bundle(svg_zoom_in_button, wxLayout_Default, IconState::Disabled);
	for (int width : {16, 24, 32, 16}) {
		wxSize size(width, width);
		auto original = normal.GetBitmap(size);
		auto grey = disabled.GetBitmap(size);
		ASSERT_EQ(size, grey.GetSize());
		EXPECT_DOUBLE_EQ(original.GetScaleFactor(), grey.GetScaleFactor());
		auto a = original.ConvertToImage(), b = grey.ConvertToImage();
		ASSERT_TRUE(a.HasAlpha() && b.HasAlpha());
		EXPECT_EQ(a.GetAlpha(0, 0), b.GetAlpha(0, 0));
		EXPECT_GT(InkCenter(grey), 0);
		EXPECT_NE(0, std::memcmp(a.GetData(), b.GetData(), 3 * width * width));
	}
}

TEST(command_icon_bundle, symbolic_ink_tracks_palette_and_state) {
	wxInitializer wx;
	ASSERT_TRUE(wx.IsOk());
	aegisub::theme::IconPalette palette{.foreground = {250, 30, 50}, .disabled = {90, 90, 90}, .selected = {80, 160, 240}, .accent = {}, .high_contrast = true};
	IconProvider::Bind(&palette);
	auto ink = [](IconState state) {
		auto image = IconProvider::Bundle(svg_button_play, wxLayout_Default, state).GetBitmap({32, 32}).ConvertToImage();
		return agi::Color(image.GetRed(16, 16), image.GetGreen(16, 16), image.GetBlue(16, 16));
	};
	EXPECT_EQ(palette.foreground, ink(IconState::Normal));
	EXPECT_EQ(palette.disabled, ink(IconState::Disabled));
	EXPECT_EQ(palette.selected, ink(IconState::Selected));
	palette.foreground = {47, 81, 139};
	EXPECT_EQ(palette.foreground, ink(IconState::Normal));
	IconProvider::Bind(nullptr);
}
