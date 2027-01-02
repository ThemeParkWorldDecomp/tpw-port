# Changelog

## 0.9.0 (not released yet)

### New Features

- The launcher's Mods box now shows who made each mod beside its name (By CornyDonkeh, for example), without opening its row
- Each mod's row in the launcher's Mods box now says what the mod does to your saved parks, and the launcher asks before you turn on or off a mod that parks can come to depend on
- When a saved park needs rides this game doesn't have, the message now names the mod they come from
- A park you save with mods on now keeps a list of them. When it needs a mod that is off, or that this game doesn't have, the message names that mod. A park saved with no mod on is the same file as before, and published parks never carry the list
- When a park was not opened because a mod it needs is off, the launcher now offers to turn that mod on. When turning it on is not enough, it says what is missing
- New mod: Friendlier sideshows. Visitors enjoy a game at a sideshow more and mind a loss less. Not in online parks. Off until you turn it on in Mods (Thanks @CornyDonkeh)
- New mod: Large crowds. Visitors go on coming past 1,500, up to 10,000. A park that has grown past what the original game can hold needs the mod to open; without it the park is kept as it was. Not in online parks. Off until you turn it on in Mods (Thanks @CornyDonkeh)
- New mod: Refresh saved capacities. Shops, toilets and sideshows in your saved parks get the larger capacities you have set in the game's settings files. The change stays in the park once you save it. Not in online parks. Off until you turn it on in Mods (Thanks @CornyDonkeh)
- New mod: Live service counter. The status panels of shops, toilets and sideshows show how many visitors are being served right now, instead of last month's customers. Not in online parks. Off until you turn it on in Mods (Thanks @CornyDonkeh)
- The Linux AppImage now updates itself. Press Update and Relaunch, and the launcher downloads the new AppImage, checks it, puts it in the old one's place and opens it. If the new version does not open, the old one comes back. An AppImage from before this version cannot do it yet, so download this one by hand, for the last time
- Discs from before version 2.0 (the US 1.0 and 1.1 discs, and older European ones) can now be brought to 2.0 by the launcher, on any system. Drop the disc and EA's free 2.0 update, `TPPatchTwoEUROAMER20000324a.exe`, together or one after the other, in any order. The launcher reads the update and never runs it, and uses only files that are exactly the 2.0 game's. It used to ask for a Windows computer to apply the update on

### Bug Fixes

- On Linux, the launcher now also looks for updates on computers without curl, such as a new Ubuntu desktop, by using wget. It used to find no updates there, and did not say why. Where neither is installed, it now says so
- Fixed the update button opening the download page when an older copy of the launcher, kept from before the last update, was opened by mistake. "Update and Relaunch" in an older copy now takes you to the newest version, and on a Mac an update removes the older copy's app. If your launcher still opens the download page, open STP/TPW Launcher from Applications (on Windows, from the Start menu, and on Linux, from the applications menu)
- On a Mac, "Update and Relaunch" with a second launcher open now asks you to close the other one after about 10 seconds. It used to wait 5 minutes and then blame a game
- Fixed parts of the bridges in the SimCoaster/TPI mod's Land of Invention and Polar Zone worlds vanishing, such as the floor under your feet in first person: every part now stays while any of it is in view (the launcher converts the Theme Park Inc worlds again once)
- Fixed the first person view going into the side walls of the tunnels, and seeing through them, in the SimCoaster/TPI mod's Arabian Nights and Polar Zone worlds: you now stay a step away from the walls
- The log file and Export logs hide your name, home folder, computer name, e-mail address, network addresses and drives' names however the system writes them, with new tests that try every spelling on macOS, Linux and Windows
- The anonymizing covers the names of screens, televisions, headphones and gamepads: a model's name stays, your own words become a *
- The anonymizing covers your online account's name and the names of parks you save, publish or download
- The anonymizing covers the line that says how the launcher was started: a text to type and the address of an online server of your own are left out
- Every start of the launcher puts the log file that is already there through the same rules, and a check that runs on every change to the code guards that each new log line goes through them
- What the launcher and the game print in a terminal, what Windows collects in the log file and the list a crash leaves are anonymous like the log file's own lines
- A name in a very long line, or in text a Windows tool prints as UTF-16, is hidden in the log file too, with a test that plants a made-up player and searches every byte the launcher writes
- The installers' last-build.log hides everything the log file hides: your name in every spelling, your full name, other accounts, the computer, drives, network addresses, e-mail addresses and passwords
- Android's own log and the lines tpw_launcher --check-updates and --write-icon print name no file, folder or player
- Macs with an Intel processor: the game no longer quits by itself when it divides by zero, which the original does in a few places and which Apple's own chips, Windows and Linux already let pass
- In a park with more visitors than its limit, the bus or ferry no longer waits up to 150 seconds at its stop before it takes visitors home
- A damaged saved park whose list of visitors, staff and rides points outside the game's memory is no longer loaded: the game says so and keeps the file as it was. Before, the game could crash or spoil the park
- If the computer goes off in the middle of an update and the launcher no longer opens, typing `themepark` in a terminal now brings the version from before back. It used to ask you to install again
- If an update is cut off while it unpacks the new version's source, the next update now picks up from there. It used to refuse every update after that, with "The source folder has changes of its own"
- Opening the launcher twice in the same moment no longer makes one of the two close at once
- An update that fails because the disk ran full now says that the build failed. It used to say that the build finished but made no launcher
- On Windows, the launcher is now in the Start menu for players whose user name has letters Windows' own language does not use, such as a Japanese name on an English Windows. It used to be left out
- On Windows, an install or update no longer goes wrong when Windows still has one of the new files open at the moment they are put in place. On Windows on ARM it could end, now and then, with no launcher at all
- On Windows on ARM, Update and Relaunch with a second launcher open now asks you to close that one first, as on the Mac
- On Windows, typing `themepark` in the moment an update puts the new version in place no longer does nothing now and then
- In the Flatpak, the update button no longer tells players who downloaded the .flatpak file themselves to type `themepark update`, a command they do not have. It opens the release page with the new Flatpak instead
- A disc from before version 2.0, dropped alone, is now called that, with the name of the update that completes it. The launcher used to ask some players for the very disc they had just dropped
- EA's 2.0 update, dropped alone, is now recognized, and the launcher says that it needs the game's disc
- A game folder that was patched on Windows no longer shows "Language pack refused" for its own Dutch, Italian and Polish text

## 0.8.0 (2026-12-31)

### New Features

- New mod: Unlimited staff. Hire as many staff as you like, with no limit per job. Not in online parks. Off until you turn it on in Mods (Thanks @CornyDonkeh)
- New mod: Quick-fire staff. Fire a worker with one click in the All Staff list. The game does not ask if you are sure. Off until you turn it on in Mods (Thanks @CornyDonkeh)
- New mod: Admission price guide. The ticket price screen shows which prices your visitors find cheap, fair or too high. Off until you turn it on in Mods (Thanks @CornyDonkeh)
- New mod: Pinned visitor inspector. Hold Ctrl and click a visitor to follow them, with their cash, happiness and needs on the screen. Off until you turn it on in Mods (Thanks @CornyDonkeh)
- New mod: Cheat menu (F10). The game's own cheats as buttons, in one menu that F10 opens. Not in online parks. Off until you turn it on in Mods (Thanks @CornyDonkeh)
- New mod: Patrol manager. Draw numbered patrol zones on the park map, and send as many staff as you like to each. Off until you turn it on in Mods (Thanks @CornyDonkeh)

### Bug Fixes

- Fixed visitors' shadows blinking on the ground when the camera is far out, with Zoom out further or Free camera on. With Cloud shadows on, light streaks and patches also no longer flash over the ground as the camera moves
- Fixed scenery, rides and ground of a very large park (about 300 rides, shops and features) vanishing or blinking when seen from far away, with Zoom out further or Free camera on
- Fixed cloud shadows jumping between behind and in front of the water and other see-through things as the camera zooms out or moves over a wide view, with Cloud shadows on
- Fixed river banks and some other textures missing stripes on some old graphics cards, with the background's light blue showing through (Thanks RetroGamer02 on Discord)

