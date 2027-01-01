-- A small grid to walk and build on: miners, belts that join, a ring, chests, and a machine with arms. GridSim (C++) moves
-- everything, GridBuilder.lua turns the mouse into edits, and this script shows the result with cubes.
GridDemo = {}

local WIDTH, HEIGHT = 24, 14
local WALK_SPEED = 5 -- tiles a second
local REACH = 6      -- tiles
local ITEM_COLORS = { red = vec4(0.95, 0.35, 0.30, 1), blue = vec4(0.35, 0.60, 0.98, 1),
    green = vec4(0.40, 0.85, 0.45, 1) }
local GROUND_COLORS = { red = vec4(0.55, 0.36, 0.32, 1), blue = vec4(0.34, 0.42, 0.58, 1) }
local STEPS = { north = { 0, -1 }, east = { 1, 0 }, south = { 0, 1 }, west = { -1, 0 } }

function GridDemo:ready()
    GameManager.camera:SetPerspective(40)
    GameManager.camera.transform.Pos = vec3(0, 19, 13.5)
    GameManager.camera:SetYawPitch(90, -56)

    self.cube = CreateRenderComponent("Lighting.shader", "cube.obj")
    self.light = GetEntityByName("Light")
    self.itemBoxes, self.pieceBoxes = {}, {}

    self.machines = dofile(RES_PATH .. "scripts/tests/GridDemoMachines.lua")
    self.grid = GridSim.new(self.machines, WIDTH, HEIGHT)
    self:setUp()
    self.walker = GridWalker.new(16.5, 9.5, 0.6)
    self.figure = self:box(0, 0, 0, 0.6, 0.6, 1.1, vec4(0.95, 0.95, 0.98, 1))
    self.cursor = self:box(0, 0, 0, 1, 1, 0.3, vec4(1, 1, 1, 0.4))
    self.cursorWay = self:box(0, 0, 0, 0.3, 0.3, 0.3, vec4(1, 1, 1, 0.8))
    self:startBuilding()
end

function GridDemo:startBuilding()
    self.builder = dofile(RES_PATH .. "scripts/grid/GridBuilder.lua").new(self.grid, self.walker, REACH)
    self.shownEdits = nil
end

