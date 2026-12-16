---@meta data

---@class (exact) rom.data
---@field SJSON_DATA_DIR_NAME string # Value: "Hell2Modding-SJSON" The canonical directory name for the SJSON data overlay, scanned at startup so discovered .sjson files are injected into the engine's loading pipeline. Mods place their files in plugins_data/<mod-guid>/<SJSON_DATA_DIR_NAME>/, mirroring Content/Game/, so Animations/, Text/{lang}/ and so on. Filenames must be unique and must not match a vanilla file, otherwise the vanilla file is replaced instead of being added to, so include the author and mod name after the base name, such as HelpText.en.AuthorName-ModName.sjson.

---@param hash_guid integer Hash value.
---@return string # Returns the string corresponding to the provided hash value.
function data.get_string_from_hash_guid(hash_guid) end

---@param str string String value.
---@return number # Returns the hash guid corresponding to the provided string value.
function data.get_hash_guid_from_string(str) end

-- Returns the override list for the given HashGuid. If LoadPackage(hash_guid)
--is called, each HashGuid in this list will be loaded instead.
---@param hash_guid number The HashGuid to look up.
---@return table<number> # A table of HashGuid values that replace the input.
function data.load_package_overrides_get(hash_guid) end

-- Defines an override list for a given HashGuid. When LoadPackage(hash_guid)
--is called, it will instead load each HashGuid listed in the override table.
--
--**Example Usage:**
--```lua
--local gui_hash = rom.data.get_hash_guid_from_string("GUI")
--local some_custom_hash = rom.data.get_hash_guid_from_string("NikkelM-ColouredBiomeMap")
--rom.rom.data.load_package_overrides_set(gui_hash, {gui_hash, some_custom_hash})
--```
---@param hash_guid number The original HashGuid that will be replaced.
---@param hash_guid_table_override table<number> List of HashGuid values that should be used instead.
function data.load_package_overrides_set(hash_guid, hash_guid_table_override) end

-- Registers a custom GPK file for file-redirection at runtime, allowing
--hot-loading of GPK assets that were not present during initial scan.
--
--**Example Usage:**
--```lua
--rom.rom.data.add_granny_file("Melinoe.gpk", "C:/path/to/plugins_data/CG3HBuilder/Melinoe.gpk")
--```
---@param filename string The GPK filename (e.g. "Melinoe.gpk").
---@param full_path string The full filesystem path to the GPK file.
function data.add_granny_file(filename, full_path) end

-- Registers a custom PKG/PKG_MANIFEST file for file-redirection at runtime.
--To register both a 720p and 1080p version of the same package, create a `720p` and `1080p` parent directory
--and place the corresponding `.pkg` and `.pkg_manifest` files inside each.
--If the parent folder is not named `1080p` or `720p`, the file is treated as the 1080p version by default.
--
--**Example Usage:**
--```lua
--rom.rom.data.add_package_file("MyMod.pkg", "C:/path/to/plugins_data/MyMod/Packages/1080p/MyMod.pkg")
--rom.rom.data.add_package_file("MyMod.pkg_manifest", "C:/path/to/plugins_data/MyMod/Packages/1080p/MyMod.pkg_manifest")
--```
---@param filename string The PKG or PKG_MANIFEST filename.
---@param full_path string The full filesystem path to the file.
function data.add_package_file(filename, full_path) end

-- Creates `new_entry` as an independent copy of `stock_entry` that uses the same rig and animations but different textures.
--The `new_entry` created is meant to be used as input to the "GrannyModel" field in places where a "GrannyTexture" override would not suffice.
--
--**Example Usage:**
--```lua
--local success = rom.rom.data.copy_model_with_new_textures("Nemesis_Mesh", "Nemesis_ModdedCopy_Mesh", {
--      ["Nemesis_Rig:Nemesis_MeshShape"] = "GR2/NemesisModded_Color",
--      ["Nemesis_Rig:NemesisSword_MeshShape"] = "GR2/NemesisModdedSword_Color",
--})
--rom.game.SetThingProperty({ Property = "GrannyModel", Value = "Nemesis_ModdedCopy_Mesh", DestinationId = nemesis_id,})
--```
---@param stock_entry string Mesh entry to copy, e.g. "HecateHub_Mesh".
---@param new_entry string Name of the new entry, e.g. "HecateHub_Alt1_Mesh".
---@param textures table Texture asset name to swap for each mesh in the model entry.
---@return boolean # true if `new_entry` now holds a fresh clone of `stock_entry`.
function data.copy_model_with_new_textures(stock_entry, new_entry, textures) end

---@param function function Function called when game data file is read. The function must match signature: (string (file_path_being_read), string (file_content_buffer)) -> returns nothing (nil) or the new file buffer (string)
---@param file_path_being_read string optional. Use only if you want your lua function to be called for a given file_path.
function data.on_sjson_read_as_string(function, file_path_being_read) end

function data.reload_game_data() end

