# City view

Float over a province as a town, in the spirit of the old Total War settlement view.
Work happens on the branch `city-view`.

## State

- Done: a scene (`in_game_city_view`) that replaces the map, a button in the province window header, mouse and keyboard control, four times of day, shadows, water, trees, city walls. The town follows the province's population and fort level while the game runs.
- Copenhagen (province 372) has town files in `assets/city`. Every other province on land gets an invented town. Another real city only needs its own files there, no code: see "Files per province".
- What the game does shows in every town, in the spirit of Rome: Total War. See "What the game changes" below.
- Copenhagen has the prototype's 19 place names, each with a dark plate. N hides and shows them. Invented towns have no names.
- Every town has sounds that follow its religion, size, works, harbour and wars. See "Sounds" below.
- In the browser prototype but not here yet: street level.

## Code

- `src/city/city_gl.*` draws a town. It knows nothing about the game: it gets a town file, four pictures, a camera and a `look` (year, walls, time, hour).
- `src/city/city_life.*` turns a plain list of facts (`happenings`) into models and smoke for the renderer, and a `layout` says where they go in this particular town. It knows nothing about the game state either, so it can be tried outside the game.
- `src/city/city_places.cpp` reads a real city's places file into such a `layout`.
- `src/city/city_scene.*` connects it to the game: scene properties, input, and `look_around`, which reads the province into `happenings`. That only runs in `on_game_state_update` and when the view opens, never while drawing.
- `src/city/city_gen.*` invents a town when there is no town file. It knows nothing about the game or the graphics, and returns the same bytes and pictures a baked town would have, plus a `plan` of the ground it kept free for what the game builds.
- `src/city/city_size.hpp` says how far an invented town reaches for its number of townspeople.
- `src/city/city_peoples.*` reads `assets/city/peoples.txt`, which says how each culture builds and where each religion worships. It knows nothing about the game.
- `src/city/city_sound.*` decides what is heard (`listen`) and mixes it (`sounds`). It knows nothing about the game. `city_sound_scene.*` gives it the game's volume settings and its files.
- Hooks: `game_scene.cpp` (`switch_scene`), `system_state.cpp` and `user_interactions.cpp` (mouse), `gui_province_window.cpp` (button), `assets/alice.gui`, `assets/alice.gfx`, `assets/localisation/en-US/alice.csv`.

## What the game changes

| In the game | In the town |
| --- | --- |
| townspeople | how far the town has grown |
| each factory in the province | its own works, by trade: mills, heavy industry with saw-tooth halls, bottle ovens, breweries, timber yards, tanks, shipyards. Grows with the level, smokes while it has workers, scaffolding while it is built or extended |
| railroad 1, 2, 3 | station and trains, more trains, a second line |
| naval base | more ships and cranes |
| ships lying in port | the same number of warships, sail or steam |
| fort 1, 2 and up | walls and moat, then outworks with guns |
| own and allied regiments here | a camp on the common to the south |
| enemy regiments, siege, occupation | a camp to the north, gun smoke, fires |
| rebels, high militancy | fires |
| conquered in a war | blocks in ruins for half a year, then scaffolding, and whole again after six years |
| foreign rule after a conquest, or an occupation | guards and the owner's flag at the market and the gates, fewer as nationalism wears off over 20 years |
| won back by a country with a core | the flag at the same places for two years, no guards |
| any other change of hands | a little building for two years |
| blockade | no traffic, an enemy line in the Sound |
| gas light, light bulbs, electric light invented | street lamps and brighter windows, see "Street lights" |
| date | snow in winter, where the province lies far enough north or south |

The traces of a conquest come from three things the game saves: the province's nationalism, which starts at 20 years in a peace treaty, the date it last changed hands, and the `war_torn` modifier in Divergences of Darkness and HPM. `damage_of` in `city_life.cpp` turns them into 0 to 1. The ruins are not in the town file: `look::scars` tells the shader where to press the houses down to broken walls. The game doesn't say whether a change of hands without nationalism was a war, so that never gives ruins. A province taken from a subject nation does get nationalism, and so looks conquered.

In Copenhagen the filled-in land waits for the game as well: the rail yards for railroad 2, the shipyard island for naval base 2, the north harbour for naval base 3, and the industrial quay for eight factory levels.

A real city's layout is read from its places file, Copenhagen's from `372_places.txt`. An invented town gets one from `set_aside` in `city_gen.cpp`.

