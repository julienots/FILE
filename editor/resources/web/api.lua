-- Browser bridge. Only the engine uses Fengari's JS module. Game code gets a restricted environment.
local api = require("js").global.agrWeb
local objects, byId, instances, modules = {}, {}, {}, {}
local function flag(t,k) return t[k] == true end
local input = {
    keyDown=function(k) return flag(api.down,k) end,
    keyPressed=function(k) return flag(api.pressed,k) end,
    keyReleased=function(k) return flag(api.released,k) end,
    mousePosition=function() return api.x,api.y end,
    mouseDown=function(b) return b==0 and api.mouse end,
    mousePressed=function(b) return b==0 and api.clicked==true end,
    touchCount=function() return api.touch and 1 or 0 end,
    touch=function(i) if api.touch and i==1 then return api.x,api.y,api.clicked and "began" or "moved" end end
}
function input.axis(k)
    local horizontal=k=="horizontal"
    if not horizontal and k~="vertical" then return 0 end
    return ((input.keyDown(horizontal and "Right" or "Up") or input.keyDown(horizontal and "D" or "W")) and 1 or 0)
          - ((input.keyDown(horizontal and "Left" or "Down") or input.keyDown(horizontal and "A" or "S")) and 1 or 0)
end
function input.pressed(action)
    return input.keyPressed(({jump="Space", accept="Return", cancel="Escape"})[action] or action)
end

-- Copy save data across the VM boundary. No executable values or references to browser objects.
local function encode(value, depth)
    depth=depth or 0
    assert(depth<32, "Cyclic or deeply nested save data")
    local t=type(value)
    if t=="number" then assert(value==value and math.abs(value)<math.huge, "Non-finite number") end
    if t=="boolean" or t=="number" or t=="string" then return value end
    assert(t=="table","Expected a number, string, boolean or table")
    local n=#value
    local converted=api:container(n>0)
    for k,v in pairs(value) do
        if n>0 then
            assert(type(k)=="number" and k%1==0 and k>=1 and k<=n,"Expected a dense array")
            k=k-1
        else
            assert(type(k)=="string","Expected string keys")
        end
        converted[k]=encode(v,depth+1)
    end
    return converted
end
local function decode(v,depth)
    -- JS sends all numbers as floats. Restore integral values for Lua indices and labels.
    if type(v)=="number" then return math.tointeger(v) or v end
    if type(v)~="userdata" then return v end
    depth=depth or 0
    assert(depth<32,"Save data too deep")
    local result={}
    if api:isArray(v) then
        for i=0,v.length-1 do result[i+1]=decode(v[i],depth+1) end
    else
        local keys=api:keys(v)
        for i=0,keys.length-1 do
            local k=keys[i]
            result[k]=decode(v[k],depth+1)
        end
    end
    return result
end
local save={}
function save.get(k,fallback)
    local v=api:read("save",k)
    if v==nil then return fallback end
    return decode(v)
end
function save.has(k) return api:read("save",k)~=nil end
function save.set(k,v) return api:write("save",k,encode(v)) end
function save.remove(k) return api:write("save",k,nil) end
function save.clear() return api:clearSaves() end
function save.flush() return api:flush() end
local function filename(path)
    assert(type(path)=="string" and path:match("^user://.+") and not path:find("..",1,true),"Expected user:// file")
    return path:sub(8)
end
local agr={input=input,screen={size=function() return api.width,api.height end},log=print,warn=print,save=save,
    file={write=function(path,text) return api:write("files",filename(path),tostring(text)) end,
          read=function(path) return api:read("files",filename(path)) end,
          exists=function(path) return api:read("files",filename(path))~=nil end},
    time={now=function() return api:now() end,total=function() return api.total end},
    ui={pointerOverUI=function() return api.overUI end},
    camera={screenToWorld=function(x,y,height)
        local p=api:worldPoint(x,y)
        return p.x,p.y,height or 0
    end},
    device={vibrate=function(seconds) return api:vibrate(seconds) end},
    audio={
        play=function(clip,opts)
            local voice=api:play(clip,encode(opts or {}))
            if not voice then return nil,"Clip unavailable: "..clip end
            return voice
        end,
        stop=function(id) return api:stop(id) end,
        isPlaying=function(id) return api:playing(id) end,
        setVolume=function(id,v) api:volume(id,v) end,
        setPitch=function(id,v) api:pitch(id,v) end,
        setBusVolume=function(bus,v) api:setBus(bus,v) end,
        busVolume=function(bus) return api:bus(bus) end,
        setBusMuted=function(bus,v) api:mute(bus,v) end,
        busMuted=function(bus) return api:muted(bus) end
    },
    fx={popup=function(x,y,z,text,opts) api:popup(x,y,tostring(text),encode(opts or {})) end}
}
function agr.find(name) return objects[name] end
function agr.loadScene(uri)
    assert(type(uri)=="string" and api:requestScene(uri),"Scene absent from Web export: "..tostring(uri))