-- What is there at the start.
function GridDemo:setUp()
    local function ground(x, y, size, item, amount)
        for i = 0, size * size - 1 do
            self.grid:SetDeposit(x + i % size, y + i // size, item, amount)
        end
        self:box(x + size / 2, y + size / 2, 0, size, size, 0.03, GROUND_COLORS[item])
    end
    local function place(name, x, y, turn)
        local placed, reason = self.grid:Place(name, x, y, turn)
        if not placed then
            log_error("GridDemo: can't place " .. name .. " at " .. x .. ", " .. y .. ": " .. reason)
        end
    end
    local function belts(x, y, turn, count)
        for i = 0, count - 1 do
            place("belt", x + i * STEPS[turn][1], y + i * STEPS[turn][2], turn)
        end
    end

    -- Two miners, a curve, and a belt that joins from the side.
    ground(1, 2, 2, "red")
    ground(4, 2, 2, "blue")
    place("miner", 1, 2)
    place("miner", 4, 2)
    belts(1, 1, "east", 8)
    belts(9, 1, "south", 3)
    belts(9, 4, "east", 4)
    place("chest", 13, 4)

    -- A ring that one miner fills with 20 items, and a miner that fills its chest directly.
    ground(1, 9, 2, "blue", 5)
    place("miner", 1, 9, "east")
    belts(3, 7, "south", 3)
    belts(3, 10, "east", 1)
    belts(4, 10, "north", 3)
    belts(4, 7, "west", 1)
    ground(7, 8, 2, "red")
    place("miner", 7, 8, "south")
    place("chest", 8, 10)

    -- An arm takes red and blue from the belt to a mixer, and another one takes away what it makes.
    place("arm", 11, 5, "south")
    place("mixer", 11, 6)
    place("arm", 13, 6, "east")
    place("chest", 14, 6)

    -- Room to build.
    ground(17, 2, 3, "red")
    ground(18, 10, 3, "blue")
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

function GridDemo:process(_deltaMs)
    self:walk()
    self:build()
    self.grid:Step()
    self:show()
end

function GridDemo:walk()
    local window = GameManager.window
    local function held(key, other)
        return (window:IsKeyPressed(key) or window:IsKeyPressed(other)) and 1 or 0
    end
    self.walker:Walk(self.grid, held("D", "RIGHT") - held("A", "LEFT"), held("S", "DOWN") - held("W", "UP"), WALK_SPEED)
end

-- The place of the mouse in the window.
function GridDemo:point(cursor)
    local x, z = GetGroundPoint(cursor.x, cursor.y)
    if x then
        self.builder:hover(x + WIDTH / 2, z + HEIGHT / 2)
    else
        self.builder:hover(nil)
    end
end

-- A click can be over before the next tick, so build() alone would miss it.
function GridDemo:click(cursor, button)
    self:point(cursor)
    if button == 0 then
        self.builder:press()
    elseif button == 1 then
        self.builder:remove()
    end
end

function GridDemo:build()
    self:point(GameManager.window:GetCursor())
    if GameManager.window:IsMousePressed(0) then
        self.builder:press()
    else
        self.builder:release()
    end
    if GameManager.window:IsMousePressed(1) then
        self.builder:remove()
    end
end

-- Takes everything out of all chests.
function GridDemo:emptyChests()
    for _, chest in ipairs(self.chests) do
        for item, count in pairs(self.grid:Contents(chest.x, chest.y)) do
            self.grid:TakeOut(chest.x, chest.y, item, count)
        end
    end
end

-- In memory only. A game would write self.saved to a file.
function GridDemo:save()
    local x, y = self.walker:GetPosition()
    self.saved = { grid = self.grid:Save(), x = x, y = y }
end

function GridDemo:load()
    if self.saved then
        self.grid = assert(GridSim.load(self.machines, self.saved.grid))
        self.walker:SetPosition(self.saved.x, self.saved.y)
        self:startBuilding()
    end
end

-- ----------------------------------------------------------------------------
-- Showing it
-- ----------------------------------------------------------------------------

function GridDemo:show()
    if self.shownEdits ~= self.builder.edits then
        self.shownEdits = self.builder.edits
        self:showPieces()
    end
    self:showItems()
    self:showCursor()

    local x, y = self.walker:GetPosition()
    local figure = GetTransform(self.figure)
    figure.Pos = vec3(x - WIDTH / 2, figure.Pos.y, y - HEIGHT / 2)

    for _, miner in ipairs(self.miners) do
        local _, progress = self.grid:GetMiner(miner.x, miner.y)
        GetTransform(miner.piston).Pos.y = 0.55 + 0.4 * progress
    end
    for _, mixer in ipairs(self.mixers) do
        local _, progress = self.grid:GetMaker(mixer.x, mixer.y)
        GetTransform(mixer.drum).Scale.y = 0.1 + 0.3 * progress
    end
    for _, arm in ipairs(self.arms) do
        local _, across, item = self.grid:GetArm(arm.x, arm.y)
        local way = STEPS[arm.turn]
        local hand = GetTransform(arm.hand)
        hand.Pos = vec3(arm.x + 0.5 + way[1] * (across * 2 - 1) * 0.8 - WIDTH / 2, 0.75,
            arm.y + 0.5 + way[2] * (across * 2 - 1) * 0.8 - HEIGHT / 2)
        hand.Color = item and ITEM_COLORS[item] or vec4(0.75, 0.72, 0.35, 1)
    end
    for _, chest in ipairs(self.chests) do
        local count = 0
        for _, held in pairs(self.grid:Contents(chest.x, chest.y)) do
            count = count + held
        end
        local transform = GetTransform(chest.fill)
        local height = 0.02 + count / 30
        transform.Scale.y = height / 2
        transform.Pos.y = 0.8 + height / 2
    end
end

-- Makes all boxes of the pieces again. Fine for a small grid that changes now and then.
function GridDemo:showPieces()
    for _, id in ipairs(self.pieceBoxes) do
        DestroyEntity(id)
    end
    self.pieceBoxes, self.miners, self.chests, self.mixers, self.arms = {}, {}, {}, {}, {}
    local function box(...)
        local id = self:box(...)
        table.insert(self.pieceBoxes, id)
        return id
    end
    for y = 0, HEIGHT - 1 do
        for x = 0, WIDTH - 1 do
            local piece = self.grid:At(x, y)
            if piece and piece.x == x and piece.y == y then
                local kind = self.grid:KindOf(piece.name)
                if kind == "belt" then
                    local dx, dy = STEPS[piece.turn][1], STEPS[piece.turn][2]
                    box(x + 0.5, y + 0.5, 0, 0.96, 0.96, 0.12, vec4(0.24, 0.26, 0.32, 1))
                    box(x + 0.5 + dx * 0.4, y + 0.5 + dy * 0.4, 0.12, dx == 0 and 0.5 or 0.08, dy == 0 and 0.5 or 0.08,
                        0.02, vec4(0.75, 0.72, 0.35, 1))
                elseif kind == "miner" then
                    box(x + 1, y + 1, 0, 1.8, 1.8, 0.7, vec4(0.55, 0.57, 0.62, 1))
                    local piston = box(x + 1, y + 1, 0.7, 0.7, 0.7, 0.6, vec4(0.90, 0.75, 0.30, 1))
                    local outX, outY = self.grid:OutletOf(piece.name, x, y, piece.turn)
                    box((x + 1) * 0.42 + (outX + 0.5) * 0.58, (y + 1) * 0.42 + (outY + 0.5) * 0.58, 0, 0.5, 0.5, 0.35,
                        vec4(0.75, 0.72, 0.35, 1))
                    table.insert(self.miners, { x = x, y = y, piston = piston })
                elseif kind == "maker" then
                    box(x + 1, y + 1, 0, 1.8, 1.8, 0.8, vec4(0.42, 0.52, 0.50, 1))
                    local drum = box(x + 1, y + 1, 0.4, 1.1, 1.1, 0.8, vec4(0.40, 0.85, 0.45, 1))
                    table.insert(self.mixers, { x = x, y = y, drum = drum })
                elseif kind == "arm" then
                    box(x + 0.5, y + 0.5, 0, 0.5, 0.5, 0.6, vec4(0.55, 0.57, 0.62, 1))
                    table.insert(self.arms, { x = x, y = y, turn = piece.turn, hand = box(x, y, 0, 0.26, 0.26, 0.26,
                        vec4(1, 1, 1, 1)) })
                else
                    box(x + 0.5, y + 0.5, 0, 0.9, 0.9, 0.8, vec4(0.62, 0.45, 0.30, 1))
                    local fill = box(x + 0.5, y + 0.5, 0.8, 0.7, 0.7, 0.02, vec4(0.95, 0.90, 0.75, 1))
                    table.insert(self.chests, { x = x, y = y, fill = fill })
                end
            end
        end
    end
end

function GridDemo:showItems()
    local items = self.grid:ItemsIn(0, 0, WIDTH - 1, HEIGHT - 1)
    for i, item in ipairs(items) do
        if not self.itemBoxes[i] then
            self.itemBoxes[i] = self:box(0, 0, 0.12, 0.22, 0.22, 0.22, vec4(1, 1, 1, 1))
        end
        local transform = GetTransform(self.itemBoxes[i])
        transform.Pos = vec3(item.x - WIDTH / 2, 0.24, item.y - HEIGHT / 2)
        transform.Color = ITEM_COLORS[item.item]
    end
    for i = #items + 1, #self.itemBoxes do
        GetTransform(self.itemBoxes[i]).Pos = vec3(0, -100, 0) -- Kept for later
    end
end

-- A see-through box where the piece in hand would go: green if it can, red if it can't. A small box shows
-- which way it faces: where a belt goes and where a miner's items come out.
function GridDemo:showCursor()
    local x, y, width, height = self.builder:place()
    local cursor, way = GetTransform(self.cursor), GetTransform(self.cursorWay)
    if not x then
        cursor.Pos, way.Pos = vec3(0, -100, 0), vec3(0, -100, 0)
        return
    end
    cursor.Pos = vec3(x + width / 2 - WIDTH / 2, 0.45, y + height / 2 - HEIGHT / 2)
    cursor.Scale = vec3(width / 2, 0.45, height / 2)
    cursor.Color = self.builder:check() and vec4(0.35, 0.95, 0.45, 0.45) or vec4(0.98, 0.30, 0.25, 0.45)

    local name, turn = self.builder.name, self.builder.turn
    local wayX, wayY = self.grid:OutletOf(name, x, y, turn)
    local kind = self.grid:KindOf(name)
    if kind == "belt" or kind == "arm" then
        wayX, wayY = x + STEPS[turn][1] * 0.6, y + STEPS[turn][2] * 0.6
    end
    way.Pos = wayX and vec3(wayX + 0.5 - WIDTH / 2, 0.45, wayY + 0.5 - HEIGHT / 2) or vec3(0, -100, 0)
end

return GridDemo