## Street lights

Towns are dark at night until the owner of the province has the inventions, in Copenhagen as in invented towns:

| Invention | In the town |
| --- | --- |
| none of them | no street lamps, and few and dim windows at night |
| `gaslights` | lamp posts with warm light, and more and brighter windows |
| `edison_light_bulb` | brighter, paler windows |
| `electrical_lighting` | taller lamps with white light, and everything above |

`look_around` reads the inventions, never the technology behind them: gas light comes from organic chemistry in the base game and HPM, and from inorganic chemistry in Divergences of Darkness, but the inventions have the same names in all three. A mod that renames them gets dark towns. Electric light needs no gas light first.

The renderer gets a list of lamps and looks up in the mask and the zones when the ground under each is built over, so lamps follow the growing town and the fall of the walls. `make_lamps` also works out how well lit each spot of ground is, and keeps it in one picture that the ground and the walls of houses use. Lamps in ruins are out. Everything depends on `night` from the sky, so it shows at dusk (3) and night (4); the posts can be seen by day.

Invented towns get their lamps from `light_streets` in `city_gen.cpp`. A real city has them in `<province>_lamps.txt`, made from its pictures and houses by

    python tools/city_lamps/lamps.py assets/city 372

which needs Pillow, NumPy and SciPy. Streets the picture hardly shows can be added in `tools/city_lamps/<province>_streets.txt`. Run it again if the town file or its pictures change.

To see it without the game, `tools/city_look/city_lights.cpp` draws the pictures listed in `street_lights.txt` and `copenhagen_lights.txt`. Actions does so in `city-look.yml` and keeps the pictures with the run.
Build these tools with Clang: g++ 13 with `-O2` gives invented towns a church and farms stretched far out of shape, which Clang and the Windows compiler don't.

## Place names

`layout::names` in `city_life.hpp` holds the names of a town, and a real city's come from the `name` lines in its places file. Each has a spot in metres with its height, the year it first shows, and whether it needs the walls to be up or gone. City Hall, the lakes and the ramparts are localisation keys (`alice_city_name_...`), the rest are the names themselves.

`names_layer` in `city_scene.cpp` is the interface element that lies over the town. It asks `renderer::on_screen` where each spot is, and skips names outside the picture, nearer than 40 m or farther than 3 km, and names that would cover one earlier in the list. Houses in front don't hide a name. The text is laid out once, each time the view opens.

An invented town gets names by filling in the same list. `city_gen` doesn't record where its landmarks are yet.

## Sounds

`listen` in `city_sound.cpp` turns the same `happenings`, `look`, `layout` and camera the picture is made from into volumes, so a real city needs nothing of its own. Every sound has a place in the town. It grows louder as the camera comes closer, and comes from the side it lies on.

| Sound | When |
| --- | --- |
| church bells, call to prayer, gong, handbell | by the `faith` of the province's dominant religion in `peoples.txt`: `church`, `mosque`, `pagoda`, `temple`. None for `none`, and none while enemies or rebels are about |
| market and carts | more with more townspeople, little at night, in a siege or a revolt |
| birds | by day, away from winter and war |
| waves, gulls, ship's bell | where there is a quay. Gulls by day |
| ship's whistle | with steamers or steam warships in port. Neither bell nor whistle under blockade |
| looms, hammers, saws, engines | textile mills, heavy industry and shipyards, timber, and the rest. Only with workers, half as loud at night |
| train whistle | railroad 1 and up, not during a war here |
| cannon and muskets | enemy regiments and sieges, from the enemy camp. Cannon now and then from a blockade, muskets from rebels |
| fire | wherever `life::update` lights fires |
| cheering, then bells | when enemies and rebels are gone while the view is open. The game isn't asked who won |
| wind | from high up, and in snow |

- The files are in `assets/city/sound`: MP3, one channel, 32 kHz, 64 kbit/s. `bed` sounds go round and round, and the code joins their ends. `cue` sounds come now and then. `parts` in `city_sound.cpp` ties a file to a sound, and a cue can have several files. A missing file is named in the console and is silent.
- Sources and licences: `assets/city/sound/CREDITS.md`. Keep it with the files. `tools/city_sound/prepare.py` cuts the originals down and says which seconds are used.
- Volume is the game's sound effects times its master volume, on the same scale as the game's own effects on Windows. The sounds stop when the game mutes itself because another window is in front. They also fall silent half a second after the last picture, whatever closed the view.
- They don't go through `sound_win.cpp`, which plays one effect at a time. miniaudio, which the Linux version already used, opens the sound card, and our own code mixes.
- The files are read the first time a town is opened with the sound on, and decoded on another thread. They then take about 35 MB of memory for as long as the game runs.

