-- Fixture for play runs (imhotep --play): moves its object by a random step each tick and logs once a
-- second. The scene can set failAtTick (an error on that tick and every later one) or closeAtTick.
PlayTestMover = { ticks = 0 }

function PlayTestMover:ready()
    -- pairs() order must be the same on every run, or seeded runs can't repeat.
    local names = {}
    for name in pairs({ alpha = 1, beta = 2, gamma = 3, delta = 4, epsilon = 5, zeta = 6 }) do
        names[#names + 1] = name
    end
    log_info("ready, pairs() order: " .. table.concat(names, " "))
end

function PlayTestMover:process(delta)
    self.ticks = self.ticks + 1
    local transform = GetTransform(self.__entityId)
    transform.Pos.x = transform.Pos.x + math.random() * 0.1
    if self.ticks % 60 == 0 then
        log_info(string.format("x = %.3f", transform.Pos.x))
    end
    if self.failAtTick and self.ticks >= tonumber(self.failAtTick) then
        local target = nil
        transform.Pos.y = target.y
    end
    if self.closeAtTick and self.ticks >= tonumber(self.closeAtTick) then
        GameManager.window:CloseWindow()
    end
end

return PlayTestMover
