-- Les Échos d'Ombreval (AGR ENGINE) : action-RPG 2.5D complet.
--   5 régions côte à côte : Brumeval (village), Bois des Murmures, Mines d'Ambrefer,
--   Sanctuaire des Échos, Antre du Gardien. Les grilles s'ouvrent avec la quête et les Échos.
--   Héros : vie, mana, expérience et niveaux ; équipement de la forge ; potions.
--   Quête principale (Maëlle) et deux quêtes annexes (Lio : herbes de lune, Bram : éclats).
--   Sanctuaires : repos, sauvegarde, voyage rapide. Journal, options, sauvegarde « ombreval ».
local G = require("assets://games/scripts/common.lua")

local Game = { properties = { spacing = 90, halfW = 22, regions = 5, pickupRadius = 1.0, talkRadius = 2.5 } }

local REGION = { "Village de Brumeval", "Bois des Murmures", "Mines d'Ambrefer", "Sanctuaire des Échos", "Antre du Gardien" }
local XP_LEVELS = { 10, 25, 45, 70, 100, 140, 190, 250, 320 }  -- expérience totale pour atteindre le niveau 2, 3...
local SWORD = { { "Épée rouillée", 0 }, { "Épée de fer", 1 }, { "Lame d'ambre", 3 } }
local ARMOR = { { "Tunique", 0 }, { "Armure de cuir", 4 }, { "Armure d'acier", 9 } }
local CONTROLS = { "Attack", "Dash", "Magic", "PotionButton", "Action", "Stick", "PauseButton" }
local MENU_BUTTONS = { "ContinueButton", "NewGameButton", "OptionsButton", "ResumeButton", "JournalButton", "MenuButton", "BackButton",
                       "MusicButton", "SfxButton", "RetryButton", "NextButton", "ConfirmButton", "RestButton" }
local VOLUMES = { 1, 0.75, 0.5, 0.25, 0 }
local XP_REWARD = { slime = 3, wolf = 4, bat = 2, archer = 5, brute = 10, mage = 8, minion = 1, boss = 60 }
local GOLD_REWARD = { slime = 2, wolf = 3, bat = 1, archer = 4, brute = 8, mage = 6, minion = 0, boss = 100 }
local PORTRAIT = { elder = "assets://games/ombre/elder.png", smith = "assets://games/ombre/smith.png", merchant = "assets://games/ombre/merchant.png" }
local SPEAKER = { elder = "Maëlle, l'ancienne", smith = "Bram, le forgeron", merchant = "Lio, le marchand" }

local function homesOf(parent)
    local t = {}
    for _, e in ipairs(parent and parent:children() or {}) do t[e:name()] = { e:position() } end
    return t
end

function Game:onStart()
    self.state, self.region = "menu", 1
    self.messageTime = 0
    self.shots, self.shotSeq = {}, 0
    self.homes, self.propHomes, self.gateHome = {}, {}, {}
    for r = 1, self.regions do
        self.homes[r] = homesOf(self:path(r, "Enemies"))
        self.propHomes[r] = homesOf(self:path(r, "Props"))
        local gate = self:path(r, "Gate")
        if gate then self.gateHome[r] = { gate:position() } end
    end
    self.hero = agr.find("Hero")
    self:load()
    self:applySettings()
    self:decorate()
    for name, text in pairs({ OptionsButton = "Options", BackButton = "Retour", ResumeButton = "Reprendre", JournalButton = "Journal",
                              MenuButton = "Menu principal", RetryButton = "Se relever", NextButton = "Suivant", ConfirmButton = "Confirmer",
                              RestButton = "Reprendre l'aventure" }) do self:label(name, text) end
    self:applyStats(true)
    self:showMenu("title")
    self:hud()
end

-- ---------------------------------------------------------------- sauvegarde
local function freshData()
    return { started = false, region = 1, shrine = 1, visited = { true }, level = 1, xp = 0, gold = 0, potions = 2, bag = 0,
             herbs = 0, shards = 0, sword = 1, armor = 1, amulet = false, echoes = {}, picked = {}, opened = {},
             main = 0, herbQuest = 0, shardQuest = 0, puzzle = false, bossDown = false, finished = false, kills = 0, time = 0 }
end

function Game:load()
    local s = agr.save.get("ombreval", {})
    self.data = freshData()
    for k, v in pairs(s) do self.data[k] = v end
    self.settings = agr.save.get("ombreval_options", { music = 1, sfx = 1 })
end

function Game:save()
    local hs = self.hero:script()
    if hs and hs.health then self.data.hp, self.data.mana = hs.health, hs.mana end
    agr.save.set("ombreval", self.data)
end

function Game:applySettings()
    agr.audio.setBusVolume("Music", self.settings.music)
    agr.audio.setBusVolume("Effects", self.settings.sfx)
end

-- Clés tolérantes (la sauvegarde JSON transforme les index numériques en texte).
function Game:flag(t, k) return t[k] or t[tostring(k)] end
function Game:setFlag(t, k, v)
    t[tostring(k)] = v
    t[k] = nil
end
function Game:echoCount()
    local n = 0
    for r = 2, 4 do if self:flag(self.data.echoes, r) then n = n + 1 end end
    return n
end

-- ---------------------------------------------------------------- accès
function Game:path(r, child)
    local region = agr.find("Region " .. r)
    return region and region:find(child)
end

function Game:regionX(r) return (r - 1) * self.spacing end

