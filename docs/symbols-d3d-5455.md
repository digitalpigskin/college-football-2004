# D3D public entry points — XDK 5455 (NCAA Football 2004)

Read-only analysis of `assets/default.xbe` / `out/analysis/game.exe`. Nothing was built, no
configuration or source was changed, and this is the only file written by this pass.

Image: title `0x45410035`, base `0x00010000`, `D3D` section `0x11000..0x33E30`, `.text`
`0x33E40..0x309A2C`. Guest virtual addresses are PE VMAs in the flat analysis image.

## 0. Result

- **33 of the 34 requested priority names are located**; the only missing one is
  `D3DDevice_EnableOverlay` (not linked into this build).
- The direct-call graph has **813 `call` sites to 116 D3D targets** (plus 31 tail `jmp`s to 5
  targets). It is ranked in Appendix A.
- All 30 complex render-state handlers (slots 136..165), all four texture-state setters, and the
  three render-state dispatchers are mapped in §3; no `SetRenderState_*`/`SetTextureState_*` name
  in the 5558 set is left unplaced.
- One conflict with the pre-existing pinned list: `D3DDevice_SetMaterial` is most likely
  `0x11370`, not `0x113C0`; see §6.1. `D3DDevice_SetRenderTarget` has no separate 5233-style
  wrapper in 5455; the public entry is the body at `0x12430` (§6.2).

## 1. Method

1. Parsed `/tmp/full.asm` (`objdump -d out/analysis/game.exe`), built a direct call graph from
   `.text` into the `D3D` section, and ranked the targets. The scan sees **813 direct `call`
   sites to 116 distinct D3D targets**, plus 31 direct `jmp` tail calls to 5 targets.
2. Took candidate function extents from `generated/game/x86_func_mapping.cpp`, then checked the
   body itself. The mapping also contains interior branch/loop targets (for example `0x14186` is
   in the middle of `D3DDevice_SetScissors`), so "span" below means the distance to the next real
   entry (the next `int3`-separated body or the next call destination used here), not merely the
   next mapping line.
3. Compared each body with the proven 5233 set (`reference/sims1-recomp/config/game.toml`,
   `sdk/xdk/5233/signatures.toml`, `docs/d3d8-core-symbols.md`,
   `docs/d3d8-state-symbols.md`) and the 5558 signatures (`sdk/xdk/5558/signatures.toml`).
   Substantial weight was given to: `ret imm`, fastcall register use, NV2A method tokens, CDevice
   offsets from the 5455 layout, allocation tags, and the title's own call sites.
4. Where the three builds differ (`5558` shifts CDevice by about `-0x418/-0x420` from 5455), the
   5455 offset itself was the deciding evidence.

Confidence:

- **proven** — body-level match: ABI, distinctive constants/layout offset, and (where applicable)
  length and title call sites all agree.
- **likely** — strong structural match, but one invariant is inferred or the name is not in the
  5233/5558 signature files.
- **unproven** — a guess, explicitly marked. Nothing in the main result tables is unproven except
  where stated.

## 2. Priority entry points

