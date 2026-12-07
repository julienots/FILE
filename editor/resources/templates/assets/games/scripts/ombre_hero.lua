-- Héros d'Ombreval. Déplacement : ZQSD / flèches / stick ; épée (combo de 3 coups, le 3e plus
-- large et plus fort) : J, Espace, bouton X ou « Épée » ; roulade (invulnérable) : Maj, L, bouton B ou
-- « Roulade » ; magie (2 mana, projectile) : K, bouton Y ou « Magie » ; potion : H, R ou « Potion ».
-- Vie, mana (se recharge seul) et dégâts viennent du niveau et de l'équipement (ombre_game.lua).
local G = require("assets://games/scripts/common.lua")
local M = require("assets://games/scripts/ombre_model.lua")

local Hero = {
    properties = { speed = 6, attackRange = 2.1, attackCooldown = 0.22, comboWindow = 0.5, dashSpeed = 15, dashTime = 0.2,
                   dashCooldown = 0.6, manaRegen = 0.6, boltCost = 2, potionHeal = 10 },
}

function Hero:onStart()
    self.game = agr.find("Game"):script()
    self.sprite = self.entity:find("Sprite")
    self.shadow = self.entity:find("Shadow")
    self.slash = self.entity:find("Slash")
    self.maxHealth = self.maxHealth or 10
    self.maxMana = self.maxMana or 10
    self.power = self.power or 2
    self.health = self.health or self.maxHealth
    self.mana = self.mana or self.maxMana
    self.facing, self.aimX, self.aimZ = 1, 1, 0
    self.cooldown, self.invulnerable, self.dash, self.dashCd, self.knock, self.combo, self.comboTime, self.castCd = 0, 0, 0, 0, 0, 0, 0, 0
    self.dashX, self.dashZ = 1, 0
end

function Hero:applyStats(maxHealth, power, maxMana)
    self.maxHealth, self.power, self.maxMana = maxHealth, power, maxMana
    if self.health then self.health = math.min(self.health, maxHealth) end
    if self.mana then self.mana = math.min(self.mana, maxMana) end
end

function Hero:spawn(x, y, z)
    self.entity:setPosition(x, y, z)
    self.entity:setVelocity(0, 0, 0)
    self.invulnerable, self.dash, self.knock, self.combo = 1, 0, 0, 0
end

function Hero:button(name)
    local b = agr.find(name)
    local down = b ~= nil and b:isActive() and agr.ui.isPressed(b)
    self.held = self.held or {}
    local was = self.held[name]
    self.held[name] = down
    return down and not was
end

function Hero:squash(sx, sy)
    if not self.sprite then return end
    agr.tween(self.sprite, { scale = { 1, 1, 1 } }, 0.25, { from = { sx, sy, sx }, ease = "outBack" })
end

