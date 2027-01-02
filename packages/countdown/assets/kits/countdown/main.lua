-- Durées en secondes. tick renvoie true une seule fois à chaque expiration.
local Timer = {}
function Timer.new(seconds)
    local t = {}
    local function valid(n) return type(n) == "number" and n >= 0 and n < math.huge end
    function t:reset(duration)
        duration = duration or self.duration
        assert(valid(duration) and duration > 0, "Invalid countdown duration")
        self.duration, self.left, self.paused = duration, duration, false
    end
    function t:pause() self.paused = true end
    function t:resume() self.paused = false end
    function t:tick(dt)
        assert(valid(dt), "Invalid time step")
        if self.paused or self.left == 0 then return false end
        self.left = math.max(0, self.left - dt)
        return self.left == 0
    end
    t:reset(seconds)
    return t
end
return Timer
