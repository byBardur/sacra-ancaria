#include "ui/panels/words.h"

namespace Panels
{
    namespace
    {
        constexpr int kLanguages = 11;
        int g_language = 0;

        // English, Italian, German, French, Spanish, Polish, Hungarian, Russian, Czech, Portuguese, Japanese.
        constexpr const wchar_t* kWords[static_cast<size_t>(Word::count)][kLanguages] = {
            {L"sort", L"ordina", L"ordnen", L"trier", L"ordenar", L"uporządkuj", L"rendezés", L"разложить", L"seřadit", L"ordenar", L"整理"},
            {L"search", L"cerca", L"suchen", L"chercher", L"buscar", L"szukaj", L"keresés", L"поиск", L"hledat", L"procurar", L"検索"},
            {L"weapons", L"armi", L"Waffen", L"armes", L"armas", L"broń", L"fegyverek", L"оружие", L"zbraně", L"armas", L"武器"},
            {L"armor", L"armature", L"Rüstung", L"armures", L"armaduras", L"zbroje", L"páncélok", L"доспехи", L"zbroj", L"armaduras", L"防具"},
            {L"jewels", L"gioielli", L"Schmuck", L"bijoux", L"joyas", L"biżuteria", L"ékszerek", L"украшения", L"šperky", L"joias", L"装飾品"},
            {L"potions", L"pozioni", L"Tränke", L"potions", L"pociones", L"mikstury", L"italok", L"зелья", L"lektvary", L"poções", L"薬"},
            {L"runes", L"rune", L"Runen", L"runes", L"runas", L"runy", L"rúnák", L"руны", L"runy", L"runas", L"ルーン"},

            {L"In the backpack", L"Nello zaino", L"Im Rucksack", L"Dans le sac", L"En la mochila", L"W plecaku", L"A hátizsákban", L"В рюкзаке", L"V batohu", L"Na mochila",
                L"バックパック"},
            {L"In the chest", L"Nel baule", L"In der Truhe", L"Dans le coffre", L"En el cofre", L"W skrzyni", L"A ládában", L"В сундуке", L"V truhle", L"No baú", L"収納箱"},
            {L"For sale", L"In vendita", L"Zum Verkauf", L"À vendre", L"En venta", L"Na sprzedaż", L"Eladó", L"На продажу", L"Na prodej", L"À venda", L"販売中"},
            {L"Equipped", L"Addosso", L"Angelegt", L"Équipé", L"Equipado", L"Założone", L"Viselve", L"Надето", L"Nasazeno", L"Equipado", L"装備中"},
            {L"nothing worn here", L"qui non porti niente", L"hier ist nichts angelegt", L"rien de porté ici", L"aquí no llevas nada", L"nic tu nie nosisz", L"itt nem viselsz semmit",
                L"здесь ничего не надето", L"zde nic nemáš", L"nada equipado aqui", L"何も装備していない"},
            {L"Free slots", L"Fori liberi", L"Freie Sockel", L"Emplacements libres", L"Huecos libres", L"Wolne gniazda", L"Szabad foglalatok", L"Свободные гнёзда", L"Volné patice",
                L"Encaixes livres", L"空きソケット"},
            {L"In its slots", L"Nei suoi fori", L"In den Sockeln", L"Dans ses emplacements", L"En sus huecos", L"W gniazdach", L"A foglalatokban", L"В гнёздах", L"V paticích",
                L"Nos encaixes", L"ソケットの中"},
            {L"of its own", L"di base", L"Grundwert", L"de base", L"de base", L"własna", L"alapérték", L"базовая", L"základní", L"de base", L"基本値"},
            {L"If you sell it: %1", L"Se lo vendi: %1", L"Beim Verkauf: %1", L"Si tu le vends : %1", L"Si lo vendes: %1", L"Przy sprzedaży: %1", L"Ha eladod: %1",
                L"Если продать: %1", L"Při prodeji: %1", L"Se venderes: %1", L"売値：%1"},
            {L"worth %1", L"vale %1", L"Wert %1", L"valeur %1", L"vale %1", L"wartość %1", L"értéke %1", L"стоимость %1", L"hodnota %1", L"vale %1", L"価値 %1"},
            {L"your gold", L"il tuo oro", L"dein Gold", L"ton or", L"tu oro", L"twoje złoto", L"aranyad", L"твоё золото", L"tvoje zlato", L"o teu ouro", L"所持金"},
            {L"you have %1: %2 left", L"hai %1: ti restano %2", L"du hast %1: %2 bleiben", L"tu as %1 : il te reste %2", L"tienes %1: te quedan %2", L"masz %1: zostanie %2",
                L"van %1: marad %2", L"у тебя %1: останется %2", L"máš %1: zbude %2", L"tens %1: sobram %2", L"所持金 %1：残り %2"},
            {L"you have %1: %2 short", L"hai %1: ti mancano %2", L"du hast %1: %2 fehlen", L"tu as %1 : il te manque %2", L"tienes %1: te faltan %2", L"masz %1: brakuje %2",
                L"van %1: hiányzik %2", L"у тебя %1: не хватает %2", L"máš %1: chybí %2", L"tens %1: faltam %2", L"所持金 %1：あと %2 不足"},
            {L"Right-click: buy it at once.", L"Tasto destro: lo compri subito.", L"Rechtsklick: sofort kaufen.", L"Clic droit : tu l'achètes aussitôt.",
                L"Clic derecho: lo compras al momento.", L"Prawy przycisk: kupujesz od razu.", L"Jobb gomb: azonnal megveszed.", L"Правая кнопка: купить сразу.",
                L"Pravé tlačítko: koupíš ihned.", L"Botão direito: compras logo.", L"右クリック：すぐに購入"},
            {L"You don't have enough gold now.", L"Adesso l'oro non ti basta.", L"Dein Gold reicht gerade nicht.", L"Tu n'as pas assez d'or pour l'instant.", L"Ahora no te llega el oro.",
                L"Na razie masz za mało złota.", L"Most nincs elég aranyad.", L"Сейчас золота не хватает.", L"Teď nemáš dost zlata.", L"Agora o ouro não chega.", L"今は金が足りない"},
            {L"Right-click: put it on.", L"Tasto destro: lo indossi.", L"Rechtsklick: anlegen.", L"Clic droit : tu l'enfiles.", L"Clic derecho: te lo pones.", L"Prawy przycisk: zakładasz.",
                L"Jobb gomb: felveszed.", L"Правая кнопка: надеть.", L"Pravé tlačítko: oblékneš.", L"Botão direito: vestes.", L"右クリック：装備する"},
            {L"Right-click: wield it.", L"Tasto destro: lo impugni.", L"Rechtsklick: in die Hand nehmen.", L"Clic droit : tu l'empoignes.", L"Clic derecho: lo empuñas.",
                L"Prawy przycisk: bierzesz do ręki.", L"Jobb gomb: kézbe veszed.", L"Правая кнопка: взять в руки.", L"Pravé tlačítko: vezmeš do ruky.", L"Botão direito: empunhas.",
                L"右クリック：手に持つ"},
            {L"Right-click: put it on your mount.", L"Tasto destro: lo metti alla cavalcatura.", L"Rechtsklick: dem Reittier anlegen.", L"Clic droit : tu en équipes ta monture.",
                L"Clic derecho: se lo pones a tu montura.", L"Prawy przycisk: zakładasz wierzchowcowi.", L"Jobb gomb: ráadod a hátasodra.", L"Правая кнопка: надеть на скакуна.",
                L"Pravé tlačítko: nasadíš svému oři.", L"Botão direito: pões na montada.", L"右クリック：乗騎に着ける"},
            {L"Your hero can't use it.", L"Il tuo eroe non può usarlo.", L"Dein Held kann das nicht benutzen.", L"Ton héros ne peut pas s'en servir.", L"Tu héroe no puede usarlo.",
                L"Twój bohater nie może tego używać.", L"A hősöd nem használhatja.", L"Твой герой не может это использовать.", L"Tvůj hrdina to nemůže použít.",
                L"O teu herói não o pode usar.", L"このヒーローには使えない"},
            {L"In place of:", L"Al posto di:", L"Statt:", L"À la place de :", L"En lugar de:", L"Zamiast:", L"Ehelyett:", L"Вместо:", L"Místo:", L"Em vez de:", L"付け替えると："},
            {L"Ctrl+click: straight to the exchange.", L"Ctrl+clic: va subito allo scambio.", L"Strg+Klick: direkt zum Tausch.", L"Ctrl+clic : tout droit à l'échange.",
                L"Ctrl+clic: directa al intercambio.", L"Ctrl+klik: od razu do wymiany.", L"Ctrl+kattintás: egyenesen a cserébe.", L"Ctrl+щелчок: сразу на обмен.",
                L"Ctrl+klik: rovnou k výměně.", L"Ctrl+clique: direto para a troca.", L"Ctrl+クリック：そのまま交換へ"},

            {L"now", L"adesso", L"jetzt", L"maintenant", L"ahora", L"teraz", L"most", L"сейчас", L"teď", L"agora", L"今"},
            {L"one more point", L"un punto in più", L"ein Punkt mehr", L"un point de plus", L"un punto más", L"punkt więcej", L"még egy pont", L"ещё одно очко", L"o bod víc",
                L"mais um ponto", L"+1ポイント"},
            {L"at level %1", L"a livello %1", L"auf Stufe %1", L"au niveau %1", L"a nivel %1", L"na poziomie %1", L"%1. szinten", L"на уровне %1", L"na úrovni %1", L"no nível %1",
                L"レベル %1"},
            {L"level %1", L"livello %1", L"Stufe %1", L"niveau %1", L"nivel %1", L"poziom %1", L"%1. szint", L"уровень %1", L"úroveň %1", L"nível %1", L"レベル %1"},
            {L"For you", L"Per te", L"Für dich", L"Pour toi", L"Para ti", L"Dla ciebie", L"Neked", L"Для тебя", L"Pro tebe", L"Para ti", L"自分の値"},
            {L"%1 from %2 to %3", L"%1 da %2 a %3", L"%1 von %2 auf %3", L"%1 de %2 à %3", L"%1 de %2 a %3", L"%1 z %2 na %3", L"%1: %2, majd %3", L"%1 с %2 до %3", L"%1 z %2 na %3",
                L"%1 de %2 para %3", L"%1 %2 から %3 へ"},
            {L"points to spend", L"punti da spendere", L"freie Punkte", L"points à dépenser", L"puntos por gastar", L"punkty do wydania", L"elkölthető pontok", L"свободные очки",
                L"body k rozdělení", L"pontos por gastar", L"残りポイント"},
            {L"click", L"clic su", L"klicke auf", L"clic sur", L"clic en", L"kliknij", L"kattints ide:", L"нажми", L"klikni na", L"clica em", L"クリック："},
            {L"All points are spent.", L"Hai speso tutti i punti.", L"Alle Punkte sind verteilt.", L"Tous les points sont dépensés.", L"Has gastado todos los puntos.", L"Wszystkie punkty wydane.",
                L"Minden pontot elköltöttél.", L"Все очки потрачены.", L"Všechny body jsou rozdělené.", L"Já gastaste todos os pontos.", L"ポイントは使い切った"},
            {L"you can pick one now", L"puoi sceglierne una adesso", L"du kannst jetzt eine wählen", L"tu peux en choisir une", L"puedes elegir una ahora", L"możesz teraz wybrać jedną",
                L"most választhatsz egyet", L"можно выбрать сейчас", L"teď si můžeš jednu vybrat", L"podes escolher uma agora", L"今すぐ一つ選べる"},
            {L"all in the book", L"tutto nel libro", L"alles im Buch", L"tout dans le livre", L"todo en el libro", L"wszystko w księdze", L"minden a könyvben", L"всё в книге", L"vše v knize",
                L"tudo no livro", L"くわしくは本で"},
            {L"Phys. Regen.", L"Rigen. fisica", L"Phys. Regen.", L"Régén. phys.", L"Regen. fís.", L"Regen. fiz.", L"Fiz. regen.", L"Физ. восст.", L"Fyz. regen.", L"Regen. fís.", L"身体回復"},
            {L"Mental Regen.", L"Rigen. mentale", L"Geist. Regen.", L"Régén. ment.", L"Regen. ment.", L"Regen. umysłu", L"Szell. regen.", L"Дух. восст.", L"Duš. regen.", L"Regen. ment.",
                L"精神回復"},
            {L"Next level", L"Prossimo liv.", L"Nächste Stufe", L"Prochain niv.", L"Próx. nivel", L"Nast. poziom", L"Köv. szint", L"След. ур.", L"Další úroveň", L"Próx. nível", L"次のレベル"},
            {L"Arts", L"Arti", L"Künste", L"Arts", L"Artes", L"Sztuki", L"Fogások", L"Приёмы", L"Umění", L"Artes", L"戦技"},
            {L"Resistances", L"Resistenze", L"Resistenz", L"Résistances", L"Resistencias", L"Odporności", L"Ellenállás", L"Стойкость", L"Odolnosti", L"Resistências", L"耐性"},

            {L"attack", L"attacco", L"Angriff", L"attaque", L"ataque", L"atak", L"támadás", L"атака", L"útok", L"ataque", L"攻撃"},
            {L"defense", L"difesa", L"Verteidigung", L"défense", L"defensa", L"obrona", L"védekezés", L"защита", L"obrana", L"defesa", L"防御"},
            {L"damage", L"danno", L"Schaden", L"dégâts", L"daño", L"obrażenia", L"sebzés", L"урон", L"poškození", L"dano", L"ダメージ"},
            {L"weapon damage", L"danno con le armi", L"Waffenschaden", L"dégâts des armes", L"daño con armas", L"obrażenia broni", L"fegyversebzés", L"урон оружия", L"poškození zbraní",
                L"dano com armas", L"武器ダメージ"},
            {L"spell damage", L"danno degli incantesimi", L"Zauberschaden", L"dégâts des sorts", L"daño de hechizos", L"obrażenia czarów", L"varázssebzés", L"урон заклинаний",
                L"poškození kouzel", L"dano dos feitiços", L"呪文ダメージ"},
            {L"spell recharge", L"ricarica degli incantesimi", L"Zauberregeneration", L"recharge des sorts", L"recarga de hechizos", L"ładowanie czarów", L"varázslatok töltődése",
                L"перезарядка заклинаний", L"dobíjení kouzel", L"recarga dos feitiços", L"呪文の回復"},
            {L"recharge of hits and shots", L"ricarica dei colpi", L"Regeneration der Künste", L"recharge des coups", L"recarga de los golpes", L"ładowanie ciosów", L"fogások töltődése",
                L"перезарядка приёмов", L"dobíjení úderů", L"recarga dos golpes", L"戦技の回復"},
            {L"recharge of these spells", L"ricarica di questi incantesimi", L"Regeneration dieser Zauber", L"recharge de ces sorts", L"recarga de estos hechizos", L"ładowanie tych czarów",
                L"e varázslatok töltődése", L"перезарядка этих чар", L"dobíjení těchto kouzel", L"recarga destes feitiços", L"この呪文の回復"},
            {L"speed", L"velocità", L"Tempo", L"vitesse", L"velocidad", L"szybkość", L"sebesség", L"скорость", L"rychlost", L"velocidade", L"速度"},
            {L"health", L"vita", L"Gesundheit", L"santé", L"salud", L"zdrowie", L"életerő", L"здоровье", L"zdraví", L"saúde", L"体力"},
            {L"healing", L"guarigione", L"Heilung", L"guérison", L"curación", L"leczenie", L"gyógyulás", L"лечение", L"léčení", L"cura", L"自然回復"},
            {L"physical protection", L"protezione fisica", L"physischer Schutz", L"protection physique", L"protección física", L"ochrona fizyczna", L"fizikai védelem", L"физическая защита",
                L"fyzická ochrana", L"proteção física", L"物理防御"},
            {L"fire, magic, poison", L"fuoco, magia, veleno", L"Feuer, Magie, Gift", L"feu, magie, poison", L"fuego, magia, veneno", L"ogień, magia, trucizna", L"tűz, mágia, méreg",
                L"огонь, магия, яд", L"oheň, magie, jed", L"fogo, magia, veneno", L"火・魔法・毒"},
            {L"defense with a shield", L"difesa con lo scudo", L"Verteidigung mit Schild", L"défense avec bouclier", L"defensa con escudo", L"obrona z tarczą", L"védekezés pajzzsal",
                L"защита со щитом", L"obrana se štítem", L"defesa com escudo", L"盾での防御"},
            {L"casting speed", L"velocità di lancio", L"Zaubertempo", L"vitesse d'incantation", L"velocidad de lanzamiento", L"szybkość rzucania", L"varázslás sebessége",
                L"скорость чтения", L"rychlost kouzlení", L"velocidade de lançamento", L"詠唱速度"},
            {L"recharge of these arts", L"ricarica di queste arti", L"Regeneration dieser Künste", L"recharge de ces arts", L"recarga de estas artes", L"ładowanie tych sztuk",
                L"e képességek töltődése", L"перезарядка искусств", L"dobíjení těchto umění", L"recarga destas artes", L"この技の回復"},
            {L"speed of these arts", L"velocità di queste arti", L"Tempo dieser Künste", L"vitesse de ces arts", L"velocidad de estas artes", L"szybkość tych sztuk",
                L"e képességek sebessége", L"скорость искусств", L"rychlost těchto umění", L"velocidade destas artes", L"この技の速度"},
            {L"trap damage", L"danno delle trappole", L"Fallenschaden", L"dégâts des pièges", L"daño de las trampas", L"obrażenia pułapek", L"csapdák sebzése", L"урон ловушек",
                L"poškození pastí", L"dano das armadilhas", L"罠のダメージ"},
            {L"harm from the sun", L"danno del sole", L"Sonnenschaden", L"dégâts du soleil", L"daño del sol", L"obrażenia od słońca", L"a nap sebzése", L"урон от солнца",
                L"poškození sluncem", L"dano do sol", L"日光のダメージ"},
            {L"price you pay", L"prezzo d'acquisto", L"Kaufpreis", L"prix d'achat", L"precio de compra", L"cena zakupu", L"vételár", L"цена покупки", L"nákupní cena", L"preço de compra",
                L"購入価格"},
            {L"quality of the goods", L"qualità delle merci", L"Güte der Waren", L"qualité des marchandises", L"calidad del género", L"jakość towarów", L"az áru minősége",
                L"качество товаров", L"kvalita zboží", L"qualidade das mercadorias", L"品揃えの質"},
            {L"attack in the saddle", L"attacco a cavallo", L"Angriff zu Pferd", L"attaque à cheval", L"ataque a caballo", L"atak w siodle", L"támadás lóháton", L"атака верхом",
                L"útok ze sedla", L"ataque a cavalo", L"騎乗時の攻撃"},
            {L"highest horse level", L"livello massimo del cavallo", L"höchste Pferdestufe", L"niveau maximal du cheval", L"nivel máximo del caballo", L"najwyższy poziom konia",
                L"a ló legnagyobb szintje", L"высший уровень коня", L"nejvyšší úroveň koně", L"nível máximo do cavalo", L"馬の最大レベル"},
            {L"chance with the strong", L"probabilità coi più forti", L"Chance bei Starken", L"chances face aux forts", L"prob. con los fuertes", L"szansa wobec silnych",
                L"esély az erősek ellen", L"шанс против сильных", L"šance u silných", L"prob. com os fortes", L"強敵への確率"},
            {L"chance with the weak", L"probabilità coi più deboli", L"Chance bei Schwachen", L"chances face aux faibles", L"prob. con los débiles", L"szansa wobec słabych",
                L"esély a gyengék ellen", L"шанс против слабых", L"šance u slabých", L"prob. com os fracos", L"弱敵への確率"},
            {L"highest item level", L"livello massimo dell'oggetto", L"höchste Gegenstandsstufe", L"niveau maximal de l'objet", L"nivel máximo del objeto", L"najwyższy poziom rzeczy",
                L"a tárgy legnagyobb szintje", L"высший уровень вещи", L"nejvyšší úroveň věci", L"nível máximo do objeto", L"品物の最大レベル"},
            {L"cost beside a smith's", L"costo rispetto al fabbro", L"Aufpreis zum Schmied", L"coût face au forgeron", L"coste frente al herrero", L"koszt wobec kowala",
                L"ár a kovácséhoz képest", L"цена против кузнеца", L"cena oproti kováři", L"custo face ao ferreiro", L"鍛冶屋と比べた費用"},
            {L"better forging at level", L"forgia migliore al livello", L"bessere Schmiede ab Stufe", L"meilleure forge au niveau", L"mejor forja en el nivel", L"lepsza kuźnia od poziomu",
                L"jobb kovácsolás e szinttől", L"лучшая ковка с уровня", L"lepší kování od úrovně", L"melhor forja no nível", L"鍛造が良くなるレベル"},

            {L"rune in pack", L"hai la runa", L"Rune dabei", L"rune en sac", L"tienes la runa", L"masz runę", L"van rúnád", L"есть руна", L"máš runu", L"tens a runa", L"ルーンあり"},
            {L"if you read the rune", L"se leggi la runa", L"liest du die Rune", L"si tu lis la rune", L"si lees la runa", L"gdy czytasz runę", L"ha olvasod a rúnát", L"если прочесть руну",
                L"když runu přečteš", L"se leres a runa", L"ルーンを読むと"},
            {L"if you socket it", L"se la incastoni", L"wenn du sie einsetzt", L"si tu la sertis", L"si la engarzas", L"po osadzeniu", L"ha befoglalod", L"если вставить", L"po zasazení",
                L"se a encaixares", L"はめ込むと"},
            {L"with one rune", L"con una runa", L"mit einer Rune", L"avec une rune", L"con una runa", L"z jedną runą", L"egy rúnával", L"с одной руной", L"s jednou runou", L"com uma runa",
                L"ルーン1個"},
            {L"with two", L"con due", L"mit zwei", L"avec deux", L"con dos", L"z dwiema", L"kettővel", L"с двумя", L"se dvěma", L"com duas", L"2個"},
            {L"with three", L"con tre", L"mit drei", L"avec trois", L"con tres", L"z trzema", L"hárommal", L"с тремя", L"se třemi", L"com três", L"3個"},
            {L"Recharge", L"Ricarica", L"Regeneration", L"Recharge", L"Recarga", L"Ładowanie", L"Töltődés", L"Перезарядка", L"Dobíjení", L"Recarga", L"回復"},
            {L"Also", L"In più", L"Dazu", L"En plus", L"Además", L"Ponadto", L"Továbbá", L"Ещё", L"Navíc", L"E ainda", L"追加"},
            {L"att. & def.", L"att. e dif.", L"Angr. u. Vert.", L"att. et déf.", L"at. y def.", L"atak i obr.", L"tám. és véd.", L"атака и защ.", L"útok a obr.", L"at. e def.", L"攻撃と防御"},
            {L"resistances", L"resistenze", L"Resistenzen", L"résistances", L"resistencias", L"odporności", L"ellenállások", L"стойкость", L"odolnosti", L"resistências", L"全耐性"},
            {L"You carry one of its runes.", L"Hai una sua runa nello zaino.", L"Du hast eine Rune davon dabei.", L"Tu as une de ses runes dans le sac.", L"Llevas una de sus runas.",
                L"Masz w plecaku jej runę.", L"Van hozzá rúna a hátizsákodban.", L"Её руна лежит в рюкзаке.", L"V batohu máš její runu.", L"Tens uma runa dela na mochila.",
                L"この戦技のルーンを持っている"},
            {L"Free slots in what you wear: %1.", L"Fori liberi in quello che indossi: %1.", L"Freie Sockel in deiner Ausrüstung: %1.", L"Emplacements libres sur toi : %1.",
                L"Huecos libres en lo que llevas: %1.", L"Wolne gniazda w ekwipunku: %1.", L"Szabad foglalatok a felszerelésedben: %1.", L"Свободных гнёзд в снаряжении: %1.",
                L"Volné patice ve výbavě: %1.", L"Encaixes livres no que vestes: %1.", L"装備の空きソケット：%1"},
            {L"You carry none of its runes.", L"Nello zaino non hai sue rune.", L"Du hast keine Rune davon dabei.", L"Tu n'as aucune de ses runes.", L"No llevas ninguna de sus runas.",
                L"Nie masz w plecaku jej run.", L"Nincs hozzá rúnád a hátizsákban.", L"Её рун в рюкзаке нет.", L"V batohu nemáš žádnou její runu.", L"Não tens runas dela na mochila.",
                L"この戦技のルーンは持っていない"},
            {L"You have not learned it yet, but you carry one of its runes.", L"Non l'hai ancora imparata, ma hai una sua runa nello zaino.",
                L"Du kannst sie noch nicht, aber du hast eine Rune davon dabei.", L"Tu ne le connais pas encore, mais tu as une de ses runes.", L"Aún no la has aprendido, pero llevas una de sus runas.",
                L"Jeszcze jej nie znasz, ale masz w plecaku jej runę.", L"Még nem ismered, de van hozzá rúnád.", L"Ты её ещё не знаешь, но её руна у тебя есть.", L"Ještě ji neumíš, ale máš její runu.",
                L"Ainda não a aprendeste, mas tens uma runa dela.", L"まだ習得していないが、ルーンを持っている"},
            {L"You have not learned it yet and you carry none of its runes.", L"Non l'hai ancora imparata e nello zaino non hai sue rune.", L"Du kannst sie noch nicht und hast keine Rune davon dabei.",
                L"Tu ne le connais pas encore et tu n'as aucune de ses runes.", L"Aún no la has aprendido y no llevas ninguna de sus runas.", L"Jeszcze jej nie znasz i nie masz jej run.",
                L"Még nem ismered, és rúnád sincs hozzá.", L"Ты её ещё не знаешь, и её рун у тебя нет.", L"Ještě ji neumíš a nemáš žádnou její runu.", L"Ainda não a aprendeste e não tens runas dela.",
                L"まだ習得しておらず、ルーンもない"},
            {L"Improved by: %1", L"Migliora con: %1", L"Besser durch: %1", L"S'améliore avec : %1", L"Mejora con: %1", L"Co ją wzmacnia: %1", L"Erősíti: %1", L"Усиливают: %1", L"Co ho zlepšuje: %1",
                L"Melhora com: %1", L"強化する能力：%1"},

            {L"Your Skills", L"Le tue abilità", L"Deine Fertigkeiten", L"Tes compétences", L"Tus habilidades", L"Twoje umiejętności", L"Képességeid", L"Твои умения", L"Tvoje dovednosti",
                L"As tuas perícias", L"あなたの能力"},
            {L"In Battle", L"In battaglia", L"Im Kampf", L"Au combat", L"En combate", L"W walce", L"Csatában", L"В бою", L"V boji", L"Em combate", L"戦闘"},
            {L"With the next point", L"Con il prossimo punto", L"Mit dem nächsten Punkt", L"Avec le prochain point", L"Con el próximo punto", L"Po następnym punkcie", L"A következő ponttal",
                L"Со следующим очком", L"S dalším bodem", L"Com o próximo ponto", L"次のポイントで"},
            {L"The first points give the most: the curve climbs fast and then bends.", L"I primi punti rendono di più: la curva sale in fretta e poi si piega.",
                L"Die ersten Punkte bringen am meisten: Die Kurve steigt schnell und flacht dann ab.", L"Les premiers points rapportent le plus : la courbe monte vite, puis s'infléchit.",
                L"Los primeros puntos rinden más: la curva sube deprisa y luego se dobla.", L"Pierwsze punkty dają najwięcej: krzywa szybko rośnie, a potem się wygina.",
                L"Az első pontok adják a legtöbbet: a görbe gyorsan emelkedik, aztán ellaposodik.", L"Первые очки дают больше всего: сначала рост быстрый, потом всё медленнее.",
                L"První body dají nejvíc: křivka stoupá rychle a pak se ohýbá.", L"Os primeiros pontos rendem mais: a curva sobe depressa e depois dobra.",
                L"最初のポイントほど効果が大きく、あとはゆるやかになる。"},
            {L"The rune in your backpack", L"La runa che hai nello zaino", L"Die Rune in deinem Rucksack", L"La rune dans ton sac", L"La runa de tu mochila", L"Runa w twoim plecaku",
                L"Rúna a hátizsákodban", L"Руна в твоём рюкзаке", L"Runa ve tvém batohu", L"A runa na tua mochila", L"バックパックのルーン"},
            {L"If you read it: %1.", L"Se la leggi: %1.", L"Wenn du sie liest: %1.", L"Si tu la lis : %1.", L"Si la lees: %1.", L"Gdy ją przeczytasz: %1.", L"Ha elolvasod: %1.",
                L"Если прочесть: %1.", L"Když ji přečteš: %1.", L"Se a leres: %1.", L"読むと：%1"},
            {L"Read it and you learn this art.", L"Se la leggi impari quest'arte.", L"Lies sie, und du lernst diese Kunst.", L"Lis-la et tu apprends cet art.", L"Si la lees, aprendes este arte.",
                L"Przeczytaj ją, a poznasz tę sztukę.", L"Olvasd el, és megtanulod ezt a fogást.", L"Прочти её, и ты освоишь этот приём.", L"Přečti ji a naučíš se toto umění.",
                L"Lê-a e aprendes esta arte.", L"読むとこの戦技を習得する。"},
            {L"If you socket it: %1.", L"Se la incastoni: %1.", L"Wenn du sie einsetzt: %1.", L"Si tu la sertis : %1.", L"Si la engarzas: %1.", L"Gdy ją osadzisz: %1.", L"Ha befoglalod: %1.",
                L"Если вставить: %1.", L"Když ji zasadíš: %1.", L"Se a encaixares: %1.", L"はめ込むと：%1"},

            {L"At the blacksmith's", L"Dal fabbro", L"Beim Schmied", L"Chez le forgeron", L"En la herrería", L"U kowala", L"A kovácsnál", L"У кузнеца", L"U kováře",
                L"No ferreiro", L"鍛冶屋"},
            {L"Free symbol", L"Simbolo libero", L"Freies Symbol", L"Symbole libre", L"Símbolo libre", L"Wolny symbol", L"Szabad jel", L"Свободный знак",
                L"Volný symbol", L"Símbolo livre", L"空きシンボル"},
            {L"A combo master joins up to four arts in it, one after the other.", L"Dal maestro di combo puoi unirci fino a quattro arti, una dopo l'altra.",
                L"Ein Combomeister verbindet darin bis zu vier Künste, eine nach der anderen.",
                L"Un maître de combos y réunit jusqu'à quatre arts, l'un après l'autre.", L"Un maestro de combos une en él hasta cuatro artes, una tras otra.",
                L"Mistrz Układów połączy w nim do czterech sztuk, jedna po drugiej.", L"A kombómester legfeljebb négy fogást fűz össze benne, egymás után.",
                L"Мастер комбо соединит в нём до четырёх приёмов, один за другим.", L"Mistr kombinací v něm spojí až čtyři umění, jedno po druhém.",
                L"Um mestre de combinação une nele até quatro artes, uma após a outra.", L"コンボマスターが最大4つの戦技を順につなげる。"},
            {L"ready", L"pronta", L"bereit", L"prêt", L"listo", L"gotowy", L"kész", L"готово", L"připravena", L"pronta", L"使用可能"},
            {L"ready in %1", L"pronta fra %1", L"bereit in %1", L"prêt dans %1", L"listo en %1", L"gotowy za %1", L"kész: %1 múlva", L"готово через %1",
                L"připravena za %1", L"pronta em %1", L"あと %1"},
            {L"Drag one of the four symbols from the Combo page into this place.", L"Trascina in questo posto uno dei quattro simboli della pagina Combo.",
                L"Ziehe eines der vier Symbole von der Combo-Seite in dieses Feld.", L"Fais glisser ici l'un des quatre symboles de la page Combo.",
                L"Arrastra aquí uno de los cuatro símbolos de la página de combos.", L"Przeciągnij tu jeden z czterech symboli ze strony Układów.",
                L"Húzd ide a kombók lapjának négy jele közül az egyiket.", L"Перетащи сюда один из четырёх знаков со страницы комбо.",
                L"Přetáhni sem jeden ze čtyř symbolů ze stránky kombinací.", L"Arrasta para aqui um dos quatro símbolos da página de combinações.",
                L"コンボのページから4つのシンボルのどれかをここへドラッグ。"},
            {L"Add up to four arts from their page, in the order you want. A left click takes one out.",
                L"Aggiungi fino a quattro arti dalla loro pagina, nell'ordine che vuoi. Un clic ne toglie una.",
                L"Füge von ihrer Seite bis zu vier Künste in der gewünschten Reihenfolge hinzu. Ein Linksklick entfernt eine.",
                L"Ajoute jusqu'à quatre arts depuis leur page, dans l'ordre voulu. Un clic gauche en retire un.",
                L"Añade hasta cuatro artes desde su página, en el orden que quieras. Un clic izquierdo quita una.",
                L"Dodaj do czterech sztuk z ich strony, w wybranej kolejności. Lewy przycisk usuwa sztukę.",
                L"Adj hozzá legfeljebb négy fogást a lapjukról, a kívánt sorrendben. Bal kattintás kiveszi.",
                L"Добавь до четырёх приёмов с их страницы в нужном порядке. Левый щелчок убирает приём.",
                L"Přidej z jejich stránky až čtyři umění v pořadí, v jakém je chceš. Levým klikem umění vyjmeš.",
                L"Junta até quatro artes da página delas, pela ordem que quiseres. Um clique esquerdo tira uma.", L"戦技のページから最大4つ、使いたい順に加える。左クリックで外せる。"},
            {L"Press the button, put the symbol back on its page, and from there onto the bar like an art.",
                L"Premi il bottone, rimetti il simbolo nella sua pagina e da lì portalo sulla barra come un'arte.",
                L"Drücke den Knopf, lege das Symbol zurück auf seine Seite und von dort wie eine Kunst auf die Leiste.",
                L"Appuie sur le bouton, remets le symbole sur sa page, puis place-le sur la barre comme un art.",
                L"Pulsa el botón, devuelve el símbolo a su página y llévalo de ahí a la barra como un arte.",
                L"Naciśnij przycisk, odłóż symbol na jego stronę, a stamtąd na pasek jak sztukę.",
                L"Nyomd meg a gombot, tedd vissza a jelet a lapjára, onnan pedig a sávra, mint egy fogást.",
                L"Нажми кнопку, верни знак на его страницу, а оттуда — на панель, как приём.",
                L"Stiskni tlačítko, vrať symbol na jeho stránku a odtud na lištu jako umění.",
                L"Carrega no botão, põe o símbolo de volta na sua página e leva-o daí para a barra como uma arte.", L"ボタンを押し、シンボルをコンボのページへ戻す。そこから戦技と同じようにバーへ置く。"},
            {L"2 runes: a random one, of any class", L"2 rune: una a caso, di qualsiasi classe", L"2 Runen: eine zufällige irgendeiner Klasse",
                L"2 runes : une au hasard, de n'importe quelle classe", L"2 runas: una al azar, de cualquier clase", L"2 runy: losowa, dowolnej klasy",
                L"2 rúna: egy véletlen, bármely osztályé", L"2 руны: случайная, любого класса", L"2 runy: náhodná, kteréhokoli povolání",
                L"2 runas: uma ao acaso, de qualquer classe", L"ルーン2個：全クラスからランダムで1個"},
            {L"3 runes: a random one of your class", L"3 rune: una a caso della tua classe", L"3 Runen: eine zufällige deiner Klasse",
                L"3 runes : une au hasard de ta classe", L"3 runas: una al azar de tu clase", L"3 runy: losowa twojej klasy", L"3 rúna: egy véletlen a te osztályodból",
                L"3 руны: случайная твоего класса", L"3 runy: náhodná tvého povolání", L"3 runas: uma ao acaso da tua classe", L"ルーン3個：自分のクラスからランダムで1個"},
            {L"4 runes: the one you pick with the arrows", L"4 rune: quella che scegli tu con le frecce", L"4 Runen: die, die du mit den Pfeilen wählst",
                L"4 runes : celle que tu choisis avec les flèches", L"4 runas: la que elijas con las flechas", L"4 runy: ta, którą wybierzesz strzałkami",
                L"4 rúna: amit a nyilakkal kiválasztasz", L"4 руны: та, что ты выберешь стрелками", L"4 runy: ta, kterou vybereš šipkami",
                L"4 runas: a que escolheres com as setas", L"ルーン4個：矢印で好きな1個を選ぶ"},
            {L"adds", L"in più", L"dazu", L"en plus", L"añade", L"dodaje", L"plusz", L"прибавка", L"navíc", L"junta", L"追加"},
            {L"It has no free slot: nothing can be added.", L"Non ha fori liberi: qui non si aggiunge niente.", L"Kein freier Sockel: Hier kommt nichts dazu.",
                L"Aucun emplacement libre : rien à ajouter.", L"No tiene huecos libres: no se puede añadir nada.", L"Brak wolnych gniazd: nic tu nie dodasz.",
                L"Nincs szabad foglalat: semmit sem lehet hozzáadni.", L"Свободных гнёзд нет: ничего не добавить.", L"Žádná volná patice: nic přidat nejde.",
                L"Não tem encaixes livres: não se junta nada.", L"空きソケットがないので追加できない。"},
            {L"Drag one of the three arts on the right onto a free slot, then press the hammer.",
                L"Trascina una delle tre arti qui a destra su un foro libero, poi premi il martello.",
                L"Ziehe eine der drei Künste rechts auf einen freien Sockel und klicke dann auf den Hammer.",
                L"Fais glisser l'un des trois arts de droite sur un emplacement libre, puis clique sur le marteau.",
                L"Arrastra una de las tres artes de la derecha a un hueco libre y luego pulsa el martillo.",
                L"Przeciągnij jedną z trzech sztuk po prawej na wolne gniazdo, a potem kliknij młot.",
                L"Húzd a jobb oldali három fogás egyikét egy szabad foglalatra, majd kattints a kalapácsra.",
                L"Перетащи одно из трёх искусств справа на свободное гнездо, затем нажми на молот.",
                L"Přetáhni jedno ze tří umění vpravo na volnou patici a pak klikni na kladivo.",
                L"Arrasta uma das três artes à direita para um encaixe livre e depois clica no martelo.", L"右の3つの技のどれかを空きソケットへドラッグし、ハンマーを押す。"},
            {L"Drag it onto a free slot, then press the hammer. The slot's colour can add more points.",
                L"Trascinala su un foro libero, poi premi il martello. Il colore del foro può dare altri punti.",
                L"Ziehe sie auf einen freien Sockel und klicke dann auf den Hammer. Die Farbe des Sockels kann weitere Punkte geben.",
                L"Fais-le glisser sur un emplacement libre, puis clique sur le marteau. La couleur de l'emplacement peut donner d'autres points.",
                L"Arrástrala a un hueco libre y luego pulsa el martillo. El color del hueco puede dar más puntos.",
                L"Przeciągnij ją na wolne gniazdo, a potem kliknij młot. Kolor gniazda może dodać punktów.",
                L"Húzd egy szabad foglalatra, majd kattints a kalapácsra. A foglalat színe további pontokat adhat.",
                L"Перетащи его на свободное гнездо, затем нажми на молот. Цвет гнезда может дать ещё очки.",
                L"Přetáhni ho na volnou patici a pak klikni na kladivo. Barva patice může přidat další body.",
                L"Arrasta-a para um encaixe livre e depois clica no martelo. A cor do encaixe pode dar mais pontos.",
                L"空きソケットへドラッグし、ハンマーを押す。ソケットの色によってさらにポイントが付く。"},
            {L"Runes, rings and amulets from your backpack go into the slots too.", L"Nei fori vanno anche le rune, gli anelli e gli amuleti dello zaino.",
                L"In die Sockel passen auch Runen, Ringe und Amulette aus deinem Rucksack.",
                L"Les runes, anneaux et amulettes de ton sac vont aussi dans les emplacements.",
                L"En los huecos caben también las runas, los anillos y los amuletos de tu mochila.", L"Do gniazd pasują też runy, pierścienie i amulety z plecaka.",
                L"A foglalatokba a hátizsákod rúnái, gyűrűi és amulettjei is valók.", L"В гнёзда годятся и руны, кольца и амулеты из рюкзака.",
                L"Do patic patří i runy, prsteny a amulety z batohu.", L"Nos encaixes cabem também as runas, os anéis e os amuletos da mochila.",
                L"バックパックのルーン、指輪、護符もソケットにはめ込める。"},
            {L"Put a weapon or a piece of armor here first.", L"Prima metti qui un'arma o un pezzo d'armatura.",
                L"Lege zuerst eine Waffe oder ein Rüstungsteil hier hinein.", L"Place d'abord ici une arme ou une pièce d'armure.",
                L"Primero pon aquí un arma o una pieza de armadura.", L"Najpierw włóż tu broń lub część zbroi.", L"Előbb tegyél ide egy fegyvert vagy páncéldarabot.",
                L"Сначала положи сюда оружие или часть доспеха.", L"Nejdřív sem vlož zbraň nebo kus zbroje.", L"Primeiro põe aqui uma arma ou uma peça de armadura.",
                L"まず武器か防具をここに置く。"},
            {L"Your mount", L"La tua cavalcatura", L"Dein Reittier", L"Ta monture", L"Tu montura", L"Twój wierzchowiec", L"A hátasod", L"Твой скакун", L"Tvůj oř",
                L"A tua montada", L"自分の乗騎"},
            {L"you have none", L"non ne hai una", L"du hast keines", L"tu n'en as pas", L"no tienes ninguna", L"nie masz żadnego", L"nincs hátasod", L"у тебя его нет",
                L"žádného nemáš", L"não tens nenhuma", L"持っていない"},
        };
        static_assert(kWords[static_cast<size_t>(Word::count) - 1][kLanguages - 1] != nullptr);
    }