Actions tries the rules and the mixing on each push that changes them (`city-sound.yml`), and keeps a few towns as `.wav` files to listen to (`city-sound`).

## Files per province, in `assets/city`

Named by the province id from the game files, here with Copenhagen's 372. A real city needs all seven. Pictures must be PNG, because JPEG reading is switched off in this project.

- `372_land.png` countryside, `372_town.png` built-up ground, `372_far.png` the wider land.
- `372_mask.png` red: year a spot is built over, minus 1740 (255 is never). Green: zone kept clear while the walls stand. Blue: moat.
- `372_zones.png` land that is only filled in when something is built there. Red: rail yards. Green: north harbour. Blue: shipyards. Alpha: industrial quay.
- `372.city` little-endian: `CITY`, then version 1, number of parts and number of blocks (7) as u32. Per part: x and z offset (f32), first index, index count, base vertex (u32). Then seven block lengths (u32) and the blocks:
  1. vertices, 28 bytes: position 4 x i16 (5 cm units), life 4 x i16, normal 4 x i8, linear colour 4 x u8, info 4 x u8
  2. indices, u32
  3. trees, 7 x i16: x and y in 1/8 m, height and radius in 1/10 m, birth year, death year, flag
  4. to 7. western and eastern earthworks: positions 3 x i16 and indices u32

- `372_places.txt` where the game puts what it builds, and how the city grew. Plain text with one thing per line, `#` starts a remark. Places are metres east and north of the middle (so north is minus Z), and a direction in radians counter-clockwise from east. Lists are used from the top.

| Line | What it is |
| --- | --- |
| `people <townspeople> <year>` | the year the real city had that many, smallest first. At least one line. |
| `works <east> <north> <direction>` | a factory |
| `yard` and the same three numbers | a shipyard on the shore, facing inland. Without any, shipyards stand among the works. |
| `quay` | a ship along a quay, facing along it |
| `crane` | on the quay, reaching out over the water |
| `navy`, `anchorage`, `blockade` | warships in port, those there is no room for, and the enemy line |
| `bastion`, `outwork` | on the wall and in front of it, facing out |
| `fire` | among the houses, for fires and for ruins after a war. Keep it some 60 m from a landmark. |
| `post` | an open spot for guards, facing the way they look |
| `friends`, `foes` | camps, clear of the city at its largest |
| `rail <east> <north> <east> <north> ...` | a railway from its station outwards. The first is used from railroad 1, the rest from railroad 3. |
| `lane <east> <north> <east> <north> ...` | where trading ships sail, at most one |
| `wall_top <metres>` | height of the wall, 8.6 if left out |
| `ramparts yes` or `no` | room for guns and mills on the wall, yes if left out |
| `mills yes` or `no` | windmills on every other bastion, yes if left out |
| `name <east> <north> <up> <year> <walls> <text>` | a place name, the most important first. The year is the one it first shows, 0 for always. Walls is `always`, `with_walls` or `without_walls`. The text runs to the end of the line and is a localisation key or the name itself. |

`372_lamps.txt` is an eighth file a city can do without: one street lamp a line, metres east and north. Without it the streets stay dark. See "Street lights".

Everything but `people` can be left out, such as quays in a city without a harbour. A mistake in the file keeps the view from opening, and the console names the line. Actions reads every places file the same way on each push that changes one (`tools/city_places`), which checks the writing but not whether a spot is a sensible one.

`life` is birth year, death year, a flag (1 only without walls, 2 only with walls), and the number of the zone a building waits for (1 to 4, 0 for none). Everything rises and sinks from these in the shader, so changing the year costs nothing.
`info` is storey height x 10, window style (0 none, 1 house, 2 works), a random seed, and wall height x 2.

The ground is 6.8 km square with its middle at 0, 0. X is east, Z is south.

## Copenhagen

The `372` files except `372_places.txt`, which is written by hand, were made from the browser prototype "Victoria 2 city view", which is in `tools/city_bake/prototype`, by running its own code for houses, towers and windmills and saving the result. The pictures are its WebP pictures saved as PNG without loss.

