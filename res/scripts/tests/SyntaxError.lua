-- Fixture for the scene check: the missing "then" below is deliberate.
SyntaxError = {}

function SyntaxError:process(delta)
    if delta > 0
        self.moving = true
    end
end

return SyntaxError
