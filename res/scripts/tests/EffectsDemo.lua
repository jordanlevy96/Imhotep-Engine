-- Puts the camera where the editor looks from, and slowly turns the shapes of the effects demo.
EffectsDemo = {}

local SHAPES = { "RedCube", "Octahedron", "Pyramid" }

function EffectsDemo:ready()
    GameManager.camera:SetPerspective(45)
    GameManager.camera.transform.Pos = vec3(0, 3, 17)
    GameManager.camera:SetYawPitch(90, -4)
end

function EffectsDemo:process(_deltaMs)
    for _, name in ipairs(SHAPES) do
        RotateEntity(GetEntityByName(name), 0.4, vec3(0, 1, 0))
    end
end

return EffectsDemo
