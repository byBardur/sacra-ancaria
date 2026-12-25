# Changes

## 0.9.4.1, beta

The same in both ways to play, Vanilla and Nuova Ancaria:

- **Snow, rain and the light of the sky stay out from under the roofs.** The ground under roofs, arcades, tents and sheds stays dry and dark as it should; the snow stops at the threshold and begins again where the roof ends. Doors and floors no longer turn white, and in the jungle it no longer snows.
- **The water**: every wave goes its own way instead of all of them running in long rows; ships, bridges and piers are mirrored on their underside too; the shore is wet and thins out, without the dark line around it; films of shallow water in the canyon and in damp meadows fade out as the game meant them to. Waterfalls come down as one piece.
- **8,200 more pictures of the world repainted** since the last version: houses, trees, rocks, ships, furniture. With them go most of the things that the first versions still showed at the game's own size. That is why this update is a big one. The last pictures come with the next.
- **Characters** have folds, studs and metal in the light, on heroes, creatures, clothes and armour, and their outlines stay steady while they move. Skin and hair keep their shape. `Figures=0` under `[Render]` in `SacredBild.ini` turns it off.
- **Shadows**: trees cast theirs again with the new light on, and it turns with the sun; that of a dragon or a golem is as big as the creature, not a thin plate.
- **Fire and spells** light what is around them, keep their colour and no longer pile up to a white blot with a haze over half the picture.
- **Waterfalls, banners, flames and water** move between the pictures the game has of them, instead of jumping from one to the next. `SmoothPictures=0` brings the jumps back.
- **The ground**: where two kinds of it meet, the one that stands higher there shows: grass gets into the joints of the paving first, and its stones go last. When it is wet, paving mirrors the sky and the lamps a little, earth and sand only darken. Sunlit ground brightens the walls, rocks and trees around it, and where crates, feet and walls touch the ground there is a thin dark line.
- At night, in the rain, the gleam of a lamp on the wet ground fades out instead of ending in a straight line.
- By day what is bright keeps its hue: the orange sand of the canyon no longer turns to cream.
- **Lighter.** On the small graphics unit inside my processor the whole new light takes 46 ms instead of 86 at noon in a village at 2560x1440, and 57 instead of 103 at night; on an RTX 4090 1.2 instead of 1.5. Where there is much to draw the processor has a third less to do. Where a graphics card still cannot keep up, the world is drawn a little smaller and the last frames together bring it back to full size; portraits, texts and windows always stay at full size.
- What an effect needs is made ready while the start page is open. Before, the game halted for a moment whenever one appeared for the first time.
- A film that cannot be played, for want of memory above all, gives way to the game's own from the same second on. Before, it was skipped.
- A game loaded over another one no longer keeps the snow of the one before for a minute.
- A picture that could not be read no longer stays invisible: it is read again, and if that does not help the game's own takes its place. More faults of this kind, found by reading the code, are gone too.
- The launcher reads versions with four numbers.

Only in Nuova Ancaria:

- **Crowded towns.** 28 towns and villages have more people: they sell at the market, draw water, sit on the benches, talk, play, sweep, and in the evening they go home. Fewer are out at night, in the rain and in the snow. They have shadows, footprints and breath in the cold like everybody else, and step aside for you. They are only to look at: the game knows nothing of them, so nobody talks to them, fights them or is stopped by them. *Crowded towns* in the options turns them on and off; Vanilla has the same tick, off unless you want it (`Crowd` under `[Render]`).
- A few more nuns in the two monasteries: one prays, one lays the table, one takes a walk.

Known: when you go into a house and its roof opens, the roofs around you lose their snow until you come out. That is next.

## 0.9.3, beta

The same in both ways to play, Vanilla and Nuova Ancaria:

- **The whole game in your language.** The launcher has a button for it, *Language*, with English, Italian, German, French, Spanish, Polish, Czech, Japanese and Portuguese: choose one, and the game, our options and the launcher itself change together. English, Italian, German and Spanish have voices of their own too. The texts belong to the game, so we do not hand them out: for a language that your game lacks the launcher opens the page of the language pack for Sacred on ModDB, and takes out of it only the language you chose. *Remove* takes away what it added. I wrote the new Polish, Czech, Japanese and Portuguese words with an AI and no native speaker has read them yet: if something sounds wrong, please tell me.
- At night an open door softly lights the ground in front of the house, as long as somebody is still up in there: a bright room gives more, one with a candle less, a dark one nothing. The light runs down the steps and falls on whoever stands before the door. Shut the door and it stays inside.
- The new light no longer goes out in the middle of the game. A single odd frame, most of all with the view close up, could switch the light and the shadows off until the next start. Now it carries on, and if something does go wrong it comes back by itself after a few seconds.
- The game no longer closes for want of memory while the world comes in. It is an old program and has two gigabytes for everything, however much your PC has; on a PC with less of them left than on mine it could close without a word. Now the pictures come in by the room there is: tried with 700 MB less than here. The same when the graphics card has no room left for a picture: the thing no longer stays invisible.
- What the graphics card has made ready once stays ready after an update too. Before, every new version began with small stops while it was all made again.
- A graphics card with less than 2.6 GB free for the game gets the ground at the game's own size, instead of being asked for more than it has.
- A graphics card for which the whole of the new light is too much, like the one inside many processors, no longer starts every game with ten seconds of one picture at a time: the game remembers it and begins with the lighter light.
- If the game does close by itself, the report in *Help* now says where it happened.
- A graphics card that has stopped once starts gently: when the world comes back after a film, the map or another window, it draws 30 frames a second, then 60, and all of them after two seconds. The other cards notice nothing.
- The report in *Help* also says whether the PC was plugged in or on battery, in which power mode, and what Windows noted about power.
- The launcher shows the patch notes as soon as it opens: what the newest version brought, in short and in your language, and in two parts: what is the same in both ways to play, and what only Nuova Ancaria has. *All versions* opens the whole list.
- The launcher: closing it while it installs again right after *Remove* no longer takes it away; a settings file marked as read-only no longer stops the installation; it sees that the game is open also when its folder is reached through a link; the parts you downloaded by hand are used the second time too; and a *Remove* that was stopped half way can always be finished.

