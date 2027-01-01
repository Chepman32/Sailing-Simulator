import { inventoryRussian } from "./inventoryRussian";
import { meridianRussian } from "./meridianRussian";
import { portBalanceMessages } from "./portBalanceMessages";
import { missionRussian } from "./missionRussian";
import { missionCardsRussian } from "./missionCardsRussian";
import { toolTranslations } from "./toolMessages";
import { voyageMenuTranslations } from "./voyageMenuMessages";
import { readFileSync, writeFileSync } from "node:fs";
import { LANGUAGE_ALIASES, LANGUAGE_OPTIONS, getMessages, isRtlLanguage, type LanguageCode } from "../../app/components/i18n";
import { getDiverMessages } from "../../app/components/diverMessages";
import { getFeatureMessages } from "../../app/components/featureMessages";
import { getPauseMessages } from "../../app/components/pauseMessages";

const shell: Record<LanguageCode, readonly [systemLanguage: string, world: string, exit: string]> = {
  en: ["System language", "World", "Exit"],
  zh: ["系统语言", "世界", "退出"],
  hi: ["सिस्टम की भाषा", "दुनिया", "बाहर निकलें"],
  es: ["Idioma del sistema", "Mundo", "Salir"],
  fr: ["Langue du système", "Monde", "Quitter"],
  ar: ["لغة النظام", "العالم", "خروج"],
  bn: ["সিস্টেমের ভাষা", "বিশ্ব", "প্রস্থান"],
  pt: ["Idioma do sistema", "Mundo", "Sair"],
  ru: ["Язык системы", "Мир", "Выйти"],
  ur: ["سسٹم کی زبان", "دنیا", "باہر نکلیں"],
  id: ["Bahasa sistem", "Dunia", "Keluar"],
  de: ["Systemsprache", "Welt", "Beenden"],
  ja: ["システムの言語", "ワールド", "終了"],
  sw: ["Lugha ya mfumo", "Ulimwengu", "Toka"],
  mr: ["सिस्टमची भाषा", "जग", "बाहेर पडा"],
  te: ["సిస్టమ్ భాష", "ప్రపంచం", "నిష్క్రమించు"],
  tr: ["Sistem dili", "Dünya", "Çıkış"],
  ta: ["கணினி மொழி", "உலகம்", "வெளியேறு"],
  vi: ["Ngôn ngữ hệ thống", "Thế giới", "Thoát"],
  ko: ["시스템 언어", "월드", "종료"],
  it: ["Lingua di sistema", "Mondo", "Esci"],
  fa: ["زبان سیستم", "جهان", "خروج"],
  pl: ["Język systemu", "Świat", "Wyjdź"],
  uk: ["Мова системи", "Світ", "Вийти"],
  nl: ["Systeemtaal", "Wereld", "Afsluiten"],
  th: ["ภาษาระบบ", "โลก", "ออก"],
  gu: ["સિસ્ટમની ભાષા", "વિશ્વ", "બહાર નીકળો"],
  fil: ["Wika ng system", "Mundo", "Lumabas"],
  ms: ["Bahasa sistem", "Dunia", "Keluar"],
  he: ["שפת המערכת", "עולם", "יציאה"],
};

