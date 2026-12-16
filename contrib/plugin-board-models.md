# Per-player board models

A client plugin can use `reskate.board.model(player, style)` with the
`board.model` permission. The choice affects this client's rendering. It
leaves the shared skateboard, equipment, physics, and outgoing pose alone.

Pass `"local"` for your own board, even offline. A player table or its
`id` string also works in a session and requires `session.read`. The player
must still be present. The host maps your own session ID to the local board.

| Field | Default | Meaning |
| --- | --- | --- |
| `path` | omitted | Package-relative path to a static `.rsvm` model. Omit to change only the native parts. |
| `deck` | false with a path, true otherwise | Show the native deck alongside the model. |
| `trucks` | true | Show both native trucks and their baseplates. |
| `wheels` | true | Show all four native wheels independently of the trucks. |

Pass `nil` to release the entire selection for that player. A style replaces
the previous style, including its visibility flags. One plugin can control a
given player at a time. Releasing another plugin's choice has no effect.
Leaving the session clears remote choices. The local choice follows the
local board across map changes. Unloading the plugin clears all its choices.

## Loading a deck

The first request starts a background read. A return of `false, "loading"`
means to try again on a later tick. A selection takes effect only on success.
A failed load leaves the previous selection in place. A completed read cannot
apply an old choice by itself. Drop pending requests for players who leave.

```lua
local pending = {path = "models/deck.rsvm", wheels = false}
reskate.on("tick", function()
    if not pending then return end
    local ok, why = reskate.board.model("local", pending)
    if ok then
        pending = nil
    elseif why ~= "loading" then
        pending = nil
        reskate.log(why)
    end
end)
```

The host checks permissions, arguments and file paths. Invalid calls can
raise a Luau error. Model data and ownership failures return `false, reason`.
To hide trucks on one player and later restore that board, use
`reskate.board.model(player, {trucks = false})` and
`reskate.board.model(player, nil)`.

## Asset format and rendering

Use the [RSVM format](../Extension/UI/Overlay/viewmodel_model.h) with
positions baked into deck space, in metres. Centre the origin on the deck
bone, with X across the deck, Y up and Z along the deck. Supply normals and
RGB vertex colours (v3 or v4). Older vertices default to white. The whole
index buffer draws as one rigid, opaque triangle list. The renderer ignores
skin weights, part transforms, alpha, textures and material effects.

Each file can have up to 8 MiB, 80,000 vertices and 120,000 triangles.
Keep every coordinate within two metres of the origin. Clips are rejected.
Files are cached until plugin unload, including failed reads. There are
eight cache entries per plugin and sixteen across plugins. Players using
the same file from the same plugin share its mesh.

The model follows the animated deck and its scale in the world pass. The
renderer needs the scene camera and depth. Native parts remain visible
until the replacement starts drawing and return if it stops. Visibility
operates on rig bones, so a detail skinned to the deck follows the deck
even if it looks like hardware. The additional mesh does not cast game
shadows or appear in the game's own equipment preview.

## Multiplayer

The API does not send messages or load assets from peers. A plugin can
exchange its own short choice IDs using `reskate.net.send` and `message`
with the `net.session` permission. Resolve each ID through a local allowlist
and apply it to the authenticated sender. Never use incoming text as a file
path or let it specify another player. Announce the current choice on join
and change. Release it on reset or timeout. Players with no choice keep the
game's board.

For an in-game check, join with two different models and a third player
without the plugin. Swap models, toggle trucks and wheels independently,
return to the native board and rejoin in a reused slot. Check occlusion,
turns, carrying the board, map loads, unloading the plugin and running
without any world shader plugin.
