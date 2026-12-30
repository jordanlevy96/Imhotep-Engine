-- Walks the figure around the pictures demo, and puts crates on the belt that move along with it.
PicturesDemo = {
    editorPreview = function(self) self:makeCrates() end,
    speed = 2, -- units per second
}

-- Rows of figure.png: 4 frames each
local TOWARD, AWAY, SIDE = 0, 4, 8

local corners = {
    { x = 4.5, z = -1.6 },  -- behind the tower and the block
    { x = 4.5, z = 2.1 },
    { x = -4, z = 2.1 },    -- in front of the belt
    { x = -4, z = -1.6 },
}

function PicturesDemo:ready()
    self.figure = GetEntityByName("Figure")
    self:makeCrates()
    self.target = 0
    self:turn()
end

function PicturesDemo:makeCrates()
    self.crates = {}
    for i = 1, 3 do
        local crate = RegisterEntity()
        RegisterSprite(crate, { picture = "textures/placeholders/crate.png", shadow = 0.35 })
        GetTransform(crate).Pos = vec3(i * 4 - 9, 0, 1.65)
        self.crates[i] = crate
    end
end

function PicturesDemo:turn()
    self.target = self.target % #corners + 1
    local pos = GetTransform(self.figure).Pos
    local x, z = corners[self.target].x - pos.x, corners[self.target].z - pos.z
    local sprite = GetSprite(self.figure)
    if math.abs(x) > math.abs(z) then
        sprite:Play(SIDE, 4, 8, true)
        sprite.flip = x < 0
    else
        sprite:Play(z > 0 and TOWARD or AWAY, 4, 8, true)
        sprite.flip = false
    end
end

function PicturesDemo:process(delta)
    local seconds = delta / 1000
    local transform = GetTransform(self.figure)
    local target = corners[self.target]
    local x, z = target.x - transform.Pos.x, target.z - transform.Pos.z
    local left = math.sqrt(x * x + z * z)
    local step = math.min(self.speed * seconds, left)
    if left > 0 then
        transform.Pos.x = transform.Pos.x + x / left * step
        transform.Pos.z = transform.Pos.z + z / left * step
    end
    if step == left then
        self:turn()
    end

    -- The belt's picture moves one tile in 8 frames, at 8 frames per second.
    for _, crate in ipairs(self.crates) do
        local pos = GetTransform(crate).Pos
        pos.x = (pos.x + 6 + seconds) % 12 - 6
    end
end