// Match the wording of the corresponding web controls, while keeping the
// desktop source strings as the English fallback.
function shared(code: LanguageCode, desktop: Readonly<Record<string, string>>) {
  const [systemLanguage, world, exit] = shell[code];
  const ui = getMessages(code);
  const diver = getDiverMessages(code);
  const voyage = getFeatureMessages(code);
  const pause = getPauseMessages(code);
  const radio = desktop.Radio ?? voyage.radio;
  const close = desktop.Close ?? voyage.close;
  const shortcut = (label: string, key: string) => `${label}  ·  ${key}`;
  return {
    Loading: ui.loading,
    Language: ui.language,
    "System language": systemLanguage,
    Exit: exit,
    "Turn the helm": ui.rudder,
    "Engine   ·   Center rudder": `${ui.engine}   ·   ${ui.centerRudder}`,
    "Map   ·   Inventory": `${ui.map}   ·   ${pause.actions.backpack}`,
    "Overboard / return   ·   Board / take helm": `${diver.leaveHelm} / ${diver.backToHelm}   ·   ${diver.board} / ${diver.takeHelm}`,
    "C / Ctrl   Dive     Space   Rise     T   Back to helm     H   Controls":
      `C / Ctrl   ${diver.down}     Space   ${diver.up}     T   ${diver.backToHelm}     H   ${ui.controls}`,
    "T   Back to helm     Q   Map     ,   World     H   Controls":
      `T   ${diver.backToHelm}     Q   ${ui.map}     ,   ${world}     H   ${ui.controls}`,
    "Air remaining · {0}%": `${diver.air} · {0}%`,
    "Depth · {0} m": `${diver.depth} · {0} ${diver.metres ?? "m"}`,
    "Ahead / astern throttle": `${ui.throttle} · ${ui.forward} / ${ui.reverse}`,
    "Cycle view   ·   Cinematic view": `${ui.camera}   ·   ${ui.photoMode}`,
    "{0} m": `{0} ${diver.metres ?? "m"}`,
    Back: pause.back,
    Paused: pause.paused,
    Resume: pause.resume,
    "Resume  ·  Esc": shortcut(pause.resume, "Esc"),
    "Back  ·  Esc": shortcut(pause.back, "Esc"),
    Graphics: pause.graphics,
    "Graphics settings": pause.graphics,
    "Sound settings": ui.sound,
    "Quality preset": ui.quality,
    Auto: ui.auto,
    Adaptive: ui.auto,
    Low: ui.low,
    Medium: ui.medium,
    High: ui.high,
    Ultra: voyage.qualityUltra,
    "World controls": ui.worldControls,
    World: world,
    "Time of day": ui.timeOfDay,
    Day: ui.day,
    Night: ui.night,
    Weather: ui.weather,
    Clear: ui.weatherClear,
    Cloudy: ui.weatherCloudy,
    Overcast: ui.weatherOvercast,
    Rain: ui.weatherRain,
    Downpour: ui.weatherDownpour,
    Storm: ui.weatherStorm,
    Hurricane: ui.weatherHurricane,
    Waves: ui.waves,
    Wind: ui.wind,
    Sound: ui.sound,
    "Sound on": `${ui.sound} · ${ui.on}`,
    "Sound off": `${ui.sound} · ${ui.off}`,
    Engine: ui.engine,
    "Engine on": `${ui.engine} · ${ui.on}`,
    "Engine off": `${ui.engine} · ${ui.off}`,
    On: ui.on,
    Off: ui.off,
    Camera: ui.camera,
    Chase: ui.chase,
    Helm: ui.helm,
    Orbit: ui.orbit,
    Drone: ui.drone,
    Sheet: ui.sailTrim,
    Throttle: ui.throttle,
    Radio: radio,
    "Radio off": voyage.radioOff,
    "‹ Radio": `‹ ${radio}`,
    "Radio ›": `${radio} ›`,
    Controls: ui.controls,
    "Sailing controls": ui.sailingControls,
    "Center rudder": ui.centerRudder,
    "Recenter view": voyage.c_recenter,
    Close: close,
    "Close  ·  Esc": shortcut(close, "Esc"),
    Map: ui.map,
    "Map  ·  Q": shortcut(ui.map, "Q"),
    Inventory: pause.actions.backpack,
    "Inventory  ·  Tab": shortcut(pause.actions.backpack, "Tab"),
    "Center on player  ·  R": shortcut(voyage.chartCenter, "R"),
    "Zoom in": voyage.chartZoomIn,
    "Zoom out": voyage.chartZoomOut,
    "Onboard shanty band": voyage.stationShanty,
    " · M for sound": ` · ${voyage.soundOffHint} (M)`,
    "Sailed track": voyage.chartTrack,
    Horn: voyage.horn,
    Bell: voyage.bell,
    "Red flare": voyage.flareRed,
    "Green flare": voyage.flareGreen,
    Depth: diver.depth,
    Air: diver.air,
    "Dive torch": diver.torch,
    "On deck": diver.onDeck,
    Swimming: diver.swimming,
    Diving: diver.diving,
    Ashore: diver.ashore,
    Overboard: diver.leaveHelm,
    "Back to helm": diver.backToHelm,
    "E   Climb aboard": `E   ${diver.board}`,
    "E   Take the helm": `E   ${diver.takeHelm}`,
    Stop: ui.stop,
    Play: ui.start,
    " · tuning": ` · ${voyage.radioConnecting}`,
    " · unavailable": ` · ${voyage.radioFailed}`,
  };
}