end
function agr.tr(key,...)
    local params={...}
    return (api:tr(key):gsub("{(%d+)}",function(n)
        local value=params[tonumber(n)]
        if value~=nil then return tostring(value) end
    end))
end
agr.locale={get=function() return api:language() end,
            set=function(code) return api:setLanguage(code) end,
            list=function() return decode(api.languages) end}

local requireModule
local function runScript(uri)
    local env={agr=agr,math=math,string=string,table=table,ipairs=ipairs,pairs=pairs,select=select,
               tostring=tostring,tonumber=tonumber,assert=assert,error=error,type=type,print=print,
               pcall=pcall,next=next,require=requireModule}
    local src=assert(api:source(uri),"Script absent du paquet Web : "..tostring(uri))
    local fn,err=load(src,"@"..uri,"t",env)
    assert(fn,err)
    return fn()
end
local loading={}
function requireModule(uri)
    if modules[uri]~=nil then return modules[uri] end
    assert(not loading[uri],"Cyclic require: "..uri)
    loading[uri]=true
    local value=runScript(uri)
    loading[uri]=nil
    if value==nil then value=true end
    modules[uri]=value
    return value
end

function agr.fx.burst(x,y,z,opts) api:burst(x,y,encode(opts or {})) end
function agr.fx.shake(power,duration) api:shake(power,duration or 0.3) end
function agr.fx.flash(r,g,b,a,duration) api:flash(r,g,b,a or 1,duration or 0.3) end
local ids=setmetatable({},{__mode="k"})
local function tilemap(e)
    assert(not e.destroyed and e.components.Tilemap,"the entity has no Tilemap")
    return e.components.Tilemap
end
local function cellIndex(e,x,y)
    local tm=tilemap(e)
    x,y=math.tointeger(x),math.tointeger(y)
    assert(x and y,"Expected integer cell coordinates")
    if x>=1 and y>=1 and x<=tm.width and y<=tm.height then
        local stride=tm.dataWidth
        if not stride or stride==0 then stride=tm.width end
        if x<=stride then return (y-1)*stride+x-1 end
    end
