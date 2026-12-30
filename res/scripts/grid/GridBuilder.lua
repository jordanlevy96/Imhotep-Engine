-- Building on a grid by hand: a piece at the cursor, a turn, pressing and dragging. It draws nothing and
-- reads no keys, so any game can put its own controls and looks on it.
--
--   local GridBuilder = dofile(RES_PATH .. "scripts/grid/GridBuilder.lua")
--   self.builder = GridBuilder.new(self.grid)
--   self.builder:pick("belt")
--   self.builder:hover(x, y)           -- every tick: the cursor, in tiles
--   self.builder:press()               -- while the mouse button is held, every tick
--   self.builder:release()             -- when it isn't
--
-- Whoever builds can have a place and a reach: give new() a walker and a reach in tiles.
-- docs/architecture/GRID_SIMULATION.md tells more.
local GridBuilder = {}
GridBuilder.__index = GridBuilder

local TURNS = { "north", "east", "south", "west" }
local STEPS = { north = { 0, -1 }, east = { 1, 0 }, south = { 0, 1 }, west = { -1, 0 } }

function GridBuilder.new(grid, walker, reach)
    return setmetatable({
        grid = grid,
        walker = walker,
        reach = reach,
        name = nil,     -- the piece to place, or nil
        turn = "north",
        x = nil,        -- the cursor, in tiles
        y = nil,
        edits = 0,      -- counts changes to the grid, so a game knows when to draw it again
        left = {},      -- items that came off, by name
    }, GridBuilder)
end

-- The piece to place next, or nil for none.
function GridBuilder:pick(name)
    self.name = name
    self.last = nil
end

-- A quarter turn clockwise, or back. Turns the piece in hand, or without one the piece at the cursor.
function GridBuilder:rotate(back)
    local function nextTurn(turn)
        for i, name in ipairs(TURNS) do
            if name == turn then
                return TURNS[(i - 1 + (back and 3 or 1)) % 4 + 1]
            end
        end
    end
    if self.name then
        self.turn = nextTurn(self.turn)
        return true
    end
    local piece = self:pieceAtCursor()
    if not piece then
        return false, "empty"
    end
    if not self:canReachPiece(piece) then
        return false, "too far"
    end
    return self:keep(self.grid:Turn(piece.x, piece.y, nextTurn(piece.turn)))
end

-- Where the cursor is, in tiles with a fraction, or nil when it isn't over the grid.
function GridBuilder:hover(x, y)
    self.x, self.y = x, y
end

function GridBuilder:pieceAtCursor()
    return self.x and self.grid:At(math.floor(self.x), math.floor(self.y)) or nil
end

-- The north-west tile of the piece in hand, with its middle at the cursor. nil without a piece or cursor.
function GridBuilder:place()
    if not (self.name and self.x) then
        return nil
    end
    local width, height = self.grid:SizeOf(self.name, self.turn)
    return math.floor(self.x - width / 2 + 0.5), math.floor(self.y - height / 2 + 0.5), width, height
end

function GridBuilder:canReach(x, y, width, height)
    return not (self.walker and self.reach) or self.walker:Reaches(x, y, width, height, self.reach)
end

function GridBuilder:canReachPiece(piece)
    local width, height = self.grid:SizeOf(piece.name, piece.turn)
    return self:canReach(piece.x, piece.y, width, height)
end

-- Can the piece in hand go to the cursor? If not, also gives why: "too far", "someone is there", "occupied",
-- "off the grid", or "nothing" without a piece or cursor.
function GridBuilder:check()
    local x, y, width, height = self:place()
    if not x then
        return false, "nothing"
    end
    return self:checkAt(x, y, width, height, self.turn)
end

function GridBuilder:checkAt(x, y, width, height, turn)
    if not self:canReach(x, y, width, height) then
        return false, "too far"
    end
    local there = self.grid:At(x, y)
    if there and there.name == self.name and there.x == x and there.y == y and there.turn ~= turn then
        return true -- the same piece, only turned
    end
    local fits, reason = self.grid:CanPlace(self.name, x, y, turn)
    if not fits then
        return false, reason
    end
    if self.walker and self:isInTheWay() and self.walker:IsOn(x, y, width, height) then
        return false, "someone is there"
    end
    return true
end

-- Belts can be walked on; other pieces can't.
function GridBuilder:isInTheWay()
    return self.grid:KindOf(self.name) ~= "belt"
end

-- Counts an edit and collects what came off.
function GridBuilder:keep(done, left)
    if not done then
        return false, left
    end
    self.edits = self.edits + 1
    for item, count in pairs(left) do
        self.left[item] = (self.left[item] or 0) + count
    end
    return true
end

function GridBuilder:put(x, y, turn)
    if self.grid:At(x, y) then
        return self:keep(self.grid:Turn(x, y, turn))
    end
    return self:keep(self.grid:Place(self.name, x, y, turn))
end

-- Places the piece in hand at the cursor. Call it on every tick while the button is held: belts then
-- follow the cursor, each turned towards the next.
function GridBuilder:press()
    local x, y, width, height = self:place()
    if not x then
        return false, "nothing"
    end
    if self.last and (self.last.x ~= x or self.last.y ~= y) and self.grid:KindOf(self.name) == "belt" then
        return self:drag(x, y)
    end
    if self.last and self.last.x == x and self.last.y == y then
        return false, "done"
    end
    local fits, reason = self:checkAt(x, y, width, height, self.turn)
    if fits then
        self.last = { x = x, y = y }
        return self:put(x, y, self.turn)
    end
    return false, reason
end

function GridBuilder:drag(x, y)
    while self.last.x ~= x or self.last.y ~= y do
        local dx, dy = x - self.last.x, y - self.last.y
        local turn
        if math.abs(dx) >= math.abs(dy) then
            turn = dx > 0 and "east" or "west"
        else
            turn = dy > 0 and "south" or "north"
        end
        local nextX, nextY = self.last.x + STEPS[turn][1], self.last.y + STEPS[turn][2]
        local fits, reason = self:checkAt(nextX, nextY, 1, 1, turn)
        local there = self.grid:At(nextX, nextY)
        local isSame = there and there.name == self.name and there.turn == turn
        if not fits and not isSame then
            -- A belt that runs into something still points at it.
            if reason == "occupied" then
                self:turnBelt(self.last.x, self.last.y, turn)
            end
            return false, reason
        end
        self:turnBelt(self.last.x, self.last.y, turn)
        if not isSame then
            self:put(nextX, nextY, turn)
        end
        self.turn = turn
        self.last = { x = nextX, y = nextY }
    end
    return true
end

function GridBuilder:turnBelt(x, y, turn)
    local belt = self.grid:At(x, y)
    if belt and belt.name == self.name and belt.turn ~= turn then
        self:keep(self.grid:Turn(x, y, turn))
    end
end

function GridBuilder:release()
    self.last = nil
end

-- Takes away the piece at the cursor.
function GridBuilder:remove()
    local piece = self:pieceAtCursor()
    if not piece then
        return false, "empty"
    end
    if not self:canReachPiece(piece) then
        return false, "too far"
    end
    return self:keep(self.grid:Remove(piece.x, piece.y))
end

return GridBuilder
