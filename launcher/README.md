# The launcher

A small Windows program (C#, WPF, .NET Framework 4.8, which Windows 10 and 11 already have). It is the only file a player needs: it
finds the game, puts the parts of the mod straight into the game folder, keeps a copy of everything it replaces, starts the game,
tells when there is something new, and puts it all back when asked.

- `src/Launcher.cs`, `src/Launcher.xaml`: the window. One big button does the next thing; `Look` decides what that is from what is
  on the computer, so the window can be closed and opened again at any point. While somebody plays it stays
  open behind the game, asleep; it comes forward when the game is over.
- `src/Engine.cs`: check, install, repair, remove, and finishing what was interrupted.
- `src/Source.cs`: the parts, next to the program or downloaded from the release (with resume).
- `src/Finder.cs`: finds the game: Steam, GOG, the list of the apps of Windows, then every disk. `src/GameExe.cs`: which `Sacred.exe` is there, and whether the engine can work with it.
- `src/Modes.cs`: the four ways to play (Vanilla and Sacra Ancaria, each on its own or with the player's mods), the saved games of each, starting the game, the file to send when something is wrong.
- `src/Nuova.cs`: builds the files of Sacra Ancaria (Nuova Ancaria up to 0.9.4.1, and so its folder is still called) out of the player's own ones. None of the game's files is given away.
- `src/Stables.cs`: where the beasts are on sale. In new games it adds a record for each of them to the player's own scripts; in a copy of
  a game already begun it adds the creatures to the saved game, after checking every part of it, and touches nothing else.
- `src/Home.cs`: where the program lives, its icon, its line in the list of the apps. `src/Online.cs`: the news and the newer version.
- `src/Languages.cs`: the language of the game: which ones are there, switching, and taking one out of the language pack. None of the game's files is given away.
- `src/Texts.cs`: English, Italian, German, French, Spanish. `src/TextsMore.cs`: Polish, Czech, Japanese, Portuguese, Russian.

The list of the files, with their SHA-256, is inside the program: every piece is checked before it is written. A newer launcher is
taken only if the note about it carries our signature and the file is exactly the one the note describes. Nothing about the player is
sent: the program only asks the page of the project for the news and for the note.

It can also run without its window:

```
SacraAncaria.exe --install --game "D:\Games\Sacred Gold" --lang en --log install.txt
SacraAncaria.exe --status | --repair | --remove
```

`--parts FOLDER` says where the parts are, `--elf` adds the new model of the wood elf, `--no-elf` takes it away again. License: GPL-3.0.

## Building it

```
py build.py --manifest elenco.json --out SacraAncaria.exe --version 0.9.0
```

It uses the C# compiler of the Visual Studio 2022 Build Tools. `elenco.json` is the list of the files of a release; it is also
inside the released program, as the resource `manifest.json`.
