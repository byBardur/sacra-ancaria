# Changes

## 0.9.8.2, beta

The same in all four ways to play:

- **The price at the merchant is there for everyone.** For a hero who has learned to trade the game writes two numbers, the hero's own price and what the thing is worth ("72084 (61884)"), and the card took only a line with one: such a hero saw no price at all, neither for buying nor for selling, and nothing about gold that is not enough. Both are read now and both are shown, whatever the language, for what the merchant has and for what the hero carries. What the smith, the master of the arts and the stable ask was never wrong.
- **The seconds beside the portrait** (`[UI] Lasting`) are there for the arts that stay in the world or on a foe, too. The game keeps them elsewhere: what works on the hero is in a list of his own, and only that was read; a ring of fire or of ice, a wall of light, thorns, a cage, the stone a foe has turned to count for themselves, each in a place of its own. The Gladiator's Awe, the Dark Elf's Cobra, the Vampiress' Master Bite and Blood Kiss and the Wood Elf's Transformation are on nobody but the foes they hit, and are read there. The number is the game's, not a guess, and of several of the same art it is the longest. The Battle Mage's Transformation, which is nothing but the way he is drawn, has its seconds as well.
  The night form of the Vampiress has them too: the game keeps a running clock where the art's number should be, and the card showed whatever discs that clock happened to name.
- **The Gust of Wind can be seen in the desert again.** Its dust has the color of the ground it comes from. In the light of the mod it used to lie over everybody, so 0.9.8.1 made it thin, and of sand on sand nothing was left. Now it is fewer clouds, each lighter or darker than the ground; many of them in one place cover no more than a few do; and they go behind whoever stands there, so nobody disappears in them any more, by day or at night.
  The game knows sixteen kinds of ground and has one color for the dust of each, and some are nothing like the ground: the stony desert's is a bright yellow, others are orange, green or blue. The dust has the color of the mod's own ground now, on every one of them, and under snow that of the snow.
- **The Whirlwind is dust that turns.** It has the same dust as the Gust, and the game draws two hundred and fifty clouds of it round the mage, each as thick as can be and all in one color: in the light of the mod a flat patch, bright yellow in the stony desert, dark on grass. Now it is a thin column of dust in the color of the ground, and a thicker band winds up through it, lighter than the ground on grass and darker on sand, so that one sees it turn. It is thinner still where it passes before the mage, and when its time is over it fades instead of going from one frame to the next.
- **Smoke and dust in front of a house, a tree or a rock** no longer have the relief of the thing behind them, but the light of the air: a cactus in a cloud of dust at night stood out as a pale shape, and does so much less now. The edge of a shadow that runs behind a cloud still shows through it a little.
- **The Travelling Merchant has his name over his head** while Alt is held down. The mod asks the game for its texts in two places, and only the first of the two was ever reached, so nothing stood there since 0.9.8.
- **The cards**: what a thing changes keeps clear of the number before it, and the English one says "Attack Speed" where the game writes "As".

## 0.9.8.1, beta

The same in all four ways to play:

