// What the game does on a key, as the rows of the options' second page say it (options_page.cpp). In the page's order of languages: English, Italian, German,
// French, Spanish, Polish, Hungarian, Russian, Czech, Portuguese, Japanese. {}: the number.
#define WEAPON "Weapon {}", "Arma {}", "Waffe {}", "Arme {}", "Arma {}", "Broń {}", "{}. fegyver", "Оружие {}", "Zbraň {}", "Arma {}", "武器{}"
#define ART "Combat art {}", "Arte {}", "Kampfkunst {}", "Art de combat {}", "Arte {}", "Sztuka walki {}", "{}. harcművészet", "Приём {}", "Bojové umění {}", "Arte {}", "戦技{}"
    struct Does
    {
        uint8_t key;        // the game's own
        int number;
        const char* name[11];
    };
    constexpr Does kDoes[2][15] = {
        {
            {'1', 1, {WEAPON}}, {'2', 2, {WEAPON}}, {'3', 3, {WEAPON}}, {'4', 4, {WEAPON}}, {'5', 5, {WEAPON}},
            {'6', 1, {ART}}, {'7', 2, {ART}}, {'8', 3, {ART}}, {'9', 4, {ART}}, {'0', 5, {ART}},
            {VK_SPACE, 0, {"Healing potion", "Pozione curativa", "Heiltrank", "Potion de soin", "Poción curativa", "Mikstura lecznicza", "Gyógyital", "Лечебное зелье", "Léčivý lektvar", "Poção de cura", "回復薬"}},
            {'Q', 0, {"Potion of Undead Death", "Pozione contro i non morti", "Trank des Untotentods", "Potion contre les morts-vivants", "Poción contra no-muertos", "Mikstura na nieumarłych",
                "Élőholtak elleni ital", "Зелье против нежити", "Lektvar proti nemrtvým", "Poção contra mortos-vivos", "不死者の薬"}},
            {'W', 0, {"Potion of the Mentor", "Pozione del maestro", "Trank des Mentors", "Potion du mentor", "Poción del mentor", "Mikstura mentora", "A mentor itala", "Зелье наставника", "Lektvar mentora",
                "Poção do mentor", "師の薬"}},
            {'E', 0, {"Antidote", "Antidoto", "Gegengift", "Antidote", "Antídoto", "Odtrutka", "Ellenméreg", "Противоядие", "Protijed", "Antídoto", "解毒薬"}},
            {'R', 0, {"Potion of Concentration", "Pozione di concentrazione", "Trank der Konzentration", "Potion de concentration", "Poción de concentración", "Mikstura koncentracji", "A koncentráció itala",
                "Зелье сосредоточения", "Lektvar soustředění", "Poção de concentração", "集中の薬"}},
        },
        {
            {'B', 0, {"Heal the companions", "Cura i compagni", "Begleiter heilen", "Soigner les compagnons", "Curar a los compañeros", "Ulecz towarzyszy", "Társak gyógyítása", "Лечить спутников", "Vyléčit společníky",
                "Curar os companheiros", "仲間を回復"}},
            {'A', 0, {"Pick up everything near", "Raccogli tutto intorno", "Alles aufheben", "Tout ramasser", "Recogerlo todo", "Zbierz wszystko", "Minden felszedése", "Собрать всё вокруг", "Sebrat vše kolem",
                "Apanhar tudo", "まわりを全部拾う"}},
            {'I', 0, {"Inventory", "Inventario", "Inventar", "Inventaire", "Inventario", "Ekwipunek", "Felszerelés", "Инвентарь", "Inventář", "Inventário", "持ち物"}},
            {'F', 0, {"Combat arts", "Arti di combattimento", "Kampfkünste", "Arts de combat", "Artes de combate", "Sztuki walki", "Harcművészetek", "Боевые приёмы", "Bojová umění", "Artes de combate", "戦技"}},
            {'C', 0, {"Combos", "Combo", "Kombos", "Combos", "Combos", "Kombinacje", "Kombók", "Комбинации", "Komba", "Combos", "コンボ"}},
            {'L', 0, {"Log book", "Diario", "Logbuch", "Journal", "Diario", "Dziennik", "Napló", "Дневник", "Deník", "Diário", "日誌"}},
            {'M', 0, {"World map", "Mappa del mondo", "Weltkarte", "Carte du monde", "Mapa del mundo", "Mapa świata", "Világtérkép", "Карта мира", "Mapa světa", "Mapa do mundo", "世界地図"}},
            {VK_TAB, 0, {"Map over the game", "Mappa sopra il gioco", "Karte über dem Spiel", "Carte sur le jeu", "Mapa sobre el juego", "Mapa na ekranie", "Térkép a játék fölött", "Карта поверх игры", "Mapa přes hru",
                "Mapa sobre o jogo", "重ねた地図"}},
            {'N', 0, {"Party", "Gruppo", "Gruppe", "Groupe", "Grupo", "Drużyna", "Csapat", "Отряд", "Družina", "Grupo", "パーティー"}},
            {'H', 0, {"Help", "Aiuto", "Hilfe", "Aide", "Ayuda", "Pomoc", "Súgó", "Помощь", "Nápověda", "Ajuda", "ヘルプ"}},
            {'O', 0, {"Options", "Opzioni", "Optionen", "Options", "Opciones", "Opcje", "Beállítások", "Настройки", "Nastavení", "Opções", "オプション"}},
            {'S', 0, {"Save", "Salva", "Speichern", "Sauvegarder", "Guardar", "Zapisz", "Mentés", "Сохранить", "Uložit", "Gravar", "セーブ"}},
            {VK_F9, 0, {"Quick save", "Salvataggio rapido", "Schnellspeichern", "Sauvegarde rapide", "Guardado rápido", "Szybki zapis", "Gyorsmentés", "Быстрое сохранение", "Rychlé uložení", "Gravação rápida",
                "クイックセーブ"}},
            {VK_F8, 0, {"Quick load", "Caricamento rapido", "Schnellladen", "Chargement rapide", "Carga rápida", "Szybkie wczytanie", "Gyorsbetöltés", "Быстрая загрузка", "Rychlé načtení", "Carregamento rápido",
                "クイックロード"}},
            {'P', 0, {"Pause", "Pausa", "Pause", "Pause", "Pausa", "Pauza", "Szünet", "Пауза", "Pauza", "Pausa", "ポーズ"}},
        },
    };