| Name | 5455 address | Confidence | Evidence (5455 body) | 5233 address | 5558 len |
|---|---:|---|---|---:|---:|
| `D3DDevice_SetRenderTarget` | `0x12430` | proven | `ret 8`; writes `[dev+0x15E4]` and `[dev+0x15E8]`; calls `0x1CEE0` and `0x11DA0`; title calls at `0x1F97A9`/`0x1F9D5B`, `Reset` calls at `0x12406`; body `0x12430..0x126A3` (`ret 8`), `0x274` equals 5558 `len`. **There is no separate 0x17-byte 5233-style wrapper in 5455**; `0x12430` is the public entry (5558-style body). | `0x192D60` (wrapper; body `0x190BE0`) | `0x274` |
| `D3DDevice_Begin` | `0x15D60` | proven | writes NV2A `0x417FC` plus flag `0x800`, ORs `0x800` into `[dev+8]`; `ret 4`; `0x35` bytes equals 5558 `len`; six title calls. | `0x195450` | `0x35` |
| `D3DDevice_End` | `0x15DA0` | proven | writes `0x417FC = 0`, clears `0xFFFFE7FF` in `[dev+8]`, `SetFence(1)` when bit `0x1000`; `ret 0`; `0x41` equals 5558 `len`. | `0x195490` | `0x41` |
| `D3DDevice_BeginPush` | `0x1B720` | proven | compares `push + count*4` with `threshold + 0x200`, calls `MakeRequestedSpace(max(count*4+0x204, size/2), max(...))`; `ret 4`; `0x44` equals 5558 `len`. | `0x192C30` | `0x44` |
| `D3DDevice_EndPush` | `0x1B210` | proven | `mov [D3D_pDevice], arg` (store into `CDevice_Push` at `dev+0`); `ret 4`; `0x10` vs 5558 `0xF`. | not linked | `0xF` |
| `D3DDevice_DrawVerticesUP` | `0x15540` | proven | emits `0x417FC` with flag `0x800`, splits at `>0x80` vertices, emits `0x40001818`, ends `ret 16`; span `0x165` equals 5558 `len`. | `0x194F00` | `0x165` |
| `D3DDevice_SetScissors` | `0x14050` | proven | emits `0x80200`, `0x402B4`, `0x402C0`, `0x402E0`; scales rects by `[dev+0x544]`/`[dev+0x548]`; reads viewport `dev+0xAC0`; stores rects at `dev+0x1760`, count/exclusive at `0x17E0`/`0x17E4`; `ret 12`; span `0x300` equals 5558 `len`. | `0x193A60` | `0x300` |
| `D3DDevice_Release` | `0x11510` | proven | reference count at `[dev+0x520]`; when 1 calls `0x1C9B0` (`CDevice_UnInit`), clears `D3D_pDevice`, and `rep stos` 0x820 dwords; otherwise decrements; `ret 0`; `0x37` equals 5558 `len`. | `0x192E90` | `0x37` |
| `D3DDevice_GetDepthStencilSurface2` | `0x12F30` | proven | reads `[dev+0x15E8]`, AddRefs through `0x14E20`, returns `eax`; `ret 0`; span `0x20` vs 5558 `0x1E`. | `0x193570` | `0x1E` |
| `D3DDevice_GetRenderTarget2` | `0x12F10` | proven | reads `[dev+0x15E4]`, AddRefs through `0x14E20`, returns `eax`; `ret 0`; span `0x20` vs 5558 `0x1A`. | not linked | `0x1A` |
| `D3DDevice_CreatePixelShader` | `0x19720` | proven | allocates `0xFC` bytes with tag `0x24800000`; `obj+0`/`obj+4 = 1`; definition pointer `obj+8 = obj+0xC`; copies `0x3C` dwords; returns `0x8007000E` on allocation failure; `ret 8`; body `0x19720..0x19768`, `0x48` equals 5558 `len`. | not linked | `0x48` |
| `D3DDevice_DeletePixelShader` | `0x19770` | proven | argument is the object pointer; `dec dword [obj]`; if zero and `[obj+4] != 0`, frees with tag `0x24800000`; `ret 4`; body `0x19770..0x1978D`, `0x1D` equals 5558 `len`. | not linked | `0x1D` |
| `D3DDevice_DeleteVertexShader` | `0x18F20` | proven | `obj = handle - 1`; `dec dword [obj]`; frees with tag `0x24800000`; `ret 4`; body `0x18F20..0x18F3B`, `0x1B` equals 5558 `len`. | `0x192160` | `0x1B` |
| `D3DDevice_LoadVertexShader` | `0x18C00` | proven | `BeginPush(n+2)`, emits `0x41E9C`, copies `n` program dwords from `obj+0x114`; `ret 8`; span `0x60` vs 5558 `0x54`. | `0x191F20` | `0x54` |
| `D3DDevice_SelectVertexShader` | `0x18CD0` | proven | stores object/handle at `[dev+0x37C]`/`[dev+0x380]`, ORs `0x1070` into dirty flags, pushes `0x81E94` and `0x41EA0`, stores `[dev+0x384]`; `ret 8`; span `0xA0` vs 5558 `0x9C`. | `0x191F80` | `0x9C` |
| `D3DDevice_SetLight` | `0x13180` | proven | allocates the light array with tag `0x24800000`, stride `0x90`, copies `0x1A` dwords, handles type and attenuation/path math; `ret 8`; span `0x2C0` vs 5558 `0x2B3`. | not linked | `0x2B3` |
| `D3DDevice_LightEnable` | `0x13440` | proven | bounds-checks `[dev+0x390]`, indexes the array pointer `[dev+0x38C]` with stride `0x90`, calls `SetLight 0x13180`; `ret 8`; span `0x160` vs 5558 `0x151`. | not linked | `0x151` |
| `D3DDevice_SetFlickerFilter` | `0x117C0` | proven | `AvSendTVEncoderOption([miniport 0x1808], 0xB, value, 0)`; caches at `0x30980`/`0x30978`; `ret 4`; body `0x117C0..0x11801`, `0x41` vs 5558 `0x42`. | `0x192F40` | `0x42` |
| `D3DDevice_SetSoftDisplayFilter` | `0x11820` | proven | same shape with option `0xE`; caches at `0x3097C`/`0x30974`; `ret 4`; body `0x11820..0x1186E`, `0x51` equals 5558 `len`. | `0x192F90` | `0x51` |
| `D3DDevice_PersistDisplay` | `0x14350` | likely | checks device refcount `0x520`; uses front buffer `[dev+0x15F8]`; calls `CopyRects 0x12BE0` and `KickOffAndWaitForIdle 0x1B770`; calls kernel ordinal `0xB2` (`MmPersistContiguousMemory`) with TRUE and `AvSetSavedDataAddress` ordinal 4; returns `0x80004005` on failure; `ret 0`; span `0x136` vs 5558 `0x12E`. | not linked | `0x12E` |
| `D3DDevice_EnableOverlay` | — | missing | No `0x8700`, `0x8704`, `0x8900`, `0x8910`, `0x8920`, `0x8928`, `0x8930` or `0x934` occurs in `0x11000..0x33E30`; only isolated `0x8100`/`0x8918` byte coincidences exist, not the contiguous PVIDEO register sequence. The 5558 body is `0x63` bytes of PVIDEO writes. Not linked in 5455. | not linked | `0x63` |
| `D3DDevice_SwitchTexture` | `0x114A0` | proven | fastcall body uses the secondary push pointer at `[0x31A60]`, checks `+0xC` against `[0x31A64]`, writes `ecx`, `edx` and the stack argument as a 3-dword packet, `ret 4`; span `0x30` equals 5558 `len`. Called once from `.text` at `0x21BF3D`. | not linked | `0x30` |
| `D3DDevice_FlushVertexCache` | `0x13B00` | proven | writes NV2A method `0x41710` with data 0; `ret 0`; span `0x27` equals 5558 `len`. | not linked | `0x27` |
| `D3DDevice_SetTile` | `0x13E30` | proven | exactly `call 0x1B770` (`KickOffAndWaitForIdle`) then `jmp 0x13D50` (`SetTileNoWait`); 10-byte body equals 5558 `len 0xA`. | not linked | `0xA` |
| `D3DDevice_BlockOnFence` | `0x11560` | proven | `push 4; push [esp+8]; call 0x1B450 (BlockOnTime); ret 4`; 15-byte body equals 5558 `len 0xF`. | not linked | `0xF` |
| `D3DDevice_InsertFence` | `0x11940` | proven | `push 0; call 0x1B3A0 (SetFence); ret`; 8-byte body equals 5558 `len 0x8`. | not linked | `0x8` |
| `D3DDevice_IsFencePending` | `0x1B160` | proven | fence pointer `[dev+0x30]`, clock `[dev+0x2C]`; tail is the 5558 signature `cmp/sbb/neg; ret 4`; span `0x20` vs `0x1E`. | not linked | `0x1E` |
| `CDevice_KickOff` | `0x1B270` | proven | `ecx = device`; push pointer `[dev+0x358]` when flag 4; miniport at `[dev+0x1808]`; NV2A ORs `0x10000` into `0x100410` and polls; DMA pointer `[dev+0x1800]`; copies swap count `0x2058` to `0x19C4` and `[dev+0x3C]` to `0x2020`; `ret 0`; span `0xC0` vs 5558 `0xB0`. | `0x192760` | `0xB0` |
| `D3D_BlockOnResource` | `0x1B790` | proven | `Common & 0x70000 == 0x50000` surface path, parent at `+0x14`, in-use test `0x14DA0`, `BlockOnTime(clock,2)` or `BlockOnTime(fence,0x10)`; `ret 4`; span `0x80` vs 5558 `0x78`. | `0x192CA0` | `0x78` |
| `D3D_BlockOnTime` | `0x1B450` | proven | compares clock `[dev+0x2C]`/fence, calls `SetFence(0)`, finds the ring entry (`0x1B010`), measures distance (`0x1AFA0`), calls callback `[dev+0x15DC]`, patches `0x40110`/`0x40100`, waits on event `dev+0x19AC`; `ret 8`; span `0x140` (5558 `0x166`, 5233 `0x136`). | `0x192960` | `0x166` |
| `D3D_KickOffAndWaitForIdle` | `0x1B770` | proven | `push 2; push [dev+0x2C]; call 0x1B450 (BlockOnTime); ret`; 11-byte body equals 5558 `len 0x11`. | `0x192C80` | `0x11` |
| `D3DResource_BlockUntilNotBusy` | `0x15020` | proven | 5-byte `jmp 0x1B790` (`D3D_BlockOnResource`); the 5558 function is the same 5-byte jump thunk. | not linked | `0x5` |
| `D3DDevice_SetVertexShaderConstant1Fast` | `0x186B0` | likely | writes `0x41EA4`, register (`ecx`), `0x100B80` and four dwords, **without** the `0x309A0` shadow mirror used by `SetVertexShaderConstant1` at `0x18650`; `ret 0`, fastcall `ecx/edx`; span `0x50` vs 5558 `0x49`. Not called from `.text`; the title uses the mirroring `0x18650`. | not linked | `0x49` |
| `D3DDevice_SetVertexShaderConstantNotInlineFast` | `0x187B0` | proven | writes `0x41EA4` and `0x400B80`, `ret 4`, fastcall `ecx/edx`; span `0xD0` equals 5558 `len 0xD0`. Called twice from `.text`. | `0x191D70` | `0xD0` |

