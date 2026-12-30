# Bugs of the original game

Bugs of the retail game (v1.1) that came up while porting. Each one gets an entry here, in the same commit as its fix.

- **Status** is `open` (known, the port has no fix yet), `fixed`, or `kept` (left as it is, because the simulation has to stay
  bit-identical to the original).
- A fix must not change the simulation. One that would is `kept`, or becomes an option that is off by default.
- In the source a fix is marked `// RETAIL BUG n`, so that it can be found after a sync with the decompilation.
- Mistakes of the decompilation or of the port do not belong here.

| No. | Status | Bug |
|---|---|---|
| 1 | fixed | Crash at the start without a sound device |
| 2 | fixed | Write behind the list of visible sectors |
| 3 | fixed | Read in front of the list of zlib blocks |
| 4 | fixed | Members of the game and the cars are read before they are set |
| 5 | fixed | The order of the contacts depends on memory addresses |
| 6 | fixed | The samples of every race stay in memory |
| 7 | fixed | Joining a network game passes addresses through floats |
| 8 | fixed | Packed values touch bytes behind their memory |
| 9 | fixed | More than four network addresses overwrite memory |
| 10 | fixed | No word when a game cannot be saved |
| 11 | fixed | Two sound names are too long |
| 12 | fixed | Packets from the network are not checked |
| 13 | fixed | A slow answer of the host stops the game for ever |
| 14 | fixed | A damaged device.cfg ends the game at the start |
| 15 | fixed | Two threads use the heap for texts at the same time |
| 16 | fixed | A damaged saved game ends the game in the menu |
| 17 | fixed | Messages of a network race are sorted by the wrong bytes |
| 18 | fixed | With four players the displays of the left views are at the wrong edge |
| 19 | fixed | Double Smash, an event for network games, has no end and wrong results |
| 20 | fixed | Two computers can have the same number in a network game |
| 21 | fixed | Two seconds without an answer end a network game |
| 22 | fixed | The name of a player is used as a format in the results of a network game |
| 23 | fixed | A network game obeys everybody |
| 24 | fixed | Messages that are passed on begin with the second one and end behind the last |
| 25 | fixed | The host reads players that it has deleted, and forgets others |

## 1. Crash at the start without a sound device

- **Where:** `ReadDeviceConfig`, 0x436e20 (`Setup.cpp`), crash at 0x436f40.
- **What happens:** without `Savegame/device.cfg` the game copies the name of the first sound driver into its settings. FMOD returns
  NULL when there is no driver, and `strcpy` reads from it.
- **Seen:** v1.1 under Wine with sound switched off.
- **Same pattern, not tried:** `CheckDeviceConfig` (0x436f80) and the setup dialog also copy driver names without a check.
- **Fix:** the sound library of the port always has a name for its driver. Without a device the game runs on without sound.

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
- **Seen in the original:** `Car::LoadSuspension` 0x42b920 fills every member of the rear suspension but the first one (+0x1218), and nothing
  else writes it. `Car::UpdateWheelAxes` 0x417bd0 reads it: 0 is a rigid rear axle, anything else are wheels that move on their own. On one
  track the first recording found 0 there and all later ones what an older object had left, and the race differed from the first step.
- **Fix:** all new memory of the game is filled with zeros, which is what Windows gives for new pages. The recorder in `tools/trace` does the
  same for the original, otherwise recordings are not repeatable.

## 5. The order of the contacts depends on memory addresses

- **Where:** `CollisionSpace::AddPair` 0x4ab650 and `RemovePair`.
- **What happens:** each shape keeps its pairs ordered by the address of the other shape. The solver goes through the contacts in that order,
  and in single precision the order changes the result. So the same race can differ when the heap is laid out differently.
- **Fix:** bodies are numbered when they are made and the pairs are ordered by that number, which is the same on every platform. In all five
  recordings this gives the same race as the addresses of the original. The recorder can also write the order of the original (`FO_ORDER`).

## 6. The samples of every race stay in memory