// Keep the established Russian copy. Other desktop catalogs also cover the
// labels whose web feature tables fall back to English.
const desktopRussian: Record<string, string> = {
  Select: "Выбрать",
  "Preview scene": "Посмотреть сцену",
  "{0} kn": "{0} уз",
  "Voyage overview": "Сводка",
  "Coral Pass": "Коралловый пролив",
  "Yacht heading": "Курс яхты",
  "Yacht speed": "Скорость яхты",
  "Yacht": "Яхта",
  "Tracks · {0}": "Треков · {0}",
  "Exit this voyage?": "Завершить плавание?",
  "The game will close and this sailing session will end.": "Игра закроется. Текущее плавание завершится.",
  "Shading": "Режим рендеринга",
  "Balanced detail for the sea, sky and shadows.": "Сбалансированная детализация моря, неба и теней.",
  "Simple reflections and shadows reduce GPU load.": "Упрощённые отражения и тени снижают нагрузку на видеочип.",
  "More detailed clouds with reflections from the sky.": "Более детальные облака. На воде отражается небо.",
  "Detailed shadows and screen-space water reflections.": "Детальные тени. В воде отражаются объекты, видимые на экране.",
  "Detailed lighting and Lumen reflections on the water.": "Детальное освещение и отражения Lumen на воде.",
  "Resolution can be changed in a standalone game window.": "Разрешение можно изменить в отдельном игровом окне.",
  "Choose Ultra and a fixed output of 2560 × 1440 pixels or more to unlock shading.": "Режим доступен при качестве «Ультра» и фиксированном разрешении от 2560 × 1440.",
  "Output resolution": "Разрешение",
  " · Display": " · Экран",
  "The scene scales to fill the display. The selected size limits rendering while preserving the display's aspect ratio.": "Изображение заполняет экран. Выбранное разрешение ограничивает размер рендера и сохраняет пропорции экрана.",
  "Target 30 FPS": "Целевые 30 FPS",
  "Target 60 FPS": "Целевые 60 FPS",
  "Native shading": "Нативный рендер",
  "Target 30/60 FPS adjusts scene shading and reconstructs the selected output size. Native shading renders every pixel at that size.": "Режимы 30 и 60 FPS меняют разрешение рендера и восстанавливают выбранное разрешение. Нативный режим отрисовывает каждый пиксель.",
  Master: "Общий",
  Music: "Музыка",
  "My music": "Моя музыка",
  "Add files…": "Добавить файлы…",
  "Add folder…": "Добавить папку…",
  "Next track": "Следующий трек",
  "Choose a track": "Выберите трек",
  "No tracks added": "Нет треков",
  "M   Mute all sound": "M   Выключить звук",
  "Sound muted  ·  M to enable": "Звук выключен  ·  M — включить",
  "Playing from My music": "Играет из «Моей музыки»",
  "Music is unavailable. Select the files again.": "Музыка недоступна. Выберите файлы снова.",
  "No new supported tracks found.": "Новых треков поддерживаемого формата нет.",
  "Added {0} track": "Добавлено треков: {0}",
  "Added {0} tracks": "Добавлено треков: {0}",
  "Choose a music folder": "Выберите папку с музыкой",
  "Choose music files": "Выберите музыкальные файлы",
  "Unable to play {0}": "Не удалось воспроизвести {0}",
  " · muted": " · без звука",
  " · M for sound": " · M — включить звук",
  "Trade winds": "Пассаты",
  "Golden hour": "Золотой час",
  "Twilight": "Сумерки",
  Squall: "Шквал",
  Moonlight: "Лунный свет",
  Calm: "Штиль",
  "Sea trial": "Морские испытания",
  "Over the side": "За бортом",
  Overboard: "За борт",
  AW: "Вымп.",
  "Jet ski": "Гидроцикл",
  "Slow down to dismount": "Сбавьте скорость",
  "Press E to ride the jet ski": "E   Сесть на гидроцикл",
  "E   Collect shore crab": "E   Подобрать берегового краба",
  "E   Collect seabed crab": "E   Подобрать донного краба",
  "W   Gas     S   Brake / reverse     A / D   Steer": "W   Газ     S   Тормоз / назад     A / D   Руль",
  "E   Dismount     T   Back to helm     Q   Map     R   Recenter": "E   Сойти     T   К штурвалу     Q   Карта     R   Центр",
  "Mouse sensitivity": "Чувствительность мыши",
  "C / Ctrl   Dive     Space   Rise     T   Back to helm     H   Controls": "C / Ctrl   Нырнуть     Space   Всплыть     T   К штурвалу     H   Клавиши",
  "T   Back to helm     Q   Map     ,   World     H   Controls": "T   К штурвалу     Q   Карта     ,   Мир     H   Клавиши",
  "W / S   or   ↑ / ↓": "W / S   или   ↑ / ↓",
  "A / D   or   ← / →": "A / D   или   ← / →",
  "Ahead / astern throttle": "Газ вперёд / назад",
  "Drag throttle lever": "Потяните рычаг",
  "Set engine power": "Управление тягой",
  "Engine   ·   Center rudder": "Двигатель   ·   Руль по центру",
  "Ease / trim   ·   Auto trim": "Травить / выбирать шкот   ·   Автонастройка",
  "Cycle view   ·   Cinematic view": "Смена камеры   ·   Кинорежим",
  "Drag   ·   Wheel": "Перетаскивание   ·   Колесо",
  "Look around   ·   Zoom": "Осмотр   ·   Приближение",
  "R   or   Double-click": "R   или   двойной щелчок",
  "Overboard / return   ·   Board / take helm": "За борт / обратно   ·   На борт / к штурвалу",
  "Walk / swim   ·   Run / swim faster": "Идти / плыть   ·   Бежать / плыть быстрее",
  "Jet ski   ·   E   ·   WASD": "Гидроцикл   ·   E   ·   WASD",
  "Board / dismount   ·   Gas / brake / steer": "Сесть / сойти   ·   Газ / тормоз / руль",
  "Jump / rise   ·   Crouch / dive   ·   Torch": "Прыжок / всплыть   ·   Присесть / нырнуть   ·   Фонарь",
  "Map   ·   Inventory": "Карта   ·   Рюкзак",
  "Horn / bell   ·   Red / green signal flare": "Гудок / колокол   ·   Красная / зелёная ракета",
  "M   ·   O or 0 / Shift+O": "M   ·   O или 0 / Shift+O",
  "Sound   ·   Next / previous radio station": "Звук   ·   Следующая / предыдущая станция",
  "Weather presets   ·   Squall lightning": "Погода   ·   Молния в шквал",
  "World controls   ·   Help   ·   Close or pause": "Настройки мира   ·   Справка   ·   Закрыть или пауза",
  "Air tank": "Баллон",
  "Refills when you reach the surface.": "Пополняется на поверхности.",
  "Lights the reef and seabed.": "Освещает риф и дно.",
  "Switch on torch": "Включить фонарь",
  "Switch off torch": "Выключить фонарь",
  "Red parachute signal for distress.": "Красная парашютная ракета подаёт сигнал бедствия.",
  "Green signal to mark your position.": "Зелёный сигнал отмечает ваше положение.",
  "Launch red flare": "Запустить красную ракету",
  "Launch green flare": "Запустить зелёную ракету",
  "At the helm": "У штурвала",
  Ready: "Готово",
  "Cooling down": "Перезарядка",
  "Dive equipment": "Снаряжение для ныряния",
  "Signal flares": "Сигнальные ракеты",
  "Crab catch": "Улов крабов",
  "Press E near a crab to collect it.": "Нажмите E рядом с крабом, чтобы его подобрать.",
  "Air remaining": "Осталось воздуха",
  Status: "Состояние",
  "Time at this depth": "Время на глубине",
  "Tank status": "Состояние баллона",
  Refilling: "Пополняется",
  Full: "Полный",
  "Hold Space to surface while swimming.": "Удерживайте Space, чтобы всплыть.",
  "F toggles the torch while exploring.": "F включает и выключает фонарь.",
  "Use the torch while walking or swimming.": "Фонарь доступен при ходьбе или плавании.",
  "Arrow keys   Select     Enter   Use     Q   Map     Esc   Close": "Стрелки   Выбрать     Enter   Использовать     Q   Карта     Esc   Закрыть",
  Navigation: "Навигация",
  "Fit all islands  ·  F": "Показать все острова  ·  F",
  "Zoom out": "Отдалить",
  "Zoom in": "Приблизить",
  Waypoint: "Метка",
  "At waypoint": "У метки",
  "Fast travel  ·  {0} coins": "Быстрый переход  ·  {0} монет",
  "Clear waypoint  ·  Delete": "Снять метку  ·  Delete",
  "Green ring marks arrival": "Зелёное кольцо указывает место прибытия",
  "No safe arrival nearby": "Рядом нет безопасного места",
  "Click a point on the map.": "Выберите точку на карте.",
  "Its bearing will appear as you sail.": "На ходу появится пеленг на эту точку.",
  Legend: "Условные обозначения",
  "Yacht / player": "Яхта / игрок",
  "Landmark / vessel": "Ориентир / судно",
  "Shallows up to 2 m": "Мелководье до 2 м",
  "Drag   Pan     Scroll   Zoom     Click   Set waypoint     Enter   Set at map center": "Перетащить   Сдвиг     Колесо   Масштаб     Щелчок   Метка     Enter   Метка в центре",
  "Shore crab collected": "Береговой краб пойман",
  "Seabed crab collected": "Донный краб пойман",
  "{0} coins": "Монет: {0}",
  "Sell all · {0} coins": "Продать всё · {0} монет",
  "Shore  {0} coin each    ·    Seabed  {1} coins each": "Цена за краба: береговой {0} · донный {1}",
  "{0} coin each": "Цена: {0} монета",
  "{0} coins each": "Цена: {0} монеты",
  "Arrived  ·  {0} coins left": "Прибытие  ·  Осталось монет: {0}",
  "Custom waypoint": "Моя метка",
  "Pirate ship": "Пиратское судно",
  "Product tanker": "Нефтеналивной танкер",
  "LNG carrier": "Газовоз",
  "Container ship": "Контейнеровоз",
  Anchorage: "Якорная стоянка",
  "E   Dismount": "E   Сойти",
  "MP3, AAC, M4A, WAV, FLAC and AIFF": "MP3, AAC, M4A, WAV, FLAC и AIFF",
  "Coral Pass Light": "Маяк Кораллового пролива",
  "Center on player  ·  R": "Центрировать по игроку  ·  R",
};