## 3. Render-state and texture-state entry points

The 5455 state numbering is the same 5849 numbering used by 5233: `D3D_RenderState = 0x317C0`,
`D3D_DeferredTextureState = 0x315C0`. Each complex handler stores its argument at
`0x317C0 + 4*slot`; the slot is named in the evidence. This was checked independently against the
five constant-matcher anchors (`FogColor`, `CullMode`, `LineWidth`, `StencilEnable`,
`StencilFail`) and against `CullMode` writing slot 147 at `0x31A0C`. All 30 complex handlers
(slots 136..165), all four texture-state setters, and the three dispatchers are accounted for; no
`D3DDevice_SetRenderState_*` or `D3DDevice_SetTextureState_*` name in the 5558 signature set is
unplaced.

| 5455 address | Name | Confidence | Evidence | 5233 address | 5558 len |
|---:|---|---|---|---:|---:|
| `0x16250` | `D3DDevice_SetRenderState_PSTextureModes` | proven | stores its argument at `[dev+0x378]`, ORs `0x4000` into dirty flags, stores slot 136 (`0x319E0`); `ret 4`. | `0x18FC90` | `0x22` |
| `0x16280` | `D3DDevice_SetRenderState_Simple` | proven | fastcall `(ecx=method, edx=value)`; inline 8-byte push with `MakeSpace` fallback; `ret 0`. Already proven. | `0x18FCC0` | `0x27` |
| `0x162B0` | `D3DDevice_SetRenderStateNotInline` | proven | `(state, value)`; splits at 92 and 136 exactly as 5849/5233; calls `Simple` or the handler table; `ret 8`. Already proven. | `0x18FCF0` | `0x5D` |
| `0x167E0` | `D3DDevice_SetRenderState_EdgeAntiAlias` | proven | method `0x80320`; stores slot 151 (`0x31A1C`); `ret 4`; span `0x40` vs `0x32`. | `0x190020` | `0x32` |
| `0x16820` | `D3DDevice_SetRenderState_ShadowFunc` | proven | method `0x41E6C`, subtracts `0x200` from the value; stores slot 156 (`0x31A30`); `ret 4`; span `0x40` vs `0x35`. | `0x190060` | `0x35` |
| `0x16860` | `D3DDevice_SetRenderState_FogColor` | proven | method `0x402A8`, packs `0xFF00FF00`; stores slot 138 (`0x319E8`); `ret 4`; span `0x50` vs `0x4D`. Already proven. | `0x1900A0` | `0x4D` |
| `0x168B0` | `D3DDevice_SetRenderState_CullMode` | proven | methods `0x40308`/`0x4039C`; stores slot 147 (`0x31A0C`); `ret 4`; span `0x70` vs `0x68`. Already proven. | `0x1900F0` | `0x68` |
| `0x16920` | `D3DDevice_SetRenderState_FrontFace` | proven | method `0x403A0`, calls `CullMode 0x168B0`; stores slot 146 (`0x31A08`); `ret 4`. | `0x190160` | `0x3A` |
| `0x16960` | `D3DDevice_SetRenderState_NormalizeNormals` | proven | methods `0x403A4`, `0x200`; stores slot 142 (`0x319F8`); `ret 4`. | `0x1901A0` | `0x39` |
| `0x169A0` | `D3DDevice_SetRenderState_TextureFactor` | proven | method `0x400A60`, reads current pixel shader `[dev+0x36C]`; stores slot 148 (`0x31A10`); `ret 4`. | `0x1901E0` | `0x51` |
| `0x16A00` | `D3DDevice_SetRenderState_LineWidth` | proven | method `0x40380`, scales by `[dev+0x54C]`; stores slot 157 (`0x31A34`); `ret 4`; span `0x70` vs `0x65`. Already proven. | `0x190240` | `0x65` |
| `0x16A70` | `D3DDevice_SetRenderState_Dxt1NoiseEnable` | proven | methods `0x40110`/`0x40100`, tests render-target format table `0x26910` bit `0x3C == 0x20`, toggles `dev+8` bit 1; stores slot 159 (`0x31A3C`); `ret 4`. | `0x1902B0` | `0x77` |
| `0x16AF0` | `D3DDevice_SetRenderState_ZBias` | proven | converts the integer to float, negates, scales, sets states `0x4D..0x51` through `SetRenderStateNotInline`, stores slot 149 (`0x31A14`); `ret 4`. The 5233 table names this handler ZBias at `0x190330`. | `0x190330` (not a target name) | — |
| `0x16B70` | `D3DDevice_SetRenderState_LogicOp` | proven | methods `0x417BC`/`0x817BC`; stores slot 150 (`0x31A18`); `ret 4`; span `0x60` vs `0x52`. | `0x1903B0` | `0x52` |
| `0x16BD0` | `D3DDevice_SetRenderState_FillMode` | proven | method `0x8038C`, reads slots 141/140 and writes slot 139 (`0x319EC`); `ret 4`; span `0x50` vs `0x44`. | `0x190410` | `0x44` |
| `0x16C20` | `D3DDevice_SetRenderState_BackFillMode` | proven | method `0x8038C`, stores slot 140 (`0x319F0`); `ret 4`; span `0x60` vs `0x51`. | `0x190460` | `0x51` |
| `0x16C80` | `D3DDevice_SetRenderState_TwoSidedLighting` | proven | method `0x417C4`/`0x8038C`, mask `0x9000`; stores slot 141 (`0x319F4`); `ret 4`; span `0x80` vs `0x80`. Already proven. | `0x1904C0` | `0x80` |
| `0x16D00` | `D3DDevice_SetRenderState_VertexBlend` | proven | methods `0x40328`, `0x200`; stores slot 137 (`0x319E4`); `ret 4`; span `0x50` vs `0x41`. | `0x190530` | `0x41` |
| `0x16D50` | `D3DDevice_SetTextureState_TexCoordIndex` | proven | writes deferred state type 28 at `0x31630 + stage*0x80`, methods `0x41964`/`0xC03C`, magic `0x2400`/`0x2401`/`0x8511`/`0x8512`, dirty table `0x36548D + stage`; `ret 8`; span `0x110` vs `0x105`. | `0x190580` | `0x105` |
| `0x16E60` | `D3DDevice_SetTextureState_BumpEnv` | proven | writes deferred state at `0x315C0 + (stage*32+type)*4`, method base `0x41AD0`; `ret 12`; span `0x70` vs `0x63`. | `0x190690` | `0x63` |
| `0x16ED0` | `D3DDevice_SetTextureState_BorderColor` | proven | method base `0x41B24 + stage*0x40`, deferred slot at `0x31634 + stage*0x80` (type 29); `ret 8`; span `0x40` vs `0x3D`. | `0x190700` | `0x3D` |
| `0x16F10` | `D3DDevice_SetTextureState_ColorKeyColor` | proven | method base `0x40AE0 + stage*4`, deferred slot at `0x31638 + stage*0x80` (type 30); `ret 8`; span `0x40` vs `0x39`. | `0x190740` | `0x39` |
| `0x16F60` | `D3DDevice_SetTextureStageStateNotInline` | proven | dispatcher: `stage*32 + type`, type 12 ColorOp special case, types 28/29/30 and 22..27 routed to the four handlers above; `ret 12`. Already proven. | `0x190780` | `0xEC` |
| `0x17880` | `D3DDevice_SetRenderState_ZEnable` | proven | methods `0x4030C`/`0x41D78`, reads depth surface `[dev+0x15E8]`; stores slot 143 (`0x319FC`); `ret 4`; span `0x90` vs `0x8F`. | `0x191180` | `0x8F` |
| `0x17910` | `D3DDevice_SetRenderState_StencilEnable` | proven | methods `0x41D84`/`0x4032C`, reads depth `0x15E8` and slots 161/162; stores slot 144 (`0x31A00`); `ret 4`; span `0x90` vs `0x84`. Already proven. | `0x191210` | `0x84` |
| `0x179A0` | `D3DDevice_SetRenderState_StencilFail` | proven | methods `0x41D84`/`0x40370`, reads slots 161/162; stores slot 145 (`0x31A04`); `ret 4`; span `0x70` vs `0x6D`. Already proven. | `0x1912A0` | `0x6D` |
| `0x17A10` | `D3DDevice_SetRenderState_YuvEnable` | proven | stores slot 160 (`0x31A40`), then calls `0x172B0`; `ret 4`; span `0x30` vs `0x2B`. | `0x191310` | `0x2B` |
| `0x17A40` | `D3DDevice_SetRenderState_OcclusionCullEnable` | proven | method `0x41D84`, reads slots 160/162 and `0x1E00`; stores slot 161 (`0x31A44`); `ret 4`; span `0x70` vs `0x62`. | `0x191340` | `0x62` |
| `0x17AB0` | `D3DDevice_SetRenderState_StencilCullEnable` | proven | method `0x41D84`, reads slots 160/161; stores slot 162 (`0x31A48`); `ret 4`; span `0x70` vs `0x62`. | `0x1913B0` | `0x62` |
| `0x17B20` | `D3DDevice_SetRenderState_RopZCmpAlwaysRead` | proven | stores slot 163 (`0x31A4C`), calls shared setter `0x173B0`; `ret 4`; 17-byte 5558 shape. | `0x191420` | `0x11` |
| `0x17B40` | `D3DDevice_SetRenderState_RopZRead` | proven | stores slot 164 (`0x31A50`), calls `0x173B0`; `ret 4`; 17-byte 5558 shape. | `0x191440` | `0x11` |
| `0x17B60` | `D3DDevice_SetRenderState_DoNotCullUncompressed` | proven | stores slot 165 (`0x31A54`), calls `0x173B0`; `ret 4`; 17-byte 5558 shape. | `0x191460` | `0x11` |
| `0x17B80` | `D3DDevice_SetRenderState_MultiSampleMode` | proven | stores slot 154 (`0x31A28`); compares render target `0x15E4` with back buffer `0x15F4`, calls `0x17480`; `ret 4`; 5558 shape. | `0x191480` | `0x27` |
| `0x17BB0` | `D3DDevice_SetRenderState_MultiSampleRenderTargetMode` | proven | stores slot 155 (`0x31A2C`); same target/back-buffer compare and `0x17480`; `ret 4`; 5558 shape. | `0x1914C0` | `0x27` |
| `0x17BE0` | `D3DDevice_SetRenderState_MultiSampleAntiAlias` | proven | stores slot 152 (`0x31A20`), calls `0x18F40`, combines with slots 153/158 into method `0x41D7C`; `ret 4`; span `0x80` vs `0x72`. | `0x191500` | `0x72` |
| `0x17C60` | `D3DDevice_SetRenderState_MultiSampleMask` | proven | stores slot 153 (`0x31A24`), combines with slot 158 into method `0x41D7C`; `ret 4`; span `0x50` vs `0x50`. | `0x191580` | `0x50` |
| `0x17CB0` | `D3DDevice_SetRenderState_SampleAlpha` | proven | stores slot 158 (`0x31A38`), combines with slot 153 into method `0x41D7C`; `ret 4`; span `0x50` vs `0x4E`. | `0x1915D0` | `0x4E` |

