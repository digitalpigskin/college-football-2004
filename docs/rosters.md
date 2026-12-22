# Custom rosters

The game's players have no names: the rosters list them by position and number ("QB #16"). There are
two ways to change that:

- **Load a roster saved by this game on a console**: an Xbox, a PlayStation 2 or a GameCube
  ([below](#console-rosters)). It brings names, ratings and depth charts.
- **Name the players yourself**, by filling in a roster template and importing it. The template is made
  from your own copy of the game.

The recomp ships no names or rosters.

The launcher's **Rosters** screen ([launcher.md](launcher.md)) does all of this with a controller alone.
**Load a console save...** takes the save file, of a roster, a [created school](#created-schools) or a
[Dynasty](#dynasties). **Save a blank names sheet...** saves the template into a
folder you choose, and **Load a filled sheet...** reads it back. **Reset to the game's roster** removes a
custom roster again, after backing it up. The same steps also run from the command line with `ncaa_roster`,
which sits beside the game (`ncaa_roster.exe` on Windows; `v0.3.0` and earlier downloads don't have it). In a build
from source it's in the build folder, such as `out/build/linux-release/`. The commands follow.

## Console rosters

```sh
ncaa_roster check  assets my-save.zip      # what is in the file; changes nothing
ncaa_roster import assets my-save.zip      # writes the roster save
```

The file is a roster saved by NCAA Football 2004 (USA), as it was copied off the console or downloaded:

| Console | Files |
|---|---|
| Xbox | `Rost-Rost1`, from the save folder `UDATA/45410035/F02F301C3DB7` (its other files aren't needed) |
| PlayStation 2 | `.psv`, `.max`, `.psu`, `.xps`, `.sps`, or a whole memory card (`.ps2`, as emulators keep them) |
| GameCube | `.gci`, `.gcs`, `.sav`, or a whole memory card (`.raw`, `.gcp`) |
| any of them | the same files inside a `.zip` |

- **What comes over:** every player with name, number, position, class, size, looks and ratings, and every
  team's depth chart. It replaces the roster you had, after the same backup as a sheet import.
- **What doesn't load:** settings saves, draft classes (which the game makes for Madden NFL 2004),
  other games and other years. The import says which it is and changes nothing. `.cbs` files aren't read; convert
  them to `.psu` or `.max` first.
- A damaged file, or a roster that doesn't hold together (a player on no team, a depth chart naming someone who
  isn't there), is refused.
- If a file holds several saves, such as a memory card, the first is loaded.
- A names sheet starts from the game's default roster, so loading one after a console roster replaces it.

**Checked with** an Xbox save, a PS2 `.psv`, a PS2 `.max` and a GameCube `.gcs`: every field of the imported roster
equals the source, and the game shows the names. Whole memory cards were
checked with a PS2 Dynasty and a GameCube created school (below).

## Created schools

A school made in Create-A-School loads the same way, from the same kinds of file: **Load a console save...**, or
`ncaa_roster import`. It brings the school's names, logo, colors, playbook, stadium, uniforms, players and depth
chart. From the game's next start it's among the teams in Play Now, and under Features → Create-A-School for editing.

- It's added beside the roster and any other schools. Only a school with the same abbreviation is replaced, after a
  backup.
- To remove one, use the game's own My NCAA → Load/Save → Load, the CrSchl page, Delete File.
- An Xbox save is the file `CrSchl-` and the school's abbreviation, such as `CrSchl-TIB`.

**Checked with** a PS2 school (`.psv`): loaded, opened in Create-A-School and played with. A school the game saved here
comes back as the same file, byte for byte, and so does one the original Xbox game saved in an emulator. One the GameCube
game saved in an emulator, read from a whole memory card, has every field and color right. `v0.3.0` gets a GameCube
school's colors wrong: load it again with a later version.

## Dynasties

A Dynasty loads the same way too. It comes over whole, at the point of the season it was saved.

- It's saved beside your own Dynasties, never over one. If its name is taken it gets the next free one (`Dyn2`), and
  the import says which.
- In the game: Game Modes → Dynasty Mode → Load.
- An Xbox save is the file `Dyn-` and its name, such as `Dyn-Dyn1`.

**Checked with** Dynasties saved here, before a season and at the end of one, in the form each console keeps them: the
Xbox and PS2 forms come back byte for byte, and the GameCube form with every field equal. One of them was loaded in the game and
its season simulated and saved. Also with Dynasties the original games saved in emulators: an Xbox one (the same file, byte for
byte), two GameCube ones, before the season and at the end of the regular one (every field equal), and two PS2 ones on a whole
memory card, before the season and during recruiting after the second one (the same databases, byte for byte). The later GameCube
one and the later PS2 one were loaded in the game and played on from there. **One from a console itself hasn't been tried yet**,
so keep the original file.

`v0.3.0` leaves out the recruiting: a Dynasty saved during the off-season's recruiting weeks imports, but the game then says it is
"unable to load" it. Import it again with a later version.

## 1. Make the template

```sh
ncaa_roster template assets my-roster.csv
```

`assets` can be your disc image (`.iso`), the folder holding it, the extracted game folder, or
`default.xbe`. The template has one row per player in the game (about 5,900 rows):

| Column | Meaning |
|---|---|
| `team_id` | the game's number for the school; keep it as it is |
| `school`, `nickname` | the school, to help you find your way; not read by the import |
| `jersey`, `position` | the player's number and position (QB HB FB WR TE LT LG C RG RT LE RE DT LOLB MLB ROLB CB FS SS K P) |
| `year`, `height_in`, `weight_lb` | class (FR SO JR SR), height in inches and weight in pounds, to help match players; not read by the import |
| `first_name`, `last_name` | blank: fill these in |

`templates/roster-template-example.csv` shows the layout with made-up values.

## 2. Fill in names

Open the file in a spreadsheet program or a text editor and type names into `first_name` and
`last_name`. Leave a row blank to keep the game's default for that player. Save it as CSV. Commas,
semicolons or tabs between the columns are all fine, and so is Excel's "Unicode Text".

- First names: up to 10 letters. Last names: up to 12. The game shows "C.Lastname" in lists.
- Letters A-Z, digits, spaces, periods, apostrophes and hyphens only; the game's font has nothing
  else. Accented letters lose the accent ("José" becomes "Jose").
- A player is found by `team_id`, `jersey` and `position` together, because teams have more than
  one player wearing the same number. Don't change those three columns.
- If two rows have the same team, number and position (the game has a few such pairs), they are
  given to those players in the order the rows appear.

## 3. Check and import

```sh
ncaa_roster check  assets my-roster.csv     # what the import would do; changes nothing
ncaa_roster import assets my-roster.csv     # writes the roster save
```

The import reports how many players it renamed and lists each row it skipped, with the line number
and the reason. It writes the game's roster save (`hdd/E/UDATA/45410035/F02F301C3DB7` beside the
game), which the game loads by itself at its next start.

If you already had a saved roster, the import first copies it to `roster-backups/<date-time>/`
beside the `hdd` folder. To go back, copy those files into the save folder above. `--no-backup`
skips the copy; `--hdd <dir>` names another save location (for example a second instance's `hdd2`).

The import starts from the game's default roster each time, so changes made in the game's roster
editor before an import are replaced. Import first, then edit.

## Notes

- The saves are signed with a key that differs from a real Xbox's. The import signs a console's roster again
  for the recomp, so use it rather than copying the save folder. A roster made here does not load on a console.
- How the files are laid out: [roster-format.md](roster-format.md).
