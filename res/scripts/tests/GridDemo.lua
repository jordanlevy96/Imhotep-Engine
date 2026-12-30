-- Two miners whose belts join, and a ring, on a small grid. GridSim (C++) moves everything; this script
-- places the pieces, calls Step() once a tick and shows the result with cubes.
GridDemo = {}

local WIDTH, HEIGHT = 16, 10
local ITEM_COLORS = { red = vec4(0.95, 0.35, 0.30, 1), blue = vec4(0.35, 0.60, 0.98, 1) }

function GridDemo:ready()
    GameManager.camera:SetPerspective(40)
    GameManager.camera.transform.Pos = vec3(0, 13, 10)
    GameManager.camera:SetYawPitch(90, -54)

    self.cube = CreateRenderComponent("Lighting.shader", "cube.obj")
    self.light = GetEntityByName("Light")
    self.items = {}

    self.machines = dofile(RES_PATH .. "scripts/tests/GridDemoMachines.lua")
    self.grid = GridSim.new(self.machines, WIDTH, HEIGHT)
    self:build()
end

-- A cube of a size at a place on the grid, in tiles. x goes to the right and y towards the viewer.
function GridDemo:box(x, y, height, sizeX, sizeY, sizeUp, color)
    local id = RegisterEntity()
    local transform = GetTransform(id)
    transform.Pos = vec3(x - WIDTH / 2, height + sizeUp / 2, y - HEIGHT / 2)
    transform.Scale = vec3(sizeX / 2, sizeUp / 2, sizeY / 2)
    transform.Color = color
    RegisterRenderComponent(id, self.cube)
    RegisterLighting(id, self.light)
    return id
end

function GridDemo:place(name, x, y, turn)
    local placed, reason = self.grid:Place(name, x, y, turn)
    if not placed then
        log_error("GridDemo: can't place " .. name .. " at " .. x .. ", " .. y .. ": " .. reason)
        return
    end
    if name == "belt" then
        self:box(x + 0.5, y + 0.5, 0, 0.96, 0.96, 0.12, vec4(0.24, 0.26, 0.32, 1))
        local dx = turn == "east" and 1 or turn == "west" and -1 or 0
        local dy = turn == "south" and 1 or turn == "north" and -1 or 0
        self:box(x + 0.5 + dx * 0.4, y + 0.5 + dy * 0.4, 0.12, dx == 0 and 0.5 or 0.08, dy == 0 and 0.5 or 0.08, 0.02,
            vec4(0.75, 0.72, 0.35, 1))
    elseif name == "miner" then
        self:box(x + 1, y + 1, 0, 1.8, 1.8, 0.7, vec4(0.55, 0.57, 0.62, 1))
        local piston = self:box(x + 1, y + 1, 0.7, 0.7, 0.7, 0.6, vec4(0.90, 0.75, 0.30, 1))
        table.insert(self.miners, { x = x, y = y, piston = piston })
    else
        self:box(x + 0.5, y + 0.5, 0, 0.9, 0.9, 0.8, vec4(0.62, 0.45, 0.30, 1))
        self.fills[x .. "," .. y] = self:box(x + 0.5, y + 0.5, 0.8, 0.7, 0.7, 0.02, vec4(0.95, 0.90, 0.75, 1))
    end
end

function GridDemo:belts(x, y, turn, count)
    for i = 0, count - 1 do
        local dx = turn == "east" and i or turn == "west" and -i or 0
        local dy = turn == "south" and i or turn == "north" and -i or 0
        self:place("belt", x + dx, y + dy, turn)
    end
end

function GridDemo:build()
    self.miners, self.fills = {}, {}

    -- Two miners, a curve, and a belt that joins from the side.
    self.grid:SetDeposit(1, 2, "red")
    self.grid:SetDeposit(4, 2, "blue")
    self:place("miner", 1, 2)
    self:place("miner", 4, 2)
    self:belts(1, 1, "east", 3)
    self:belts(4, 1, "east", 5)
    self:belts(9, 1, "south", 3)
    self:belts(9, 4, "east", 4)
    self:place("chest", 13, 4)

    -- A ring that one miner fills with 20 items, and a miner that fills its chest directly.
    self.grid:SetDeposit(1, 7, "blue", 20)
    self:place("miner", 1, 7, "east")
    self:belts(3, 5, "south", 3)
    self:belts(3, 8, "east", 1)
    self:belts(4, 8, "north", 3)
    self:belts(4, 5, "west", 1)
    self.grid:SetDeposit(7, 6, "red")
    self:place("miner", 7, 6, "south")
    self:place("chest", 8, 8)
end

-- Every chest, by the text "x,y".
function GridDemo:emptyChests()
    for place in pairs(self.fills) do
        local x, y = place:match("(%d+),(%d+)")
        x, y = tonumber(x), tonumber(y)
        for item, count in pairs(self.grid:Contents(x, y)) do
            self.grid:TakeOut(x, y, item, count)
        end
    end
end

-- In memory only. A game would write self.saved to a file.
function GridDemo:save()
    self.saved = self.grid:Save()
end

function GridDemo:load()
    if self.saved then
        self.grid = assert(GridSim.load(self.machines, self.saved))
    end
end

function GridDemo:process(_deltaMs)
    self.grid:Step()
    self:show()
end

function GridDemo:show()
    local items = self.grid:ItemsIn(0, 0, WIDTH - 1, HEIGHT - 1)
    for i, item in ipairs(items) do
        if not self.items[i] then
            self.items[i] = self:box(0, 0, 0.12, 0.22, 0.22, 0.22, vec4(1, 1, 1, 1))
        end
        local transform = GetTransform(self.items[i])
        transform.Pos = vec3(item.x - WIDTH / 2, 0.24, item.y - HEIGHT / 2)
        transform.Color = ITEM_COLORS[item.item]
    end
    for i = #items + 1, #self.items do
        GetTransform(self.items[i]).Pos = vec3(0, -100, 0) -- Kept for later
    end

    for _, miner in ipairs(self.miners) do
        local _, progress = self.grid:GetMiner(miner.x, miner.y)
        GetTransform(miner.piston).Pos.y = 0.55 + 0.4 * progress
    end
    for place, fill in pairs(self.fills) do
        local x, y = place:match("(%d+),(%d+)")
        local count = 0
        for _, held in pairs(self.grid:Contents(tonumber(x), tonumber(y))) do
            count = count + held
        end
        local transform = GetTransform(fill)
        local height = 0.02 + count / 30
        transform.Scale.y = height / 2
        transform.Pos.y = 0.8 + height / 2
    end
end

return GridDemo