## 4. Other D3D entry points identified (not in the priority list)

These are standard D3D8 entry points or public resource helpers present in 5455; the names marked
*likely* are inferred from the CDevice fields and the 5233/5558 runtime shape, not from a signature
record in `sdk/xdk/5558/signatures.toml` (that file does not carry these names).

| Name | 5455 address | Confidence | Evidence | 5233 | 5558 len |
|---|---:|---|---|---:|---:|
| `D3DDevice_GetTransform` | `0x112B0` | likely | copies 16 dwords from `dev + (0x21+type)*0x40` = `dev+0x840+type*64` to the output; `ret 8`; 16 title calls. | — | — |
| `D3DDevice_GetViewport` | `0x11330` | likely | copies 6 dwords from `dev+0xAC0`; `ret 4`; 6 title calls. | — | — |
| `D3DDevice_GetTexture` | `0x135A0` | likely | stage texture from `dev+0xB68[stage]`, AddRefs via `0x14E20`; `ret 4`; 3 title calls. | — | — |
| `D3DDevice_GetPalette` | `0x13780` | likely | stage palette from `dev+0xB78[stage]`, AddRefs via `0x14E20`; `ret 4`; 3 title calls. | — | — |
| `D3DDevice_SetMaterial` | `0x11370` | likely | copies 17 dwords to `dev+0xAE0` (front material), ORs `0x9000` into dirty flags; `ret 4`; title wrappers `0x21C3F0`/`0x21CD00` call it. See §6.1 for the conflicting `0x113C0` lookalike. | not linked | `0x30` |
| `D3DDevice_GetMaterial` | `0x113A0` | likely | copies 17 dwords from `dev+0xAE0` (the front material) to the output; `ret 4`. | — | — |
| `D3DDevice_GetLight` | `0x11420` | likely | copies `0x1A` dwords from `[dev+0x38C] + index*0x90`; `ret 8`. | — | — |
| `D3DDevice_SetVerticalBlankCallback` | `0x115F0` | likely | stores its argument at `[dev+0x1998]` (`CDevice_VBlankCallback`); `ret 4`; 2 title calls. | — | — |
| `D3DDevice_GetDisplayFieldStatus` | `0x13A40` | likely | reads `[dev+0x19BC]` (`DisplayFlags`), `[dev+0x19C8]` (`VBlankCount`) and `[dev+0x19D8]` (`Field`); `ret 4`. | — | — |
| `D3DResource_AddRef` | `0x14E20` | likely | increments the low 16-bit reference count, recurses to the parent for surfaces (Common `0x50000`); `ret 4`. Called by the two getters above and by `GetBackBuffer2`. | — | — |
| `D3DResource_Release` | `0x14E60` | likely | decrements the low 16-bit count; when the count is 1 and the resource is free, calls the destructor `0x14D00`; `ret 4`. 52 title calls — the most-called D3D target in `.text`. | — | — |
| `D3DDevice_BlockUntilIdle` | `0x11550` | proven | 5-byte `jmp 0x1B770` (`D3D_KickOffAndWaitForIdle`); 5233 has the same thunk at `0x192ED0`. | `0x192ED0` | — |
| `D3DDevice_KickPushBuffer` | `0x11570` | proven | `mov ecx, [0x31A58]; jmp 0x1B270` (`CDevice_KickOff`); 5233 has the same thunk at `0x192EE0`. | `0x192EE0` | — |
| `D3DDevice_SetTileNoWait` | `0x13D50` | likely | the tile body reached by `SetTile`; uses tile array `dev+0x16A0` and miniport `0x1808`, `ret 8`. | `0x1939A0` | — |

