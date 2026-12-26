# Bugs of the original game

Bugs of the retail game (v1.1) that came up while porting. Each one gets an entry here, in the same commit as its fix.

- **Status** is `open` (known, the port has no fix yet), `fixed`, or `kept` (left as it is, because the simulation has to stay
  bit-identical to the original).
- A fix must not change the simulation. One that would is `kept`, or becomes an option that is off by default.
- In the source a fix is marked `// RETAIL BUG n`, so that it can be found after a sync with the decompilation.
- Mistakes of the decompilation or of the port do not belong here.

| No. | Status | Bug |
|---|---|---|
| 1 | open | Crash at the start without a sound device |
| 2 | fixed | Write behind the list of visible sectors |
| 3 | fixed | Read in front of the list of zlib blocks |
| 4 | fixed | Members of the game and the cars are read before they are set |

## 1. Crash at the start without a sound device

- **Where:** `ReadDeviceConfig`, 0x436e20 (`Setup.cpp`), crash at 0x436f40.
- **What happens:** without `Savegame/device.cfg` the game copies the name of the first sound driver into its settings. FMOD returns
  NULL when there is no driver, and `strcpy` reads from it.
- **Seen:** v1.1 under Wine with sound switched off.
- **Same pattern, not tried:** `CheckDeviceConfig` (0x436f80) and the setup dialog also copy driver names without a check.
- **Fix:** none yet, the port does not have this code so far. Planned: an empty name, and the game runs without sound.

## 2. Write behind the list of visible sectors

- **Where:** `ActiveNodes::LoadVisibility` allocates the list, `GetVisibleSectors` 0x4d1900 writes it.
- **What happens:** the list has one bit per sector and is as long as that many bytes, but it is written in units of four bytes. With a
  number of bytes that is not a multiple of four (135 in the menu), the last write goes up to three bytes too far. They are rewritten with
  what they held, so nothing is damaged on Windows.
- **Fix:** the size is rounded up to four bytes.

## 3. Read in front of the list of zlib blocks

- **Where:** `BfsStream::FreeZlib`, 0x4ff560.
- **What happens:** when the last block of zlib is freed, the code reads the block in front of the first one to find the end of the used
  memory. The result is wrong but not used, since the next file starts at 0 again.
- **Fix:** no blocks means that nothing is used.

## 4. Members of the game and the cars are read before they are set

- **Where:** among others the member +0x12A4 in `Car::SetBrake` 0x41b990, the wheels in `Car::UpdateWheelAxes`, the engine sound, and
  `Game::m_playerClass` when no class was chosen.
- **What happens:** the result depends on what the memory held before. Different contents change the race from the first step (tried in the
  port with memory filled with 0xAA and 0xFF).
- **Fix:** all new memory of the game is filled with zeros, which is what Windows gives for new pages.
- **Not proven:** that the original always finds zeros there, for example in a second race.
