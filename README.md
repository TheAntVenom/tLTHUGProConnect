# tLTHUGPro Connect

Play **THUG Pro** and **reTHAWed** online again.

Both mods relied on OpenSpy for online play. This small Windows app starts your game and connects it to a replacement server instead. You don't need to edit any system files or set anything up on your router.

## How to use it

1. Install THUG Pro or reTHAWed as usual.
2. Download `tLTHUGPro.Connect.exe` from the [Releases](../../releases) page. It can go anywhere.
3. Open it and click the game you want to play.
4. **reTHAWed only:** in the online menu, set the server to **OpenSpy**.

Keep the Connect window open while you play. It cleans up after the game closes.

Always start your game through Connect. If you start the game the normal way, it won't reach the server.

### More settings

Hold **Shift** while clicking a game to:

- use a different server address
- pick the game file yourself, including custom builds
- skip the THUG Pro launcher
- use it alongside your own `dinput8.dll`, if that file loads `.asi` plugins

## What the server does

**It hides players' IP addresses from each other.** Games are relayed through the server, so hosts and players only ever see the server's address.

**It makes known attacks on these games much harder.** The games were made in the mid-2000s and trust whatever other players send them. The server looks at game traffic on its way through and stops custom parks, skaters and messages that are known to be dangerous, or that look malformed, before they reach you.

We keep the details vague on purpose, because anyone playing without this protection is still at risk.

## What it can't do

- **It can't promise complete safety.** We've fixed the problems we know about, but these are old games and there may be others.
- **It only protects games played through this server.** Games on other servers or networks aren't covered.
- **It can't check files on your own PC.** Only open parks, skaters and mods from people you trust.
- **It can't stop cheating.** THUG Pro's "Allow Script Mods" option lets players with modified scripts join your game. Their mods aren't sent to you, and the server's checks work the same either way, but leave it off if you want a fair game.

## What Connect changes on your PC

- It puts one small file, `dinput8.dll`, in your game folder while you play, and removes it when the game closes. If you use an ASI loader, the file goes in the `scripts` folder instead.
- That file points the game's OpenSpy lookups at the new server. It only affects the game Connect started.
- Your settings are saved in `%APPDATA%\tLTHUGProConnect`.
- A small troubleshooting log is kept at `%TEMP%\thugpro-clan.log`.

It doesn't change your hosts file or the game's own files. It never replaces a `dinput8.dll` from another mod.

To remove it, hold Shift while clicking a game, choose **Remove from PC**, then delete the app and the log file.

## Windows warnings

The app isn't signed, so Windows may say it's from an unknown publisher. Some antivirus programs may also be suspicious of it, because it adds a file to a game's folder. If you'd rather not trust the download, all of the code is here and you can build it yourself.

## Building it

You need the Visual Studio Build Tools with the C++ desktop tools. Run:

```
build.bat
```

The app ends up in `build\tLTHUGPro Connect.exe`.

## Good to know

This is a stopgap, meant to keep people playing until something more permanent comes along. It was built with a lot of help from AI.

It's a fan project, not connected to Activision, Neversoft, OpenSpy, or the THUG Pro and reTHAWed teams. You need your own copy of the games and mods.
