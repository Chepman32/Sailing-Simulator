export const LANGUAGE_OPTIONS = [
  { code: "en", name: "English" },
  { code: "zh", name: "中文" },
  { code: "hi", name: "हिन्दी" },
  { code: "es", name: "Español" },
  { code: "fr", name: "Français" },
  { code: "ar", name: "العربية" },
  { code: "bn", name: "বাংলা" },
  { code: "pt", name: "Português" },
  { code: "ru", name: "Русский" },
  { code: "ur", name: "اردو" },
  { code: "id", name: "Bahasa Indonesia" },
  { code: "de", name: "Deutsch" },
  { code: "ja", name: "日本語" },
  { code: "sw", name: "Kiswahili" },
  { code: "mr", name: "मराठी" },
  { code: "te", name: "తెలుగు" },
  { code: "tr", name: "Türkçe" },
  { code: "ta", name: "தமிழ்" },
  { code: "vi", name: "Tiếng Việt" },
  { code: "ko", name: "한국어" },
  { code: "it", name: "Italiano" },
  { code: "fa", name: "فارسی" },
  { code: "pl", name: "Polski" },
  { code: "uk", name: "Українська" },
  { code: "nl", name: "Nederlands" },
  { code: "th", name: "ไทย" },
  { code: "gu", name: "ગુજરાતી" },
  { code: "fil", name: "Filipino" },
  { code: "ms", name: "Bahasa Melayu" },
  { code: "he", name: "עברית" },
] as const;

export type LanguageCode = (typeof LANGUAGE_OPTIONS)[number]["code"];

const ENGLISH_MESSAGES = {
  loadingTitle: "Preparing the tropical sea",
  loading: "Loading",
  rendererNotice: "Renderer notice",
  sceneInterrupted: "Scene interrupted",
  reload: "Reload simulator",
  speed: "Speed",
  depth: "Depth",
  apparentWind: "Apparent wind",
  heading: "Heading",
  controls: "Controls",
  sailingControls: "Sailing controls",
  worldControls: "World controls",
  installApp: "Install app",
  credits: "3D credits",
  expand: "Expand control panel",
  minimize: "Minimize control panel",
  timeOfDay: "Time of day",
  day: "Day",
  night: "Night",
  start: "Start",
  stop: "Stop",
  sound: "Sound",
  tapSound: "Tap for sound",
  engineSound: "Engine sound",
  camera: "Camera",
  chase: "Chase",
  helm: "Helm",
  orbit: "Orbit",
  drone: "Drone",
  sailTrim: "Sail trim",
  quality: "Quality",
  low: "Low",
  medium: "Medium",
  high: "High",
  reset: "Reset scene", photoMode: "Cinematic mode", photoModeHint: "Exit cinematic mode: tap anywhere / Esc", shoreGuard: "Steering clear of the island",
  language: "Language",
  rudder: "Rudder",
  port: "Port",
  starboard: "Starboard",
  center: "Center",
  centerRudder: "Center rudder",
  engine: "Engine",
  on: "On",
  off: "Off",
  throttle: "Throttle",
  forward: "Fwd",
  reverse: "Rev",
  fullAhead: "Full ahead",
  halfAhead: "Half ahead",
  slowAhead: "Slow ahead",
  fullAstern: "Full astern",
  halfAstern: "Half astern",
  slowAstern: "Slow astern",
  neutral: "Neutral",
  autoTime: "Auto time of day",
  weather: "Weather",
  weatherAuto: "Auto",
  weatherManual: "Manual",
  weatherClear: "Sunny",
  weatherCloudy: "Cloudy",
  weatherOvercast: "Overcast",
  weatherRain: "Rain",
  weatherDownpour: "Downpour",
  weatherStorm: "Storm",
  weatherHurricane: "Hurricane",
  waves: "Waves",
  wind: "Wind",
  help: "Swipe the sea to look · pinch to zoom · use rudder and throttle independently",
};

import { PORT_TRANSLATIONS, type PortMessages } from "./portMessages";

type CoreMessages = { [Key in keyof typeof ENGLISH_MESSAGES]: string };
export type Messages = CoreMessages & PortMessages;

