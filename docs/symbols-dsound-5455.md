# NCAA Football 2004 (XDK 5455) — DSOUND symbol map

Research note for the static recompilation. Scope: the statically linked DSOUND
library in `assets/default.xbe` (DSOUND section, guest vaddr `0x30C2C0..0x332540`,
raw `0x2FA000`), and the data symbols `DSound_StreamVtable` /
`DSound_StreamVtable2`. No config, source or generated file was modified.

## How the addresses were established

The game has no `.XTLID` export for the DSOUND library (the section exists, but
its ids stop at `0x20171`; none of the `0xB0xxx` DSOUND ids are present), so
every DSOUND name had to be recovered from code. Three independent channels
were used:

1. **5233/5558 signature records.** `sdk/xdk/5233/signatures.toml` carries
   `len`, `ret`, `k` and a two-level `calls` tree measured from The Sims (XDK
   5233); `sdk/xdk/5558/signatures.toml` carries the same for XDK 5558.
   `calls` is a tree of *callee lengths* (not call offsets): a callee is the
   extent of the called function up to the next known start, so it survives a
   rebuild far better than bytes. A 5455 function was accepted when its own
   extent, its `ret` value, its `k` set, and the lengths of its rel32 callees
   (and those callees' callees) matched the reference tree.
2. **5455 function extents and constants.** Function starts are the 21,585
   entries in `generated/game/x86_func_mapping.cpp`. `out/analysis/game.exe`
   is a flat PE (guest vaddr == PE VMA); `objdump -d` was used for the bodies.
   The common first callee `0x30C5A2` (0x1E bytes) is the DirectSound API lock
   / thread check, and appears as the first leaf in nearly every API signature.
3. **Game call sites.** `out/analysis/game.exe` `.text` calls into
   DSOUND were decoded and cross-checked against argument setup (for example
   `DirectSoundCreate(NULL, &g_pDS, NULL)` at `0x2D1070`).

Confidence:

* **proven** — 5455 extent + `ret` + callee-length tree match a 5233 or 5558
  record, or the object construction / call site / field offsets make the
  identity unambiguous.
* **likely** — strong structural or documented-field evidence, but no exact
  cross-version byte/chain proof.
* **unproven** — only candidates (multiple byte-identical wrappers, missing
  signature, or a 5-byte thunk whose target cannot be ordered).

## Table

The `5233 ref` column is the proven address in
`reference/sims1-recomp/config/game.toml`; `—` means that build did not name
the function. The `5558 len` column is `len` from
`sdk/xdk/5558/signatures.toml`; `—` means no length record.

| name | 5455 address | how found | confidence | 5233 ref address | 5558 ref len |
|---|---|---|---|---|---|
| `CDirectSoundStream_AddRef` | `0x30D9CE` | len 0x47 ret 4, one rel32 callee 0x1E, k 0x80004005; exact 5233/5558 | proven | 0x1B5C0F | 0x47 |
| `CDirectSoundStream_Discontinuity` | `0x30DACA` | len 0x4D ret 4, lock 0x1E; exact 5233/5558 len | proven | 0x1B5D0B | 0x4D |
| `CDirectSoundStream_Flush` | `0x30DB17` | len 0x4B ret 4, lock 0x1E + 0xD5 setter (5558 0xE1) | proven | 0x1B5D58 | 0x4B |
| `CDirectSoundStream_FlushEx` | `0x30DCD4` | len 0x6A ret 16, callees 0x1E/0x39/0xD5 (5558 0xE1) | proven | 0x1B5EBC | 0x6A |
| `CDirectSoundStream_GetInfo` | `0x30DA63` | len 0x67 ret 8, lock 0x1E; exact outer len; follows Release in 5233 order | proven | 0x1B5CA4 | 0x67 |
| `CDirectSoundStream_GetStatus` | `0x30DB62` | len 0x51 ret 8, callees 0x1E/0x5A exact 5558 | proven | 0x1B5DA3 | 0x51 |
| `CDirectSoundStream_Pause` | `0x30DC2A` | len 0x51 ret 8, callees 0x1E/0x8E exact 5558 | proven | 0x1B5E6B | 0x51 |
| `CDirectSoundStream_Process` | `0x30DBB3` | len 0x77 ret 12, callees 0x1E/0x5A/0xCE exact 5558, k 0x80004005+0x88780032 | proven | 0x1B5DF4 | 0x77 |
| `CDirectSoundStream_Release` | `0x30DA15` | len 0x4E ret 4, callees 0x1E/0x21 (5233 0x23), k 0x80004005 | proven | 0x1B5C56 | 0x4E |
| `CDirectSoundStream_SetFilter` | `—` | no exact proof; candidates 0x30E623 (helper 0x30D150), 0x30E675 (0x30D163), 0x30E6C7 (0x30D176) - all 0x52/ret 8/1E+0x13 | unproven | — | 0x52 |
| `CDirectSoundStream_SetFormat` | `0x3112A4` | outer len 0x52 ret 8, callees 0x1E + 0x44 helper (0x310E48); exact 5558 SetFormat chain; buffer twin 0x311256/0x3112F6 | proven | — | 0x52 |
| `CDirectSoundStream_SetFrequency` | `0x3102F5` | outer len 0x52 ret 8, callees 0x1E + 0x24 helper (0x30F6B5) whose callees are 0x4A/0x19; exact 5558 SetFrequency chain | proven | — | 0x52 |
| `CDirectSoundStream_SetHeadroom` | `0x30E719` | outer len 0x52 ret 8, callees 0x1E + 0x23 helper (0x30D189) whose callee is 0x98; exact 5558 SetHeadroom chain | proven | — | 0x52 |
| `CDirectSoundStream_SetI3DL2Source` | `0x3108A4` | outer len 0x56 ret 12, callees 0x1E + 0xCA helper (0x30FB63) whose callee is 0x11; exact 5558 SetI3DL2Source chain | proven | — | 0x56 |
| `CDirectSoundStream_SetMaxDistance` | `0x31055C` | outer len 0x5A ret 12, callees 0x1E + 0x33 helper 0x30F94A which writes +0x3C and sets flag 0x20 (maximum distance); 5558 chain matches | proven | — | 0x5A |
| `CDirectSoundStream_SetMinDistance` | `0x3105B6` | outer len 0x5A ret 12, callees 0x1E + 0x33 helper 0x30F97D which writes +0x38 and sets flag 0x20 (minimum distance); 5558 chain len 0x5A/0x33/0x11 matches | proven | — | 0x5A |
| `CDirectSoundStream_SetMixBins` | `0x310399` | outer len 0x52 ret 8, callees 0x1E + 0x1D helper (0x30F72D) whose callees are 0xCB/0xC1; exact 5558 SetMixBins chain | proven | 0x1B608A | 0x52 |
| `CDirectSoundStream_SetMixBinVolumes` | `0x30E76B` | outer len 0x52 ret 8, callees 0x1E + 0x1D helper (0x30D1AC) with nested 0x25/0x98; exact 5558 SetMixBinVolumes chain | proven | 0x1B60DC | 0x52 |
| `CDirectSoundStream_SetPosition` | `0x310666` | outer len 0x6B ret 20, callees 0x1E + 0x52 helper 0x30F9E3 which writes object fields +0x08/+0x0C/+0x10 and sets flag bit 0x01 (DS3DBUFFER position); 5558 chain len 0x6B/0x52/0x11 matches | proven | — | 0x6B |
| `CDirectSoundStream_SetVelocity` | `0x3106D1` | outer len 0x6B ret 20, callees 0x1E + 0x52 helper 0x30FA35 which writes +0x14/+0x18/+0x1C and sets flag bit 0x02 (DS3DBUFFER velocity); 5558 chain matches | proven | — | 0x6B |
| `CDirectSoundStream_SetVolume` | `0x30E5D1` | outer len 0x52 ret 8, callees 0x1E + 0x1C helper (0x30D134) whose callee is 0x98; exact 5558 SetVolume chain | proven | 0x1B6038 | 0x52 |
| `DirectSoundCreate` | `0x31213F` | len 0x47 + ret 12 + callee lengths 0x1E/0x6D with subcalls 0x15/0x11/0x1D/0x139 all exact; .text call site 0x2D1070 (0,&pDS,0) | proven | 0x1B7080 | 0x47 |
| `DirectSoundCreateBuffer` | `0x312186` | len 0x57 + ret 8 + callees 0x1E/0x6D/0x9C exact; .text call site 0x2D0863 | proven | — | 0x57 |
| `DirectSoundCreateStream` | `0x3121DD` | len 0x57 + ret 8 + callees 0x1E/0x6D/0x91 exact | proven | 0x1B70C7 | 0x57 |
| `DirectSoundDoWork` | `0x30ED6E` | len 0x29 + ret 0 + callees 0x1E/0x31 exact | proven | 0x1B62A5 | 0x29 |
| `DirectSoundUseFullHRTF` | — | one of four 0x1F wrappers 0x30C798/0x30C7B7/0x30C7D6/0x30C7F5; 5558 hashes identical; XTLID absent in this XBE | unproven | — | 0x1F |
| `DirectSoundUseLightHRTF` | — | one of four 0x1F wrappers; cannot distinguish from FullHRTF | unproven | — | 0x1F |
| `DSound_StreamVtable` | `0x35FC60` | stored at [stream] by constructor 0x31B8FF (0x31B91A); vtable[0]=0x31B92D AddRef len 0x47, vtable[1]=0x31B974 Release len 0x4E (5233/5558 exact) | proven | — | — |
| `DSound_StreamVtable2` | `0x35FC54` | stored at [stream+4] by constructor 0x31B8FF (0x31B920); secondary vtable holds adjustor thunks 0x31B9C7/0x31B9D1 | proven | — | — |
| `IDirectSoundBuffer_GetCurrentPosition` | `0x30EC19` | len 0x20 ret 12; calls 0x30D7A0 (0x55) -> 0x1E + 0xDF; exact 5558 chain | proven | — | 0x20 |
| `IDirectSoundBuffer_GetStatus` | `0x30EBFD` | len 0x1C ret 8; calls 0x30D6CA (0x51) -> 0x1E + 0x42; exact 5558 | proven | 0x1B625D | 0x1C |
| `IDirectSoundBuffer_Lock` | `0x30EC55` | len 0x30 ret 32; calls 0x30D7F5 (0xE2) -> 0x1E + 0x55; exact 5558 chain | proven | — | 0x30 |
| `IDirectSoundBuffer_Pause` | `0x30EB9D` | len 0x1C ret 8; calls 0x30D620 (0x51) -> 0x1E + 0x73; exact 5558 | proven | 0x1B6221 | 0x1C |
| `IDirectSoundBuffer_Play` | `0x30EB19` | len 0x24 ret 16; subtracts 0x1C and calls 0x30D4CE (0x51) -> 0x1E + 0xB0; .text call sites push (buf,0,0,flags) | proven | 0x1B61C1 | 0x24 |
| `IDirectSoundBuffer_PlayEx` | `0x30EB3D` | len 0x24 ret 16; calls 0x30D51F (0x59) -> 0x1E + 0x39; exact 5558 PlayEx chain | proven | 0x1B61E5 | 0x24 |
| `IDirectSoundBuffer_Release` | `0x30C746` | len 0x16 ret 4; subtracts 0x1C and calls vtable slot 8; 4 .text call sites | proven | 0x1B54F7 | 0x16 |
| `IDirectSoundBuffer_SetAllParameters` | `0x31094E` | len 0x20 ret 12; calls 0x30FE1E (0x52) -> 0x1E + 0x138; exact 5558 SetAllParameters chain | proven | — | 0x20 |
| `IDirectSoundBuffer_SetBufferData` | `0x311312` | len 0x20 ret 12; calls 0x310F28 (0xAE) -> 0x1E/0x31/0x8C/0x1A exact 5558; .text call sites | proven | 0x1B6BA0 | 0x20 |
| `IDirectSoundBuffer_SetCurrentPosition` | `0x30EC39` | len 0x1C ret 8; calls 0x30D8D7 (0x51) -> 0x1E + 0xF6; exact 5558 chain | proven | — | 0x1C |
| `IDirectSoundBuffer_SetFilter` | `0x30EA8D` | len 0x1C ret 8; calls 0x30E35D (0x4E) -> 0x1E + 0x13; exact 5558 SetFilter chain | proven | — | 0x1C |
| `IDirectSoundBuffer_SetFormat` | `0x3112F6` | len 0x1C ret 8; calls 0x311256 (0x4E) -> 0x1E + 0x44 (0x310E48); exact 5558 SetFormat chain | proven | 0x1B66BE | 0x1C |
| `IDirectSoundBuffer_SetFrequency` | `0x3108FA` | len 0x1C ret 8; calls 0x30FD34 (0x4E) -> 0x1E + 0x24; exact 5558 SetFrequency chain; .text call site 0x2D18E4 | proven | 0x1B66DA | 0x1C |
| `IDirectSoundBuffer_SetHeadroom` | `0x30EAE1` | len 0x1C ret 8; calls 0x30E447 (0x4E) -> 0x1E + 0x23; exact 5558 SetHeadroom chain | proven | — | 0x1C |
| `IDirectSoundBuffer_SetI3DL2Source` | `0x310B49` | len 0x20 ret 12; calls 0x3102A3 (0x52) -> 0x1E + 0xCA; exact 5558 SetI3DL2Source chain | proven | — | 0x20 |
| `IDirectSoundBuffer_SetLoopRegion` | `0x30EBDD` | len 0x20 ret 12; calls 0x30D71B (0x85) -> 0x1E + 0x1E; exact 5558 | proven | 0x1B623D | 0x20 |
| `IDirectSoundBuffer_SetMaxDistance` | `0x3109E7` | len 0x24 ret 12; calls 0x30FF7F (0x56) -> 0x30F94A which writes +0x3C, flag 0x20 (maximum distance); 5558 chain matches | proven | — | 0x24 |
| `IDirectSoundBuffer_SetMinDistance` | `0x310A0B` | len 0x24 ret 12; calls 0x30FFD5 (0x56) -> 0x30F97D which writes +0x38, flag 0x20 (minimum distance); 5558 chain 0x24/0x56/0x33 matches | proven | — | 0x24 |
| `IDirectSoundBuffer_SetMixBins` | `0x310932` | len 0x1C ret 8; calls 0x30FDD0 (0x4E) -> 0x1E + 0x1D helper 0x30F72D -> 0xCB/0xC1; exact 5558 SetMixBins chain; .text call site 0x2D08D6 | proven | 0x1B6189 | 0x1C |
| `IDirectSoundBuffer_SetMixBinVolumes` | `0x30EAFD` | len 0x1C ret 8; calls 0x30E495 (0x4E) -> 0x1E + 0x1D (0x30D1AC); exact 5558 SetMixBinVolumes chain | proven | 0x1B61A5 | 0x1C |
| `IDirectSoundBuffer_SetNotificationPositions` | `—` | no 5233/5558 signature; candidates 0x30EC85/0x30E9E7 not separable | unproven | — | — |
| `IDirectSoundBuffer_SetOutputBuffer` | `0x310916` | len 0x1C ret 8; calls 0x30FD82 (0x4E) -> 0x1E + 0x54; exact 5558 SetOutputBuffer chain | proven | — | 0x1C |
| `IDirectSoundBuffer_SetPlayRegion` | `0x310B69` | len 0x20 ret 12; calls 0x30FC84 (0x80) -> 0x1E/0x24/0x4B; exact 5558 SetPlayRegion chain | proven | 0x1B66F6 | 0x20 |
| `IDirectSoundBuffer_SetPosition` | `0x310A4F` | len 0x35 ret 20; calls 0x31007D (0x67) -> 0x30F9E3 which writes +0x08/+0x0C/+0x10, flag 0x01 (position); 5558 chain 0x35/0x67/0x52 matches | proven | — | 0x35 |
| `IDirectSoundBuffer_SetRolloffCurve` | `0x31096E` | len 0x24 ret 16; calls 0x30FE70 (0x56) -> 0x30F882 (0x43); 5558 chain 0x24/0x56/[0x1E,0x43] matches | proven | — | 0x24 |
| `IDirectSoundBuffer_SetVelocity` | `0x310A84` | len 0x35 ret 20; calls 0x3100E4 (0x67) -> 0x30FA35 which writes +0x14/+0x18/+0x1C, flag 0x02 (velocity); 5558 chain matches | proven | — | 0x35 |
| `IDirectSoundBuffer_SetVolume` | `0x30EA55` | len 0x1C ret 8; subtracts 0x1C and calls 0x30E2C1 (0x4E) which calls 0x1E + 0x1C helper; .text call sites 0x2D0B2A, 0x2D13D6 | proven | 0x1B616D | 0x1C |
| `IDirectSoundBuffer_Stop` | `0x30EB61` | len 0x18 ret 4; calls 0x30D578 (0x4F) -> 0x1E + 0x90; .text push (buf) | proven | 0x1B6209 | 0x18 |
| `IDirectSoundBuffer_StopEx` | `0x30EB79` | len 0x24 ret 16; calls 0x30D5C7 (0x59) -> 0x1E + 0x39; 5558 StopEx == PlayEx body, cannot separate from 0x30EBB9 | likely | — | 0x24 |
| `IDirectSoundBuffer_Unlock` | `—` | 5558 len 5 hash 0x94773B53804784A; no 5455 5-byte function matches | unproven | — | 0x5 |
| `IDirectSound_CommitDeferredSettings` | `0x311814` | len 0x18 ret 4, callee 0x9A (0x3113E7) whose six nested lengths are 0x1E/0x25/0x240/0xB7/0x1E/0x11; 5558 has the same multiset with the last two in the other order | proven | — | 0x18 |
| `IDirectSound_CommitEffectData` | `0x30E93F` | len 0x18 ret 4, callee 0x50 (0x30CCB6) nested 0x1E/0x65 exact 5558 | proven | — | 0x18 |
| `IDirectSound_CreateSoundBuffer` | `0x311DF1` | len 0x24 ret 16, callee 0x9C (0x31182C) whose nested 0x1E/0x11/0x18/0xE7 match 5558 exactly; .text call site 0x2D0A95 | proven | 0x1B6EB6 | 0x24 |
| `IDirectSound_DownloadEffectsImage` | `0x30E8C7` | len 0x27 ret 20, callee 0x64 (0x30CB91) nested 0x1E/0x22/0x2F exact; .text call site 0x2D109C | proven | 0x1B612E | 0x27 |
| `IDirectSound_EnableHeadphones` | `0x30E957` | len 0x1C ret 8, callee 0x11B (0x30CEF1) nested 0x1E/0x59 exact 5558 | proven | — | 0x1C |
| `IDirectSound_GetCaps` | `—` | no 5233/5558 signature and no XTLID export | unproven | — | — |
| `IDirectSound_GetEffectData` | `0x30E8EE` | len 0x27 ret 20, callee 0x5F (0x30CC57) nested 0x1E/0x3A exact 5558 | proven | — | 0x27 |
| `IDirectSound_GetOutputLevels` | `0x30E9AF` | len 0x20 ret 12, callee 0x46 (0x30CD74) with no rel32 subcalls; exact 5558 | proven | — | 0x20 |
| `IDirectSound_GetSpeakerConfig` | `0x30E8AB` | len 0x1C ret 8, callee 0x4D (0x30CB44) nested 0x1E; exact 5558 | proven | — | 0x1C |
| `IDirectSound_Release` | `0x30C710` | len 0x16 ret 4; interface helper subtracts 8 and calls vtable slot 8; .text shutdown call site 0x2D1249 on pDS | proven | 0x1B54E1 | 0x16 |
| `IDirectSound_SetAllParameters` | `0x311E39` | len 0x20 ret 12, callee 0xE5 (0x311959) which parses fields 0x40..0x70 of DS3DLISTENER (the full listener layout) | proven | — | — |
| `IDirectSound_SetDistanceFactor` | `0x311E59` | len 0x24 ret 12, same 0x5F/0x1E+0x9A chain as 5558; helper writes listener field 0x68, the DS3DLISTENER distance slot (position 0x38, velocity 0x44, orientation 0x50..0x60, distance 0x68, rolloff 0x6C, doppler 0x70) | proven | — | 0x24 |
| `IDirectSound_SetDopplerFactor` | `0x311E7D` | len 0x24 ret 12, same chain; helper writes field 0x70, the DS3DLISTENER doppler slot after distance 0x68 and rolloff 0x6C | proven | — | 0x24 |
| `IDirectSound_SetEffectData` | `0x30E915` | len 0x2A ret 24, callee 0x62 (0x30CBF5) nested 0x1E/0xA9 exact 5558 | proven | — | 0x2A |
| `IDirectSound_SetI3DL2Listener` | `0x311F79` | len 0x20 ret 12, callee 0x108 (0x311CCE) nested 0x1E/0x9A exact 5558; .text call site 0x2D3C4C | proven | — | 0x20 |
| `IDirectSound_SetMixBinHeadroom` | `0x30E973` | len 0x20 ret 12, callee 0x5F (0x30CD06) nested 0x1E/0x45 exact 5558 | proven | — | 0x20 |
| `IDirectSound_SetOrientation` | `0x311EA1` | len 0x4A ret 32; calls 0x311B5B which writes six floats at +0x50..+0x60 (front/top orientation); 5558 chain 0x4A/0x8D/[0x1E,0x9A] matches | proven | — | 0x4A |
| `IDirectSound_SetPosition` | `0x311EEB` | len 0x35 ret 20; calls 0x311BE8 which writes listener fields +0x38/+0x3C/+0x40 and sets flag bit 0x01; 5558 chain 0x35/0x73/[0x1E,0x9A] matches | proven | — | 0x35 |
| `IDirectSound_SetRolloffFactor` | `0x311F20` | len 0x24 ret 12, same chain; helper writes field 0x6C, the DS3DLISTENER rolloff slot | proven | — | 0x24 |
| `IDirectSound_SetVelocity` | `0x311F44` | len 0x35 ret 20; calls 0x311C5B which writes +0x44/+0x48/+0x4C and sets flag bit 0x02; 5558 chain matches | proven | — | 0x35 |
| `IDirectSoundStream_SetEG` | — | 5558 len 5 hash 0xF0B021A3BCECC812 = masked jmp rel32; five-byte thunk group 0x30ECDD..0x30ECFB; nth=1 candidate 0x30ECE2 -> 0x30E57F | unproven | — | 0x5 |
| `IDirectSound_SynchPlayback` | `0x30E9CF` | len 0x18 ret 4, callee 0x4D (0x30CDBA) nested 0x1E/0x13F exact 5558 | proven | 0x1B6155 | 0x18 |
| `XAudioDownloadEffectsImage` | `0x30ED97` | len 0x202 + ret 16 + constants 0xFFFF,0x7FF8FFF2,0x80070000,0x8007000E,0x88780032 | proven | — | 0x202 |

## DirectSoundCreate — exact evidence

The 5233 record is:

```
DirectSoundCreate = {sec = "DSOUND", len = 0x47, ret = 12,
  calls = [[0x1E, ...], [0x6D, ..., [[0x15,...],[0x11,...],[0x1D,...],[0x139,...]]]]}
```

`0x31213F` reproduces all of it exactly: the same length (0x47), the same stack-pop count (12),
and the same two direct callees in order: a lock helper of length 0x1E at `0x30C5A2`, then
`0x3120D2` of length 0x6D. It stores `object + 8` through the out-pointer argument, the
same way the reference record does.

The second callee `0x3120D2` has extent 0x6D and calls, in order,
`0x30E1FC` (0x15), `0x30C319` (0x11), `0x30CA3A` (0x1D) and `0x311F99`
(0x139) — exactly the four subcallee lengths of the 5233/5558 record. The
`0x311F99` path is the CDirectSound constructor that programs the APU:
it allocates with the `'DSob'`/`0x626F5344` pool tag and writes APU MMIO
(`0xFE801100`, `0xFE801104`, ...). This is the same path as the current boot
fault: `runlogs/boot9.txt` reports guest fault `FE801100`, with stack values
`0x312120` (inside `0x3120D2`), `0x312156` (inside `DirectSoundCreate`) and
`0x30C329`, and `edi=0x7FF8FFF2`, a constant of that constructor.

The global call site is unambiguous:

```
2d1069: push   esi              ; NULL
2d106a: push   0x438c0c         ; &g_pDirectSound
2d106f: push   esi              ; NULL
2d1070: call   0x31213f
```

After the call the game loads `g_pDirectSound` from `0x438C0C` and passes it
to the rest of the DSOUND API. The `+8` in the out-pointer write is also
consistent with `IDirectSound_Release` (`0x30C710`, below), which subtracts 8
before dispatching to the object's vtable.

DirectSoundCreateBuffer (`0x312186`) and DirectSoundCreateStream (`0x3121DD`)
use the same 0x6D helper and then call the buffer creator `0x31182C` (0x9C) or
the stream creator `0x3118C8` (0x91):

```
312186: ... call 0x3120d2 ; len 0x57, ret 8
3121b4: call 0x31182c     ; 0x9C -> nested 0x1E/0x11/0x18/0xE7
3121dd: ... call 0x3120d2 ; len 0x57, ret 8
31220b: call 0x3118c8     ; 0x91 -> nested 0x1E/0x11/0x25/0xAA
```

These match the 5558 `DirectSoundCreateBuffer`/`DirectSoundCreateStream`
records exactly, including the nested callee lengths. `0x312186` is called
from `.text` at `0x2D0863` with `(pcDSBufferDesc, ppDSBuffer)`.

## The two CDirectSoundStream vtables

`DSound_StreamVtable` and `DSound_StreamVtable2` are proven from the
constructor at `0x31B8FF`:

```
31b91a: mov DWORD PTR [eax],0x35fc60
31b920: mov DWORD PTR [eax+0x4],0x35fc54
```

Therefore, using the layout offsets 0 and 4 required by the HLE:

* `DSound_StreamVtable`  = **0x35FC60** (stored at `[stream]`)
* `DSound_StreamVtable2` = **0x35FC54** (stored at `[stream+4]`)

The `.rdata` contents confirm the class:

```
0x35FC60: 0x31B92D 0x31B974 0x31B5B9 0x31B612 0x31B65A ...
0x35FC54: 0x2DE0F0 0x31B9C7 0x31B9D1
```

`0x31B92D` is `CDirectSoundStream_AddRef` (len 0x47, ret 4, k 0x80004005) and
`0x31B974` is `CDirectSoundStream_Release` (len 0x4E, ret 4); both lengths and
the `0x80004005` failure constant match the 5233/5558 records exactly. The
secondary table at `0x35FC54` holds the adjustor thunks `0x31B9C7` /
`0x31B9D1`, which subtract 4 and jump to those two methods. The 5233 data
addresses are `DSound_StreamVtable = 0x2004C4` and
`DSound_StreamVtable2 = 0x2004B8`, i.e. the higher address is the primary
vtable and the lower is the secondary one — the same ordering as
`0x35FC60` / `0x35FC54`.

The other two vtable pairs in the image are **not** the stream vtable:

* `0x35FBF0` / `0x35FBE4` (constructor `0x31AE35`): AddRef `0x31AE56` is only
  0x0D bytes; neither it nor its Release matches the 0x47/0x4E stream records.
* `0x35FC2C` / `0x35FC20` (constructor `0x31B274`): same, AddRef is 0x0D/0x10.

Only the `0x35FC60` pair has the 0x47-byte AddRef and the 0x4E-byte Release
with the `0x80004005` lock pattern.

**Implementation methods vs public API.** The table's `CDirectSoundStream_*`
addresses are the public API entry points (the same source block as the 5233
config). The stream object's virtual methods live in the `0x35FC60` table and
are different addresses: `[0] = 0x31B92D` (AddRef) and `[1] = 0x31B974`
(Release) are proven; the remaining slots are `0x31B5B9`, `0x31B612`,
`0x31B65A`, `0x31B9C2`, `0x31B82D`, `0x31B76E`, `0x31B7DB`, `0x31BA48`,
`0x31CC51` (unnamed here). A call made through `[stream]->vtbl` lands on those
implementation addresses, not on the public 0x30D9CE/0x30DA15 entry points.

## Notes on the public API block

The 5233 public API functions form one contiguous source block starting at
`IDirectSound_Release = 0x1B54E1` and ending at `DirectSoundCreateStream =
0x1B70C7`. The 5455 block is `0x30C710/0x30C746` (Release) followed by
`0x30D9CE .. 0x3121DD`, in the same source order:

```
0x30D9CE AddRef            0x30E5D1 SetVolume
0x30DA15 Release           0x30E719 SetHeadroom
0x30DA63 GetInfo           0x30E76B SetMixBinVolumes
0x30DACA Discontinuity     0x3102F5 SetFrequency
0x30DB17 Flush             0x310399 SetMixBins
0x30DB62 GetStatus         0x310666 SetPosition
0x30DBB3 Process           0x3106D1 SetVelocity
0x30DC2A Pause             0x31055C SetMaxDistance
0x30DCD4 FlushEx           0x3105B6 SetMinDistance
0x3112A4 SetFormat         0x3108A4 SetI3DL2Source
```

For `GetStatus`, `Process`, `Pause`, `FlushEx`, `SetVolume`, `SetHeadroom`,
`SetMixBinVolumes` and `SetFormat` the nested callee lengths also match the
5558 tree exactly. For `Discontinuity`, `Flush` and `GetInfo` the outer extent
and the `0x1E` lock pattern are exact and the position in the 5233 block is
fixed, but the second callee grew between builds (5233 `0x2F`/`0xE1`/`0x23`
versus 5455 `0x2D`/`0xD5`/`0x3F`); these three are accepted on outer extent +
block order + lock pattern, not on an exact nested tree.

The stream setters are split between two helper families because the stream
embeds both a basic buffer object (helpers `0x30D134`, `0x30D189`,
`0x30D1AC`) and a 3D buffer object (helpers `0x30F6B5`, `0x30F72D`,
`0x30F74A`, `0x30F8C5`, `0x30F94A`, `0x30F97D`, `0x30F9E3`, `0x30FA35`,
`0x30FB63`). The 3D assignments are proven by the field offsets each helper
writes:

| helper | writes | flag | meaning |
|---|---|---|---|
| `0x30F9E3` | `+0x08/+0x0C/+0x10` | bit 0x01 | position |
| `0x30FA35` | `+0x14/+0x18/+0x1C` | bit 0x02 | velocity |
| `0x30F8C5` | `+0x28/+0x2C/+0x30` | bit 0x08 | cone orientation |
| `0x30F94A` | `+0x3C` | bit 0x20 | maximum distance |
| `0x30F97D` | `+0x38` | bit 0x20 | minimum distance |
| `0x30F74A` | all fields | — | all parameters |
| `0x30FB63` | `+0x7E..+0xA0` | — | I3DL2 source |

The `.text` direct calls confirm the high-value runtime paths:
`DirectSoundCreate` (`0x2D1070`), `DirectSoundCreateBuffer` (`0x2D0863`),
`IDirectSound_CreateSoundBuffer` (`0x2D0A95`), `IDirectSound_DownloadEffectsImage`
(`0x2D109C`), `IDirectSoundBuffer_SetBufferData` (`0x2D5CF6`),
`IDirectSoundBuffer_SetMixBins` (`0x2D08D6`), `IDirectSoundBuffer_SetFrequency`
(`0x2D18E4`), `IDirectSoundBuffer_SetVolume` (`0x2D0B2A`, `0x2D13D6`),
`Play` (`0x2D0B4C`, `0x2D1833`), `Stop` (`0x2D0B79`, `0x2D12A6`, `0x2D17C6`),
`GetStatus` (`0x2D19E8`) and `IDirectSound_SetI3DL2Listener` (`0x2D3C4C`).

## Names that could not be resolved

These are marked unproven and should not be hooked until confirmed:

* **`DirectSoundUseFullHRTF` / `DirectSoundUseLightHRTF`.** Four consecutive
  0x1F-byte wrappers exist: `0x30C798`, `0x30C7B7`, `0x30C7D6`, `0x30C7F5`.
  They call four 0x6F-byte table installers (`0x314876`, `0x3148E5`,
  `0x314968`, `0x3149D7`), which set the global audio table at `0x332388`
  and a mode dword at `0x3323B0` to 3, 4, 1 and 2. The 5558 signatures for
  the two API names are byte-identical after address masking, this XBE does
  not export their `.XTLID` ids, and 5233 left both addresses 0. There is no
  5455-side proof which two wrappers are the flat API names. Candidate
  addresses are 0x30C798/0x30C7B7/0x30C7D6/0x30C7F5; none is claimed.
* **`CDirectSoundStream_SetFilter`.** Three 0x52-byte stream setters with the
  same `0x1E + 0x13` callee shape are candidates: `0x30E623` (helper
  `0x30D150`), `0x30E675` (`0x30D163`), `0x30E6C7` (`0x30D176`). The helpers
  parse different structures but none can be proven to be a filter from the
  5455 bytes alone.
* **`IDirectSound_GetCaps`.** No 5233 or 5558 signature record, no `.XTLID`
  id, and no overlapping call-site evidence.
* **`IDirectSoundBuffer_SetNotificationPositions`.** No 5233/5558 signature.
  `0x30EC85` (0x20/ret 12/callee 0x65) and `0x30E9E7` (0x24/ret 16) are
  possible attachment points but neither is proved.
* **`IDirectSoundBuffer_Unlock`.** The 5558 record is a 5-byte function with
  hash `0x94773B53804784A`; no 5-byte function in the 5455 DSOUND section
  reproduces that masked hash (the DirectSoundUnlock path may be a different
  thunk or the 5558 body differs). Left unresolved.
* **`IDirectSoundStream_SetEG`.** The 5558 record is a 5-byte `jmp rel32`
  (the masked hash `0xF0B021A3BCECC812` is exactly the hash of
  `E9 100 100 100 100`). The 5455 image has a run of such thunks at
  `0x30ECDD..0x30ECFB` (targets `0x30E5D1`, `0x30E57F`, `0x30E623`,
  `0x30E675`, `0x30E6C7`, `0x30E719`, `0x30E76B`); the 5558 `count=4,
  nth=1` seed suggests the second of a four-thunk group, i.e. `0x30ECE2`
  (target `0x30E57F`), but that is inference, not proof. Marked unproven.

## Reproducing the key checks

* `objdump -d -M intel --start-address=0x30c2c0 --stop-address=0x332540
  out/analysis/game.exe` gives the DSOUND listing used above.
* Function starts: `generated/game/x86_func_mapping.cpp` (1029 starts in the
  DSOUND range).
* 5233 names/addresses: `reference/sims1-recomp/config/game.toml` `[symbols]`.
* 5233/5558 `len`/`ret`/`k`/`calls`: `sdk/xdk/5233/signatures.toml`,
  `sdk/xdk/5558/signatures.toml`.
* The `.XTLID` section in this XBE was parsed directly (1520 bytes at vaddr
  `0x4A41A0`) and contains no DSOUND ids; it therefore cannot be used for
  these names.

## Historical post-boot identification (superseded)

The first pass mapped `IDirectSoundBuffer_SetFormat` at `0x3112F6` by its signature chain.
The later menu crash led to a mistaken reinterpretation of the base-interface thunk `0x30EAC5`
as SetFormat; the following disassembly is retained, but its former argument/handler labels
are not established:

(The thunk loads the interface pointer, adjusts it by -0x1C back to the object base, and
calls `0x30E3F9`, which reaches `0x30D176` and then `0x31869B`.)

With `0x30EAC5` unmapped, the guest body ran against a host-created voice whose `+0xC` handler
was NULL and faulted at guest `0x70`. The initial mapping called it SetFormat; that interpretation
is superseded by §10.103 of `status.md`: it is the SetFilter binding, while SetFormat is
`0x3112F6`. The current bindings are in `config/game.toml`.
