# Minigame filming

## Developer builds only

Filming tools require CMake `-DLCE_DEVELOPER_BUILD=ON` on both client and server.
The default is `OFF`, including Release and Debug configurations unless explicitly
enabled. Ordinary builds do not register `/camera`, handle camera shortcuts or
activate operator metadata. The normal minigame spectator remains available.
Use separate CMake build directories for developer and ordinary binaries.

F6–F10 and F12 have no default game bindings. Developer camera key presses are
consumed before normal bindings, including custom bindings to those keys. F11
remains fullscreen. Shift itself retains its normal sneak/descent action.

The server and every client must use a build with camera-mode support. Camera state
uses new synchronized player metadata; do not mix this build with older clients.

## Dedicated minigames

Use the existing `LCERebornServer` executable in a separate server folder. Start it
once to create `saves/server.properties`, stop it, then set:

```properties
server-name=Trailer Minigames
minigame=battle
port=25570
```

`minigame` accepts `none` (ordinary saved world), `battle`, `tumble`, `glide`, or
`build`. A minigame starts a fresh lobby and uses the loaded map packs and existing
round rules. It does not load the `world` save or autosave the match. Prepared lobby
assets and maps for the selected minigame are required.

Connect the actors and camera client through **Add Server**. In the server console:

```text
camera on CameraPlayer
```

Actors use the normal ready-up and voting controls. The camera does not count as
a participant, ready player or winner, but still uses one network connection slot.
Keep enough slots for the actors and camera client.

## Client-hosted games and ordinary worlds

Host a minigame normally, or open an ordinary world. The host or a moderator can use:

```text
/camera on
/camera on CameraPlayer
/camera off CameraPlayer
```

The command checks host/moderator authority even when gameplay cheats are disabled.
The server console may also enable or disable it. Enable filming in the lobby before
the actors ready up. Enabling it mid-round removes that player from round statistics
and can therefore change the outcome of the current match.

## Camera and interface

### Player following

`/camera follow <player>` uses the target entity as the rendered camera, through
the same entity-camera path used by minigame spectators, with standard third-person
distance and collision handling. The target remains visible. Names containing
spaces are accepted without quotes. `/camera follow off` returns to free flight.

Tracking uses the target's interpolated position and rotation rather than moving
and turning a separate camera each tick. Free-flight smoothing settings do not
apply. Manual flight and mouse look are ignored; the wheel sets later free-flight
speed. Tracking continues while chat or menus are open. Loading a view, teleporting
the operator, toggling camera mode, losing the target, or target death ends tracking.
Only targets already loaded on the client can be selected.

`/camera pov <player>` switches to the player's eye position and copies their
yaw/pitch, forcing first-person view. The target's body is hidden in the operator's
view. This is a world-camera view, not a copy of the target's screen: their HUD,
inventory and first-person hands are not reproduced. Network updates determine
how closely the view matches the target. `/camera pov off` or `/camera follow off`
ends either mode near the target's current position. Switch directly between
`follow` and `pov` to change between third-person and first-person views.

### Flight controls and saved views

### Orbit

Position the camera 2–64 blocks horizontally from the desired centre, with an eye
height difference of at most 64 blocks. Then use:

- `/camera orbit player Alex` — orbit a loaded player, aiming at their eyes.
- `/camera orbit point 100 70 200` — orbit an absolute world-space point.
- `/camera orbit speed 15` — angular speed in degrees per second (default 15).
  Range: -90 to 90; negative reverses direction, zero stops angular movement.
- `/camera orbit off` — return to free flight at the current position.

Radius, height and starting angle come from the current camera position. Names
with spaces are supported after `player`. Point coordinates must be absolute
numbers; relative coordinates are not supported. Manual movement and mouse look
are ignored during orbit; chat/menus pause it. Look smoothing controls aiming.
Player loss/death, operator teleport, loading a view, or a target displacement
over 128 blocks stops orbit. Selecting follow/POV replaces orbit and vice versa.
Orbit uses spectator no-clip and can pass through terrain. Start with a clear shot.

### Free flight

While `/camera on` is active:

- Mouse wheel changes flight speed by 20% per step, within 0.02–2 blocks per tick.
- `/camera speed 0.3` sets flight speed (default 0.3 blocks per tick).
- `/camera smooth 0.2` sets acceleration/braking response, from 0.05 (soft) to
  1 (instant). Default: 0.2. This smooths movement, not mouse rotation.
- `/camera fov 70` sets a fixed camera FOV between 20 and 110 degrees, unaffected
  by sprinting or water. Default: 70.
- `/camera looksmooth 0.12` smooths mouse rotation with a time constant in seconds
  (0–0.5, default 0.12). Larger values give softer, slower response; 0 disables
  smoothing. Mouse sensitivity and invert-look still apply. Pending rotation is
  cleared on chat/menu opening, loss of mouse capture, teleport, and camera toggle.
  This setting affects mouse input only, not controller sticks.
- `/camera save 1` saves position and look direction in slot 1–9 on the server.
- `/camera load 1` returns to that view using a server-authorized teleport.
- `/camera load 1 5` flies to that view in 5 seconds (0.1–60 seconds), with
  eased position and shortest-path yaw interpolation. Chat/menus pause the flight;
  follow, POV, orbit, another view load or a server teleport cancels it. The path
  is a straight no-clip segment and does not avoid terrain. FOV is unchanged.
  This transition packet extension requires matching updated client/server builds.