const TRANSLATIONS: Record<LanguageCode, CoreMessages> = {
  en: ENGLISH_MESSAGES,
  zh: {
    loadingTitle: "正在准备热带海域", loading: "加载中", rendererNotice: "渲染器提示", sceneInterrupted: "场景已中断", reload: "重新加载模拟器",
    speed: "速度", depth: "水深", apparentWind: "视风", heading: "航向", controls: "控制", sailingControls: "航行控制", worldControls: "世界控制", installApp: "安装应用", credits: "3D 模型鸣谢", expand: "展开控制面板", minimize: "收起控制面板",
    timeOfDay: "时间段", day: "白天", night: "夜晚", start: "启动", stop: "停止", sound: "声音", tapSound: "点击启用声音", engineSound: "发动机声音", camera: "相机", chase: "追随", helm: "舵位", orbit: "环绕", drone: "无人机",
    sailTrim: "帆调整", quality: "画质", low: "低", medium: "中", high: "高", reset: "重置场景", photoMode: "电影模式", photoModeHint: "退出电影模式：点击屏幕 / Esc", shoreGuard: "正在避开岛屿", language: "语言", rudder: "船舵", port: "左舷", starboard: "右舷", center: "居中", centerRudder: "舵回中",
    engine: "发动机", on: "开", off: "关", throttle: "油门", forward: "前进", reverse: "后退", fullAhead: "全速前进", halfAhead: "半速前进", slowAhead: "慢速前进", fullAstern: "全速后退", halfAstern: "半速后退", slowAstern: "慢速后退", neutral: "空挡",
    autoTime: "自动昼夜", weather: "天气", weatherAuto: "自动", weatherManual: "手动", weatherClear: "晴朗", weatherCloudy: "多云", weatherOvercast: "阴", weatherRain: "雨", weatherDownpour: "暴雨", weatherStorm: "风暴", weatherHurricane: "飓风", waves: "浪高", wind: "风",
    help: "滑动海面查看 · 双指缩放 · 船舵与油门可独立控制",
  },
  hi: {
    loadingTitle: "उष्णकटिबंधीय समुद्र तैयार हो रहा है", loading: "लोड हो रहा है", rendererNotice: "रेंडरर सूचना", sceneInterrupted: "दृश्य रुक गया", reload: "सिम्युलेटर फिर लोड करें",
    speed: "गति", depth: "गहराई", apparentWind: "आभासी हवा", heading: "दिशा", controls: "नियंत्रण", sailingControls: "नौकायन नियंत्रण", worldControls: "दुनिया का नियंत्रण", installApp: "ऐप इंस्टॉल करें", credits: "3D श्रेय", expand: "कंट्रोल पैनल खोलें", minimize: "कंट्रोल पैनल छोटा करें",
    timeOfDay: "दिन का समय", day: "दिन", night: "रात", start: "चालू", stop: "बंद", sound: "ध्वनि", tapSound: "ध्वनि के लिए टैप करें", engineSound: "इंजन ध्वनि", camera: "कैमरा", chase: "पीछा", helm: "हेल्म", orbit: "परिक्रमा", drone: "ड्रोन",
    sailTrim: "पाल ट्रिम", quality: "गुणवत्ता", low: "कम", medium: "मध्यम", high: "उच्च", reset: "दृश्य रीसेट", photoMode: "सिनेमैटिक मोड", photoModeHint: "सिनेमैटिक मोड से बाहर: कहीं भी टैप करें / Esc", shoreGuard: "द्वीप से बचते हुए", language: "भाषा", rudder: "पतवार", port: "बायाँ", starboard: "दायाँ", center: "मध्य", centerRudder: "पतवार मध्य करें",
    engine: "इंजन", on: "चालू", off: "बंद", throttle: "थ्रॉटल", forward: "आगे", reverse: "पीछे", fullAhead: "पूरी गति आगे", halfAhead: "आधी गति आगे", slowAhead: "धीरे आगे", fullAstern: "पूरी गति पीछे", halfAstern: "आधी गति पीछे", slowAstern: "धीरे पीछे", neutral: "न्यूट्रल",
    autoTime: "स्वचालित दिन-रात", weather: "मौसम", weatherAuto: "स्वचालित", weatherManual: "मैनुअल", weatherClear: "धूप", weatherCloudy: "बादल", weatherOvercast: "घना बादल", weatherRain: "बारिश", weatherDownpour: "मूसलाधार", weatherStorm: "तूफ़ान", weatherHurricane: "चक्रवात", waves: "लहरें", wind: "हवा",
    help: "देखने के लिए समुद्र पर स्वाइप करें · ज़ूम के लिए पिंच करें · पतवार और थ्रॉटल अलग चलाएँ",
  },
  es: {
    loadingTitle: "Preparando el mar tropical", loading: "Cargando", rendererNotice: "Aviso del renderizador", sceneInterrupted: "Escena interrumpida", reload: "Recargar simulador",
    speed: "Velocidad", depth: "Profundidad", apparentWind: "Viento aparente", heading: "Rumbo", controls: "Controles", sailingControls: "Controles de navegación", worldControls: "Control del mundo", installApp: "Instalar app", credits: "Créditos 3D", expand: "Abrir panel de control", minimize: "Minimizar panel de control",
    timeOfDay: "Hora del día", day: "Día", night: "Noche", start: "Arrancar", stop: "Parar", sound: "Sonido", tapSound: "Toca para oír", engineSound: "Sonido del motor", camera: "Cámara", chase: "Seguimiento", helm: "Timón", orbit: "Órbita", drone: "Dron",
    sailTrim: "Ajuste de vela", quality: "Calidad", low: "Baja", medium: "Media", high: "Alta", reset: "Reiniciar escena", photoMode: "Modo cinematográfico", photoModeHint: "Salir del modo cinematográfico: toca la pantalla / Esc", shoreGuard: "Evitando la isla", language: "Idioma", rudder: "Timón", port: "Babor", starboard: "Estribor", center: "Centro", centerRudder: "Centrar timón",
    engine: "Motor", on: "Encendido", off: "Apagado", throttle: "Acelerador", forward: "Avante", reverse: "Atrás", fullAhead: "Toda avante", halfAhead: "Media avante", slowAhead: "Lenta avante", fullAstern: "Toda atrás", halfAstern: "Media atrás", slowAstern: "Lenta atrás", neutral: "Neutro",
    autoTime: "Hora del día automática", weather: "Clima", weatherAuto: "Auto", weatherManual: "Manual", weatherClear: "Soleado", weatherCloudy: "Nublado", weatherOvercast: "Cubierto", weatherRain: "Lluvia", weatherDownpour: "Aguacero", weatherStorm: "Tormenta", weatherHurricane: "Huracán", waves: "Olas", wind: "Viento",
    help: "Desliza sobre el mar para mirar · pellizca para ampliar · usa timón y acelerador por separado",
  },
  fr: {
    loadingTitle: "Préparation de la mer tropicale", loading: "Chargement", rendererNotice: "Avis du moteur graphique", sceneInterrupted: "Scène interrompue", reload: "Recharger le simulateur",
    speed: "Vitesse", depth: "Profondeur", apparentWind: "Vent apparent", heading: "Cap", controls: "Commandes", sailingControls: "Commandes de navigation", worldControls: "Contrôle du monde", installApp: "Installer l’app", credits: "Crédits 3D", expand: "Ouvrir le panneau", minimize: "Réduire le panneau",
    timeOfDay: "Moment de la journée", day: "Jour", night: "Nuit", start: "Démarrer", stop: "Arrêter", sound: "Son", tapSound: "Touchez pour le son", engineSound: "Son moteur", camera: "Caméra", chase: "Suivi", helm: "Barre", orbit: "Orbite", drone: "Drone",
    sailTrim: "Réglage des voiles", quality: "Qualité", low: "Basse", medium: "Moyenne", high: "Haute", reset: "Réinitialiser la scène", photoMode: "Mode cinématique", photoModeHint: "Quitter le mode cinématique : touchez l’écran / Échap", shoreGuard: "Évitement de l’île", language: "Langue", rudder: "Gouvernail", port: "Bâbord", starboard: "Tribord", center: "Centre", centerRudder: "Centrer le gouvernail",
    engine: "Moteur", on: "Marche", off: "Arrêt", throttle: "Manette", forward: "Avant", reverse: "Arrière", fullAhead: "Toute avant", halfAhead: "Demi avant", slowAhead: "Lente avant", fullAstern: "Toute arrière", halfAstern: "Demi arrière", slowAstern: "Lente arrière", neutral: "Neutre",
    autoTime: "Heure du jour automatique", weather: "Météo", weatherAuto: "Auto", weatherManual: "Manuel", weatherClear: "Ensoleillé", weatherCloudy: "Nuageux", weatherOvercast: "Couvert", weatherRain: "Pluie", weatherDownpour: "Averse", weatherStorm: "Tempête", weatherHurricane: "Ouragan", waves: "Vagues", wind: "Vent",
    help: "Glissez sur la mer pour regarder · pincez pour zoomer · pilotez gouvernail et manette séparément",
  },
  ar: {
    loadingTitle: "جارٍ تجهيز البحر الاستوائي", loading: "جارٍ التحميل", rendererNotice: "تنبيه العرض", sceneInterrupted: "توقف المشهد", reload: "إعادة تحميل المحاكي",
    speed: "السرعة", depth: "العمق", apparentWind: "الرياح الظاهرية", heading: "الاتجاه", controls: "التحكم", sailingControls: "أدوات الإبحار", worldControls: "التحكم في العالم", installApp: "تثبيت التطبيق", credits: "اعتمادات 3D", expand: "فتح لوحة التحكم", minimize: "تصغير لوحة التحكم",
    timeOfDay: "وقت اليوم", day: "نهار", night: "ليل", start: "تشغيل", stop: "إيقاف", sound: "الصوت", tapSound: "المس لتشغيل الصوت", engineSound: "صوت المحرك", camera: "الكاميرا", chase: "مطاردة", helm: "الدفة", orbit: "مدار", drone: "طائرة",
    sailTrim: "ضبط الشراع", quality: "الجودة", low: "منخفضة", medium: "متوسطة", high: "عالية", reset: "إعادة ضبط المشهد", photoMode: "الوضع السينمائي", photoModeHint: "الخروج من الوضع السينمائي: انقر في أي مكان / Esc", shoreGuard: "الابتعاد عن الجزيرة", language: "اللغة", rudder: "الدفة", port: "الميسرة", starboard: "الميمنة", center: "الوسط", centerRudder: "توسيط الدفة",
    engine: "المحرك", on: "تشغيل", off: "إيقاف", throttle: "الخانق", forward: "أمام", reverse: "خلف", fullAhead: "أقصى سرعة أمام", halfAhead: "نصف سرعة أمام", slowAhead: "ببطء أمام", fullAstern: "أقصى سرعة خلف", halfAstern: "نصف سرعة خلف", slowAstern: "ببطء خلف", neutral: "محايد",
    autoTime: "تغيّر الوقت تلقائيًا", weather: "الطقس", weatherAuto: "تلقائي", weatherManual: "يدوي", weatherClear: "مشمس", weatherCloudy: "غائم", weatherOvercast: "كثيف الغيوم", weatherRain: "مطر", weatherDownpour: "وابل", weatherStorm: "عاصفة", weatherHurricane: "إعصار", waves: "الأمواج", wind: "الريح",
    help: "اسحب فوق البحر للنظر · قرّب بإصبعين · استخدم الدفة والخانق بشكل مستقل",
  },
  bn: {
    loadingTitle: "ক্রান্তীয় সমুদ্র প্রস্তুত হচ্ছে", loading: "লোড হচ্ছে", rendererNotice: "রেন্ডারার বার্তা", sceneInterrupted: "দৃশ্য থেমে গেছে", reload: "সিমুলেটর রিলোড করুন",
    speed: "গতি", depth: "গভীরতা", apparentWind: "আপাত বাতাস", heading: "দিক", controls: "নিয়ন্ত্রণ", sailingControls: "নৌযাত্রা নিয়ন্ত্রণ", worldControls: "বিশ্ব নিয়ন্ত্রণ", installApp: "অ্যাপ ইনস্টল করুন", credits: "3D কৃতিত্ব", expand: "কন্ট্রোল প্যানেল খুলুন", minimize: "কন্ট্রোল প্যানেল ছোট করুন",
    timeOfDay: "দিনের সময়", day: "দিন", night: "রাত", start: "চালু", stop: "বন্ধ", sound: "শব্দ", tapSound: "শব্দের জন্য ট্যাপ করুন", engineSound: "ইঞ্জিনের শব্দ", camera: "ক্যামেরা", chase: "অনুসরণ", helm: "হাল", orbit: "কক্ষপথ", drone: "ড্রোন",
    sailTrim: "পাল ট্রিম", quality: "মান", low: "কম", medium: "মাঝারি", high: "উচ্চ", reset: "দৃশ্য রিসেট", photoMode: "সিনেমাটিক মোড", photoModeHint: "সিনেমাটিক মোড থেকে বের হন: যেকোনো জায়গায় ট্যাপ / Esc", shoreGuard: "দ্বীপ এড়িয়ে চলছে", language: "ভাষা", rudder: "হাল", port: "বাম", starboard: "ডান", center: "মাঝে", centerRudder: "হাল মাঝখানে",
    engine: "ইঞ্জিন", on: "চালু", off: "বন্ধ", throttle: "থ্রটল", forward: "সামনে", reverse: "পেছনে", fullAhead: "পুরো সামনে", halfAhead: "অর্ধেক সামনে", slowAhead: "ধীরে সামনে", fullAstern: "পুরো পেছনে", halfAstern: "অর্ধেক পেছনে", slowAstern: "ধীরে পেছনে", neutral: "নিরপেক্ষ",
    autoTime: "স্বয়ংক্রিয় দিন-রাত", weather: "আবহাওয়া", weatherAuto: "স্বয়ংক্রিয়", weatherManual: "ম্যানুয়াল", weatherClear: "রৌদ্রোজ্জ্বল", weatherCloudy: "মেঘলা", weatherOvercast: "ঘন মেঘ", weatherRain: "বৃষ্টি", weatherDownpour: "মুষলধারে", weatherStorm: "ঝড়", weatherHurricane: "ঘূর্ণিঝড়", waves: "ঢেউ", wind: "বাতাস",
    help: "দেখতে সমুদ্রে সোয়াইপ করুন · জুম করতে পিঞ্চ করুন · হাল ও থ্রটল আলাদাভাবে চালান",
  },
  pt: {
    loadingTitle: "Preparando o mar tropical", loading: "Carregando", rendererNotice: "Aviso do renderizador", sceneInterrupted: "Cena interrompida", reload: "Recarregar simulador",
    speed: "Velocidade", depth: "Profundidade", apparentWind: "Vento aparente", heading: "Rumo", controls: "Controles", sailingControls: "Controles de navegação", worldControls: "Controle do mundo", installApp: "Instalar app", credits: "Créditos 3D", expand: "Abrir painel de controle", minimize: "Minimizar painel de controle",
    timeOfDay: "Hora do dia", day: "Dia", night: "Noite", start: "Ligar", stop: "Parar", sound: "Som", tapSound: "Toque para ouvir", engineSound: "Som do motor", camera: "Câmera", chase: "Seguir", helm: "Leme", orbit: "Órbita", drone: "Drone",
    sailTrim: "Ajuste da vela", quality: "Qualidade", low: "Baixa", medium: "Média", high: "Alta", reset: "Reiniciar cena", photoMode: "Modo cinematográfico", photoModeHint: "Sair do modo cinematográfico: toque na tela / Esc", shoreGuard: "Desviando da ilha", language: "Idioma", rudder: "Leme", port: "Bombordo", starboard: "Estibordo", center: "Centro", centerRudder: "Centralizar leme",
    engine: "Motor", on: "Ligado", off: "Desligado", throttle: "Acelerador", forward: "Avante", reverse: "Ré", fullAhead: "Toda avante", halfAhead: "Meia avante", slowAhead: "Devagar avante", fullAstern: "Toda ré", halfAstern: "Meia ré", slowAstern: "Devagar ré", neutral: "Neutro",
    autoTime: "Hora do dia automática", weather: "Clima", weatherAuto: "Auto", weatherManual: "Manual", weatherClear: "Ensolarado", weatherCloudy: "Nublado", weatherOvercast: "Encoberto", weatherRain: "Chuva", weatherDownpour: "Aguaceiro", weatherStorm: "Tempestade", weatherHurricane: "Furacão", waves: "Ondas", wind: "Vento",
    help: "Deslize no mar para olhar · belisque para ampliar · use leme e acelerador separadamente",
  },
  ru: {
    loadingTitle: "Подготовка тропического моря", loading: "Загрузка", rendererNotice: "Сообщение рендера", sceneInterrupted: "Сцена прервана", reload: "Перезагрузить симулятор",
    speed: "Скорость", depth: "Глубина", apparentWind: "Вымпельный ветер", heading: "Курс", controls: "Управление", sailingControls: "Управление яхтой", worldControls: "Управление миром", installApp: "Установить приложение", credits: "3D-модели", expand: "Развернуть панель", minimize: "Свернуть панель",
    timeOfDay: "Время дня", day: "День", night: "Ночь", start: "Запустить", stop: "Остановить", sound: "Звук", tapSound: "Нажмите для звука", engineSound: "Звук двигателя", camera: "Камера", chase: "Слежение", helm: "Штурвал", orbit: "Орбита", drone: "Дрон",
    sailTrim: "Настройка паруса", quality: "Качество", low: "Низкое", medium: "Среднее", high: "Высокое", reset: "Сброс сцены", photoMode: "Кинематографический режим", photoModeHint: "Выход из кинорежима: коснитесь экрана / Esc", shoreGuard: "Обход острова", language: "Язык", rudder: "Руль", port: "Левый борт", starboard: "Правый борт", center: "Центр", centerRudder: "Выровнять руль",
    engine: "Двигатель", on: "Вкл", off: "Выкл", throttle: "Газ", forward: "Вперёд", reverse: "Назад", fullAhead: "Полный вперёд", halfAhead: "Средний вперёд", slowAhead: "Малый вперёд", fullAstern: "Полный назад", halfAstern: "Средний назад", slowAstern: "Малый назад", neutral: "Нейтраль",
    autoTime: "Авто смена времени суток", weather: "Погода", weatherAuto: "Авто", weatherManual: "Вручную", weatherClear: "Солнечно", weatherCloudy: "Облачно", weatherOvercast: "Пасмурно", weatherRain: "Дождь", weatherDownpour: "Ливень", weatherStorm: "Шторм", weatherHurricane: "Ураган", waves: "Волны", wind: "Ветер",
    help: "Свайп по морю — обзор · щипок — масштаб · руль и газ работают независимо",
  },
  ur: {
    loadingTitle: "استوائی سمندر تیار ہو رہا ہے", loading: "لوڈ ہو رہا ہے", rendererNotice: "رینڈرر اطلاع", sceneInterrupted: "منظر رک گیا", reload: "سمولیٹر دوبارہ لوڈ کریں",
    speed: "رفتار", depth: "گہرائی", apparentWind: "ظاہری ہوا", heading: "سمت", controls: "کنٹرول", sailingControls: "کشتی کے کنٹرول", worldControls: "دنیا کا کنٹرول", installApp: "ایپ انسٹال کریں", credits: "3D کریڈٹس", expand: "کنٹرول پینل کھولیں", minimize: "کنٹرول پینل چھوٹا کریں",
    timeOfDay: "دن کا وقت", day: "دن", night: "رات", start: "چلائیں", stop: "روکیں", sound: "آواز", tapSound: "آواز کے لیے ٹیپ کریں", engineSound: "انجن کی آواز", camera: "کیمرہ", chase: "پیچھا", helm: "ہیلم", orbit: "مدار", drone: "ڈرون",
    sailTrim: "بادبان ٹرم", quality: "معیار", low: "کم", medium: "درمیانہ", high: "اعلیٰ", reset: "منظر ری سیٹ", photoMode: "سنیمیٹک موڈ", photoModeHint: "سنیمیٹک موڈ سے نکلیں: کہیں بھی ٹیپ کریں / Esc", shoreGuard: "جزیرے سے بچاؤ", language: "زبان", rudder: "پتوار", port: "بایاں", starboard: "دایاں", center: "مرکز", centerRudder: "پتوار مرکز کریں",
    engine: "انجن", on: "چالو", off: "بند", throttle: "تھروٹل", forward: "آگے", reverse: "پیچھے", fullAhead: "پوری رفتار آگے", halfAhead: "آدھی رفتار آگے", slowAhead: "آہستہ آگے", fullAstern: "پوری رفتار پیچھے", halfAstern: "آدھی رفتار پیچھے", slowAstern: "آہستہ پیچھے", neutral: "نیوٹرل",
    autoTime: "خودکار دن رات", weather: "موسم", weatherAuto: "خودکار", weatherManual: "دستی", weatherClear: "دھوپ", weatherCloudy: "ابر آلود", weatherOvercast: "گھنے بادل", weatherRain: "بارش", weatherDownpour: "موسلا دھار", weatherStorm: "طوفان", weatherHurricane: "سمندری طوفان", waves: "لہریں", wind: "ہوا",
    help: "دیکھنے کے لیے سمندر پر سوائپ کریں · زوم کے لیے پنچ کریں · پتوار اور تھروٹل الگ چلائیں",
  },
  id: {
    loadingTitle: "Menyiapkan laut tropis", loading: "Memuat", rendererNotice: "Pemberitahuan renderer", sceneInterrupted: "Adegan terhenti", reload: "Muat ulang simulator",
    speed: "Kecepatan", depth: "Kedalaman", apparentWind: "Angin semu", heading: "Haluan", controls: "Kontrol", sailingControls: "Kontrol pelayaran", worldControls: "Kontrol dunia", installApp: "Pasang aplikasi", credits: "Kredit 3D", expand: "Buka panel kontrol", minimize: "Kecilkan panel kontrol",
    timeOfDay: "Waktu hari", day: "Siang", night: "Malam", start: "Nyalakan", stop: "Matikan", sound: "Suara", tapSound: "Ketuk untuk suara", engineSound: "Suara mesin", camera: "Kamera", chase: "Ikuti", helm: "Kemudi", orbit: "Orbit", drone: "Drone",
    sailTrim: "Trim layar", quality: "Kualitas", low: "Rendah", medium: "Sedang", high: "Tinggi", reset: "Atur ulang adegan", photoMode: "Mode sinematik", photoModeHint: "Keluar mode sinematik: ketuk layar / Esc", shoreGuard: "Menghindari pulau", language: "Bahasa", rudder: "Kemudi", port: "Kiri", starboard: "Kanan", center: "Tengah", centerRudder: "Tengahkan kemudi",
    engine: "Mesin", on: "Nyala", off: "Mati", throttle: "Gas", forward: "Maju", reverse: "Mundur", fullAhead: "Maju penuh", halfAhead: "Maju setengah", slowAhead: "Maju pelan", fullAstern: "Mundur penuh", halfAstern: "Mundur setengah", slowAstern: "Mundur pelan", neutral: "Netral",
    autoTime: "Waktu otomatis", weather: "Cuaca", weatherAuto: "Otomatis", weatherManual: "Manual", weatherClear: "Cerah", weatherCloudy: "Berawan", weatherOvercast: "Mendung", weatherRain: "Hujan", weatherDownpour: "Hujan lebat", weatherStorm: "Badai", weatherHurricane: "Topan", waves: "Ombak", wind: "Angin",
    help: "Geser laut untuk melihat · cubit untuk zoom · gunakan kemudi dan gas secara terpisah",
  },
  de: {
    loadingTitle: "Das tropische Meer wird vorbereitet", loading: "Laden", rendererNotice: "Renderer-Hinweis", sceneInterrupted: "Szene unterbrochen", reload: "Simulator neu laden",
    speed: "Geschwindigkeit", depth: "Tiefe", apparentWind: "Scheinbarer Wind", heading: "Kurs", controls: "Steuerung", sailingControls: "Segelsteuerung", worldControls: "Weltsteuerung", installApp: "App installieren", credits: "3D-Credits", expand: "Steuerfeld öffnen", minimize: "Steuerfeld minimieren",
    timeOfDay: "Tageszeit", day: "Tag", night: "Nacht", start: "Start", stop: "Stopp", sound: "Ton", tapSound: "Für Ton tippen", engineSound: "Motorgeräusch", camera: "Kamera", chase: "Verfolgung", helm: "Steuerstand", orbit: "Orbit", drone: "Drohne",
    sailTrim: "Segeltrimm", quality: "Qualität", low: "Niedrig", medium: "Mittel", high: "Hoch", reset: "Szene zurücksetzen", photoMode: "Kinomodus", photoModeHint: "Kinomodus beenden: irgendwo tippen / Esc", shoreGuard: "Weicht der Insel aus", language: "Sprache", rudder: "Ruder", port: "Backbord", starboard: "Steuerbord", center: "Mitte", centerRudder: "Ruder zentrieren",
    engine: "Motor", on: "Ein", off: "Aus", throttle: "Gashebel", forward: "Voraus", reverse: "Zurück", fullAhead: "Volle Kraft voraus", halfAhead: "Halbe Kraft voraus", slowAhead: "Langsam voraus", fullAstern: "Volle Kraft zurück", halfAstern: "Halbe Kraft zurück", slowAstern: "Langsam zurück", neutral: "Neutral",
    autoTime: "Tageszeit automatisch", weather: "Wetter", weatherAuto: "Auto", weatherManual: "Manuell", weatherClear: "Sonnig", weatherCloudy: "Wolkig", weatherOvercast: "Bedeckt", weatherRain: "Regen", weatherDownpour: "Starkregen", weatherStorm: "Sturm", weatherHurricane: "Orkan", waves: "Wellen", wind: "Wind",
    help: "Zum Umschauen über das Meer wischen · zum Zoomen aufziehen · Ruder und Gas getrennt bedienen",
  },
  ja: {
    loadingTitle: "南国の海を準備中", loading: "読み込み中", rendererNotice: "描画のお知らせ", sceneInterrupted: "シーンが中断されました", reload: "シミュレーターを再読み込み",
    speed: "速度", depth: "水深", apparentWind: "見かけの風", heading: "針路", controls: "操作", sailingControls: "セーリング操作", worldControls: "ワールド操作", installApp: "アプリをインストール", credits: "3Dクレジット", expand: "操作パネルを開く", minimize: "操作パネルを最小化",
    timeOfDay: "時間帯", day: "昼", night: "夜", start: "始動", stop: "停止", sound: "サウンド", tapSound: "タップして音を再生", engineSound: "エンジン音", camera: "カメラ", chase: "追従", helm: "操舵席", orbit: "周回", drone: "ドローン",
    sailTrim: "セール調整", quality: "画質", low: "低", medium: "中", high: "高", reset: "シーンをリセット", photoMode: "シネマモード", photoModeHint: "シネマモード終了：画面をタップ / Esc", shoreGuard: "島を回避中", language: "言語", rudder: "舵", port: "左舷", starboard: "右舷", center: "中央", centerRudder: "舵を中央へ",
    engine: "エンジン", on: "オン", off: "オフ", throttle: "スロットル", forward: "前進", reverse: "後進", fullAhead: "全速前進", halfAhead: "半速前進", slowAhead: "微速前進", fullAstern: "全速後進", halfAstern: "半速後進", slowAstern: "微速後進", neutral: "ニュートラル",
    autoTime: "時間帯の自動変化", weather: "天気", weatherAuto: "自動", weatherManual: "手動", weatherClear: "快晴", weatherCloudy: "曇り", weatherOvercast: "本曇り", weatherRain: "雨", weatherDownpour: "豪雨", weatherStorm: "嵐", weatherHurricane: "ハリケーン", waves: "波", wind: "風",
    help: "海面をスワイプして見回す · ピンチでズーム · 舵とスロットルは個別に操作",
  },
  sw: {
    loadingTitle: "Kuandaa bahari ya kitropiki", loading: "Inapakia", rendererNotice: "Taarifa ya uonyeshaji", sceneInterrupted: "Mandhari imesimama", reload: "Pakia kiigaji upya",
    speed: "Kasi", depth: "Kina", apparentWind: "Upepo dhahiri", heading: "Mwelekeo", controls: "Vidhibiti", sailingControls: "Vidhibiti vya meli", worldControls: "Udhibiti wa dunia", installApp: "Sakinisha programu", credits: "Shukrani za 3D", expand: "Fungua paneli", minimize: "Punguza paneli",
    timeOfDay: "Wakati wa siku", day: "Mchana", night: "Usiku", start: "Washa", stop: "Zima", sound: "Sauti", tapSound: "Gusa kwa sauti", engineSound: "Sauti ya injini", camera: "Kamera", chase: "Fuata", helm: "Usukani", orbit: "Mzunguko", drone: "Droni",
    sailTrim: "Mpangilio wa tanga", quality: "Ubora", low: "Chini", medium: "Kati", high: "Juu", reset: "Anza mandhari upya", photoMode: "Hali ya sinema", photoModeHint: "Toka hali ya sinema: gusa popote / Esc", shoreGuard: "Inaepuka kisiwa", language: "Lugha", rudder: "Usukani", port: "Kushoto", starboard: "Kulia", center: "Katikati", centerRudder: "Weka usukani kati",
    engine: "Injini", on: "Imewashwa", off: "Imezimwa", throttle: "Kasi", forward: "Mbele", reverse: "Nyuma", fullAhead: "Mbele kabisa", halfAhead: "Nusu mbele", slowAhead: "Polepole mbele", fullAstern: "Nyuma kabisa", halfAstern: "Nusu nyuma", slowAstern: "Polepole nyuma", neutral: "Huru",
    autoTime: "Muda wa siku kiotomatiki", weather: "Hali ya hewa", weatherAuto: "Kiotomatiki", weatherManual: "Mwenyewe", weatherClear: "Jua kali", weatherCloudy: "Mawingu", weatherOvercast: "Anga zito", weatherRain: "Mvua", weatherDownpour: "Mvua kubwa", weatherStorm: "Dhoruba", weatherHurricane: "Kimbunga", waves: "Mawimbi", wind: "Upepo",
    help: "Telezesha baharini kutazama · bana kukuza · tumia usukani na kasi kando",
  },
  mr: {
    loadingTitle: "उष्णकटिबंधीय समुद्र तयार होत आहे", loading: "लोड होत आहे", rendererNotice: "रेंडरर सूचना", sceneInterrupted: "दृश्य थांबले", reload: "सिम्युलेटर पुन्हा लोड करा",
    speed: "वेग", depth: "खोली", apparentWind: "आभासी वारा", heading: "दिशा", controls: "नियंत्रणे", sailingControls: "नौकानयन नियंत्रण", worldControls: "जगाचे नियंत्रण", installApp: "ॲप इंस्टॉल करा", credits: "3D श्रेय", expand: "नियंत्रण पॅनेल उघडा", minimize: "नियंत्रण पॅनेल लहान करा",
    timeOfDay: "दिवसाची वेळ", day: "दिवस", night: "रात्र", start: "सुरू", stop: "बंद", sound: "आवाज", tapSound: "आवाजासाठी टॅप करा", engineSound: "इंजिन आवाज", camera: "कॅमेरा", chase: "पाठलाग", helm: "सुकाणू", orbit: "कक्षा", drone: "ड्रोन",
    sailTrim: "शिड समायोजन", quality: "गुणवत्ता", low: "कमी", medium: "मध्यम", high: "उच्च", reset: "दृश्य रीसेट", photoMode: "सिनेमॅटिक मोड", photoModeHint: "सिनेमॅटिक मोडमधून बाहेर: कुठेही टॅप करा / Esc", shoreGuard: "बेट टाळत आहे", language: "भाषा", rudder: "सुकाणू", port: "डावा", starboard: "उजवा", center: "मध्य", centerRudder: "सुकाणू मध्य करा",
    engine: "इंजिन", on: "चालू", off: "बंद", throttle: "थ्रॉटल", forward: "पुढे", reverse: "मागे", fullAhead: "पूर्ण पुढे", halfAhead: "अर्धे पुढे", slowAhead: "हळू पुढे", fullAstern: "पूर्ण मागे", halfAstern: "अर्धे मागे", slowAstern: "हळू मागे", neutral: "न्यूट्रल",
    autoTime: "स्वयंचलित दिवस-रात्र", weather: "हवामान", weatherAuto: "स्वयंचलित", weatherManual: "मॅन्युअल", weatherClear: "सूर्यप्रकाश", weatherCloudy: "ढगाळ", weatherOvercast: "दाट ढग", weatherRain: "पाऊस", weatherDownpour: "मुसळधार", weatherStorm: "वादळ", weatherHurricane: "चक्रीवादळ", waves: "लाटा", wind: "वारा",
    help: "पाहण्यासाठी समुद्रावर स्वाइप करा · झूमसाठी पिंच करा · सुकाणू व थ्रॉटल स्वतंत्र वापरा",
  },
  te: {
    loadingTitle: "ఉష్ణమండల సముద్రం సిద్ధమవుతోంది", loading: "లోడ్ అవుతోంది", rendererNotice: "రెండరర్ సమాచారం", sceneInterrupted: "దృశ్యం ఆగింది", reload: "సిమ్యులేటర్‌ను మళ్లీ లోడ్ చేయండి",
    speed: "వేగం", depth: "లోతు", apparentWind: "కనిపించే గాలి", heading: "దిశ", controls: "నియంత్రణలు", sailingControls: "నౌక నియంత్రణలు", worldControls: "ప్రపంచ నియంత్రణ", installApp: "యాప్ ఇన్‌స్టాల్ చేయండి", credits: "3D క్రెడిట్లు", expand: "నియంత్రణ ప్యానెల్ తెరవండి", minimize: "నియంత్రణ ప్యానెల్ చిన్నది చేయండి",
    timeOfDay: "రోజు సమయం", day: "పగలు", night: "రాత్రి", start: "ప్రారంభం", stop: "ఆపు", sound: "శబ్దం", tapSound: "శబ్దం కోసం నొక్కండి", engineSound: "ఇంజిన్ శబ్దం", camera: "కెమెరా", chase: "వెంట", helm: "హెల్మ్", orbit: "కక్ష్య", drone: "డ్రోన్",
    sailTrim: "తెర సర్దుబాటు", quality: "నాణ్యత", low: "తక్కువ", medium: "మధ్య", high: "అధిక", reset: "దృశ్యాన్ని రీసెట్ చేయి", photoMode: "సినిమాటిక్ మోడ్", photoModeHint: "సినిమాటిక్ మోడ్ నుండి నిష్క్రమణ: ఎక్కడైనా తట్టండి / Esc", shoreGuard: "ద్వీపాన్ని తప్పిస్తోంది", language: "భాష", rudder: "చుక్కాని", port: "ఎడమ", starboard: "కుడి", center: "మధ్య", centerRudder: "చుక్కాని మధ్యకు",
    engine: "ఇంజిన్", on: "ఆన్", off: "ఆఫ్", throttle: "థ్రాటిల్", forward: "ముందు", reverse: "వెనుక", fullAhead: "పూర్తి వేగం ముందు", halfAhead: "సగం వేగం ముందు", slowAhead: "నెమ్మదిగా ముందు", fullAstern: "పూర్తి వేగం వెనుక", halfAstern: "సగం వేగం వెనుక", slowAstern: "నెమ్మదిగా వెనుక", neutral: "న్యూట్రల్",
    autoTime: "ఆటో పగలు-రాత్రి", weather: "వాతావరణం", weatherAuto: "ఆటో", weatherManual: "మాన్యువల్", weatherClear: "ఎండ", weatherCloudy: "మేఘావృతం", weatherOvercast: "దట్టమైన మేఘాలు", weatherRain: "వర్షం", weatherDownpour: "కుండపోత", weatherStorm: "తుఫాను", weatherHurricane: "హరికేన్", waves: "అలలు", wind: "గాలి",
    help: "చూడటానికి సముద్రంపై స్వైప్ చేయండి · జూమ్‌కు పించ్ చేయండి · చుక్కాని, థ్రాటిల్ విడిగా వాడండి",
  },
  tr: {
    loadingTitle: "Tropik deniz hazırlanıyor", loading: "Yükleniyor", rendererNotice: "Görüntüleyici bildirimi", sceneInterrupted: "Sahne kesintiye uğradı", reload: "Simülatörü yeniden yükle",
    speed: "Hız", depth: "Derinlik", apparentWind: "Hissedilen rüzgâr", heading: "Pruva", controls: "Kontroller", sailingControls: "Seyir kontrolleri", worldControls: "Dünya kontrolleri", installApp: "Uygulamayı yükle", credits: "3D katkıları", expand: "Kontrol panelini aç", minimize: "Kontrol panelini küçült",
    timeOfDay: "Günün saati", day: "Gündüz", night: "Gece", start: "Çalıştır", stop: "Durdur", sound: "Ses", tapSound: "Ses için dokun", engineSound: "Motor sesi", camera: "Kamera", chase: "Takip", helm: "Dümen", orbit: "Yörünge", drone: "Drone",
    sailTrim: "Yelken ayarı", quality: "Kalite", low: "Düşük", medium: "Orta", high: "Yüksek", reset: "Sahneyi sıfırla", photoMode: "Sinematik mod", photoModeHint: "Sinematik moddan çık: herhangi bir yere dokun / Esc", shoreGuard: "Adadan kaçınılıyor", language: "Dil", rudder: "Dümen", port: "İskele", starboard: "Sancak", center: "Orta", centerRudder: "Dümeni ortala",
    engine: "Motor", on: "Açık", off: "Kapalı", throttle: "Gaz", forward: "İleri", reverse: "Geri", fullAhead: "Tam yol ileri", halfAhead: "Yarım yol ileri", slowAhead: "Yavaş ileri", fullAstern: "Tam yol geri", halfAstern: "Yarım yol geri", slowAstern: "Yavaş geri", neutral: "Boş",
    autoTime: "Otomatik gün saati", weather: "Hava durumu", weatherAuto: "Otomatik", weatherManual: "Elle", weatherClear: "Güneşli", weatherCloudy: "Bulutlu", weatherOvercast: "Kapalı", weatherRain: "Yağmur", weatherDownpour: "Sağanak", weatherStorm: "Fırtına", weatherHurricane: "Kasırga", waves: "Dalgalar", wind: "Rüzgâr",
    help: "Bakmak için denizde kaydır · yakınlaştırmak için sıkıştır · dümen ve gazı ayrı kullan",
  },
  ta: {
    loadingTitle: "வெப்பமண்டலக் கடல் தயாராகிறது", loading: "ஏற்றுகிறது", rendererNotice: "காட்சி அறிவிப்பு", sceneInterrupted: "காட்சி தடைப்பட்டது", reload: "சிமுலேட்டரை மீண்டும் ஏற்றவும்",
    speed: "வேகம்", depth: "ஆழம்", apparentWind: "தோற்றக் காற்று", heading: "திசை", controls: "கட்டுப்பாடுகள்", sailingControls: "படகு கட்டுப்பாடுகள்", worldControls: "உலகக் கட்டுப்பாடு", installApp: "செயலியை நிறுவு", credits: "3D நன்றிகள்", expand: "கட்டுப்பாட்டுப் பலகையைத் திற", minimize: "கட்டுப்பாட்டுப் பலகையைச் சுருக்கு",
    timeOfDay: "நாளின் நேரம்", day: "பகல்", night: "இரவு", start: "தொடங்கு", stop: "நிறுத்து", sound: "ஒலி", tapSound: "ஒலிக்கு தொடவும்", engineSound: "இயந்திர ஒலி", camera: "கேமரா", chase: "பின்தொடர்", helm: "சுக்கான்", orbit: "சுற்று", drone: "ட்ரோன்",
    sailTrim: "பாய் அமைப்பு", quality: "தரம்", low: "குறைவு", medium: "நடுத்தரம்", high: "உயர்", reset: "காட்சியை மீட்டமை", photoMode: "திரைப்பட முறை", photoModeHint: "திரைப்பட முறையிலிருந்து வெளியேற: எங்கும் தட்டவும் / Esc", shoreGuard: "தீவைத் தவிர்க்கிறது", language: "மொழி", rudder: "சுக்கான்", port: "இடது", starboard: "வலது", center: "நடு", centerRudder: "சுக்கானை நடுவாக்கு",
    engine: "இயந்திரம்", on: "இயக்கம்", off: "நிறுத்தம்", throttle: "வேகக் கட்டுப்பாடு", forward: "முன்", reverse: "பின்", fullAhead: "முழு வேகம் முன்", halfAhead: "பாதி வேகம் முன்", slowAhead: "மெதுவாக முன்", fullAstern: "முழு வேகம் பின்", halfAstern: "பாதி வேகம் பின்", slowAstern: "மெதுவாக பின்", neutral: "நடுநிலை",
    autoTime: "தானியங்கி பகல்-இரவு", weather: "வானிலை", weatherAuto: "தானாக", weatherManual: "கைமுறை", weatherClear: "வெயில்", weatherCloudy: "மேகமூட்டம்", weatherOvercast: "அடர் மேகம்", weatherRain: "மழை", weatherDownpour: "கனமழை", weatherStorm: "புயல்", weatherHurricane: "சூறாவளி", waves: "அலைகள்", wind: "காற்று",
    help: "பார்க்க கடலில் ஸ்வைப் செய் · பெரிதாக்க கிள்ளு · சுக்கான் மற்றும் வேகத்தை தனித்தனியாக பயன்படுத்து",
  },
  vi: {
    loadingTitle: "Đang chuẩn bị biển nhiệt đới", loading: "Đang tải", rendererNotice: "Thông báo hiển thị", sceneInterrupted: "Cảnh bị gián đoạn", reload: "Tải lại trình mô phỏng",
    speed: "Tốc độ", depth: "Độ sâu", apparentWind: "Gió biểu kiến", heading: "Hướng", controls: "Điều khiển", sailingControls: "Điều khiển thuyền", worldControls: "Điều khiển thế giới", installApp: "Cài đặt ứng dụng", credits: "Ghi công 3D", expand: "Mở bảng điều khiển", minimize: "Thu nhỏ bảng điều khiển",
    timeOfDay: "Thời gian trong ngày", day: "Ngày", night: "Đêm", start: "Khởi động", stop: "Dừng", sound: "Âm thanh", tapSound: "Chạm để bật âm", engineSound: "Âm động cơ", camera: "Máy quay", chase: "Bám theo", helm: "Buồng lái", orbit: "Quỹ đạo", drone: "Drone",
    sailTrim: "Chỉnh buồm", quality: "Chất lượng", low: "Thấp", medium: "Vừa", high: "Cao", reset: "Đặt lại cảnh", photoMode: "Chế độ điện ảnh", photoModeHint: "Thoát chế độ điện ảnh: chạm vào màn hình / Esc", shoreGuard: "Đang tránh đảo", language: "Ngôn ngữ", rudder: "Bánh lái", port: "Mạn trái", starboard: "Mạn phải", center: "Giữa", centerRudder: "Đưa lái về giữa",
    engine: "Động cơ", on: "Bật", off: "Tắt", throttle: "Ga", forward: "Tiến", reverse: "Lùi", fullAhead: "Hết tốc tiến", halfAhead: "Nửa tốc tiến", slowAhead: "Chậm tiến", fullAstern: "Hết tốc lùi", halfAstern: "Nửa tốc lùi", slowAstern: "Chậm lùi", neutral: "Số không",
    autoTime: "Tự động đổi giờ", weather: "Thời tiết", weatherAuto: "Tự động", weatherManual: "Thủ công", weatherClear: "Nắng", weatherCloudy: "Có mây", weatherOvercast: "U ám", weatherRain: "Mưa", weatherDownpour: "Mưa lớn", weatherStorm: "Bão", weatherHurricane: "Siêu bão", waves: "Sóng", wind: "Gió",
    help: "Vuốt trên biển để nhìn · chụm để thu phóng · dùng bánh lái và ga độc lập",
  },
  ko: {
    loadingTitle: "열대 바다 준비 중", loading: "불러오는 중", rendererNotice: "렌더러 알림", sceneInterrupted: "장면이 중단되었습니다", reload: "시뮬레이터 다시 불러오기",
    speed: "속도", depth: "수심", apparentWind: "겉보기 바람", heading: "침로", controls: "조작", sailingControls: "항해 조작", worldControls: "월드 조작", installApp: "앱 설치", credits: "3D 크레딧", expand: "제어판 열기", minimize: "제어판 최소화",
    timeOfDay: "시간대", day: "낮", night: "밤", start: "시동", stop: "정지", sound: "소리", tapSound: "탭하여 소리 켜기", engineSound: "엔진 소리", camera: "카메라", chase: "추적", helm: "조타석", orbit: "궤도", drone: "드론",
    sailTrim: "돛 조정", quality: "품질", low: "낮음", medium: "중간", high: "높음", reset: "장면 초기화", photoMode: "시네마틱 모드", photoModeHint: "시네마틱 모드 종료: 화면 탭 / Esc", shoreGuard: "섬 회피 중", language: "언어", rudder: "방향타", port: "좌현", starboard: "우현", center: "중앙", centerRudder: "방향타 중앙",
    engine: "엔진", on: "켜짐", off: "꺼짐", throttle: "스로틀", forward: "전진", reverse: "후진", fullAhead: "전속 전진", halfAhead: "반속 전진", slowAhead: "저속 전진", fullAstern: "전속 후진", halfAstern: "반속 후진", slowAstern: "저속 후진", neutral: "중립",
    autoTime: "시간대 자동 변화", weather: "날씨", weatherAuto: "자동", weatherManual: "수동", weatherClear: "화창함", weatherCloudy: "구름", weatherOvercast: "흐림", weatherRain: "비", weatherDownpour: "폭우", weatherStorm: "폭풍", weatherHurricane: "허리케인", waves: "파도", wind: "바람",
    help: "바다를 스와이프해 둘러보기 · 핀치로 확대 · 방향타와 스로틀을 따로 조작",
  },
  it: {
    loadingTitle: "Preparazione del mare tropicale", loading: "Caricamento", rendererNotice: "Avviso del renderer", sceneInterrupted: "Scena interrotta", reload: "Ricarica simulatore",
    speed: "Velocità", depth: "Profondità", apparentWind: "Vento apparente", heading: "Rotta", controls: "Comandi", sailingControls: "Comandi di navigazione", worldControls: "Controllo del mondo", installApp: "Installa app", credits: "Crediti 3D", expand: "Apri pannello comandi", minimize: "Riduci pannello comandi",
    timeOfDay: "Ora del giorno", day: "Giorno", night: "Notte", start: "Avvia", stop: "Arresta", sound: "Audio", tapSound: "Tocca per l'audio", engineSound: "Audio motore", camera: "Camera", chase: "Inseguimento", helm: "Timone", orbit: "Orbita", drone: "Drone",
    sailTrim: "Regolazione vela", quality: "Qualità", low: "Bassa", medium: "Media", high: "Alta", reset: "Reimposta scena", photoMode: "Modalità cinematografica", photoModeHint: "Esci dalla modalità cinematografica: tocca lo schermo / Esc", shoreGuard: "Evito l’isola", language: "Lingua", rudder: "Timone", port: "Babordo", starboard: "Tribordo", center: "Centro", centerRudder: "Centra timone",
    engine: "Motore", on: "Acceso", off: "Spento", throttle: "Acceleratore", forward: "Avanti", reverse: "Indietro", fullAhead: "Tutta avanti", halfAhead: "Mezza avanti", slowAhead: "Lenta avanti", fullAstern: "Tutta indietro", halfAstern: "Mezza indietro", slowAstern: "Lenta indietro", neutral: "Folle",
    autoTime: "Ora del giorno automatica", weather: "Meteo", weatherAuto: "Auto", weatherManual: "Manuale", weatherClear: "Soleggiato", weatherCloudy: "Nuvoloso", weatherOvercast: "Coperto", weatherRain: "Pioggia", weatherDownpour: "Acquazzone", weatherStorm: "Tempesta", weatherHurricane: "Uragano", waves: "Onde", wind: "Vento",
    help: "Scorri sul mare per guardare · pizzica per zoomare · usa timone e acceleratore separatamente",
  },
  fa: {
    loadingTitle: "در حال آماده‌سازی دریای گرمسیری", loading: "در حال بارگذاری", rendererNotice: "اعلان نمایش", sceneInterrupted: "صحنه متوقف شد", reload: "بارگذاری دوباره شبیه‌ساز",
    speed: "سرعت", depth: "عمق", apparentWind: "باد ظاهری", heading: "مسیر", controls: "کنترل‌ها", sailingControls: "کنترل‌های قایق", worldControls: "کنترل جهان", installApp: "نصب برنامه", credits: "اعتبارات 3D", expand: "باز کردن پنل کنترل", minimize: "کوچک کردن پنل کنترل",
    timeOfDay: "زمان روز", day: "روز", night: "شب", start: "روشن", stop: "توقف", sound: "صدا", tapSound: "برای صدا لمس کنید", engineSound: "صدای موتور", camera: "دوربین", chase: "تعقیب", helm: "سکان", orbit: "مدار", drone: "پهپاد",
    sailTrim: "تنظیم بادبان", quality: "کیفیت", low: "کم", medium: "متوسط", high: "زیاد", reset: "بازنشانی صحنه", photoMode: "حالت سینمایی", photoModeHint: "خروج از حالت سینمایی: هر جا ضربه بزنید / Esc", shoreGuard: "دور شدن از جزیره", language: "زبان", rudder: "سکان", port: "چپ", starboard: "راست", center: "مرکز", centerRudder: "سکان به مرکز",
    engine: "موتور", on: "روشن", off: "خاموش", throttle: "گاز", forward: "جلو", reverse: "عقب", fullAhead: "تمام‌سر جلو", halfAhead: "نیم‌سر جلو", slowAhead: "آهسته جلو", fullAstern: "تمام‌سر عقب", halfAstern: "نیم‌سر عقب", slowAstern: "آهسته عقب", neutral: "خلاص",
    autoTime: "زمان خودکار روز", weather: "آب‌وهوا", weatherAuto: "خودکار", weatherManual: "دستی", weatherClear: "آفتابی", weatherCloudy: "ابری", weatherOvercast: "کاملاً ابری", weatherRain: "باران", weatherDownpour: "رگبار", weatherStorm: "طوفان", weatherHurricane: "گردباد", waves: "موج", wind: "باد",
    help: "برای نگاه روی دریا بکشید · برای بزرگ‌نمایی دو انگشت · سکان و گاز را جدا کنترل کنید",
  },
  pl: {
    loadingTitle: "Przygotowywanie tropikalnego morza", loading: "Ładowanie", rendererNotice: "Komunikat renderera", sceneInterrupted: "Scena przerwana", reload: "Wczytaj symulator ponownie",
    speed: "Prędkość", depth: "Głębokość", apparentWind: "Wiatr pozorny", heading: "Kurs", controls: "Sterowanie", sailingControls: "Sterowanie jachtem", worldControls: "Sterowanie światem", installApp: "Zainstaluj aplikację", credits: "Autorzy 3D", expand: "Otwórz panel sterowania", minimize: "Zminimalizuj panel sterowania",
    timeOfDay: "Pora dnia", day: "Dzień", night: "Noc", start: "Uruchom", stop: "Zatrzymaj", sound: "Dźwięk", tapSound: "Dotknij, by włączyć dźwięk", engineSound: "Dźwięk silnika", camera: "Kamera", chase: "Pościg", helm: "Ster", orbit: "Orbita", drone: "Dron",
    sailTrim: "Trym żagla", quality: "Jakość", low: "Niska", medium: "Średnia", high: "Wysoka", reset: "Resetuj scenę", photoMode: "Tryb kinowy", photoModeHint: "Wyjdź z trybu kinowego: dotknij ekranu / Esc", shoreGuard: "Omijanie wyspy", language: "Język", rudder: "Ster", port: "Bakburta", starboard: "Sterburta", center: "Środek", centerRudder: "Wycentruj ster",
    engine: "Silnik", on: "Wł.", off: "Wył.", throttle: "Manetka", forward: "Naprzód", reverse: "Wstecz", fullAhead: "Cała naprzód", halfAhead: "Pół naprzód", slowAhead: "Wolno naprzód", fullAstern: "Cała wstecz", halfAstern: "Pół wstecz", slowAstern: "Wolno wstecz", neutral: "Luz",
    autoTime: "Automatyczna pora dnia", weather: "Pogoda", weatherAuto: "Auto", weatherManual: "Ręcznie", weatherClear: "Słonecznie", weatherCloudy: "Pochmurno", weatherOvercast: "Zachmurzenie", weatherRain: "Deszcz", weatherDownpour: "Ulewa", weatherStorm: "Burza", weatherHurricane: "Huragan", waves: "Fale", wind: "Wiatr",
    help: "Przesuń po morzu, by się rozejrzeć · uszczypnij, by przybliżyć · steruj sterem i manetką osobno",
  },
  uk: {
    loadingTitle: "Підготовка тропічного моря", loading: "Завантаження", rendererNotice: "Повідомлення рендера", sceneInterrupted: "Сцену перервано", reload: "Перезавантажити симулятор",
    speed: "Швидкість", depth: "Глибина", apparentWind: "Вимпельний вітер", heading: "Курс", controls: "Керування", sailingControls: "Керування яхтою", worldControls: "Керування світом", installApp: "Встановити застосунок", credits: "3D-моделі", expand: "Розгорнути панель", minimize: "Згорнути панель",
    timeOfDay: "Час доби", day: "День", night: "Ніч", start: "Запустити", stop: "Зупинити", sound: "Звук", tapSound: "Натисніть для звуку", engineSound: "Звук двигуна", camera: "Камера", chase: "Стеження", helm: "Штурвал", orbit: "Орбіта", drone: "Дрон",
    sailTrim: "Налаштування вітрила", quality: "Якість", low: "Низька", medium: "Середня", high: "Висока", reset: "Скинути сцену", photoMode: "Кінематографічний режим", photoModeHint: "Вихід із кінорежиму: торкніться екрана / Esc", shoreGuard: "Обхід острова", language: "Мова", rudder: "Кермо", port: "Лівий борт", starboard: "Правий борт", center: "Центр", centerRudder: "Вирівняти кермо",
    engine: "Двигун", on: "Увімк.", off: "Вимк.", throttle: "Газ", forward: "Уперед", reverse: "Назад", fullAhead: "Повний уперед", halfAhead: "Середній уперед", slowAhead: "Малий уперед", fullAstern: "Повний назад", halfAstern: "Середній назад", slowAstern: "Малий назад", neutral: "Нейтраль",
    autoTime: "Авто зміна часу доби", weather: "Погода", weatherAuto: "Авто", weatherManual: "Вручну", weatherClear: "Сонячно", weatherCloudy: "Хмарно", weatherOvercast: "Похмуро", weatherRain: "Дощ", weatherDownpour: "Злива", weatherStorm: "Шторм", weatherHurricane: "Ураган", waves: "Хвилі", wind: "Вітер",
    help: "Свайп по морю — огляд · щипок — масштаб · кермо й газ працюють незалежно",
  },
  nl: {
    loadingTitle: "De tropische zee voorbereiden", loading: "Laden", rendererNotice: "Rendererbericht", sceneInterrupted: "Scène onderbroken", reload: "Simulator herladen",
    speed: "Snelheid", depth: "Diepte", apparentWind: "Schijnbare wind", heading: "Koers", controls: "Bediening", sailingControls: "Zeilbediening", worldControls: "Wereldbediening", installApp: "App installeren", credits: "3D-credits", expand: "Bedieningspaneel openen", minimize: "Bedieningspaneel verkleinen",
    timeOfDay: "Tijdstip", day: "Dag", night: "Nacht", start: "Start", stop: "Stop", sound: "Geluid", tapSound: "Tik voor geluid", engineSound: "Motorgeluid", camera: "Camera", chase: "Volgen", helm: "Stuurstand", orbit: "Draaien", drone: "Drone",
    sailTrim: "Zeiltrim", quality: "Kwaliteit", low: "Laag", medium: "Middel", high: "Hoog", reset: "Scène resetten", photoMode: "Cinematografische modus", photoModeHint: "Cinematografische modus afsluiten: tik ergens / Esc", shoreGuard: "Wijkt uit voor het eiland", language: "Taal", rudder: "Roer", port: "Bakboord", starboard: "Stuurboord", center: "Midden", centerRudder: "Roer centreren",
    engine: "Motor", on: "Aan", off: "Uit", throttle: "Gashendel", forward: "Vooruit", reverse: "Achteruit", fullAhead: "Vol vooruit", halfAhead: "Half vooruit", slowAhead: "Langzaam vooruit", fullAstern: "Vol achteruit", halfAstern: "Half achteruit", slowAstern: "Langzaam achteruit", neutral: "Neutraal",
    autoTime: "Automatische dagtijd", weather: "Weer", weatherAuto: "Auto", weatherManual: "Handmatig", weatherClear: "Zonnig", weatherCloudy: "Bewolkt", weatherOvercast: "Zwaarbewolkt", weatherRain: "Regen", weatherDownpour: "Wolkbreuk", weatherStorm: "Storm", weatherHurricane: "Orkaan", waves: "Golven", wind: "Wind",
    help: "Veeg over zee om rond te kijken · knijp om te zoomen · bedien roer en gas apart",
  },
  th: {
    loadingTitle: "กำลังเตรียมทะเลเขตร้อน", loading: "กำลังโหลด", rendererNotice: "แจ้งเตือนการแสดงผล", sceneInterrupted: "ฉากหยุดทำงาน", reload: "โหลดโปรแกรมจำลองใหม่",
    speed: "ความเร็ว", depth: "ความลึก", apparentWind: "ลมปรากฏ", heading: "ทิศทาง", controls: "การควบคุม", sailingControls: "การควบคุมเรือ", worldControls: "การควบคุมโลก", installApp: "ติดตั้งแอป", credits: "เครดิต 3D", expand: "เปิดแผงควบคุม", minimize: "ย่อแผงควบคุม",
    timeOfDay: "ช่วงเวลา", day: "กลางวัน", night: "กลางคืน", start: "สตาร์ต", stop: "หยุด", sound: "เสียง", tapSound: "แตะเพื่อเปิดเสียง", engineSound: "เสียงเครื่องยนต์", camera: "กล้อง", chase: "ติดตาม", helm: "หางเสือ", orbit: "โคจร", drone: "โดรน",
    sailTrim: "ปรับใบเรือ", quality: "คุณภาพ", low: "ต่ำ", medium: "กลาง", high: "สูง", reset: "รีเซ็ตฉาก", photoMode: "โหมดภาพยนตร์", photoModeHint: "ออกจากโหมดภาพยนตร์: แตะที่ใดก็ได้ / Esc", shoreGuard: "กำลังหลบเกาะ", language: "ภาษา", rudder: "หางเสือ", port: "กราบซ้าย", starboard: "กราบขวา", center: "กลาง", centerRudder: "ตั้งหางเสือตรง",
    engine: "เครื่องยนต์", on: "เปิด", off: "ปิด", throttle: "คันเร่ง", forward: "เดินหน้า", reverse: "ถอยหลัง", fullAhead: "เต็มกำลังหน้า", halfAhead: "ครึ่งกำลังหน้า", slowAhead: "ช้าไปหน้า", fullAstern: "เต็มกำลังถอย", halfAstern: "ครึ่งกำลังถอย", slowAstern: "ช้าถอย", neutral: "เกียร์ว่าง",
    autoTime: "เปลี่ยนเวลาอัตโนมัติ", weather: "สภาพอากาศ", weatherAuto: "อัตโนมัติ", weatherManual: "กำหนดเอง", weatherClear: "แดดจ้า", weatherCloudy: "มีเมฆ", weatherOvercast: "ครึ้ม", weatherRain: "ฝน", weatherDownpour: "ฝนตกหนัก", weatherStorm: "พายุ", weatherHurricane: "เฮอริเคน", waves: "คลื่น", wind: "ลม",
    help: "ปัดบนทะเลเพื่อมอง · จีบเพื่อซูม · ใช้หางเสือและคันเร่งแยกกัน",
  },
  gu: {
    loadingTitle: "ઉષ્ણકટિબંધીય સમુદ્ર તૈયાર થઈ રહ્યો છે", loading: "લોડ થઈ રહ્યું છે", rendererNotice: "રેન્ડરર સૂચના", sceneInterrupted: "દૃશ્ય અટક્યું", reload: "સિમ્યુલેટર ફરી લોડ કરો",
    speed: "ઝડપ", depth: "ઊંડાઈ", apparentWind: "દેખીતો પવન", heading: "દિશા", controls: "નિયંત્રણો", sailingControls: "નૌકા નિયંત્રણો", worldControls: "વિશ્વ નિયંત્રણ", installApp: "એપ ઇન્સ્ટોલ કરો", credits: "3D શ્રેય", expand: "નિયંત્રણ પેનલ ખોલો", minimize: "નિયંત્રણ પેનલ નાની કરો",
    timeOfDay: "દિવસનો સમય", day: "દિવસ", night: "રાત", start: "શરૂ", stop: "બંધ", sound: "અવાજ", tapSound: "અવાજ માટે ટેપ કરો", engineSound: "એન્જિન અવાજ", camera: "કેમેરા", chase: "પીછો", helm: "સુકાન", orbit: "ભ્રમણ", drone: "ડ્રોન",
    sailTrim: "સઢ ગોઠવણી", quality: "ગુણવત્તા", low: "ઓછી", medium: "મધ્યમ", high: "ઉચ્ચ", reset: "દૃશ્ય રીસેટ", photoMode: "સિનેમેટિક મોડ", photoModeHint: "સિનેમેટિક મોડમાંથી બહાર: ક્યાંય પણ ટૅપ કરો / Esc", shoreGuard: "ટાપુથી બચી રહ્યું છે", language: "ભાષા", rudder: "સુકાન", port: "ડાબું", starboard: "જમણું", center: "મધ્ય", centerRudder: "સુકાન મધ્યમાં",
    engine: "એન્જિન", on: "ચાલુ", off: "બંધ", throttle: "થ્રોટલ", forward: "આગળ", reverse: "પાછળ", fullAhead: "પૂર્ણ આગળ", halfAhead: "અડધું આગળ", slowAhead: "ધીમે આગળ", fullAstern: "પૂર્ણ પાછળ", halfAstern: "અડધું પાછળ", slowAstern: "ધીમે પાછળ", neutral: "ન્યુટ્રલ",
    autoTime: "સ્વચાલિત દિવસ-રાત", weather: "હવામાન", weatherAuto: "સ્વચાલિત", weatherManual: "મેન્યુઅલ", weatherClear: "તડકો", weatherCloudy: "વાદળછાયું", weatherOvercast: "ઘેરાં વાદળ", weatherRain: "વરસાદ", weatherDownpour: "મુશળધાર", weatherStorm: "તોફાન", weatherHurricane: "ચક્રવાત", waves: "મોજાં", wind: "પવન",
    help: "જોવા માટે સમુદ્ર પર સ્વાઇપ કરો · ઝૂમ માટે પિંચ કરો · સુકાન અને થ્રોટલ અલગ વાપરો",
  },
  fil: {
    loadingTitle: "Inihahanda ang tropikal na dagat", loading: "Naglo-load", rendererNotice: "Abiso sa renderer", sceneInterrupted: "Napatigil ang eksena", reload: "I-reload ang simulator",
    speed: "Bilis", depth: "Lalim", apparentWind: "Tantyang hangin", heading: "Direksiyon", controls: "Mga kontrol", sailingControls: "Kontrol sa paglalayag", worldControls: "Kontrol ng mundo", installApp: "I-install ang app", credits: "3D credits", expand: "Buksan ang control panel", minimize: "Paliitin ang control panel",
    timeOfDay: "Oras ng araw", day: "Araw", night: "Gabi", start: "Paandarin", stop: "Patayin", sound: "Tunog", tapSound: "I-tap para sa tunog", engineSound: "Tunog ng makina", camera: "Camera", chase: "Sundan", helm: "Timon", orbit: "Ikot", drone: "Drone",
    sailTrim: "Ayos ng layag", quality: "Kalidad", low: "Mababa", medium: "Katamtaman", high: "Mataas", reset: "I-reset ang eksena", photoMode: "Cinematic mode", photoModeHint: "Lumabas sa cinematic mode: i-tap kahit saan / Esc", shoreGuard: "Umiiwas sa isla", language: "Wika", rudder: "Timon", port: "Kaliwa", starboard: "Kanan", center: "Gitna", centerRudder: "Ig gitna ang timon",
    engine: "Makina", on: "Bukas", off: "Patay", throttle: "Silinyador", forward: "Pasulong", reverse: "Paatras", fullAhead: "Todo pasulong", halfAhead: "Kalahating pasulong", slowAhead: "Dahan-dahang pasulong", fullAstern: "Todo paatras", halfAstern: "Kalahating paatras", slowAstern: "Dahan-dahang paatras", neutral: "Neutral",
    autoTime: "Awtomatikong oras ng araw", weather: "Panahon", weatherAuto: "Awto", weatherManual: "Mano-mano", weatherClear: "Maaraw", weatherCloudy: "Maulap", weatherOvercast: "Makulimlim", weatherRain: "Ulan", weatherDownpour: "Buhos ng ulan", weatherStorm: "Bagyo", weatherHurricane: "Superbagyo", waves: "Alon", wind: "Hangin",
    help: "Mag-swipe sa dagat para tumingin · mag-pinch para mag-zoom · gamitin nang hiwalay ang timon at silinyador",
  },
  ms: {
    loadingTitle: "Menyediakan laut tropika", loading: "Memuatkan", rendererNotice: "Notis paparan", sceneInterrupted: "Pemandangan terganggu", reload: "Muat semula simulator",
    speed: "Kelajuan", depth: "Kedalaman", apparentWind: "Angin ketara", heading: "Haluan", controls: "Kawalan", sailingControls: "Kawalan pelayaran", worldControls: "Kawalan dunia", installApp: "Pasang aplikasi", credits: "Kredit 3D", expand: "Buka panel kawalan", minimize: "Kecilkan panel kawalan",
    timeOfDay: "Waktu hari", day: "Siang", night: "Malam", start: "Hidupkan", stop: "Matikan", sound: "Bunyi", tapSound: "Ketik untuk bunyi", engineSound: "Bunyi enjin", camera: "Kamera", chase: "Ikut", helm: "Kemudi", orbit: "Orbit", drone: "Dron",
    sailTrim: "Trim layar", quality: "Kualiti", low: "Rendah", medium: "Sederhana", high: "Tinggi", reset: "Tetapkan semula adegan", photoMode: "Mod sinematik", photoModeHint: "Keluar mod sinematik: ketik di mana-mana / Esc", shoreGuard: "Mengelak pulau", language: "Bahasa", rudder: "Kemudi", port: "Kiri", starboard: "Kanan", center: "Tengah", centerRudder: "Tengahkan kemudi",
    engine: "Enjin", on: "Hidup", off: "Mati", throttle: "Pendikit", forward: "Hadapan", reverse: "Undur", fullAhead: "Penuh hadapan", halfAhead: "Separuh hadapan", slowAhead: "Perlahan hadapan", fullAstern: "Penuh undur", halfAstern: "Separuh undur", slowAstern: "Perlahan undur", neutral: "Neutral",
    autoTime: "Masa hari automatik", weather: "Cuaca", weatherAuto: "Auto", weatherManual: "Manual", weatherClear: "Cerah", weatherCloudy: "Berawan", weatherOvercast: "Mendung", weatherRain: "Hujan", weatherDownpour: "Hujan lebat", weatherStorm: "Ribut", weatherHurricane: "Taufan", waves: "Ombak", wind: "Angin",
    help: "Leret laut untuk melihat · cubit untuk zum · guna kemudi dan pendikit berasingan",
  },
  he: {
    loadingTitle: "מכין את הים הטרופי", loading: "טוען", rendererNotice: "הודעת תצוגה", sceneInterrupted: "הסצנה הופסקה", reload: "טעינה מחדש של הסימולטור",
    speed: "מהירות", depth: "עומק", apparentWind: "רוח נראית", heading: "כיוון", controls: "בקרות", sailingControls: "בקרות שיט", worldControls: "שליטה בעולם", installApp: "התקנת האפליקציה", credits: "קרדיטים 3D", expand: "פתיחת לוח הבקרה", minimize: "מזעור לוח הבקרה",
    timeOfDay: "שעת היום", day: "יום", night: "לילה", start: "הפעל", stop: "עצור", sound: "צליל", tapSound: "הקש להפעלת צליל", engineSound: "צליל מנוע", camera: "מצלמה", chase: "מעקב", helm: "הגה", orbit: "מסלול", drone: "רחפן",
    sailTrim: "כיוון מפרש", quality: "איכות", low: "נמוכה", medium: "בינונית", high: "גבוהה", reset: "איפוס הסצנה", photoMode: "מצב קולנועי", photoModeHint: "יציאה מהמצב הקולנועי: הקשה בכל מקום / Esc", shoreGuard: "מתרחק מהאי", language: "שפה", rudder: "הגה", port: "שמאל", starboard: "ימין", center: "מרכז", centerRudder: "מרכוז ההגה",
    engine: "מנוע", on: "פועל", off: "כבוי", throttle: "מצערת", forward: "קדימה", reverse: "אחורה", fullAhead: "מלא קדימה", halfAhead: "חצי קדימה", slowAhead: "לאט קדימה", fullAstern: "מלא אחורה", halfAstern: "חצי אחורה", slowAstern: "לאט אחורה", neutral: "ניוטרל",
    autoTime: "שינוי אוטומטי של שעות היממה", weather: "מזג אוויר", weatherAuto: "אוטו׳", weatherManual: "ידני", weatherClear: "שמשי", weatherCloudy: "מעונן חלקית", weatherOvercast: "מעונן", weatherRain: "גשם", weatherDownpour: "שיטפון גשם", weatherStorm: "סערה", weatherHurricane: "הוריקן", waves: "גלים", wind: "רוח",
    help: "החליקו על הים כדי להביט · צבטו לזום · השתמשו בהגה ובמצערת בנפרד",
  },
};

