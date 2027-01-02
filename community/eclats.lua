-- Éclats · exemple AGR pour les modules du catalogue.
local Challenge = require("assets://kits/tap-challenge/main.lua")
local Jeu = {}
local function texte(n, t) agr.find(n):setText(tostring(t)) end
local function rect(n, champ, v) agr.find(n):set("UIRect", champ, v) end

function Jeu:disposition()
    local x,y = agr.camera.screenToWorld(0,0)
    if not x or not y or y == 0 then return end
    local ratio = math.abs(x/y)
    local large = ratio >= 1.18
    local w,h = large and 1540 or 840, large and 900 or 1360
    local match = ratio > w/h and 1 or 0
    if self.large == large and self.match == match then return end
    self.large,self.match = large,match
    local ui = agr.find("Interface")
    ui:set("UICanvas","referenceResolution",{w,h})
    ui:set("UICanvas","match",match)
    rect("Titre","position",large and {-403,-254} or {0,-541})
    rect("Compteurs","position",large and {-403,-33} or {0,-367})
    rect("Grille","position",large and {342,0} or {0,109})
    rect("Pied","position",large and {-403,208} or {0,568})
end

function Jeu:afficher()
    local g = self.partie
    local actif = g.phase == "playing"
    local fini = g.phase == "finished"
    texte("Score",g.combo and g.combo.points or 0)
    texte("Record",g.best)
    texte("Temps",math.ceil(g.timer.left).." s")
    texte("Serie","×"..(actif and g.combo.multiplier or 1))
    texte("Action",fini and "Rejouer" or "Jouer")
    agr.find("Lancer"):setActive(not actif)
    agr.find("Indication"):setActive(actif)
    texte("But",fini and (g.rank == 1 and g.best > 0 and "Nouveau record !" or "Temps écoulé")
          or "Touche les cristaux en 20 secondes")
    for i=1,9 do
        agr.find("Gemme "..i):setActive(i == (actif and g.target or 5))
    end
    self.temps = math.ceil(g.timer.left)
    self.serie = actif and g.combo.multiplier or 1
end

function Jeu:onStart()
    self.partie = Challenge.new("eclats.records.v1",20)
    self.phase = 0
    self:disposition()
    self:afficher()
end

function Jeu:lancer()
    if self.partie.phase ~= "playing" then
        self.partie:start()
        self:afficher()
    end
end

function Jeu:viser(i)
    if self.partie.phase ~= "playing" then
        if i == 5 then self:lancer() else return end
    end
    local gain = self.partie:tap(i)
    self.flash = 0.45
    texte("Indication",gain == 0 and "Série interrompue" or "+"..gain.." points")
    self:afficher()
end

function Jeu:choisir(bouton)
    self:viser(tonumber(bouton:name():match("%d+$")))
end

function Jeu:onUpdate(dt)
    self:disposition()
    local g,key = self.partie,agr.input.keyPressed
    self.phase = self.phase + dt
    local r = 150 + 8*math.sin(5*self.phase)
    rect("Cristal "..(g.phase=="playing" and g.target or 5),"size",{r,r})
    if g.phase ~= "playing" then
        if key("Space") or key("Return") then self:lancer() end
        return
    end
    if g:tick(dt) or self.temps ~= math.ceil(g.timer.left) or self.serie ~= g.combo.multiplier then
        self:afficher()
    end
    if self.flash then
        self.flash = self.flash - dt
        if self.flash <= 0 then
            self.flash = nil
            texte("Indication","Enchaîne pour multiplier tes points")
        end
    end
    for i=1,9 do if key(tostring(i)) then self:viser(i) break end end
end
return Jeu
