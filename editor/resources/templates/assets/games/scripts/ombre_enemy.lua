-- Créatures d'Ombreval (propriété kind) :
--   slime  : poursuit le héros en sautillant ;
--   wolf   : rapide ; s'arrête, gronde (0,5 s) puis bondit ;
--   bat    : vole droit sur le héros en zigzaguant ;
--   archer : garde ses distances et tire des flèches (éclat orange avant le tir) ;
--   brute  : charge en ligne droite ; étourdie contre un mur (dégâts doublés) ;
--   mage   : se téléporte quand on l'approche et lance trois orbes en éventail ;
--   minion : petit slime invoqué par le Gardien ;
--   boss   : le Gardien. Écrasement annoncé par une zone rouge, invoque des loups ; furieux à mi-vie :
--            pluie de rochers et anneau d'orbes.
-- Rangées dans « Region N/Enemies » : positions du monde par worldPosition(), positions locales
-- (setPosition) = monde - décalage de la région.
local G = require("assets://games/scripts/common.lua")
local M = require("assets://games/scripts/ombre_model.lua")
local ANIMATED = { wolf = true, bat = true, minion = true, archer = true, brute = true, mage = true, boss = true }

local HP = { slime = 5, wolf = 7, bat = 3, minion = 3, archer = 6, brute = 18, mage = 9, boss = 140 }
local HIT = { slime = 1, wolf = 2, bat = 1, minion = 1, archer = 1, brute = 3, mage = 1, boss = 3 }
local COLOR = { slime = { 0.5, 1, 0.45 }, minion = { 0.5, 1, 0.45 }, wolf = { 0.7, 0.7, 0.8 }, bat = { 0.75, 0.55, 1 },
                archer = { 0.95, 0.92, 0.8 }, brute = { 0.7, 0.68, 0.65 }, mage = { 0.7, 0.4, 1 }, boss = { 1, 0.5, 0.3 } }

local Enemy = { properties = { kind = "slime", sight = 11, spacing = 90, slamRadius = 3.5 } }

function Enemy:onStart()
    self.game = agr.find("Game"):script()
    self.sprite = self.entity:find("Sprite")
    self.shadow = self.entity:find("Shadow")
    self.telegraph = self.entity:find("Telegraph")
    self:reset()
end

