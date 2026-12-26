# What the decompilation missed

Things that came up while porting and that belong in [flatout-pc-decomp](https://github.com/Torisutan/flatout-pc-decomp). Addresses are those of `flatout.exe` 1.1.
Bugs of the game itself are in [RETAIL_BUGS.md](RETAIL_BUGS.md). State: **open** (not in the decompilation yet, sent on 2026-12-26), **upstream** (in the decompilation).

## Behaviour that was not known

| # | Address | What | State |
|---|---|---|---|
| 1 | 0x51c73e in `luaX_lex` | The game's Lua is not the unchanged 5.0.2: a line that starts with `#` is skipped like a comment. The script in the exe (`g_hostScript`) needs it for its `#ifdef` lines | upstream |
| 2 | 0x50ff50 `stack_init`, 0x5159d5, 0x515cfe | `LUA_MINSTACK` is 500 instead of 20. `LoadPlaylist` (0x410ed0) overflows the stack of a normal Lua | upstream |

## Declared, but without a body

They share their address with another function that does the same. The port has them in `port/game/Missing.cpp`.

| # | Address | Functions | Body | State |
|---|---|---|---|---|
| 3 | 0x618e80 | `LaunchDashboard`, `LogScript`, `SetCarController`, `SetMenuController`, `math_randomseed`, `MakeMenuMaterial` | returns 0 | open |
| 4 | 0x448f60 | `Player::Unk18`, `Unk1C`, `Unk20` | empty | open |
| 5 | 0x44b5a0 | `UnkCallback1`, `UnkCallback2` | empty | open |
| 6 | 0x5df660 | `RenderDevice::Unk84` | empty | open |
| 7 | 0x485b10 | `CameraEditor::GetPositionFrame3` | the same as `GetPositionFrame2` | open |

## Members and types

| # | Where | What | State |
|---|---|---|---|
| 8 | `RenderInterface::m_unk10[2]` | Used with the indices 3 and 4 (e.g. 0x504de0), which are `m_unk1C[0]` and `m_unk1C[1]`. Right only as long as the compiler does not notice | open |
| 9 | `VectorMath.h` | `__declspec(align(16))` stands in front of `struct`, where gcc and clang ignore it. Behind the keyword all compilers accept it | open |
| 10 | `LinkedList.h`, `BlockList.h` | Names of the base class need `using`, other compilers do not find them otherwise | open |
| 11 | `SceneRenderer::s_plantWidths`, `s_plantHeights` | Read as one array with an index beyond the first row, the port takes the address of the first element | open |