## 0.7.0 (2026-12-26)

### Bug Fixes

- Fixed the clouds overhead having the wrong colours in every park, such as yellow in Lost Kingdom and magenta in Land of Invention: the sky now has the original's colours (Thanks @BlueDragon992, tpw-port #141)
- The build now always reads its own copies of the EGL, OpenGL ES and Wayland headers that SDL brings too, whatever is in /usr/local, and a test checks every library the launcher is built with (tpw-port #142)
- The pictures in `data/Init/512` are no longer required either, as with those in `data/Init/400` since 0.6.6: the game never reads them (its smallest start pictures are the 640 ones), so a disc where they differ or are missing no longer keeps Play locked
- The launcher now counts the files Play needs: "772 of 773 needed files" on a card that is not ready, "Ready to play (all needed files matched)" on one that is. Before, one missing file could read as "799 of 817 confirmed", and "all files matched" stood beside "17 files of a different version (not used)"
- A folder in a drop that the system does not let the launcher open is now named in the log file, with the reason, instead of being passed over without a word
- Fixed the first person view stopping where a path meets a bridge or a tunnel in the SimCoaster/TPI mod's Arabian Nights, Land of Invention and Polar Zone worlds: you can now walk from the path over the bridges and through the tunnels, both ways (Thanks slappyhead on Discord)
- Fixed the game crashing now and then when several sounds start at once (seen on Linux on entering Wonder Land; every system had the fault): each sound is now decoded with its own working memory, so sounds that start together also no longer crackle (Thanks RetroGamer02 on Discord)
- Fixed the game stopping while it started, before the intro movies or right after the lobby, at a game size of 1280x720 and at other sizes between the ones its start-up pictures were made for (such as 1152x648 and 960x720). Once such a size was saved from the options panel, the game could not start again until it was changed. Every size the launcher and the options panel offer now starts (Thanks RetroGamer02 on Discord)
- The start-up and loading pictures of a disc that lacks one size's folder now show another size's pictures, with a line in the log, instead of stopping the game
- Export logs and the log file now also hide your name where it is a folder's name outside your home folder: a drive a Linux desktop mounted (/media/name/drive), a folder on another disk (D:\name), and name@computer
- Fixed a possible crash, or a sound stopping early, when the game opens a file while music, speech or another long sound is playing
- Fixed macOS asking whether to reopen windows at every start after the launcher or the game had crashed, which held the start up until it was answered: the next start now goes straight on

### Changes

- The launcher's update button is now "Update and Relaunch": one press updates the launcher and then opens the new version by itself, with no second button to press. It waits while you are in the middle of something (discs being checked, an open box, a game still playing) and says so. For launchers installed by the install command on Windows, macOS and Linux; the others keep "Update"

## 0.6.6 (2026-12-25)

### Bug Fixes

- Fixed the macOS install stopping with "'intmath.h' file not found" on a Mac with another FFmpeg in /usr/local (Homebrew's place on Intel Macs): the build now always reads its own copies of FFmpeg, zlib, libarchive and xz (Thanks @ambermemorydoll, tpw-port #142)
- Fixed a European PC CD whose 17 pictures in `data/Init/400` differ (such as a 2005 Spanish one) staying at "800 of 817" with Play locked: the game never reads those pictures, so they are no longer required

## 0.6.5 (2026-11-28)

### New Features

- Android (preview): Sim Theme Park and Theme Park World on Android phones and tablets (Android 11 or later, with Vulkan), with touch controls and game controller support, an interface sized for small screens, and a launcher that imports your own copy of the game. It is an early preview: CI builds it as a test package, and it is not yet offered as a download (Thanks @mario910, tpw-port #135)
- A dropped translation's language is now also read from its letters for Polish, Czech, Hungarian, Romanian, Greek and Turkish, beside Russian, Ukrainian, Belarusian and Bulgarian; one that is not clear is still named by you (tpw-port #128)
- Linux: the launcher is now also a single AppImage file on the release page, with nothing to install: download STP-TPW-Launcher-0.6.5-x86_64.AppImage, make it executable (chmod +x) and run it; it runs on Ubuntu 22.04, Debian 12, Fedora 36 or newer and keeps your games, saves and settings in the same folder as the other Linux launchers (Thanks @mrdeathjr28, tpw-port #136)
- Windows: the install command now asks where to install the launcher, as Windows installers do: press Enter for the usual folder or type another one (anywhere you can write without administrator rights). Running it again, `themepark update` and the launcher's Update button keep using the folder you chose
- Uninstalling: `themepark uninstall` removes the launcher installed by the install command (its folder, the `themepark` command and the Start menu, Applications or menu entry) after asking you, on Windows, macOS and Linux, and the Flatpak's too. Your games, saves and settings are kept for a new install unless you add `--all` (`-All` on Windows). The README has the line for an install whose command is gone

### Bug Fixes

- Fixed the launcher passing over a translation whose language folders are not inside `data/Language` (such as a zip of just its `American` and `English` folders): a translation is now found by its files' contents wherever they are in the drop (a folder of any name, nested folders, the top of a zip, 7z or RAR archive), checked and added like any other, and offered in Settings as "Russian (Unofficial)" for that one (Thanks @Nitablade, tpw-port #128)
- Fixed a drop of text files that are no translation (English text, or the game's own files) saying nothing about them: the launcher now says why they were not added, and a program dropped on it (such as a translation's installer) is named, never run, with a note to unpack it first (tpw-port #128)
- Fixed litter bins in the SimCoaster/TPI mod's worlds gathering more and more flies that no handyman ever cleared, until no other particle effect in the park could start: as in Theme Park Inc, a bin now fills with each use, gets dirty when it is full enough (flies round it, and visitors near it like it less), and handymen empty the dirty bins near them (the launcher converts the Theme Park Inc worlds again once; Thanks slappyhead, Pixus and Addable13)

### Changes

- tpw-port and tpw-mods are now open source under the GNU GPL, version 3 or later (the LICENSE file in each), and the launcher's Licenses box says so; the original game's code and data stay EA's, and you still use your own copy of the game (Thanks @Decidetto, tpw-port #138)

## 0.6.4 (2026-11-27)

### New Features

- A new setting, Hide lightning flash (off by default): lightning no longer flashes the whole screen, as it does over Halloween World on the world selection screen; the bolt is still drawn and its thunder still heard (Thanks @johhnyjefferson34133, tpw-mods #9)

### Bug Fixes

- Fixed flying tours (such as Jurassic Tours, or the Flying Pelican in the SimCoaster/TPI mod's worlds) built on land bought after the park opened flying off the map once the park was saved and loaded again: they now stay over the park and land when their ride time is up (Thanks Addable13)

### Changes

- Two switches for the bright rectangles flickering on the ground around rides and shops on some NVIDIA cards, off by default and set by hand in launcher.ini (or the environment) for testing: ground_pad_nearer=4 draws the ground under rides and shops a little behind their bases, and gl_error_drain=1 keeps an OpenGL error left by an earlier call from turning a texture off, and writes the first such errors to the launcher log (Thanks @johhnyjefferson34133, tpw-port #125)

## 0.6.3 (2026-11-24)

### Bug Fixes

- In the SimCoaster/TPI mod's worlds, a visitor's umbrella seen in first person (walking around the park, or on a ride that shows the visitors up close) is now held in their hand, off to one side, as in the original, instead of floating over the middle of their head (Thanks slappyhead)
- Fixed the boats of The Great Lake in the SimCoaster/TPI - New Worlds, Rides and Sprites mod's Land of Invention sailing under the lake's water, which showed most in first person: they now float on the water, and as in the original they stay out on the lake and their riders beam on and off, instead of the boats sailing back under the ride's building (the launcher converts the Theme Park Inc worlds again once) (Thanks Addable13 and slappyhead)

### Changes

- Arabian Nights' tunnel in the SimCoaster/TPI mod's worlds loses its rubble roof once its land is bought: paths can be built across its top from plateau to plateau while visitors still walk through the tunnel underneath, and in first person you can walk over the top without falling in, or through the tunnel both ways (Thanks slappyhead)

## 0.6.2 (2026-11-22)

### New Features

- A new Mac setting, Fill Around Camera: full screen fills a MacBook's whole screen, the sides of the camera notch included, instead of leaving a black band above the game (Thanks @djlongy for the report and the fix, including the Cmd+Ctrl+F toggle, tpw-port #131 and #137)
- Visitors who buy from the Umbrella Shop in the SimCoaster/TPI mod's worlds now walk around holding their umbrella, as in the original, and keep it through rides, shops and saves; an umbrella also keeps a little of the rain, storms and snow off their mood (the launcher converts the Theme Park Inc worlds again once)

### Bug Fixes

- Fixed the launcher refusing copies of the PlayStation disc that lack the small file naming the game's program: it now starts them the way a PlayStation does, and their rides convert like any other copy's
- Fixed the launcher refusing an unofficial translation as having a "damaged compressed glyph" when its fonts end some letters early, as the game's own fonts do. A translation is now named by its language (from a known release, its own letters, or by asking you once) instead of "English (Unofficial)", a disc with the same text in two folders is listed once, a translation with a few letters its fonts do not draw is added and says which and where, one whose character tables are the other edition's than its fonts gets the right ones so the park's name no longer shows one letter off, the older US and European discs' own English text is no longer taken for a translation, and dropping a changed version replaces the one added before (Thanks @Nitablade)
- The launcher no longer calls a translation pack, a translated US Windows CD or an early US Windows CD an "older pressing" of the European disc: a pack dropped alone says whether its language was added, a US disc is named as the US Windows CD, a translated disc no longer counts its own translated files as missing (dropped on editions that are already ready it says "Language added", otherwise it names only what is really missing, on an untranslated copy of that disc), a disc that holds the game only inside an installer now says so and asks you to install it and drop the installed folder, and the result lists up to three problems one by one and counts the rest
- The park gate and ride signs in a Russian (or other Cyrillic) unofficial translation now show Russian letters instead of accented Latin letters and question marks
- A park in the SimCoaster/TPI mod's worlds built with a SimCoaster Bonus Disk ride no longer crashes the game when it is opened without the Bonus Disk added: the park is kept as it was and the game says which ride it needs
- Fixed rides, shops, paths and coasters being placeable right across the wooden fences at the edge of Polar Zone and Land of Invention in the SimCoaster/TPI - New Worlds, Rides and Sprites mod's worlds once the land on both sides was bought: the fence's squares now refuse building, and anything already built there stays
- Fixed a white patch flickering in the entrances of the shops and rides in the SimCoaster/TPI - New Worlds, Rides and Sprites mod's worlds, such as Polar Zone's Umbrella Shop, when zoomed out and turning the camera: the ground under the doorway's shadow showed through it

### Changes

- The README explains what to do when files are missing: what each card's colour means and how to fill a gap

## 0.6.1 (2026-11-20)

### New Features

- A new mod, Better land buying: buy across rivers and rocks, strips one square wide and land around unbought patches, paying only for the usable land bought (Thanks @zackpollard, tpw-port #134 and tpw-mods #1)
- The launcher's edition cards show how ready each game is: green when every file is there, orange when it plays with a few optional files missing or repaired, red while an essential file is missing. A What's missing button lists each missing file and what it changes in play, and you can drop more discs or files any time to fill the gaps
- A ready card says how ready: "Ready to play (all files matched)" when green, "Ready to play (files missing, minimal effect)" or "Ready to play (files repaired, minimal effect)" when orange, and the import result says the same. Point at an orange card's state to see its missing or repaired files in short, or click it for the full What's missing list
- A missing or damaged intro film no longer keeps an edition from playing: the game skips it and plays the others. With none left, Skip the intro films is switched on and locked in Settings, which says why
- A damaged .sam settings file is repaired line by line from the original game's own settings, on import and at every start: the lines the game can read are kept as you edited them, and the card says it was repaired. Edited .sam files the game reads are kept as before and never change which edition a card shows. The original settings never stand in for a missing disc
- Drop a language disc or your own unofficial translation on the launcher and it offers to switch to it; Language is now at the top of Settings, an unofficial translation is marked as one and kept apart from the game files, and one with damaged text or missing letters is refused
- An asset pack can now hold a translation's text, fonts, speech and interface pictures, including the text of older editions (Thanks @Nitablade)

### Bug Fixes

- Paths now join both ends of the SimCoaster/TPI mod's tunnels, and visitors wander through them
- Visitors in the SimCoaster/TPI mod's tunnels now stay on the tunnel's two-tile walkway, and no longer wander onto the sand beside it at the tunnel mouths
- The boulders on top of Arabian Nights' tunnel in the SimCoaster/TPI mod now clear away with the tunnel's rubble once its land is bought, so the land over the tunnel can be built on (the launcher converts the Theme Park Inc worlds again once)
- The edge between bought and unbought land in the SimCoaster/TPI mod's worlds now fades softly along the canyons' cliffs and over Arabian Nights' tunnel too, where it still showed as a stepped hard line
- A damaged intro film is now named as damaged, with advice to drop a good copy of either Windows CD, instead of calling the disc the first release (Thanks Merk7_18 on Reddit)
- Fixed source builds failing their tests when the optional platform-test tools are unavailable
- Fixed building from source inside a folder named src
- Fixed coaster supports disappearing while riding up a hill (Thanks Piro on Discord)
- Fixed being unable to build paths, queues and rides right beside the park gate and along the road up to it in the SimCoaster/TPI - New Worlds, Rides and Sprites mod's worlds: that land is now the park's from the start, as in SimCoaster, in parks saved before this fix too (Thanks Piro on Discord)
- Fixed the launcher refusing the European (Theme Park World, SLES-50032) and Japanese (Theme Park 2001, SLPS-20048) PlayStation 2 discs for the PS2 Guest Models mod: they hold the same models as the US disc (Theme Park Roller Coaster), and all three now work (Thanks Piro)

### Changes

- Windows release builds now run the same platform checks as the regular builds
- Linux build checks now retry temporary package download failures

## 0.6.0 (2026-11-19)

### New Features

- A new mod, PS2 Guest Models (3D): the park's children, staff and entertainers are drawn as the PlayStation 2 edition's 3D models, walking and animated where the sprites were, with the visitors' heads on rides and in the first-person views too. The four entertainers the PlayStation 2 has no model for are drawn as one of their own world's, and both mechanics as its one mechanic. Drop your own PlayStation 2 disc (the disc, a .bin and .cue, an .iso or a copy of its folder) on the launcher to convert the models and unlock it in the Mods box. Display only: parks play and save exactly as before
- A new mod, Entertainers' second acts: eight entertainer costumes perform the second act their sprite files hold but the game never plays, chosen at random with their first: the vampire, Frankenstein's monster and the hunchback in Halloween World, the dinosaur, the explorer and the tribal dancer in the Lost Kingdom, and the orange alien and the purple monster in the Space Zone. Saved games are unchanged
- The SimCoaster/TPI - New Worlds, Rides and Sprites mod takes the SimCoaster Bonus Disk (Extra Value Pack) too: drop the disc (its .iso, a copy of its folder or a zip of either) on the launcher after your SimCoaster AKA Theme Park Inc, and its two rides join their worlds, the Depth Charge flume in Polar Zone and the Wilbur coaster in Land of Invention, in the build menus like the others. Parks and saves from before keep every ride they had. The disc's ready-made coasters are kept with it but cannot be built yet, as Theme Park World has no ready-made coasters

### Bug Fixes

- Fixed square holes cut into visitors, staff and entertainers where the faint outer edge of someone standing in front of them overlapped them (a bug of the original game, worst in busy crowds and queues): their edges still blend softly, and they are still hidden behind scenery and rides as before. Display only
- Fixed a circle of plain, darker ground around the camera when zoomed far out over a big park (with Zoom out further, Free camera or the Farther and Whole world Draw distance): every square of ground in view now has its detailed texture, the far ones at a smaller size so the textures still take little memory, made over a few frames when many are needed at once
- Fixed squares of ground, the build menu and the Park Information panel's text, boxes and graphs flickering white, and the lag with them, when zoomed far out over a big park (with Zoom out further, Free camera or the Farther and Whole world Draw distance): the game's texture memory now grows as far as these views need, about 11 MB more over the biggest park tried and never more than about 21 MB, and stays as it was with the original's camera and Draw distance
- Fixed the park music in the SimCoaster/TPI - New Worlds, Rides and Sprites mod's Arabian Nights (and in a very busy Polar Zone) turning into one short burst of noise repeated many times a second when the park got busy: SimCoaster AKA Theme Park Inc's own music files for those two worlds are missing some pieces in every copy of the game, and a missing piece is now never played and another piece of the same level plays instead
- Fixed the SimCoaster/TPI - New Worlds, Rides and Sprites mod's paths and queues laid where rocks or cliffs (Arabian Nights) or swamp (Polar Zone) used to block the way showing as bare ground after loading a saved park: they are drawn again as soon as the park loads, without laying a new path over them
- Fixed the SimCoaster/TPI - New Worlds, Rides and Sprites mod's islands playing the sound effects of the world they borrow from on the island screen (the Lost Kingdom's jungle beasts on Arabian Nights, Halloween World's bats and bells on Polar Zone, the Space Zone's spaceships on Land of Invention): the three worlds now play only their own sounds and music
- Fixed the SimCoaster/TPI - New Worlds, Rides and Sprites mod's water rides getting stuck at a 4-way junction (Wheel Deal in Land of Invention, Eskimotion in Polar Zone, Cruise The Nile in Arabian Nights): since 0.5.6 the tubes and boats could not enter the junction and piled up at its edge; they go straight through it again, and the Great Lake's boats sail on the lake as before
- Fixed the flying rides (Jurassic Tours, the blimp, bird and spaceship tours, and the SimCoaster/TPI - New Worlds, Rides and Sprites mod's High Flyer) flying far off past the edge of the map about half the time as they came in or left: a bug in the original game picked a point up to a whole park's width beyond the park's corner, and they now come in and leave along the park's edge
- Fixed the game crashing in the SimCoaster/TPI - New Worlds, Rides and Sprites mod's worlds when a Buy Land rectangle was drawn around the park gate: such a rectangle is now refused, as Theme Park World's own worlds refuse it, and land past the obstacles and next to the bridges can still be bought

### Changes

- The launcher's Mods box now shows the mods in two groups, Bonus Content first, then Gameplay, each mod with its name and a short line saying what it does. Click a mod's row (or its arrow) to read its full description, its version and which editions it works with, and click again to hide it. A mod chooses its own group in its mod.json ("category"); one that names none is in Gameplay
- On a Mac, the Delete key (fn+Delete on a laptop) now clears land, as Delete does on Windows and Linux; F7 still clears land too, and the big delete key above Return still deletes track, queues and path as before

## 0.5.6 (2026-11-17)

### New Features

- In the SimCoaster/TPI - New Worlds, Rides and Sprites mod's Land of Invention, The Great Lake is now a real boating lake: it can only be built with its back on the lake's water (buy the land by the lake first), and its boats sail out onto the lake with their wake on the water, then come back to let their riders off, who stay seated so you can ride along in first person; a Great Lake built away from the water in an older park keeps its boats on its own plot
- A new Free camera setting (off by default) lets you tilt the camera from straight down to level with the horizon and zoom from close to the ground out over the whole park: Q and E turn, Z and X tilt, Page Up and Page Down zoom, a middle-button or Option/Alt drag turns and tilts, and on a trackpad a two-finger swipe zooms as it always has and turns the camera sideways, and a pinch zooms (or, with Two-finger swipe set to Moves the camera, swipes move the camera)
- With Free camera on, Tab switches to flying: W A S D move the camera the way it looks, the right button held looks around, the wheel moves forward and back, Shift goes faster and Alt slower, and Home goes back to the normal camera. Invert vertical look, Look sensitivity, Fly speed, Smoothing and Fly through the ground are set under Free camera in Settings
- With Free camera on, a gamepad moves the camera too: the left stick moves the camera (or flies), the right stick turns and tilts it (or looks around), the right and left triggers zoom in and out (or rise and sink), the bumpers turn it, the top face button (Y on Xbox, triangle on PlayStation) switches to flying and back, and View (Back, Share or Select) goes back to the normal camera. Xbox, PlayStation, Switch and most other pads work, plugged in before or while you play, and Look sensitivity, Invert vertical look and Fly speed apply to it. The Gamepad switch under Free camera in Settings turns it off
- With Free camera on, a view toward the horizon now shows the whole park and the land and mountains around it out to the edge of the world, flying or not, with no blue fog cutting it off and no holes of sky in the far ground
- A new Draw distance setting, under Graphics in Settings, sets how far you see when riding a ride or walking with the camcorder: Original is the original game's distance, Farther (the new default) sees half as far again before the fog, and Whole world shows the whole park and the land around it with the fog only at the edge
- Zoom out further now takes the camera much further out, far enough to see the largest parks whole with the land around them, and Free camera zooms out further too
- In the SimCoaster/TPI - New Worlds, Rides and Sprites mod, each of the three SimCoaster AKA Theme Park Inc islands now plays its own world's music on the island screen, made from that world's park music, where it played the music of the world it borrows from
- In the SimCoaster/TPI - New Worlds, Rides and Sprites mod, the three SimCoaster AKA Theme Park Inc islands have the lapping waves round their shores that the original four have, and the island screen's sea reaches further, so the second ring of islands sits in open water and the sea's edge never comes into view

### Bug Fixes

- Fixed the game crashing when Free camera or Zoom out further showed a lot of a park at once, zoomed far out or tilted low (seen in the Land of Invention on a trackpad): when that much ground is in view, the patches of ground farthest from the camera are now drawn with a simpler texture
- Fixed the game freezing when land was bought in a SimCoaster/TPI - New Worlds, Rides and Sprites mod park whose fence crosses a bridge or tunnel, such as the land by the Arabian Nights bridge: 0.5.5 broke the fence where it crosses them when the park was loaded, and parks saved since then get the fence back when they are loaded
- Fixed the game crashing when you point at certain fence cells over the tunnels in the SimCoaster/TPI - New Worlds, Rides and Sprites mod's Polar Zone and Arabian Nights parks loaded with 0.5.5
- On a Mac, the launcher's Update button now updates the launcher and the game when the launcher is opened from Applications, instead of opening the release page (Thanks slappyhead)
- In full screen, the pointer now stays on the game's screen instead of moving off onto another screen beside it (Thanks BMCTV)
- Fixed the swamp in the SimCoaster/TPI - New Worlds, Rides and Sprites mod's Polar Zone not showing at all: it now lies in the ground in the northwest corner as in SimCoaster AKA Theme Park Inc, nothing can be built on it, and it clears once your park buys the land beside it
- Fixed snow counting as rain for visitors in the SimCoaster/TPI - New Worlds, Rides and Sprites mod's worlds: in snow, kids now cheer up while parents and grandparents lose more happiness than in rain, and everyone gets less thirsty and hungrier, as in SimCoaster AKA Theme Park Inc
- Fixed golden tickets, and the keys they add up to, coming almost at once in the SimCoaster/TPI - New Worlds, Rides and Sprites mod's Land of Invention, Polar Zone and Arabian Nights: each world now asks for its tickets what the Theme Park World world of the same key price asks (Lost Kingdom, Wonder Land and Space Zone), and tickets already won stay won (Thanks Addable13)
- Fixed the SimCoaster/TPI - New Worlds, Rides and Sprites mod's coasters and flumes losing their speed down drops and needing chain lifts on every climb and loop: they now run as fast as Theme Park World's own (Thanks Addable13)
- Fixed the Depth Charge flume in the SimCoaster/TPI - New Worlds, Rides and Sprites mod showing its lift belt on the flat and downhill track and water on the climbs (Thanks Addable13)
- Fixed the SimCoaster/TPI - New Worlds, Rides and Sprites mod's worlds missing SimCoaster AKA Theme Park Inc's scenery round the park (the waterfall, the water wheel, the ponds' water, the ticket booths): a new park has it, and a park saved before gets it when loaded (Thanks Addable13)
- Fixed eight flags hanging in the air with no poles at the park entrance in the SimCoaster/TPI - New Worlds, Rides and Sprites mod's worlds: those worlds have no flagpoles there, so the flags are gone (Thanks slappyhead on Discord)
- Fixed the SimCoaster/TPI - New Worlds, Rides and Sprites mod's special rides wearing out: like in SimCoaster AKA Theme Park Inc they never wear, and one worn in a park saved before gets its life back when the park is loaded (Thanks Addable13)
- Gold rides switched on after a park began now get their research when the park loads, so their upgrades can be researched (Thanks @samueleagle91)
- An online park whose world the server does not list can no longer be visited, instead of loading in the wrong world (Thanks @samueleagle91)
- Fixed letters coming out in the wrong order when typing a name quickly with "Several keys at once", "W A S D move the camera" or "Free camera" on, and a quickly typed "a" going missing (Thanks @samueleagle91)
- Fixed the camera scrolling toward a window edge by itself after switching away from the game and back (Thanks slappyhead and @samueleagle91)

### Changes

- Updated SDL, which the launcher and the game use for the window, sound, mouse and keyboard, to version 3.4.20
- The launcher opens bigger and keeps every button at the top: Mods (with a diamond when no mod is on), Settings, and About / Game Data, now one screen with your game data, logs and licenses
- The mod that adds the three worlds is now called SimCoaster/TPI - New Worlds, Rides and Sprites, and the launcher, the mod's description and the READMEs now name the game they come from SimCoaster AKA Theme Park Inc

## 0.5.5 (2026-11-14)

### New Features

- In the TPI Worlds and Rides mod's Arabian Nights and Polar Zone, visitors can now walk through the tunnels, which stay blocked with rubble until your park buys the land at their far end
- In the TPI Worlds and Rides mod's Arabian Nights, the large rock in the northwest and the cliff in the east now stand until your park buys the land beside them, and then clear so you can build there; Polar Zone's swamp likewise clears once your park buys the land beside it
- In the TPI Worlds and Rides mod's three worlds, Theme Park Inc's own kids, parents and grandparents now walk among your visitors: 7 in 10 visitors look like kids, 2 like parents and 1 like a grandparent, as in Theme Park Inc, and the kids are six of Theme Park World's eight plus Theme Park Inc's four, two of which take the place of the two Theme Park World kids they look like
- In the TPI Worlds and Rides mod's three worlds, kids, parents and grandparents now act like Theme Park Inc's: grandparents walk at about 40% of a kid's speed, want milder rides, start with a little less cash, and bad weather and heatwaves upset them more, while kids and parents enjoy heatwaves
- In the TPI Worlds and Rides mod's worlds, Theme Park Inc's men's and women's toilets now work as they did in Theme Park Inc: once your park has at least one of each, men and boys use the men's and women and girls the women's; with only one kind built, everyone uses it, and Theme Park World's own toilet is for everyone

### Bug Fixes

- Fixed parks in the TPI Worlds and Rides mod's Arabian Nights saved with The Scorpions before 0.5.2 crashing as they load: the ride is now loaded as the bumper cars it is built as since 0.5.2

## 0.5.4 (2026-11-14)

### Bug Fixes

- Fixed visitors in the TPI Worlds and Rides mod's Land of Invention not crossing the bridge, and the far end of the bridge's deck flickering: the mod's bridges are now footbridges like Lost Kingdom's, which you lay path up to at each end, staff on patrol cross them whether or not the Patrolling staff can cross bridges mod is on, and parks saved with an earlier version get them when they are loaded. Buying the land by a bridge now costs a little less, since the footbridge cells are not land (as in Lost Kingdom)
- In the TPI Worlds and Rides mod's worlds, the land your park owns now fades gradually into the land it does not own, as it does along the river, instead of ending in a hard stepped line
- Fixed the staff room missing from the build menu in the TPI Worlds and Rides mod's Land of Invention parks started with an earlier version, and the security cameras placed in them turning into staff rooms: both are put right when the park is loaded
- Fixed a blue patch of water flickering on the grass under the boat of the TPI Worlds and Rides mod's The Great Lake ride
- Fixed Golden Ticket rides built in the TPI Worlds and Rides mod's worlds before 0.5.2, such as the Diving Bell Drop in Polar Zone, keeping parts hidden and their guests stuck in the queue in parks saved with them: they now start running when the park is loaded

## 0.5.3 (2026-11-13)

### Bug Fixes

- Fixed visitors in the TPI Worlds and Rides mod's Polar Zone and Land of Invention turning most of the shops down at Theme Park Inc's prices, and visitors in all three worlds now use the photo booth
- Fixed a leafy fence from Theme Park World's own worlds drawn across the grass in the TPI Worlds and Rides mod's worlds, beside those worlds' own walls; parks saved with it lose it when they are loaded
- Parks in the TPI Worlds and Rides mod's worlds saved with an earlier version now get the walkable bridges, Land of Invention's gate and the shop and photo booth fixes when they are loaded
- With the pointer outside the game's window, the camera keys now scroll straight instead of toward the window's edge, and a drag that ends outside the window no longer leaves the camera scrolling (Thanks slappyhead and @samueleagle91)
- On a widescreen, people are now picked only when the pointer is as close to them as on a 4:3 screen, instead of from about a quarter further to either side (Thanks @johhnyjefferson34133 and @samueleagle91)

## 0.5.2 (2026-11-13)

### Bug Fixes

- Fixed starting a park in the TPI Worlds and Rides mod's Arabian Nights or Polar Zone asking for tens of gigabytes of memory (up to 20 GB taken on Windows)
- Fixed the TPI Worlds and Rides mod's plants and flower beds staying invisible once placed, the helipad, ticket booth and other fixed items all being named Heli, and parasols, fountains, lakes and balloons drawn with parts missing
- In the TPI Worlds and Rides mod's worlds, paths can now be built across the bridges, the land past the bridges and Land of Invention's gate can be bought, the gate opens once your park owns the land by it, and Land of Invention has its staff room
- Fixed the TPI Worlds and Rides mod's Golden Ticket rides, such as Spin Djinn, showing parts missing and carrying no riders, a crash when The Scorpions first runs, a freeze after about 25 minutes in a park, and Polar Zone's ice skates showing nothing when ridden in first person
- Windows and Linux: the Delete key now clears land, as in the PC original and on its Key Command Card; F7 clears land only on the Mac, as in the Mac original
- Mac: copying an object by clicking it now takes Command+click only, as in the Mac original; Ctrl+click still does it on Windows and Linux, as in the PC original

## 0.5.1 (2026-11-12)

### Bug Fixes

- The TPI Worlds and Rides mod's rides, shops and scenery now have the names Theme Park Inc shows for them, such as Bellows Bouncer and InvenTiVe World, instead of working names like bellows and TV sim
- Fixed pieces of ground flashing on the islands of the TPI Worlds and Rides mod's three worlds on the island screen
- Fixed visitors in the TPI Worlds and Rides mod's worlds being drawn with a blue outline and no shadow on some ground, such as the road outside Land of Invention's gate
- Fixed a loud crackle that never stopped in Land of Invention with sound effects on: the gate's crackle now plays as quietly as Theme Park Inc's other background sounds
- The advisor no longer greets you with another world's welcome, such as "Welcome to Halloween World" in Polar Zone, when you open a park in one of the TPI Worlds and Rides mod's worlds: it gives the game's own welcome instead
- Fixed a crash in the TPI Worlds and Rides mod's Land of Invention with sound effects on: some of its rides' sounds were read from the wrong place in their sound file
- Fixed visitors in the TPI Worlds and Rides mod's worlds standing in front of the park gate instead of paying at the ticket booths, and visitors leaving never getting to the bus: they now wait on the pavement by the bus stops, where Theme Park Inc's entrance has them
- Fixed white squares and bare ground where Theme Park Inc's lake, bridges and tunnels stand in the TPI Worlds and Rides mod's worlds: the lake is drained and the bridges and tunnels are drawn as Theme Park Inc shows them once they are cleared

## 0.5.0 (2026-11-12)

### New Features

- A new mod, TPI Worlds and Rides: three worlds from Theme Park Inc (SimCoaster), the game's sequel: Arabian Nights, Polar Zone and Land of Invention, each with its own rides, coasters, shops, sideshows and scenery, played by Theme Park World's rules with Theme Park World's visitors and staff. Drop your own Theme Park Inc disc, disc image or installed game folder on the launcher to unlock it in the Mods box
- With the mod on, the island screen has a second ring of islands for the three new worlds: Tab (or a right click) flies between the two rings, left and right browse inside one. They cost golden keys like the original worlds, in the order Theme Park Inc opens them: Land of Invention 1, Polar Zone 3 and Arabian Nights 5
- The Game Data page lists Theme Park Inc like the PlayStation disc, with the same Convert again and Forget buttons, and the launcher's data dropper takes its disc, image, archive or install folder
- A park saved in one of the three worlds loads only with the mod on and its worlds converted, and cannot be published online, because the server has no such worlds

## 0.4.3 (2026-11-11)

### Bug Fixes

- A PlayStation ride picked from Buy Ride now starts facing the same way as every other ride, with its entrance at the bottom of the screen, instead of the opposite way. Rides already in a park are not changed
- Fixed the launcher failing to install or update on Windows when the user name has an accented letter, such as é (Thanks @Jerome67)

## 0.4.2 (2026-11-10)

### New Features

- With "W A S D move the camera" on, two of the keys held together now scroll the park diagonally (W with A, W with D, S with A and S with D), and in first person walk and turn at once, whether "Several keys at once" is on or off. Asked for by the maintainer

### Bug Fixes

- PlayStation rides converted by 0.4.0 are updated on their own: the launcher now converts them again at its start from the disc file it remembers, and when it has none (a disc dropped before 0.4.2) it asks for the disc again on its home screen instead of keeping the old rides (the mirrored Aztec Bounce, the doors on the wrong side) quietly

## 0.4.1 (2026-11-09)

### New Features

- The launcher now opens .7z and .rar archives, as it opens zips: drop a downloaded 7-Zip or RAR archive of your disc (a RAR in several parts too) and it is checked like the files in it. A password-protected or damaged archive gets a message saying so

### Bug Fixes

- Fixed a crash when a park is rebuilt from its building record and the record has a ride this game does not have, for example a park built in a full game loaded into an easy park
- Dragging files over the launcher no longer makes a game's tile grow as if the files went into that game. The whole window now shows one drop area that says what it takes, since every file is checked by its content and added to the game it belongs to
- The PlayStation rides now stand on their own ground from the disc, such as Diplo-Dip's pool and its sandy shore, instead of plain grass and path. The disc's plain ground (the Lost Kingdom's grass, Halloween World's flagstones and lawn, Space Zone's purple ground) lets the park's own ground show through, its grass, dirt patches and wear, around the ride's own floor, such as Diplo-Dip's water, shore and rocks, the Clown's ring and the Skulls' stone circles (with Ground blending on, as the PC rides' own bases are), so the ride's square no longer stands out. They are no longer the mirror image of the PlayStation's (Aztec Bounce and Diplo-Dip faced the wrong way), and every ride's entrance and exit are where the PlayStation has them (they were the other way round, and Diplo-Dip's exit was on the far side). Drop your PlayStation disc on the launcher again to update rides you have already imported
- Parks saved with 0.4.0 that have PlayStation rides now load with each of those rides' queue and exit path joined again to its entrance and exit, which 0.4.1 moves to where the PlayStation has them. Drop your PlayStation disc on the launcher again first, so the rides are converted again
- The riders on the PlayStation rides now sit in their seats as heads, as on the PC's car rides, instead of running in place on top of the ride. In the Crazy Clown's bells and the Jumping Skulls' skulls only the top of each head shows, and Romper Stomper's riders ride out of sight inside its capsule. The PlayStation rides' cameras now look ahead and stay upright, and Eye Slide and Romper Stomper get a ride camera too, placed so that no rider's head fills the view
- With "W A S D move the camera" on, the camera no longer keeps scrolling left after you let go of A when you pressed another key (W, S, D, Escape or any other) while holding it. The camera also stops when the game window loses focus and when you leave a park for the lobby
- With Zoom out further on, the park is now drawn all around when zoomed all the way out, also in a wide window. Before, the ground, rides and scenery stopped at a square around the camera and the sides of the picture were left empty

## 0.4.0 (2026-11-09)

### New Features

- A new mod, PlayStation rides: the seven rides only the PlayStation edition had, and its Tower as Halloween scenery. Drop your own USA, European or Japanese PlayStation disc on the launcher to unlock it in the Mods box
- A new setting, W A S D move the camera (off by default): W, A, S and D scroll the park and walk in first person (Z, Q, S and D on an AZERTY keyboard). With it on, A and S no longer open the All items and All staff screens
- A new setting, Zoom out further (off by default): the mouse wheel and the zoom keys can take the camera further out, to see more of the park at once
- Buy Ride now marks the Gold Edition's extra rides with a small GOLD tag and the PlayStation rides with a PS1 tag. Settings has Show Ride Badges to turn them off
- The launcher's Game data button now shows what your discs have unlocked: Sim Theme Park, Theme Park World, the Gold Edition, the PlayStation rides mod and the extra languages, each locked or unlocked, with how to unlock it or what is there. In a wide window it sits in the header, where the header's Play button was (the game tiles keep their own Play buttons)

### Bug Fixes

- Fixed a crash when visiting an online park that has a ride the server does not list
- A saved park that needs rides you have switched off (the Gold rides, or a mod's) is no longer replaced by a new park: the game says which rides it needs without opening it, and keeps it for when they are back
- The camera no longer keeps scrolling by itself after the pointer leaves the game's window, in windowed mode or onto a second screen (Thanks slappyhead and @samueleagle91)
- Fixed letters such as ä, ö, ü, ß, é and ñ not being typed in names (Thanks @johhnyjefferson34133 and @samueleagle91)
- Roller coasters in online parks that were started before 0.3.3 no longer lose their loops and track, or show their supports at the wrong height, when the park is visited (Thanks Addable13)
- Walking in first person in an online park no longer disconnects you from chat
- On a widescreen, a park visited online scrolls right again when the pointer is at the screen's right edge while the contacts and chat are open

### Changes

- The launcher's home screen no longer has the panel along its bottom with the port's description and the disclaimer (they stay in the About box), so the tiles have more room. The version is still shown beside the title

## 0.3.3 (2026-11-08)

### Bug Fixes

- Fixed another crash while visiting some online parks that have a roller coaster (Thanks slappyhead and Addable13)
- The launcher now remembers which mods are switched on or off after a game is played
- Fixed a crash when publishing a park to an online server that offers no upload server (Thanks @samueleagle91)
- The launcher's Settings and Mods scroll bars can now be dragged, so their lower rows can be reached without a mouse wheel (Thanks slappyhead and @samueleagle91)
- The Gold Edition now unlocks from downloads that have its 35 rides but not the installer's ride list (Thanks OncleSam and a pretty cool guy)
- Ride signs now draw accented letters such as ä, ö, ü, ß and é correctly in the German, French and other PC languages (Thanks @johhnyjefferson34133 and @samueleagle91)
- Fixed a crash when a member of staff walked along one edge of the map, for example after being placed there with the cheat keys (Thanks @samueleagle91)
- Fixed a crash when opening a city on the online globe whose park list is empty or holds a park of a theme the server does not list (Thanks @samueleagle91)

## 0.3.2 (2026-11-07)

### Bug Fixes

- Fixed a crash while watching some online parks that have a roller coaster
- Fixed a crash when publishing a park that has certain rides (Thanks slappyhead and Addable13)
- Fixed the camera not scrolling left or right at the screen's edges while visiting a park online on a widescreen (Thanks Addable13)
- On a widescreen, the online globe now turns left at the screen's left edge, and the city under the pointer is the one that lights up (Thanks Addable13)
- While visiting a park online on a widescreen, the contacts and chat now sit against the screen's left edge instead of in a 4:3 box in the middle (Thanks slappyhead)

## 0.3.1 (2026-11-06)

### Bug Fixes

- `--version` and the logs now show the right build number. On 0.3.0 they said `v0.2.0-19-gd0b2f9f`
- The launcher's home now has a Play button on each playable edition, even without every disc
- Pressing Play with only a Windows disc imported no longer closes the launcher without starting the game
- Windows: a user name with accents or non-Latin letters no longer breaks the launcher
- Fixed a crash when starting the game with no working sound device; it now plays silently
- Sound starts by itself when a sound device becomes available, and moves when the device changes, with no restart

## 0.3.0 (2026-11-06)

### New Features

- Online is back: connect to a revived online server, the same one original PC games can use. Log in, read the news, browse cities, parks and top 10s, publish a park, visit parks with other players, chat, keep buddy and ignore lists, and vote. Mail and postcards don't work yet.
- Create an online account in the game, with a Forgot password button that e-mails you a code.
- Play from a Windows disc alone: the US CD (2.0) gives Sim Theme Park and the European CD gives Theme Park World, with no Mac CD. Films from a Windows disc play too.
- A Mods window in the launcher (all off by default), with two mods: Enable strikes and Patrolling staff can cross bridges. (Thanks BMCTV and slappyhead)
- New Settings option: Several keys at once (off by default). Hold two arrow keys to walk and turn at the same time in first person. (Thanks Addable13)
- The water, flags, lightning, lobby sounds, camera and menus move at one steady pace on any monitor, and a new Frame rate limit setting sets how many frames the game draws. (Thanks Decidetto)
- The launcher's Settings show every setting of the game's Options panel, and the two stay in sync.
- Edit the game's .sam settings files freely: your edits are kept, and the launcher shows a Customized settings badge with a Restore original button. (Thanks BMCTV, slappyhead and @samueleagle91)

### Bug Fixes

#### Game

- Fixed the Screen resolution slider not moving: it now changes the game's size live, in about ten sizes including 1920 x 1080, with buttons for 4:3, 16:10 and 16:9.
- Fixed visitors' happiness changing by the wrong amounts: a small disappointment dropped it to 0, which often sent them to the exit, and rides matching their taste gave no bonus.
- Fixed the advisor's warnings about staff and ride breakdowns having the wrong importance, so most were never spoken.
- Fixed tired staff standing still for good when no path leads to a staff room. (Thanks BMCTV and @samueleagle91)
- Fixed queues stopping for a few moments when a ride let on someone who wasn't at the front. (Thanks @samueleagle91)
- Each notification shows its own icon again, not always the yellow "i". (Thanks a pretty cool guy, Piro and @samueleagle91)
- Fixed the visitor, staff room and hire lists keeping people who had left, and lists opened from a visitor, staff member, ride or item not selecting it. (Thanks @samueleagle91)
- Fixed time in park and visitor numbers missing from visitor panels and the all-kids list.
- Fixed missing or wrongly coloured lines on the Park Information and Financial Information charts. (Thanks a pretty cool guy and @samueleagle91)
- Fixed the park map not showing paths, queues, rides, shops or the park's land, showing the wrong colours, and drawing coaster track black.
- Fixed the park map not highlighting a staff member's patrol area, and scrolling by itself after being reopened. (Thanks @samueleagle91)
- Fixed coaster track pieces not showing the see-through blue preview while being placed. (Thanks Addable13 and Piro)
- Fixed being able to lay track across a ride after moving a coaster's support, which deleted the ride.
- Fixed coaster track through a loop support stretching too far after moving its slider.
- Fixed the camera not scrolling sideways on a widescreen with the interface hidden (F3) or after the Bankrupt screen, and right clicks at the screen's sides not closing the Bankrupt and Congratulations screens. (Thanks Addable13 and @samueleagle91)
- Fixed the Send Postcard preview looking dark and dotted at large game sizes.
- European edition: fixed a crash placing the Shocker coaster in Space Zone, or loading a park that has one. (Thanks pulpmetal and @samueleagle91)
- Fixed crashes loading a damaged save, or a park whose coaster has a pylon without its ride part. (Thanks @samueleagle91)
- Fixed crashes in staff and visitor lists: pressing Down or Home in All Staff with none of that kind of staff, and opening a list after using the cheat keys. (Thanks BMCTV and @samueleagle91)
- Fixed two rare sound crashes in busy parks and long play.
- Fixed a possible crash after loading a park saved by the original Mac game. A park saved by this version can crash older versions of the port, so update before opening it.
- Linux: fixed the game closing when you save a park from the in-park menu. (Thanks xoob and @adds39939)
- Windows: fixed saved parks being lost or cut off when the file name was long, and a crash listing players with names your language setting can't show. (Thanks @samueleagle91)

#### Launcher

- Every copy of the launcher on a computer shows the game's own icon once the game is imported, even with a different game data folder.
- Fixed the bottom of the Settings box being cut off. (Thanks @samueleagle91)
- The launcher checks for a new version each time it starts, not once a day.
- The launcher no longer needs the Mac program from a disc.

## 0.2.0 (2026-10-29)

### New Features

- Linux: the launcher and the game now run on 64-bit Linux, installed with the same one line as on a Mac (or as a Flatpak). OpenGL by default, Vulkan in Settings. (Thanks @adds39939)
- Play in other languages: a new Language option per game uses any language on your discs, including Japanese, Korean and Chinese. The Hebrew release can be added too. (Thanks Itay)
- New Settings options from the original game: Visitor looks (2, 4, 6 or 8 kinds of visitor) and Stereo panning (off by default). (Thanks @samueleagle91)
- One log file, launcher.log, instead of one per run. Export logs now includes the game's log, so crash logs are no longer left out.
- The lobby's globe button works again (logging in shows the game's "cannot connect" message, since the online service closed long ago).
- Windows: the taskbar and Alt+Tab show the game's name and icon while you play.
- A new --verify option rechecks your game data.

### Bug Fixes

#### Game

- Every cheat key now works, such as Option-1 for $10,000. (Thanks slappyhead)
- Fixed most particle effects not showing: win stars, building sparkles (shown as a black hole), smoke and splashes. (Thanks a pretty cool guy, Pixus and pulpmetal)
- Fixed films stuttering on slower computers and at large game sizes. (Thanks Addable13, Fladfisk and @samueleagle91)
- Fixed the park map at large screen sizes: drawn too small, sliding out of view, and clicking an empty spot now closes it and moves there. (Thanks Addable13, Pixus and @samueleagle91)
- Fixed coaster crashes: Backspace while building, and track stacked on a pylon. (Thanks BMCTV, pulpmetal and @samueleagle91)
- Fixed go-karts falling from the sky or sinking, and a crash on Wonder Land's bee jump. (Thanks pulpmetal and @samueleagle91)
- Fixed staff freezing at work, visitors stuttering and lost balloons not popping. (Thanks @samueleagle91)
- Fixed research getting stuck after a project finished, including in saved parks. (Thanks @samueleagle91)
- Fixed first-person walking stopping when Shift, Ctrl, Alt or Caps Lock is pressed. (Thanks Addable13 and @samueleagle91)
- Fixed a park sometimes starting with no sound. (Thanks @samueleagle91)
- Fixed F8 screenshots coming out black. (Thanks Piro)
- Fixed Instant Action and Full Simulation showing the wrong controls after switching player. (Thanks @samueleagle91)
- Fixed Hebrew, Japanese, Korean and Chinese player names turning into question marks.
- Fixed a dark line along ground tiles with Ground blending off, and the Send Postcard preview's colours. (Thanks @samueleagle91)
- Windows: fixed parks with ? or * in their name failing to save. (Thanks @samueleagle91)

#### Launcher

- Fixed the app icon staying as the placeholder, or blank in the Dock, after adding your game. (Thanks slappyhead, Fladfisk and @samueleagle91)
- Mac: fixed a second bouncing Dock icon, and "Keep in Dock" keeping the wrong one.
- Fixed some .mdf disc images being read as empty.
- Windows: fixed an error when updating the launcher in the same folder. (Thanks @samueleagle91)

## 0.1.0 (2026-10-27)

### Bug Fixes

#### Game

- Windows: Ctrl-click copies a placed object, as Command-click does on a Mac, so the Start menu no longer pops up. (Thanks Addable13, Fred and Piro on Discord)
- Shop panel: Apply to all now gives your other shops this shop's price, quality and ingredient, instead of emptying their prices. (Thanks Piro and Fladfisk on Discord)
- Fixed a crash when renaming a ride, shop or sign. (Thanks slappyhead and Fladfisk on Discord)
- Fixed a crash when closing the Save or Load panel.
- Fixed a crash when sending a postcard.
- Fixed a crash when closing the park map.
- Fixed a crash when pressing Backspace while laying water track or a queue line.
- Fixed a crash when opening a staff room with someone resting in it.
- Fixed a crash the first time a bumper car ride runs.
- Fixed crashes when starting at a small resolution on a wide screen.
- Fixed a crash when loading a busy park. (Thanks @Decidetto)
- Fixed a crash when loading a park with a flying ride. (Thanks @skelt)
- The date now shows on the control panel.
- Coasters can now be built. Placing a station used to crash the game.
- Handymen no longer wander off the edge of the map.
- The advisor no longer bases its advice on the wrong numbers.
- Staff now show under the pointer when you place them, and in the hire and staff room panels.
- The hire panel's staff figure stays inside its picture box.
- Thought bubbles, balloons, litter, vomit, stink bombs, riders' heads and ride upgrade effects now show.
- The close button of the slide-out panels on the control panel (staff locator with Ctrl+S, finances, and the others) answers clicks again.
- Your park's name shows on the gate and on ride signs.
- Message boxes now show their background.
- The park no longer drifts into a corner when the game window isn't focused.
- Leaving or restarting a park with a ride's or shop's panel open no longer corrupts the autosave, and such an autosave now loads: the panel's ride preview was saved as a ride no type could make again. (Thanks Piro and Addable13 on Discord)
- Leaving full screen (the Esc menu's Exit Full Screen, Alt+Enter on Windows, the green button or Cmd+Ctrl+F on a Mac) now gives a normal window: a title bar with the game's name, the close, minimise and zoom buttons, and edges you can drag to resize it, with the game kept to its shape inside.

#### Launcher

- Intel Macs on macOS Monterey can now build the launcher. (Thanks slappyhead on Discord)
- Windows: Show logs now opens the logs folder, with the newest log selected. (Thanks Dan on Discord)
- The launcher's Settings box scrolls when the window is too short.
- Windows: building works when the folder's name has a space in it.
- Windows: the installer's build no longer fails on the rules that keep your name out of the logs.
- The launcher comes to the front when started from the `themepark` command or the installer.
- On a development install, before any release is out, `themepark update` now says that there is no release yet and how to stay on main, instead of showing the last build's output and asking for a bug report.

### New Features

#### Game

- The game's Esc menu has an Enter Full Screen button (Exit Full Screen when you are full screen), above Quit Game.
- Varied sounds: rides and guests use all their recordings, like the PC version, not the same one every time.
- The mouse wheel zooms smoothly toward the pointer.
- The game runs at a steady 60 frames a second.
- The Load panel shows save times in your own time zone.
- Wide screens: the game fits your screen, and the advisor, menus and Options screen are no longer stretched.
- The Gold bonus CD's rides are in the game: the 35 rides of its RideConfig.txt are laid over the game's files when you play, as the Gold installer copied them (18 new rides, 17 newer copies), without touching your imported files.

#### Launcher

- Install and update the launcher by pasting one line into Terminal or PowerShell. It builds on your computer, so there are no security warnings to click through.
- Type `themepark` in any new Terminal or PowerShell window to start the launcher, from any folder.
- Type `themepark update` to update the launcher, and `themepark --version` to see which version you have.
- The launcher tells you when a new version is out and its Update button installs it, and it stays quiet when you're offline. (Thanks @samueleagle91)
- Setting: skip the intro films.
- Setting: go back to the launcher when you quit the game.
- Setting: Full screen can be switched off to play in a window; Alt+Enter switches it while playing on Windows (Cmd+Ctrl+F on a Mac).
- Windows: the installer fetches a portable Git when the PC has none, so there is nothing to install first.
- On a Mac, the installer puts STP/TPW Launcher in your Applications folder, with the game's icon, so you can open it from Launchpad, Spotlight, the Finder or the Dock as well as by typing `themepark`.
- On Windows, the installer puts STP/TPW Launcher in the Start menu, with the game's icon, so you can open it from there or find it with Search as well as by typing `themepark`.
- Mac: the Dock, Cmd-Tab and Force Quit call the launcher STP/TPW Launcher, and show the game's own icon once your discs are imported (until then, a picture in the launcher's colours with THEME PARK on it).
- Mac: while you play, the Dock, Cmd-Tab, Force Quit and Activity Monitor say Sim Theme Park or Theme Park World, with the game's icon, instead of the launcher's name.
- The installer shows a clean progress bar instead of compiler output; run it with `--plain` (`-Plain` in PowerShell) for the full text.
- The installer's progress view sits in a frame with the version in its title, and says what the build is doing (fetching tools, configuring, starting the compiler) until the compiler reports a percentage.
- The installer's `--dir` takes a folder written as `./name` or with a trailing slash, and refuses a folder name the build cannot hold before anything is downloaded.
- The original game's graphics options, now in the launcher's Settings.
- Gold Edition switch on each play tile: play the plain edition even when the Gold data is installed; the launcher remembers it. A park saved with a Gold ride built is refused with the switch off (the game's own missing-rides answer, with a log line) instead of crashing.
- Asset packs: drop in zips of replacement pictures, sounds and films.
- Export logs, in the About box, saves the launcher's newest log to your Downloads folder, ready to attach to a bug report.
- The log names your graphics driver (maker, card and OpenGL version), and says if the driver lacks a call the game's films need, so a "sound but no picture" report can be traced.

Most of this release was made by @samueleagle91. Thank you!
