# Controls

A gamepad works as the original Xbox controller: Xbox, PlayStation, Switch Pro and most other pads SDL knows, up to four players. Pads can be plugged in or removed while the game runs. Each pad takes the lowest free port (player 1 to 4) and keeps it. A pad that disconnects, such as a wireless pad going to sleep, gets the same port back when it returns, and a newly connected pad doesn't take that port while a free one remains. When player 1's pad is unplugged, the game pauses and says so, as on the console; plug it back in, or press a key to go on with the keyboard.

| Xbox controller | Xbox-style pad | Keyboard and mouse (player 1) |
| --- | --- | --- |
| A / B / X / Y | A / B / X / Y | Space / Escape or Backspace / X / Y |
| Black / White | right bumper / left bumper | 1 / 2 |
| Left / right trigger | left / right trigger | Z / C |
| Left stick | left stick | W A S D |
| Right stick | right stick | Q / E and R / F, or hold the right mouse button and drag; mouse wheel = up or down |
| D-pad | D-pad | arrow keys |
| Start / Back | Menu / View | Enter / Tab |
| Left / right stick click | left / right stick click | Shift / Ctrl, or the middle mouse button |

The keyboard and a pad on player 1 can be used together. Keys only count while the game window has focus. The game's own on-screen prompts name the Xbox buttons; this table translates them.

## Steam

Started from Steam with Steam Input on, pads come through Steam Input, and the log's `input: controller N plugged in` line ends with `Steam Input` for them. With Steam Input off, or started outside Steam, the pads are read directly. Steam Input is not yet checked on real hardware (#12).

## A pad that isn't recognised

The launcher then shows **Set up controller** on its first screen. Choose it with the keyboard or mouse, and press each button when asked; skip the ones the pad doesn't have. It takes about a minute, and the pad then works in the launcher and the game. To do it again, go to Settings, Set up controller.

The result is a line in `gamecontrollerdb.txt`, beside `settings.toml`, in SDL's format. A line from elsewhere for the same pad can be added there by hand. Mapping the pad in Steam Input works too.

## Quitting from a controller

Hold L + R + Back + Start on the main menu for half a second; the menu's button bar shows it as EXIT. The combo closes the program. It works only on the main menu, so it can't end a game in progress: to leave one, pause with Start, choose Quit Game to return to the main menu, then hold the combo. Closing the window also quits, after asking.

## Snapping the ball

On offense, pick a play on the play-call screen with the button shown beside it. Once the players have walked to the line and are set, A snaps the ball. A pressed before the offense is set does nothing, as on the original console, so wait a moment after the huddle breaks. The play clock keeps running meanwhile.