function Hero:onUpdate(dt)
    local e = self.entity
    local _, vy = e:velocity()
    self:updateStick()
    if not self.game or self.game.state ~= "playing" then
        e:setVelocity(0, math.min(vy, 0), 0)
        if self.sprite then self.sprite:setParameter("speed", 0) end
        return
    end
    self.cooldown = self.cooldown - dt
    self.castCd = self.castCd - dt
    self.comboTime = self.comboTime - dt
    self.invulnerable = math.max(0, self.invulnerable - dt)
    self.dash = self.dash - dt
    self.dashCd = self.dashCd - dt
    self.knock = self.knock - dt
    self.mana = math.min(self.maxMana, self.mana + self.manaRegen * dt)
    local x, y, z = e:position()
    if self.shadow then self.shadow:setPosition(0, 0.02, 0) end
    local mx, mz = agr.input.value("move_x"), -agr.input.value("move_y")
    local len = math.sqrt(mx * mx + mz * mz)
    if len > 1 then mx, mz, len = mx / len, mz / len, 1 end
    if len > 0.2 then self.aimX, self.aimZ = mx / len, mz / len end
    if (agr.input.keyPressed("LeftShift") or agr.input.keyPressed("L") or agr.input.gamepadPressed("East") or self:button("Dash"))
        and self.dashCd <= 0 then
        self.dash, self.dashCd = self.dashTime, self.dashCooldown
        self.dashX, self.dashZ = self.aimX, self.aimZ
        self.invulnerable = math.max(self.invulnerable, self.dashTime + 0.1)
        self:squash(1.35, 0.7)
        agr.audio.play("assets://audio/swing.wav", { volume = 0.5, pitch = 1.5 })
        agr.fx.burst(x, 0.2, z, { count = 12, color = { 0.9, 0.85, 0.7 }, speed = 3, life = 0.35, size = 0.2, gravity = 0, additive = false })
    end
    local slow = self.cooldown > 0 and 0.45 or 1  -- on ralentit pendant un coup d'épée
    if self.knock > 0 then
        -- recul : la physique garde la vitesse donnée par damage()
    elseif self.dash > 0 then
        e:setVelocity(self.dashX * self.dashSpeed, math.min(vy, 0), self.dashZ * self.dashSpeed)
    else
        e:setVelocity(mx * self.speed * slow, math.min(vy, 0), mz * self.speed * slow)
    end
    if mx > 0.1 then self.facing = 1 elseif mx < -0.1 then self.facing = -1 end
    if agr.input.keyPressed("J") or agr.input.keyPressed("Space") or agr.input.gamepadPressed("West") or self:button("Attack") then self:attack() end
    if agr.input.keyPressed("K") or agr.input.gamepadPressed("North") or self:button("Magic") then self:cast() end
    if agr.input.keyPressed("H") or agr.input.keyPressed("R") or self:button("PotionButton") then self:drink() end
    if self.sprite then
        M.face(self, self.sprite, self.aimX, self.aimZ, dt, 16)
        self.sprite:setParameter("speed", self.dash > 0 and 4 or len * self.speed * slow)
        local blink = self.invulnerable > 0 and self.dash <= 0 and math.floor(self.invulnerable * 14) % 2 == 0
        M.visible(self, self.sprite, not blink)
    end
    if y < -5 then  -- tombé hors du monde : retour au dernier sanctuaire
        self.game:respawn()
    end
end

function Hero:updateStick()
    local knob = agr.find("StickKnob")
    if knob then knob:set("UIRect", "position", { agr.input.value("move_x") * 70, -agr.input.value("move_y") * 70 }) end
end

-- Combo : 3 coups enchaînés dans la fenêtre ; le 3e (dégâts x2, portée et recul accrus) finit la série.
function Hero:attack()
    if self.cooldown > 0 then return end
    self.combo = (self.comboTime > 0 and self.combo < 3) and self.combo + 1 or 1
    local finisher = self.combo == 3
    self.comboTime = self.comboWindow
    self.cooldown = finisher and self.attackCooldown + 0.15 or self.attackCooldown
    agr.audio.play("assets://audio/swing.wav", { volume = 0.7, pitch = finisher and 0.75 or (0.95 + self.combo * 0.08) })
    local ax, az = self.aimX, self.aimZ
    if self.slash then
        local side = (self.combo % 2 == 0) and -1 or 1
        self.slash:setPosition(ax * 0.9, 0.75, az * 0.9)
        self.slash:setRotation(-38, 0, -90 * (ax >= 0 and 1 or -1) * side)
        self.slash:set("SpriteRenderer", "color", finisher and { 1, 0.85, 0.4, 1 } or { 1, 1, 1, 1 })
        agr.tween(self.slash, { alpha = 0 }, 0.22, { from = 1, ease = "inQuad" })
        local s = finisher and 1.5 or 1
        agr.tween(self.slash, { scale = { s, s, 1 } }, 0.15, { from = { 0.5, 0.5, 1 }, ease = "outBack" })
    end
    self:squash(1.2, 0.9)
    if self.sprite then
        M.face(self, self.sprite, ax, az)
        self.sprite:setTrigger("attack")
    end
    if finisher then  -- petit élan vers l'avant
        self.entity:setVelocity(ax * 7, 0, az * 7)
        self.knock = 0.1
    end
    local x, _, z = self.entity:position()
    local range = self.attackRange + (finisher and 0.6 or 0)
    local dmg = self.power * (finisher and 2 or 1)
    local hits = 0
    local function inArc(tx, tz, reach)
        local dx, dz = tx - x, tz - z
        local d = math.sqrt(dx * dx + dz * dz)
        if d > reach then return false end
        if d < 0.7 then return true end
        return (dx * ax + dz * az) / d > (finisher and -0.3 or 0.2)
    end
    for _, foe in ipairs(self.game:enemies()) do
        local s = foe:script()
        local fx, _, fz = foe:worldPosition()
        if inArc(fx, fz, range + (s.kind == "boss" and 1.6 or 0)) then
            s:hit(dmg, self.entity, finisher)
            hits = hits + 1
        end
    end
    for _, pot in ipairs(self.game:breakables()) do
        local px, _, pz = pot:worldPosition()
        if inArc(px, pz, range) then
            pot:script():hit(dmg, self.entity)
            hits = hits + 1
        end
    end
    for _, shot in pairs(self.game.shots) do
        if shot:isValid() then
            local s = shot:script()
            local sx, _, sz = shot:position()
            if s and s.owner == "foe" and G.distance(x, z, sx, sz) < range + 0.3 then s:parry() end
        end
    end
    if hits > 0 then
        agr.fx.hitStop(finisher and 0.1 or 0.05)
        agr.fx.shake(finisher and 0.35 or 0.18, 0.2)
        agr.audio.play("assets://audio/hit.wav", { volume = 0.8, pitch = finisher and 0.8 or 1 })
    end
