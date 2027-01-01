#pragma once

// [UI] and [UI.Layout] in SacredBild.ini (read by config.cpp).
namespace Config
{
    struct Ui
    {
        // UI canvas: the 1024x768 UI drawn centered. 0 = scale to fit the screen height.
        float scale = 0.0f;
        // ScaleMode=Full: `scale` applies to the menus (start menu, options, ...) too. InGame: in game only, the menus
        // always fit the screen height.
        bool scaleMenus = false;
        // In game, the HUD windows (taskbar, minimap, inventory, ...) are placed on the screen by [UI.Layout] instead
        // of staying in the centered canvas.
        bool anchor = true;
        // [UI.Layout]: where each in-game window's 1024x768 layout goes, as X,Y in 0..4096 of the room the screen
        // leaves around it: 0 = against the left/top edge, 2048 = centered, 4096 = against the right/bottom edge.
        // Windows at the same position keep their 1024x768 arrangement.
        struct Position
        {
            int x, y;
        };
        Position taskbar{2048, 4096};
        Position chat{2048, 4096};
        Position inventory{0, 4096};
        Position equipment{4096, 0};
        Position stats{4096, 0};
        Position minimap{4096, 0};
        Position portraits{0, 0};
        Position shops{0, 0};       // blacksmith, merchant, combat art master, chest, cube, trade
        // The Alt labels (names of items, NPCs and objects, dialog texts) are drawn at their 1024x768 size: this scales
        // them. 0 = by the screen height (1 up to 1080p).
        float labelScale = 0.0f;
        // On the NVRHI backend they are drawn over the light, in hundredths: how dark the box behind them is, and how dark the soft
        // edge round their letters is.
        int labelBand = 75;
        int labelShadow = 80;
        bool linearFilter = true;   // bilinear filtering for the scaled UI instead of the game's point sampling
        // Backend=d3d9 or nvrhi: the game's text drawn at the UI's scale (render/font_shadow.h) instead of stretched.
        bool nativeFonts = true;
        // Ancaria's start page (render/title_page.h) in place of the game's, where its pictures are (ancaria\home.anc).
        bool startPage = true;
        // The same for the other menu screens (render/menu_pages.h): the heroes, the savegames, the options and the network's (ancaria\pagine.anc).
        bool menuPages = true;
        // The world map over the whole screen (render/world_map.h), where its painting is (ancaria\\mappa.anc).
        bool worldMap = true;
        // The map over the world (Tab) as a map maker would have drawn it, ink and washes on paper (ff.hlsl's inInk); 0: the game's pictures as they are.
        bool mapInk = true;
        // Ancaria's windows in the place of the game's backpack, sheet, arts, book, merchant and chest (ui/panels), where their pictures are (ancaria\\finestre.anc).
        bool panels = true;
        // With them: beside the hero's portrait the arts of his that last, each with the seconds that are left of it.
        bool lasting = true;
        // The windows of ours with the game's own cards for things. While Shift is held it is the other way round.
        bool oldCards = false;
        // And at the left of the screen the quests that are open (ui/panels/quests.h). For GameFiles::adds, which says where this counts at all.
        int quests = -1;
        bool questsFolded = false;  // to a disc with a book on it: written when it is clicked on
        // The small map at the top right (ui/panels/small_map.h), where its pictures are (ancaria\\minimappa.anc), and which of five reaches it has: written when the
        // wheel changes it. As `quests`.
        int smallMap = -1, smallMapStep = 2;
        // The player may put every piece of the interface where he likes (ui/panels/arrange.h). As `quests`.
        int arrange = -1;
        // The book of beasts (ui/panels/codex.h) and what the hero gains by knowing them (game/bestiary.h). As `quests`.
        int bestiary = -1;
        // [UI] Voices, with the people of the towns ([Render] Crowd): what they say now and then, over their heads (ui/voices.h).
        bool voices = true;
        // Ancaria's options in the place of the game's (ui/options_page.h): needs menuPages.
        bool optionsPage = true;
        // Ancaria's page of the savegames in the place of the game's window (ui/saves_page.h): needs menuPages.
        bool savesPage = true;
        // Ancaria's choice of the hero in the place of the game's window (ui/heroes_page.h): needs menuPages and ancaria\\eroi.anc. As `quests`.
        int heroesPage = -1;
        // Ancaria's films (ancaria\\film, game/film.h) in the place of the game's.
        bool films = true;
        // The two logos the game opens with drawn live (ddrawrhi/apertura.h) over their films' sound, where their pictures are
        // (ancaria\film.anc).
        bool openingLogos = true;
        // The pointer shown by Windows, at the screen's rate (ui/pointer.h), where the packs have its picture. 0: drawn with the frame.
        bool hardwareCursor = true;
    };
    inline Ui ui;
}