export const LANGUAGE_ALIASES: Record<string, LanguageCode> = {
  tl: "fil",
  iw: "he",
  in: "id",
};

const LANGUAGE_CODES = new Set<string>(LANGUAGE_OPTIONS.map(({ code }) => code));

// Version the preference so the old plain-English startup value cannot pin
// existing users to English forever. A value is written only after a manual
// selection; otherwise the browser language remains authoritative.
export const LANGUAGE_STORAGE_KEY = "sailing-simulator-language-v2";

export function isLanguageCode(value: string): value is LanguageCode {
  return LANGUAGE_CODES.has(value);
}

export function detectLanguage(languages: readonly string[]): LanguageCode {
  for (const candidate of languages) {
    const normalized = candidate.toLowerCase().replaceAll("_", "-");
    const base = normalized.split("-")[0];
    const code = LANGUAGE_ALIASES[normalized] ?? LANGUAGE_ALIASES[base] ?? base;
    if (isLanguageCode(code)) return code;
  }
  return "en";
}

export function resolveLanguagePreference(
  preferredLanguage: string | null | undefined,
  systemLanguages: readonly string[],
): LanguageCode {
  return preferredLanguage && isLanguageCode(preferredLanguage)
    ? preferredLanguage
    : detectLanguage(systemLanguages);
}

const MERGED_MESSAGES = new Map<LanguageCode, Messages>();

export function getMessages(language: LanguageCode): Messages {
  let messages = MERGED_MESSAGES.get(language);
  if (!messages) {
    messages = { ...TRANSLATIONS[language], ...PORT_TRANSLATIONS[language] };
    MERGED_MESSAGES.set(language, messages);
  }
  return messages;
}

export function isRtlLanguage(language: LanguageCode): boolean {
  return language === "ar" || language === "fa" || language === "he" || language === "ur";
}
