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
