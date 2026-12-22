# Windows sandbox CJK tofu is an environment gap

Do not file Aegisub bugs or tasks for it.

- The offline Windows Sandbox images ship the CJK font files (msyh.ttc,
  msjh.ttc, simsun.ttc) but never provision the display language, so
  `HKLM\SOFTWARE\Microsoft\Windows NT\CurrentVersion\FontLink\SystemLink`
  is empty. GDI text on non-CJK faces has no fallback: the wx default GUI
  font is `NONCLIENTMETRICS.lfMessageFont` (Segoe UI) and the subtitle grid
  defaults to Tahoma (`default_config.json` Subtitle/Grid Font Face), so
  zh-CN/zh-TW strings render as boxes even though a plain win32
  `MessageBoxW` fails the same way.
- The same build renders both locales correctly on a normal desktop
  session, where the font links exist. UI Automation text stays readable
  because names come from the model, not glyphs — readable `*-uia.txt`
  next to tofu screenshots is expected in this state.
- Before desktop visual acceptance in a sandbox, enable the Chinese
  display language (provisions font links) or set `Subtitle/Grid` and
  `Edit Box` Font Face to an installed CJK family such as
  Microsoft YaHei UI.
