-- Run with Lua 5.4 from the repository root. No changes to a user's saves.
local root = arg[1] or "packages"
local state = {}
agr = {save = {
    get = function(key, fallback) return state[key] or fallback end,
    set = function(key, value) state[key] = value end,
    remove = function(key) state[key] = nil end
}}
table.insert(package.searchers, 1, function(uri)
    local kit = uri:match("^assets://kits/([a-z-]+)/main%.lua$")
    if not kit then return nil end
    return assert(loadfile(root .. "/" .. kit .. "/assets/kits/" .. kit .. "/main.lua"))
end)
local Timer = require("assets://kits/countdown/main.lua")
local t = Timer.new(2)
t:pause()
assert(not t:tick(42) and t.left == 2)
t:resume()
assert(t:tick(3) and t.left == 0 and not t:tick(1))
t:reset()
assert(t.left == 2 and not t:tick(0) and not pcall(t.tick, t, -1))
local Combo = require("assets://kits/combo-score/main.lua")
local c = Combo.new(1,2)
assert(c:hit(10)==10 and c:hit(10)==20 and c:hit(10)==20)
c:tick(1)
assert(c:hit(10)==10 and c.points==60)
c:miss()
assert(c.streak==0 and c.multiplier==1)
local Scores = require("assets://kits/local-scores/main.lua")
state.test = {false, {name="broken",points="text"}}
local b = Scores.new("test", 2)
assert(b:at(1)==nil)
assert(b:submit("A",10)==1 and b:submit("B",10)==2 and b:submit("C",9)==nil)
assert(b:submit("D",42)==1)
local copy = Scores.new("test", 2)
local pts, name = copy:at(2)
assert(pts==10 and name=="A" and copy:at(1)==42 and copy:at(3)==nil)
assert(not pcall(b.submit,b,"bad",-1))
copy:clear()
assert(not state.test)
local Game = require("assets://kits/tap-challenge/main.lua")
local g = Game.new("solo",10)
assert(g:tap(1)==0 and not g:tick(1))
g:start()
for i=1,20 do
    local old = g.target
    assert(old >= 1 and old <= 9)
    assert(g:tap(old)==10*math.min(i,5) and g.target~=old)
end
g.timer:pause()
assert(g:tap(g.target)==0 and not g:tick(55))
g.timer:resume()
assert(g:tap(0)==0 and g:tap(g.target)==10)
assert(g:tick(10) and g.best==910 and not g:tick(2))
assert(#state.solo==1 and Game.new("solo",10).best==910)
g:start()
assert(g.rank==nil and g.combo.points==0 and g.best==910)
print("countdown, combo-score, local-scores and tap-challenge passed")