- **A new savegame never lands on another one.** The game looks for the first free number itself, and a mod that is loaded beside this one (Sacred Gear) replaces that search by one of its own, which looks in the folder of the 2004 game: where the savegames are kept elsewhere it gave the same number every time, and every "New savegame" went over the last. The number is found here now, always past the highest. Choosing an old savegame asks: write over it, or save as a new one, which is the button that is lit. What is written over goes to the recycle bin of Windows, once the new file is there and whole.
- **The page of the savegames stays.** If the game stood still for a moment while it was open, or the Options had just been closed, the window of 2004 came up in its place, with everything in it. The page comes back now, with what was typed.
- **Automatic saves come when they are due** (`[Game] AutoSave`). They waited for a moment without enemies, which in a long fight never came: ten minutes, then an hour with nothing. After two minutes of waiting they do not ask the hero to stand still any more, after five they come in a fight, too, unless he is close to death. Three are kept for every hero, instead of three for all of them, and a savegame of yours is never among those that take turns.
- **Ctrl and a click on a rune can no longer freeze the game.** The model library of 2004 (`granny.dll`) lets one thread in at a time, with a counter that does not hold when two come at the same moment: each waits for the other for good. It could happen with any click that brings a new figure while another is being drawn. The 101 places where a thread goes in have a proper lock now; outside the game the old one hangs within a second, the new one has done 570 million rounds.
- **Whoever moves, walks.** Townsfolk, soldiers, robbers, monsters and whoever follows the hero kept the movement of someone standing for a moment too long, and glided, or went backwards. Of 383 stretches measured 48 were wrong; of 382 now, 2.
- **Whoever is slim casts a shadow again** in the new light: the hero, townsfolk, soldiers, most enemies. The light keeps how thick a creature is in the same number that says whether something stands in a room, and since 0.9.8 a person's thickness fell on the mark of a room, whose shadows nobody outside is to see. A horse, a unicorn or a dragon is thick enough and kept its own. Whoever stands in a house that is open is marked for it now, and no longer by chance.
- **Open doors and gates** no longer cover the half of whoever stands before them.
- **Doors, chests and whoever stands still** kept changing their brightness in jumps while the view went on, on graphics cards that make 30 to 40 pictures a second: the light took them for things that move, and made them anew from half its pictures. Measured on the open door of a tavern, 4.5 steps of 255 from one picture to the next before, 0.1 now.
- **What stands still is at rest on slow graphics cards, too.** Where the world is drawn smaller than it is shown (`[Render] LuceSize` under 100) the pictures of the last two seconds were put together: 120 at sixty a second, but only fifty at 26, and everything quivered twice as much. Now they are those of 5.3 seconds, and never more than 137. The edges of posts and fences were made crisper by the measure of the ground in one picture and by that of things in the next: there is one measure for both now. Points that change by more than one step of 255 from picture to picture, standing still in the square of Bellevue at 26 pictures a second: 1.4% before, 0.16% now.
- **The flocks**: sheep left and entered their pen through one and the same point, one inside the other. Each has its own lane and its own turn, and room to lie down.
- **What the townsfolk say** is written anew, in eleven languages: 280 lines, shorter and plainer.
- **The seconds beside the portrait** (`[UI] Lasting`) start when the art takes effect and no longer at the click. Two things went on for two seconds after the art was over, the Battle Mage's Whirlwind and the blinking of his Stoneskin: they end with it. The Potion of Mentors and the Potion of Undead Death stand there, too, each with its bottle.
- **At the merchant** the price stands out on the card, in red if the gold is not enough. A **barding** is compared with the one the mount wears, not with the hero's own armor.
- **Options**: the size of the interface changes at once, not from the next start on. *Collect* had everything and gold the wrong way round.
- **The weather** changes more often: rain, fog and snow pause for six tenths of the time they did.
- **Light comes out of the tents** in the evening: nine of the thirteen, the other four have no lamp. Where a door shows the floor behind it the light begins there already, without a straight line on the threshold.
- **The Battle Mage's Gust of Wind** takes the color of the ground as it is lit, and is lighter: in the desert at night it was a yellow patch with black edges that hid everything.
- **The care for a graphics card that has stopped once** (`[DDraw] Careful`) is remembered in `remaster/scheda.ini` as well, by the name of the card. If `SacredBild.ini` is lost, the game and the launcher put back the one of Sacra Ancaria. The save that is made when the card stops works with Sacred Gear, too.

In *Sacra Ancaria* and *Sacra Ancaria MOD*:

- **Drawings of buried treasure** are rarer: 0.5% for the first, 0.1% for each one after it, and the hero's bonus for finding things no longer counts.

## 0.9.8, beta

The same in all four ways to play:

- **One page for all savegames** (`[UI] SavesPage`). Each has its picture, hero, level, day and time; one hero's or all of them; load, save under a name, delete, from the main menu and while playing. What is deleted goes to the recycle bin of Windows. A savegame the game could not read is marked as damaged and cannot be loaded, instead of closing the game. Not in network games, where the game's own window stays.
- **Automatic saves** (`[Game] AutoSave`): every so many minutes, once it is quiet, in three places of their own that take turns. When a save could not be written, on a full disk for example, the game says so, for your own saves as well; an automatic one goes on with the next of its places. Off in *Vanilla* unless you turn them on.
- **The world glides by** while the hero walks or rides (`[Render] SmoothWalk`). It is drawn on whole pixels, so that what the light puts together from many frames stays sharp, and it went by in whole pixels, too: one, one, none, which is a tremble, and the farther the view the plainer. While the view moves the finished picture is now moved by the rest, a part of a pixel: from one frame to the next the world is off its way by 0.02 pixels instead of 0.25. The hero stays as sharp, a still view is the same to the last bit, and the names over things go along.
- **Spells light the land in their own color** (`[Render] SpellColors`): ice cold, poison green, fire warm. It was all orange. **Balls of fire, arrows and trails** go evenly (`SmoothFlights`): they went from puff to puff, fifteen times a second. On snow the Battle Mage's gust of wind takes up snow and not the earth below it.
- **Sound.** Caves and cellars ring and rooms answer a little (`[Sound] Echo`), with the reverberation the game's own sound library has always had. *Where sounds come from* in the options, for speakers or headphones (`[Sound] Space`), uses DSOAL and OpenAL Soft and is off to begin with; it holds from the next start on.
- **Sunbeams** (`[Render] Sunbeams`) through the windows of an open house, with the dust in them, and moonlight at night. **Bushes and flowers** give way to whoever passes (`Brush`). **Sand** keeps footprints, as snow does.
- **Houses by night**, all over the world: 361 windows that stayed dark are lit, the dark line in the middle of a door is gone from 593 of them, and the light before 764 doors stays when the hero is inside. Of the 1,231 storeys that open when he walks in, 339 had a floor that the light took for a wall: the candles left it dark, with black wedges across it. It lies flat now, and upstairs the light is reckoned from the floor he stands on. 1,877 pictures, in a small package beside the big one (`1_mondo_4.pak`, 182 MB). Inside, the light runs along the walls: it stopped at the joints of the pieces they are made of. So it does now on 254 more pieces that stand 19,367 times in the world, the cloth of tents, the low walls of farms, the tower of the mages, prisons, ramparts: each had its relief from its own drawing alone, and a lit rectangle stood on them. What is seen of a house from outside too keeps its light when the hero walks in: the lamps of a room give nothing to terraces, steps and outer walls, the walls of a castle that stay in view are the ones of before, the lanterns on the fronts stay lit, the chimneys go on smoking. The shadow of the house stays too: the front and the roof that the game doesn't draw while he is inside still cast it, on the street and on the houses beside. A tent keeps its lamp's light to itself. Of 705 views of houses 598 don't change at all by the morning's sun, 576 by night; what is left are doorsteps and the glow of a lit room. Under 108 roofs and porches snow and rain came in on one side and stopped short of the edge on the other: they stop where the roof ends.
- **Low walls of rock** in the deserts, the mountains and the lands of lava, 2,766 pieces of them: at night the light of a hero who walked above came through them in stripes. It stays on its own side now.
- **The map over the world** (Tab) in ink on old paper (`[UI] MapInk`), with the land where there used to be black.
- **The new windows**: numbers for every skill, what the next point gives; Russian and Hungarian beside the other languages; the book and the combat arts with a controller. With two weapons the sheet showed the attack of one hand only: it shows what the hero has. Spells stand in groups by element, the names of items have their color, a ring is compared with all four that are worn. At the master of the arts, Ctrl and a click put a rune in its place. Beside the portrait stand the seconds that are left of what the hero has cast (`[UI] Lasting`). What is in the slots of an item stands in its card, one by one, each with its picture and what it gives. On the figure of the hero every class has its own places, in the right shape.
- **People who stand about are alive** (`[Render] Idlers`): they breathe, shift their weight, look around and use their hands, each in their own time. Those we added say something now and then and the minstrel sings of the hero, in eleven languages (`[UI] Voices`). Nobody walks through anybody any more: they see each other coming and step aside, stand beside one another where they stop, and go through a door one after the other. Whoever runs for a door also gets through it: where the doorstep is deep, some ran on the spot before it.
- **Sharper and faster.** *Maximum* draws the world at up to 200% and shrinks it. The edges of characters are cleaned only where there are any, and the image is the same to the pixel: with the light off, up to twice as fast on a small graphics card. The mod's own reckoning takes less of the processor's time, too. Where the picture is made smaller for a small card, no dots trail whoever walks any more.
- **After a jump far away**, a portal or a cave, the new place is shown once its drawings are there, less than half a second later, instead of piece by piece. With the farthest view, the top of a tall object no longer jumps into a corner of the picture: it comes and goes softly.

