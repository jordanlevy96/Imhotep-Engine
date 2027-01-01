-- Keys of the grid demo. GridDemo.lua reads the ones that are held down, and the mouse.
local input = { _contract = { role = "input" } }

local PRESSES = {
    ["1"] = function() GridDemo.builder:pick("belt") end,
    ["2"] = function() GridDemo.builder:pick("miner") end,
    ["3"] = function() GridDemo.builder:pick("chest") end,
    ["4"] = function() GridDemo.builder:pick("arm") end,
    ["5"] = function() GridDemo.builder:pick("mixer") end,
    Q = function() GridDemo.builder:pick(nil) end,
    R = function() GridDemo.builder:rotate() end,
    E = function() GridDemo:emptyChests() end,
    F5 = function() GridDemo:save() end,
    F9 = function() GridDemo:load() end,
    P = function() GameManager:TogglePause() end,
    ESCAPE = function() GameManager.window:CloseWindow() end,
}

function input:handleInput()
    while #EventQueue > 0 do
        local event = table.remove(EventQueue, 1)
        local press = event.type == InputTypes.KEY and PRESSES[event.input]
        if press then
            press()
        elseif event.type == InputTypes.CLICK then
            GridDemo:click(event.input, event.input.z)
        end
    end
end

return input
