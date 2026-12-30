-- Input for the grid demo: E empties the chests, S saves, L loads, P pauses, Escape closes.
local input = { _contract = { role = "input" } }

function input:handleInput()
    while #EventQueue > 0 do
        local event = table.remove(EventQueue, 1)
        if event.type == InputTypes.KEY then
            if event.input == "E" then
                GridDemo:emptyChests()
            elseif event.input == "S" then
                GridDemo:save()
            elseif event.input == "L" then
                GridDemo:load()
            elseif event.input == "P" then
                GameManager:TogglePause()
            elseif event.input == "ESCAPE" then
                GameManager.window:CloseWindow()
            end
        end
    end
end

return input