- **Where:** `LoadMenuSounds` 0x411d40 and the end of `RaceLoop::Run`, which sets the number of samples to 0.
- **What happens:** the samples are loaded as `FSOUND_UNMANAGED`, which FMOD leaves to the game to free. The game never does: the table of
  samples is filled anew for the menu and for every race, and the old samples are lost.
- **Seen:** in the code only. How much memory the original loses has not been measured.
- **Fix:** `LoadMenuSounds` frees all samples of the table before it loads them again.

## 7. Joining a network game passes addresses through floats

- **Where:** `SessionList::GetNetId` 0x49c290, `SessionList::GetSessionId` 0x49c2f0 and `Session::JoinSession` 0x498ab0.
- **What happens:** the first two give the script the address of an object as a number, the third takes it back. The numbers of Lua are floats
  here and hold 24 bits. A higher address is rounded, unless its lowest bits are 0, and the game then reads a wrong place.
- **Seen:** in the code only. The heap of the original usually lies low enough.
- **Fix:** the address is passed as light userdata, which Lua keeps as a pointer.

## 8. Packed values touch bytes behind their memory

- **Where:** everywhere where bits are packed, as in `Car::WriteState` 0x428ee0, `Player::WriteCarMessage` 0x44a4f0 and 0x414580 (the driver leaves the car).
- **What happens:** four bytes are read and written for each value, even if it needs only one. At the end of a message or of the recording for the
  replay (after ten minutes of race) they are behind the memory. They are written back as they were.
- **Seen:** with a sanitizer. Without effect in practice.
- **Fix:** bytes without bits of the value are left alone.

## 9. More than four network addresses overwrite memory

- **Where:** `GetOwnNetId` 0x4a0d50.
- **What happens:** it writes every address of the machine into an array for four. With more, as virtual machines and tunnels add them, it writes behind the object.
- **Seen:** in the code only.
- **Fix:** `gethostbyname` of the port returns at most four, those that can reach a whole network first.

## 10. No word when a game cannot be saved

- **Where:** `Game::AdvanceSavePlayerProfile` 0x444620 and the files of the options.
- **What happens:** when the disk is full or the folder cannot be written, the game goes on as if it had saved.
- **Seen:** with a folder that is read-only.
- **Fix:** the port shows a message once, with the file and the reason.

## 11. Two sound names are too long

- **Where:** `SoundBank::SetSoundName` 0x410660, names of `data/sound/surface_sounds.bed`.
- **What happens:** a sound has 32 bytes for its name, `Surface/tyres_snowdeep_roll_2.wav` and `..._skid_2.wav` need 34. The rest goes into the volume behind it. The volume is
  set later, so nobody notices.
- **Seen:** with the checks of `_FORTIFY_SOURCE`, which end the program there.
- **Fix:** 48 bytes for the name.

## 12. Packets from the network are not checked

- **Where:** `NetworkConnection::ReadPacket` 0x4a2af0, `NetworkTransport` 0x4a1e20, `Session::OnPlayer` 0x499940 and `OnJoin` 0x499390, `NetworkRace::OnMessage` 0x490a10, the results in
  0x492770, 0x4936b0 and 0x494070, `FixedArray::Add`.
- **What happens:** the game believes every length, count and player number in a packet. A packet inside of another one says itself how long it is, and that many bytes are copied into a
  block of 272 bytes. Whoever can send packets to a running network game can overwrite its memory, without taking part in it. Damaged packets can do the same by chance.
- **Seen:** in the code, and with the address sanitizer while packets were damaged on purpose.
- **Fix:** `NetworkPacket::IsWellFormed` throws packets away whose messages do not fit, players that do not exist are ignored, and full lists take nothing more. Packets of the original
  game are all accepted, so both can still play together. **The original game itself stays open to this: use it only in networks you trust.**

## 13. A slow answer of the host stops the game for ever

- **Where:** `NetworkClock::Synchronize` 0x494800.
- **What happens:** when the answer to a ping takes more than two seconds, the function returns without giving its lock back. The next time the other thread asks for the time, it waits for ever.
- **Seen:** with a debugger, while a host was flooded with packets.
- **Fix:** the lock is given back.

## 14. A damaged device.cfg ends the game at the start

