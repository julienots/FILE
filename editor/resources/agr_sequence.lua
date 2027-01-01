-- AGR cinematic player. Set sequence in the inspector or use the default timeline.
local Sequence = { properties = {sequence = "assets://cinematics/intro.json"} }

function Sequence:onStart()
    local text, err = agr.file.read(self.sequence)
    assert(text, err)
    local data = assert(agr.json.decode(text))
    assert(data.format == "agr.sequence.1" and type(data.tracks) == "table", "Invalid sequence")
    self.tracks, self.time = data.tracks, 0
    self:onUpdate(0)
end

function Sequence:onUpdate(dt)
    self.time = self.time + dt
    for _, track in ipairs(self.tracks) do
        local age = self.time - track.start
        if age >= 0 and not track.done then
            local duration = math.max(track.duration, 0.001)
            if not track.started then
                track.started = true
                if track.kind == "audio" then
                    if age < duration then
                        local voice, err = agr.audio.play(track.asset, {volume=track.volume})
                        if not voice then agr.warn(err) end
                        track.voice = voice
                    end
                else
                    track.entity = agr.find(track.target)
                    if not track.entity then
                        agr.warn("Sequence: missing target", track.target)
                        track.done = true
                    elseif track.kind == "state" then
                        track.entity:playState(track.asset, 0)
                    end
                end
            end
            if track.kind == "move" and track.entity then
                local t = math.min(age/duration, 1)
                local a, b = track.from, track.to
                track.entity:setPosition(a[1]+(b[1]-a[1])*t, a[2]+(b[2]-a[2])*t, a[3]+(b[3]-a[3])*t)
            end
            if age >= duration then
                if track.voice then agr.audio.stop(track.voice, 0); track.voice=nil end
                track.done = true
            end
        end
    end
end

function Sequence:onDestroy()
    for _,track in ipairs(self.tracks or {}) do
        if track.voice then agr.audio.stop(track.voice, 0) end
    end
end

return Sequence
