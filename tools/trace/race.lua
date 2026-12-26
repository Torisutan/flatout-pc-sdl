-- Runs once per frame in the menu until it returns something else than "wait".
if not (menustate and wm and GameFlow and GUI and race and tuning_setplayerequipment and Players and MenuScene) then return "wait" end
TRACE_WAIT = (TRACE_WAIT or 0) + 1
if TRACE_WAIT < 100 then return "wait" end
GameFlow.SetGameMode("SINGLEPLAYER")
GameFlow.SetEventType("RACE")
GameFlow.SetSubEventType("RACE_NORMAL")
GameFlow.SetPlayerCar(TRACE_CAR or 0)
GameFlow.SetAutoTransmission(TRUE)
tuning_setplayerequipment(1)
race(TRACE_TRACK or 1)()
return "started"
