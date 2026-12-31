Seawolves {version} for Windows x86-64
=======================================

Seawolves runs «Корсары: Каждому своё» (Sea Dogs: To Each His Own) 1.7.3 and Caribbean Legend 2.0 from your own
copy of the game. No game files are included. https://github.com/maxyo/seawolves

Start
  Unpack the archive anywhere and run engine.exe. The launcher opens: add the folder of your game (the one that holds
  engine.ini, PROGRAM and RESOURCE), or drop it on the window, and press Play. Several games can be added, each with its
  own saves. Their folders are only read. From a command prompt,
    engine.exe --game "C:\path\to\the\game"
  starts a game at once. engine.exe opens a console window beside its own; it closes with the game.

This build has not been tested on real Windows yet, only under Wine: please report what does not work.

Needs
  Windows 10 (version 1903) or 11, 64-bit, and a graphics driver with Vulkan 1.1.

Where your files go
  saves                %APPDATA%\seawolves\<game>\saves
  settings, engine.ini %APPDATA%\seawolves\<game>
  logs                 %LOCALAPPDATA%\seawolves\logs
  caches               %LOCALAPPDATA%\seawolves
Graphics options are kept in that engine.ini. Texture generation (normal maps, parallax, x2 textures) is off; to use
it, add a line relief_models=<this folder>\relief_models to that engine.ini and turn the option on.

Licences: LICENSE and NOTICE (Seawolves, GPL-3.0), licenses\ (the libraries and models built in).

---

Seawolves {version} для Windows x86-64

Запускает «Корсары: Каждому своё» 1.7.3 и Caribbean Legend 2.0 из вашей копии игры; файлов игры в архиве нет.

Запуск: распакуйте архив и запустите engine.exe. Откроется лаунчер: добавьте папку игры (в ней engine.ini, PROGRAM и
RESOURCE) или бросьте её на окно и нажмите «Играть». Игр может быть несколько, у каждой свои сохранения; папки игр только
читаются. engine.exe --game "C:\путь\к\игре" запускает игру сразу. Эта сборка на настоящей Windows ещё не проверялась, только под Wine. Нужны Windows 10 (1903) или 11, 64-битная, и драйвер видеокарты с Vulkan 1.1.
Сохранения и настройки — в %APPDATA%\seawolves, журналы — в %LOCALAPPDATA%\seawolves\logs.