const localizedInWeb = new Set([
  "C / Ctrl   Dive     Space   Rise     T   Back to helm     H   Controls",
  "T   Back to helm     Q   Map     ,   World     H   Controls",
  "Ahead / astern throttle", "Engine   ·   Center rudder", "Cycle view   ·   Cinematic view",
  "Overboard / return   ·   Board / take helm", "Map   ·   Inventory", "Air remaining · {0}%", "Depth · {0} m",
]);
const webFeatureFallbacks = [
  "Ultra", "Radio", "Radio off", "Close", "Recenter view", "Zoom in", "Zoom out", "Onboard shanty band",
  "Sailed track", "Horn", "Bell", "Red flare", "Green flare", " · tuning", " · unavailable", "Center on player  ·  R",
];
const shortcutWords = [
  "Accelerate", "Brake / reverse", "Steer", "Dismount", "Recenter", "Drag", "Wheel", "Select",
  "Buy", "Back to hold", "Use item", "Sell one", "Sell stack", "Pan map", "Zoom map", "Set waypoint",
  "Set at map center", "Arrow keys", "Crouch / dive", "Click",
];

const shortcutTemplates: Record<string, string> = {
  "W   Gas     S   Brake / reverse     A / D   Steer": "W   <Accelerate>     S   <Brake / reverse>     A / D   <Steer>",
  "E   Dismount     T   Back to helm     Q   Map     R   Recenter": "E   <Dismount>     T   <Back to helm>     Q   <Map>     R   <Recenter>",
  "E   Dismount": "E   <Dismount>",
  "Drag   ·   Wheel": "<Drag>   ·   <Wheel>",
  "Jump / rise   ·   Crouch / dive   ·   Torch": "<Jump / rise>   ·   <Crouch / dive>   ·   <Torch>",
  "Arrows   Select     Enter   Buy     1   Back to hold": "<Arrow keys>   <Select>     Enter   <Buy>     1   <Back to hold>",
  "Arrows   Select     Enter   Action     X   Sell one     Shift+X   Sell stack": "<Arrow keys>   <Select>     Enter   <Use item>     X   <Sell one>     Shift+X   <Sell stack>",
  "Drag   Pan     Scroll   Zoom     Click   Set waypoint     Enter   Set at map center": "<Drag>   <Pan map>     <Wheel>   <Zoom map>     <Click>   <Set waypoint>     Enter   <Set at map center>",
};

