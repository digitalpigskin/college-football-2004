#pragma once

// hooks.cpp: the main menu's "Play Now" was drawn within the last within_ms milliseconds
bool MainMenuShown(int within_ms = 250);

// exit_hint.cpp: the L, R, View and Menu icons after the main menu's "Exit" label (GameInfo::ui)
void DrawExitHint(double fps);
void DrawOverlay(double fps);   // GameInfo::ui: the exit hint and the frame rate readout (fps_overlay.cpp)
void SetupOverlay(void* window);  // GameInfo::window: the readout's font, before the renderers build theirs