#undef WEAPON
#undef ART

    enum KeyText { KeysButton, KeysFight, KeysGame, KeysTip, KeysPress, KeysNot, KeysBack, Saves, SavesRow, SavesNever, SavesEvery, SavesTip, keyTextCount };
    constexpr const char* kKeyTexts[keyTextCount][11] = {
        {"Keys", "Tasti", "Tasten", "Touches", "Teclas", "Klawisze", "Billentyűk", "Клавиши", "Klávesy", "Teclas", "キー"},
        {"Weapons, arts and potions", "Armi, arti e pozioni", "Waffen, Künste und Tränke", "Armes, arts et potions", "Armas, artes y pociones", "Broń, sztuki i mikstury", "Fegyverek, harcművészet, italok",
            "Оружие, приёмы и зелья", "Zbraně, umění a lektvary", "Armas, artes e poções", "武器・戦技・薬"},
        {"Windows and game", "Finestre e partita", "Fenster und Spiel", "Fenêtres et partie", "Ventanas y partida", "Okna i gra", "Ablakok és játék", "Окна и игра", "Okna a hra", "Janelas e jogo", "ウィンドウとゲーム"},
        {"Click a row, then press the new key: the two keys trade places, so nothing is left without one. The right button gives a row back the key it has in the game.",
            "Clic su una riga, poi premi il tasto nuovo: i due tasti si scambiano, così niente resta senza. Col tasto destro la riga riprende quello che ha nel gioco.",
            "Zeile anklicken, dann die neue Taste drücken: Die beiden Tasten tauschen, so bleibt nichts ohne. Rechtsklick gibt der Zeile ihre Taste aus dem Spiel zurück.",
            "Cliquez sur une ligne puis appuyez sur la nouvelle touche : les deux s'échangent, rien ne reste sans touche. Le clic droit rend à la ligne celle du jeu.",
            "Haz clic en una línea y pulsa la tecla nueva: las dos se intercambian y nada se queda sin tecla. Con el botón derecho la línea recupera la del juego.",
            "Kliknij wiersz i naciśnij nowy klawisz: oba zamienią się miejscami, więc nic nie zostanie bez klawisza. Prawy przycisk przywraca klawisz z gry.",
            "Kattints egy sorra, és nyomd meg az új billentyűt: a kettő helyet cserél, így semmi sem marad nélküle. A jobb gomb visszaadja a játék eredetijét.",
            "Щёлкните строку и нажмите новую клавишу: они поменяются местами, и ничто не останется без клавиши. Правая кнопка возвращает клавишу из игры.",
            "Klikni na řádek a stiskni novou klávesu: obě se prohodí, takže nic nezůstane bez klávesy. Pravé tlačítko vrátí řádku klávesu ze hry.",
            "Clique numa linha e prima a tecla nova: as duas trocam de lugar e nada fica sem tecla. O botão direito devolve à linha a do jogo.",
            "行をクリックして新しいキーを押すと、二つのキーが入れ替わります。右クリックでゲーム本来のキーに戻ります。"},
        {"press a key", "premi un tasto", "Taste drücken", "appuyez…", "pulsa una tecla", "naciśnij klawisz", "nyomj egyet", "нажмите", "stiskni klávesu", "prima uma tecla", "キーを押す"},
        {"That key stays as it is: choose another.", "Quel tasto resta com'è: scegline un altro.", "Diese Taste bleibt, wie sie ist: bitte eine andere.", "Cette touche ne change pas : choisissez-en une autre.",
            "Esa tecla se queda como está: elige otra.", "Ten klawisz zostaje bez zmian: wybierz inny.", "Ez a billentyű marad: válassz másikat.", "Эта клавиша не меняется: выберите другую.",
            "Tahle klávesa zůstává: vyber jinou.", "Essa tecla fica como está: escolha outra.", "このキーは変えられません。別のキーを選んでください。"},
        {"All as in the game", "Tutti come nel gioco", "Alle wie im Spiel", "Toutes comme dans le jeu", "Todas como en el juego", "Wszystkie jak w grze", "Mind, mint a játékban", "Все как в игре", "Všechny jako ve hře",
            "Todas como no jogo", "すべて元に戻す"},
        {"Saving", "Salvataggi", "Speichern", "Sauvegardes", "Partidas guardadas", "Zapisy", "Mentések", "Сохранения", "Ukládání", "Gravações", "セーブ"},
        {"Saves by itself", "Salva da solo", "Speichert selbst", "Sauvegarde seule", "Guarda solo", "Zapisuje sama", "Magától ment", "Сохраняет сама", "Ukládá sama", "Grava sozinho", "自動セーブ"},
        {"never", "mai", "nie", "jamais", "nunca", "nigdy", "soha", "никогда", "nikdy", "nunca", "しない"},
        {"every {} minutes", "ogni {} minuti", "alle {} Minuten", "toutes les {} minutes", "cada {} minutos", "co {} minut", "{} percenként", "каждые {} минут", "každých {} minut", "a cada {} minutos", "{}分ごと"},
        {"As soon as it is quiet: no enemy in sight and the hero stands still. Three savegames of its own in turn, never over one of yours. Not in network games.",
            "Appena è tutto calmo: nessun nemico in vista e l'eroe fermo. Tre salvataggi suoi, a turno, mai sopra uno dei tuoi. Non nelle partite in rete.",
            "Sobald es ruhig ist: kein Feind in Sicht und der Held steht still. Drei eigene Spielstände reihum, nie über einen von dir. Nicht im Netzwerkspiel.",
            "Dès que tout est calme : aucun ennemi en vue et le héros immobile. Trois sauvegardes à elle, à tour de rôle, jamais sur une des vôtres. Pas en réseau.",
            "En cuanto hay calma: ningún enemigo a la vista y el héroe quieto. Tres partidas suyas, por turnos, nunca sobre una tuya. No en las partidas en red.",
            "Gdy tylko jest spokojnie: żadnego wroga w pobliżu, a bohater stoi. Trzy własne zapisy na zmianę, nigdy na twoim. Nie w grze sieciowej.",
            "Amint csend van: nincs ellenség a közelben, és a hős áll. Három saját mentés felváltva, sosem a tiéd helyére. Hálózati játékban nem.",
            "Как только всё спокойно: врагов не видно, герой стоит. Три своих сохранения по очереди, никогда поверх ваших. Не в сетевой игре.",
            "Jakmile je klid: žádný nepřítel v dohledu a hrdina stojí. Tři vlastní uložené hry střídavě, nikdy přes tvou. Ne v síťové hře.",
            "Assim que há calma: nenhum inimigo à vista e o herói parado. Três gravações próprias, à vez, nunca por cima de uma sua. Não em jogos em rede.",
            "敵がいなく、主人公が立ち止まっているときに、専用の三つのセーブに順番に記録します。あなたのセーブは上書きしません。ネットワークでは働きません。"},
    };
