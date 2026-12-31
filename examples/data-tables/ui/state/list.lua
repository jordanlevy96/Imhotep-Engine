-- A page can read the tables too.
return {
    data = {
        things = DataTables.Get("things"),
        paints = DataTables.Get("paints"),
        colors = DataTables.Get("colors"),
    },
    methods = {}
}
