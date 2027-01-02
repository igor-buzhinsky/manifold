# Data

Files that define the game rather than how it looks and sounds, so that they can be changed without building the game
again: restarting it is enough. The game reads them from the `data` directory next to its executable in a copy of the
game (see `cmake --install` in [README.md](../README.md)), otherwise from this one. The movement simulation
(`manifold_sim`) reads the ones in this directory; the unit tests use the defaults in code instead, so tuning a value
here doesn't break them, except a test that these files load without problems or warnings.

- `items.json`: all kinds of items, with their names, values, weights, chances, slots, armor classes and the damage
  and cooldowns of weapons, see the Items section of [DEBUGGING.md](../DEBUGGING.md#items). Their icons are listed under
  `ITEM_ICONS` of `assets/asset_mapping.json`. An item with a wrong field is left out, with a warning.
- `spells.json`: each spell by its key (`candlelight`, `levitate`, `waterbreathing`, `mass_heal`, `burning_hands`),
  which saves, the `cast` and `learn` commands and `SPELL_SOUNDS` of `assets/asset_mapping.json` use, with its `name` as
  the screen shows it, its `description` as the spellbook shows it, its `level`, a positive whole number, which only
  orders the spells of the spellbook so far (by level, then by name) and isn't shown, its `cost` in mana and
  `known_at_start_by`, how many characters of a new party know it: an integer from 0, so that it must be learned first
  (so far only with the `learn` command), to the `party.size` of `constants.json`, so that all know it. Who knows a
  spell is chosen at random, but so that no character of a new party knows 2 or more spells more than another. A save
  keeps the spells that each character knows, so a change of `known_at_start_by` affects only new games. A spell that
  lasts has its `duration` in seconds of game time, and a spell with a strength, such as the hit points that `mass_heal`
  heals or the damage that `burning_hands` deals, has its `effect_strength`, a positive whole number. Which of the two a
  spell has is in code (`spell_fields()` in `src/party/spells.hpp`), and a spell without one must leave its field out:
  Mass Heal takes effect at once, so it has no `duration`. The spellbook shows the duration, but not the strength: the
  description tells it with the placeholder `{effect_strength}`, e.g. `"Instantly heals {effect_strength} HP for all
  living party members."`, which a spell with a strength must have and other spells can't. What a spell does is in code,
  so a spell can't be added here.
- `level_layouts.json`: the settings of the two layouts of levels, `rooms` and `debug`. Each has a `probability`, how
  often it is chosen for a level relative to the other (0 for the debug layout, which is for testing and is only used
  when `--layout debug` asks for it, see [README.md](../README.md)), and the fields of `RoomLayoutConfig` and
  `DebugLayoutConfig` (`src/level/room_layout.hpp`, `src/level/debug_layout.hpp`) by their names, which those structs
  explain, such as the size of the grid, the number of layers (`layer_count`), the number of holes and ramps between
  layers, the chances of torches, doors and chests, how many monsters each layout has (`monster_count` of the room
  layout, and `monster_counts` of the debug layout, an object with the number of each type of monsters, `skeleton` and
  `zombie`) and how far from the start they stand at least (`monster_min_start_distance`, in metres), for the room
  layout how many monsters a group has (`monster_group_min` to `monster_group_max`), how much likelier a group is in a
  part of the level with the exit, a golden chest or a wooden chest (`monster_exit_weight`,
  `monster_golden_chest_weight`, `monster_wooden_chest_weight`), and how likely a group is to be of each type
  (`monster_type_weights`, an object with a weight of each type, 0 or more, at least one above 0: all monsters of a
  group are of one type, chosen with a chance proportional to its weight), and, for the debug layout, how much room
  around each monster stays free (`monster_clearance`, in metres) and whether it starts with a bag of one item of each
  kind in front of the player (`start_pile`, true or false).
- `constants.json`: the other constants, in groups:
  - `player`: the `radius` and `height` of the player's body in metres, how far the eyes, where the camera is, are
    below the top of the head (`eye_depth`, in metres, at most the `height`), `walk_speed` and `run_speed` in metres
    per second, `turn_speed` and `look_speed` (of the keys) in degrees per second, `jump_height` in metres, and
    `max_snap_slope`, the steepest slope (height per horizontal distance) that the player sticks to when walking down.
  - `party`: the number of characters of a new party (`size`), their `max_hp` and `max_stamina`, and the party's
    `max_mana` and `mana_regeneration` per second. A loaded party keeps its own hit points, stamina and mana, and their
    maximums. `action_cooldown` is how long a character can't act after casting a spell, in seconds, 0 or more; after a
    strike, it is the `cooldown` of the weapon in `items.json`. `starting_items` lists the keys of the items of
    `items.json` that each character of a new party carries, e.g. `"sandals"`; a key that comes twice gives two, and one
    that `items.json` doesn't have, also because the item is wrong and so left out, is an error. The characters have
    them equipped, the first item for each slot. `max_weight` is the most that the items of the party and all its
    characters may weigh together, without those that are equipped, and `max_equipped_weight` the most that those that a
    character has equipped may weigh, both in kilograms, above 0 and up to 1000000. `names` holds the lists that the
    names of new characters are drawn from (`NameConfig` in `src/party/party.hpp`): given names for men (`male`), for
    women (`female`) and for either (`other`), and `surnames`, which may be epithets such as "the Forgotten", all of
    printable ASCII characters, without spaces at their ends or two in a row. A name is a given name of the character's
    gender or of `other` and a surname, each pair at most `max_length` characters long (with the space) being equally
    likely; if none is that short, one of the shortest is drawn, after a warning. Names that the player types on the
    party screen are at most `max_length` characters long too. Characters of a party share no given name or surname
    while others are left. Each gender needs a given name, in its own list or in `other`, and there must be a surname.
    `attributes` holds how the attributes of each new character are chosen (`AttributeConfig` in
    `src/party/attributes.hpp`), three integers from 0 to 1000: each attribute starts at `base`, and then
    `random_points` points are added one by one to random attributes, none of which they raise above `max_initial` (at
    least `base`). The six attributes must have room for all points: at most 6 × (`max_initial` − `base`). Attributes
    that change later, e.g. with the `attribute` command, may be above `max_initial`, and a loaded party keeps its own.
  - `fall_damage`: how landing from a fall hurts each character (`FallDamageConfig` in
    `src/party/fall_damage.hpp`): the fastest landing that doesn't hurt (`safe_speed`, in metres per second), the
    landing speed that takes 100 hit points on average (`full_damage_speed`, faster than `safe_speed`), and the
    `spread` of each character's damage around that of the speed, as a part of it from 0 to 1 (0.3: up to 30% more or
    less). The damage grows with the square of the speed above `safe_speed`, and doesn't depend on `max_hp`.
  - `stamina`: how much stamina each character regains per second (`regeneration`), and how much running (`run_cost`),
    swimming (`swim_cost`) and floating in the water without moving (`float_cost`) cost per second, all 0 or more. Under
    water without Waterbreathing, `underwater_cost` comes on top of these. The costs add to the regeneration, so a
    `run_cost` of 2 with a regeneration of 1 takes 1 per second. A jump costs `jump_cost` (0 or more) at once. A strike
    with a weapon costs `strike_cost` (0 or more) for each second of the `cooldown` of the weapon in `items.json`, at
    once and only for the character who strikes. The party can start to run only while each living character has at
    least `min_to_start_running` (above 0, at most `party.max_stamina`), and jump only while each has at least
    `min_to_jump` (from 0 to `party.max_stamina`).
  - `water`: the chance that a level is flooded (`level_chance`), how far below the player's eyes at the start its
    surface is at least (`min_depth_below_eyes`, in metres; the surface is drawn uniformly from the bottom of the level
    up to there, without the heights that the next two forbid), how deep the water is at least on each floor that it
    covers (`min_depth_on_floors`, in metres; above 5% of `player.height`, from where footsteps splash), how far the
    surface is at least below each floor and from each ceiling (`min_gap_to_surfaces`, in metres, so that they don't
    flicker; a level where these leave no height gets no water, whatever its chance), the chance that the torches of
    each flame burn under water in a level (`burning_torch_chances`: `orange`, `blue`, `green`, each from 0 to 1), and
    how the player moves in water (`WaterMovementConfig` in `src/game.hpp`): the depth at the feet, as a part of the
    player's height, from which running is walking (`max_run_depth`) and from which the player swims (`swim_depth`, at
    least `max_run_depth`), the `swim_speed` in metres per second (at most `player.walk_speed`), to which walking slows
    down with the depth, how high above the surface the top of a ledge may be for a swimmer to climb onto it
    (`max_climb_above_water`, in metres), and the `stop_time` in seconds over which water slows down a fall into it.
  - `drowning`: how long the party holds its `breath` under water, in seconds, the least damage per second after that
    (`min_damage_per_second`, in hit points), how long it takes the damage that grows with the square of the time
    without air to reach 100 hit points (`full_damage_time`, in seconds; the damage per second follows it once it grows
    faster than the least one), and how many seconds of breath come back per second above water (`recovery`), see
    `DrowningConfig` in `src/party/drowning.hpp`.
  - `level_objects`: the weights of the flames of torches (`torch_flames`: `orange`, `blue`, `green`, which needn't add
    up to 1), the `golden_chest_chance`, and how a `wooden_chest` and a `golden_chest` are filled: how many items are
    drawn (`min_draws` to `max_draws`), which values the items may have (`min_item_value` to `max_item_value`), and the
    most that they may be worth together (`max_total_value`), see the Items section of
    [DEBUGGING.md](../DEBUGGING.md#items).
  - `item_piles`: the items that the party drops on the floor (`ItemPileConfig` in `src/world/item_pile.hpp`): how far in
    front of the player a drop puts its pile, where they face (`drop_distance`, in metres, less than the player's
    `radius`; a pile's radius is the rest of the player's), the four sizes of bags in `bags` (`small`, `medium`, `large`
    and `huge`, each with its `size` in metres and the `min_weight` of items in kilograms from which a bag has it; each
    larger and for heavier items than the one before, and `small` from 0), how many pixels of the bag's picture make a
    metre of a bag (`bag_texels_per_metre`, 64 as the textures of levels, so bags are as blocky as walls), by how much
    the floors of two piles may differ to be the same floor, which a drop can join (`same_floor_height`, in metres),
    and how much lower than the player's feet the floor of a drop may be (`max_drop_depth`, in metres, at least
    `drop_distance` and the player's `radius` together: a drop down a ramp of 45° is up to 1 m lower, one over a hole
    far more).
  - `monsters`: what monsters are like (`MonsterConfig` in `src/world/monster.hpp`), all types of them alike, since
    their navigation mesh is made for one body: the `radius` of their bodies and the `height` (at least 0.15 m) of the
    body that their navigation mesh is made for, the headroom they need, in metres, how close they come to the player
    (`approach_distance`, the gap between their bodies in metres, about touching), how fast the player pushes one out of
    the way (`push_speed`, in metres per second) and slides off one they stand on (`slide_off_speed`, in metres per
    second, above 0), and the highest step (`max_climb`, in metres) and steepest slope (`max_slope`, in degrees, above 0
    and up to 89) that they walk on, which shape their navigation mesh, how far apart the bodies of a monster and the
    player may be for it to attack the party (`attack_reach`, in metres, at least `approach_distance` and 0.05 m
    together, so that a monster that stopped near the player reaches them, and below about 0.2 m, since nothing between
    the bodies stops an attack, so that monsters don't reach through closed doors), and when they wake (see `Monsters`
    in `src/nav/monsters.hpp`): how far a dormant monster hears the player (`hear_distance`, in metres, with a path at
    most twice as long) and sees them (`sight_distance`, in metres), how much of the reach of hearing each closed door
    on the path takes away (`closed_door_muffling`, from 0 to 1, where 1 keeps out all sound), how far a waking monster
    wakes others (`alert_distance`, in metres, heard as the player is), and how far (`forget_distance`, in metres, at
    least `hear_distance` and `sight_distance`) and how long (`forget_time`, in seconds) the player must be away for an
    awake monster to become dormant again. What differs between the types of monsters is in `types`, an object with one
    object for each type, `skeleton` and `zombie` (`MonsterStats`): the `height` of their bodies in metres (at least
    0.15 m, and at most the `height` of the navigation mesh), which should fit the `body_height` of their sprites, so
    that these have 64 pixels per metre, their fastest `speed` in metres per second and their `acceleration` in metres
    per second squared, their `max_hp`, the least time between two attacks of a monster (`attack_interval`, in seconds,
    above 0), and the least and the most hit points that an attack takes from a random living character (`min_damage`
    and `max_damage`, integers of 1 or more), before the character's armor takes a random part of it, from 0 to the
    armor class of the equipped items (`armor_class` in `items.json`). A zombie is lower than a skeleton, without a head
    (1.47 m, not 1.7 m), slower (1.4 m/s, not 2 m/s), has more hit points (150, not 100), and deals 5 to 8 damage every
    2.5 s rather than 5 to 10 every 2 s.
  - `lighting`: the `candlelight` (`color` as linear RGB, `intensity` at 1 m, `range` in metres), the `intensity` and
    `range` of each `torch` and of the `exit`, the `fade_distance` over which lights fade out before they are left out,
    and the `level_ambient` light: the `chance` that a level has it and its `luminance`. `ambient_occlusion` darkens
    the ambient light in corners and next to obstacles, so that surfaces can be told apart in it
    (`AmbientOcclusionSettings` in `src/render/lighting.hpp`): whether it is `enabled`, the `radius` in metres within
    which surfaces occlude a point, the `strength` (an exponent: above 1 darkens more), the `bias` in metres by which
    an occluder must be in front, against noise, how many `samples` (points, 1 to 64) each pixel tests, and the
    `divisor` (1 to 8) of the resolution at which it is computed: 4 costs about 0.85 ms a frame at 1600 x 900 on an
    Intel UHD (TGL GT1), and 2 about 2.6 ms. `shadows`: whether shadow maps hold the `midpoint` between the nearest
    surfaces that face each light and that face away from it, rather than only the latter (`ShadowSettings` in
    `src/render/lighting.hpp`). Midpoints keep light from leaking into corners, such as the floor behind a wall, but
    drawing a shadow map costs about twice as much, which shows while a door moves near torches. The debug overlay
    changes the lights while the game runs, and its Reset lights button puts back these values.

Unlike `items.json`, `spells.json`, `level_layouts.json` and `constants.json` must be complete and right: each field
must be there, with a value of the right type and range, and an unknown field, such as a misspelt one, is an error too.
Some fields must fit together, such as the walk, which can't be faster than the run, also across files: the player must
be lower than a layer of rooms, the party's `max_mana` must pay for every spell, its `size` must not be below the
`known_at_start_by` of a spell, and its `starting_items` must be items of `items.json`, light enough for `max_weight`
and `max_equipped_weight`. Counts, attempts and the size of the debug level have upper limits, so that a typo with too
many zeros can't take all memory or time. The game also generates a level of each layout at the start, from one seed,
since some settings only fail together, such as tiles too narrow for the player. If anything is wrong, the game doesn't
start, and the log lists every problem with its file and field, e.g. `data/spells.json: levitate.duration is -1, not a
positive number`.

A save keeps the party's mana and spells but not the level, which is generated again from its seed. So a saved game
gives another level once `level_layouts.json` or the torch flames, the golden chest chance, the loot of chests or the
water of levels in `constants.json` change, as it does when assets change, or the items that chests can hold (see the
Items section of [DEBUGGING.md](../DEBUGGING.md#items)). A spell in effect lasts at most its new `duration` after
loading.
