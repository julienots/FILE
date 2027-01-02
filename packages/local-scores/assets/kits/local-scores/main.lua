-- Un tableau par clé. Les données restent sur le poste du joueur.
local Scores = {}
function Scores.new(key, limit)
    limit = limit or 5
    assert(type(key) == "string" and #key > 0, "Missing save key")
    assert(type(limit) == "number" and limit >= 1 and limit <= 100 and limit % 1 == 0, "Invalid limit")
    local function valid(n)
        return type(n) == "number" and n >= 0 and n < math.huge and n % 1 == 0
    end
    local board, rows = {}, {}
    local function insert(name, points)
        local rank = 1
        while rows[rank] and rows[rank].points >= points do rank = rank + 1 end
        if rank > limit then return nil end
        table.insert(rows, rank, {name=name, points=points})
        if #rows > limit then table.remove(rows) end
        return rank
    end
    local previous = agr.save.get(key, {})
    if type(previous) == "table" then
        for _, row in ipairs(previous) do
            if type(row) == "table" and type(row.name) == "string" and valid(row.points) then
                insert(row.name, row.points)
            end
        end
    end
    function board:submit(name, points)
        assert(type(name) == "string" and #name > 0 and valid(points), "Invalid score")
        local rank = insert(name, points)
        if rank then agr.save.set(key, rows) end
        return rank
    end
    function board:at(rank)
        local row = rows[rank]
        if row then return row.points, row.name end
        return nil
    end
    function board:clear()
        rows = {}
        agr.save.remove(key)
    end
    return board
end
return Scores
