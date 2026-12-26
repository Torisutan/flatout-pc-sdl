# Compiler warnings

The game's code is kept as it was, so its warnings are off in normal builds. `-DSTRICT=ON` shows them. Before a release everything is compiled with gcc and clang with
`-Wall -Wextra -Wpointer-arith -Wcast-align -Wformat=2` and, for gcc, `-Wduplicated-cond -Wlogical-op -Wnull-dereference -Warray-bounds=2 -Wstringop-overflow=4`, for clang
`-Wconditional-uninitialized -Wcomma -Wloop-analysis -Wunreachable-code -Wshorten-64-to-32`. clang-tidy with the static analyzer goes over all files. No kind is turned off in `STRICT`,
what is left is explained here.

## Found and fixed for 0.1

| Where | What |
|---|---|
| `EditText` in `Window.cpp` | `sprintf` with `%S` reads wide characters of four bytes outside of Windows, those of the game have two. No script of the game asks for this text |
| `SoundBank` names | two names are longer than their space (docs/RETAIL_BUGS.md, 11) |
| `EngineSound::Reset` | read two delays before they were set |
| `VideoPlayer::ShowFrame` | picked a copy function with a value that was not set when there is no texture |
| `RestoreTextures` | tested a result that was not set for some kinds of textures |
| `g_transportMemory`, `g_networkMemory` | objects with pointers were made in memory without alignment |
| `operator delete` | was declared without `throw()` and without the form with a size |

## Found and fixed after 0.1

| Where | What |
|---|---|
| Packets of the network | lengths, counts and player numbers were believed (docs/RETAIL_BUGS.md, 12), and a lock was not given back (13) |
| `FloatToInt` | shifted by more than 31 for small and very large numbers. x86 and ARM ignore the upper bits, now it says so |
| `BfsStream::AllocateZlib` | gave zlib memory at multiples of 4, its pointers need 8 |
| `NodePlace`, `VisibleSector` | called every node an `ObjectNode`, also those of the track, which have less alignment |
| `BfsEntry`, `CarDamageData`, models of the menu, messages | numbers at odd addresses are now read as such |
| `ngcotouv`, `hvalue` of Lua | asked NULL for the address of a member |

## What is left

| Warning | Why it stays |
|---|---|
| `unused-parameter`, `unused-variable`, `unused-but-set` | Virtual functions whose base class does nothing, and what the decompilation knows of the original |
| `sign-compare` | Counts of arrays and loops. None of them gets negative or near 2^31 |
| `cast-align` | Files and pools that are read in place. x86 and ARM of 64 bits read any address. To look at again for machines that do not |
| `shorten-64-to-32` | Lengths of texts, sizes of files and distances in arrays, all far below 2 GB, and the time as a seed |
| `class-memaccess`, `nontrivial-memcall`, `realloc` of objects | The game moves its objects as plain memory. They have no pointers into themselves, that is why the old string of libstdc++ is used |
| `maybe-uninitialized`, `conditional-uninitialized` | Set in a `switch` or loop that covers all values that occur, or members of a structure that are copied with it and not used |
| `delete-non-virtual-dtor`, `overloaded-virtual` | As in the exe. The derived classes have nothing to clean up, the memory goes back with `free` |
| `parentheses`, `logical-op-parentheses`, `bitwise-op-parentheses` | The order is that of the decompilation, which was matched with the exe, also where it looks like a mistake (`RestoreTextures`) |
| `implicit-fallthrough` | The exe goes on with the next case there too |
| `switch`, `multichar`, `missing-braces`, `missing-field-initializers`, `narrowing`, `shadow`, `comma`, `extra` | Style |
| `format-nonliteral` | The own `swprintf` hands single parts of the format on |
| `address-of-temporary`, `fpermissive` | The object lives until the end of the call that gets its address |
| `inline-new-delete` | All files have the same functions, which only call `malloc` and `free` |
| `undefined-bool-conversion`, `address` | Tests of `this` and of an address, as in the exe. `-fno-delete-null-pointer-checks` keeps them |

Of the static analyzer the rest is of these kinds: vectors that are read as an array (`&x`, then `[1]`), pointers that would be null if a file of the game were missing something, and
indices from the game's scripts, which are not checked. The scripts are part of the game, so that is no way in for others.