## 5. Verification of the previously identified list

All 44 names given in the task context were re-read at their 5455 addresses. The following were
confirmed unchanged by body, ABI and layout: `Direct3D_CreateDevice 0x256E0`,
`D3DDevice_Swap 0x25400`, `D3DDevice_Clear 0x15E60`, `D3DDevice_DrawVertices 0x157F0`,
`D3DDevice_DrawIndexedVertices 0x15890`, `D3DDevice_SetTexture 0x135D0`,
`D3DDevice_SetPalette 0x137B0`, `D3DDevice_SetIndices 0x13840`,
`D3DDevice_SetStreamSource 0x18AD0`, `D3DDevice_SetTransform 0x11190`,
`D3DDevice_SetViewport 0x12F50`, `D3DDevice_SetRenderState_Simple 0x16280`,
`D3DDevice_SetRenderStateNotInline 0x162B0`, `D3DDevice_SetTextureStageStateNotInline 0x16F60`,
`D3DDevice_SetScreenSpaceOffset 0x14490`, `D3DDevice_SetPixelShader 0x19BD0`,
`D3DDevice_SetVertexShader 0x19030`, `D3DDevice_SetShaderConstantMode 0x18DC0`,
`D3DDevice_SetVertexShaderConstant1 0x18650`, `D3DDevice_SetVertexShaderConstant4 0x18700`,
`D3DDevice_SetVertexShaderConstantNotInlineFast 0x187B0`,
`D3DDevice_SetRenderState_CullMode 0x168B0`, `D3DDevice_SetRenderState_FogColor 0x16860`,
`D3DDevice_SetRenderState_LineWidth 0x16A00`,
`D3DDevice_SetRenderState_StencilEnable 0x17910`,
`D3DDevice_SetRenderState_StencilFail 0x179A0`,
`D3DDevice_SetRenderState_TwoSidedLighting 0x16C80`,
`D3DDevice_SetPixelShaderConstant 0x19DD0`, `D3DDevice_CreateVertexShader 0x184F0`,
`D3DDevice_GetVertexShaderFunction 0x194B0`, `D3DDevice_InsertCallback 0x1B180`,
`D3DDevice_CopyRects 0x12BE0`, `D3DDevice_MakeSpace 0x1B710`,
`D3DDevice_BlockUntilVerticalBlank 0x11630`, `D3DDevice_Reset 0x12380`,
`D3DDevice_GetBackBuffer2 0x127D0`, `D3D_InitDefaultState 0x1BD50`,
`D3D_InternalAddRef 0x14DE0`, `D3D_InternalRelease 0x151E0`,
`D3DResource_IsBusy 0x14F40`, `D3D_SetFence 0x1B3A0`, `D3D_MakeRequestedSpace 0x1B590`,
`D3DDevice_SetGammaRamp 0x11070`.

