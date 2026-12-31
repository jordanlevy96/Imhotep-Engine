-- Puts every row of the things table in the scene, in its paint.
Shelf = {
    editorPreview = true,
    controls = {
        { key = "space", label = "Space between things", min = 1, max = 4, digits = 1 },
    },
    space = 2.4,
}

-- The middle of a paint's colors, each as strong as its part.
local function mix(paint)
    local colors = DataTables.Get("colors")
    local red, green, blue, all = 0, 0, 0, 0
    for name, part in pairs(paint.parts) do
        local r, g, b = DataTables.Rgb(colors[name].color)
        red, green, blue, all = red + r * part, green + g * part, blue + b * part, all + part
    end
    return red / all, green / all, blue / all
end

function Shelf:ready()
    local things, paints = DataTables.Get("things"), DataTables.Get("paints")
    self.seconds = 0
    self.standing = {}
    for place, thing in ipairs(things) do
        local id = RegisterEntity()
        RegisterSprite(id, thing.picture)
        local transform = GetTransform(id)
        transform.Pos = vec3((place - (#things + 1) / 2) * self.space, 0, 0.5)
        transform.Scale = vec3(thing.size, thing.size, thing.size)
        local red, green, blue = mix(paints[thing.paint])
        transform.Color = vec4(red, green, blue, 1)
        table.insert(self.standing, { id = id, thing = thing, x = transform.Pos.x })
    end
end

function Shelf:process(deltaMs)
    self.seconds = self.seconds + deltaMs / 1000
    for _, one in ipairs(self.standing) do
        local thing, transform = one.thing, GetTransform(one.id)
        if thing.moves == "hops" then
            transform.Pos.y = thing.distance * math.abs(math.sin(self.seconds * math.pi / thing.seconds))
        elseif thing.moves == "slides" then
            transform.Pos.x = one.x + thing.distance * math.sin(self.seconds * 2 * math.pi / thing.seconds)
        end
    end
end

return Shelf
