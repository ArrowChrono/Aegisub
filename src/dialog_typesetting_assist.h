#pragma once
namespace agi {
struct Context;
}
struct VisualGuide;
void ShowScreenTextMatch(agi::Context *c, VisualGuide const& guide, bool rectangle);
void CloseScreenTextMatch(agi::Context *c);
