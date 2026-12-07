-- Caméra 2.5D d'Ombreval : suit le héros en restant inclinée (même angle que les sprites), regarde un
-- peu devant lui, sans sortir de la région courante.
local Cam = { properties = { target = "Hero", height = 11, back = 13, smoothing = 5, spacing = 90, margin = 13 } }

function Cam:onStart()
    self.t = agr.find(self.target)
    self.entity:setRotation(-math.deg(math.atan(self.height, self.back)), 0, 0)
    self.lookX, self.lookZ = 0, 0
    if self.t then
        local x, y, z = self:goal()
        self.entity:setPosition(x, y, z)
    end
end

function Cam:goal()
    local tx, ty, tz = self.t:position()
    local hs = self.t:script()
    self.lookX = self.lookX + (((hs and hs.aimX) or 0) * 1.5 - self.lookX) * 0.04
    self.lookZ = self.lookZ + (((hs and hs.aimZ) or 0) * 1.0 - self.lookZ) * 0.04
    local region = math.floor((tx + self.spacing / 2) / self.spacing)
    local cx = region * self.spacing
    tx = math.max(cx - 22 + self.margin, math.min(cx + 22 - self.margin, tx + self.lookX))
    return tx, math.min(ty, 2) + self.height, math.max(-5, math.min(6, tz + self.lookZ)) + self.back
end

function Cam:onUpdate(dt)
    if not self.t or not self.t:isValid() then return end
    local gx, gy, gz = self:goal()
    local x, y, z = self.entity:position()
    local k = math.min(1, self.smoothing * dt)
    if math.abs(gx - x) > 25 then k = 1 end  -- changement de région : saut direct
    self.entity:setPosition(x + (gx - x) * k, y + (gy - y) * k, z + (gz - z) * k)
end

return Cam