    void Words::use(int language)
    {
        g_language = language >= 0 && language < kLanguages ? language : 0;
    }

    int Words::used()
    {
        return g_language;
    }

    const wchar_t* Words::of(Word word)
    {
        return kWords[static_cast<size_t>(word)][g_language];
    }

    std::wstring Words::with(Word word, std::wstring_view one, std::wstring_view two, std::wstring_view three)
    {
        std::wstring out;
        for (const wchar_t* p = of(word); *p; ++p)
        {
            if (*p == L'%' && p[1] >= L'1' && p[1] <= L'3')
            {
                ++p;
                out += *p == L'1' ? one : *p == L'2' ? two : three;
                // "+10% att. e dif." at the end of a sentence has its full stop already.
                p += p[1] == L'.' && !out.empty() && out.back() == L'.' ? 1 : 0;
                continue;
            }
            out += *p;
        }
        return out;
    }

    namespace
    {
        std::wstring first(std::wstring_view text, DWORD how)
        {
            std::wstring out(text);
            if (!out.empty())
            {
                wchar_t letter[2] = {out[0], 0};
                LCMapStringEx(LOCALE_NAME_INVARIANT, how, letter, 1, letter, 1, nullptr, nullptr, 0);
                out[0] = letter[0];
            }
            return out;
        }
    }

    std::wstring Words::capital(std::wstring_view text)
    {
        return first(text, LCMAP_UPPERCASE);
    }

    std::wstring Words::lower(std::wstring_view text)
    {
        return first(text, LCMAP_LOWERCASE);
    }

    std::wstring Words::within(std::wstring_view text)
    {
        constexpr int kGerman = 2;
        return g_language == kGerman ? std::wstring(text) : lower(text);
    }
}