In *Sacra Ancaria* and *Sacra Ancaria MOD*:

- **The mysterious merchant** (`[Render] Caravan`): a wagon in one of the towns now and then, a different one each time, announced to everyone. Rare things no shop has, never the unique ones, at very high prices.
- **Six places nobody could enter** (`[Render] Doors`): a mine, an armoury, a dwarven hall, a shrine and two grottoes that have been in the game's files since 2004 with no way in. Now caves that led nowhere lead there. Someone lives inside, and there is a chest. A hero who comes riding gets off and goes in on foot; the mount waits a few steps aside.
- **Drawings of buried treasure** (`[Render] Treasures`): a fallen enemy leaves one now and then; find the place in the world and dig. Not in network games.
- **The sovereign's gold**, a quest of Underworld that was written in 2004 and never started for want of one line, starts.
- **The hours of the towns**: a lamplighter at dusk, six shepherds with their flocks, people who run for shelter from the rain and go home in the evening. With the hero inside a house, those who come in are seen in the room.
- **Hosting a network game.** The gameserver that the game starts read the original files, found that the host's were others and sent everybody away, the host too (*Cannot connect*, or *Incompatible data: CREATURE.PAK ITEMS.PAK BALANCE.BIN*). It opens the files of the way to play now, also in *Vanilla MOD* with mods that change those files. Everyone who joins needs the same version and the same way.

**The launcher**: the file it prepares for whoever helps (*Help*) has the gameserver's log as well, and no network addresses in it any more, yours or a friend's. *Remove* takes the gameserver's logs away, too.

## 0.9.7.1, beta

The same in all four ways to play:

- **A click on the helmet dropped the hero's gold**, in the new windows. On a 16:9 screen, once the hero has more than two places for combat arts, the bar reaches under the hero's sheet, which is drawn shorter there, with what he wears higher up. The lower half of the helmet then lay over the row of the gold in the game's own window behind it, and the game drops all of the gold for a click there. Now every click on something worn goes to it and nowhere else. Tried at 1920x1080 on a hero of level 29, on four spots of the helmet, with one click, with two and with the other button: the gold stays, and the helmet comes off and goes back on.
- **A new skill could not be picked in the book.** On the page of the skills the row *New Skill* had its plus lit, and a click on it did nothing, because the game gives out skills in the hero's sheet only. It opens that now, at the list to pick from. The plus of a skill does the same from there, and the card of a skill one can pick says so.
- **On a fast graphics card** the new windows wait for the game to follow a click by the clock too, and not only by the number of pictures drawn meanwhile.

## 0.9.7, beta

The same in all four ways to play:

- **A door that was shut could look open.** The game's figures library takes the pose of each step where the step begins, and drops an animation that has ended meanwhile. A picture that took as long as the whole animation, because a new place was being read from the disk, left it half way: the door had closed and stood drawn wide open, and one could not walk through. An animation that ends within a long picture gets its last pose now.
- **The picture no longer shakes on hills.** The height of the ground is in the game's camera, and the light around the hero did not know: on every slope it let go of the hero and caught up again. It glides along now. *Hero's light* on the options page, under Graphics, turns it off.
- **Intel graphics.** An older driver of Intel's for 32-bit programs falls over something the mod asked of it at the start and does not need there: the game closed as soon as it opened. It is asked for only where it is used now, and not at all on Intel's graphics. If a driver falls all the same in the first minute and a half, the game starts again by itself more carefully, and with Direct3D 9 after that.
- **An orange line around lit windows** seen from afar at night, and **an edge that flickered** around stones and flowers in front of something lit: both gone. In 46 farmhouses the window beside the door, with a lamp behind it and dark all the same, lights up.
- **The townspeople we added run from monsters**: they see one, run for the doors, and come back when none is near. The guards among them, who could only stand and watch, are gone; the soldiers of the game fight as they always did. In *Vanilla* the townspeople are off to begin with (*Options*, *Living world*).
- **More than a thousand drawings put right**: small things the network had made up, a crack, a stain, a shadow with a hard edge, a rope along a beam. Each was compared with the drawing of 2004 and only that spot was done again; the same wall or rock in another drawing got the same. And **no thin lines down a wall that is see-through** in front of the hero: its slices reach half a pixel over one another, and lay twice over what is behind there.

In *Sacra Ancaria* and *Sacra Ancaria MOD*:

- **133 more soldiers in 23 towns**, one where there were people and no soldier near, never more than one for every twelve people. They are the game's own soldiers with the clothes and the arms of the ones nearest to them: they see monsters, chase them and fight. The launcher makes the two files that say who stands where from the game's own, for each hero. They are there in games already begun, and no saved game is touched.

## 0.9.6.1, beta

The same in all four ways to play:

- **The windows of the houses tell the truth.** The 3,040 windows and doors of the game's houses that can be lit were compared with the 13,000 lamps, candles and fires that stand in their rooms. By a lamp the light is full, farther away it fades, far from all of them a thread is left, and a house without any stays dark. Until now chance decided which windows were lit, others every night, so that a dark one could have three candles behind it. The houses that this mod adds or changes follow the same rule.
- **Darker nights, as light as you like.** The moon and the sky gave so much light that a village at night was twice as bright as in the game of 2004, and lamps and windows hardly stood out. They give a quarter of the range now: villages, open country and towns are within a hand's breadth of the old game. *Night light* on the options page, under Graphics, goes from 0 to 100, and shows at once what it does; at 100 the nights are as they were. Lamps, fires and spells are not touched by it.
- **What the hero wears lay beside its frames** in the new windows on screens as low as 1920x1080: helmet, gloves, rings, amulets, boots and belt. The sheet is drawn closer there, and the things on it were not. Now they are inside, on every screen.

## 0.9.6, beta

**In all four ways to play**