-- Région et décalage recalculés à chaque réapparition (les clones naissent n'importe où).
function Enemy:locate()
    local wx, _, wz = self.entity:worldPosition()
    local lx, _, lz = self.entity:position()
    self.ox, self.oz = wx - lx, wz - lz
    self.region = math.floor((wx + self.spacing / 2) / self.spacing) + 1
end

function Enemy:reset()
    self:locate()
    self.life = HP[self.kind] or 4
    self.maxLife = self.life
    self.dead, self.furious = false, false
    self.t, self.repath, self.cooldown, self.flash, self.stun = math.random() * 6, 0, 0.6, 0, 0
    self.summon, self.slamIn, self.rocksIn, self.ringIn, self.phase, self.phaseTime = 7, 3.5, 4, 6, "chase", 0
    self.shootIn, self.chargeIn, self.blinkIn, self.lungeIn = 1.5 + math.random(), 2, 0, 1 + math.random()
    if self.kind ~= "bat" then self.entity:stopNavigation() end
    if self.sprite then
        agr.stopTweens(self.sprite)
        self.sprite:setScale(1, 1, 1)
        self.sprite:setPosition(0, 0, 0)
    end
    if self.telegraph then self.telegraph:set("SpriteRenderer", "color", { 1, 0.2, 0.1, 0 }) end
    if self.kind == "boss" then self.entity:set("NavAgent", "speed", 3.0) end
end

function Enemy:tint(c)
    local key = c[1] .. "," .. c[2] .. "," .. c[3]
    if key == self.tintKey then return end
    self.tintKey = key
    M.tint(self, self.sprite, c)
end

-- Animation du modèle 3D : vitesse au sol (Idle / Walk) et coup (trigger « attack »).
function Enemy:animate(dt, x, z, hx, hz)
    if not self.sprite then return end
    local speed = 0
    if self.lastX and dt > 0 then speed = G.distance(x, z, self.lastX, self.lastZ) / dt end
    self.lastX, self.lastZ = x, z
    local mx, mz = hx - x, hz - z
    if self.phase == "lunge" or self.phase == "charge" then mx, mz = self.cx or mx, self.cz or mz end
    M.face(self, self.sprite, mx, mz, dt, self.kind == "boss" and 5 or 9)
    if ANIMATED[self.kind] then self.sprite:setParameter("speed", math.min(speed, 8)) end
end

function Enemy:strike()
    if self.sprite and ANIMATED[self.kind] then self.sprite:setTrigger("attack") end
end

function Enemy:setWorld(wx, y, wz)
    self.entity:setPosition(wx - self.ox, y, wz - self.oz)
end

function Enemy:onUpdate(dt)
    local game = self.game
    if self.dead or not game or game.state ~= "playing" or game.region ~= self.region then
        if self.kind ~= "bat" and not self.dead then self.entity:stopNavigation() end
        return
    end
    local hero = agr.find("Hero")
    local x, y, z = self.entity:worldPosition()
    local hx, hy, hz = hero:position()
    local d = G.distance(x, z, hx, hz)
    self.t = self.t + dt
    self.cooldown = self.cooldown - dt
    self.flash = self.flash - dt
    self.stun = self.stun - dt
    if self.kind == "bat" then
        if d < self.sight and self.stun <= 0 then
            local nx, nz = (hx - x) / math.max(d, 0.01), (hz - z) / math.max(d, 0.01)
            local side = math.sin(self.t * 3) * 0.45
            self:setWorld(x + (nx - nz * side) * 3.4 * dt, 1.2 + math.sin(self.t * 5) * 0.3, z + (nz + nx * side) * 3.4 * dt)
        end
        if self.shadow then self.shadow:setPosition(0, -y + 0.02, 0) end
    elseif self.kind == "boss" then self:bossUpdate(dt, d, hx, hz)
    elseif self.kind == "archer" then self:rangedUpdate(dt, d, x, z, hx, hz, 5, 9)
    elseif self.kind == "mage" then self:mageUpdate(dt, d, x, z, hx, hz)
    elseif self.kind == "brute" then self:bruteUpdate(dt, d, x, z, hx, hz)
    elseif self.kind == "wolf" then self:wolfUpdate(dt, d, x, z, hx, hz)
    else
        self.repath = self.repath - dt
        if self.stun <= 0 and d < self.sight and self.repath <= 0 then
            self.entity:navigateTo(hx, 0, hz)
            self.repath = 0.4
        end
        if self.sprite then
            local h = math.abs(math.sin(self.t * 7))
            self.sprite:setPosition(0, h * 0.3, 0)
            self.sprite:setScale(1.15 - 0.25 * h, 0.85 + 0.25 * h, 1.15 - 0.25 * h)
        end
    end
    local base = { 1, 1, 1, 1 }
    if self.kind == "boss" then base = self.furious and { 1, 0.6, 0.55, 1 } or { 1, 1, 1, 1 }
    elseif self.phase == "windup" then base = { 1, 0.55, 0.3, 1 }
    elseif self.phase == "stunned" then base = { 0.7, 0.7, 1, 1 } end
    self:tint(self.flash > 0 and { 1, 0.25, 0.25, 1 } or base)
    self:animate(dt, x, z, hx, hz)
    -- contact
    local reach = self.kind == "boss" and 2.2 or (self.kind == "brute" and 1.3 or 0.95)
    if self.kind ~= "archer" and self.kind ~= "mage" and self.phase ~= "stunned" and d < reach and math.abs(hy - y) < 1.6 and self.cooldown <= 0 then
        hero:script():damage(HIT[self.kind] or 1, self.entity)
        self:strike()
        self.cooldown = 1
    end
end

function Enemy:shoot(proto, x, z, yaw, height)
    self:strike()
    local s = agr.clone(agr.find(proto), false)
    s:setName("Shot")
    s:setRotation(0, yaw, 0)
    local a = math.rad(yaw)
    s:setPosition(x + math.cos(a) * 0.8, height or 1.0, z - math.sin(a) * 0.8)
    return s
end

local function yawTo(x, z, tx, tz) return math.deg(math.atan(-(tz - z), tx - x)) end

-- Tireur (archer) : reste entre `near` et `far` mètres, tire toutes les 2,5 s environ.
function Enemy:rangedUpdate(dt, d, x, z, hx, hz, near, far)
    self.repath = self.repath - dt
    if self.repath <= 0 then
        self.repath = 0.6
        if d < near then
            local nx, nz = (x - hx) / math.max(d, 0.01), (z - hz) / math.max(d, 0.01)
            self.entity:navigateTo(x + nx * 4, 0, z + nz * 4)
        elseif d > far and d < 18 then
            self.entity:navigateTo(hx, 0, hz)
        else
            self.entity:stopNavigation()
        end
    end
    if self.phase == "windup" then
        self.phaseTime = self.phaseTime + dt
        if self.phaseTime >= 0.5 then
            self.phase = "chase"
            self:shoot("Arrow Prototype", x, z, yawTo(x, z, hx, hz))
            agr.audio.play("assets://audio/swing.wav", { volume = 0.5, pitch = 1.5 })
        end
    else
        self.shootIn = self.shootIn - dt
        if self.shootIn <= 0 and d < 15 then
            self.phase, self.phaseTime = "windup", 0
            self.shootIn = 2.2 + math.random() * 0.8
            if self.sprite then agr.tween(self.sprite, { scale = { 1, 1, 1 } }, 0.5, { from = { 1.15, 0.9, 1 }, ease = "outBack" }) end
        end
    end
end

-- Mage : flotte, se téléporte loin du héros quand il approche, lance 3 orbes en éventail.
function Enemy:mageUpdate(dt, d, x, z, hx, hz)
    self.blinkIn = self.blinkIn - dt
    if self.sprite then self.sprite:setPosition(0, 0.25 + math.sin(self.t * 2.5) * 0.15, 0) end
    if d < 3.5 and self.blinkIn <= 0 then
        self.blinkIn = 3
        local cx = (self.region - 1) * self.spacing
        local a = math.random() * math.pi * 2
        local tx, tz = G.clamp(hx + math.cos(a) * 8, cx - 19, cx + 19), G.clamp(hz + math.sin(a) * 6, -10, 10)
        agr.fx.burst(x, 1, z, { count = 24, color = { 0.7, 0.4, 1 }, speed = 4, life = 0.5 })
        self.entity:stopNavigation()
        self:setWorld(tx, 0, tz)
        agr.fx.burst(tx, 1, tz, { count = 24, color = { 0.7, 0.4, 1 }, speed = 4, life = 0.5 })
        agr.audio.play("assets://audio/magic.wav", { volume = 0.4, pitch = 1.6 })
        return
    end
    self:rangedCast(dt, d, x, z, hx, hz)
end

function Enemy:rangedCast(dt, d, x, z, hx, hz)
    if self.phase == "windup" then
        self.phaseTime = self.phaseTime + dt
        if self.phaseTime >= 0.7 then
            self.phase = "chase"
            local yaw = yawTo(x, z, hx, hz)
            for i = -1, 1 do self:shoot("Orb Prototype", x, z, yaw + i * 18, 1.2) end
            agr.audio.play("assets://audio/magic.wav", { volume = 0.5, pitch = 0.8 })
        end
    else
        self.shootIn = self.shootIn - dt
        if self.shootIn <= 0 and d < 14 then
            self.phase, self.phaseTime = "windup", 0
            self.shootIn = 2.6 + math.random()
            if self.sprite then agr.tween(self.sprite, { scale = { 1, 1, 1 } }, 0.7, { from = { 0.85, 1.25, 1 }, ease = "outBack" }) end
        end
    end
end

-- Loup : poursuit, puis à moins de 5 m gronde (0,5 s) et bondit (0,35 s).
function Enemy:wolfUpdate(dt, d, x, z, hx, hz)
    self.phaseTime = self.phaseTime + dt
    if self.phase == "chase" then
        self.repath = self.repath - dt
        self.lungeIn = self.lungeIn - dt
        if self.stun <= 0 and d < self.sight and self.repath <= 0 then
            self.entity:navigateTo(hx, 0, hz)
            self.repath = 0.3
        end
        if self.sprite then
            self.sprite:setPosition(0, math.abs(math.sin(self.t * 10)) * 0.12, 0)
        end
        if d < 5 and self.lungeIn <= 0 then
            self.phase, self.phaseTime = "windup", 0
            self.entity:stopNavigation()
            self.cx, self.cz = (hx - x) / math.max(d, 0.01), (hz - z) / math.max(d, 0.01)
        end
    elseif self.phase == "windup" then
        if self.sprite then self.sprite:setScale(1.1, 0.85, 1) end
        if self.phaseTime >= 0.5 then
            self.phase, self.phaseTime = "lunge", 0
            self:strike()
            agr.audio.play("assets://audio/swing.wav", { volume = 0.4, pitch = 0.7 })
        end
    elseif self.phase == "lunge" then
        local step = 12 * dt
        local hit = agr.physics3d.raycast(x, 0.6, z, self.cx, 0, self.cz, step + 0.6)
        if (hit and hit.entity ~= agr.find("Hero")) or self.phaseTime > 0.35 then
            self.phase, self.phaseTime, self.lungeIn = "chase", 0, 1.8 + math.random()
            if self.sprite then self.sprite:setScale(1, 1, 1) end
        else
            local lx, ly, lz = self.entity:position()
            self.entity:setPosition(lx + self.cx * step, ly, lz + self.cz * step)
        end
    end
end

-- Brute : marche, se prépare (0,7 s) puis charge ; contre un mur : étourdie 1,6 s.
function Enemy:bruteUpdate(dt, d, x, z, hx, hz)
    self.phaseTime = self.phaseTime + dt
    if self.phase == "chase" then
        self.repath = self.repath - dt
        self.chargeIn = self.chargeIn - dt
        if self.repath <= 0 then
            self.entity:navigateTo(hx, 0, hz)
            self.repath = 0.5
        end
        if self.sprite then self.sprite:setPosition(0, math.abs(math.sin(self.t * 4)) * 0.08, 0) end
        if d < 7 and self.chargeIn <= 0 then
            self.phase, self.phaseTime = "windup", 0
            self.entity:stopNavigation()
            self.cx, self.cz = (hx - x) / math.max(d, 0.01), (hz - z) / math.max(d, 0.01)
            agr.audio.play("assets://audio/slam.wav", { volume = 0.35, pitch = 1.6 })
        end
    elseif self.phase == "windup" then
        if self.sprite then self.sprite:setPosition(math.sin(self.phaseTime * 50) * 0.06, 0, 0) end
        if self.phaseTime >= 0.7 then self.phase, self.phaseTime = "charge", 0 end
    elseif self.phase == "charge" then
        local step = 11 * dt
        local hero = agr.find("Hero")
        local hit = agr.physics3d.raycast(x, 0.8, z, self.cx, 0, self.cz, step + 0.9)
        if hit and hit.entity ~= hero then
            self.phase, self.phaseTime = "stunned", 0
            agr.fx.shake(0.35, 0.3)
            agr.audio.play("assets://audio/slam.wav", { volume = 0.6, pitch = 1.2 })
            agr.fx.burst(x + self.cx, 1.2, z + self.cz, { count = 20, color = { 0.8, 0.75, 0.6 }, speed = 4, life = 0.5, additive = false })
            agr.fx.popup(x, 3, z, "?!", { color = { 0.8, 0.85, 1 }, size = 56, duration = 1.2 })
        elseif self.phaseTime > 0.9 then
            self.phase, self.phaseTime, self.chargeIn = "chase", 0, 2.5
        else
            local lx, ly, lz = self.entity:position()
            self.entity:setPosition(lx + self.cx * step, ly, lz + self.cz * step)
            if d < 1.3 and self.cooldown <= 0 then
                hero:script():damage(3, self.entity)
                self.cooldown = 1
            end
        end
    elseif self.phase == "stunned" then
        if self.phaseTime >= 1.6 then self.phase, self.phaseTime, self.chargeIn = "chase", 0, 2.5 end
    end
end

-- Le Gardien : poursuite, préparation (zone rouge), écrasement, récupération (vulnérable).
function Enemy:bossUpdate(dt, d, hx, hz)
    self.phaseTime = self.phaseTime + dt
    if self.phase == "chase" then
        self.repath = self.repath - dt
        if self.repath <= 0 then
            self.entity:navigateTo(hx, 0, hz)
            self.repath = 0.4
        end
        if self.sprite then self.sprite:setPosition(0, math.abs(math.sin(self.t * 3)) * 0.25, 0) end
        self.slamIn = self.slamIn - dt
        self.summon = self.summon - dt
        if self.furious then
            self.rocksIn = self.rocksIn - dt
            self.ringIn = self.ringIn - dt
            if self.rocksIn <= 0 then
                self.rocksIn = 7
                self:rockRain(hx, hz)
            elseif self.ringIn <= 0 then
                self.ringIn = 5.5
                self:orbRing()
            end
        end
        if self.slamIn <= 0 and d < 9 then
            self.phase, self.phaseTime = "windup", 0
            self.entity:stopNavigation()
            if self.telegraph then
                agr.tween(self.telegraph, { alpha = 0.6 }, 0.9, { from = 0 })
                agr.tween(self.telegraph, { scale = { 1, 1, 1 } }, 0.9, { from = { 0.2, 0.2, 1 }, ease = "outCubic" })
            end
            if self.sprite then agr.tween(self.sprite, { scale = { 0.88, 1.25, 1 }, position = { 0, 1.0, 0 } }, 0.9, { ease = "outQuad" }) end
        elseif self.summon <= 0 then
            self.summon = self.furious and 8 or 10
            self:summonPack()
        end
    elseif self.phase == "windup" and self.phaseTime >= 0.9 then
        self.phase, self.phaseTime = "recover", 0
        self:slam()
    elseif self.phase == "recover" and self.phaseTime >= (self.furious and 0.7 or 1.1) then
        self.phase = "chase"
        self.slamIn = self.furious and 3 or 4.5
    end
end

function Enemy:slam()
    self:strike()
    local x, _, z = self.entity:worldPosition()
    agr.audio.play("assets://audio/slam.wav", { volume = 0.9 })
    agr.fx.shake(0.75, 0.6)
    agr.fx.burst(x, 0.2, z, { count = 60, color = { 0.85, 0.6, 0.4 }, endColor = { 0.5, 0.35, 0.25, 0 }, speed = 9, life = 0.7,
                              size = 0.4, spread = "ring", gravity = -4, additive = false })
    if self.sprite then agr.tween(self.sprite, { scale = { 1, 1, 1 }, position = { 0, 0, 0 } }, 0.35, { from = { 1.3, 0.65, 1 }, ease = "outElastic" }) end
    if self.telegraph then agr.tween(self.telegraph, { alpha = 0 }, 0.3) end
    local hero = agr.find("Hero")
    local hx, _, hz = hero:position()
    local hs = hero:script()
    if G.distance(x, z, hx, hz) < self.slamRadius and not (hs.dash and hs.dash > 0) then hs:damage(4, self.entity) end
end

-- Quatre rochers tombent autour du héros, annoncés par des cercles rouges.
function Enemy:rockRain(hx, hz)
    local group = self.entity:parent()
    for i = 1, 4 do
        local rock = group:find("Boulder " .. i)
        if rock then
            local a, r = math.random() * math.pi * 2, (i == 1) and 0 or (1.5 + math.random() * 3)
            local wx, wz = hx + math.cos(a) * r, hz + math.sin(a) * r
            rock:setPosition(wx - self.ox, 0, wz - self.oz)
            rock:setActive(true)
            local zone, stone = rock:find("Zone"), rock:find("Sprite")
            agr.tween(zone, { alpha = 0.55 }, 1.0, { from = 0 })
            agr.tween(stone, { position = { 0, 0, 0 } }, 1.0, { from = { 0, 12, 0 }, ease = "inQuad", onDone = function()
                if self.game.state ~= "playing" then
                    rock:setActive(false)
                    return
                end
                agr.fx.burst(wx, 0.4, wz, { count = 24, color = { 0.6, 0.5, 0.4 }, speed = 5, life = 0.5, additive = false })
                agr.fx.shake(0.25, 0.25)
                agr.audio.play("assets://audio/slam.wav", { volume = 0.4, pitch = 1.3 })
                local hero = agr.find("Hero")
                local px, _, pz = hero:position()
                if G.distance(px, pz, wx, wz) < 1.3 then hero:script():damage(3, rock) end
                agr.tween(zone, { alpha = 0 }, 0.2, { onDone = function() rock:setActive(false) end })
            end })
        end
    end
    self.game:say("Le plafond s'effondre !", 1.5)
end

function Enemy:orbRing()
    local x, _, z = self.entity:worldPosition()
    for i = 0, 9 do self:shoot("Orb Prototype", x, z, i * 36 + self.t * 20, 1.4) end
    agr.audio.play("assets://audio/magic.wav", { volume = 0.7, pitch = 0.6 })
    agr.fx.burst(x, 1.5, z, { count = 40, color = { 0.8, 0.4, 1 }, speed = 6, life = 0.6, spread = "ring" })
end

function Enemy:summonPack()
    local proto = agr.find(self.furious and "Wolf Prototype" or "Minion Prototype")
    local lx, _, lz = self.entity:position()
    for i = 1, 2 do
        local m = agr.clone(proto, self.entity:parent())
        m:setName(self.furious and "Summon" or "Minion")
        m:setPosition(lx + (i == 1 and 2.5 or -2.5), 0, lz + 1.5)
        local wx, _, wz = m:worldPosition()
        agr.fx.burst(wx, 0.4, wz, { count = 16, color = { 0.6, 0.9, 0.5 }, speed = 3, life = 0.5, spread = "up" })
    end
    self.game:say(self.furious and "Le Gardien appelle ses loups !" or "Le Gardien invoque des créatures !", 1.5)
end

function Enemy:hit(n, from, heavy)
    if self.dead then return end
    if self.phase == "stunned" or (self.kind == "boss" and self.phase == "recover") then n = n * 2 end
    self.life = self.life - n
    self.flash = 0.12
    local x, y, z = self.entity:position()
    local wx, wy, wz = self.entity:worldPosition()
    local hx, _, hz = from:worldPosition()
    local d = math.max(0.01, G.distance(wx, wz, hx, hz))
    local push = (self.kind == "boss" or self.kind == "brute") and 0.15 or (heavy and 1.8 or 1.0)
    if self.phase ~= "charge" and self.phase ~= "lunge" then self.entity:setPosition(x + (wx - hx) / d * push, y, z + (wz - hz) / d * push) end
    if self.kind ~= "bat" and self.kind ~= "boss" and self.kind ~= "brute" then self.entity:stopNavigation() end
    self.stun, self.repath = (self.kind == "boss" or self.kind == "brute") and 0 or (heavy and 0.6 or 0.3), 0.3
    local c = COLOR[self.kind] or { 1, 1, 1 }
    agr.fx.burst(wx, wy + 0.6, wz, { count = 14, color = c, speed = 4.5, life = 0.45, size = 0.2 })
    agr.fx.popup(wx, wy + (self.kind == "boss" and 4.2 or 1.9), wz, tostring(n), { color = heavy and { 1, 0.75, 0.25 } or { 1, 0.95, 0.85 }, size = heavy and 66 or 52 })
    if self.sprite and self.kind ~= "boss" and self.kind ~= "brute" then
        agr.tween(self.sprite, { scale = { 1, 1, 1 } }, 0.3, { from = { 1.4, 0.65, 1 }, ease = "outElastic" })
    end
    if self.kind == "boss" then
        self.game:bossHealth(math.max(0, self.life) / self.maxLife)
        if not self.furious and self.life <= self.maxLife / 2 then
            self.furious = true
            self.rocksIn, self.ringIn = 2, 4.5
            self.entity:set("NavAgent", "speed", 4.0)
            agr.fx.popup(wx, wy + 5, wz, "FUREUR !", { color = { 1, 0.4, 0.2 }, size = 76, duration = 1.4 })
            agr.fx.shake(0.5, 0.5)
            self.game:say("Le Gardien entre en fureur !", 2)
        end
    end
    if self.life <= 0 then self:die(wx, wy, wz) end
end

function Enemy:die(wx, wy, wz, silent)
    self.dead = true
    if self.kind ~= "bat" then self.entity:stopNavigation() end
    local c = COLOR[self.kind] or { 1, 1, 1 }
    local boss = self.kind == "boss"
    agr.fx.burst(wx, wy + 0.6, wz, { count = boss and 140 or 30, color = c, endColor = { 1, 0.9, 0.5, 0 }, speed = boss and 9 or 6,
                                     life = boss and 1.3 or 0.6, size = boss and 0.45 or 0.25, texture = "assets://games/sparkle.png" })
    agr.audio.play("assets://audio/coin.wav", { volume = 0.5, pitch = 0.7 })
    local entity, name = self.entity, self.entity:name()
    local transient = name == "Minion" or name == "Summon"
    if not silent then self.game:enemyDefeated(transient and "minion" or self.kind, wx, wy, wz) end
    local function gone()
        if not entity:isValid() then return end
        if transient then entity:destroy() else entity:setActive(false) end
    end
    if self.sprite then agr.tween(self.sprite, { scale = { 1.6, 0.05, 1.6 } }, boss and 0.9 or 0.2, { ease = "inBack", onDone = gone })
    else gone() end
    if boss then self.game:bossDefeated() end
end

return Enemy
