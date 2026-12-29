-- Input for the terrain demo: Escape closes. The sliders get the mouse through the UI (res/ui/state/terrain.lua).
local input = { _contract = { role = "input", needs = { "ui" } } }

function input:handleInput()
    while #EventQueue > 0 do
        local event = table.remove(EventQueue, 1)
        if event.type == InputTypes.KEY and event.input == "ESCAPE" then
            GameManager.window:CloseWindow()
        end
    end
    TerrainPanel.apply()
    RefreshUI()
end

return input