- **New windows, which you can turn off.** The backpack, the hero's sheet, the combat arts, the combos, the merchant, the chest, the smith, the master of combos, the stable and two pages of the book are drawn anew, with leather and letters that can be read on a 4K screen too. Stop over a thing and it is shown beside the one you wear, with the differences in green and red; the merchant says how much gold you would have left, the stable puts your own horse beside the one for sale. The backpack can be sorted, has five filters and can be searched: what does not belong fades, and nothing moves. All the skills and arts of the eight heroes say what they do and when they are worth it, in nine languages (in Russian and Hungarian the words are still the game's). They only show: every click is given to the game, which does what it always did. *Windows* on the options page goes back to the game's own, and if one of them cannot be read the game's own stays in its place. With a controller the old ones are better for now. `Panels` under `[UI]`.
- **Four gigabytes for the game.** Sacred Gold is a program of 2004 and could use two gigabytes of memory addresses, however much your computer has. Now it gets four. `Sacred.exe` stays untouched: the launcher puts a copy beside it, `Sacred_LAA.exe`, that differs by a single bit, and when you start the game as ever, from Steam, from GOG or from an icon, it goes on in there. Steam counts your hours and shows its overlay as before. Should the copy not start, or fall in its first minute, the game goes on with two gigabytes by itself and the launcher tells you. *Help* has a button to go back to two.
- **The new films play at any time.** With the world loaded there was often no room left for a film in 4K, above all on computers whose graphics have no memory of their own: the game's old one came in its place, or pictures were skipped. With four gigabytes there is room for it.
- **Six looks for the world.** *Filter* on the options page, under Graphics, or Ctrl+F10 while you play: Nostalgia, Original 2004, Fairy tale, Epic, Grim, Parchment, and none, which is how it comes. Only the world changes. Names, signs and panels keep their colours, since these say how rare a thing is. It costs the card next to nothing (0.03 to 0.06 ms at 2560x1440 on an RTX 4090, 2 to 4 ms on graphics inside a processor). `Filter` and `FilterStrength` under `[Render]`.
- **No mouse pointer with the game from GOG.** The program that GOG sells is not wrapped as Steam's is, so the two libraries of the mod come to it in the other order, and the engine did not recognise the game's window: Windows was asked to show a pointer, and nobody told it which. From the same fault clicks near the edges were lost, and the window might not cover the whole screen. The engine now knows the window whichever library came first, and takes it a moment later if it slipped through; as long as it has none, the game draws its own pointer. It was so in every version since 0.9.0. Thank you, srennick, for writing.
- **Nothing that stands still trembles any more.** For smooth edges the engine looked at the world from eight places a hair apart, one in each frame, and put them together. Wherever that cannot be done, around what a flame lights, in leaves, on a flag, at the outline of whoever stands there, that hair showed, about fifteen times a second. At full size nothing is drawn beside its place any more: the world is still from the start, and the figures' own picture is looked at in four places of every point instead. A world drawn smaller than the screen, on weaker cards, still needs the eight places; there more frames count, the light begins anew only where it really changes, and of the points that swing by more than a level and a half 3.1 in a hundred became 0.1. A chest beside a lantern, the glass of the lanterns, the haze, the lava with its shores and the water on a weak card are quiet too. Leaves and flags move with the wind alone: their tips are no longer switched on and off. Lightning and firelight follow as fast as before.
- **Patches of sun that flashed while you walked.** Shadows are looked for in one point of every four, and those lay on the screen: with every step others of the world were taken, and where the sun comes through between two leaves, or past the edge of a tent, a patch of ground was lit in one frame and dark in the next. Now they are the same points of the world, wherever the view goes.
- **Nothing comes or goes at the edges of the screen.** The game draws whatever hangs on the squares of ground in view and a few around them. A cliff can reach a thousand pixels down from its own square, a hall or a ship as far to the side, and with the square they went all at once, their last part still in sight, and their light and shadow with them; the long shadows of a low sun came and went in the middle of the picture. The squares that still have something in view are drawn too now, the world is drawn farther out where the sun stands, and a lamp counts as far as its light reaches. A torch no longer jumps when the wall it hangs on comes into view, and a lake of lava glows on the rocks before it is seen itself: the game left out all lava and water beyond the edges, twice. Snow on the ground no longer changes its outline as you walk, and the light around the hero no longer flickers under branches. With a 4K screen and the view far out, the trees at the bottom of the picture have their shadows again. All of the map was looked at for this, caves and dungeons too: 12,070 views of it, each from five places a few steps apart, at sunset and at night, and 2,000 more with the view far out. With the view as far out as it goes, the top of something tall can still come in at a corner as you pass from one piece of the map to the next: the game keeps only the nine pieces around the hero in memory. What all this costs: on graphics inside a processor the light takes 7 to 11 in a hundred longer, on an RTX 4090 at 2560x1440 0.2 ms, and the processor needs 0.2 to 0.4 ms more for a frame.
- **No more flashes around the Battle Mage.** While walking with Purgatory the light around the hero burnt for a frame like a bonfire three times as wide. The game's list of lights does not say whose a light is; the engine took the one nearest to the middle of the picture for the hero's, and now and then the ring of fire at the feet was nearer. It now looks at the hero's feet, and for a light as wide as the game makes the hero's. The flames left behind at every step share their light: they burnt the sand white.
- **Water mirrors thin things as they are.** Under ropes, beams and masts there were rows of thin lines, like a comb, above all on weaker cards.
- **Drawings closer to the original.** 522 of the drawings that were made anew still had something in them that the game of 2004 never had: a hollow in a boulder of the desert, a ray of light on a rock, a torn beam in a stable. All of them were looked at one by one and put right. Where such a thing had been taken away, a faint trace of it could stay on a smooth wall, straw or cracks that one could just make out: that is gone too, from more than 1,500 drawings. Almost five thousand drawings and 512 sheets of ground lose small specks of another colour, and in 814 drawings the thin lines are back that had been smoothed away: bars, edges in the light, rows of tiles. Along the cut between two pieces there is no row of light and dark dots any more.
- **A tree's shadow has the shape of the tree**: its trunk, its crown with the edge of leaves and some light between them, as tall as the tree that stands there. It was a patch without a shape.
- **Weather.** A thunderstorm comes out of black clouds, and a blizzard drives its snow harder. Puddles dry in 75 seconds instead of 120, fog no longer melts the snow under it and has no dark spots any more between the trunks of the swamps, and with a clear sky the snow takes a minute and a half to go.
- **Steps.** A foot in the water throws a ring and thin drops, no longer something like snow, and inside a house nobody throws up snow or water.
- **The signs over people's heads** have a soft dark edge, as the names have: on snow a quest could be missed.
- **Lit windows and lamps agree.** At night a house without a lamp in it is dark; one that has any keeps a low light in one window at least.
- **Rooms with many candles** are no longer glaring: from the third on they share their light.
- **If the graphics card stops**, the game saves by itself before it closes, under the first free number and never over a game of yours, and the message says so. The next time it goes easier on the card, in two steps, before it offers Direct3D 9.
- **If the game closes by itself**, the file that *Help* prepares now says which error it closed with, what Windows noted about it, and whether Defender took something away from the game's folder.
- **The launcher notices a game that closes at once.** If it was over before its window came up, the launcher waited two minutes before it said anything; now it takes six seconds.
- When Windows asks once more whether the game may use the network, that is for the copy: say yes if you play with others.

