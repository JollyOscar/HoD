// The in-game database: everything written by hand. Pure text, no engine. Pages: database_pages.h.
//
// In our own words, for somebody who is new to the game. Numbers that belong to one item, enemy or stage never go here:
// they are read from the player's files. How each rule was found: docs/research/hidden_passives.md and
// docs/HOD_MECHANICS_AND_TECH.md. A line starting with "? " is shown as "Not confirmed": use it for everything that was
// neither read in the game's code or files nor measured.
//
// A body is lines: "# " heading, "- " bullet, "? " not confirmed, "> key" link to another page, anything else a paragraph.
#pragma once

#include <array>
#include <string>

namespace harmony::database {

enum class Section { kStart, kRules, kCharacters, kGear, kSkills, kFood, kEnemies, kChapters, kModes, kCount };
constexpr std::array<const char*, static_cast<size_t>(Section::kCount)> kSectionNames = {
    "Start here", "How it works", "Characters", "Gear", "Skills", "Food & items", "Enemies", "Chapters", "Modes & options"};

// How each martial art is done, by its id: the game's own motion lists, and what its code asks for where it has none.
constexpr std::array<const char*, 11> kMartialInputs = {
    "Down, up, then attack",                                // Uppercut
    "Up, back, down, forward, then attack",                 // Tackle
    "RB, on the ground or once in each jump",               // Spin Kick
    "Up, back, down, forward, then attack",                 // Guardian Knuckle
    "Back, down, forward, then attack",                     // Danger Knee
    "Up, back, down, forward, then attack",                 // Sonic Strike
    "LB in the air, once in each jump",                     // Somersault
    "Forward, back, down, forward, then attack",            // Omnia Vanitas
    "Forward, down, back, forward, then attack",            // Forward Roll
    "Slide (crouch and jump), then jump during the slide",  // Sliding Kick
    "RB",                                                   // Guard
};

struct Topic {
  const char* key;
  Section section;
  const char* title;
  const char* keywords;  // more words the search finds it by
  const char* body;
};

inline constexpr Topic kTopics[] = {
    // ---- Start here
    {"start", Section::kStart, "New here? Read this first", "beginner tutorial goal what is this game first",
     "You are a vampire hunter inside one big castle map. Each chapter is one castle with one boss. Find the way to the boss, beat it, and open "
     "the chest it leaves behind. That is a clear, and it opens the next chapter.\n"
     "- You have 30 minutes per chapter.\n"
     "- There are no character levels. You get stronger through better gear and through your skills.\n"
     "- You keep everything you find, even when you lose.\n"
     "- You are meant to play chapters many times. Chests and enemies give something different each time.\n"
     "# The first hour\n"
     "- Pick one character and stay with them for a while: skills grow for the character that uses them.\n"
     "- Play Chapter 1 on Normal and open every chest you pass.\n"
     "- Between chapters, open your equipment and put on whatever has the higher number.\n"
     "- Buy a few Potions in the shop and equip one kind as your item.\n"
     "- Use your skills all the time. For most characters this is what makes the weapon stronger too.\n"
     "# Where to look next\n"
     "> topic:who\n> topic:stronger\n> topic:gear\n> topic:controls\n> topic:words"},
    {"who", Section::kStart, "Which character should I pick?", "best easiest character choose beginner",
     "Everybody can finish every chapter. They differ in how they get stronger.\n"
     "- You like swords and collecting: Soma or Alucard. They use the most weapons in the game.\n"
     "- You want one weapon that grows with you: Jonathan, Julius, Richter or Simon. Their whip gets stronger as their subweapons do.\n"
     "- You like magic: Charlotte, Shanoa or Yoko.\n"
     "- You like something unusual: Maria (animals and doves), Fuma (a retro sword fighter) or Sorin (a quickdraw swordsman made for this mod).\n"
     "Soma is a friendly first choice: he wears almost anything he finds, and nearly every enemy can give him a new ability.\n"
     "> char:1\n> char:2\n> char:3\n> char:4\n> char:5\n> char:6\n> char:7\n> char:8\n> char:9\n> char:10\n> char:11\n> char:12"},
    {"stronger", Section::kStart, "How do I get stronger?", "level up experience xp grow power weak",
     "There is no experience level. Four things make you stronger, in this order:\n"
     "- Skills. Using them (or collecting copies, for souls, dark magic and spells) raises their level. For almost everybody that also raises "
     "the attack of the weapon in hand, often by more than a better weapon would.\n"
     "- Gear. Armor lowers damage, weapons raise it, and many pieces have a hidden extra. This database lists them all.\n"
     "- Food. One buff at a time, for 5 to 30 minutes.\n"
     "- The mod's enemy cards: small bonuses that stay for good.\n"
     "> topic:growth\n> topic:skill_levels\n> topic:passives\n> topic:food\n> topic:cards"},
    {"gear", Section::kStart, "How do I get better gear?", "farm loot items where to find drop",
     "- Boss chests are the best source. Beat the boss, open the chest, repeat.\n"
     "- Purple chests come next. Learn where they are on the way to the boss.\n"
     "- Higher difficulties have better lists. The strongest gear only appears from Hard up, and the +1 and +2 gear on Hard+ and Legend.\n"
     "- Some gear only drops from one enemy. Open the item's page here: it lists every source and its chance.\n"
     "- The shop sells the basics and gets more once you have beaten Chapter 6.\n"
     "To hunt one item: open its page, press Add to wishlist, and use the farm planner in F6 > Loot. It ranks where to get it fastest.\n"
     "> topic:chests\n> topic:enemy_drops\n> topic:luck\n> topic:shop\n> topic:tiers"},
    {"controls", Section::kStart, "Buttons and moves", "controls keyboard keys gamepad how to jump open chest camera zoom map",
     "These are the game's standard buttons. You can change them under Help & Options > Button Config.\n"
     "- A: jump, and again in the air for a double jump. X: attack with your first hand. Y: attack with your second hand.\n"
     "- B: use a skill. There are four places for one: B alone, up + B, forward + B and down + B (the game calls these Hunter Skills).\n"
     "- RB: your character's own ability (Personal Skill), such as Soma's guardian soul or Shanoa's Magnes.\n"
     "- RT: open a chest, push a lever, read a book, agree to a Dual Crush.\n"
     "- LB: back-dash, a quick hop backwards.\n"
     "- Press the right stick: zoom. You can see the whole castle at once.\n"
     "# Moves everybody should know\n"
     "- Slide: crouch and jump.\n"
     "- Dive kick: in the air, hold down and jump. Bounce from enemy to enemy to stay in the air. The mod gives Charlotte one too.\n"
     "- Weapon special: many weapons have one. Roll down, down-forward, forward, then attack.\n"
     "? LT uses the item you carry. We have not checked that one; Button Config shows it.\n"
     "# Changing gear during a chapter\n"
     "You can only do that at the open books in the castle. With the mod, X at a book opens your saved loadouts.\n"
     "> topic:martial\n> topic:tech\n> topic:keys"},
    {"martial", Section::kStart, "Martial arts: how to do them", "input command combo stick direction quarter circle scroll jonathan julius richter maria",
     "Jonathan, Julius, Richter and Maria learn extra moves from scrolls.\n"
     "- Press the directions quickly one after the other, then attack (X).\n"
     "- Forward is the way you look, back the other way. So turned to the left, forward is left.\n"
     "- Diagonals count: \"down, down-forward, forward\" is one roll of the stick."},
    {"words", Section::kStart, "Words and short forms", "glossary meaning str int con mnd lck hp mp atk def",
     "- HP: your health. At 0 you die.\n"
     "- MP: what skills cost. It comes back by itself.\n"
     "- ATK, DEF: attack and defense.\n"
     "- STR: strength, for weapons. INT: intelligence, for skills. CON: constitution, a little defense. MND: mind, protection from fire, ice, "
     "lightning, holy and dark. LCK: luck, for drops.\n"
     "- Stars: how rare something is. The more, the rarer.\n"
     "- +1, +2: a stronger version of an item, made by this mod.\n"
     "- R. in front of a name: retro. From the 8-bit castle of Chapter 10.\n"
     "- Drop: what an enemy or chest gives you. Farming: doing something again and again for a drop.\n"
     "- Mastery: the level of a skill.\n"
     "- Host: the player who opened the room. Their mod options count for everybody in it.\n"
     "> topic:stats\n> topic:growth"},

    // ---- How it works
    {"damage", Section::kRules, "How damage is worked out", "formula attack defense hit calculate",
     "Your weapon's attack grows with STR, a skill's power with INT. The enemy's DEF lowers it, and then its weaknesses change the rest.\n"
     "# Exactly\n"
     "- Weapon: ATK = weapon + STR x (weapon / 64 + 0.25). The stronger the weapon, the more a point of STR is worth.\n"
     "- Skill: the same with the skill's power and INT.\n"
     "- Against DEF: (ATK - DEF / 2) x (256 - DEF) / 256.\n"
     "- Then the enemy's resistance to that kind of damage. If an attack has several kinds, the average counts.\n"
     "- Fire, ice, lightning, holy and dark attacks are also lowered by MND: x (256 - MND) / 256.\n"
     "- A hit never does less than 1.\n"
     "# What that means\n"
     "- DEF hurts many small hits more than one big hit.\n"
     "- On Hard+ and Legend enemies have more DEF, so weak fast weapons fall behind.\n"
     "- Hitting a weakness is worth more than a few points of STR.\n"
     "> topic:elements\n> topic:defense\n> topic:growth"},
    {"defense", Section::kRules, "How to take less damage", "def con mnd armor defense survive resist",
     "The same rule works for you: your DEF is all your gear's DEF plus half your CON.\n"
     "- DEF helps against everything.\n"
     "- MND only helps against fire, ice, lightning, holy and dark hits, on top of DEF.\n"
     "- Resistances on armor lower one kind of damage by that percentage. A negative number means you take more.\n"
     "- A few pieces do more than their numbers say, for example the Fury Plate and the Impervious pieces.\n"
     "- Blue enemy cards lower damage from regular enemies by 10% once you own 40.\n"
     "> topic:elements\n> topic:passives\n> topic:cards"},
    {"stats", Section::kRules, "What each stat does", "str int con mnd lck strength intelligence constitution mind luck",
     "- STR raises weapon damage. Each point adds 0.25 plus 1/64 of the weapon's attack.\n"
     "- INT raises skill damage in the same way: subweapons, souls, spells, glyphs and so on.\n"
     "- CON adds half a point of DEF.\n"
     "- MND lowers damage from fire, ice, lightning, holy and dark attacks by about 0.4% per point.\n"
     "- LCK adds 0.1% to every enemy drop and soul, and a little to the gear in chests. It also helps Charlotte catch spells.\n"
     "- HP and MP: everybody starts with 300 HP and 100 MP. Only gear and enemy cards change that.\n"
     "? Whether LCK also changes critical hits. The mod's own menu says so, but we have not found it in the game's code.\n"
     "> topic:damage\n> topic:luck"},
    {"elements", Section::kRules, "Weaknesses and resistances", "element slash strike pierce fire ice lightning holy dark weak",
     "Every attack has one or more kinds: slash, strike, pierce, fire, ice, lightning, holy or dark. Each enemy takes more or less from each.\n"
     "- An enemy's page here shows what it is weak to and what it resists.\n"
     "- If an attack has two kinds, the average of both counts.\n"
     "- That is why it pays to own weapons of different kinds, and not only the one with the highest number.\n"
     "> topic:damage\n> topic:status"},
    {"status", Section::kRules, "Poison, curse and stone", "ailment status effect petrify cure remedy",
     "- Poison: 3 HP per second for 30 seconds. Cure: Anti-Venom or Remedy.\n"
     "- Curse: your MP drains to 0 for 10 seconds, so no skills. Cure: Uncurse Potion or Remedy.\n"
     "- Stone: you can't move. Press buttons and shake the stick to break free sooner.\n"
     "The chance to catch one is 100% minus your resistance to it, so armor with 100 makes you immune. Some attacks of yours can do the same "
     "to enemies: their pages show how likely it is.\n"
     "The Fool's Tablet and the Skull Ring keep you poisoned or cursed as long as you wear them.\n"
     "> topic:elements\n> topic:passives"},
    {"mp", Section::kRules, "MP and how it comes back", "mana magic regeneration recover mp",
     "Skills cost MP. It comes back by itself, faster with some gear.\n"
     "- \"MP recovery +N\" on an item adds N / 5 MP per second. Several items add up.\n"
     "- Astral Ring: skills cost HP instead of MP.\n"
     "- Astral Brooch and Blood Cloak: every hit you take gives a little MP.\n"
     "- Tea, Coffee, Milk and Cream Soda give MP over time, but count as your one food buff.\n"
     "- Hearts from candles give MP back. A curse takes it all.\n"
     "- Green enemy cards raise recovery by 1.25% each.\n"
     "- The host can switch on Bonus MP Recovery or Infinite Mana.\n"
     "> topic:passives\n> topic:options"},
    {"growth", Section::kRules, "Why your weapon gets stronger", "mastery weapon attack growth subweapon whip book",
     "This is the most important hidden rule. A weapon's page shows two numbers, for example ATK 3 to 60. The first is with no skills, the "
     "second when all skills that count for your character are at level 9. Every skill level moves you a small step from the first to the second.\n"
     "- Whip users (Jonathan, Julius, Richter, Simon): use every subweapon, not only your favourite.\n"
     "- Soma: his souls count, and a copy of a soul is a level.\n"
     "- Charlotte: her absorbed spells count.\n"
     "- Your character's page here lists exactly which skills count.\n"
     "- Weapons with one number, such as most swords, don't grow. They are strong from the start.\n"
     "The mod also counts a few skills the original game forgot, so some weapons go past their old maximum.\n"
     "> topic:skill_levels\n> topic:stronger"},
    {"skill_levels", Section::kRules, "How skills level up", "mastery level 9 15 copies experience use skill xp",
     "Two systems, depending on the kind of skill:\n"
     "- By use: subweapons, glyphs, Yoko's spells, Maria's beasts and Sorin's moves. Hitting enemies with the skill gives it experience.\n"
     "- By copies: souls, dark magic and Charlotte's spells. Every copy you own is one level.\n"
     "# Levels\n"
     "- The original game stops at level 9. Damage rises evenly from level 1 to 9, and some skills throw more projectiles at 5 and 9.\n"
     "- The mod adds levels 10 to 12 once you have unlocked Hard+, and 13 to 15 with Legend. They go on at the same pace.\n"
     "- Skills that don't attack stay at 9 or fewer. Their page says how many copies help.\n"
     "# Faster\n"
     "- The host's Mastery XP option multiplies experience. The mod's standard is 5x.\n"
     "- A Master Ring adds the normal amount once more. Two of them: three times.\n"
     "- 20 blue enemy cards: +25%.\n"
     "> topic:growth\n> topic:options"},
    {"enemy_drops", Section::kRules, "How enemy drops work", "drop chance rate soul item monster percent",
     "Each enemy has up to three things to give: a normal item, a rare item and a soul (souls only for Soma).\n"
     "- The game checks the rare item first, then the normal one. You get at most one of the two, and the soul is rolled apart.\n"
     "- Items your character can't use never drop for you. So an enemy that seems to give nothing may give something to somebody else.\n"
     "- Every point of LCK adds 0.1%.\n"
     "- Each Thief Ring or Ebisu Raiment you wear adds 5 to LCK's part and multiplies the result by 1.5. Two of them do it twice. Soul Eater "
     "does the same for souls.\n"
     "- The mod gives +15 LCK on Hard+ and +30 on Legend, for enemies and chests, and works like one or two more Soul Eaters for souls.\n"
     "- Gambler Glasses show the chances in the game's own Monster Compendium.\n"
     "# Small chances are a little better than they look\n"
     "Because of how the game rolls its dice, a listed 1% is really about 1.8%, 2% about 2.7% and 5% about 5.7%. We worked this out from the "
     "game's code; nobody has counted thousands of kills. Pages here show the listed chance.\n"
     "> topic:luck\n> topic:pity"},
    {"chests", Section::kRules, "Treasure chests by color", "chest purple green blue brown red gold boss loot mimic",
     "- Boss chest: appears when the boss dies. The best list of the chapter.\n"
     "- Purple: rare gear.\n"
     "- Green: gear.\n"
     "- Brown: food, starter armor and a bit of gold. Some are mimics, an enemy that bites when you open it.\n"
     "- Red: a bag of gold.\n"
     "- Blue: alone it has a list of its own. With other players it always holds a Water of Life, which revives a fallen friend.\n"
     "# How it rolls\n"
     "- One roll per chest and player. Everybody gets their own item, also from chests a friend opens.\n"
     "- First comes the chest's own list, then a shared pool of ordinary items that your character can use.\n"
     "- Items you can't use leave the list, and their share goes to the pool. So the same chest is worth different things to different characters.\n"
     "- LCK adds about 0.01% per point to each listed piece of gear. That is little: luck matters more for enemies.\n"
     "- Each item's page here lists the chests that have it, with the chance for your character on each difficulty.\n"
     "# With friends\n"
     "If several of you press open at nearly the same moment, the mod gives everybody one item per player who made it. The window is a host option.\n"
     "> topic:pity\n> topic:coop\n> topic:options"},
    {"luck", Section::kRules, "Is luck worth it?", "lck thief ring ebisu soul eater drop rate farming",
     "For enemy drops and souls: yes. Many of them are 2% to 5%, and 20 LCK adds 2%. For chests: hardly.\n"
     "- Thief Ring, Ebisu Raiment: better item drops from enemies. They work together, also two of the same.\n"
     "- Soul Eater: the same for souls.\n"
     "- Several foods give LCK for a while.\n"
     "- Gold enemy cards give +1 LCK each, for good.\n"
     "Example: a 2% drop with 20 LCK is 4%. With one Thief Ring it is (4 + 0.5) x 1.5 = 6.75%. With two it is (6.75 + 0.5) x 1.5 = 10.9%.\n"
     "> topic:enemy_drops\n> topic:chests\n> topic:cards"},
    {"food", Section::kRules, "How food and buffs work", "buff eat potion meal duration stack timer",
     "Food heals at once, and many meals also raise your stats for a few minutes.\n"
     "- Only one buff at a time. Eating something else with a buff replaces the old one, even if the old one was better.\n"
     "- Food without a buff, such as a Potion, leaves your buff alone.\n"
     "- Careful: Tea, Coffee, Milk and Cream Soda count as a buff and wipe a stat buff.\n"
     "- Dying ends the buff.\n"
     "- Some food is spoiled: it hurts, and may poison you. Its page says so.\n"
     "- A Blessed Ankh makes healing items heal 30% more. It does not change the buff.\n"
     "Food that lies in the castle is eaten the moment you touch it.\n"
     "> topic:shop\n> topic:passives"},
    {"death", Section::kRules, "Dying, skeletons and coming back", "die revive water of life skeleton game over",
     "Alone, dying ends the chapter. With other players you become a skeleton.\n"
     "- A skeleton can walk, jump and throw bones, but has no gear effects, skills or items.\n"
     "- A friend with a Water of Life can revive you. Those come from blue chests; only the player who opens the chest gets it.\n"
     "- If everybody is a skeleton, the chapter is lost.\n"
     "- With the mod you can come back by yourself: standard is 5 kills as a skeleton. The host can choose a time instead, both, or off.\n"
     "- With the mod you still get your share of chests while dead.\n"
     "? Each death takes time off the clock, often said to be 3 minutes. Players report it; we have not checked it.\n"
     "> topic:coop\n> topic:options"},
    {"coop", Section::kRules, "Playing with friends", "online coop multiplayer party host players",
     "- Up to 6 players, all in the same castle at the same time.\n"
     "- Everybody gets their own loot from every chest. Nobody can take something from you.\n"
     "- Every extra player gives the boss 40% more HP. So two players still win faster than one.\n"
     "- Split up for the chests and switches, meet at the boss.\n"
     "- Two players close together can do a Dual Crush.\n"
     "- The host's difficulty and mod options count for all.\n"
     "- G marks a spot on everybody's map, and arrows show where friends are.\n"
     "> topic:dual_crush\n> topic:death\n> topic:options"},
    {"dual_crush", Section::kRules, "Dual Crush: the team attack", "team special unity skill crush partner",
     "Two players who stand close together can join for one big attack. It costs both of them 60 MP.\n"
     "- One holds up on the D-pad and presses RT. The other then presses RT as well.\n"
     "- Which attack it is depends on the two characters. The Skills section lists them all.\n"
     "- On Hard+, Legend and in Endless the mod makes it stronger, so that it keeps up with the enemies' HP.\n"
     "- Every pair with Sorin does his own: sixteen cuts, then the screen breaks like glass. Nobody can be hurt meanwhile.\n"
     "> topic:coop\n> topic:mp"},
    {"passives", Section::kRules, "Hidden effects of gear, all of them", "hidden passive effect ring cloak accessory unlisted secret",
     "Many armor pieces and accessories do something that the game only hints at. We read these in the game's code. Each item's page tells you "
     "the effect with its number; this page tells you how they combine.\n"
     "# Only the best one counts\n"
     "- Running speed, sliding, back-dash. Two pairs of fast boots are no faster than one.\n"
     "# They add up\n"
     "- Everything else: MP recovery, subweapon power, Master Ring, Miser Ring, Thief Ring, Soul Eater, the sun and moon pieces and so on.\n"
     "# Good to know\n"
     "- The Tough Ring makes the stun after a hit LONGER in the original game. The mod's Tough Ring +1 makes it shorter.\n"
     "- The plain Daikoku armor does nothing extra: its effect has the value 0.\n"
     "- The Impervious pieces block a hit completely about 8% of the time.\n"
     "- Sun and moon pieces look at your PC's clock: 6:00 to 18:00 is day.\n"
     "- As a skeleton all effects are off.\n"
     "# Not in the database\n"
     "? How much more gold the Gold Ring gives and how many more hearts the Heart Brooch gives. We found the effects, not the exact size.\n"
     "? Whether enemies see you worse in the Cape of Invisibility. We only found that it hides your picture.\n"
     "> topic:stack\n> topic:stats"},
    {"stack", Section::kRules, "Does it stack?", "stack two rings same effect combine double",
     "Short answers:\n"
     "- STR, INT, CON, MND, LCK, HP, MP, DEF and resistances: yes, everything you wear is added.\n"
     "- Two of the same ring: yes, if you own two and its effect adds up.\n"
     "- Running, sliding and back-dash speed: no, only the best one.\n"
     "- Two food buffs: no, the new one replaces the old one.\n"
     "- Food and gear: yes.\n"
     "- Enemy cards: yes, on top of everything.\n"
     "> topic:passives\n> topic:food\n> topic:cards"},
    {"shop", Section::kRules, "The shop and gold", "buy sell money gold hunters emporium price",
     "- The shop's basic goods are there from the start. More arrive once you have beaten Chapter 6.\n"
     "- An item's page here shows its price and when the shop has it. Most good gear is never sold.\n"
     "- Items with a price of 0 can't be sold.\n"
     "- F12 in the sell menu (press twice) sells your extra copies at once.\n"
     "- With a Miser Ring your gold makes you stronger: +1 attack per million you own, up to +10. The +1 ring goes up to +20.\n"
     "- The host's Gold option multiplies gold. The mod's standard is 2x.\n"
     "> topic:gear\n> topic:options"},
    {"tech", Section::kRules, "Movement tricks", "speedrun glitch corner boost triangle jump backdash cancel fps",
     "None of this is needed to win. Players found these; most are easier at 60 frames per second (F7 or F6 > Graphics).\n"
     "- Triangle jump: dive kick off walls as fast as you can. The quickest normal way to move for most characters.\n"
     "- Kick bounce: dive kick from enemy to enemy, or off a friend, to stay in the air.\n"
     "- Back-dash cancel: a back-dash cuts off a subweapon, and crouching cuts off the back-dash. Repeat to throw very fast.\n"
     "- Corner boost: dive kick onto the very last edge of a ledge and you keep the kick's speed as you fall.\n"
     "- Slides and dive kicks have damage of their own, and some gear raises it.\n"
     "? The exact timing of each trick. These come from players' guides and were not measured here.\n"
     "> topic:controls\n> topic:passives"},

    // ---- Modes & options
    {"tiers", Section::kModes, "The four difficulties", "normal hard hard+ legend difficulty tier unlock multiplier",
     "- Normal and Hard are the original game, unchanged.\n"
     "- Hard+ is new: twice the HP of Hard, 1.5x its attack, 1.2x its DEF, and enemies move 15% faster.\n"
     "- Legend is new: four times the HP of Hard, 2.25x its attack, 1.44x its DEF, and 30% faster. Extra enemies in places.\n"
     "- DEF stops growing where it is high already, so some chapters get less. Each chapter's page here has its exact numbers.\n"
     "# What you get for it\n"
     "- Better chest lists. +1 gear starts on Hard+, +2 gear on Legend.\n"
     "- +15 LCK on Hard+, +30 on Legend, for enemies and chests, and more souls.\n"
     "- Enemy cards: 1% per kill on Hard+, 3% on Legend.\n"
     "- Skill levels 10 to 12 with Hard+ unlocked, 13 to 15 with Legend.\n"
     "# Unlocking\n"
     "- Hard+: beat Chapter 6 on Hard. Legend: beat Chapter 6 or 11 on Hard+. Or switch on Free Play in F6 > Expansion.\n"
     "- Change the difficulty with LB and RB on chapter select.\n"
     "> topic:options\n> topic:cards\n> topic:gear"},
    {"rush", Section::kModes, "Boss Rush", "boss rush yamato route exclusive",
     "One boss after the other, without the way there. You pick the first and last chapter and the difficulty in F6 > Boss Rush, or choose it "
     "under the last chapter on chapter select.\n"
     "- Every boss still leaves its chest.\n"
     "- One weapon only comes from here: the Yamato, from Ryukotsuki's chest on Legend, 0.5% per run, for Soma, Alucard and Sorin. Luck does not "
     "change that chance.\n"
     "> item:3:240\n> topic:endless\n> chapter:11"},
    {"endless", Section::kModes, "Endless", "endless wave survive score",
     "Random bosses, each a wave, until you lose.\n"
     "- Each wave gives enemies 10% more HP and 5% more damage than the one before, and makes them 2% faster (up to 30%).\n"
     "- Chests get better as well: one difficulty higher at waves 9, 16 and 23, up to Legend.\n"
     "- Boss Rush's special weapon is not in Endless.\n"
     "> topic:rush\n> topic:tiers"},
    {"survival", Section::kModes, "Survival", "versus pvp fight players",
     "The original game's fight of players against each other: the last one standing wins. A match lasts 3 minutes. The mod's difficulties don't "
     "apply here.\n"
     "> topic:coop"},
    {"options", Section::kModes, "Options that change the numbers", "f6 host settings mastery xp gold luck infinite mana god mode slider",
     "These are in F6 > Expansion. In a room the host's choice counts for everybody. What is set right now is listed at the end of this page.\n"
     "- Mastery XP: how fast skills that level by use grow. Gold: how much you find.\n"
     "- Bonus Luck: extra LCK for everybody, for enemies and chests.\n"
     "- Charlotte's and Shanoa's absorbing: how easily they learn from enemies' magic, and how many copies at once.\n"
     "- Soma's soul bonus: works like more Soul Eaters.\n"
     "- Bonus MP Recovery, Infinite Mana, God Mode.\n"
     "- Party-Size Boss HP: 5% or 10% more boss HP per extra player, on top of the game's own 40%.\n"
     "- Self-revive for skeletons, and the windows for opening chests together.\n"
     "- Pity protection and the Loot Randomizer.\n"
     "The chances in this database are without extra luck. The randomizer changes where things are, so while it is on, the places listed here "
     "are not right.\n"
     "> topic:pity\n> topic:randomizer\n> topic:luck"},
    {"randomizer", Section::kModes, "Loot Randomizer", "random seed shuffle loot",
     "Shuffles which item is found where. Everybody in the room has the same shuffle, made from a number called the seed. The same seed always "
     "gives the same shuffle.\n"
     "While it is on, the drop places in this database show the normal game, not the shuffled one.\n"
     "> topic:options\n> topic:chests"},
    {"pity", Section::kModes, "Pity: protection from bad luck", "pity rare drop guaranteed dry streak 5 star",
     "Counts chests that could have given you a 5-star item but didn't. After enough of them the chance rises, up to a sure one.\n"
     "- Gentle (the mod's standard): starts after 25 such chests, sure at 50.\n"
     "- Strong: starts after 12, sure at 25.\n"
     "- Only items that chest really has can come, and first those you don't own yet.\n"
     "- Chests without a 5-star item for you don't count.\n"
     "> topic:chests\n> topic:options"},
    {"cards", Section::kModes, "Enemy cards", "card compendium blue green gold collect bonus",
     "Every enemy has one card. It drops only on Hard+ (1% per kill) and Legend (3%). One copy each; you keep it for good, for all characters.\n"
     "- Gold (bosses): +1 LCK each.\n"
     "- Green (the small bosses of Chapters 10 and 11): MP comes back 1.25% faster each.\n"
     "- Blue (everybody else) count together:"},
    {"extras", Section::kModes, "Achievements, auras and colors", "achievement aura palette color color customization",
     "Only for looks and pride: none of it changes the game's numbers.\n"
     "- Achievements: main menu > Achievements, or F6 > Achievements.\n"
     "- Auras: a glow round your character. Each is unlocked by one achievement, or all of them by collecting every enemy card.\n"
     "- Color palettes: recolor your character. Friends see it too.\n"
     "Auras and colors are under Customization in the main menu.\n"
     "> topic:cards"},
    {"keys", Section::kModes, "The mod's keys", "keyboard shortcut hotkey f1 f2 f3 f5 f6 f7 f8 f9 f10 f11 f12",
     "- F6: the mod's menu, with this database. It is also in the main menu, and in the menu with the compendiums (lobby and grimoires).\n"
     "- F1: loot feed, switch player. F2: FPS counter. F3: warp to the boss (host or alone).\n"
     "- F5: start the chapter again, or go back to the lobby.\n"
     "- F7: 30 / 60 frames per second. F8: difficulty display. F9: patch notes.\n"
     "- F10: next song. F11: full screen. F12: sell extra copies in the shop.\n"
     "- G: mark the place you stand on for your friends.\n"
     "- Number pad: music.\n"
     "In F6 a controller works too: LB and RB change tabs, A picks, B goes back.\n"
     "> topic:controls\n> topic:options"},
};

struct Guide {
  const char* title;  // under the name
  const char* play;   // how they play, in lines like a topic's
};

inline constexpr std::array<Guide, 13> kGuides = {{
    {"", ""},
    {"Collects the souls of enemies",
     "Soma can take the soul of nearly every enemy he kills, and each soul is an ability. He also uses more weapons than anybody else.\n"
     "- Attack souls: put up to four on B, up + B, forward + B and down + B.\n"
     "- Guardian souls: work while you hold RB or switch them on with it.\n"
     "- Enchantment souls: work by themselves while equipped.\n"
     "- A second copy of a soul raises its level. More souls also raise the attack of weapons that grow.\n"
     "- Wear a Soul Eater when you hunt souls."},
    {"Swords, shields and dark magic",
     "Alucard hits hard with swords from the start and can use shields. His dark magic comes from scrolls, so he needs luck with chests and "
     "enemies rather than practice.\n"
     "- A copy of a dark magic scroll is a level.\n"
     "- He can turn into mist, which gets him to ledges just out of reach.\n"
     "- Try every weapon's special (down, down-forward, forward + attack): many of the best ones are his."},
    {"The whip that grows with every subweapon",
     "Jonathan starts weak and grows a lot, because his whip gets stronger with the level of his subweapons.\n"
     "- Use every subweapon you find, a little of each, instead of only the best.\n"
     "- He also learns martial arts from scrolls: moves you do with the stick and a button."},
    {"A whip in every direction",
     "Julius can swing his whip in all directions: hold attack and move the stick. He is strong from the start.\n"
     "- His whip also hangs on to magnets: keep the button held.\n"
     "- Omnia Vanitas lets him slip through attacks, leaving only his aura behind.\n"
     "- His subweapons raise the attack of his whip."},
    {"Martial arts",
     "Richter fights at close range with his whip and martial arts.\n"
     "- His tackle and kicks carry him through a room quickly.\n"
     "- His subweapons raise the attack of his whip."},
    {"Learns the magic enemies cast",
     "Shanoa takes glyphs out of the air. When an enemy casts a spell and a sign appears, stand near it and hold up.\n"
     "- Her glyphs level up by use and raise the attack of her glyph weapons.\n"
     "- Magnes (RB): hold near a magnet, pull away from where you want to go, and let go. It costs no MP."},
    {"Catches spells in her book",
     "Charlotte's book catches enemy magic. Hold RB in front of a spell: what you catch enough of becomes yours.\n"
     "- A copy of a spell is a level, and every spell makes the book itself stronger. Collect all of them.\n"
     "- Look for INT on gear: her damage is magic.\n"
     "- The mod gives her a dive kick and lets the host make absorbing easier."},
    {"Fire, ice and lightning",
     "Yoko has only three spells, but they are strong and level up by use, so she is powerful early.\n"
     "- Look for INT, and for MP recovery: she casts all the time.\n"
     "- She can use the Philosopher's Stone, which revives."},
    {"Doves and four holy beasts",
     "Maria fights with doves and calls beasts. She is small and fits where others don't.\n"
     "- The beasts level up by use and raise the attack of her doves.\n"
     "- The tortoise protects her from attacks.\n"
     "- She can use the Philosopher's Stone, which revives.\n"
     "- Low CON: keep your distance."},
    {"The 8-bit hero",
     "Simon looks and moves like the original from 1986. A strong whip and classic subweapons.\n"
     "- His subweapons raise the attack of his whip.\n"
     "- The retro subweapons of Chapter 10 are a good fit for him."},
    {"The 8-bit swordsman",
     "Fuma comes from an old samurai game. He is small and quick, with a sword and throwing weapons.\n"
     "- His three subweapons level up by use and raise the attack of his sword.\n"
     "- He fits under low ceilings."},
    {"The mod's own swordsman",
     "Sorin was made for this mod. He keeps his sword in the sheath and cuts as he draws it.\n"
     "- Hold X and let go the moment the sheath glints: a perfect draw. Everything else he does is built on it.\n"
     "- Perfect draws fill his focus. With five, B alone starts his awakened form.\n"
     "- He uses his own swords, and most swords and katanas of Soma and Alucard."},
}};

struct GroupText {
  int id;
  const char* name;
  const char* how;
};
inline constexpr GroupText kWeaponGroups[] = {
    {0, "Bare hands", "No weapon at all. Only for fun."},
    {1, "Special sword", "Flies out of your hand and hits at a distance."},
    {2, "Daggers", "Very fast and very short."},
    {4, "One-handed swords", "A fair mix of speed and reach."},
    {5, "Two-handed swords", "Slow, wide and heavy."},
    {6, "Rapiers", "A quick thrust straight ahead."},
    {7, "Whip swords", "A blade that reaches far, like a whip."},
    {8, "Katanas", "A long quick cut."},
    {9, "Axes and scythes", "Slow and heavy, with a wide swing."},
    {10, "Knuckles", "The shortest reach and the fastest hits."},
    {11, "Maces and rods", "Heavy blunt weapons."},
    {12, "Guns and throwing weapons", "Hit from far away."},
    {14, "Shields", "Held in the second hand for defense. Some have a special move."},
    {15, "Staff", "Yoko's weapon."},
    {16, "Book", "Charlotte's weapon. Also catches enemy magic."},
    {17, "Whips", "Long reach. Grow with your subweapons."},
    {18, "Spears", "Long thrust, a little slow."},
    {19, "Glyph weapons", "Shanoa's. Grow with her glyphs."},
    {20, "Other", "Tonfas, nunchakus and Maria's doves."},
};
constexpr const GroupText* WeaponGroup(int id) {
  for (const GroupText& g : kWeaponGroups) {
    if (g.id == id) return &g;
  }
  return nullptr;
}

constexpr std::array<const char*, 6> kSlots = {"Armor", "Head", "Body", "Back", "Legs", "Accessory"};

struct EffectText {
  std::string text;
  bool unsure = false;
};

// What an armour piece's effect does (its number and value: record +14 and +44; read by sub_8245E2B0). Empty = none.
inline EffectText Effect(int effect, int value) {
  const std::string v = std::to_string(value < 0 ? -value : value);
  const auto tenths = [](int n, int by) {  // n / by, one decimal
    const int t = (n * 10 + by / 2) / by;
    return std::to_string(t / 10) + (t % 10 ? "." + std::to_string(t % 10) : "");
  };
  const std::string own = " Two of them add up.";
  switch (effect) {
    case 1: return {"You run " + v + "% faster. Only the fastest piece you wear counts."};
    case 2: return {"Your slide is " + v + "% faster and longer. Only the best piece you wear counts."};
    case 3: return {"Your kicks (dive kick, slide, spin kick) do " + v + "% more damage."};
    case 4: return {"Each dive kick in a row without touching the ground does " + v + "% more damage."};
    case 5: return {"The game's Monster Compendium shows the chance of every drop."};
    case 6: return {"MP comes back faster: +" + tenths(value, 5) + " MP per second. Several items add up."};
    case 7: return {"HP comes back by itself: +" + tenths(value, 5) + " HP per second."};
    case 8: return {"MP comes back while you walk: +" + tenths(value, 3) + " per second."};
    case 9: return {"HP comes back while you walk: +" + tenths(value, 3) + " per second."};
    case 10: return {"Better chance for enemy souls: (chance + LCK part + 0.5%) x 1.5." + own};
    case 11:
      return value == 0 ? EffectText{"Its effect (more gold) has the value 0 in the game's files, so it does nothing.", false}
                        : EffectText{"You find more gold. How much more is not confirmed.", true};
    case 12: return {"Skills that level by use get the normal experience once more: 2x with one, 3x with two."};
    case 13: return {"Your gold makes you stronger: +1 attack per million you own. The plain ring stops at +10, the +1 ring at +20."};
    case 14: return {"Better chance for enemy items: (chance + LCK part + 0.5%) x 1.5." + own};
    case 15: return {"Skills cost HP instead of MP. It never takes your last HP."};
    case 17: return {"Every hit you take gives you " + v + " MP."};
    case 18: return {"More hearts appear. How many more is not confirmed.", true};
    case 19: return {"Hits don't push you back until you are hit three times in a row."};
    case 20: return {"You are poisoned as long as you wear it."};
    case 21: return {"You are cursed as long as you wear it: no MP, so no skills."};
    case 23:
      return value > 0 ? EffectText{"You are stunned " + v + "% LONGER after a hit. Its name promises the opposite, but this is what the game does.", false}
                       : EffectText{"You are stunned " + v + "% shorter after a hit.", false};
    case 24: return {"+" + v + " to all five stats by day (6:00 to 18:00 on your PC's clock)."};
    case 25: return {"+" + v + " to all five stats at night (18:00 to 6:00 on your PC's clock)."};
    case 26: return {"The Cross and the R. Boomerang do " + v + "% more damage."};
    case 27: return {"You take " + v + "% less damage, but every hit throws you back."};
    case 28: return {"About " + tenths(value, 10) + "% chance to block a hit completely. LCK helps a little."};
    case 29: return {"Every hit also costs you " + v + "% of your max HP."};
    case 30: return {"You move " + v + "% slower."};
    case 31: return {"Hearts give " + v + "% more MP."};
    case 32: return {"Enemies that touch you are hurt."};
    case 33: return {"All subweapons do " + v + "% more damage. Several items add up."};
    case 34: return {"After you are hit, your DEF is " + v + "% higher for 10 seconds."};
    case 35: return {"Your picture fades out. Whether enemies notice you less is not confirmed.", true};
    case 36: return {"Your back-dash is " + v + "% faster and longer. Only the best piece you wear counts."};
    case 37: return {"Food and potions heal " + v + "% more HP. The buff stays the same."};
    case 38: return {"You can't be poisoned."};
    case 39: return {"You can't be cursed."};
    case 40: return {"You can't be turned to stone."};
    case 41: return {"Enemies' DEF counts " + v + "% less against you."};
    case 42: return {"Healing from blood is " + v + "% stronger."};
    case 43: return {"You do " + v + "% more damage, and take " + v + "% more."};
    default: return {};
  }
}

}  // namespace harmony::database
