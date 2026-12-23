# starsky-mp

[Ελληνικά](README.el.md)

Work in progress online multiplayer mod for the 2003 PC game Starsky & Hutch. A small plugin loads into the game and talks to a relay server, up to 8 players in a room.

**Where it is now:** the network side works. The mod loads, connects, and sends and receives cars, tested with simulated cars. It does not read or spawn cars inside the real game yet, so you will not see other players on the road. What helps most right now is people who own the game checking that the mod loads and connects.

<p align="center">
  <img src="screenshots/e2e.webp" width="560" alt="Eight simulated players connected to one relay, every one sees the other seven">
</p>

## Try it with the game

You need your own copy of the PC game. No game files are included here.

1. Download [starsky-mp-setup.exe](https://github.com/orestislef/starsky-mp/releases/latest/download/starsky-mp-setup.exe) and run it. It opens in Greek, press "English" to switch. It is not signed, so Windows may warn about it: "More info", then "Run anyway".
2. Press "Install". It finds the game by itself, or you point it to `StarskyPC.exe`. It asks for admin only if the game folder needs it.
3. Start the game from the setup or its own shortcut (not `StarskyPC.exe` directly), wait a minute, close it.
4. Open `starsky_mp.log` in the game folder.

The setup holds the mod and [Ultimate ASI Loader](https://github.com/ThirteenAG/Ultimate-ASI-Loader), and changes no game files. Run it again to remove the mod. It also sends the server a small log: Windows version, where the game is (without your user name), which build it is, any error, and whether the game started and the mod loaded. A `starsky_mp.ini` with `sendlog=0` next to the setup turns that off.

### By hand

1. Download `starsky-mp.zip` from [Releases](https://github.com/orestislef/starsky-mp/releases/latest) and unzip it.
2. Download `dinput8-Win32.zip` from [Ultimate ASI Loader](https://github.com/ThirteenAG/Ultimate-ASI-Loader/releases/tag/Win32-latest). It has to be the Win32 one, the game is 32-bit.
3. Put `dinput8.dll` and `starsky_mp.asi` in the game folder, next to `StarskyPC.exe`.
4. Start the game, wait half a minute, close it.
5. Open `starsky_mp.log` in the same folder.

### What the log says

There is nothing to type in, the server is already set in the download. A good log looks like this:

```
starsky_mp loaded into StarskyPC.exe
exe build: timestamp ... image size ... base ...
session: server ... room 'default' name 'player' game 'starsky'
session: connected as player 0
```

If two people have the game open at the same time, each log also says the other one joined.

Once connected, the mod sends this log to the server by itself, so there is nothing to send. It holds what you see in the file: times, the player names and room, the name of the game's exe and which build it is. To turn that off, set `sendlog=0` in `starsky_mp.ini`.

If it did not connect, please [open an issue](https://github.com/orestislef/starsky-mp/issues) with the log.

### If something is off

- **No log file.** The loader did not start. Rename `dinput8.dll` to `dsound.dll` or `winmm.dll` and try again. If the game is under `Program Files`, also look in `%LOCALAPPDATA%\VirtualStore`, Windows may have put the log there.
- **Log says loaded but never connected.** A firewall is blocking UDP port 27015 out, or the server is down.
- **Rejected, reason 3.** Your download is old, get the latest one.
- **To remove it,** run the setup again and press "Remove the mod", or delete the two files if you put them there by hand.

To change your name or room, put `starsky_mp.ini` from the zip next to the `.asi` and edit it. Players only see others in the same room.

## Build it yourself

Needs Windows, Visual Studio 2022 with the C++ tools, and Go 1.24 or newer.

```bat
build.bat
```

This makes `build\mod\starsky_mp.asi`, `build\mod\starsky-mp-setup.exe`, a test host, and the relay server. The first build downloads the ASI loader that goes into the setup. The first build also creates `join.key`, a random key that goes into the mod. The relay only lets in mods built with the same key. It keeps strangers out, it is not real security, anyone with the `.asi` can dig it out.

To point the mod at your own server, put its address in a file named `relay.host` before building. Without it the mod connects to `127.0.0.1`.

## Test without the game

```powershell
pwsh tools\e2e.ps1 -Players 8
```

Starts a relay and 8 test hosts. Each one loads the real mod with a fake car driving in circles, and passes when it sees all the others moving. Add `-Server host:port` to test a relay that is already running.

The relay has its own tests:

```bash
cd server
go test ./...
```

## The test build

`starsky-mp-probe-setup.exe` in the [dev release](https://github.com/orestislef/starsky-mp/releases/tag/dev) is for people who help find the cars in the game's memory. It reads the memory of the game, never writes to it, and sends addresses and small dumps of the objects that move like cars to the server. It also downloads and runs the newest test build each time the game starts. Only builds signed with the project's key are accepted. Run the setup again and press "Remove the mod" to stop all of it.

To build it with your own key, run `tools\publish_dev.ps1 -NewKey` first.

## Run a relay

It is one small Go program in a container, about 1 MB of memory.

```bash
cp deploy/server.env.example deploy/server.env   # fill in your server
bash deploy/deploy.sh
```

Open UDP port 27015 on the server. The logs players send land in `/opt/starsky-mp/logs`, the newest 200 are kept. To read the last ones:

```bash
bash deploy/deploy.sh logs
```

To remove everything again, logs too:

```bash
bash deploy/deploy.sh remove
```

<p align="center">
  <img src="screenshots/relay.webp" width="700" alt="Relay log with eight players joining and leaving a room">
</p>

## How it works

- `mod/` is the plugin, C++17. It sends the car 20 times a second and draws the others 100 ms in the past, so movement stays smooth between packets.
- `installer/` is the setup, one exe with the mod and the loader inside.
- `server/` is the relay. It passes cars between the players of a room and knows nothing about the game.
- `mod/src/game.h` is the only door between the network code and the game. `game_sim.cpp` is the fake car, `game_starsky.cpp` is the real game and still empty.

## What is missing

- Find the player's car in memory: position, rotation, speed
- Find how the game spawns a car
- Move the spawned car from network data
- Hook the game's frame loop

If you know your way around a disassembler, `mod/src/starsky_addrs.h` is the place to start.

## Credits

The first known addresses come from [SimoMett/Starsky-and-Hutch-addons](https://github.com/SimoMett/Starsky-and-Hutch-addons). The setup includes [Ultimate ASI Loader](https://github.com/ThirteenAG/Ultimate-ASI-Loader) by ThirteenAG, MIT license.

This is a fan project. It is not affiliated with the makers or owners of Starsky & Hutch.

## License

[MIT](LICENSE)