-- Registers a .sjson file so the engine discovers and loads it as if it were in the game's `Content/Game/` directory.
--The engine-relative path is inferred automatically: files inside `plugins_data/<mod>/<SJSON_DATA_DIR_NAME>/` map to `Content/Game/`.
--For example, `plugins_data/<mod-guid>/<SJSON_DATA_DIR_NAME>/Animations/Foo.sjson` is loaded as `Content/Game/Animations/Foo.sjson`.
--A file whose path matches a vanilla one replaces it, so those are rejected.
--Give every file a unique name by adding the author and mod name after the base name, such as `Foo.AuthorName-ModName.sjson`.
--At startup, Hell2Modding automatically scans every mod's <SJSON_DATA_DIR_NAME> directory and registers any .sjson files found.
--Use this function to dynamically register files created during the current session (e.g. a first-time install placing a file into plugins_data).
---@param absolute_path string The absolute filesystem path to a .sjson file inside a <SJSON_DATA_DIR_NAME> directory.
---@return boolean # true if registered successfully, false if the file is a duplicate, would replace a vanilla file, is not a .sjson, or the path does not contain <SJSON_DATA_DIR_NAME>.
function data.register_sjson_file(absolute_path) end

-- Scans the directory recursively and registers all .sjson files found. Each file's engine path is derived from its position in the directory tree.
--This is the same scan that Hell2Modding performs automatically at startup for `plugins_data/*/<SJSON_DATA_DIR_NAME>/`.
---@param absolute_base_path string Absolute path to a directory whose structure mirrors `Content/Game/` (e.g. containing `Animations/`, `Text/en/`, etc.)
function data.register_content_directory(absolute_base_path) end

-- Registers a file redirect so the engine loads it from an external location instead of Content/.
--Unlike register_content_file (SJSON-only), this works for any file type that the engine loads via fsAppendPathComponent (maps, etc.).
--No directory convention is enforced - the caller provides both paths.
---@param content_relative_path string The path relative to Content/, e.g. "Maps/D_Hub.map_text" or "Maps/bin/D_Hub.thing_bin"
---@param absolute_path string The absolute filesystem path to the actual file
---@return boolean # true if registered, false if duplicate
function data.register_file_redirect(content_relative_path, absolute_path) end

-- Registers a file for engine injection and redirect. Routes to the appropriate internal registry.
--Supported extensions: .map_text, .thing_bin, .bik, .bik_atlas, .fsb, .txt.
--SJSON files should use `register_sjson_file` instead.
---@param filename string The filename (e.g. "D_Boss01.map_text", "HadesBattleIdle.bik", "Zagreus.fsb")
---@param absolute_path string The absolute filesystem path to the file
---@return boolean # true if registered, false if already registered or unsupported extension
function data.register_plugin_file(filename, absolute_path) end

-- Toggles visibility of a model entry.  Takes effect immediately.
--
--**Example Usage:**
--```lua
--rom.rom.data.draw_set_visible("HecateBattle_Mesh", false)
--```
---@param entry_name string Model entry name (e.g. "HecateBattle_Mesh").
---@param visible boolean true to show, false to hide.
function data.draw_set_visible(entry_name, visible) end

-- Logs vertex-pool and index-pool capacity and cursor usage.
--Diagnostic only: useful when tuning the pool size config
--against a mod load-out.
---@return number # number of per-shader vertex buffers dumped.
function data.draw_dump_pool_stats() end

-- Resolves the entry's mesh textures up-front.  Useful for
--entries that aren't in the active scene (loaded-but-not-drawn
--variants) so their first drawn frame doesn't render white.
---@param entry_name string
---@return integer # number of textures populated.
function data.draw_populate_entry_textures(entry_name) end

-- Finer-grained than draw_set_visible: toggles a single named
--mesh inside an entry instead of the whole entry.
---@param entry_name string Model entry (e.g. "HecateHub_Mesh").
---@param mesh_name string Mesh name inside that entry (e.g. "TorusHubMesh").
---@param visible boolean true to show, false to hide.
---@return boolean # true on success.
function data.draw_set_mesh_visible(entry_name, mesh_name, visible) end

-- Redirects draw calls for `stock_entry` to `variant_entry`.
--Use draw_populate_entry_textures on the variant first (ideally
--from a safe window like the first ImGui frame): this call is a
--cheap map write and is not safe to call GetTexture from.
--
--**Example Usage:**
--```lua
--rom.data.draw_populate_entry_textures("HecateHub_Variant_Mesh")
--rom.rom.data.draw_swap_to_variant("HecateHub_Mesh", "HecateHub_Variant_Mesh")
---- later:
--rom.data.draw_restore_stock("HecateHub_Mesh")
--```
---@param stock_entry string Stock entry name (e.g. "HecateHub_Mesh").
---@param variant_entry string Variant entry name loaded in mModelData.
---@return boolean # true on success.
function data.draw_swap_to_variant(stock_entry, variant_entry) end

-- Clears any active hash remap for the given stock entry.
---@param stock_entry string Stock entry name to revert to.
---@return boolean # true on success.
function data.draw_restore_stock(stock_entry) end


