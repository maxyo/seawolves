#include "settings_texts.hpp"

#include <algorithm>
#include <cctype>

namespace storm::render::settings_texts
{
namespace
{
//                         ru                     en                    de                       fr es it
constexpr Words kScreen{"Экран", "Display", "Anzeige", "Affichage", "Pantalla", "Schermo"};
constexpr Words kSmooth{"Сглаживание и текстуры",    "Anti-aliasing and textures", "Kantenglättung und Texturen",
                        "Anticrénelage et textures", "Antialiasing y texturas",    "Antialiasing e texture"};
constexpr Words kLight{"Тени и свет",       "Shadows and light", "Schatten und Licht",
                       "Ombres et lumière", "Sombras y luz",     "Ombre e luce"};
constexpr Words kAir{"Атмосфера и цвет",      "Atmosphere and colour", "Atmosphäre und Farbe",
                     "Atmosphère et couleur", "Atmósfera y color",     "Atmosfera e colore"};
constexpr Words kSea{"Море", "Sea", "Meer", "Mer", "Mar", "Mare"};
constexpr Words kDetail{"Детали", "Detail", "Details", "Détails", "Detalle", "Dettagli"};
constexpr Words kMaps{"Обработка текстур",       "Texture processing",    "Texturverarbeitung",
                      "Traitement des textures", "Procesado de texturas", "Elaborazione delle texture"};

constexpr Words kOff{"Выкл.", "Off", "Aus", "Désactivé", "Desactivado", "Disattivato"};
constexpr Words kLow{"Низкое", "Low", "Niedrig", "Faible", "Bajo", "Basso"};
constexpr Words kMedium{"Среднее", "Medium", "Mittel", "Moyen", "Medio", "Medio"};
constexpr Words kHigh{"Высокое", "High", "Hoch", "Élevé", "Alto", "Alto"};

constexpr ValueText kAntiAliasing[] = {
    {0, kOff},
    {1, {"SMAA", "SMAA", "SMAA", "SMAA", "SMAA", "SMAA"}},
    {2, {"MSAA 2×", "MSAA 2×", "MSAA 2×", "MSAA 2×", "MSAA 2×", "MSAA 2×"}},
    {3, {"MSAA 4×", "MSAA 4×", "MSAA 4×", "MSAA 4×", "MSAA 4×", "MSAA 4×"}},
    {4,
     {"Временное (Arm ASR)", "Temporal (Arm ASR)", "Temporal (Arm ASR)", "Temporel (Arm ASR)", "Temporal (Arm ASR)",
      "Temporale (Arm ASR)"}},
};
constexpr ValueText kAnisotropy[] = {
    {1, kOff},
    {2, {"2×", "2×", "2×", "2×", "2×", "2×"}},
    {4, {"4×", "4×", "4×", "4×", "4×", "4×"}},
    {8, {"8×", "8×", "8×", "8×", "8×", "8×"}},
    {16, {"16×", "16×", "16×", "16×", "16×", "16×"}},
};
constexpr ValueText kLowMediumHigh[] = {{0, kLow}, {1, kMedium}, {2, kHigh}};
constexpr ValueText kSunShadows[] = {
    {0, kOff},
    {1, kLow},
    {2, {"Мягкие", "Soft", "Weich", "Douces", "Suaves", "Morbide"}},
};
constexpr ValueText kLampShadows[] = {{0, kOff},
                                      {4, {"4", "4", "4", "4", "4", "4"}},
                                      {8, {"8", "8", "8", "8", "8", "8"}},
                                      {16, {"16", "16", "16", "16", "16", "16"}}};
constexpr ValueText kOcclusion[] = {
    {0, kOff},
    {1,
     {"Как в данных игры", "As the game's data", "Wie in den Spieldaten", "Selon les données du jeu",
      "Según los datos del juego", "Come nei dati del gioco"}},
    {2, {"Умеренное", "Moderate", "Mäßig", "Modérée", "Moderada", "Moderata"}},
    {3, {"Сильное", "Strong", "Stark", "Forte", "Fuerte", "Forte"}},
};
constexpr ValueText kPointLights[] = {
    {0, {"Как в игре", "The game's own", "Wie im Spiel", "Celles du jeu", "Las del juego", "Quelle del gioco"}},
    {4, {"4", "4", "4", "4", "4", "4"}},
    {8, {"8", "8", "8", "8", "8", "8"}},
};
constexpr ValueText kGrade[] = {
    {0, {"Оригинал", "Original", "Original", "Original", "Original", "Originale"}},
    {1, {"Карибский", "Caribbean", "Karibisch", "Caraïbes", "Caribeño", "Caraibico"}},
    {2, {"Пасмурный", "Overcast", "Bewölkt", "Couvert", "Nublado", "Nuvoloso"}},
};
constexpr ValueText kSeaDetail[] = {
    {0,
     {"Без бликов солнца", "No sun glint", "Ohne Sonnenglanz", "Sans reflets du soleil", "Sin destellos del sol",
      "Senza riflessi del sole"}},
    {1, {"Блики солнца", "Sun glint", "Sonnenglanz", "Reflets du soleil", "Destellos del sol", "Riflessi del sole"}},
    {2,
     {"Блики и мягкие берега", "Glint and soft shores", "Glanz und weiche Ufer", "Reflets et rivages doux",
      "Destellos y orillas suaves", "Riflessi e rive morbide"}},
    {3,
     {"И мелкие волны", "And finer waves", "Und feinere Wellen", "Et vagues plus fines", "Y olas más finas",
      "E onde più fini"}},
};
constexpr ValueText kReflections[] = {
    {0, kLow},
    {1, kMedium},
    {2, kHigh},
    {3, {"Полные", "Full", "Voll", "Complets", "Completos", "Complete"}},
};
constexpr ValueText kWet[] = {
    {0, kOff},
    {1,
     {"Мокрые в дождь", "Wet in the rain", "Nass im Regen", "Mouillées sous la pluie", "Mojadas con lluvia",
      "Bagnate sotto la pioggia"}},
    {2, {"И лужи", "And puddles", "Und Pfützen", "Et flaques", "Y charcos", "E pozzanghere"}},
};

constexpr OptionText kOptions[] = {
    {"render_scale",
     &kScreen,
     {"Размер 3D-сцены", "3D scene size", "Größe der 3D-Szene", "Taille de la scène 3D", "Tamaño de la escena 3D",
      "Dimensione della scena 3D"},
     {},
     "%"},
    {"full_screen",
     &kScreen,
     {"Полный экран", "Full screen", "Vollbild", "Plein écran", "Pantalla completa", "Schermo intero"},
     {},
     ""},
    {"vsync",
     &kScreen,
     {"Вертикальная синхронизация", "Vertical sync", "Vertikale Synchronisation", "Synchronisation verticale",
      "Sincronización vertical", "Sincronizzazione verticale"},
     {},
     ""},
    {"anti_aliasing",
     &kSmooth,
     {"Сглаживание", "Anti-aliasing", "Kantenglättung", "Anticrénelage", "Antialiasing", "Antialiasing"},
     kAntiAliasing,
     ""},
    {"anisotropic_filtering",
     &kSmooth,
     {"Анизотропная фильтрация", "Anisotropic filtering", "Anisotrope Filterung", "Filtrage anisotrope",
      "Filtrado anisótropo", "Filtro anisotropico"},
     kAnisotropy,
     ""},
    {"texture_quality",
     &kSmooth,
     {"Качество текстур", "Texture quality", "Texturqualität", "Qualité des textures", "Calidad de texturas",
      "Qualità delle texture"},
     kLowMediumHigh,
     ""},
    {"sharpen",
     &kSmooth,
     {"Резкость после масштабирования", "Sharpen after upscaling", "Nachschärfen nach Hochskalierung",
      "Netteté après mise à l'échelle", "Nitidez tras el escalado", "Nitidezza dopo l'upscaling"},
     {},
     ""},
    {"sun_shadows",
     &kLight,
     {"Тени солнца", "Sun shadows", "Sonnenschatten", "Ombres du soleil", "Sombras del sol", "Ombre del sole"},
     kSunShadows,
     ""},
    {"sun_shadows_every_frame",
     &kLight,
     {"Тени солнца каждый кадр", "Sun shadows every frame", "Sonnenschatten in jedem Bild",
      "Ombres du soleil à chaque image", "Sombras del sol en cada fotograma", "Ombre del sole a ogni fotogramma"},
     {},
     ""},
    {"lamp_shadows",
     &kLight,
     {"Фонари с тенями", "Lamps with shadows", "Lampen mit Schatten", "Lampes avec ombres", "Faroles con sombras",
      "Lampade con ombre"},
     kLampShadows,
     ""},
    {"lamps_per_pixel",
     &kLight,
     {"Фонарей на пиксель", "Lamps per pixel", "Lampen pro Pixel", "Lampes par pixel", "Faroles por píxel",
      "Lampade per pixel"},
     {},
     ""},
    {"ambient_occlusion",
     &kLight,
     {"Затенение окружения", "Ambient occlusion", "Umgebungsverdeckung", "Occlusion ambiante", "Oclusión ambiental",
      "Occlusione ambientale"},
     kOcclusion,
     ""},
    {"point_lights",
     &kLight,
     {"Огни на объект", "Lights per object", "Lichter pro Objekt", "Lumières par objet", "Luces por objeto",
      "Luci per oggetto"},
     kPointLights,
     ""},
    {"flash_lights",
     &kLight,
     {"Вспышки выстрелов", "Muzzle and blast flashes", "Mündungs- und Explosionsblitze",
      "Éclairs de tirs et d'explosions", "Destellos de disparos", "Lampi di spari ed esplosioni"},
     {},
     ""},
    {"specular",
     &kLight,
     {"Блики", "Highlights", "Glanzlichter", "Reflets spéculaires", "Brillos", "Riflessi speculari"},
     {},
     ""},
    {"town_light",
     &kLight,
     {"Живой свет в городах", "Live light in towns", "Echtzeitlicht in Städten", "Lumière dynamique en ville",
      "Luz dinámica en ciudades", "Luce dinamica nelle città"},
     {},
     ""},
    {"aerial_perspective",
     &kAir,
     {"Воздушная перспектива", "Aerial perspective", "Luftperspektive", "Perspective atmosphérique",
      "Perspectiva aérea", "Prospettiva aerea"},
     {},
     ""},
    {"bloom", &kAir, {"Свечение", "Bloom", "Bloom", "Flou lumineux", "Resplandor", "Bagliore"}, {}, ""},
    {"sun_shafts",
     &kAir,
     {"Лучи солнца", "Sun shafts", "Sonnenstrahlen", "Rayons du soleil", "Rayos de sol", "Raggi del sole"},
     {},
     ""},
    {"lens_flare",
     &kAir,
     {"Блик солнца в объективе", "Lens flare", "Blendenfleck", "Reflet d'objectif", "Destello de lente",
      "Riflesso dell'obiettivo"},
     {},
     ""},
    {"tone_mapping",
     &kAir,
     {"Тональная кривая", "Tone curve", "Tonkurve", "Courbe de tons", "Curva tonal", "Curva tonale"},
     {},
     ""},
    {"colour_grade",
     &kAir,
     {"Цветовая гамма", "Colour grade", "Farbstimmung", "Étalonnage", "Gradación de color", "Gradazione colore"},
     kGrade,
     ""},
    {"colour_temperature",
     &kAir,
     {"Теплота цвета", "Colour warmth", "Farbwärme", "Chaleur des couleurs", "Calidez del color", "Calore del colore"},
     {},
     ""},
    {"colour_saturation",
     &kAir,
     {"Насыщенность", "Saturation", "Sättigung", "Saturation", "Saturación", "Saturazione"},
     {},
     "%"},
    {"sea_detail",
     &kSea,
     {"Детали моря", "Sea detail", "Meeresdetails", "Détails de la mer", "Detalle del mar", "Dettagli del mare"},
     kSeaDetail,
     ""},
    {"sea_wakes",
     &kSea,
     {"Пена за кораблями", "Ship wakes", "Kielwasser", "Sillages", "Estelas", "Scie delle navi"},
     {},
     ""},
    {"sea_reflections",
     &kSea,
     {"Отражения в море", "Sea reflections", "Spiegelungen im Meer", "Reflets sur la mer", "Reflejos en el mar",
      "Riflessi sul mare"},
     kReflections,
     ""},
    {"far_lod",
     &kDetail,
     {"Упрощение дальних моделей, пикс.", "Far model simplification, px", "Vereinfachung ferner Modelle, px",
      "Simplification des modèles lointains, px", "Simplificación de modelos lejanos, px",
      "Semplificazione dei modelli lontani, px"},
     {},
     ""},
    {"wet_surfaces",
     &kDetail,
     {"Мокрые поверхности", "Wet surfaces", "Nasse Oberflächen", "Surfaces mouillées", "Superficies mojadas",
      "Superfici bagnate"},
     kWet,
     ""},
    {"vegetation_sway",
     &kDetail,
     {"Растения качаются на ветру", "Plants sway in the wind", "Pflanzen wiegen sich im Wind",
      "Les plantes ondulent au vent", "Las plantas se mecen al viento", "Le piante ondeggiano al vento"},
     {},
     ""},
    {"texture_normal_maps",
     &kMaps,
     {"Рельеф из текстур", "Relief from textures", "Relief aus Texturen", "Relief à partir des textures",
      "Relieve a partir de texturas", "Rilievo dalle texture"},
     {},
     ""},
    {"texture_height_maps",
     &kMaps,
     {"Параллакс", "Parallax", "Parallaxe", "Parallaxe", "Paralaje", "Parallasse"},
     {},
     ""},
    {"texture_upscale",
     &kMaps,
     {"Апскейл текстур ×2", "Texture upscale ×2", "Textur-Hochskalierung ×2", "Agrandissement des textures ×2",
      "Escalado de texturas ×2", "Upscaling delle texture ×2"},
     {},
     ""},
};

constexpr ScreenWords kScreenWords{
    .title = {"Настройки Seawolves", "Seawolves settings", "Seawolves-Einstellungen", "Paramètres Seawolves",
              "Ajustes de Seawolves", "Impostazioni Seawolves"},
    .restart = {"после перезапуска", "after a restart", "nach einem Neustart", "après redémarrage", "tras reiniciar",
                "dopo il riavvio"},
    .unsupported = {"недоступно на этом устройстве", "not available on this device", "auf diesem Gerät nicht verfügbar",
                    "indisponible sur cet appareil", "no disponible en este dispositivo",
                    "non disponibile su questo dispositivo"},
    .old_games = {"в этой игре это своё, из её файлов", "this game has its own, in its files",
                  "dieses Spiel hat das selbst, in seinen Dateien", "ce jeu a le sien, dans ses fichiers",
                  "este juego tiene el suyo, en sus archivos", "questo gioco ha il proprio, nei suoi file"},
    .done = {"Готово", "Done", "Fertig", "Terminé", "Listo", "Fatto"},
    .keys = {"F8 — открыть и закрыть", "F8 opens and closes", "F8 öffnet und schließt", "F8 ouvre et ferme",
             "F8 abre y cierra", "F8 apre e chiude"},
    .off = kOff,
    .on = {"Вкл.", "On", "An", "Activé", "Activado", "Attivato"},
};
} // namespace

const ScreenWords &Screen()
{
    return kScreenWords;
}

std::span<const OptionText> Options()
{
    return kOptions;
}

const OptionText *Find(std::string_view option)
{
    const auto found = std::ranges::find_if(kOptions, [&](const OptionText &text) { return option == text.option; });
    return found == std::end(kOptions) ? nullptr : &*found;
}

Language FromGameLanguage(std::string_view name)
{
    constexpr std::pair<std::string_view, Language> kNames[] = {{"russian", Russian}, {"english", English},
                                                                {"german", German},   {"french", French},
                                                                {"spanish", Spanish}, {"italian", Italian}};
    for (const auto &[game, language] : kNames)
        if (std::ranges::equal(name, game,
                               [](char a, char b) { return std::tolower(static_cast<unsigned char>(a)) == b; }))
            return language;
    return kLanguages;
}
} // namespace storm::render::settings_texts
