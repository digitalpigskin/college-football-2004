#pragma once

namespace app {
struct Launcher;
struct Prepare;
}
namespace menu {
struct Game;
}

// The launcher (docs/launcher.md): the screens before the game boots, drawn into the SDK's launcher window.
namespace launcher {

void Frame(app::Launcher& l);  // GameInfo::launcher
bool Wanted();                 // GameInfo::launcher_wanted: not under automation
const menu::Game& Look();      // the menu's look and pages, for the in-game panel too
void Prepare(app::Prepare& p);  // GameInfo::prepare: the first start's window, in the menu's look

}  // namespace launcher
