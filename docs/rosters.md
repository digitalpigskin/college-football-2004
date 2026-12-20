# Custom rosters

The game's players have no names: the rosters list them by position and number ("QB #16"). You can
give them names by filling in a roster template and importing it. The recomp ships no names; the
template is made from your own copy of the game, and you supply the names.

The launcher's **Player names** screen ([launcher.md](launcher.md)) does all of this. With a controller
alone, **Save a blank names sheet...** saves the template into a folder you choose, and **Load a filled
sheet...** reads it back. **Reset to default names** removes a custom roster again, after backing it up. The same steps also run from the command line with `ncaa_roster`,
which is built with the game (`out/build/linux-release/ncaa_roster` on Linux, `ncaa_roster.exe`
beside `NCAA2004.exe` on Windows). The commands follow.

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
`last_name`. Leave a row blank to keep the game's default for that player. Save it as CSV.

- First names: up to 10 letters. Last names: up to 12. The game shows "C.Lastname" in lists.
- Letters A-Z, digits, spaces, periods, apostrophes and hyphens only; the game's font has nothing
  else. Write accented letters without the accent.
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

- The saves are the recomp's own. They are signed with a key that differs from a real Xbox's, so
  a roster save from a console does not load here, and one made here does not load on a console.
- How the files are laid out: [roster-format.md](roster-format.md).
