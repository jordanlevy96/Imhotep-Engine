-- Turns the shapes of the graphics demo scene around a tilted axis, a full turn every 360 / degreesPerTick ticks.
GraphicsDemo = {}

local SHAPES = { "Cube", "Slab", "Octahedron", "OutlinedCube" }

function GraphicsDemo:ready()
    GameManager.camera:SetPerspective(45)
    GameManager.camera.transform.Pos = vec3(0, 5, 14)
    GameManager.camera:SetYawPitch(90, -21)
end

function GraphicsDemo:process(_deltaMs)
    for _, name in ipairs(SHAPES) do
        RotateEntity(GetEntityByName(name), tonumber(self.degreesPerTick), vec3(0.25, 1, 0))
    end
end

return GraphicsDemo
