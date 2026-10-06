#define GAC_HEADER_USE_NAMESPACE
#include <GacUI.h>
#include <Skins/DarkSkin/DarkSkin.h>
#define _WINSOCKAPI_
#include <Windows.h>

class DefaultSkinPlugin : public Object, public IGuiPlugin {
	public:
	GUI_PLUGIN_NAME(Custom_DefaultSkinPlugin) {
		GUI_PLUGIN_DEPEND(GacGen_DarkSkinResourceLoader);
	}

	void Load(bool, bool) override {
		RegisterTheme(Ptr(new darkskin::Theme));
	}

	void Unload(bool, bool) override {}
};
GUI_REGISTER_PLUGIN(DefaultSkinPlugin)

int CALLBACK WinMain(HINSTANCE, HINSTANCE, LPSTR, int) {
	return SetupWindowsDirect2DRenderer();
}
