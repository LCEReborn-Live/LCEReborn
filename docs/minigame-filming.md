# Minigame filming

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

### Flight controls and saved views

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
- `/camera off` leaves a minigame camera as a normal spectator until the next round;
  in an ordinary world it returns to Survival. Disconnecting clears camera status.

Record the camera client's window with OBS. The dedicated server itself has no
rendered camera window. This does not add camera paths or replay recording.

## Verification before filming

Build and test with matching server/client versions. Verify a complete match with
two actors and a camera: ready-up, round start, Showdown, winner splash, next round
and lobby return. Repeat on a client-hosted game, and check that the actors cannot
see or interact with the camera. Also test `/camera off`, reconnection and an ordinary
world. Dedicated startup and FUI appearance require runtime testing with game assets.