## 0.9.5, beta

Only the launcher; the game is the same in all four ways to play.

- **Other editions of the game.** Up to 0.9.4.2 the launcher knew two programs of Sacred Gold by the date inside them, the English one and the German one, and refused all the others: whoever had the French or the Russian edition from GOG was told that the folder would not do, however often they showed it. Now it looks into a program it does not know for the 137 pieces of code that the engine needs. If they are all there, the mod can be installed. Those two editions should pass; I do not have them, so I could not try.
- **When the `Sacred.exe` in the folder will not do**, the launcher says whose it is and what to do about it: have Steam or GOG Galaxy verify the files, put the game's own program back where PureHD's has taken its place, give the original its name back.
- **Search again** looks in the open folder first, then in the usual places, then through every disk. Before, it always came back to the first `Sacred.exe` it met, even when that one would not do.
- **A newer launcher** is now offered also to whoever is stopped because the game is not found or not recognised.
- The file that *Help* prepares says which program is in the folder, and the names and sizes of the programs and libraries beside it.
- Opening the launcher and closing it again leaves nothing on the computer; before, a small file with the news could stay.

## 0.9.4.2, beta

The same in every way to play:

- **Four ways to play.** Vanilla with nothing else, Vanilla with your own mods, Sacra Ancaria, and Sacra Ancaria with your own mods. Choose in the launcher; each keeps its own saved games. In the two without mods the files of other mods stay where they are, but the game does not see them. What was called Nuova Ancaria is now Sacra Ancaria.
- **Giants, gargoyles, harpies and other large monsters** are as fine as the rest on weaker cards too. Models with more than 59 bones were left to the processor, and looked coarse wherever the light is drawn at half the size.
- **Half the download.** The pictures of objects and characters are kept the way graphics cards read them (BC7), so they take half the space on the disk, a quarter of the memory of the card, and look the same: the median difference is 43 dB. The ground stays as it was. This update brings the whole world again, 8.5 GB instead of 18.8, and takes the old files away: about 11 GB of your disk are free again.
- **The game could close by itself after many loads.** The tables in which the graphics card finds its pictures grew while the card was reading them. They are now as large as they need to be from the start, and a picture there is no room for is left out instead of ending the game. A few more ways for the game to stop, found by reading all of the code, are gone too, and it starts again on versions of Windows 10 older than 2004.
- **Leaving the game** no longer ends in a crash that nobody saw. Up to 0.9.4.1 Windows noted an error each time, and a file of 170 KB with a name like `-20261225-234420.dmp` stayed in the root of the disk the game is on. The launcher takes those files away.
- **Weather on a key.** Shift+F10 goes from one to the next: snow, rain, a thunderstorm, a blizzard, fog, a clear sky, and the game's own weather again. Each is there within seconds, a small line says which, and nothing of it is written into your saved games. The game's own rain sound, too soft to be heard, is played as loud as it rains (`RainSound` under `[Render]`).
- **Snow** also settles on chests, barrels, signposts, shoulders and backs, and whitens the small map. It covers the whole of a roof now: where another house stood behind it, part of the thatch or the tiles was left bare, with a straight edge. It stays out of the rooms of the houses that open, and is there again as soon as a saved game is loaded. Things you can pick up stay bare, and the ivy on a wall only catches a dusting.
- **Houses that open**: when you go in, the roofs around you keep their snow. That was the known fault of the last version. What hides your hero fades gently, by day and by night, without the circle.
- **Colours** closer to the game's own: sunrise and sunset are less orange, grass and leaves stay green under a low sun, candles and street lamps dazzle less. At night there are only a few fireflies. Underground the light of a lamp no longer ends in a straight line where one piece of a wall meets the next, and the blue crystals no longer burn the floor under them white.
- **The wide shade of the sky**: at the foot of the houses, between them, under the eaves and behind fences the light grows gently dimmer. It costs 0.05 ms on an RTX 4090; weak cards go without it. `SkyShade=0` under `[Render]` brings the pictures of before back, to the last point.
- **The world map** zooms with the wheel, the names of the quests are read whole near its edges too, and the thin blue lines between its pieces are gone.
- **The pointer** is always there. A controller, a wheel or a make-believe pad whose stick does not rest in its middle no longer takes the mouse away, and where Windows shows no pointer the game draws one. In the options the first click counts, and the volume changes while you move it.
- **Words you can read**: the names of things on the ground lie over the light, with a thin dark edge, and can be read on snow, on sand and at night. The letters g, p, q and y have their tails whole, which the game cuts off, and a text that brings a colon of its own gets no second one. The titles have the accented letters of Italian, French and Spanish, which the game's own font lacks. The star over a hiding place is as large on a big screen as it was meant to be.
- **The world**: the last 2,300 pictures are repainted, and 12,000 more are mended: too bright, too dark, too grainy, or with something in them that the original does not have.
- **People, monsters, armour and weapons are touched up**: a little more detail in fur, scales, leather and metal, in 1,919 pictures. It is a fine touch, which shows from very close: at the usual distance the game's own pictures were already finer than the screen can show. The shapes of the models are untouched, and at the size the game had them the new pictures stay close to the old ones: the same faces, the same colours. Where the old one was plain, the new one is plain too: a rivet or a sign that was never there was taken out again.
- The smoke of the chimneys and the water no longer jump at six in the morning and in the evening.
- The launcher stays open and in its place, while you play and afterwards too, says F10 for the light, and closes nothing you did not ask for. If its diary is lost, the files you had before are still yours and still come back with *Remove*. A newer version of a mod keeps all of its files when the older one, which goes off, has some of the same; those that were missing come back by themselves.

Only in Sacra Ancaria:

- **The mounts** are heard: each foot as it comes down, by what it comes down on, and each beast with a voice of its own. They leave their own prints in the snow, except Scarabronzo, which flies. Climbing up and getting off goes to the saddle of the beast, not to where a horse has it. Loading a game while riding no longer closes the game. `MountSounds=0` and `MountSaddle=0` under `[Render]` turn it off.
- **Crowded towns**: those who walk about come out of their own door and go back in at evening, nobody walks through walls, fences or other people any more, and the torches of the guards burn.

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
