MEGA MAN UNLIMITED - native port
(Switch, Switch 2, PS4, PS5, macOS, Linux, Windows)
===================================================

Mega Man Unlimited is a free fan game by MegaPhilX. This port is a static
recompilation of the original Windows game: the game's own code, translated
to run natively, so it plays like the original, plus a few port features
(screen sizes, screen shaders, and a port menu with cheats and a save editor).

This download does NOT include the game. You need your own copy of
Mega Man Unlimited, from MegaPhilX's official page:

    https://megaphilx.com/index.php/home/games/mega-man-unlimited/

The port is made for version 1.3.1 of the game (shown in the bottom right
corner of the title screen).


CHANGELOG
---------

v1.1
    - New: Nintendo Switch version.
    - New: PlayStation 4 and PlayStation 5 versions, with PlayStation button
      names. They are experimental: not yet tried on a real console.
    - The port menu shows PlayStation buttons when a PlayStation controller is
      connected to a computer.
    - Much less slowdown with big animated or colour-changing art, such as
      Rainbow Man's stage and the Rainbow Man and Comet Woman fights.
    - Linux: works on older systems (v1.0 needed glibc 2.36).
    - Windows: SDL2.dll is no longer needed.

v1.0
    Initial release!


1. GET THE GAME FILES
---------------------

1. Download Mega Man Unlimited (the Windows version) from the page above.

2. Unzip it. You get a folder (for example "MegaManUnlimited") containing:

       MMU.exe
       SDL.dll, SDL_gfx.dll, SDL_image.dll, SDL_mixer.dll
       libogg-0.dll, libvorbis-0.dll, libvorbisfile-3.dll
       ogg.dll, vorbis.dll, vorbisfile.dll
       msvcr90.dll, msvcp90.dll
       Assets/   (cutscenedefs.mmu, cutscenes.mmu, gameobjects.mmu, guns.mmu,
                  levelart.mmu, levels.mmu, menus.mmu, misc.mmu)

   The port needs all of these: copy the whole folder's contents, do not pick
   files out of it. You do not need to install or run the Windows game.

   Already played the Windows version? Your savedgame.mmu (saves) and
   options.xopts (settings) from that folder work as they are.

3. Put the files where your platform expects them (next section). The game
   folder must be writable: settings and saves are written into it.


2. INSTALL
----------

Nintendo Switch and Switch 2 (homebrew; each has its own download)

    sd:/switch/mmu_recomp/mmu_recomp.nro       <- from this download
    sd:/switch/mmu_recomp/game/MMU.exe         <- the game folder's contents
    sd:/switch/mmu_recomp/game/SDL.dll            (and all the other .dll files)
    sd:/switch/mmu_recomp/game/Assets/            (all the .mmu files)

    Copy what is INSIDE your MegaManUnlimited folder into
    sd:/switch/mmu_recomp/game/, so that MMU.exe ends up directly in "game"
    (not in game/MegaManUnlimited/MMU.exe).

    Launch it from the Homebrew Menu with full application memory: hold R
    while starting a game ("title override"), not from the album applet. The
    game needs about 1.4 GB of memory.

PlayStation 4 (experimental; needs a console that can run homebrew, with GoldHEN)

    1. Copy mmu_recomp.pkg to a USB drive and install it with GoldHEN's
       Package Installer.

    2. Copy the mmu_recomp folder of this download to the console's /data (for
       example by FTP) or to a USB drive (exFAT), and the game into it:

       /data/mmu_recomp/game/MMU.exe       <- the game folder's contents
       /data/mmu_recomp/game/SDL.dll          (and all the other .dll files)
       /data/mmu_recomp/game/Assets/          (all the .mmu files)

       On a USB drive: mmu_recomp/game/MMU.exe and so on. Leave the drive
       connected while you play; saves are written to it.

    3. Start Mega Man Unlimited from the home screen.