The one address that needs a correction is `D3DDevice_SetMaterial`; see §6.

## 6. Corrections and conflicts

### 6.1 `D3DDevice_SetMaterial` is `0x11370`, not `0x113C0` (likely)

There are two byte-for-byte lookalikes in 5455:

- `0x11370`: `rep movsl` 17 dwords into `dev+0xAE0`, then ORs `0x9000` into the dirty flags.
- `0x113C0`: `rep movsl` 17 dwords into `dev+0xB24`, then ORs `0x9000` into the dirty flags.

Evidence that `0x11370` is the public front-material setter:

1. The title never calls `0x113C0`. It calls `0x11370` through two tiny title-side wrappers:
   `0x21C3F0` (`push eax; call 0x11370; xor eax,eax; ret`) and `0x21CD00`
   (`mov eax,[esp+4]; push eax; call 0x11370; ret`). The wrapper shape is exactly the
   one-argument `SetMaterial` call.
2. The lighting-state builder `0x20580` uses `dev+0xAE0` as the first material block and
   `dev+0xB24` as the second block only when TwoSidedLighting is non-zero. In D3D8 the public
   `SetMaterial` is the front/current material; `0xB24` is the back-face material.
3. The 5558 `D3DDevice_SetMaterial` has `k = {0xF00, 0x9000}` and `len = 0x30`. Every other
   CDevice field between `Transforms` and `SwapCount` shifts from 5558 to 5455 by about
   `-0x418/-0x420` (`0xF88 -> 0xB68`, `0x1A04 -> 0x15E4`, `0xEE0 -> 0xAC0`, ...); `0xF00 - 0x420
   = 0xAE0`, while `0xB24` would be `0xF44`, exactly the next 17-dword material block.

The existing `0x113C0` assignment therefore looks like a lookalike match on the shared `0x9000`
constant. It is probably an internal back-material setter. Marked **likely**, not proven, because
the 5558 binary is not in this tree; the semantic and offset evidence is strong but the name
`D3DDevice_SetBackMaterial` is not a standard D3D8 public entry point.

### 6.2 `D3DDevice_SetRenderTarget` has no separate wrapper in 5455

The task expected a 5233-style 2-argument wrapper (`0x192D60`, `len 0x17`) around the body
`0x190BE0`. In 5455 the body `0x12430` is the public entry (the 5558 shape, `ret 8`,
`len ≈ 0x274`): the title calls it directly with two arguments, and `Reset` calls it with
`([dev+0x15F4], [dev+0x1600])`. There is no other caller and no 0x17-byte thunk. Naming `0x12430`
is correct; do not create a synthetic wrapper.

### 6.3 `D3DDevice_Release` uses refcount `0x520`, not the seeded `0x4FC`

`0x11510` reads `[dev+0x520]`, compares with 1, calls `0x1C9B0`, clears `D3D_pDevice`, then
`rep stos` `0x820` dwords (the 5455 CDevice is `0x2080` bytes). The 5455 seed inherited
`0x4FC`/`0x810` from 5233; those are not 5455 values. `0x820` was already visible in
`Direct3D_CreateDevice 0x256E0`.

### 6.4 Stale constant sets in `sdk/xdk/5455/signatures.toml`

Some 5455 seed `k` lists are reference-build values, not measured here. Examples:
`D3DDevice_Release` (`0x4FC`, `0x810`), `D3D_BlockOnTime` (`0x15AC`, `0x196C`),
`D3DDevice_SetScissors` (`0x518`, `0x51C`, `0xA90`), `CDevice_KickOff` (`0x17C0`, `0x17C8`),
and `D3DDevice_SetFlickerFilter` (`0x1C28`). The measured 5455 values are `0x520`/`0x820`,
`0x15DC`/`0x19AC`, `0x544`/`0x548`/`0xAC0`, `0x1800`/`0x1808`, and `0x1808` respectively. This
does not affect the addresses above (they were read from the 5455 body), but it matters if the
constant matcher is rerun.

## 7. Still missing

- **`D3DDevice_EnableOverlay`** — not present in the 5455 `D3D` section. Its distinctive 5558
  PVIDEO constants (`0x8700`, `0x8704`, `0x8900`, `0x8910`, `0x8920`, `0x8928`, `0x8930`, `0x934`)
  do not occur anywhere in `0x11000..0x33E30`; `0x8100` and `0x8918` appear only as isolated byte
  coincidences, not as the contiguous sequence the 5558 body writes.
- No other name from the priority list is missing.
- The following title-called D3D targets are internal push-buffer/resource helpers and are **not**
  public D3D8 API names; they remain intentionally unnamed:
  `0x11580` (handle/table query), `0x13940`, `0x139E0` (texture-state helpers), `0x14A90`,
  `0x14AB0`, `0x14FF0` (resource/wrapper helpers), `0x15B90`, `0x15BD0`, `0x15CC0` (inline
  push-method writers; 21/36/35 title calls), `0x17D50`, `0x17E20`, `0x17E70`, `0x18890`,
  `0x188D0`, `0x18D70`, `0x1A0A0`, `0x1A170`, `0x1A1C0`, `0x1A250`, `0x1A2B0`, `0x238F0`,
  `0x23A30`, `0x23C40`, `0x23CD0`, `0x23D40`, `0x23DD0`, `0x24490`, `0x246A0`, `0x246C0`,
  `0x246F0`, `0x256C0`, `0x25790`, `0x25DA0`, `0x25DE0`.