- **Where:** `ReadDeviceConfig` 0x436e20 and `GameApplication::Start` 0x4384b0.
- **What happens:** only size and version of the file are checked. Its numbers for mixing rate, speakers and language are used as an index into small tables.
- **Seen:** with damaged files on purpose.
- **Fix:** a file with impossible numbers counts as missing, and the dialog for the settings comes.

## 15. Two threads use the heap for texts at the same time

- **Where:** the heaps 0x4d8750 to 0x4d8920, `NetworkManager::RemoveHandler` 0x490990 and the thread 0x4915c0.
- **What happens:** while a level of a network game is loaded or freed, a second thread keeps the connection alive. It uses the same heaps for texts, which have no lock, and
  it can hand a message to the race that the first thread is just deleting. Both can write into memory that belongs to something else by then.
- **Seen:** with the thread sanitizer at the end of a race in the local network.
- **Fix:** a lock for the heaps, the lock of the connection when a receiver of messages is added or removed, and that of the clock when it is read.

## 16. A damaged saved game ends the game in the menu

- **Where:** `DiskSaveDevice::Load` 0x4a6500, `Game::FinishReadPlayerData` 0x444040.
- **What happens:** only the size of the file is checked. The scripts look up the car and its upgrades in their tables, find nothing, and the game stops with "Runtime error" without
  saying which file is to blame. It happens in the menu of the profiles, so the broken one cannot be deleted there either.
- **Seen:** with files full of random numbers.
- **Fix:** a profile with impossible numbers is treated like one with a wrong size. Text of script errors goes to the terminal, the original puts it together and does not show it.

## 17. Messages of a network race are sorted by the wrong bytes

- **Where:** `RaceMessages::Compare` 0x4a46e0, called by the sorting in 0x4a41b0.
- **What happens:** the messages of one step should be sorted by time, player and order. The function gets pointers to the pointers of the entries, but takes them for the entries. What
  it reads as the time is mostly the order of the message among those of its machine. When that is equal, the address in memory decides, so chance.
- **Seen:** in the code. With 64 bits the wrong bytes would be others, and the messages of one machine could change their order.
- **Fix:** the order comes first, as it does in the original by its mistake. For equal ones the time and the player decide, as it was meant.

## 18. With four players the displays of the left views are at the wrong edge

- **Where:** `LocalScoring` 0x454d40 and the displays of `Player`, such as `Player::DrawGauges` 0x450ef0.
- **What happens:** they ask whether the view starts left of 0, to put position, laps and gauges at the outer edge. `GetScreenArea` 0x4519c0 has cut the view at 0 before, so this is never true. The
  displays of the left views are in the middle of the screen, where the map covers them. Nobody sees it in the version for the PC, which has no entry for four players.
- **Seen:** in the port with four views at 4:3.
- **Fix:** a view that starts at 0 counts as a left one.

## 19. Double Smash, an event for network games, has no end and wrong results

- **Where:** `NetworkDoubleSmashResult` 0x493ea0 and 0x493f20, the comparison 0x493f30, `NetworkDoubleSmashScoring` 0x493ff0 and 0x494070, `Game` where it counts the drivers of a network game.
- **What happens:** nobody sees it, because no menu offers the event. The number of drivers is not taken from the session, the limit of time that the menu and the lobby show is never read, so the race ends
  only when everybody has filled the bar. The comparison of two drivers compares the value of the first with itself, the value is not set at the start, and the time in the results is always 0.
- **Seen:** in the code, and in the port with two players.
- **Fix:** as the derby does it: the drivers of the session, and an end when the time is over. Then the fuller bar wins. The menu entry is in [HIDDEN_FEATURES.md](HIDDEN_FEATURES.md).

## 20. Two computers can have the same number in a network game

- **Where:** `Socket::Startup` 0x4a0980, `SessionPlayer::SetRandomUserId` 0x49d040, `SystemLinkSession` for the number of the game.
- **What happens:** the numbers of machines, players and games are random ones, but the random numbers begin with the time in whole seconds. Two games started in the same second can get the same
  numbers. The host then takes both for one machine, and joining fails.
