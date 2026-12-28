# The original game goes here

The build and the port need your own copy of **Mega Man Unlimited 1.3.1** for
Windows, from [MegaPhilX's page](https://megaphilx.com/index.php/home/games/mega-man-unlimited/).
Unzip it and copy everything from inside its folder into this one:

```
game/
  MMU.exe
  SDL.dll, SDL_gfx.dll, ...     all the .dll files
  Assets/                       the eight .mmu files
```

Git ignores everything here except this file. Please never commit or share the
game's files. When you play from here (`make run`), your saves
(`savedgame.mmu`) and settings (`options.xopts`, `mmu_port.ini`) are kept in
this folder too.
