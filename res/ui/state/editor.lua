-- Editor UI state
-- Restructured to match standard LuaUIState format (data + methods)

-- The menu bar. To add an item, add a line. Each item has a unique id, a label, and any of:
--   action, arg  method to call, and its argument
--   view, tab    view to switch to, and sidebar tab to show in it
--   key          shortcut to show, with Ctrl or Cmd (the key itself is handled in Editor::HandleEditorInput)
--   plainKey     the same for a key that works alone
--   needs        {group, field} under data that must be true, or the item is off
local menus = {
    { id = "file", label = "File", items = {
        { id = "new", label = "New scene", action = "newScene", view = "scene", tab = "scene" },
        { id = "open", label = "Open scene path", action = "openScene", key = "O", view = "scene", tab = "scene" },
        { id = "save", label = "Save", action = "save", key = "S" },
        { id = "saveAs", label = "Save as scene path", action = "saveSceneAs", view = "scene", tab = "scene" },
        { id = "quit", label = "Quit", action = "requestQuit", key = "Q" },
    } },
    { id = "edit", label = "Edit", items = {
        { id = "undo", label = "Undo", action = "undo", key = "Z", needs = { "edit", "canUndo" } },
        { id = "redo", label = "Redo", action = "redo", key = "Y", needs = { "edit", "canRedo" } },
        { id = "rename", label = "Rename object", action = "editObjectName", plainKey = "F2", view = "scene", needs = { "scene", "objectSelected" } },
        { id = "delete", label = "Delete object", action = "deleteObject", plainKey = "Del", view = "scene", needs = { "scene", "objectSelected" } },
    } },
    { id = "view", label = "View", items = {
        { id = "viewScene", label = "Scene", view = "scene" },
        { id = "viewUI", label = "UI pages", view = "ui" },
        { id = "viewTables", label = "Data tables", view = "tables" },
        { id = "lookAt", label = "Look at selected", action = "lookAtSelected", plainKey = "F", view = "scene", needs = { "scene", "objectSelected" } },
        { id = "resetView", label = "Reset view", action = "resetView", plainKey = "Home", view = "scene" },
        { id = "perspective", label = "Perspective on/off", action = "togglePerspective", view = "scene" },
        { id = "fontUp", label = "Larger text", action = "increaseFont" },
        { id = "fontDown", label = "Smaller text", action = "decreaseFont" },
    } },
    { id = "tools", label = "Tools", items = {
        { id = "play", label = "Play here", action = "playInView", key = "P", view = "scene" },
        { id = "pause", label = "Pause or go on", action = "pausePlay", key = "Shift+P", needs = { "play", "inView" } },
        { id = "tick", label = "Step one tick", action = "tickPlay", key = "Alt+P", needs = { "play", "inView" } },
        { id = "playInWindow", label = "Play in its own window", action = "playInWindow" },
        { id = "stop", label = "Stop", action = "stopPlay", needs = { "play", "running" } },
        { id = "gameConfig", label = "Game configuration", view = "scene", tab = "game" },
        { id = "modules", label = "Lua modules", view = "scene", tab = "modules" },
        { id = "gameCamera", label = "Put game camera here", action = "setGameCamera", view = "scene" },
        { id = "noGameCamera", label = "Remove game camera", action = "removeGameCamera", view = "scene", needs = { "scene", "hasCamera" } },
        { id = "light", label = "Light", action = "showInspectorTab", arg = "light", view = "scene" },
        { id = "effects", label = "Screen effects", action = "showInspectorTab", arg = "effects", view = "scene" },
        { id = "code", label = "Effect code", action = "showCode", view = "scene" },
    } },
}

