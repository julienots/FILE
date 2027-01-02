-- Le propriétaire fournit le temps de jeu, sans compter les pauses.
local Combo = {}
function Combo.new(window, cap)
    assert(type(window) == "number" and window > 0 and window < math.huge, "Invalid window")
    assert(type(cap) == "number" and cap >= 1 and cap % 1 == 0, "Invalid multiplier cap")
    local combo = {points=0, streak=0, multiplier=1, remaining=0}
    function combo:miss()
        self.streak, self.multiplier, self.remaining = 0, 1, 0
    end
    function combo:tick(dt)
        assert(type(dt) == "number" and dt >= 0 and dt < math.huge, "Invalid time step")
        if self.remaining <= dt then self:miss() else self.remaining = self.remaining - dt end
    end
    function combo:hit(basePoints)
        assert(type(basePoints) == "number" and basePoints >= 0 and basePoints % 1 == 0, "Invalid points")
        self.streak = self.streak + 1
        self.multiplier = math.min(self.streak, cap)
        self.remaining = window
        local gain = basePoints * self.multiplier
        self.points = self.points + gain
        return gain
    end
    return combo
end
return Combo
