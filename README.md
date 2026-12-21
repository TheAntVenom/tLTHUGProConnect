<div align="center">

<img src="images/logo.png" width="110" alt="tLT logo">

# tLTHUGPro Connect

**Play THUG Pro and reTHAWed online again.**

![Windows](https://img.shields.io/badge/Windows-app-1f6feb?style=flat-square)
![THUG Pro](https://img.shields.io/badge/THUG_Pro-supported-2ea043?style=flat-square)
![reTHAWed](https://img.shields.io/badge/reTHAWed-supported-2ea043?style=flat-square)

### [⬇️ Download the latest version](../../releases/latest)

<img src="images/connect.png" width="350" alt="Connect asking which game you're playing: THUG Pro or reTHAWed">

</div>

<br>

Both mods relied on OpenSpy for online play. This small Windows app starts your game and connects it to a replacement server instead. There are no system files to edit and nothing to set up on your router.

## 🛹 How to play

1. Install **THUG Pro** or **reTHAWed** as usual.
2. Download **`tLTHUGProConnect.exe`** from [Releases](../../releases/latest) and put it anywhere you like.
3. Open it and click your game.
4. **reTHAWed only:** in the online menu, set the server to **OpenSpy**.

> [!IMPORTANT]
> Always start your game through Connect, and keep its window open while you play. If you start the game the normal way, it won't reach the server.

<details>
<summary><b>⚙️ More settings</b></summary>

<br>

Hold **Shift** while clicking a game to:

- use a different server address
- pick the game file yourself, including custom builds
- skip the THUG Pro launcher
- use Connect alongside your own `dinput8.dll`, if that file loads `.asi` plugins
- turn off the check for new versions

</details>

## 🛡️ What the server does for you

| Protection | How it works |
|---|---|
| **Hides your IP address** | Games are relayed through the server, so hosts and players only ever see the server's address. |
| **Makes known attacks much harder** | These games trust whatever other players send them. The server stops custom parks, skaters and messages that are known to be dangerous, or that look malformed, before they reach you. |

## 💬 Chat commands

Type **`/help`** in a lobby or a game to see what you can do, like checking your ping, blocking a player, or turning chat off. Other players can't see your commands or the replies.

> [!NOTE]
> In a game, commands only work while someone else is in it.

## 👀 Lobby List

Click **Lobby List** to see who's online, which games are up and who's in them, for both mods. It updates every 10 seconds, and you can leave it open while you play.

It only shows names, games and lobby rooms. It can't show IPs or chat, and other players don't see that you're looking.

## ⚠️ What it can't do

- **Promise complete safety.** We've fixed the problems we know about, but these are old games and there may be others.
- **Protect games played elsewhere.** Other servers and networks aren't covered.
- **Check files on your own PC.** Only open parks, skaters and mods from people you trust.
- **Stop cheating.** See the note below.

> [!NOTE]
> THUG Pro's **Allow Script Mods** option lets players with modified scripts join your game. Their mods aren't sent to you, and the server's checks work the same either way, but leave it off if you want a fair game.

## 💻 What it changes on your PC

| What | Where | When it goes away |
|---|---|---|
| One small file, `dinput8.dll` | Your game folder (or `scripts`, if you use an ASI loader) | When the game closes |
| Your settings | `%APPDATA%\tLTHUGProConnect` | When you click **Remove from PC** |
| A small troubleshooting log | `%TEMP%\tLTHUGProConnect.log` | When you click **Remove from PC** |

The file points the game's OpenSpy lookups at the new server, and only affects the game Connect started. Connect doesn't change your hosts file or the game's own files, and it never replaces a `dinput8.dll` from another mod.

When Connect starts, it asks GitHub whether there's a newer version. If there is, a button appears that opens the download page. It never downloads or installs anything by itself, and you can turn the check off in the settings.

<details>
<summary><b>🧹 How to remove it</b></summary>

<br>

1. Open Connect and hold **Shift** while clicking a game.
2. Choose **Remove from PC**.
3. Delete the app.

</details>

<details>
<summary><b>❓ Why does Windows warn me about it?</b></summary>

<br>

The app isn't signed, so Windows may say it's from an unknown publisher. Some antivirus programs may also be suspicious of it, because it adds a file to a game's folder.

If you'd rather not trust the download, all of the code is here and you can build it yourself.

</details>

<details>
<summary><b>🔧 Building it yourself</b></summary>

<br>

You need the Visual Studio Build Tools with the C++ desktop tools. Run:

```
build.bat
```

The app ends up in `build\tLTHUGProConnect.exe`.

</details>

## 📄 License

The code is under the [MIT license](LICENSE). **The tLT name and logo aren't:** they belong to the tLT group and are used here with permission. If you share your own version, give it a different name and icon. [Details](NAME-AND-LOGO.md)

---

<div align="center">

This is a stopgap, meant to keep people playing until something more permanent comes along.

It was built with a lot of help from AI.

A fan project, not connected to Activision, Neversoft, OpenSpy, or the THUG Pro and reTHAWed teams.

You need your own copy of the games and mods.

</div>
