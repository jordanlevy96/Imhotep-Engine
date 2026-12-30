-- The machines of the grid demo. docs/architecture/GRID_SIMULATION.md has all fields.
return {
    items = { "red", "blue" },
    pieces = {
        -- speed: items a second when full. Sizes are in tiles.
        { name = "belt", kind = "belt", speed = 4 },
        { name = "miner", kind = "miner", size = { 2, 2 }, seconds = 0.6, outlet = { 0, -1 } },
        { name = "chest", kind = "chest", capacity = 30 },
    },
}