return {
    -- Data section: reactive values that drive the UI template
    data = {
        activeView = "scene",
        fontSize = 18,
        viewMoved = false,     -- the scene view looks from another place than when the scene opened
        focusedField = "",
        cursorPos = 0,

        menus = menus,
        openMenu = "",         -- id of the open menu, or ""
        commandKey = "Ctrl",   -- set to "Cmd" on macOS by Editor::LoadEditorUI
        quitDialog = false,    -- asking what to do with unsaved changes before quitting

        layout = {
            maxPanelWidth = 600,   -- set from the window's width, so side panels leave room for the scene
            leftWidth = 240,
            inspectorWidth = 320,
            maxCodeHeight = 600,   -- set from the window's height, as maxPanelWidth
            codeHeight = 380
        },

        resizing = {
            active = false,
            target = "",
            startX = 0,
            startY = 0,
            startLeftWidth = 240,
            startInspectorWidth = 320,
            startCodeHeight = 380
        },

        play = {
            gamePath = "",         -- folder of the open scene's game, or "" for one in the engine's res/
            configPath = "games/vaporqube/conf/settings.yaml",
            selectedConfig = "",
            running = false,
            inView = false,        -- the game runs in the scene view
            paused = false,
            note = "",             -- over the game in the view
            problem = "",          -- an error in it, or why it ended
            status = "Play runs the scene as it is here, with the configuration above."
        },
        -- What Undo and Redo in the menu would do something to: the scene, or the code of a UI page.
        edit = {
            canUndo = false,
            canRedo = false
        },
        scene = {
            name = "Scene",
            canUndo = false,
            canRedo = false,
            objectSelected = false,
            hasCamera = false,    -- the scene file says where the game starts to look from
            objectName = "",
            script = "",
            shader = "",
            placedByScript = false, -- moving the selected object changes nothing in the scene view
            shaderProblem = "",   -- why the selected object draws nothing
            model = "",
            picture = "",
            luaShader = "",
            luaModel = "",
            assignmentMode = "mesh",
            sidebarTab = "scene",
            modulePage = 0,
            modulePath = "",
            modules = {},
            visibleModules = {},
            uiCapability = false,
            inputCapability = false,
            strict = false,
            path = "../res/scenes/EditorTest.yaml",
            currentPath = "",
            dirty = false,
            error = ""
        },
        inspectorTab = "object",   -- or "light" or "effects"
        -- The scene's screen effects, filled by Editor::UpdateEffects. Places count from 0.
        effects = {
            list = {},         -- index, name, on, and wrong if it can't be drawn as asked
            adding = "",       -- which choices are open: "effect", "preset" or none
            choices = {},      -- id, label, hint
            selected = 0,
            upTo = -1          -- how many of them the scene view draws, or -1 for all
        },
        -- The code under the view, filled by CodePanel: the selected effect's, or that of a UI page.
        code = {
            open = false,      -- the user wants to see the selected effect's code
            shown = false,     -- there is code on the page
            tabs = {},         -- path, label, on, unsaved, wrong: the files that belong together
            file = "",
            html = "",         -- the rows that show
            fontSize = 13,
            barHeight = 36,    -- of the buttons above the code, in pixels
            areaHeight = 260,  -- of the code itself; the notes get the rest
            line = 1,          -- where the cursor is
            hasNotes = false,  -- there are any for this kind of file
            notes = {},        -- word, meaning: what is on that line
            mistakes = {},     -- line (0 if unknown), text
            unsaved = false,   -- one of the tabs has unsaved changes
            changed = false,   -- the one that shows has
            saveNote = "",     -- what saving changes
            outside = false,   -- another program saved the file while there are unsaved changes here
            message = "",      -- about saving or opening the file
            allUnsaved = ""    -- every file with unsaved changes, for the quit dialog
        },
        -- Settings of the selected object's script, the scene's light or the selected effect, filled by Editor::UpdateControls.
        controls = {
            all = {},
            groups = {},
            group = "",        -- the group that shows
            visible = {},      -- its settings from first + 1 on (the mouse wheel moves it)
            first = 0,
            editing = "",      -- key of the setting being typed
            text = "",         -- what is typed so far
            error = ""
        },
        -- Files that the Picture tab offers, filled by Editor::UpdatePictureChoices.
        pictures = { files = {}, more = 0 },
        entities = {},
        visibleEntities = {},  -- entities from firstEntity + 1 on (the mouse wheel moves it)
        firstEntity = 0,
        selectedEntityId = nil,
        selectedEntityName = "",
        objectName = "",       -- the selected object's new name while it is typed
        inspector = {
            posX = "0",
            posY = "0",
            posZ = "0",
            rotX = "0",
            rotY = "0",
            rotZ = "0",
            scaleX = "1",
            scaleY = "1",
            scaleZ = "1"
        },
        -- Display values with cursor inserted (for focused field only)
        inspectorDisplay = "",

        -- Hover state (using @mouseenter/@mouseleave)
        hovered = {
            entityId = nil,        -- ID of hovered entity in scene tree
            menuItem = "",         -- which menu item is hovered
            inspectorField = ""    -- path of hovered inspector field
        },

        -- The UI view: a game's pages, filled by Editor::ShowUIPage.
        ui = {
            pages = {},        -- name, path
            folder = "",
            page = "",         -- path of the open one
            screens = {},      -- index, name, shown
            behind = "scene",  -- or "nothing"
            sceneOpen = false, -- the scene that the game starts with is open
            sharpDisplay = false, -- a Retina display, where normalSize matters
            normalSize = false,   -- the game sets the size of its page for such a display
            newName = "",
            error = "",
            tab = "values",       -- of the right panel, or "element"
            element = {           -- The one selected in the picture, filled by Editor::ShowElement
                shown = false,
                path = {},        -- index, name: what it is inside of, from the outside in, and itself
                htmlLine = 0,
                cssLine = 0,      -- of its own rule, or 0 without one
                cssInHtml = false,
                rule = "",        -- the selector of that rule
                users = "",       -- what else that rule is for
                onlyThis = false, -- changes go to this element alone
                note = ""
            },
            tag = { shown = false, x = 0, y = 0, text = "" } -- next to what the mouse is on
        },

        -- The tables view: a game's data tables, filled by Editor::ShowTables.
        tables = {
            one = "definition",   -- what the page calls a row, here only
            many = "definitions",
            list = {},            -- name, count, on, wrong
            folder = "",          -- in the game's folder
            name = "",            -- of the open one
            count = 0,            -- its rows
            columns = {},         -- label, width, on: those that fit, after the name
            rows = {},            -- on, height, cells: at, text, image, color, look, width, on
            width = 100,          -- of what fits, as the other sizes in pixels
            rowHeight = 30,
            headHeight = 30,
            thumbnail = 22,
            above = 0,            -- how many rows and columns there are outside of what shows
            below = 0,
            before = 0,
            after = 0,
            row = "",             -- names of what is selected
            column = "",
            mistakes = {},        -- index, where, text: in all tables
            moreMistakes = 0,
            pictures = {},        -- file, image, on: to choose from, for the setting with pictureKey
            pictureKey = "",
            morePictures = 0,
            error = "",
            unsaved = false,
            codeOpen = false,     -- the user wants to see the file
            newTable = "",
            adding = false,       -- asking for a new column
            newColumn = "",
            newType = "text",
            newOptions = "",
            newTarget = "",
            types = {
                { id = "text", label = "Text" }, { id = "number", label = "Number" }, { id = "boolean", label = "Yes or no" },
                { id = "choice", label = "Choice" }, { id = "color", label = "Color" }, { id = "picture", label = "Picture" },
                { id = "reference", label = "Link to a row" }, { id = "references", label = "Links to rows" },
                { id = "amounts", label = "Amounts of rows" }, { id = "pair", label = "Two numbers" }
            }
        }
    },

    -- Methods section: event handlers called from UI interactions
    -- Note: C++ code may add additional handlers (e.g., selectEntity) at runtime
    methods = {
        -- Panel width as drawn: what the user dragged it to, unless the window is too narrow for that.
        panelWidth = function(self, width)
            return math.min(width, self.data.layout.maxPanelWidth)
        end,

        refreshEntityList = function(self)
            local data = self.data
            data.firstEntity = math.max(0, math.min(data.firstEntity, #data.entities - 1))
            data.visibleEntities = {}
            for i = data.firstEntity + 1, #data.entities do
                table.insert(data.visibleEntities, data.entities[i])
            end
        end,
        scrollEntities = function(self, rows)
            self.data.firstEntity = self.data.firstEntity + rows
            self.methods.refreshEntityList(self)
        end,

        refreshModulePage = function(self)
            local scene = self.data.scene
            local lastPage = math.max(0, math.ceil(#scene.modules / 5) - 1)
            scene.modulePage = math.max(0, math.min(lastPage, scene.modulePage))
            scene.visibleModules = {}
            for i = scene.modulePage * 5 + 1, math.min(#scene.modules, (scene.modulePage + 1) * 5) do
                table.insert(scene.visibleModules, scene.modules[i])
            end
        end,
        setSceneSidebarTab = function(self, tab)
            if tab ~= "scene" and tab ~= "game" and tab ~= "modules" then return end
            self.methods.focusInput(self, "")
            self.data.scene.sidebarTab = tab
            self.methods.refreshModulePage(self)
        end,
        nextModulePage = function(self)
            local lastPage = math.max(0, math.ceil(#self.data.scene.modules / 5) - 1)
            self.data.scene.modulePage = math.min(lastPage, self.data.scene.modulePage + 1)
            self.methods.refreshModulePage(self)
        end,
        previousModulePage = function(self)
            self.data.scene.modulePage = math.max(0, self.data.scene.modulePage - 1)
            self.methods.refreshModulePage(self)
        end,
        setAssignmentMode = function(self, mode)
            self.methods.focusInput(self, "")
            self.data.scene.assignmentMode = mode
        end,

        showInspectorTab = function(self, tab)
            self.methods.focusInput(self, "")
            self.data.inspectorTab = tab
            self.methods.refreshInspector(self)
        end,

        showCode = function(self)
            self.data.code.open = true
            self.methods.showInspectorTab(self, "effects")
        end,

        -- Something else is selected: show its settings if it has any.
        startControls = function(self)
            local scene = self.data.scene
            if self.data.inspectorTab ~= "object" then
                -- Light and effects have nothing but settings.
            elseif #self.data.controls.all > 0 or self.data.controls.error ~= "" then
                scene.assignmentMode = "settings"
            elseif scene.assignmentMode == "settings" then
                scene.assignmentMode = "mesh"
            end
            self.data.controls.group = ""
        end,
        refreshControls = function(self)
            local controls = self.data.controls
            local known = {}
            controls.groups = {}
            for _, control in ipairs(controls.all) do
                if not known[control.group] then
                    known[control.group] = true
                    table.insert(controls.groups, control.group)
                end
            end
            if not known[controls.group] then
                controls.group = controls.groups[1] or ""
                controls.first = 0
            end
            local shown = {}
            for _, control in ipairs(controls.all) do
                if control.group == controls.group then table.insert(shown, control) end
            end
            controls.first = math.max(0, math.min(controls.first, #shown - 1))
            controls.visible = {}
            for i = controls.first + 1, #shown do table.insert(controls.visible, shown[i]) end
        end,
        showControlGroup = function(self, group)
            self.methods.focusInput(self, "")
            self.data.controls.group = group
            self.data.controls.first = 0
            self.methods.refreshControls(self)
        end,
        scrollControls = function(self, rows)
            self.data.controls.first = self.data.controls.first + rows
            self.methods.refreshControls(self)
        end,

        toggleNewColumn = function(self)
            self.methods.focusInput(self, "")
            self.data.tables.adding = not self.data.tables.adding
        end,
        setColumnType = function(self, kind)
            self.methods.focusInput(self, "")
            self.data.tables.newType = kind
        end,
        setColumnTarget = function(self, name)
            self.data.tables.newTarget = name
        end,

        setActiveView = function(self, viewName)
            self.data.activeView = viewName
        end,

        toggleMenu = function(self, menuId)
            self.data.openMenu = self.data.openMenu ~= menuId and menuId or ""
        end,

        closeMenu = function(self)
            self.data.openMenu = ""
        end,

        runMenuItem = function(self, itemId)
            for _, menu in ipairs(self.data.menus) do
                for _, item in ipairs(menu.items) do
                    if item.id == itemId then
                        if item.needs and not self.data[item.needs[1]][item.needs[2]] then return end
                        self.data.openMenu = ""
                        if item.view then self.methods.setActiveView(self, item.view) end
                        if item.tab then self.methods.setSceneSidebarTab(self, item.tab) end
                        if item.action then self.methods[item.action](self, item.arg) end
                        return
                    end
                end
            end
        end,

        noop = function(self)
            -- Intentionally empty (used to consume clicks on splitters/overlays)
        end,

        increaseFont = function(self)
            self.data.fontSize = math.min(self.data.fontSize + 1, 24)
        end,

        decreaseFont = function(self)
            self.data.fontSize = math.max(self.data.fontSize - 1, 10)
        end,

        beginResizeLeft = function(self, event)
            self.data.resizing.active = true
            self.data.resizing.target = "left"
            self.data.resizing.startX = event.x
            self.data.resizing.startLeftWidth = self.methods.panelWidth(self, self.data.layout.leftWidth)
        end,

        beginResizeInspector = function(self, event)
            self.data.resizing.active = true
            self.data.resizing.target = "inspector"
            self.data.resizing.startX = event.x
            self.data.resizing.startInspectorWidth = self.methods.panelWidth(self, self.data.layout.inspectorWidth)
        end,

        beginResizeCode = function(self, event)
            self.data.resizing.active = true
            self.data.resizing.target = "code"
            self.data.resizing.startY = event.y
            self.data.resizing.startCodeHeight = math.min(self.data.layout.codeHeight, self.data.layout.maxCodeHeight)
        end,

        onMouseMove = function(self, event)
            if not self.data.resizing.active then
                return
            end

            local dx = event.x - self.data.resizing.startX

            if self.data.resizing.target == "left" then
                local newWidth = self.data.resizing.startLeftWidth + dx
                self.data.layout.leftWidth = self.methods.panelWidth(self, math.max(160, math.min(newWidth, 500)))
            elseif self.data.resizing.target == "inspector" then
                local newWidth = self.data.resizing.startInspectorWidth - dx
                self.data.layout.inspectorWidth = self.methods.panelWidth(self, math.max(200, math.min(newWidth, 600)))
            elseif self.data.resizing.target == "code" then
                local newHeight = self.data.resizing.startCodeHeight + self.data.resizing.startY - event.y
                self.data.layout.codeHeight = math.max(180, math.min(newHeight, self.data.layout.maxCodeHeight))
            end
        end,

        endResize = function(self)
            self.data.resizing.active = false
            self.data.resizing.target = ""
        end,

        -- Hover handlers (dogfooding @mouseenter/@mouseleave)
        onEntityHover = function(self, entityId)
            self.data.hovered.entityId = entityId
        end,

        onEntityLeave = function(self)
            self.data.hovered.entityId = nil
        end,

        onMenuHover = function(self, menuName)
            self.data.hovered.menuItem = menuName
            -- With a menu open, moving along the bar opens the next one.
            if self.data.openMenu ~= "" then
                for _, menu in ipairs(self.data.menus) do
                    if menu.id == menuName then self.data.openMenu = menuName end
                end
            end
        end,

        onMenuLeave = function(self)
            self.data.hovered.menuItem = ""
        end,

        onFieldHover = function(self, fieldPath)
            self.data.hovered.inspectorField = fieldPath
        end,

        onFieldLeave = function(self)
            self.data.hovered.inspectorField = ""
        end,

        -- Reserved for inspector hooks (implemented in C++ for now)
    }
}