Keyboard shortcuts (camera mode only, with chat and menus closed):

- Hold `C`, then press `1`–`9` to save a view.
- Hold `X`, then press `1`–`9` to fly to a view over 3 seconds.
- `/camera load <slot>` remains the instant-load alternative; `/camera load <slot> <seconds>`
  specifies another duration.
- These use the existing `SaveHotbar` / `LoadHotbar` bindings; remapped modifier
  keys apply here too. Number keys alone do not load views.
- Shortcuts send the same server-validated commands as chat. Empty slots and
  views from another dimension are rejected by the server.

| Default shortcut | Action |
| --- | --- |
| `C` + `1` | Save position and direction to slot 1 |
| `C` + `2` | Save position and direction to slot 2 |
| `C` + `3` | Save position and direction to slot 3 |
| `C` + `4` | Save position and direction to slot 4 |
| `C` + `5` | Save position and direction to slot 5 |
| `C` + `6` | Save position and direction to slot 6 |
| `C` + `7` | Save position and direction to slot 7 |
| `C` + `8` | Save position and direction to slot 8 |
| `C` + `9` | Save position and direction to slot 9 |
| `X` + `1` | Smooth transition to slot 1 in 3 seconds |
| `X` + `2` | Smooth transition to slot 2 in 3 seconds |
| `X` + `3` | Smooth transition to slot 3 in 3 seconds |
| `X` + `4` | Smooth transition to slot 4 in 3 seconds |
| `X` + `5` | Smooth transition to slot 5 in 3 seconds |
| `X` + `6` | Smooth transition to slot 6 in 3 seconds |
| `X` + `7` | Smooth transition to slot 7 in 3 seconds |
| `X` + `8` | Smooth transition to slot 8 in 3 seconds |
| `X` + `9` | Smooth transition to slot 9 in 3 seconds |
| Mouse wheel up | Increase free-flight speed |
| Mouse wheel down | Decrease free-flight speed |

### Camera mode and parameter shortcuts

Developer builds only: press **F6–F10 or F12**, optionally with **Shift**. These fixed PC shortcuts work
for the keyboard's assigned player with chat and menus closed. Holding a key
does not repeat the action. Results and errors appear in chat.

| Shortcut | Action |
| --- | --- |
| F6 | Toggle `/camera on` / `/camera off`; server host/moderator permissions still apply |
| F7 | Return to free flight; cancel follow, POV, orbit or a view transition |
| F8 | Select the next loaded, living, non-operator player; show their name without changing mode |
| F9 | Follow the selected player in third person |
| F10 | View the selected player in first-person POV |
| F12 | Orbit the selected player from the current camera position |
| Shift + F6 | Decrease FOV by 5 degrees, down to 20 |
| Shift + F7 | Increase FOV by 5 degrees, up to 110 |
| Shift + F8 | Divide free-flight speed by 1.2, down to 0.02 |
| Shift + F9 | Multiply free-flight speed by 1.2, up to 2 |
| Shift + F10 | Cycle movement response: 0.05, 0.2, 0.5, 1; smaller values give more inertia |
| Shift + F12 | Cycle look smoothing: 0, 0.12, 0.25, 0.5 seconds; 0 disables smoothing |

All shortcuts except F6 require camera mode. F9, F10 and F12 select the first available
player if the previously selected target is unavailable. F8 only selects a target;
press F9, F10 or F12 to apply it. Orbit requires a horizontal distance of 2–64 blocks
and a vertical offset within 64 blocks; use F7 and move away before starting an
orbit from POV/follow. Disabling camera mode with F6 restores match participation,
just like `/camera off`. Existing C/X + number shortcuts are unchanged.

Hold the modifier before pressing the number. These controls require camera mode
with chat and menus closed. Opening chat or a menu pauses a transition, so its
3-second duration excludes that pause. FOV is not saved in view slots.

Forward/back follows the look direction, strafe moves sideways, jump rises and
sneak descends. Diagonal input is normalized. Opening chat or a menu stops camera
motion immediately. Camera view bobbing is disabled.

Flight settings are local to the current player instance and reset on respawn or
reconnection. Saved views do not include FOV; they reset on respawn, reconnection,
or the start of another round/subround, and cannot load across dimensions.
An authorized operator can save/load their own views without host permissions.

- Free spectator flight, no player model, name tag or shadow.
- No participant spawn slot, combat, block breaking, item use or forced winner camera.
- Camera status survives respawn and the return to the lobby. At map start the camera
  moves above an actor so it reaches the new arena.
- Gameplay HUD, chat history, tooltips and name tags are hidden. Chat still opens for
  entering commands.
- Original FUI round splashes remain, including Showdown and the actual winner's name.
- `/camera off` restores minigame participation, places the player at a spawn and
  restores minigame abilities/equipment and team assignment. Round statistics start
  fresh; prior elimination and progress are not restored. In an ordinary world it
  returns to Survival. Disconnecting clears camera status.

Record the camera client's window with OBS. The dedicated server itself has no
rendered camera window. This does not add camera paths or replay recording.

## Verification before filming

Build and test with matching server/client versions. Verify a complete match with
two actors and a camera: ready-up, round start, Showdown, winner splash, next round
and lobby return. Repeat on a client-hosted game, and check that the actors cannot
see or interact with the camera. Also test `/camera off`, reconnection and an ordinary
world. Dedicated startup and FUI appearance require runtime testing with game assets.