- 44 parts, 1.79 million vertices and 15,600 trees. About 80 MB in all, of which `372.city` is 60 MB. GitHub rejects files over 100 MB.
- The windmills on the ramparts are drawn by `city_life`, with turning sails. They stand on every other bastion while the province has a fort. The sails turn 4.9 m out from the middle of the mill, because its foot reaches 4.6 m.
- Sources, licences and what is reconstructed or invented: `assets/city/CREDITS.md`. Keep that file with the town files.

Without `372.city` Copenhagen gets an invented town. If `372.city` is there but a picture or `372_places.txt` is missing, the city view does not open, and the console says why.

To make the files again after a change in the prototype, with Node and with Python and Pillow:

    cd tools/city_bake
    npm install
    node bake.mjs prototype ../../assets/city
    python pictures.py prototype ../../assets/city

`bake.mjs` finds its code in `app.js` by the section headings, and stops if one of them is gone.

Buildings with a birth year of 3001 to 3004 in the data belong to filled-in land, so the prototype in the browser no longer shows them. The pictures and `data.json` come from a script that needs the Rezone Copenhagen data and isn't in this repository.

To look at the prototype, run `npx http-server prototype` in the same folder and open the address it gives. It fetches three.js, earcut and its fonts from the internet.

## Population to size

`town_year` in `city_scene.cpp` turns townspeople (everyone but farmers, labourers and slaves, times four) into the year the real city was that big, from the `people` lines in its places file. Before the first line and after the last the town stands still.

Invented towns use `city_gen::year_of` instead: there a "year" is only a scale of size, from 800 to 4 million townspeople.

`city_size.hpp` says how far an invented town reaches: 12,000 people on each square kilometre up to 100,000, and after that it fills up as well as spreads, as Copenhagen did. It stops spreading at 2 million and only gets taller from there. Roughly, before water and ragged edges:

| Townspeople | From the market | People on a km² |
| --- | --- | --- |
| 20,000 | 0.7 km | 12,000 |
| 100,000 | 1.6 km | 12,000 |
| 200,000 | 1.9 km | 18,000 |
| 500,000 | 2.3 km | 31,000 |
| 1 million | 2.6 km | 47,000 |
| 2 million | 3.0 km | 71,000 |

The detailed ground is a square that reaches 3.4 km to each side, so a larger town would need a larger ground.

## Invented towns

`site_of` in `city_scene.cpp` describes the province: culture (seven ways of building), religion, terrain, rivers and the direction of the sea. The province id is the seed, so a province always gets the same town and nothing is saved.

### Peoples

`assets/city/peoples.txt` ties the names in a game's `common/cultures.txt` and `common/religion.txt` to a way of building (`houses`) and a building at the market (`faith`). It covers every culture and religion in the base game, Divergences of Darkness and HPM 0.4.6, apart from the base game's polar bears. The three use different names: Arabs are the group `arab` in the base game and `semitic` in Divergences of Darkness, for example.

- A culture's own name goes before its group's, so a group needs one word and only its exceptions need more.
- A name may stand in the file once. After a mistake none of the file is used, and the console names the line.
- A name that isn't there is written in the console. Its houses then go by the continent, and its place of worship is a church.
- `northern` becomes `new_world` in America, Oceania and Australia.
- Another mod needs its new names added here and no code.

The file is read each time an invented town is opened. Actions reads it the same way on each push that changes it (`tools/city_peoples`), and looks up a few names from each of the three.

### Streets and houses

Roads and a market come first, then streets that divide the land into blocks, then houses along the blocks. Each block carries the number of townspeople it takes before the town reaches it; over half the houses are later replaced by taller ones. Northern, southern and new world towns get ramparts and a moat, the others a stone wall.

It takes about half a second and 20 to 60 MB while a town is opened. To check it without the game, or to write a town to disk:

    clang++ -std=c++20 -O2 -I src/city tools/city_gen/city_gen_test.cpp src/city/city_gen.cpp -o city_gen_test
    city_gen_test check 1 60

Use clang, as above. GCC 15 makes a different town, with churches and farms drawn out of shape.

`tools/city_look/city_look.cpp` draws a town to a picture without the game, for instance three years after a conquest, and `city_past_test.cpp` checks the rules for it. Actions runs both on each push that changes how a town is made or drawn (`city-look.yml`), and keeps the pictures as `city-look`.

## Building

Pushing to `city-view` builds a Windows package in Actions. It reuses the last build, so small changes are quick.