PlayStation 5 (experimental; needs a console that can run homebrew, with the
Homebrew Launcher, https://github.com/ps5-payload-dev/websrv)

    /data/homebrew/MegaManUnlimited/        <- this download's folder
        eboot.elf
        homebrew.js
        sce_sys/
        game/                               <- the game folder's contents
            MMU.exe
            (the .dll files)
            Assets/

    A USB drive works too: homebrew/MegaManUnlimited/ on the drive. Then pick
    the game in the Homebrew Launcher.

macOS (11 Big Sur or later; Apple Silicon and Intel)

    MegaManUnlimited/
        mmu_recomp            <- from this download
        game/                 <- the game folder's contents
            MMU.exe
            (the .dll files)
            Assets/

    The program is not signed by Apple. The first time, right-click (or
    Control-click) mmu_recomp, choose Open, then Open again. If macOS still
    refuses ("damaged" or "cannot be opened"), run this once in Terminal:

        xattr -dr com.apple.quarantine /path/to/MegaManUnlimited

Linux (x86-64, glibc 2.31 or later: Ubuntu 20.04, Debian 11, Fedora 32 or newer)

    MegaManUnlimited/
        mmu_recomp            <- from this download
        game/                 <- the game folder's contents
            MMU.exe
            ...

    Make it executable if needed (chmod +x mmu_recomp) and run it. X11 and
    Wayland both work; sound goes through PulseAudio (also on PipeWire systems) or ALSA.

Windows (64-bit, Windows 10 or later)

    MegaManUnlimited/
        mmu_recomp.exe        <- from this download
        game/                 <- the game folder's contents
            MMU.exe
            ...

On computers you can also put the game files right next to the program
(MMU.exe beside mmu_recomp), or give the game folder as the first argument:

    mmu_recomp /path/to/MegaManUnlimited

If something is missing, the port shows which file it could not find
(on Switch, press X to exit; on PlayStation, Circle).


3. CONTROLS
-----------

Nintendo Switch and Switch 2 (defaults)

    B ............ Jump              A ............ Confirm (menus)
    Y ............ Shoot             B ............ Back (menus)
    ZR ........... Slide             + ............ Start
    L / R ........ Next / previous weapon
    - ............ Select            D-pad / left stick ... Move

    Remap them in OPTIONS > MAP CONTROLLER INPUTS; there, press - and ZR
    together to skip an entry.

PlayStation 4 and 5 (defaults)

    Cross ........ Jump              Cross ........ Confirm (menus)
    Square ....... Shoot             Circle ....... Back (menus)
    R2 ........... Slide             OPTIONS ...... Start
    L1 / R1 ...... Next / previous weapon
    Touch pad .... Select (press it) D-pad / left stick ... Move

    Remap them in OPTIONS > MAP CONTROLLER INPUTS; there, press L1 and R1
    together to skip an entry.

Computers

    Keyboard and controller work as in the original game; remap them in
    OPTIONS (MAP KEYBOARD INPUTS / MAP CONTROLLER INPUTS).


4. PORT MENU
------------

Open or close it with L and X together (Switch), L1 and Triangle together
(PlayStation) or F1 (computers; with a controller also LB and Y, or the same
buttons on a Nintendo or PlayStation controller).

    Settings ..... all game options, screen size (1X-4X, FULL, WIDE), screen
                   shaders and colour filters (with live tuning; Switch only)
    Audio ........ master, music and sound effects volume
    Cheats ....... infinite health / lives / weapon energy / screws / tanks,
                   Moon Jump, fast knockback, always charged Mega Buster
                   shots, jump height
    Save Editor .. items, tanks, weapons and progress of every save slot
    Quit Game

On Switch: ZL / ZR change tabs (or tap a tab, or pick one with the D-pad and
A); the D-pad moves around, left / right also between the tabs and the page;
A selects, B goes back, and the touch screen works too. On PlayStation: L2 / R2
change tabs, Cross selects, Circle goes back.

On computers, use the mouse, the keyboard (arrows move, Enter selects, Q / E
change tabs, Esc closes) or a controller (LT / RT change tabs, A selects, B goes
back; the menu shows the names of your controller's buttons).

Port settings are saved in mmu_port.ini (Switch: next to mmu_recomp.nro;
PlayStation: next to the game folder; computers: in the game folder).


5. TROUBLESHOOTING
------------------

- "Game files not found": check the folder layout above. MMU.exe must be
  directly inside the game folder.
- Switch: the game closes or stops while loading: start it with full
  application memory (hold R while starting a game), not from the album.
- Switch: the port writes sd:/switch/mmu_recomp/log.txt and boot.txt (small,
  rewritten on every launch). Include them when reporting a problem.
- PlayStation: the same two files are next to the game folder: in
  /data/mmu_recomp on PS4 (or mmu_recomp on the USB drive), in
  /data/homebrew/MegaManUnlimited on PS5.


CREDITS
-------

Mega Man Unlimited: MegaPhilX and team.
    https://megaphilx.com/index.php/home/games/mega-man-unlimited/
Port: mysterypaint.

Mega Man is a trademark of Capcom. Mega Man Unlimited is a free fan game and
is not affiliated with or endorsed by Capcom; neither is this free, unofficial
port. Screen shaders: perfect-retroshaders by sinedied (MIT licence). Uses
SDL 2 (zlib licence) and Dear ImGui (MIT licence). All licences are in the
licenses folder.