end

-- Éclair magique : file dans la direction visée et traverse le premier ennemi touché.
function Hero:cast()
    if self.castCd > 0 then return end
    if self.mana < self.boltCost then
        self.game:say("Pas assez de mana", 1)
        return
    end
    self.mana = self.mana - self.boltCost
    self.castCd = 0.35
    if self.sprite then
        M.face(self, self.sprite, self.aimX, self.aimZ)
        self.sprite:setTrigger("attack")
    end
    local x, _, z = self.entity:position()
    local yaw = math.deg(math.atan(-self.aimZ, self.aimX))
    self.game.heroBoltDamage = self.power + 1
    local bolt = agr.clone(agr.find("Bolt Prototype"), false)
    bolt:setName("Bolt")
    bolt:setRotation(0, yaw, 0)
    bolt:setPosition(x + self.aimX * 0.8, 1.0, z + self.aimZ * 0.8)
    agr.audio.play("assets://audio/magic.wav", { volume = 0.6 })
    agr.fx.burst(x + self.aimX * 0.8, 1.0, z + self.aimZ * 0.8, { count = 12, color = { 0.5, 0.75, 1 }, speed = 3, life = 0.3, size = 0.2 })
    self:squash(0.9, 1.15)
    self.game:hud()
end

function Hero:drink()
    local d = self.game.data
    if d.potions <= 0 then
        self.game:say("Plus de potions", 1)
        return
    end
    if self.health >= self.maxHealth then
        self.game:say("Vie déjà pleine", 1)
        return
    end
    d.potions = d.potions - 1
    self:heal(self.potionHeal)
    local x, y, z = self.entity:position()
    agr.audio.play("assets://audio/gem.wav", { volume = 0.7, pitch = 0.7 })
    agr.fx.burst(x, y + 1, z, { count = 30, color = { 1, 0.45, 0.55 }, speed = 3, life = 0.8, spread = "up", gravity = -1 })
    agr.fx.popup(x, y + 2, z, "+" .. self.potionHeal, { color = { 1, 0.5, 0.6 }, size = 56 })
end

function Hero:damage(n, from, ignoreInvulnerability)
    if self.game.state ~= "playing" or (self.invulnerable > 0 and not ignoreInvulnerability) then return end
    self.health = self.health - n
    self.invulnerable = 1.0
    agr.device.vibrate(0.15)
    agr.audio.play("assets://audio/hurt.wav", { volume = 0.7 })
    agr.fx.flash(1, 0.1, 0.05, 0.4, 0.3)
    agr.fx.shake(0.4, 0.35)
    agr.fx.hitStop(0.07)
    local x, y, z = self.entity:position()
    agr.fx.popup(x, y + 1.8, z, "-" .. n, { color = { 1, 0.35, 0.3 }, size = 60 })
    if from and from:isValid() then
        local fx, _, fz = from:worldPosition()
        local d = math.max(0.01, G.distance(x, z, fx, fz))
        self.entity:setVelocity((x - fx) / d * 8, 0, (z - fz) / d * 8)
        self.knock = 0.2
    end
    self.game:hud()
    if self.health <= 0 then self.game:heroDied() end
end

function Hero:heal(n)
    self.health = math.min(self.maxHealth, self.health + n)
    self.game:hud()
end

return Hero
