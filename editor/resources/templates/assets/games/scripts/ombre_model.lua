-- Outils partagés des modèles 3D d'Ombreval (pivot « Sprite » > « Model » > maillages et os) :
-- teinte (flash de dégâts), visibilité (clignotement) et orientation douce vers une direction.
local M = {}

local function meshes(root, out)
    for _, c in ipairs(root:children()) do
        if c:has("MeshRenderer") then out[#out + 1] = c end
        meshes(c, out)
    end
    return out
end

-- Liste (mise en cache sur `owner`) des maillages sous `root`.
function M.meshes(owner, root)
    if not root then return {} end
    if not owner._meshes or owner._meshesRoot ~= root then owner._meshes, owner._meshesRoot = meshes(root, {}), root end
    return owner._meshes
end

function M.tint(owner, root, c)
    for _, m in ipairs(M.meshes(owner, root)) do m:set("MeshRenderer", "color", c) end
end

function M.visible(owner, root, on)
    if owner._visible == on then return end
    owner._visible = on
    for _, m in ipairs(M.meshes(owner, root)) do m:set("MeshRenderer", "visible", on) end
end

-- Tourne le pivot vers (dx, dz) (le modèle regarde +Z), en douceur ; dt nil = immédiat.
function M.face(owner, pivot, dx, dz, dt, rate)
    if not pivot then return end
    if dx * dx + dz * dz > 1e-4 then
        local target = math.deg(math.atan(dx, dz))
        local yaw = owner._yaw or target
        local d = (target - yaw + 540) % 360 - 180
        yaw = dt and yaw + d * math.min(1, (rate or 14) * dt) or target
        owner._yaw = yaw
    end
    pivot:setRotation(0, owner._yaw or 0, 0)
end

return M
