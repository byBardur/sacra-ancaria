// The words of saves_page.cpp: English, Italian, German, French, Spanish, Polish, Hungarian, Russian, Czech, Portuguese, Japanese (Language::ofOurs).
    constexpr const char* kTexts[Texts][kLanguages] = {
        // Heroes
        {"Heroes", "Eroi", "Helden", "Héros", "Héroes", "Bohaterowie", "Hősök", "Герои", "Hrdinové", "Heróis", "英雄"},
        // AllOfThem
        {"All", "Tutti", "Alle", "Tous", "Todos", "Wszyscy", "Mind", "Все", "Všichni", "Todos", "すべて"},
        // Games
        {"Savegames", "Partite salvate", "Spielstände", "Sauvegardes", "Partidas guardadas", "Zapisane gry", "Mentett játékok", "Сохранённые игры", "Uložené hry", "Jogos salvos", "セーブデータ"},
        // Level
        {"level {}", "livello {}", "Stufe {}", "niveau {}", "nivel {}", "poziom {}", "{}. szint", "уровень {}", "úroveň {}", "nível {}", "レベル{}"},
        // Day
        {"day {}", "giorno {}", "Tag {}", "jour {}", "día {}", "dzień {}", "{}. nap", "день {}", "{}. den", "dia {}", "{}日目"},
        // Today
        {"today", "oggi", "heute", "aujourd'hui", "hoy", "dzisiaj", "ma", "сегодня", "dnes", "hoje", "今日"},
        // Yesterday
        {"yesterday", "ieri", "gestern", "hier", "ayer", "wczoraj", "tegnap", "вчера", "včera", "ontem", "昨日"},
        // Quick
        {"Quicksave", "Salvataggio rapido", "Schnellspeicherung", "Sauvegarde rapide", "Guardado rápido", "Szybki zapis", "Gyorsmentés", "Быстрое сохранение", "Rychlé uložení", "Salvamento rápido", "クイックセーブ"},
        // Auto
        {"Autosave", "Salvataggio automatico", "Automatisch gespeichert", "Sauvegarde automatique", "Guardado automático", "Autozapis", "Automatikus mentés", "Автосохранение", "Automatické uložení", "Salvamento automático", "オートセーブ"},
        // NewOne
        {"New savegame", "Nuovo salvataggio", "Neuer Spielstand", "Nouvelle sauvegarde", "Nueva partida guardada", "Nowy zapis", "Új mentés", "Новое сохранение", "Nová pozice", "Novo salvamento", "新しいセーブ"},
        // LoadIt
        {"Load", "Carica", "Laden", "Charger", "Cargar", "Wczytaj", "Betöltés", "Загрузить", "Načíst", "Carregar", "ロード"},
        // SaveIt
        {"Save", "Salva", "Speichern", "Sauvegarder", "Guardar", "Zapisz", "Mentés", "Сохранить", "Uložit", "Salvar", "セーブ"},
        // EraseIt
        {"Delete", "Elimina", "Löschen", "Supprimer", "Borrar", "Usuń", "Törlés", "Удалить", "Smazat", "Apagar", "削除"},
        // BackTo
        {"Back", "Indietro", "Zurück", "Retour", "Volver", "Wstecz", "Vissza", "Назад", "Zpět", "Voltar", "戻る"},
        // CancelIt
        {"Cancel", "Annulla", "Abbrechen", "Annuler", "Cancelar", "Anuluj", "Mégse", "Отмена", "Zrušit", "Cancelar", "キャンセル"},
        // Overwrite
        {"Overwrite this savegame?", "Sovrascrivere questa partita?", "Diesen Spielstand überschreiben?", "Remplacer cette sauvegarde ?", "¿Sobrescribir esta partida?", "Nadpisać ten zapis?", "Felülírod ezt a mentést?", "Перезаписать это сохранение?", "Přepsat tuto pozici?", "Substituir este salvamento?", "このセーブに上書きしますか?"},
        // EraseSure
        {"Delete this savegame? It goes into the recycle bin.", "Eliminare questa partita? Finisce nel cestino.", "Diesen Spielstand löschen? Er kommt in den Papierkorb.", "Supprimer cette sauvegarde ? Elle ira dans la corbeille.", "¿Borrar esta partida? Irá a la papelera de reciclaje.", "Usunąć ten zapis? Trafi do kosza.", "Törlöd ezt a mentést? A lomtárba kerül.", "Удалить это сохранение? Оно попадёт в корзину.", "Smazat tuto pozici? Skončí v koši.", "Apagar este salvamento? Ele vai para a lixeira.", "このセーブを削除しますか?ごみ箱に移動します。"},
        // LoadSure
        {"Load this savegame? What you have done since you last saved is lost.", "Caricare questa partita? Quello che hai fatto dopo l'ultimo salvataggio va perso.", "Diesen Spielstand laden? Was seit dem letzten Speichern geschah, geht verloren.", "Charger cette sauvegarde ? Ce que vous avez fait depuis la dernière sera perdu.", "¿Cargar esta partida? Se perderá lo que has hecho desde el último guardado.", "Wczytać ten zapis? To, co zrobiono od ostatniego zapisu, przepadnie.", "Betöltöd ezt a mentést? Ami az utolsó mentés óta történt, elvész.", "Загрузить это сохранение? Всё, что сделано после последнего сохранения, пропадёт.", "Načíst tuto pozici? Co se stalo od posledního uložení, bude ztraceno.", "Carregar este salvamento? O que você fez desde o último salvamento será perdido.", "このセーブをロードしますか?前回のセーブ以降の内容は失われます。"},
        // NameOf
        {"Name of the savegame", "Nome della partita", "Name des Spielstands", "Nom de la sauvegarde", "Nombre de la partida", "Nazwa zapisu", "A mentés neve", "Название сохранения", "Název pozice", "Nome do salvamento", "セーブの名前"},
        // NoneYet
        {"There is no savegame yet.", "Non c'è ancora nessuna partita salvata.", "Noch gibt es keinen Spielstand.", "Il n'y a pas encore de sauvegarde.", "Todavía no hay partidas guardadas.", "Nie ma jeszcze zapisanych gier.", "Még nincs mentett játék.", "Сохранений пока нет.", "Zatím tu není žádná pozice.", "Ainda não há jogos salvos.", "セーブデータはまだありません。"},
        // OtherVersion
        {"Of another version of the game: it can't be loaded", "Di un'altra versione del gioco: non si può caricare", "Aus einer anderen Version des Spiels: nicht ladbar", "D'une autre version du jeu : impossible à charger", "De otra versión del juego: no se puede cargar", "Z innej wersji gry: nie da się wczytać", "A játék más verziójából: nem tölthető be", "Из другой версии игры: загрузить нельзя", "Z jiné verze hry: nelze načíst", "De outra versão do jogo: não pode ser carregado", "別のバージョンのセーブです:ロードできません"},
        // Damaged
        {"Damaged: it can't be loaded", "Rovinata: non si può caricare", "Beschädigt: nicht ladbar", "Endommagée : impossible à charger", "Dañada: no se puede cargar", "Uszkodzony: nie da się wczytać", "Sérült: nem tölthető be", "Повреждено: загрузить нельзя", "Poškozená: nelze načíst", "Danificado: não pode ser carregado", "破損しています:ロードできません"},
        // OthersStay
        {"The others stay as they are", "Gli altri restano come sono", "Die anderen bleiben, wie sie sind", "Les autres restent telles quelles", "Las demás se quedan como están", "Pozostałe zapisy się nie zmienią", "A többi mentés megmarad", "Остальные сохранения не изменятся", "Ostatní pozice zůstanou beze změny", "Os outros ficam como estão", "ほかのセーブはそのまま残ります"},
        // OverwriteIt
        {"Overwrite", "Sovrascrivi", "Überschreiben", "Remplacer", "Sobrescribir", "Nadpisz", "Felülírás", "Перезаписать", "Přepsat", "Substituir", "上書き"},
        // SaveAsNew
        {"Save as a new one", "Salva come nuova", "Als neuen speichern", "Nouvelle sauvegarde", "Guardar como nueva", "Zapisz jako nowy", "Mentés újként", "Сохранить как новое", "Uložit jako novou", "Salvar como novo", "新しく保存"},
        // OldGoes
        {"The old one goes into the recycle bin.", "Quella vecchia finisce nel cestino.", "Der alte kommt in den Papierkorb.", "L'ancienne ira dans la corbeille.", "La anterior irá a la papelera de reciclaje.", "Stary trafi do kosza.", "A régi a lomtárba kerül.", "Старое попадёт в корзину.", "Stará skončí v koši.", "O antigo vai para a lixeira.", "古いセーブはごみ箱に移動します。"},
        // Played
        {"{} played", "{} di gioco", "{} gespielt", "{} de jeu", "{} de juego", "{} gry", "{} játék", "{} игры", "{} hraní", "{} de jogo", "プレイ時間 {}"},
        // Hours
        {"{} h", "{} h", "{} h", "{} h", "{} h", "{} h", "{} óra", "{} ч", "{} h", "{} h", "{}時間"},
        // Minutes
        {"{} min", "{} min", "{} min", "{} min", "{} min", "{} min", "{} perc", "{} мин", "{} min", "{} min", "{}分"},
    };
