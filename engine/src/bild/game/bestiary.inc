// The beasts of the book in the order of its pages, made by agenti\libro_mostri\impacchetta_libro.py: their types, by the numbers of the game's records.
constexpr uint16_t kTypes[] = {
    514, 515, 596, 536, 537, 538, 591, 600, 572, 543, 545, 512, 568, 567, 577, 587, 569, 570, 571, 573, 574, 575, 576, 584,
    578, 579, 580, 581, 582, 583, 186, 333, 202, 344, 359, 73, 124, 45, 60, 61, 62, 68, 89, 91, 92, 188, 245, 47,
    70, 93, 95, 106, 204, 350, 41, 42, 43, 198, 345, 210, 346, 56, 49, 51, 137, 145, 136, 144, 200, 203, 351, 352,
    55, 190, 335, 191, 353, 354, 209, 347, 75, 99, 234, 109, 235, 236, 193, 194, 246, 195, 248, 196, 337, 69, 71, 237,
    336, 348, 247, 76, 118, 127, 128, 129, 39, 77, 40, 67, 37, 84, 38, 85, 86, 87, 256, 524, 526, 528, 355, 709,
    710, 36, 50, 143, 142, 192, 329, 342, 343, 44, 64, 65, 66, 48, 80, 81, 32, 131, 713, 714, 113, 114, 325, 178,
    179, 180, 181, 33, 34, 119, 123, 711, 712, 170, 46, 63, 125, 126, 598, 597, 130, 171, 172, 173, 174, 175, 176, 177,
    258, 259, 260, 305, 262, 263, 269, 270, 271, 264, 265, 266, 267, 268, 272, 273, 304, 307, 306, 308, 311, 312, 313, 314,
    315, 666, 670, 671, 689, 691, 700, 184, 249, 274, 275, 276, 277, 278, 280, 281, 283, 284, 287, 289, 290, 291, 292, 293,
    296, 298, 299, 301, 302, 197, 339, 199, 340, 213, 341, 360, 133, 326, 319, 320, 327, 238, 216, 218, 219, 217, 693, 321,
    134, 141, 140, 146, 108, 105, 366, 94, 214, 215, 187, 205, 253, 254, 255, 206, 330, 331, 332, 207, 208, 90, 189, 334,
    211, 349, 212, 53, 185, 250, 251, 252, 54, 35, 57, 58, 59, 96, 97, 98, 52, 74, 100, 101, 102, 103, 88,
};
constexpr Beast kBeasts[] = {
    {Kin::Animals, false, false, 0, 3},   // 0 Bat
    {Kin::Animals, false, true, 3, 1},   // 1 Brown Bear
    {Kin::Animals, false, true, 4, 1},   // 2 Silver Bear
    {Kin::Animals, false, true, 5, 1},   // 3 Black Bear
    {Kin::Animals, false, true, 6, 1},   // 4 Magical Bear Lord
    {Kin::Animals, false, true, 7, 1},   // 5 Blood Bear
    {Kin::Animals, false, true, 8, 1},   // 6 Adder
    {Kin::Animals, false, true, 9, 1},   // 7 Tusker
    {Kin::Animals, false, true, 10, 1},   // 8 Silver Boar
    {Kin::Animals, false, true, 11, 2},   // 9 Silver Wolf
    {Kin::Animals, false, true, 13, 3},   // 10 Wargh of Zhurag-Nar
    {Kin::Animals, false, true, 16, 2},   // 11 Grey Wolf
    {Kin::Animals, false, true, 18, 1},   // 12 Armored Wolf
    {Kin::Animals, false, true, 19, 1},   // 13 Poisonous Wargh of Zhurag-Nar
    {Kin::Animals, false, false, 20, 1},   // 14 Magical Wargh of Zhurag-Nar
    {Kin::Animals, false, true, 21, 1},   // 15 Battle Wargh of Zhurag-Nar
    {Kin::Animals, false, true, 22, 2},   // 16 DeMordreyan Battle Wargh
    {Kin::Animals, false, true, 24, 2},   // 17 Desert Wolf
    {Kin::Animals, false, true, 26, 3},   // 18 Ice Wolf
    {Kin::Animals, false, false, 29, 1},   // 19 Armored Blood Wargh
    {Kin::Beasts, false, true, 30, 1},   // 20 Carnivorous Flower
    {Kin::Beasts, false, true, 31, 1},   // 21 Spiderling
    {Kin::Beasts, false, true, 32, 1},   // 22 Frazzler
    {Kin::Beasts, false, true, 33, 2},   // 23 Giant Frazzler
    {Kin::Beasts, false, true, 35, 1},   // 24 Fire Troll
    {Kin::Beasts, false, true, 36, 1},   // 25 Poisonous Troll
    {Kin::Beasts, false, true, 37, 1},   // 26 Gargoyle
    {Kin::Beasts, false, false, 38, 1},   // 27 Stone Gargoyle
    {Kin::Beasts, false, false, 39, 1},   // 28 Lesser Gargoyle
    {Kin::Beasts, false, true, 40, 1},   // 29 Greater Gargoyle
    {Kin::Beasts, false, true, 41, 1},   // 30 Lesser Fire Demon
    {Kin::Beasts, false, true, 42, 1},   // 31 Ice Gargoyle
    {Kin::Beasts, false, true, 43, 1},   // 32 Water Gargoyle
    {Kin::Beasts, false, true, 44, 1},   // 33 Forest Gargoyle
    {Kin::Beasts, false, true, 45, 1},   // 34 Glorb
    {Kin::Beasts, false, true, 46, 1},   // 35 Bronze Glorb
    {Kin::Beasts, false, true, 47, 1},   // 36 Harpy
    {Kin::Beasts, false, true, 48, 1},   // 37 Fire Harpy
    {Kin::Beasts, false, true, 49, 1},   // 38 Blood Harpy
    {Kin::Beasts, false, true, 50, 1},   // 39 Black Harpy of Shaddar-Nur
    {Kin::Beasts, false, false, 51, 1},   // 40 Magical Harpy
    {Kin::Beasts, false, true, 52, 1},   // 41 Hell Golem
    {Kin::Beasts, false, true, 53, 1},   // 42 Hell Golem Warrior
    {Kin::Beasts, false, false, 54, 1},   // 43 Minotaur
    {Kin::Beasts, false, false, 55, 1},   // 44 Minotaur Warrior
    {Kin::Beasts, false, true, 56, 1},   // 45 Minotaur Chief
    {Kin::Beasts, false, true, 57, 1},   // 46 Wreathed Choker
    {Kin::Beasts, false, true, 58, 1},   // 47 Giant Wreathed Choker
    {Kin::Beasts, false, true, 59, 1},   // 48 Skull Ripper
    {Kin::Beasts, false, true, 60, 1},   // 49 Skull Ripper Champion
    {Kin::Beasts, false, true, 61, 1},   // 50 Cave Fish
    {Kin::Beasts, false, true, 62, 1},   // 51 Hill Giant
    {Kin::Beasts, false, true, 63, 1},   // 52 Frost Giant
    {Kin::Beasts, false, false, 64, 1},   // 53 Mountain Giant
    {Kin::Beasts, false, true, 65, 1},   // 54 Children of the Forest God
    {Kin::Beasts, true, false, 66, 1},   // 55 Karissall, the Medusian Guard
    {Kin::Beasts, true, false, 67, 1},   // 56 H'Runga'zz
    {Kin::Insects, false, true, 68, 1},   // 57 Untamed Blooded Terror
    {Kin::Insects, false, true, 69, 1},   // 58 Cerebropod
    {Kin::Insects, false, true, 70, 1},   // 59 Magic Leech Cerebropod
    {Kin::Insects, false, true, 71, 1},   // 60 Power Leech Cerebropod
    {Kin::Insects, false, true, 72, 1},   // 61 Tarantula Mortis
    {Kin::Insects, false, true, 73, 1},   // 62 Hornet Drone
    {Kin::Insects, false, true, 74, 1},   // 63 Hornet Hunter
    {Kin::Insects, false, true, 75, 1},   // 64 Small Insect Larva
    {Kin::Insects, false, true, 76, 1},   // 65 Giant Insect Larva
    {Kin::Insects, true, false, 77, 1},   // 66 Insect Larvae Queen
    {Kin::Insects, false, true, 78, 1},   // 67 Hatchet Crab
    {Kin::Insects, false, true, 79, 1},   // 68 Hatchet Crab Hunter
    {Kin::Insects, false, true, 80, 1},   // 69 Tarantula Gravis
    {Kin::Insects, false, true, 81, 1},   // 70 Tarantula Medialis
    {Kin::Insects, false, true, 82, 1},   // 71 Forest Spider
    {Kin::Insects, false, true, 83, 1},   // 72 Tarantula Noxtralis
    {Kin::Insects, false, false, 84, 1},   // 73 Burning Araneida
    {Kin::Insects, false, true, 85, 1},   // 74 Belligerent Forest Spider
    {Kin::Insects, false, true, 86, 1},   // 75 Titanic Fly
    {Kin::Insects, false, true, 87, 1},   // 76 Small Armored Louse
    {Kin::Insects, false, true, 88, 1},   // 77 Giant Armored Louse
    {Kin::Insects, false, true, 89, 1},   // 78 Mire Worm
    {Kin::Insects, false, true, 90, 1},   // 79 Minor Mire Worm
    {Kin::Insects, false, true, 91, 1},   // 80 Small Lashing Terror
    {Kin::Insects, false, true, 92, 1},   // 81 Lashing Terror Worker
    {Kin::Insects, false, true, 93, 1},   // 82 Scorpion
    {Kin::Insects, false, false, 94, 1},   // 83 Tarantula Musculus
    {Kin::Insects, true, false, 95, 1},   // 84 Giant Burning Araneida
    {Kin::Insects, true, false, 96, 1},   // 85 Hornet Queen
    {Kin::Insects, true, false, 97, 1},   // 86 Hatchet Crab Queen
    {Kin::Insects, true, false, 98, 1},   // 87 Mire Worm Queen
    {Kin::Orcs, false, true, 99, 1},   // 88 Goblin Warrior
    {Kin::Orcs, false, true, 100, 1},   // 89 Frost Goblin
    {Kin::Orcs, false, true, 101, 1},   // 90 Goblin Shaman
    {Kin::Orcs, false, true, 102, 1},   // 91 Goblin Champion
    {Kin::Orcs, false, true, 103, 1},   // 92 Wizard of the Frost Goblins
    {Kin::Orcs, false, true, 104, 1},   // 93 Ogre Warrior
    {Kin::Orcs, false, false, 105, 1},   // 94 Glubba
    {Kin::Orcs, false, true, 106, 1},   // 95 Ogre Chieftain
    {Kin::Orcs, false, true, 107, 1},   // 96 Orc Shaman
    {Kin::Orcs, false, true, 108, 1},   // 97 Orc Chieftain
    {Kin::Orcs, false, true, 109, 1},   // 98 Orcish Champion
    {Kin::Orcs, false, true, 110, 2},   // 99 Orc Warrior
    {Kin::Orcs, false, true, 112, 1},   // 100 Orc Hunter
    {Kin::Orcs, false, true, 113, 1},   // 101 Orcish Breeder
    {Kin::Undead, false, true, 114, 1},   // 102 Shaddar'Rim - Raptor of Shaddar
    {Kin::Undead, false, false, 115, 3},   // 103 Undead Cow
    {Kin::Undead, false, false, 118, 1},   // 104 Dwarf Skeleton
    {Kin::Undead, false, false, 119, 1},   // 105 Dwarf Skeleton Warrior
    {Kin::Undead, false, false, 120, 1},   // 106 Dwarf Skeleton Fighter
    {Kin::Undead, false, true, 121, 1},   // 107 Ghoul
    {Kin::Undead, false, false, 122, 1},   // 108 Ancarian Troll
    {Kin::Undead, false, true, 123, 1},   // 109 Goblin Zombie Mage
    {Kin::Undead, false, true, 124, 1},   // 110 Goblin Zombie
    {Kin::Undead, false, true, 125, 2},   // 111 Nuk-Nuk Warrior
    {Kin::Undead, false, true, 127, 1},   // 112 Nuk-Nuk Chieftain
    {Kin::Undead, false, true, 128, 1},   // 113 Nuk-Nuk Magician
    {Kin::Undead, false, true, 129, 1},   // 114 Mummy
    {Kin::Undead, false, true, 130, 1},   // 115 Devil of the Sands
    {Kin::Undead, false, true, 131, 1},   // 116 Desert Mummy
    {Kin::Undead, false, true, 132, 1},   // 117 Mummified Death
    {Kin::Undead, false, true, 133, 2},   // 118 Skeleton Mage
    {Kin::Undead, false, true, 135, 1},   // 119 Animated Conjurer
    {Kin::Undead, false, true, 136, 1},   // 120 Skeleton
    {Kin::Undead, false, false, 137, 1},   // 121 Warrior of Doom
    {Kin::Undead, false, true, 138, 1},   // 122 Restless Defiler
    {Kin::Undead, false, true, 139, 1},   // 123 Skeletal Defiler
    {Kin::Undead, false, false, 140, 1},   // 124 Animated Dead
    {Kin::Undead, false, true, 141, 1},   // 125 Headless Dead
    {Kin::Undead, false, false, 142, 1},   // 126 Vampiress
    {Kin::Undead, false, true, 143, 1},   // 127 Unsettled Pirate
    {Kin::Undead, false, true, 144, 1},   // 128 Restless Pirate
    {Kin::Undead, false, true, 145, 1},   // 129 Skeletal Pirate
    {Kin::Undead, false, true, 146, 1},   // 130 Undead Pirate
    {Kin::Undead, false, true, 147, 1},   // 131 Zombie
    {Kin::Undead, false, false, 148, 1},   // 132 Lich
    {Kin::Undead, false, false, 149, 1},   // 133 Lesser Lich
    {Kin::Undead, false, false, 150, 1},   // 134 Devourer of Hell
    {Kin::Undead, false, true, 151, 1},   // 135 Unsettled Defiler
    {Kin::Undead, false, true, 152, 1},   // 136 Soulless Defiler
    {Kin::Undead, false, false, 153, 1},   // 137 Zombie Pirate
    {Kin::Ghosts, false, true, 154, 1},   // 138 Ghost
    {Kin::Ghosts, false, true, 155, 1},   // 139 Lost Soul
    {Kin::Ghosts, false, true, 156, 1},   // 140 Fading Spirit
    {Kin::Ghosts, false, true, 157, 1},   // 141 Life-leecher of the Orcus
    {Kin::Ghosts, false, false, 158, 1},   // 142 Tormented Soul
    {Kin::Ghosts, false, false, 159, 1},   // 143 Spectre
    {Kin::Ghosts, false, false, 160, 1},   // 144 Orcish Ghost Warrior
    {Kin::People, false, false, 161, 5},   // 145 Pirate
    {Kin::People, false, false, 166, 2},   // 146 Female Pirate
    {Kin::People, false, true, 168, 1},   // 147 Dark Magician of the Blood
    {Kin::People, false, true, 169, 3},   // 148 Thief
    {Kin::People, false, true, 172, 1},   // 149 Conjurer
    {Kin::People, false, true, 173, 4},   // 150 Magician
    {Kin::People, false, true, 177, 1},   // 151 Witchlord of Surukani
    {Kin::People, false, true, 178, 1},   // 152 Fakir of the Viper
    {Kin::People, false, true, 179, 1},   // 153 Magician of Pyros
    {Kin::People, false, true, 180, 1},   // 154 Evil Mage
    {Kin::People, false, true, 181, 1},   // 155 Sorcerer of the River
    {Kin::People, false, true, 182, 1},   // 156 Slaver
    {Kin::People, false, false, 183, 1},   // 157 Robber
    {Kin::People, false, true, 184, 2},   // 158 Brigand
    {Kin::People, false, true, 186, 1},   // 159 Slavecatcher
    {Kin::People, false, true, 187, 1},   // 160 Cutthroat
    {Kin::People, false, true, 188, 2},   // 161 Sakkara Priest
    {Kin::People, false, true, 190, 1},   // 162 Outlaw
    {Kin::People, false, true, 191, 1},   // 163 Temptress
    {Kin::People, false, false, 192, 1},   // 164 Barbarian
    {Kin::People, false, false, 193, 3},   // 165 Nobleman
    {Kin::People, false, false, 196, 1},   // 166 Warrior
    {Kin::People, false, false, 197, 1},   // 167 Witch
    {Kin::People, true, false, 198, 1},   // 168 Shareefa
    {Kin::Soldiers, false, true, 199, 1},   // 169 Anducar's Guard
    {Kin::Soldiers, false, true, 200, 1},   // 170 Anducar's Elite Guard
    {Kin::Soldiers, false, true, 201, 1},   // 171 DeMordreyan Soldier
    {Kin::Soldiers, false, true, 202, 1},   // 172 DeMordreyan Redneck
    {Kin::Soldiers, false, true, 203, 1},   // 173 DeMordreyan Infantry
    {Kin::Soldiers, false, true, 204, 1},   // 174 DeMordreyan Sharuka Warrior
    {Kin::Soldiers, false, true, 205, 1},   // 175 DeMordreyan Swordmaster
    {Kin::Soldiers, false, true, 206, 1},   // 176 Mercenary of Urkuk
    {Kin::Soldiers, false, false, 207, 1},   // 177 Mascarellian Defender of Honor
    {Kin::Soldiers, false, true, 208, 1},   // 178 Mercenary of Hedgenton
    {Kin::Soldiers, false, true, 209, 1},   // 179 Praetorian
    {Kin::Soldiers, false, true, 210, 1},   // 180 DeMordreyan Blood Hunter
    {Kin::Soldiers, false, true, 211, 1},   // 181 Freebooter of Urkuk
    {Kin::Soldiers, false, true, 212, 1},   // 182 Mascarellian Men at Arms
    {Kin::Soldiers, false, false, 213, 1},   // 183 Mascarellian Defender of Virtue
    {Kin::Soldiers, false, true, 214, 1},   // 184 Deserting Soldier
    {Kin::Soldiers, false, false, 215, 1},   // 185 Freelancing Soldier of Hedgenton
    {Kin::Soldiers, false, true, 216, 1},   // 186 DeMordreyan Sharuka Captain
    {Kin::Soldiers, false, true, 217, 1},   // 187 Ronin of Urkuk
    {Kin::Soldiers, false, false, 218, 1},   // 188 Mascarellian Knight
    {Kin::Soldiers, false, false, 219, 1},   // 189 Hired Swordmaster
    {Kin::Soldiers, false, false, 220, 1},   // 190 Armored Warrior
    {Kin::Soldiers, false, true, 221, 1},   // 191 Mohkva
    {Kin::Soldiers, false, true, 222, 1},   // 192 Mohkva Elite
    {Kin::Soldiers, false, true, 223, 1},   // 193 Mohkva Rider
    {Kin::Soldiers, false, true, 224, 1},   // 194 Mohkva Elite Rider
    {Kin::Soldiers, false, true, 225, 1},   // 195 Female Mohkva
    {Kin::Soldiers, false, true, 226, 1},   // 196 Sadistic Mohkvan Mistress
    {Kin::Elves, false, true, 227, 1},   // 197 Stygian Elder
    {Kin::Elves, false, false, 228, 1},   // 198 Dark Elven Tak'Ahil
    {Kin::Elves, false, false, 229, 1},   // 199 Shalinor the Dark Elf
    {Kin::Elves, false, true, 230, 1},   // 200 Dark Elven Zhur'Urkahi
    {Kin::Elves, false, true, 231, 1},   // 201 Morgwath of the Dark Elves
    {Kin::Elves, false, true, 232, 1},   // 202 Elendiar of the Dark Elves
    {Kin::Elves, false, true, 233, 1},   // 203 Dryad
    {Kin::Elves, false, true, 234, 1},   // 204 Dryad Druid
    {Kin::Elves, false, true, 235, 1},   // 205 Dryad Fury
    {Kin::Elves, false, true, 236, 1},   // 206 Dryad Huntress
    {Kin::Elves, false, true, 237, 1},   // 207 Dryad Scout
    {Kin::Elves, false, true, 238, 1},   // 208 Dark Elven Priestess
    {Kin::Elves, false, false, 239, 1},   // 209 Elven Sorcerer
    {Kin::Elves, false, false, 240, 1},   // 210 Wood Elf of Tyr-Fasul
    {Kin::Elves, false, false, 241, 1},   // 211 Ice Elf Priestess
    {Kin::Elves, false, true, 242, 1},   // 212 Ice Elf
    {Kin::Elves, false, true, 243, 1},   // 213 Capo degli Elfi del Ghiaccio
    {Kin::Elves, false, false, 244, 1},   // 214 Forest Elf of Tyr-Hadar
    {Kin::Elves, false, true, 245, 1},   // 215 Dark Elven Zhuma'Sharil
    {Kin::Demons, false, false, 246, 1},   // 216 Demon Soldier
    {Kin::Demons, false, true, 247, 1},   // 217 Sakkara Demon
    {Kin::Demons, false, true, 248, 1},   // 218 Decaying Pirate
    {Kin::Demons, false, true, 249, 1},   // 219 Putrid Pirate
    {Kin::Demons, false, true, 250, 1},   // 220 Shadow Guard
    {Kin::Demons, false, true, 251, 1},   // 221 Iron Shadow Guard
    {Kin::Demons, false, true, 252, 1},   // 222 Fervent Shadow Guard
    {Kin::Demons, false, true, 253, 1},   // 223 Elite Shadow Guard
    {Kin::Demons, false, true, 254, 1},   // 224 Champion Shadow Guard
    {Kin::Demons, false, false, 255, 1},   // 225 Golden Shadow Guard
    {Kin::Demons, false, false, 256, 1},   // 226 Shadow Guard Champion
    {Kin::Demons, false, true, 257, 1},   // 227 Shadow Guard Mage
    {Kin::Demons, false, true, 258, 1},   // 228 Mighty Shadow Guard
    {Kin::Demons, false, true, 259, 1},   // 229 Fiendish Shadow Guard
    {Kin::Demons, false, true, 260, 1},   // 230 Infernal Shadow Guard
    {Kin::Demons, false, false, 261, 1},   // 231 Subservient Fire Demon of the Outer Rim
    {Kin::Demons, false, true, 262, 1},   // 232 Glorb Hunter
    {Kin::Demons, false, true, 263, 1},   // 233 Golden Glorb Hunter
    {Kin::Demons, false, true, 264, 1},   // 234 Bolting Terror
    {Kin::Demons, false, true, 265, 1},   // 235 Bolting Terror Elite
    {Kin::Demons, false, true, 266, 1},   // 236 Bolting Terror Magician
    {Kin::Demons, true, true, 267, 1},   // 237 Ilith'Bah, the Sakkara Demon
    {Kin::Demons, true, false, 268, 4},   // 238 Demon Lord
    {Kin::Dragons, false, true, 272, 1},   // 239 Wyvern
    {Kin::Dragons, false, true, 273, 1},   // 240 Flying Lizard
    {Kin::Dragons, false, true, 274, 1},   // 241 Gator Mortis
    {Kin::Dragons, false, true, 275, 1},   // 242 Raptor Carnis
    {Kin::Dragons, false, true, 276, 1},   // 243 Winged Varanidae
    {Kin::Dragons, false, true, 277, 1},   // 244 Sand Lizard
    {Kin::Dragons, false, true, 278, 1},   // 245 Ice Lizard
    {Kin::Dragons, false, true, 279, 1},   // 246 Fire Lizard
    {Kin::Dragons, true, false, 280, 1},   // 247 Draconis Mortis
    {Kin::Dragons, true, false, 281, 1},   // 248 Sisslith, the Ice Dragon
    {Kin::Dragons, true, false, 282, 1},   // 249 Sisslith, Guardian of Frostgard
    {Kin::Dragons, true, false, 283, 1},   // 250 Lorinor of Tyr-Fasul
    {Kin::Dragons, true, false, 284, 1},   // 251 Sirithcam, Guardian of Fire
    {Kin::Dragons, true, false, 285, 1},   // 252 Acutami of the Swamps
    {Kin::Dragons, true, false, 286, 1},   // 253 D'Cay, Lady of the Orcus
};
