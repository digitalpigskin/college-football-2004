#pragma once

namespace app {
struct Launcher;
}

// The launcher (docs/launcher.md): the screens before the game boots, drawn into the SDK's launcher window.
namespace launcher {

void Frame(app::Launcher& l);  // GameInfo::launcher
bool Wanted();                 // GameInfo::launcher_wanted: not under automation

}  // namespace launcher