Only in Nuova Ancaria:

- The new beasts have their names: point at one, or open its page at the stable, and it says "Savage Mount: Corvombra" where it used to say "Horse Class: Light Riding Horse". The texts that Nuova Ancaria adds were never read; now they are, in the language you chose. The same goes for the texts of a mod.

Thanks to the players who wrote.

## 0.9.2, beta

The same in both ways to play, Vanilla and Nuova Ancaria:

- Other windows are lit every night. Which houses are still up, which of their rooms, in what order they go to bed and how bright each candle is: all of it is drawn anew for each night of the game. The house that was dark yesterday may be awake tonight.
- A window that is dark stays dark when someone walks behind the house and the wall lets you see through.
- Whoever wears enough against blows, fire, magic or poison has a thin light along the outline, in the colour of the element, instead of a stain of colour that runs over the whole body. With more than one, the colours pass up the body in turn. The idea comes from the Energy Aura of [SacredEngineRemake](https://github.com/Aytackydln/SacredEngineRemake). `Aura=0` under `[Render]` in `SacredBild.ini` brings the game's own back.
- An NVIDIA card that has stopped once is asked to stay awake while the game is open. On a player's laptop it stopped each time within a second after the game came back from a film or from the map, most likely while it went from rest to full power. No setting of the PC changes. I cannot try this on such a laptop myself: if your card still stops, please send the report.
- With Sacred Gear in the game the key for the light is F10, and Shift+F10 for the snow: F11 opens the mods of Sacred Gear, and one press did both.
- The report that the launcher prepares (*Help*) also says what Windows noted about the graphics card in the last two weeks.

Thanks to the players who wrote.

## 0.9.1, beta

The same in both ways to play, Vanilla and Nuova Ancaria:

- Light comes out of open doors at night. Before, a house with bright windows was dark behind its door.
- Not every window is lit any more. Each house has lights of its own, always the same ones: some families are still up, others have gone to bed, and the later it is, the fewer lights are left. The windows are softer too, and no door outshines the windows beside it.
- The water of rivers and sea moves in its place. Before, half of the rivers seemed to run uphill.
- A player's graphics card stopped a second after the world appeared. What most likely caused it is gone. If a card stops anyway, the game says so instead of standing still, uses the card more carefully from the next start on, offers Direct3D 9 if even that does not help, and notes what the card was doing for the report in *Help*.

Only in Nuova Ancaria:

- The game's ready-made heroes of level 29 for Underworld are there from the start. Before, its list of heroes was empty.

Thanks to the players who pointed these out.

## 0.9.0, beta

The first public version: tried on one PC so far, it needs yours.

- The world of Sacred Gold repainted at twice the resolution.
- The new light on DirectX 12: day and night, shadows, lamps, windows, water, rain, fog, snow.
- A living world, with one switch for all of it: wind, falling leaves, smoke, footprints in the snow, dust, butterflies, thunderstorms, eyes that shine in the dark, no two beasts alike.
- A sharp and steady picture; full screen, borderless, window and resizable window, with the resolution of your choice.
- New start page, hero selection, loading screens, options and mouse pointers.
- The world map painted again, over the whole screen.
- The game's own interface (portraits, icons, windows, books) sharp at twice the resolution.
- Characters, monsters, weapons and armour with the original skins made sharper, at twice the resolution.
- Logos, intro and films in 4K at 60 frames per second.
- A new 3D model for the wood elf (optional, off unless you choose it).
- Nuova Ancaria, the second way to play, with saved games of its own: five new beasts to ride, on sale from five stable keepers, each in a land that suits it.
- A launcher in English, Italian, German, French and Spanish: it finds the game, installs, updates, repairs, removes, starts the game and shows the news. Its page *Other mods* recognizes the mods of other people, switches them on and off and adds those you download, without changing the game's own files.
