-- Turns its object around, and looks at the scene from the front.
Spinner = {
    controls = {
        { key = "degreesPerTick", label = "Speed", min = 0, max = 5, digits = 1 },
    },
    degreesPerTick = 1,
}

function Spinner:ready()
    GameManager.camera:SetPerspective(45)
    GameManager.camera.transform.Pos = vec3(0, 5, 14)
    GameManager.camera:SetYawPitch(90, -21)
end

function Spinner:process(_deltaMs)
    RotateEntity(self.__entityId, self.degreesPerTick, vec3(0, 1, 0))
end

return Spinner