const frameLimits: Record<LanguageCode, string> = {
  en: "Frame rate limit", zh: "帧率限制", hi: "फ़्रेम दर सीमा", es: "Límite de FPS", fr: "Limite d’images par seconde",
  ar: "حد معدل الإطارات", bn: "ফ্রেম রেটের সীমা", pt: "Limite de FPS", ru: "Ограничение FPS",
  ur: "فریم ریٹ کی حد", id: "Batas laju bingkai", de: "Bildratenlimit", ja: "フレームレート上限",
  sw: "Kikomo cha kasi ya fremu", mr: "फ्रेम दर मर्यादा", te: "ఫ్రేమ్ రేట్ పరిమితి", tr: "Kare hızı sınırı",
  ta: "பிரேம் வீத வரம்பு", vi: "Giới hạn tốc độ khung hình", ko: "프레임 속도 제한", it: "Limite FPS",
  fa: "محدودیت نرخ فریم", pl: "Limit klatek na sekundę", uk: "Обмеження FPS", gu: "ફ્રેમ દર મર્યાદા",
  th: "จำกัดอัตราเฟรม", nl: "Framesnelheidslimiet", ms: "Had kadar bingkai", fil: "Limitasyon sa frame rate",
  he: "הגבלת קצב פריימים",
};

