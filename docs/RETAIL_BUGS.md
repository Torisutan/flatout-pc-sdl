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

## 1. Crash at the start without a sound device

- **Where:** `ReadDeviceConfig`, 0x436e20 (`Setup.cpp`), crash at 0x436f40.
- **What happens:** without `Savegame/device.cfg` the game copies the name of the first sound driver into its settings. FMOD returns
  NULL when there is no driver, and `strcpy` reads from it.
- **Seen:** v1.1 under Wine with sound switched off.
- **Same pattern, not tried:** `CheckDeviceConfig` (0x436f80) and the setup dialog also copy driver names without a check.
- **Fix:** none yet, the port does not have this code so far. Planned: an empty name, and the game runs without sound.