## Appendix A — ranked `.text` → `D3D` call graph

Direct `call` sites from `.text` (`0x33E40..0x309A2C`) into `D3D` (`0x11000..0x33E30`), ranked by
call count. The 31 additional direct `jmp` tail calls are noted after the table. “internal” means
the body was inspected but no public D3D8 signature name was assigned.

| Calls | Target | Name / status |
|---:|---:|---|
| 52 | `0x14E60` | `D3DResource_Release` (likely) |
| 36 | `0x15BD0` | internal push-method writer |
| 35 | `0x15CC0` | internal push-method writer |
| 30 | `0x11190` | `D3DDevice_SetTransform` |
| 24 | `0x127D0` | `D3DDevice_GetBackBuffer2` |
| 21 | `0x15B90` | internal push-method writer |
| 16 | `0x112B0` | `D3DDevice_GetTransform` (likely) |
| 16 | `0x14FF0` | internal resource helper |
| 16 | `0x16280` | `D3DDevice_SetRenderState_Simple` |
| 16 | `0x18700` | `D3DDevice_SetVertexShaderConstant4` |
| 16 | `0x1A1C0` | internal lock helper (likely `D3DDevice_Lock`) |
| 14 | `0x18AD0` | `D3DDevice_SetStreamSource` |
| 13 | `0x19770` | `D3DDevice_DeletePixelShader` |
| 12 | `0x135D0` | `D3DDevice_SetTexture` |
| 12 | `0x19720` | `D3DDevice_CreatePixelShader` |
| 10 | `0x15E60` | `D3DDevice_Clear` |
| 9 | `0x14AB0` | internal wrapper |
| 9 | `0x168B0` | `D3DDevice_SetRenderState_CullMode` |
| 9 | `0x17880` | `D3DDevice_SetRenderState_ZEnable` |
| 9 | `0x17D50` | internal allocation/wrapper |
| 9 | `0x18650` | `D3DDevice_SetVertexShaderConstant1` |
| 9 | `0x1A2B0` | internal unlock helper (likely `D3DDevice_Unlock`) |
| 8 | `0x15890` | `D3DDevice_DrawIndexedVertices` |
| 8 | `0x167E0` | `D3DDevice_SetRenderState_EdgeAntiAlias` |
| 8 | `0x16820` | `D3DDevice_SetRenderState_ShadowFunc` |
| 8 | `0x16860` | `D3DDevice_SetRenderState_FogColor` |
| 8 | `0x16920` | `D3DDevice_SetRenderState_FrontFace` |
| 8 | `0x16960` | `D3DDevice_SetRenderState_NormalizeNormals` |
| 8 | `0x169A0` | `D3DDevice_SetRenderState_TextureFactor` |
| 8 | `0x16A00` | `D3DDevice_SetRenderState_LineWidth` |
| 8 | `0x16A70` | `D3DDevice_SetRenderState_Dxt1NoiseEnable` |
| 8 | `0x16AF0` | `D3DDevice_SetRenderState_ZBias` |
| 8 | `0x16B70` | `D3DDevice_SetRenderState_LogicOp` |
| 8 | `0x16BD0` | `D3DDevice_SetRenderState_FillMode` |
| 8 | `0x16C20` | `D3DDevice_SetRenderState_BackFillMode` |
| 8 | `0x16C80` | `D3DDevice_SetRenderState_TwoSidedLighting` |
| 8 | `0x16D00` | `D3DDevice_SetRenderState_VertexBlend` |
| 8 | `0x17910` | `D3DDevice_SetRenderState_StencilEnable` |
| 8 | `0x179A0` | `D3DDevice_SetRenderState_StencilFail` |
| 8 | `0x17A10` | `D3DDevice_SetRenderState_YuvEnable` |
| 8 | `0x17A40` | `D3DDevice_SetRenderState_OcclusionCullEnable` |
| 8 | `0x17AB0` | `D3DDevice_SetRenderState_StencilCullEnable` |
| 8 | `0x17B20` | `D3DDevice_SetRenderState_RopZCmpAlwaysRead` |
| 8 | `0x17B40` | `D3DDevice_SetRenderState_RopZRead` |
| 8 | `0x17B60` | `D3DDevice_SetRenderState_DoNotCullUncompressed` |
| 8 | `0x17B80` | `D3DDevice_SetRenderState_MultiSampleMode` |
| 8 | `0x17BB0` | `D3DDevice_SetRenderState_MultiSampleRenderTargetMode` |
| 8 | `0x17BE0` | `D3DDevice_SetRenderState_MultiSampleAntiAlias` |
| 8 | `0x17C60` | `D3DDevice_SetRenderState_MultiSampleMask` |
| 8 | `0x17CB0` | `D3DDevice_SetRenderState_SampleAlpha` |
| 8 | `0x17E20` | internal wrapper |
| 7 | `0x12F50` | `D3DDevice_SetViewport` |
| 7 | `0x18DC0` | `D3DDevice_SetShaderConstantMode` |
| 6 | `0x11330` | `D3DDevice_GetViewport` (likely) |
| 6 | `0x12BE0` | `D3DDevice_CopyRects` |
| 6 | `0x157F0` | `D3DDevice_DrawVertices` |
| 6 | `0x15D60` | `D3DDevice_Begin` |
| 6 | `0x16250` | `D3DDevice_SetRenderState_PSTextureModes` |
| 5 | `0x12F30` | `D3DDevice_GetDepthStencilSurface2` |
| 5 | `0x137B0` | `D3DDevice_SetPalette` |
| 5 | `0x14050` | `D3DDevice_SetScissors` |
| 5 | `0x14A90` | internal wrapper |
| 5 | `0x16D50` | `D3DDevice_SetTextureState_TexCoordIndex` |
| 5 | `0x16E60` | `D3DDevice_SetTextureState_BumpEnv` |
| 5 | `0x16ED0` | `D3DDevice_SetTextureState_BorderColor` |
| 5 | `0x16F10` | `D3DDevice_SetTextureState_ColorKeyColor` |
| 5 | `0x18890` | internal shader-constant wrapper |
| 5 | `0x1A170` | internal resource allocation |
| 5 | `0x1A250` | internal resource allocation |
| 4 | `0x19030` | `D3DDevice_SetVertexShader` |
| 4 | `0x23C40` | internal resource allocation |
| 4 | `0x25400` | `D3DDevice_Swap` |
| 3 | `0x117C0` | `D3DDevice_SetFlickerFilter` |
| 3 | `0x12F10` | `D3DDevice_GetRenderTarget2` |
| 3 | `0x135A0` | `D3DDevice_GetTexture` (likely) |
| 3 | `0x13780` | `D3DDevice_GetPalette` (likely) |
| 3 | `0x13840` | `D3DDevice_SetIndices` |
| 3 | `0x15DA0` | `D3DDevice_End` |
| 3 | `0x184F0` | `D3DDevice_CreateVertexShader` |
| 3 | `0x18C00` | `D3DDevice_LoadVertexShader` |
| 3 | `0x1A0A0` | internal resource release |
| 3 | `0x238F0` | internal resource allocation |
| 2 | `0x11370` | `D3DDevice_SetMaterial` (likely; see §6.1) |
| 2 | `0x11580` | internal handle/table query |
| 2 | `0x115F0` | `D3DDevice_SetVerticalBlankCallback` (likely) |
| 2 | `0x12430` | `D3DDevice_SetRenderTarget` |
| 2 | `0x13440` | `D3DDevice_LightEnable` |
| 2 | `0x13940` | internal texture-state helper |
| 2 | `0x139E0` | internal texture-state helper |
| 2 | `0x17E70` | internal wrapper |
| 2 | `0x187B0` | `D3DDevice_SetVertexShaderConstantNotInlineFast` |
| 2 | `0x18CD0` | `D3DDevice_SelectVertexShader` |
| 2 | `0x18D70` | internal shader getter |
| 2 | `0x18F20` | `D3DDevice_DeleteVertexShader` |
| 2 | `0x19BD0` | `D3DDevice_SetPixelShader` |
| 1 | `0x11070` | `D3DDevice_SetGammaRamp` |
| 1 | `0x114A0` | `D3DDevice_SwitchTexture` |
| 1 | `0x11510` | `D3DDevice_Release` |
| 1 | `0x11560` | `D3DDevice_BlockOnFence` |
| 1 | `0x11940` | `D3DDevice_InsertFence` |
| 1 | `0x15540` | `D3DDevice_DrawVerticesUP` |
| 1 | `0x188D0` | internal matrix/constant helper |
| 1 | `0x19DD0` | `D3DDevice_SetPixelShaderConstant` |
| 1 | `0x23A30` | internal draw helper |
| 1 | `0x23CD0` | internal surface helper |
| 1 | `0x23D40` | internal surface helper |
| 1 | `0x23DD0` | internal surface helper |
| 1 | `0x24490` | internal surface helper |
| 1 | `0x246A0` | internal surface helper |
| 1 | `0x246C0` | internal surface helper |
| 1 | `0x246F0` | internal surface helper |
| 1 | `0x256C0` | internal Direct3D helper |
| 1 | `0x256E0` | `Direct3D_CreateDevice` |
| 1 | `0x25790` | internal Direct3D helper |
| 1 | `0x25DA0` | internal allocator helper |
| 1 | `0x25DE0` | internal allocator helper |