function Game:enemies()
    local list = {}
    local group = self:path(self.region, "Enemies")
    for _, e in ipairs(group and group:children() or {}) do
        local s = e:isActive() and e:script()
        if s and s.kind and not s.dead then list[#list + 1] = e end
    end
    return list
end

function Game:breakables()
    local list = {}
    local group = self:path(self.region, "Props")
    for _, e in ipairs(group and group:children() or {}) do
        local s = e:isActive() and e:script()
        if s and s.kind == "pot" and not s.broken then list[#list + 1] = e end
    end
    return list
end

function Game:registerShot(e)
    self.shotSeq = self.shotSeq + 1
    self.shots[self.shotSeq] = e
    return self.shotSeq
end

-- Statistiques du héros d'après le niveau et l'équipement.
function Game:maxHealth() return 10 + (self.data.level - 1) * 2 + ARMOR[self.data.armor][2] end
function Game:damage() return 2 + SWORD[self.data.sword][2] + math.floor((self.data.level - 1) / 2) end
function Game:maxMana() return 10 + (self.data.amulet and 6 or 0) end
function Game:potionMax() return 5 + self.data.bag * 5 end

function Game:applyStats(refill)
    local hs = self.hero:script()
    if not hs or not hs.applyStats then return end
    hs:applyStats(self:maxHealth(), self:damage(), self:maxMana())
    if refill then
        hs.health, hs.mana = self:maxHealth(), self:maxMana()
    end
    self:hud()
end

-- Animations d'ambiance : objets qui flottent, pièces qui tournent.
function Game:decorate()
    for r = 1, self.regions do
        local items = self:path(r, "Items")
        for i, item in ipairs(items and items:children() or {}) do
            local sprite = item:find("Sprite")
            if sprite then
                local o = { loop = "yoyo", ease = "inOutSine", delay = (i % 5) * 0.13 }
                agr.tween(sprite, { position = { 0, 0.3, 0 } }, 0.9, o)
                local model = sprite:find("Model")  -- les objets 3D tournent sur eux-mêmes
                if model then
                    agr.tween(model, { rotation = { 0, 360, 0 } }, item:name():find("^Coin") and 1.6 or 3.2,
                              { from = { 0, 0, 0 }, loop = "repeat", ease = "linear" })
                end
            end
        end
    end
end

-- ---------------------------------------------------------------- menus
function Game:place(list, top)
    for _, name in ipairs(MENU_BUTTONS) do G.show(name, false) end
    for r = 1, self.regions do G.show("Travel " .. r, false) end
    for i, name in ipairs(list) do
        local b = agr.find(name)
        if b then
            b:setActive(true)
            b:set("UIRect", "position", { 0, (top or 460) + (i - 1) * 98 })
        end
    end
end

function Game:label(button, text)
    local b = agr.find(button)
    local l = b and b:find("Label")
    if l then l:setText(text) end
end

local HUD_PANELS = { "Top Panel", "QuestPanel", "RegionText" }

function Game:showControls(visible)
    for _, name in ipairs(CONTROLS) do G.show(name, visible) end
    for _, name in ipairs(HUD_PANELS) do G.show(name, visible or (self.state ~= "menu" and self.state ~= "gameover")) end
    if not visible then G.show("PromptPanel", false) end
end

function Game:showMenu(page, from)
    self.page = page
    if from then self.menuFrom = from end
    G.show("Menu", true)
    G.show("Shop", false)
    G.show("Dialog", false)
    self:showControls(false)
    local title, text = "Les Échos d'Ombreval", ""
    local d = self.data
    if page == "title" then
        text = "Un action-RPG en 2.5D\n\nLe silence est tombé sur la vallée d'Ombreval.\nRetrouvez les trois Échos et affrontez le Gardien."
        if d.started then
            self:label("ContinueButton", "Continuer — Niv. " .. d.level .. ", " .. REGION[d.shrine])
            self:label("NewGameButton", "Nouvelle partie")
            self:place({ "ContinueButton", "NewGameButton", "OptionsButton" }, 500)
        else
            self:label("NewGameButton", "Nouvelle partie")
            self:place({ "NewGameButton", "OptionsButton" }, 520)
        end
    elseif page == "confirm" then
        title = "Nouvelle partie ?"
        text = "La partie en cours (niveau " .. d.level .. ", " .. self:echoCount() .. " Écho(s)) sera effacée."
        self:label("ConfirmButton", "Effacer et recommencer")
        self:label("BackButton", "Retour")
        self:place({ "ConfirmButton", "BackButton" }, 520)
    elseif page == "story" then
        title = "Prologue"
        text = "Jadis, trois Échos chantaient dans la vallée et tenaient le Gardien endormi.\n"
            .. "Une nuit, leur chant s'est tu. Les bêtes des bois sont devenues folles,\n"
            .. "les mines se sont refermées et le sanctuaire s'est assombri.\n\n"
            .. "Vous arrivez à Brumeval. L'ancienne Maëlle vous attend près du puits."
        self:label("NextButton", "Commencer")
        self:place({ "NextButton" }, 640)
    elseif page == "options" then
        title = "Options"
        self:label("MusicButton", "Musique : " .. math.floor(self.settings.music * 100 + 0.5) .. " %")
        self:label("SfxButton", "Effets : " .. math.floor(self.settings.sfx * 100 + 0.5) .. " %")
        self:label("BackButton", "Retour")
        text = "Clavier : ZQSD / flèches, J ou Espace : épée (3 coups enchaînés), Maj : roulade,\n"
            .. "K : magie, H : potion, E : parler / agir, Échap : pause. Manette et écran tactile aussi."
        self:place({ "MusicButton", "SfxButton", "BackButton" }, 480)
    elseif page == "pause" then
        title = "Pause"
        text = REGION[self.region] .. "\n" .. self:statsLine()
        self:label("ResumeButton", "Reprendre")
        self:label("JournalButton", "Journal")
        self:label("MenuButton", "Sauvegarder et quitter")
        self:place({ "ResumeButton", "JournalButton", "OptionsButton" , "MenuButton" }, 430)
    elseif page == "journal" then
        title = "Journal"
        text = self:journal()
        self:label("BackButton", "Retour")
        self:place({ "BackButton" }, 790)
    elseif page == "rest" then
        title = "Sanctuaire — " .. REGION[self.region]
        text = "Vos forces sont revenues. Partie sauvegardée.\nVoyager vers un sanctuaire déjà visité :"
        self:place({})
        local n = 0
        for r = 1, self.regions do
            if r ~= self.region and self:flag(d.visited, r) then
                local b = agr.find("Travel " .. r)
                b:setActive(true)
                b:set("UIRect", "position", { 0, 330 + n * 86 })
                self:label("Travel " .. r, REGION[r])
                n = n + 1
            end
        end
        self:label("RestButton", "Reprendre l'aventure")
        local b = agr.find("RestButton")
        b:setActive(true)
        b:set("UIRect", "position", { 0, 360 + n * 86 + 40 })
    elseif page == "gameover" then
        title = "Vous êtes tombé..."
        text = "Les Échos vous ramènent au dernier sanctuaire.\nVous perdez une partie de votre or."
        self:label("RetryButton", "Se relever")
        self:label("MenuButton", "Menu principal")
        self:place({ "RetryButton", "MenuButton" }, 500)
    elseif page == "victory" then
        title = "Le chant est revenu"
        text = "Le Gardien s'est rendormi et les trois Échos chantent à nouveau sur Ombreval.\n"
            .. "Maëlle vous remet le titre de Veilleur de la vallée.\n\n"
            .. self:statsLine() .. "\nTemps de jeu : " .. self:clock(d.time) .. " — Ennemis vaincus : " .. d.kills
        self:label("NextButton", "Continuer l'exploration")
        self:label("MenuButton", "Menu principal")
        self:place({ "NextButton", "MenuButton" }, 600)
    end
    G.text("MenuTitle", title)
    G.text("MenuText", text)
    agr.tween(agr.find("Menu"), { uiPosition = { 0, 0 } }, 0.4, { from = { 0, 70 }, ease = "outBack", unscaled = true })
end

function Game:hideMenu()
    G.show("Menu", false)
    G.show("Shop", false)
    G.show("Dialog", false)
    self:showControls(true)
end

function Game:statsLine()
    local d = self.data
    return "Niveau " .. d.level .. " — " .. SWORD[d.sword][1] .. ", " .. ARMOR[d.armor][1] .. (d.amulet and ", Amulette" or "")
        .. "\nÉchos : " .. self:echoCount() .. " / 3 — Or : " .. d.gold .. " — Potions : " .. d.potions
end

function Game:journal()
    local d = self.data
    local t, text = self:questInfo()
    local lines = { "★ " .. t .. " : " .. text }
    if d.herbQuest == 1 then lines[#lines + 1] = "• Herbes de lune pour Lio : " .. math.min(d.herbs, 5) .. " / 5 (Bois des Murmures)"
    elseif d.herbQuest == 2 then lines[#lines + 1] = "✓ Herbes de lune livrées à Lio" end
    if d.shardQuest == 1 then lines[#lines + 1] = "• Éclats d'ambrefer pour Bram : " .. math.min(d.shards, 3) .. " / 3 (Mines)"
    elseif d.shardQuest == 2 then lines[#lines + 1] = "✓ Bram a forgé la Lame d'ambre" end
    local xpNext = XP_LEVELS[d.level]
    lines[#lines + 1] = ""
    lines[#lines + 1] = "Niveau " .. d.level .. (xpNext and (" (" .. d.xp .. " / " .. xpNext .. " XP)") or " (max)")
        .. " — Vie " .. self:maxHealth() .. ", dégâts " .. self:damage() .. ", mana " .. self:maxMana()
    lines[#lines + 1] = SWORD[d.sword][1] .. ", " .. ARMOR[d.armor][1] .. (d.amulet and ", Amulette de mana" or "")
    return table.concat(lines, "\n")
end

-- Quête suivie (en haut à droite) : titre, détail.
function Game:questInfo()
    local d = self.data
    if d.main == 0 then return "Les Échos d'Ombreval", "Parlez à Maëlle, près du puits."
    elseif d.main == 1 then
        local n = self:echoCount()
        local where = ({ "Bois des Murmures", "Mines d'Ambrefer", "Sanctuaire des Échos" })[n + 1] or ""
        return "Les trois Échos (" .. n .. " / 3)", "Retrouvez l'Écho caché : " .. where .. "."
    elseif d.main == 2 then return "Le Gardien", "Affrontez le Gardien dans son antre, à l'est."
    elseif d.main == 3 then return "Le retour", "Revenez voir Maëlle à Brumeval."
    end
    if d.herbQuest == 1 then return "Herbes de lune", math.min(d.herbs, 5) .. " / 5 herbes pour Lio." end
    if d.shardQuest == 1 then return "Éclats d'ambrefer", math.min(d.shards, 3) .. " / 3 éclats pour Bram." end
    return "Veilleur d'Ombreval", "La vallée est en paix. Explorez librement."
end

-- Tous les boutons des menus, du dialogue et des boutiques envoient « pressed ».
function Game:pressed(button)
    local name = button:name()
    agr.audio.play("assets://audio/click.wav", { volume = 0.6 })
    if name == "ContinueButton" then self:continueGame()
    elseif name == "NewGameButton" then
        if self.data.started then self:showMenu("confirm") else self:showMenu("story") end
    elseif name == "ConfirmButton" then self:showMenu("story")
    elseif name == "NextButton" then
        if self.page == "story" then self:newGame()
        elseif self.page == "victory" then self:resume() end
    elseif name == "OptionsButton" then self:showMenu("options", self.page)
    elseif name == "BackButton" then
        if self.page == "options" and self.menuFrom == "pause" or self.page == "journal" then self:showMenu("pause")
        else self:showMenu("title") end
    elseif name == "MusicButton" or name == "SfxButton" then
        local key = name == "MusicButton" and "music" or "sfx"
        local i = 1
        for j, v in ipairs(VOLUMES) do if math.abs(v - self.settings[key]) < 0.01 then i = j end end
        self.settings[key] = VOLUMES[i % #VOLUMES + 1]
        agr.save.set("ombreval_options", self.settings)
        self:applySettings()
        self:showMenu("options")
    elseif name == "ResumeButton" or name == "RestButton" then self:resume()
    elseif name == "JournalButton" then self:showMenu("journal")
    elseif name == "MenuButton" then self:toTitle()
    elseif name == "RetryButton" then self:respawn()
    elseif name:find("^Travel") then self:travel(tonumber(name:match("%d+")))
    elseif name == "DialogNext" then self:nextLine()
    elseif name == "DialogShop" then
        local shop = self.dlg and self.dlg.shop
        self:closeDialog(true)
        if shop then self:openShop(shop) end
    elseif name:find("^Ware") then self:buy(tonumber(name:match("%d+")))
    elseif name == "ShopClose" then self:resume()
    end
end

function Game:newGame()
    local options = self.settings
    self.data = freshData()
    self.settings = options
    self.data.started = true
    self:applyStats(true)
    self:save()
    self:enterRegion(1, "start")
    self:say("Brumeval", 2.5)
end

function Game:continueGame()
    self:applyStats(true)
    local hs = self.hero:script()
    if self.data.hp then hs.health = G.clamp(self.data.hp, 1, hs.maxHealth) end
    if self.data.mana then hs.mana = G.clamp(self.data.mana, 0, hs.maxMana) end
    self:enterRegion(self.data.shrine, "shrine")
end

function Game:resume()
    self.state = "playing"
    agr.time.setScale(1)
    self:hideMenu()
    self:hud()
end

function Game:togglePause()
    if self.state == "playing" then
        self.state = "paused"
        self.menuFrom = "pause"
        self:showMenu("pause", "pause")
    elseif self.state == "paused" then
        self:resume()
    end
end

function Game:toTitle()
    if self.data.started and self.state ~= "gameover" then self:save() end
    agr.time.setScale(1)
    agr.fx.fade(0, 0.3)
    self.state = "menu"
    self:clearTransients()
    G.show("BossBar", false)
    self.menuFrom = "title"
    self:showMenu("title")
end

-- ---------------------------------------------------------------- régions
function Game:clearTransients()
    for r = 1, self.regions do
        local group = self:path(r, "Enemies")
        for _, e in ipairs(group and group:children() or {}) do
            local n = e:name()
            if n == "Minion" or n == "Summon" then e:destroy()
            elseif n:find("^Boulder") then e:setActive(false) end
        end
    end
    for id, s in pairs(self.shots) do
        if s:isValid() then s:destroy() end
        self.shots[id] = nil
    end
end

function Game:gateOpen(r)
    if r == 1 then return self.data.main >= 1 end
    return self:flag(self.data.echoes, r) == true
end

function Game:itemKey(r, name) return r .. ":" .. name end

-- Entre dans la région r : par l'ouest, l'est, le sanctuaire ou au départ.
function Game:enterRegion(r, from)
    self:clearTransients()
    self.region = r
    self.data.region = r
    self:setFlag(self.data.visited, r, true)
    local cx = self:regionX(r)
    -- ennemis
    local foes = self:path(r, "Enemies")
    for _, e in ipairs(foes and foes:children() or {}) do
        local n = e:name()
        if not n:find("^Boulder") and self.homes[r][n] then
            if n == "Guardian" and self.data.bossDown then e:setActive(false)
            else G.respawn(e, self.homes[r][n]) end
        end
    end
    -- objets (ceux déjà ramassés restent pris)
    local items = self:path(r, "Items")
    for _, e in ipairs(items and items:children() or {}) do
        local taken = self:flag(self.data.picked, self:itemKey(r, e:name()))
        if e:name() == "Echo" then e:setActive(false) else e:setActive(not taken) end
    end
    local props = self:path(r, "Props")
    for _, e in ipairs(props and props:children() or {}) do G.respawn(e, self.propHomes[r][e:name()]) end
    -- grille
    local gate = self:path(r, "Gate")
    if gate then
        agr.stopTweens(gate)
        local h = self.gateHome[r]
        gate:setPosition(h[1], h[2], h[3])
        gate:setActive(not self:gateOpen(r))
    end
    self.gateOpening = false
    if r == 4 then
        self.plates = self.data.puzzle and { true, true, true, true } or { false, true, true, false }
        self:updatePlates()
    end
    -- héros
    local hs = self.hero:script()
    local x, z = cx - self.halfW + 2.5, 0
    if from == "east" then x = cx + self.halfW - 2.5
    elseif from == "shrine" or from == "start" then x, z = cx - self.halfW + 6, -1 end
    if from == "start" then hs.health, hs.mana = hs.maxHealth, hs.maxMana end
    hs:spawn(x, 0.05, z)
    -- ambiance
    self:ambience(r)
    G.show("BossBar", r == self.regions and not self.data.bossDown)
    self:bossHealth(1)
    self.state = "playing"
    self:hideMenu()
    agr.time.setScale(1)
    agr.fx.fade(0, 0.6, 0, 0, 0)
    G.text("RegionText", REGION[r])
    if from ~= "start" then self:say(REGION[r], 2) end
    if r == self.regions and not self.data.bossDown then self:say("Le Gardien s'éveille !", 2.5) end
    self:refreshNpcs()
    self:hud()
end

function Game:ambience(r)
    local sun = agr.find("Sun Light")
    local env = {
        { 0.85, { 0.6, 0.65, 0.6, 1 }, 1.1 },
        { 0.6, { 0.35, 0.5, 0.4, 1 }, 0.8 },
        { 0.55, { 0.15, 0.12, 0.1, 1 }, 0.5 },
        { 0.5, { 0.35, 0.28, 0.5, 1 }, 0.6 },
        { 0.4, { 0.35, 0.12, 0.08, 1 }, 0.5 },
    }
    local e = env[r]
    if sun then
        sun:set("Environment", "ambientIntensity", e[1])
        sun:set("Environment", "fogColor", e[2])
        sun:set("DirectionalLight", "intensity", e[3])
    end
    local village, dungeon = agr.find("Music Village"), agr.find("Music Dungeon")
    if village and dungeon then
        local want, other = r == 1 and village or dungeon, r == 1 and dungeon or village
        if other:isSoundPlaying() then other:stopSound(0.8) end
        if not want:isSoundPlaying() then want:playSound() end
    end
end

function Game:travel(r)
    if not r or not self:flag(self.data.visited, r) then return end
    agr.audio.play("assets://audio/portal.wav", { volume = 0.7 })
    self.data.shrine = r
    self:enterRegion(r, "shrine")
    self:save()
end

function Game:respawn()
    local lost = math.floor(self.data.gold * 0.1)
    self.data.gold = self.data.gold - lost
    local hs = self.hero:script()
    hs.health, hs.mana = hs.maxHealth, hs.maxMana
    self:enterRegion(self.data.shrine, "shrine")
    if lost > 0 then self:say("-" .. lost .. " or", 2) end
    self:save()
end

-- La grille descend dans le sol puis disparaît.
function Game:openGate(r)
    local gate = self:path(r, "Gate")
    if not gate or not gate:isActive() or self.gateOpening or r ~= self.region then return end
    self.gateOpening = true
    local x, y, z = gate:position()
    agr.audio.play("assets://audio/slam.wav", { volume = 0.5, pitch = 1.4 })
    agr.fx.shake(0.3, 1.2)
    local wx, _, wz = gate:worldPosition()
    agr.fx.burst(wx, 0.3, wz, { count = 40, color = { 0.6, 0.8, 1 }, speed = 3, life = 1.0, size = 0.3, spread = "up", gravity = -3 })
    agr.tween(gate, { position = { x, -1.4, z } }, 1.2, { ease = "inOutQuad", onDone = function()
        gate:setActive(false)
        gate:setPosition(x, y, z)
        self.gateOpening = false
    end })
    self:say("La grille s'ouvre à l'est !", 2.5)
end

-- ---------------------------------------------------------------- énigme du sanctuaire
local NEIGHBOURS = { { 1, 2, 3 }, { 2, 1, 4 }, { 3, 1, 4 }, { 4, 2, 3 } }
function Game:pressPlate(i)
    if self.data.puzzle or not self.plates or self.region ~= 4 then return end
    for _, j in ipairs(NEIGHBOURS[i]) do self.plates[j] = not self.plates[j] end
    agr.audio.play("assets://audio/click.wav", { volume = 0.7, pitch = 0.6 })
    self:updatePlates()
    if self.plates[1] and self.plates[2] and self.plates[3] and self.plates[4] then
        self.data.puzzle = true
        agr.audio.play("assets://audio/portal.wav", { volume = 0.7, pitch = 1.4 })
        self:say("Les dalles chantent !", 2.5)
        self:addXp(15)
        self:checkEcho()
    end
end

function Game:updatePlates()
    for i = 1, 4 do
        local p = self:path(4, "Plate " .. i)
        local s = p and p:script()
        if s and s.setLit then s:setLit(self.plates[i]) end
    end
end

-- L'Écho d'une région apparaît quand son épreuve est réussie.
function Game:checkEcho()
    local r = self.region
    if r < 2 or r > 4 or self:flag(self.data.echoes, r) then return end
    local echo = self:path(r, "Echo")
    if not echo or echo:isActive() then return end
    if #self:enemies() > 0 or (r == 4 and not self.data.puzzle) then
        if r == 4 and #self:enemies() == 0 then self:say("Il reste l'énigme des dalles...", 2) end
        return
    end
    echo:setActive(true)
    local x, y, z = echo:worldPosition()
    agr.fx.burst(x, y + 0.5, z, { count = 60, color = { 1, 0.9, 0.6 }, speed = 5, life = 1.1, spread = "up", texture = "assets://games/sparkle.png" })
    agr.audio.play("assets://audio/magic.wav", { volume = 0.8 })
    self:say("Un Écho est apparu !", 2.5)
end

-- ---------------------------------------------------------------- interactions
function Game:interactables()
    local list = {}
    local props = self:path(self.region, "Props")
    for _, e in ipairs(props and props:children() or {}) do
        local s = e:isActive() and e:script()
        if s and (s.kind == "npc" or s.kind == "sign") then list[#list + 1] = e end
    end
    local shrine = self:path(self.region, "Shrine")
    if shrine and shrine:script() then list[#list + 1] = shrine end
    return list
end

function Game:nearestInteractable()
    local hx, _, hz = self.hero:position()
    local best, bestD = nil, self.talkRadius
    for _, e in ipairs(self:interactables()) do
        local x, _, z = e:worldPosition()
        local d = G.distance(hx, hz, x, z)
        if d < bestD then best, bestD = e, d end
    end
    return best
end

function Game:promptFor(e)
    local s = e:script()
    if s.kind == "npc" then return "Action / E : parler à " .. SPEAKER[s.npc]:match("^[^,]+") end
    if s.kind == "shrine" then return "Action / E : prier au sanctuaire (repos, sauvegarde, voyage)" end
    return "Action / E : lire le panneau"
end

function Game:interact(e)
    local s = e:script()
    if s.kind == "npc" then self:talk(s.npc)
    elseif s.kind == "shrine" then self:rest()
    else self:dialog("Panneau", "assets://games/sign.png", { s.text }) end
end

function Game:rest()
    local hs = self.hero:script()
    hs.health, hs.mana = hs.maxHealth, hs.maxMana
    self.data.shrine = self.region
    local x, y, z = self.hero:position()
    agr.fx.burst(x, y + 1, z, { count = 50, color = { 0.5, 0.8, 1 }, speed = 3, life = 1, spread = "up", texture = "assets://games/sparkle.png" })
    agr.audio.play("assets://audio/magic.wav", { volume = 0.7, pitch = 0.8 })
    self:save()
    self.state = "paused"
    self:showMenu("rest")
    self:hud()
end

-- ---------------------------------------------------------------- dialogues
function Game:dialog(speaker, portrait, lines, opts)
    opts = opts or {}
    self.state = "dialog"
    self.dlg = { lines = lines, i = 1, shop = opts.shop, onDone = opts.onDone }
    G.show("Dialog", true)
    self:showControls(false)
    G.text("DialogName", speaker)
    local p = agr.find("DialogPortrait")
    if p then p:set("UIImage", "texture", portrait or "") end
    self:showLine()
    agr.tween(agr.find("Dialog"), { uiPosition = { 0, -30 } }, 0.3, { from = { 0, 60 }, ease = "outBack", unscaled = true })
end

function Game:showLine()
    local d = self.dlg
    G.text("DialogText", d.lines[d.i])
    local last = d.i >= #d.lines
    self:label("DialogNext", last and "Au revoir" or "Suivant")
    G.show("DialogShop", last and d.shop ~= nil)
end

function Game:nextLine()
    local d = self.dlg
    if not d then return end
    if d.i < #d.lines then
        d.i = d.i + 1
        self:showLine()
    else
        self:closeDialog(false)
    end
end

function Game:closeDialog(toShop)
    local d = self.dlg
    self.dlg = nil
    G.show("Dialog", false)
    if not toShop then
        self.state = "playing"
        self:showControls(true)
    end
    if d and d.onDone then d.onDone() end
    self:refreshNpcs()
    self:hud()
end

-- Un « ! » au-dessus des villageois qui ont quelque chose à dire.
function Game:npcNews(id)
    local d = self.data
    if id == "elder" then return d.main == 0 or d.main == 3 end
    if id == "merchant" then return d.herbQuest == 0 or (d.herbQuest == 1 and d.herbs >= 5) end
    if id == "smith" then return d.shardQuest == 0 or (d.shardQuest == 1 and d.shards >= 3) end
    return false
end

function Game:refreshNpcs()
    for _, name in ipairs({ "Maelle", "Bram", "Lio" }) do
        local e = agr.find(name)
        local s = e and e:script()
        local mark = e and e:find("Mark")
        if mark and s and s.npc then mark:setActive(self:npcNews(s.npc)) end
    end
end

function Game:talk(id)
    local d = self.data
    local function say(lines, opts) self:dialog(SPEAKER[id], PORTRAIT[id], lines, opts) end
    if id == "elder" then
        if d.main == 0 then
            say({ "Ah, un voyageur... Vous arrivez au pire moment. Le chant des Échos s'est tu.",
                  "Sans lui, le Gardien de la vallée s'éveille, et sa colère rend les bêtes folles.",
                  "Trois Échos se sont perdus : dans le Bois des Murmures, les Mines d'Ambrefer et le Sanctuaire.",
                  "Je vous ouvre la grille de l'est. Rapportez les Échos... et prenez cette potion." },
                { onDone = function()
                    d.main = 1
                    d.potions = d.potions + 1
                    self:addXp(5)
                    self:openGate(1)
                    self:save()
                end })
        elseif d.main == 1 then
            local n = self:echoCount()
            say({ n == 0 and "Le premier Écho dort dans le Bois des Murmures, à l'est. Méfiez-vous des loups."
                    or ("Déjà " .. n .. " Écho(s) ! Leur chant me redonne espoir."),
                  "Un Écho n'apparaît que lorsque son lieu est purifié : vainquez les créatures qui le gardent.",
                  "Bram peut forger de meilleures armes, et Lio vend des potions. N'hésitez pas à les voir." })
        elseif d.main == 2 then
            say({ "Les trois Échos chantent de nouveau... mais le Gardien est pleinement éveillé.",
                  "Son antre est tout à l'est. Quand il enrage, des rochers tombent : regardez le sol !" })
        elseif d.main == 3 then
            say({ "Vous l'avez fait ! Le Gardien dort, et la vallée respire.",
                  "Ombreval vous doit tout. Désormais, vous êtes notre Veilleur." },
                { onDone = function()
                    d.main = 4
                    d.finished = true
                    d.gold = d.gold + 200
                    self:save()
                    self.state = "victory"
                    agr.fx.flash(1, 0.9, 0.6, 0.7, 1.2)
                    agr.audio.play("assets://audio/levelup.wav", { volume = 0.9 })
                    self:showMenu("victory")
                end })
        else
            say({ "Merci, Veilleur. Les Échos chantent pour vous." })
        end
    elseif id == "merchant" then
        if d.herbQuest == 0 then
            say({ "Bienvenue, bienvenue ! Potions fraîches, prix honnêtes !",
                  "Dites... Les herbes de lune poussent dans le Bois des Murmures. Il m'en faudrait cinq.",
                  "Rapportez-les et je vous paierai en potions et en or. Marché conclu ?" },
                { shop = "potions", onDone = function() d.herbQuest = 1 self:save() end })
        elseif d.herbQuest == 1 and d.herbs >= 5 then
            say({ "Cinq herbes de lune, et quelle fraîcheur ! Voici votre récompense : 3 potions et 60 pièces." },
                { shop = "potions", onDone = function()
                    d.herbQuest = 2
                    d.herbs = d.herbs - 5
                    d.potions = math.min(self:potionMax(), d.potions + 3)
                    self:addGold(60)
                    self:addXp(20)
                    self:say("Quête terminée : Herbes de lune", 2.5)
                    self:save()
                end })
        elseif d.herbQuest == 1 then
            say({ "Il me faut encore " .. (5 - d.herbs) .. " herbe(s) de lune. Elles brillent, impossible de les rater !" }, { shop = "potions" })
        else
            say({ "Toujours un plaisir ! Une petite potion pour la route ?" }, { shop = "potions" })
        end
    elseif id == "smith" then
        if d.shardQuest == 0 then
            say({ "Hmpf. Une lame rouillée ? Vous n'irez pas loin avec ça.",
                  "Je vends de l'acier, mais si vous me rapportez trois éclats d'ambrefer des mines...",
                  "... je vous forgerai une lame comme on n'en a plus vu depuis cent ans : la Lame d'ambre." },
                { shop = "forge", onDone = function() d.shardQuest = 1 self:save() end })
        elseif d.shardQuest == 1 and d.shards >= 3 then
            say({ "Trois éclats ! Donnez-moi ça... (le marteau résonne longtemps)",
                  "Voilà. La Lame d'ambre. Elle coupe la pierre comme du beurre." },
                { shop = "forge", onDone = function()
                    d.shardQuest = 2
                    d.shards = d.shards - 3
                    d.sword = 3
                    self:applyStats(false)
                    self:addXp(25)
                    agr.audio.play("assets://audio/levelup.wav", { volume = 0.8, pitch = 0.8 })
                    self:say("Lame d'ambre obtenue !", 2.5)
                    self:save()
                end })
        elseif d.shardQuest == 1 then
            say({ "Encore " .. (3 - d.shards) .. " éclat(s) d'ambrefer. Cherchez au fond des mines." }, { shop = "forge" })
        else
            say({ "Prenez soin de cette lame. Besoin d'autre chose ?" }, { shop = "forge" })
        end
    end
end

-- ---------------------------------------------------------------- boutiques
function Game:wares(shop)
    local d = self.data
    if shop == "forge" then
        return {
            { name = "Épée de fer", text = "Dégâts +1", cost = 40, icon = "assets://games/icon_sword.png", owned = d.sword >= 2,
              give = function() d.sword = 2 end },
            { name = "Armure de cuir", text = "Vie max +4", cost = 35, icon = "assets://games/icon_shield.png", owned = d.armor >= 2,
              give = function() d.armor = 2 end },
            { name = "Armure d'acier", text = "Vie max +9", cost = 80, icon = "assets://games/ombre/icon_armor.png", owned = d.armor >= 3,
              locked = d.armor < 2, give = function() d.armor = 3 end },
            { name = "Amulette de mana", text = "Mana max +6", cost = 50, icon = "assets://games/ombre/icon_mana.png", owned = d.amulet,
              give = function() d.amulet = true end },
        }
    end
    local full = d.potions >= self:potionMax()
    return {
        { name = "Potion", text = "Rend 10 PV", cost = 15, icon = "assets://games/icon_potion.png", locked = full,
          give = function() d.potions = d.potions + 1 end },
        { name = "Trois potions", text = "Le lot avantageux", cost = 40, icon = "assets://games/icon_potion.png", locked = d.potions + 3 > self:potionMax(),
          give = function() d.potions = d.potions + 3 end },
        { name = "Tonique de mana", text = "Mana au maximum", cost = 10, icon = "assets://games/ombre/icon_mana.png",
          give = function() local hs = self.hero:script() hs.mana = hs.maxMana end },
        { name = "Grande besace", text = "Porter 10 potions", cost = 30, icon = "assets://games/ombre/icon_quest.png", owned = d.bag >= 1,
          give = function() d.bag = 1 end },
    }
end

function Game:openShop(shop)
    self.shop = shop
    self.state = "shop"
    G.show("Menu", false)
    G.show("Dialog", false)
    G.show("Shop", true)
    self:showControls(false)
    G.text("ShopTitle", shop == "forge" and "La forge de Bram" or "L'échoppe de Lio")
    self:refreshShop()
    agr.tween(agr.find("Shop"), { uiPosition = { 0, 0 } }, 0.4, { from = { 0, 70 }, ease = "outBack", unscaled = true })
end

function Game:refreshShop()
    local d = self.data
    G.text("ShopGold", "Or : " .. d.gold .. "    Potions : " .. d.potions .. " / " .. self:potionMax())
    for i, w in ipairs(self:wares(self.shop)) do
        local b = agr.find("Ware " .. i)
        local status = w.owned and "Possédé" or (w.locked and "Indisponible" or (w.cost .. " or"))
        self:label("Ware " .. i, w.name .. "\n" .. w.text .. "\n" .. status)
        b:set("UIButton", "interactable", not w.owned and not w.locked and d.gold >= w.cost)
        local icon = b:find("Icon")
        if icon then icon:set("UIImage", "texture", w.icon) end
    end
end

function Game:buy(i)
    local w = i and self:wares(self.shop)[i]
    if not w or w.owned or w.locked or self.data.gold < w.cost then return end
    self.data.gold = self.data.gold - w.cost
    w.give()
    self:applyStats(false)
    self:save()
    agr.audio.play("assets://audio/coin.wav", { volume = 0.7 })
    local b = agr.find("Ware " .. i)
    if b then agr.tween(b, { uiSize = { 570, 180 } }, 0.35, { from = { 620, 200 }, ease = "outBack", unscaled = true }) end
    self:refreshShop()
    self:hud()
end

-- ---------------------------------------------------------------- progression
function Game:addGold(n, x, y, z)
    self.data.gold = self.data.gold + n
    if x then agr.fx.popup(x, y + 1.2, z, "+" .. n .. " or", { color = { 1, 0.85, 0.3 }, size = 44, duration = 0.8 }) end
    local t = agr.find("GoldIcon")
    if t then agr.tween(t, { uiSize = { 44, 44 } }, 0.3, { from = { 64, 64 }, ease = "outBack" }) end
    self:hud()
end

function Game:addXp(n, x, y, z)
    local d = self.data
    d.xp = d.xp + n
    if x then agr.fx.popup(x, y + 2.0, z, "+" .. n .. " XP", { color = { 1, 0.9, 0.5 }, size = 40, duration = 0.9 }) end
    while XP_LEVELS[d.level] and d.xp >= XP_LEVELS[d.level] do
        d.level = d.level + 1
        self:applyStats(true)
        local hx, hy, hz = self.hero:position()
        agr.fx.burst(hx, hy + 1, hz, { count = 70, color = { 1, 0.85, 0.4 }, speed = 5, life = 1.2, spread = "up", texture = "assets://games/sparkle.png" })
        agr.fx.popup(hx, hy + 2.6, hz, "NIVEAU " .. d.level .. " !", { color = { 1, 0.85, 0.3 }, size = 72, duration = 1.6 })
        agr.audio.play("assets://audio/levelup.wav", { volume = 0.9 })
        self:say("Niveau " .. d.level .. " : vie et force augmentent !", 2.5)
    end
    self:hud()
end

function Game:enemyDefeated(kind, x, y, z)
    self.data.kills = self.data.kills + 1
    local gold = GOLD_REWARD[kind] or 0
    if gold > 0 then self:addGold(gold, x, y, z) end
    self:addXp(XP_REWARD[kind] or 1, x, y, z)
    if kind ~= "minion" then self:checkEcho() end
end

function Game:bossHealth(f)
    local fill = agr.find("BossFill")
    if fill then
        agr.stopTweens(fill)
        if f >= 1 then fill:set("UIRect", "size", { 560, 30 })
        else agr.tween(fill, { uiSize = { 560 * G.clamp(f, 0, 1), 30 } }, 0.25, { ease = "outQuad" }) end
    end
end

function Game:bossDefeated()
    for _, e in ipairs(self:path(self.regions, "Enemies"):children()) do
        local s = (e:name() == "Minion" or e:name() == "Summon") and e:script()
        if s and not s.dead then
            local x, y, z = e:worldPosition()
            s:die(x, y, z, true)
        end
    end
    self.data.bossDown = true
    self.data.main = 3
    G.show("BossBar", false)
    agr.fx.hitStop(0.5, 0.15)
    agr.fx.shake(1, 1.2)
    agr.fx.flash(1, 0.9, 0.6, 0.7, 0.8)
    self:say("Le Gardien se rendort... Retournez voir Maëlle !", 4)
    self:save()
    self:refreshNpcs()
end

function Game:heroDied()
    self.state = "dying"
    self.dyingTime = 1.2
    agr.time.setScale(0.3)
    agr.fx.fade(0.6, 1.2, 0.25, 0, 0)
    local x, y, z = self.hero:position()
    agr.fx.burst(x, y + 0.8, z, { count = 40, color = { 1, 0.4, 0.3 }, speed = 5, life = 0.9, size = 0.3 })
end

-- ---------------------------------------------------------------- HUD
function Game:clock(t)
    t = t or 0
    return string.format("%d:%02d", math.floor(t / 3600), math.floor(t / 60) % 60)
end

function Game:say(text, seconds)
    G.text("Message", text)
    self.messageTime = seconds or 2
end

local function bar(name, f, width, height, text)
    local fill = agr.find(name .. "Fill")
    if fill then fill:set("UIRect", "size", { width * G.clamp(f, 0, 1), height }) end
    G.text(name .. "Text", text)
end

function Game:hud()
    local hs = self.hero and self.hero:script()
    local d = self.data
    if hs and hs.health and hs.maxHealth then
        bar("HpBar", hs.health / hs.maxHealth, 520, 40, math.max(0, math.ceil(hs.health)) .. " / " .. hs.maxHealth)
        bar("ManaBar", (hs.mana or 0) / (hs.maxMana or 10), 520, 30, math.floor(hs.mana or 0) .. " / " .. (hs.maxMana or 10))
    end
    local prev = d.level > 1 and XP_LEVELS[d.level - 1] or 0
    local nextXp = XP_LEVELS[d.level]
    bar("XpBar", nextXp and (d.xp - prev) / (nextXp - prev) or 1, 520, 18, "")
    G.text("LevelText", "Niv. " .. d.level)
    G.text("GoldText", tostring(d.gold))
    G.text("PotionText", d.potions .. " / " .. self:potionMax())
    local title, text = self:questInfo()
    G.text("QuestTitle", title)
    G.text("QuestText", text)
end

-- ---------------------------------------------------------------- image
function Game:button(name)
    local b = agr.find(name)
    local down = b ~= nil and b:isActive() and agr.ui.isPressed(b)
    self.held = self.held or {}
    local was = self.held[name]
    self.held[name] = down
    return down and not was
end

function Game:onUpdate(dt)
    self.messageTime = self.messageTime - dt
    if self.messageTime <= 0 then G.text("Message", "") end
    local action = agr.input.keyPressed("E") or agr.input.gamepadPressed("South") or self:button("Action")
    if agr.input.keyPressed("Escape") or agr.input.keyPressed("P") or agr.input.gamepadPressed("Start") then
        if self.state == "shop" then self:resume() else self:togglePause() end
    end
    if self.state == "dialog" then
        if action or agr.input.keyPressed("Return") or agr.input.keyPressed("Space") then self:nextLine() end
        return
    end
    if self.state == "dying" then
        self.dyingTime = self.dyingTime - dt / 0.3
        if self.dyingTime <= 0 then
            agr.time.setScale(1)
            self.state = "gameover"
            self:clearTransients()
            G.show("BossBar", false)
            self:showMenu("gameover")
        end
        return
    end
    if self.state ~= "playing" then return end
    self.data.time = self.data.time + dt
    local hx, hy, hz = self.hero:position()
    local cx = self:regionX(self.region)
    -- passages entre régions
    if hx > cx + self.halfW + 0.6 and self.region < self.regions then return self:enterRegion(self.region + 1, "west") end
    if hx < cx - self.halfW - 0.6 and self.region > 1 then return self:enterRegion(self.region - 1, "east") end
    -- objets au sol
    local items = self:path(self.region, "Items")
    for _, item in ipairs(items and items:children() or {}) do
        if item:isActive() then
            local ix, iy, iz = item:worldPosition()
            if G.distance(hx, hz, ix, iz) < self.pickupRadius and math.abs(hy - iy) < 1.5 then self:collect(item) end
        end
    end
    -- villageois, sanctuaires, panneaux
    local near = self:nearestInteractable()
    if near ~= self.near then
        self.near = near
        G.show("PromptPanel", near ~= nil)
        if near then G.text("Prompt", self:promptFor(near)) end
    end
    if near and action then self:interact(near) end
    self.hudTime = (self.hudTime or 0) - dt
    if self.hudTime <= 0 then
        self.hudTime = 0.1
        self:hud()
    end
end

function Game:collect(item)
    local name = item:name()
    local d = self.data
    local x, y, z = item:worldPosition()
    if name:find("^Potion") and d.potions >= self:potionMax() then
        if (self.fullTime or 0) < self.data.time then
            self.fullTime = self.data.time + 2
            self:say("Besace pleine !", 1.2)
        end
        return
    end
    item:setActive(false)
    self:setFlag(d.picked, self:itemKey(self.region, name), true)
    if name == "Echo" then
        self:setFlag(d.echoes, self.region, true)
        local n = self:echoCount()
        agr.audio.play("assets://audio/levelup.wav", { volume = 0.9, pitch = 1.2 })
        agr.fx.burst(x, y + 0.5, z, { count = 80, color = { 1, 0.9, 0.6 }, speed = 6, life = 1.2, spread = "up", texture = "assets://games/sparkle.png" })
        agr.fx.flash(1, 0.95, 0.75, 0.5, 0.6)
        agr.fx.popup(x, y + 1.6, z, "Écho " .. n .. " / 3", { color = { 1, 0.9, 0.6 }, size = 64, duration = 1.6 })
        self:addXp(20)
        if n >= 3 and d.main < 2 then d.main = 2 end
        self:openGate(self.region)
        self:save()
    elseif name:find("^Herb") then
        d.herbs = d.herbs + 1
        agr.audio.play("assets://audio/gem.wav", { volume = 0.7, pitch = 1.2 })
        agr.fx.burst(x, y + 0.4, z, { count = 24, color = { 0.6, 1, 0.8 }, speed = 3, life = 0.8, spread = "up", texture = "assets://games/sparkle.png" })
        agr.fx.popup(x, y + 1.4, z, "Herbe de lune " .. d.herbs .. (d.herbQuest == 1 and " / 5" or ""), { color = { 0.7, 1, 0.8 }, size = 44 })
        self:refreshNpcs()
    elseif name:find("^Shard") then
        d.shards = d.shards + 1
        agr.audio.play("assets://audio/gem.wav", { volume = 0.7, pitch = 0.9 })
        agr.fx.burst(x, y + 0.4, z, { count = 24, color = { 0.6, 0.85, 1 }, speed = 3, life = 0.8, spread = "up", texture = "assets://games/sparkle.png" })
        agr.fx.popup(x, y + 1.4, z, "Éclat d'ambrefer " .. d.shards .. (d.shardQuest == 1 and " / 3" or ""), { color = { 0.7, 0.9, 1 }, size = 44 })
        self:refreshNpcs()
    elseif name:find("^Potion") then
        d.potions = d.potions + 1
        agr.audio.play("assets://audio/gem.wav", { volume = 0.6, pitch = 0.8 })
        agr.fx.popup(x, y + 1.4, z, "+1 potion", { color = { 1, 0.5, 0.6 }, size = 44 })
    else
        agr.audio.play("assets://audio/coin.wav", { volume = 0.5, pitch = 0.95 + math.random() * 0.1 })
        agr.fx.burst(x, y + 0.4, z, { count = 10, color = { 1, 0.85, 0.3 }, speed = 3, life = 0.4, size = 0.18, spread = "up" })
        self:addGold(5, x, y, z)
    end
    self:hud()
end

-- Coffres : ouverts une seule fois par partie.
function Game:chestOpened(prop)
    self:setFlag(self.data.opened, self:itemKey(self.region, prop:name()), true)
end
function Game:isChestOpened(region, name)
    return self.data ~= nil and self:flag(self.data.opened, self:itemKey(region, name)) == true
end

return Game