- **Seen:** with several copies that began with the same number on purpose.
- **Fix:** the precise time is mixed into these three numbers.

## 21. Two seconds without an answer end a network game

- **Where:** `NetworkConnection::GetPacketToSend` 0x4a3200.
- **What happens:** a packet that must arrive is sent every half second, and right after the sixth time the other machine counts as gone. The answer to the last one has no time to arrive. A short gap in the
  line or many lost packets throw players out. Copies that do not fit into the next packet are put into a queue, which grows in a longer gap and holds up the answers when the line works again.
- **Seen:** with a simulated line: a gap of 2 seconds, or 20 % lost packets, ended the race for both players.
- **Fix:** 10 seconds, after the first tries only once a second, and no more copies than the next packets can take. The packets are the same as before. A computer with the original game still gives up
  after 2 seconds.

## 22. The name of a player is used as a format in the results of a network game

- **Where:** the table of the results in `IngameMenu`.
- **What happens:** the name goes to the function that draws formatted text, as the format itself. A name with `%s` or `%n` makes the game read or write memory it should not, on the computers of all others.
- **Seen:** in the code.
- **Fix:** the name is only text.

## 23. A network game obeys everybody

- **Where:** `NetworkManager::GetNextMessage` 0x495b70, `NetworkTransport::Receive` 0x4a1540, `Session::OnMessage` 0x4985b0, `NetworkRace::OnMessage` 0x490a10.
- **What happens:** the game does not ask who has sent a message. Without taking part, anybody who can send packets to a player can end the game for all, start it, change the track or move cars. The number that tells
  the machines apart comes with every answer to a search, and one bit in the header is enough to speak for any other player. Tracks and cars that do not exist, a start hours ago, or a race in which this
  machine has no driver are accepted as well. Someone who asks to join and never answers can keep a place for ever.
- **Seen:** with a program that sends forged packets to two copies in a closed test network: both players lost each other, and the clock of the race was wrong by weeks.
- **Fix:** strangers can only ask to join, a few times each second. What only the host may say is taken from the host alone, players speak for themselves, and packets have to come from the address of their
  machine. Numbers that do not exist are not used. After 10 seconds a place without an answer is free again. Players in the same game still have to trust each other to some degree, and who can read and change the
  packets on their way can disturb the game: nothing is encrypted.

## 24. Messages that are passed on begin with the second one and end behind the last

- **Where:** `RaceMessageFrame::GetNextToSend`, inside of `RaceMessageQueue::GetNextToSend` 0x4a5210.
- **What happens:** when two machines cannot reach each other, a third one passes on the messages about the race. The position is moved before it is used, so the first message is left out and what lies behind the
  list is taken for the address of one.
- **Seen:** in the code.
- **Fix:** the position is moved afterwards.

## 25. The host reads players that it has deleted, and forgets others

- **Where:** `Session::RemovePlayerAt` 0x498300 and `Session::OnJoin` 0x499390.
- **What happens:** after a player is deleted, the host looks at its place in the list to see what kind of slot it had, and finds the next player or old memory. When a known player asks to join again, the new
  entries made for the question are never deleted, and after 12 of them the game ends.
- **Seen:** in the code.
- **Fix:** the slot is read before, the entries are deleted.

## 26. Only one machine is told about damage

- **Where:** `NetworkRace::UpdateNetwork` 0x490430.
- **What happens:** twice a second each machine sends the damage of its cars. The time of the last message is stored after the first one, so in a game of three or more the other machines never get it, and
  with several cars on one machine only the first is sent. They see the damage that they work out themselves.
- **Seen:** in the code, while adding bots.
- **Fix:** the time is compared once, then all machines get the message for all cars.

## 27. A full list of race messages gives back memory that is not its own

- **Where:** `RaceMessageFrame::Clear` 0x4a5290.
- **What happens:** the list of the messages of half a second grows by 8. With exactly 8, 16 .. messages in it the game gives back room for 8 more than it has, and the heap is damaged. It can happen to a
  machine that reports 8 things in half a second; with seven bots on the host it did within a minute.
- **Seen:** a crash with seven bots under AddressSanitizer.
- **Fix:** the size is rounded up correctly.
