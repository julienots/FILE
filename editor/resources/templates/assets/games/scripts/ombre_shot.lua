-- Projectiles d'Ombreval : éclair magique du héros (owner = "hero") ou flèches et orbes ennemis
-- (owner = "foe"). Filent droit devant (axe +X tourné à la création), se brisent sur les murs ;
-- l'épée détruit les tirs ennemis (parade).
local G = require("assets://games/scripts/common.lua")

local Shot = { properties = { owner = "foe", speed = 10, damage = 2, life = 3 } }

function Shot:onStart()
    local _, yaw = self.entity:rotation()
    local a = math.rad(yaw)
    self.dx, self.dz = math.cos(a), -math.sin(a)
    self.t = 0
    self.game = agr.find("Game"):script()
    if self.owner == "hero" then self.damage = self.game.heroBoltDamage or self.damage end
    self.id = self.game:registerShot(self.entity)
end

function Shot:remove(burst)
    if not self.entity:isValid() then return end
    local x, y, z = self.entity:position()
    if burst then
        local c = self.owner == "hero" and { 0.5, 0.75, 1 } or { 0.8, 0.5, 1 }
        agr.fx.burst(x, y, z, { count = 10, color = c, speed = 3, life = 0.3, size = 0.15 })
    end
    self.game.shots[self.id] = nil
    self.entity:destroy()
end

function Shot:onUpdate(dt)
    if self.game.state ~= "playing" then
        if self.game.state ~= "paused" and self.game.state ~= "dialog" then self:remove(false) end
        return
    end
    self.t = self.t + dt
    if self.t > self.life then return self:remove(false) end
    local x, y, z = self.entity:position()
    local step = self.speed * dt
    local hero = agr.find("Hero")
    local hit = agr.physics3d.raycast(x, y, z, self.dx, 0, self.dz, step + 0.3)
    if self.owner == "hero" then
        for _, foe in ipairs(self.game:enemies()) do
            local fx, fy, fz = foe:worldPosition()
            local s = foe:script()
            local r = s.kind == "boss" and 2.0 or 0.9
            if G.distance(x, z, fx, fz) < r then
                s:hit(self.damage, self.entity)
                agr.audio.play("assets://audio/hit.wav", { volume = 0.6, pitch = 1.3 })
                return self:remove(true)
            end
        end
        if hit and hit.entity ~= hero then return self:remove(true) end
    else
        local hx, hy, hz = hero:position()
        if (G.distance(x, z, hx, hz) < 0.6 and y - hy > 0 and y - hy < 1.8) or (hit and hit.entity == hero) then
            hero:script():damage(self.damage, self.entity)
            return self:remove(true)
        end
        if hit then return self:remove(true) end
    end
    self.entity:setPosition(x + self.dx * step, y, z + self.dz * step)
end

function Shot:parry()
    local x, y, z = self.entity:position()
    agr.fx.popup(x, y + 0.8, z, "Parade !", { color = { 0.7, 0.9, 1 }, size = 44 })
    agr.audio.play("assets://audio/hit.wav", { volume = 0.6, pitch = 1.8 })
    self:remove(true)
end

return Shot