end
local function bind(e)
    local t=e.components.Transform
    local o={}
    objects[e.name]=objects[e.name] or o
    byId[e.id]=o
    ids[o]=e.id
    function o:isValid() return not e.destroyed end
    function o:setName(name)
        if objects[e.name]==o then objects[e.name]=nil end
        e.name=name
        e.components.Name.name=name
        objects[name]=objects[name] or o
    end
    function o:worldPosition()
        local p=api:world(e.id)
        return p.x,p.y,t.position[2]
    end
    function o:destroy()
        if e.destroyed then return end
        api:destroy(e.id)
        for _,child in ipairs(self:children()) do child:destroy() end
        if objects[e.name]==o then objects[e.name]=nil end
        byId[e.id]=nil
    end
    function o:name() return e.name end
    function o:position() return t.position[0],t.position[1],t.position[2] end
    function o:setPosition(x,y,z) t.position[0],t.position[1],t.position[2]=x,y,z or t.position[2] end
    function o:translate(x,y,z) self:setPosition(t.position[0]+x,t.position[1]+y,t.position[2]+(z or 0)) end
    function o:scale() return t.scale[0],t.scale[1],t.scale[2] end
    function o:setScale(x,y,z) t.scale[0],t.scale[1],t.scale[2]=x,y or x,z or x end
    function o:rotation() return 0,0,math.deg(e.angle) end
    function o:setRotation(x,y,z) e.angle=math.rad(z) end
    function o:rotate(x,y,z) e.angle=e.angle+math.rad(z) end
    function o:setActive(a) e.active=a end
    function o:isActive() return e.active end
    function o:children()
        local result={}
        for i=0,e.children.length-1 do result[i+1]=byId[e.children[i].id] end
        return result
    end
    function o:find(name)
        for i=0,e.children.length-1 do
            local child=e.children[i]
            if child.name==name then return byId[child.id] end
        end
    end
    function o:setText(v)
        local label=e.components.UIText
        if label then label.localizationKey="" label.text=tostring(v) end
    end
    function o:text() return e.components.UIText and e.components.UIText.text or "" end
    function o:get(c,k) return decode(api:getField(e.id,c,k)) end
    function o:set(c,k,v) return api:setField(e.id,c,k,encode(v)) end
    function o:tilemapSize()
        local tm=tilemap(e)
        return math.tointeger(tm.width),math.tointeger(tm.height)
    end
    function o:tile(x,y)
        local at=cellIndex(e,x,y)
        return at and math.tointeger(api:tileCells(e.id)[at]) or -1
    end
    function o:setTile(x,y,frame)
        local at=cellIndex(e,x,y)
        if at then api:tileCells(e.id)[at]=assert(math.tointeger(frame),"Expected integer frame") end
    end
    function o:setTiles(rows,mapping)
        tilemap(e)
        assert(type(rows)=="table" and type(rows[1])=="table" and #rows[1]>0,"empty grid")
        local w,h=#rows[1],#rows
        local cells=api:newGrid(w,h)
        for y=1,h do
            local row=rows[y]
            assert(type(row)=="table" and #row==w,"grid rows must have the same length")
            for x=1,w do
                local frame=assert(math.tointeger(row[x]),"Expected integer frame")
                local mapped=type(mapping)=="table" and mapping[frame]
                if math.type(mapped)=="integer" then frame=mapped end
                cells[(y-1)*w+x-1]=frame
            end
        end
        api:replaceGrid(e.id,w,h,cells)
    end
    function o:script() return instances[e.id] end
end
for i=0,api.entities.length-1 do bind(api.entities[i]) end
local scripts={}
local function attach(e)
    if e.source and e.source~="" then
        local instance=assert(runScript(e.components.Script.script),"Expected a Lua component")
        instance.entity=byId[e.id]
        local props=decode(e.props)
        for key,prop in pairs(instance.properties or {}) do
            local value=props[key]
            if value==nil then
                if type(prop)=="table" then value=prop.default else value=prop end
            end
            instance[key]=value
        end
        instances[e.id]=instance
        scripts[#scripts+1]={entity=e,script=instance}
    end
end
for i=0,api.entities.length-1 do attach(api.entities[i]) end
function agr.clone(o,parent)
    assert(o and o:isValid(),"Invalid prototype")
    if parent then parent=assert(ids[parent],"Invalid parent") end
    local copies=api:clone(ids[o],parent)
    for i=0,copies.length-1 do bind(copies[i]) end
    for i=0,copies.length-1 do attach(copies[i]) end
    return byId[copies[0].id]
end
-- Fengari passes the JavaScript receiver first, then the explicit arguments.
return function(_,action)
    if action=="close" then
        for _,item in ipairs(scripts) do
            if item.started and item.script.onDestroy then item.script:onDestroy() end
        end
        return
    end
    for _,item in ipairs(scripts) do
        if item.entity.visible and not item.started then
            item.started=true
            if item.script.onStart then item.script:onStart() end
        end
    end
    for i=0,api.events.length-1 do
        local evt=api.events[i]
        local target=instances[evt.target]
        if target and type(target[evt.message])=="function" then target[evt.message](target,byId[evt.sender]) end
    end
    -- Spawned instances begin on the next frame, after their script properties are set.
    for i=1,#scripts do
        local item=scripts[i]
        if item.started and item.entity.visible and item.script.onUpdate then item.script:onUpdate(api.dt) end
    end
    for i=#scripts,1,-1 do
        local item=scripts[i]
        if item.entity.destroyed then
            if item.started and item.script.onDestroy then item.script:onDestroy() end
            instances[item.entity.id]=nil
            table.remove(scripts,i)
        end
    end
end
