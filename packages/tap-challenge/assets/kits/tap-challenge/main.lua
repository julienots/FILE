-- Logique de jeu indépendante de la scène. Voir le projet Éclats pour le HUD.
local Timer = require("assets://kits/countdown/main.lua")
local Combo = require("assets://kits/combo-score/main.lua")
local Scores = require("assets://kits/local-scores/main.lua")
local Challenge = {}
function Challenge.new(key, seconds)
    local board = Scores.new(key)
    local g = {timer=Timer.new(seconds), phase="ready", best=board:at(1) or 0}
    local function advance(self)
        -- Tirer parmi les huit autres cases, sans boucle de rejet.
        local n = math.random(1,8)
        self.target = n < self.target and n or n+1
    end
    function g:start()
        self.timer:reset()
        self.combo = Combo.new(1.2, 5)
        self.rank = nil
        self.target, self.phase = math.random(1,9), "playing"
    end
    function g:tap(index)
        if self.phase ~= "playing" or self.timer.paused then return 0 end
        if index ~= self.target then self.combo:miss() return 0 end
        advance(self)
        return self.combo:hit(10)
    end
    function g:tick(dt)
        if self.phase ~= "playing" or self.timer.paused then return false end
        self.combo:tick(dt)
        if not self.timer:tick(dt) then return false end
        self.phase = "finished"
        self.rank = board:submit("Solo", self.combo.points)
        self.best = board:at(1)
        return true
    end
    return g
end
return Challenge
