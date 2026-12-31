-- The machines of the grid demo. docs/architecture/GRID_SIMULATION.md has all fields.
return {
    items = { "red", "blue", "green" },
    recipes = {
        { name = "green", takes = { red = 2, blue = 1 }, gives = { green = 1 }, seconds = 1 },
    },
    pieces = {
        -- speed: items a second when full. Sizes are in tiles.
        { name = "belt", kind = "belt", speed = 6 },
        { name = "miner", kind = "miner", size = { 2, 2 }, seconds = 0.6, outlet = { 0, -1 } },
        { name = "chest", kind = "chest", capacity = 30 },
        { name = "mixer", kind = "maker", size = { 2, 2 }, recipes = { "green" } },
        { name = "arm", kind = "arm", seconds = 0.8 },
    },
}
