Seawolves {version} for Linux {arch}
====================================

Seawolves runs «Корсары: Каждому своё» (Sea Dogs: To Each His Own) 1.7.3 and Caribbean Legend 2.0 from your own
copy of the game. No game files are included. https://github.com/maxyo/seawolves

Start
  ./seawolves
The launcher opens: add the folder of your game (the one that holds engine.ini, PROGRAM and RESOURCE), or drop it on
the window, and press Play. Several games can be added, each with its own saves. Their folders are only read.
  ./seawolves --game /path/to/the/game
starts a game at once, without the launcher.

Needs
  glibc {glibc} or newer (Ubuntu 22.04, Debian 12, Fedora 35, SteamOS 3 or newer), a graphics driver with Vulkan 1.1
  or OpenGL ES 3.0, and these system libraries (on Debian and Ubuntu: libsdl2-2.0-0 libopengl0 libegl1 libgles2
  libsm6): SDL2, the GL dispatch libraries (libOpenGL, libGLX, libEGL, libGLESv2), X11 (libX11, libXext, libSM,
  libICE) and zlib. When one is missing the start says which.

Where your files go
  saves                ~/.local/share/seawolves/<game>/saves
  settings, engine.ini ~/.config/seawolves/<game>
  logs                 ~/.local/state/seawolves/logs
  caches               ~/.cache/seawolves
Graphics options are kept in that engine.ini. Texture generation (normal maps, parallax, x2 textures) is off; to use
it, add a line relief_models=<this folder>/relief_models to that engine.ini and turn the option on.

Licences: LICENSE and NOTICE (Seawolves, GPL-3.0), licenses/ (the libraries and models built in).

---

Seawolves {version} для Linux {arch}

Запускает «Корсары: Каждому своё» 1.7.3 и Caribbean Legend 2.0 из вашей копии игры; файлов игры в архиве нет.

Запуск: ./seawolves откроет лаунчер. Добавьте папку игры (в ней engine.ini, PROGRAM и RESOURCE) или бросьте её на окно и
нажмите «Играть». Игр может быть несколько, у каждой свои сохранения; папки игр только читаются.
./seawolves --game /путь/к/игре запускает игру сразу. Нужны glibc {glibc} или новее, драйвер с Vulkan 1.1 или OpenGL ES 3.0 и системные
библиотеки выше (в Debian и Ubuntu: libsdl2-2.0-0 libopengl0 libegl1 libgles2 libsm6).
Сохранения — в ~/.local/share/seawolves, настройки и engine.ini — в ~/.config/seawolves, журналы — в
~/.local/state/seawolves/logs.
