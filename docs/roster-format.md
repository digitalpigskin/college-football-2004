# Roster saves and the disc roster

Findings for the roster import feature (2026-12-12). They come from saves written by the recomp and
read back by it, from the disc's data files, and from crypto calls the game made while verifying a
save. This page has layouts and algorithms only; no game data.

## Player identity

The default roster has no first names (`PFNA` empty), and its last names are placeholders such as
`QB #16` (`PLNA`). Each player keeps a team (`TGID`), jersey number (`PJEN`), position (`PPOS`) and
class year (`PYER`). Jersey numbers repeat within a team (a safety and a receiver can both wear #4),
so an import identifies a player by team + jersey number + position. In-game lists show names as
first initial and last name ("S.Tested").

## Table database ("DB")

EA's table database, little-endian:

- Header, 24 bytes: `44 42 00 08` ("DB", version 8), u32 0, u32 size of the whole DB block, u32 0,
  u32 table count, u32 CRC.
- Index: per table, a 4-character name and a u32 offset, counted from the end of the index; then
  a u32 CRC of the index.
- Table, at its offset: a u32 CRC (the CRC of the block just before it), 32 header bytes, a u32 CRC
  of those, field definitions, then `capacity` record slots. Header bytes that matter: +8 u32 record
  size in bytes, +12 u32 record size in bits, +20 u16 capacity, +22 u16 record count, +28 u8 field count.
- Field definition, 16 bytes: u32 type (0 string, 2 and 3 integers), u32 bit offset, 4-character
  name, u32 bit count. An integer is the bit range of the record read as one little-endian integer.
  A string sits at bit offset / 8 and is bit count / 8 bytes long, NUL-padded.
- After the last record slot of each table comes a u32 CRC of that table's field definitions and all
  of its record slots. The next table's leading CRC is that same value.

The CRCs are CRC-32 with polynomial 0x04C11DB7, processed most significant bit first, initial value
0xFFFFFFFF, no final XOR (CRC-32/MPEG-2). They cover:

| CRC | Range |
|---|---|
| header +20 | header bytes 0-19 |
| after the index | the index entries |
| table header +36 | table header bytes 4-35 |
| after a table's records | field definitions and every record slot (capacity, not count) |

Roster tables: `TRMP` (one record per team: `TGID` 9 bits, `TRID` 9 bits = the record's index;
team IDs run 1-115, then 143 and 144), `DCHT` (depth
chart: `PGID`, `TGID`, `PPOS`, `ddep`), `PLAY` (60-byte players, 65 fields). Player strings: `PFNA` 10
bytes, `PLNA` 13 bytes. Integers used by the template: `PJEN` jersey, `PPOS` position, `PYER` year
(0 freshman to 3 senior), `PHGT` height in inches, `PWGT` weight in pounds minus 160.

## Roster save file (`Rost-Rost1`)

`UDATA/45410035/F02F301C3DB7/` holds `Rost-Rost1`, `SaveMeta.xbx` and `saveimage.xbx`. The folder
name is the same on every machine. The game loads this roster at boot by itself; if verification fails
it shows "Unable to load Roster from hard disk" and keeps the default roster.

`Rost-Rost1` is 0x6C000 bytes:

| Offset | Content |
|---|---|
| 0x00 | the save name `Rost1`, NUL-padded to 0x11 |
| 0x11 | 20 bytes: HMAC-SHA1 of the 5 bytes `Rost1` |
| 0x25 | the DB block |
| 0x25 + DB size | 20 bytes: HMAC-SHA1 of the DB block |
| after that | zero padding |
| last 20 bytes | HMAC-SHA1 of the zero padding |

On the recomp (and on xbased) the HMAC key is 16 zero bytes: the game derives it from the kernel's
`XboxSignatureKey`, which the runtime leaves zero. A real console signs with its own key, so saves
copied from one do not verify here, and recomp-written saves would not verify on a console.

## Console saves

The Xbox, PS2 and GameCube versions keep the same three tables with the same fields, positions and capacities, and
the same checksums (checked with saves from all three, and with the GameCube disc's rosters).

| | Database | Around it |
|---|---|---|
| Xbox | little-endian | the save file above, signed with the console's key |
| PS2 | little-endian | the file is the database, then zeros (a roster's file is 430,080 bytes). Folder `BASLUS-20719`, a letter for the kind of save (`R` roster, `C` created school, `L` draft class), and its name |
| GameCube | big-endian | a 64-byte directory entry (game code `GNXE69`, name `GNXE-69`, the kind `Rost`, the save's name), then the save's comment, banner and icon, then the database. `.gcs` puts 0x110 bytes (`GCSAVE`) before that |

**Big-endian databases.** Byte 4 of the header is 1 (0 when little-endian). Every number in the headers, the index and
the field definitions is big-endian, and so are the table and field names, read as numbers: `PLAY` is stored `YALP`.
Strings are not reversed. A bit field's offset counts from the most significant bit of the record's first byte, and
its own first bit is its most significant. All 12,311 player and depth-chart records on the GameCube disc read this
way equal the Xbox disc's. The CRCs are over the bytes as stored.

**Containers** (`src/roster/unpack.cpp`):
- `.psv`, `.psu`, `.xps`, `.sps`, `.gci`, `.gcs` and `.sav` hold the save's bytes in one piece, so the database is
  found by its header.
- `.max`: a 0x5C-byte header (`Ps2PowerSave`; the file count at 0x54, the unpacked size at 0x58), then the files packed
  with LZARI.
- A PS2 memory card: 512-byte pages, with or without 16 check bytes after each, two to a cluster. The superblock gives
  the first data cluster (0x34), the root folder (0x3C) and the clusters listing the allocation table (0x50).
- A GameCube memory card: 8 KiB blocks. Two copies each of the directory (blocks 1, 2) and the block map (3, 4); the
  one with the higher counter is current.

**Kinds of save.** The game names a save `<kind>-<name>`: `Dyn`, `DrftCl` (draft class), `Rost`, `Sett`, `CrSchl`
(created school) or `Prof`. Each file is laid out like a roster's: the name without its kind, the database at 0x25, and
the three signatures, padded to a multiple of 16 KiB.

**The save's folder** is its name taken as one number, one 16-bit character per digit, modulo 0xFFFFFFFFFFC5, written as 12 hexadecimal
digits. `Rost-Rost1` gives `F02F301C3DB7`.

**Created schools** hold one database of 0x2708 bytes with six tables: `CTTB` the team, `CTPL` its color palette, `CTPT` up to 55 players
(as `PLAY`, one field fewer), `CTDC` the depth chart, `CTST` the stadium and `CTUN` four uniforms. The save is named after
the school's abbreviation (`TSNA`). The tables and fields are the same on all three consoles, except that the GameCube keeps
the 64 palette colors in `CTPL` with their four bytes reversed (`0xDAB48D00` for the Xbox's `0x008DB4DA`). The icon is entry 0 of `ICONS.DAT`;
a roster's is 3.

**Dynasty saves** hold one database of 85 tables (0x155CA8 bytes). One saved during the off-season's recruiting holds a second
one after it, of 22 tables (0xA468C bytes): on the PS2 at once, on the Xbox after the first one's signature and followed by its own. Without it
the game answers "Unable to load Dynasty". The GameCube version can't save during recruiting. The empty form of both is in
`Data/TEMPLATE.DAT`. All 126 databases in that file have the same tables and fields on the Xbox and GameCube discs. The file is
always 0x278000 bytes, and its icon is entry 1. Its tables use four things a roster's don't:
- **Indexes.** Header byte +29 counts the index definitions after the last record slot, 16 bytes each: a name, two flag
  bytes (1, 1), two zero bytes, the number of the first field, and the number of fields. The table's CRC covers them and
  comes after them.
- **Tables without records.** With bit 4 (0x10) of the u32 at +4 set, the record slots aren't in the file, whatever the capacity says.
  Bit 3 is set in those too, but also in recruiting tables whose slots are in the file.
- **Text after the records.** With bit 6 (0x40) set (`RCFN`, `RCLN`: the recruits' names), more data follows the slots, up
  to the table's CRC right before the next table. The CRC covers it.
- **Field type 1**, bytes in the record (`JJNM` in `TEAM`), placed like a string.

## The default roster on the disc

- `Data/TEMPLATE.DAT` holds an empty roster DB with the same three tables and capacities as the save
  (0 records each).
- `Data/ROSTPS2.DAT` is a `TERF` container with a `DIR1` directory and 117 per-team DBs (tables
  `PLAY`, `DCHT`), uncompressed, one per team in ascending `TGID` order.

A save whose DB is the empty template filled with every team's `PLAY` and `DCHT` records in disc
order, with `TRMP` listing those teams' IDs in the same order, loads in the game and lists the default players with their
stock ratings. Player IDs (`PGID`) are kept from the disc. A save the game writes holds the same
records in a different order.

## School names

`Data/TEMPLATE.DAT` also holds a DB with a `CTLG` table: `TDNA` school name (21 bytes), `TMNA`
nickname (18 bytes) and `TLGL` = team ID - 1, for the 117 roster teams and Division I-AA and classic
teams. Every roster team resolves through it, so a template can name schools from the user's own disc.

Positions (`PPOS`) in the player table: 0 QB, 1 HB, 2 FB, 3 WR, 4 TE, 5 LT, 6 LG, 7 C, 8 RG, 9 RT,
10 LE, 11 RE, 12 DT, 13 LOLB, 14 MLB, 15 ROLB, 16 CB, 17 FS, 18 SS, 19 K, 20 P. The default last names
(`CB #7`, `ROLB #54`, `RG #70`) agree with this numbering. Depth-chart slots (`DCHT`) also use higher
values for kick and punt returners and similar roles.
