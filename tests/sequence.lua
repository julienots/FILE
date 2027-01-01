-- Run from repository root with Lua 5.4. Use exact binary fractions for boundary checks.
local events, x = {}, -1
local tracks = {
    {kind="move", start=0, duration=1, target="Hero", from={0,0,0}, to={8,0,0}},
    {kind="state", start=0.25, duration=0.5, target="Hero", asset="Walk"},
    {kind="audio", start=0.25, duration=0.5, asset="step.wav", volume=0.5},
    {kind="audio", start=1.5, duration=0.25, asset="skip.wav", volume=1},
    {kind="audio", start=2, duration=1, asset="end.wav", volume=1}
}
local actor = {
    setPosition=function(_, position) x = position end,
    playState=function(_, state) table.insert(events,state) end
}
agr = {
    file={read=function() return "fixture" end},
    json={decode=function() return {format="agr.sequence.1",tracks=tracks} end},
    find=function(name) assert(name=="Hero"); return actor end,
    audio={
        play=function(path,options)
            table.insert(events, path .. "@" .. options.volume)
            return #events
        end,
        stop=function(id) table.insert(events,"stop" .. id) end
    }
}
local seq = dofile("editor/resources/agr_sequence.lua")
seq:onStart()
assert(x == 0 and #events == 0)
seq:onUpdate(0.25)
assert(x == 2 and table.concat(events,",") == "Walk,step.wav@0.5")
seq:onUpdate(0.25)
assert(x == 4 and #events == 2)
seq:onUpdate(0.25)
assert(x == 6 and events[3] == "stop2")
seq:onUpdate(1.25)
assert(x == 8 and events[4] == "end.wav@1")
seq:onDestroy()
assert(events[5] == "stop4" and #events == 5)
print("Synchronized animation, audio start, stop, skipped cues and teardown OK")
