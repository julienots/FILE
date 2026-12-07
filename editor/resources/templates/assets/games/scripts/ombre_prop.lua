-- Éléments d'Ombreval (propriété kind) :
--   npc    : villageois (Maëlle, Bram, Lio) qui respirent et regardent le héros ; ombre_game.lua gère
--            les dialogues ; un « ! » flotte au-dessus d'eux quand ils ont du nouveau ;
--   shrine : sanctuaire (repos, sauvegarde, voyage rapide) qui luit doucement ;
--   sign   : panneau (texte lu avec Action / E) ;
--   pot    : jarre que l'épée brise (or, potion parfois) ;
--   chest  : coffre qui s'ouvre au contact (or), une seule fois par partie ;
--   spikes : piège à pics (rentrés, ils tremblent, puis sortent) ;
--   plate  : dalle de l'énigme du Sanctuaire.
local G = require("assets://games/scripts/common.lua")
local M = require("assets://games/scripts/ombre_model.lua")

local Prop = { properties = { kind = "pot", text = "", npc = "", phase = 0, index = 0, spacing = 90 } }

local CYCLE = { down = 1.6, warn = 0.5, up = 1.0 }

function Prop:onStart()
    self.game = agr.find("Game"):script()
    self.sprite = self.entity:find("Sprite")
    self.mark = self.entity:find("Mark")
    local wx = self.entity:worldPosition()
    self.region = math.floor((wx + self.spacing / 2) / self.spacing) + 1
    self.t = math.random() * 3
    self:reset()
    if self.mark then agr.tween(self.mark, { position = { 0, 2.6, 0 } }, 0.6, { loop = "yoyo", ease = "inOutSine" }) end
end

function Prop:reset()
    self.broken, self.near, self.on = false, false, false
    self.opened = self.kind == "chest" and self.game and self.game:isChestOpened(self.region, self.entity:name()) or false
    self.t = self.phase + (self.t or 0)
    self.state = "down"
    if self.kind == "chest" then
        self.lid = self.lid or self.entity:find("Lid")
        if self.lid then agr.stopTweens(self.lid); self.lid:setRotation(self.opened and -110 or 0, 0, 0) end
    end
    if self.kind == "spikes" and self.sprite then self.sprite:setScale(1, 0.12, 1) end
end

function Prop:active()
    return self.game and self.game.state == "playing" and self.game.region == self.region
end

function Prop:onUpdate(dt)
    self.t = self.t + dt
    if self.kind == "npc" and self.sprite then  -- respiration, regard vers le héros
        self.sprite:setScale(1, 1 + math.sin(self.t * 2.2) * 0.025, 1)
        local hx, _, hz = agr.find("Hero"):position()
        local x, _, z = self.entity:worldPosition()
        if G.distance(x, z, hx, hz) < 7 then M.face(self, self.sprite, hx - x, hz - z, dt, 5)
        else M.face(self, self.sprite, 0, 1, dt, 3) end
    elseif self.kind == "shrine" then
        self.entity:set("PointLight", "intensity", 3.5 + math.sin(self.t * 2) * 1.2)
    end
    if not self:active() then return end
    local hero = agr.find("Hero")
    local hx, hy, hz = hero:position()
    local x, _, z = self.entity:worldPosition()
    local d = G.distance(x, z, hx, hz)
    if self.kind == "chest" then
        if not self.opened and d < 1.5 then self:open() end
    elseif self.kind == "spikes" then
        self:spikes(hero, hx, hy, hz, x, z)
    elseif self.kind == "plate" then
        local on = d < 0.95
        if on and not self.on then self.game:pressPlate(self.index) end
        self.on = on
    end
end

function Prop:spikes(hero, hx, hy, hz, x, z)
    local total = CYCLE.down + CYCLE.warn + CYCLE.up
    local t = self.t % total
    local state = t < CYCLE.down and "down" or (t < CYCLE.down + CYCLE.warn and "warn" or "up")
    if state ~= self.state then
        self.state = state
        if self.sprite then
            if state == "warn" then agr.tween(self.sprite, { scale = { 1, 0.35, 1 } }, 0.15, { ease = "outQuad" })
            elseif state == "up" then
                agr.tween(self.sprite, { scale = { 1, 1, 1 } }, 0.08, { ease = "outBack" })
                if G.distance(x, z, hx, hz) < 8 then agr.audio.play("assets://audio/swing.wav", { volume = 0.35, pitch = 1.8 }) end
            else agr.tween(self.sprite, { scale = { 1, 0.12, 1 } }, 0.3, { ease = "inQuad" }) end
        end
    end
    if self.sprite then self.sprite:setPosition(state == "warn" and math.sin(self.t * 60) * 0.04 or 0, 0, 0) end
    if state == "up" and math.abs(hx - x) < 1.0 and math.abs(hz - z) < 1.0 and hy < 0.4 then
        hero:script():damage(2, self.entity)
    end
end

function Prop:hit(n, from)
    if self.kind ~= "pot" or self.broken then return end
    self.broken = true
    local x, y, z = self.entity:worldPosition()
    agr.audio.play("assets://audio/hit.wav", { volume = 0.6, pitch = 1.4 })
    agr.fx.burst(x, y + 0.5, z, { count = 18, color = { 0.75, 0.45, 0.3 }, speed = 4, life = 0.5, size = 0.2, additive = false, gravity = -9 })
    local roll = math.random()
    if roll < 0.55 then
        self.game:addGold(2, x, y, z)
    elseif roll < 0.7 and self.game.data.potions < self.game:potionMax() then
        self.game.data.potions = self.game.data.potions + 1
        agr.fx.popup(x, y + 1.2, z, "+1 potion", { color = { 1, 0.5, 0.6 }, size = 44 })
        self.game:hud()
    end
    self.entity:setActive(false)
end

function Prop:open()
    self.opened = true
    local x, y, z = self.entity:worldPosition()
    self.lid = self.lid or self.entity:find("Lid")
    if self.lid then agr.tween(self.lid, { rotation = { -110, 0, 0 } }, 0.45, { from = { 0, 0, 0 }, ease = "outBack" }) end
    if self.sprite then agr.tween(self.sprite, { scale = { 1, 1, 1 } }, 0.4, { from = { 1.2, 0.8, 1.2 }, ease = "outElastic" }) end
    agr.audio.play("assets://audio/gem.wav", { volume = 0.7, pitch = 1.1 })
    agr.fx.burst(x, y + 0.8, z, { count = 40, color = { 1, 0.85, 0.3 }, speed = 5, life = 0.9, size = 0.3, spread = "up",
                                  texture = "assets://games/sparkle.png" })
    self.game:chestOpened(self.entity)
    self.game:addGold(10 + self.region * 5, x, y + 0.6, z)
end

function Prop:setLit(lit)
    M.tint(self, self.sprite, lit and { 0.85, 0.7, 1, 1 } or { 0.5, 0.45, 0.55, 1 })
    self.entity:set("PointLight", "intensity", lit and 4 or 0)
end

return Prop
