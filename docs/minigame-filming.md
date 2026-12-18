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
