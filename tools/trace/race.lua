-- Runs once per frame in the menu until it returns something else than "wait".
if not (menustate and wm and GameFlow and GUI and race and tuning_setplayerequipment and Players and MenuScene) then return "wait" end
TRACE_WAIT = (TRACE_WAIT or 0) + 1
if TRACE_WAIT < 100 then return "wait" end
GameFlow.SetGameMode("SINGLEPLAYER")
-- the events of the class "Bonus" (trackmapping.bed)
TRACE_EVENTS = {
	[19] = { "STUNT", "STUNT_LONGJUMP" }, [20] = { "STUNT", "STUNT_HIGHJUMP" }, [46] = { "STUNT", "STUNT_CURLING" }, [47] = { "STUNT", "STUNT_BOWLING" },
	[48] = { "STUNT", "STUNT_DARTS" }, [49] = { "STUNT", "STUNT_CLOWN" },
	[22] = { "DERBY", "DERBY_LASTMANSTANDING" }, [23] = { "DERBY", "DERBY_LASTMANSTANDING" }, [24] = { "DERBY", "DERBY_LASTMANSTANDING" },
}
TRACE_EVENT = TRACE_EVENTS[TRACE_TRACK or 1] or { "RACE", "RACE_NORMAL" }
GameFlow.SetEventType(TRACE_EVENT[1])
GameFlow.SetSubEventType(TRACE_EVENT[2])
if TRACE_TRACK == 25 or TRACE_TRACK == 26 or TRACE_TRACK == 27 then GameFlow.SetArenaMode(TRUE) end
GameFlow.SetPlayerCar(TRACE_CAR or 0)
GameFlow.SetAutoTransmission(TRUE)
tuning_setplayerequipment(1)
race(TRACE_TRACK or 1)()
TRACE_WAIT = 0
return "started"
