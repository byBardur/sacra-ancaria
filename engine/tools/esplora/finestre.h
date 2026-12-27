#pragma once
#include "ui/panels/facts.h"

#include <windows.h>
#include <ddraw.h>
#include <d3d.h>

#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

// Ancaria's windows (src/bild/ui/panels) without the game: a hero read from a file, the things he carries as pictures, a photo of the game below.
namespace Finestre
{
    // --finestre=SCENE[;SCENE...]: each a list of KEY=VALUE joined by "&":
    //   p=zaino|arti|mercante|abilita|libroarti|nulla    what is open
    //   o=ID  ab=ID  ar=ID  add=PLACE  nuova=1    what the mouse is on: a thing, a skill, an art, a place on the hero, "new skill"
    //   f=1..5  q=WORDS                           the filter, the search
    //   l=it|en|...                               the language: ANCARIA_PROVA\prova_dati_<l>.txt
    //   otto=1                                    a hero with eight skills
    //   classe=1..9&sa=ART:LEVEL:MORE,...         another class and what arts it can do, some levels of them out of things
    //   runa=ART                                  a rune of this art in the backpack
    //   p=scegli&ab=ID                            a new skill is picked in the game's own list, as in its photo n_nuova_abilita
    //   scala=1.4                                 the interface as [UI] Scale has it, smaller than what fits
    //   posti=1..5                                how many places for weapons and arts the bar of the game has
    // ANCARIA_PROVA: the folder with those files, prova.anc and prova.txt (agenti\finestre\strumenti: dati_piano.py, pacco.py prova).
    struct Tools
    {
        std::function<void()> present;
        std::function<bool(const std::string& file)> save;
    };
    // OUT.bmp, or OUT_1.bmp ... if there are more scenes. False: something is missing; it says what.
    bool photos(IDirect3DDevice7* device, int w, int h, const std::string& scenes, const std::string& photo, const Tools& tools);

    // The hero of those files and where his things lie (regia.h, memoria.h); null: there is none.
    struct Lying
    {
        uint32_t id;
        int where, column, row;     // where: 0 his backpack, 1 the chest, 2 the merchant's stall, 3 on him: column is the Place
        std::wstring label;         // as the game writes it, with its codes
    };
    Panels::Source* hero(const std::string& language, std::vector<Lying>& lying);
    const std::wstring& horseLabel(int which);      // 0 his own, 1 one that is for sale

    // Of an art: its record in the game's tables, the numbers of its label at a level as the game writes them, and what ours are to be before that label was seen
    // and after. `named`: the label's word for it is known, else its numbers have to tell which it is, and that takes those of two levels.
    struct ArtLine : Panels::Line
    {
        bool named = true;
    };
    const std::vector<uint8_t>& artRecord(int art);
    const std::wstring& artLabel(int art, int level);
    std::vector<ArtLine> artNumbers(int art, int level, bool heard);
    // What a hero of this class adds to the four kinds of damage, first of his weapons and then of his spells.
    const std::array<float, 8>& adds(int kind);
}
