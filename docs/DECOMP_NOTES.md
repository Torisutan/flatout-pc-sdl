# What the decompilation missed

Things that came up while porting and that belong in [flatout-pc-decomp](https://github.com/Torisutan/flatout-pc-decomp). Addresses are those of `flatout.exe` 1.1.
Bugs of the game itself are in [RETAIL_BUGS.md](RETAIL_BUGS.md). State: **open** (sent on 2026-12-26, not in the decompilation yet), **upstream** (in the decompilation).

## Behaviour that was not known

| # | Address | What | State |
|---|---|---|---|
| 1 | 0x51c73e in `luaX_lex` | The game's Lua is not the unchanged 5.0.2: a line that starts with `#` is skipped like a comment. The script in the exe (`g_hostScript`) needs it for its `#ifdef` lines | upstream |
| 2 | 0x50ff50 `stack_init`, 0x5159d5, 0x515cfe | `LUA_MINSTACK` is 500 instead of 20. `LoadPlaylist` (0x410ed0) overflows the stack of a normal Lua | upstream |

## Declared, but without a body

They share their address with another function that does the same. What is missing upstream is in `port/game/Missing.cpp`.

| # | Address | Functions | Body | State |
|---|---|---|---|---|
| 3 | 0x618e80 | `LaunchDashboard`, `LogScript`, `SetCarController`, `SetMenuController`, `math_randomseed`, `MakeMenuMaterial` | returns 0 | upstream |
| 4 | 0x448f60 | `Player::Unk18`, `Unk1C`, `Unk20` | empty | upstream |
| 5 | 0x44b5a0 | `UnkCallback1`, `UnkCallback2` | empty | upstream |
| 6 | 0x5df660 | `RenderDevice::Unk84` | empty | upstream |
| 7 | 0x485b10 | `CameraEditor::GetPositionFrame3` | the same as `GetPositionFrame2` | open |

## Members and types

| # | Where | What | State |
|---|---|---|---|
| 8 | `RenderInterface::m_unk10[2]` | Used with the indices 3 and 4 (e.g. 0x504de0), which are `m_unk1C[0]` and `m_unk1C[1]`. Right only as long as the compiler does not notice | upstream |
| 9 | `VectorMath.h` | `__declspec(align(16))` stands in front of `struct`, where gcc and clang ignore it. Behind the keyword all compilers accept it | open |
| 10 | `LinkedList.h`, `BlockList.h` | Names of the base class need `using`, other compilers do not find them otherwise | open |
| 11 | `SceneRenderer::s_plantWidths`, `s_plantHeights` | Read as one array with an index beyond the first row, the port takes the address of the first element | upstream |

9 and 10 concern only other compilers and stay in the port.

## Wrong results

Found by comparing the simulation with recordings of the original.

| # | Address | What | State |
|---|---|---|---|
| 12 | 0x41c1d0 | The inertia of the car is multiplied with the mass of the body alone (`m_bodyMass`), not with `m_mass` | in the decompilation |
| 13 | 0x68b780 | The factor of the grip of all tires is 0.5 in the exe, but 1.0 while the game runs. The copy protection corrects it | in the decompilation |
| 14 | 0x40a360 | The time for steering is a product: `(distance - 3.0f) * (-1.0f / approach)`. The division is off by one bit in some cases | only other compilers, stays in the port |
| 15 | 0x418510 | Constant of the downforce: the exe has the value of `0.0012f * 9.81f * 0.1f`, one bit away from `9.81f * 0.00012f` | in the decompilation |

## Globals that are members of another object

Their address lies inside a larger object. As globals of their own they are a second copy that nobody sets, so the port uses the member.

| # | Address | Global | Member | State |
|---|---|---|---|---|
| 16 | 0x6bee18 and the two next to it | `g_digitalCenteringSpeed` and the highest and lowest speed of the digital steering | `g_selectedController` | in the decompilation |
| 17 | 0x6c0294 and next to it, 0x6c029c | `g_numPlayers`, `g_numCars`, `g_unk6C029C` | `g_settings` (players, cars, camera) | in the decompilation |
| 18 | 0x695138 | `g_unk695138` | `g_lineMaterial.m_flags` | in the decompilation |
| 19 | 0x694f30 | `g_flareTexture` | `g_lampMaterial.m_texture` | in the decompilation |

## Never set

| # | Address | What | State |
|---|---|---|---|
| 20 | `Car` +0x1218 | Kind of the rear axle, read by 0x417bd0 and never written, so it depends on what the heap held. Bug 4 in [RETAIL_BUGS.md](RETAIL_BUGS.md) | as in the exe, stays in the port |
| 21 | 0x4ab650 | The pairs of a shape are ordered by address, so the race depends on the heap. Bug 5 | as in the exe, stays in the port |
| 22 | 0x694d90 | `g_packetLock` is never initialized. It is the member of a global `LockedObject` at 0x694d8c: the initializer 0x62f3f0 calls `InitializeCriticalSection`, and 0x630220 at the end sets the vtable 0x660590. Without it every network game hangs | open |

## Only other compilers

Visual C++ makes the code of the exe out of the source, gcc and clang do not. Stays in the port, found with the recordings.

| # | Address | What |
|---|---|---|
| 23 | 0x4b7c00 | `-w / delta_w` is a division and then a product in the exe (0x4b80bd, 0x4b81d5): `-1.0f / delta_w * w`. One rounding more |
| 24 | many | The order in which three products are added: `DotLastX`, `DotLastZ` and the functions that use them |
| 25 | 0x4309f0, 0x434ef0, 0x435ab0 | Speeds of a wheel below 1e-38: the registers of the x87 still hold them, single precision loses their bits. A wheel that the brake had stopped kept a speed of -3e-45 and started one step late, its angle was off by 0.07 from then on. The port calculates such numbers times 2^64 (`SCALE_UP`) |