Direct tail `jmp`s from `.text` into `D3D`: `0x18650` ×21, `0x15DA0` ×4, `0x18700` ×4,
`0x11550` ×1, `0x11510` ×1.

## Appendix B — short proof snippets

`D3DDevice_SetRenderTarget` (`0x12430`), the target/depth stores:

```text
012430: sub $0xc,%esp
01243f: mov 0x31a58,%edi          ; dev = D3D_pDevice
...
012453: push %ebp
012454: call 0x14de0              ; AddRef(pRT)
012486: mov %ebp,0x15e4(%edi)     ; CDevice_RenderTarget
0124af: mov %ebx,0x15e8(%edi)     ; CDevice_Depth
0124b8: call 0x14de0              ; AddRef(pZ)
...                               ; calls 0x11DA0 and 0x1CEE0
0126a1: ret $0x8
```

`D3DDevice_Begin` / `End` (`0x15D60` / `0x15DA0`):

```text
015d7c: movl $0x417fc,(%eax)      ; NV2A SET_BEGIN_END
015d82: mov %ecx,0x4(%eax)        ; primitive type
015d8a: orl $0x800,0x8(%esi)      ; device flag
015d92: ret $0x4

015db3: movl $0x417fc,(%eax)
015db9: movl $0x0,0x4(%eax)       ; END
015dca: and $0xffffe7ff,%ecx
015ddb: call 0x1b3a0              ; SetFence(1) when flag 0x1000
015de0: ret
```

`D3DDevice_Release` (`0x11510`):

```text
011517: mov 0x520(%edi),%eax      ; CDevice refcount (5455)
01151d: cmp $0x1,%eax
011524: call 0x1c9b0              ; CDevice_UnInit
011529: mov $0x820,%ecx           ; 0x2080 / 4
011530: movl $0x0,0x31a58         ; D3D_pDevice = NULL
01153a: rep stos %eax,%es:(%edi)
```

`D3DDevice_SetMaterial` front/back material blocks (`0x20580`):

```text
02059d: lea 0xae0(%edi),%esi      ; first/current material block
...
02065c: lea 0xb24(%edi),%esi      ; second/back material block, only when TwoSidedLighting
```

`D3D_BlockOnTime` (`0x1B450`), fence/wait shape:

```text
01b4a6: mov 0x15dc(%esi),%eax    ; callback
01b4dc: movl $0x40110,0x8(%edi)
01b4e6: movl $0x40100,0x10(%edi)
01b4f4: call 0x1b130             ; GPU poke/wait
01b55e: ret $0x8
```

## Appendix C — reproductions used

```sh
objdump -d out/analysis/game.exe > /tmp/full.asm
# direct call/jmp from .text (0x33E40..0x309A2C) to D3D (0x11000..0x33E30)
python3 /tmp/d3dscan.py
```

The scratch scripts are under `/tmp` only. No repository file other than this document was
created or modified.