const russian = { ...desktopRussian, ...inventoryRussian };
const requiredDesktopKeys = new Set([
  ...Object.keys(russian).filter((key) => !localizedInWeb.has(key) && !Object.hasOwn(shortcutTemplates, key)),
  ...webFeatureFallbacks,
  ...shortcutWords,
]);

function desktopTranslations(code: LanguageCode): Record<string, string> {
  if (code === "ru") return { ...russian, ...meridianRussian, ...portBalanceMessages, ...missionRussian, ...missionCardsRussian };
  const path = new URL(`./locales/${code}.json`, import.meta.url);
  const words = JSON.parse(readFileSync(path, "utf8")) as Record<string, string>;
  for (const key of requiredDesktopKeys) {
    if (typeof words[key] !== "string" || !words[key].trim()) throw new Error(`${code} is missing ${key}`);
  }
  for (const key of Object.keys(words)) {
    if (!requiredDesktopKeys.has(key)) throw new Error(`${code} has an unknown translation key ${key}`);
  }
  return words;
}

function shortcuts(words: Record<string, string>, code: LanguageCode) {
  const { map } = getMessages(code);
  const { backToHelm, torch } = getDiverMessages(code);
  const { jump } = getPauseMessages(code).actions;
  const labels: Record<string, string> = {
    ...words, Map: map, "Back to helm": backToHelm, "Jump / rise": jump, Torch: torch,
  };
  return Object.fromEntries(Object.entries(shortcutTemplates).map(([key, template]) => [
    key, template.replace(/<([^>]+)>/g, (_, label: string) => labels[label]),
  ]));
}

const placeholderSignature = (value: string) => (value.match(/\{\d+\}/g) ?? []).sort().join(",");
const literal = (value: string) => `TEXT(${JSON.stringify(value)})`;
const output = [
  "// Generated by desktop/Tools/localization.ts from the web and desktop translation catalogs.",
  "constexpr FLanguage Languages[] = {",
  ...LANGUAGE_OPTIONS.map(({ code, name }) => `    {${literal(code)}, ${literal(name)}, ${isRtlLanguage(code)}},`),
  "};",
  "constexpr FAlias Aliases[] = {",
  ...Object.entries(LANGUAGE_ALIASES).map(([from, to]) => `    {${literal(from)}, ${literal(to)}},`),
  "};",
  "constexpr FTranslation Translations[] = {",
];

for (const [index, { code }] of LANGUAGE_OPTIONS.entries()) {
  if (code === "en") continue;
  const desktop = desktopTranslations(code);
  const translations = {
    ...shared(code, desktop), ...desktop, "Frame rate limit": frameLimits[code],
    ...toolTranslations(code), ...voyageMenuTranslations(code),
  };
  if (code !== "ru") {
    Object.assign(translations, shortcuts(desktop, code));
  }
  for (const [source, translation] of Object.entries(translations)) {
    if (placeholderSignature(source) !== placeholderSignature(translation) || /[\r\n]/.test(translation)) {
      throw new Error(`${code} has an invalid translation for ${source}`);
    }
    if (source !== translation && (source === "Select" || !shortcutWords.includes(source))) {
      output.push(`    {${index}, ${literal(source)}, ${literal(translation)}},`);
    }
  }
}
output.push("};", "");

const path = new URL("../Source/SailingLoadingScreen/Private/SailingLocalizationData.inl", import.meta.url);
const contents = output.join("\n");
if (process.argv.includes("--check")) {
  if (readFileSync(path, "utf8") !== contents) throw new Error("Desktop translations are out of date. Run npm run localization:desktop.");
} else {
  writeFileSync(path, contents);
}
