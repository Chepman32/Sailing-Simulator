import type { LanguageCode } from "../../app/components/i18n";

type ToolMessages = readonly [
  binoculars: string, flareGun: string, shovel: string, emptyHands: string,
  equip: string, stow: string, choose: string,
  look: string, launch: string, dig: string,
  aimSand: string, aimSky: string,
];

const messages: Record<LanguageCode, ToolMessages> = {
  en: [
    "Binoculars", "Flare gun", "Shovel", "Empty hands",
    "Release U to equip", "Release U to stow", "Hold U to choose a tool",
    "LMB   Look through / lower", "LMB   Red   ·   RMB   Green", "LMB   Dig",
    "Aim at sand within reach", "Aim up at open sky",
  ],
  zh: [
    "双筒望远镜", "信号枪", "铲子", "空手",
    "松开 U 装备", "松开 U 收起", "按住 U 选择工具",
    "鼠标左键   观察 / 放下", "鼠标左键   红色   ·   鼠标右键   绿色", "鼠标左键   挖沙",
    "对准近处的沙地", "朝上瞄准开阔的天空",
  ],
  hi: [
    "दूरबीन", "फ़्लेयर गन", "फावड़ा", "खाली हाथ",
    "हाथ में लेने के लिए U छोड़ें", "रखने के लिए U छोड़ें", "उपकरण चुनने के लिए U दबाए रखें",
    "बायाँ क्लिक   देखें / नीचे करें", "बायाँ क्लिक   लाल   ·   दायाँ क्लिक   हरा", "बायाँ क्लिक   खोदें",
    "पास की रेत पर निशाना लगाएँ", "खुले आसमान की ओर निशाना लगाएँ",
  ],
  es: [
    "Prismáticos", "Pistola de bengalas", "Pala", "Manos libres",
    "Suelta U para equipar", "Suelta U para guardar", "Mantén U para elegir una herramienta",
    "Clic izq.   Mirar / bajar", "Clic izq.   Roja   ·   Clic der.   Verde", "Clic izq.   Cavar",
    "Apunta a la arena que tengas al alcance", "Apunta al cielo sin obstáculos",
  ],
  fr: [
    "Jumelles", "Pistolet de détresse", "Pelle", "Mains libres",
    "Relâchez U pour équiper", "Relâchez U pour ranger", "Maintenez U pour choisir un outil",
    "Clic gauche   Observer / baisser", "Clic gauche   Rouge   ·   Clic droit   Verte", "Clic gauche   Creuser",
    "Visez le sable à portée de pelle", "Visez le ciel dégagé",
  ],
  ar: [
    "منظار", "مسدس إشارة", "مجرفة", "يدان فارغتان",
    "أفلت U لتجهيز الأداة", "أفلت U لإبعاد الأداة", "اضغط مطولًا على U لاختيار أداة",
    "زر الفأرة الأيسر   انظر / اخفض المنظار", "الزر الأيسر   حمراء   ·   الزر الأيمن   خضراء", "زر الفأرة الأيسر   احفر",
    "وجّه المجرفة نحو رمل قريب", "صوّب لأعلى نحو السماء المكشوفة",
  ],
  bn: [
    "দূরবীন", "ফ্লেয়ার গান", "বেলচা", "খালি হাত",
    "হাতে নিতে U ছাড়ুন", "রেখে দিতে U ছাড়ুন", "সরঞ্জাম বাছতে U চেপে রাখুন",
    "বাম ক্লিক   দেখুন / নামান", "বাম ক্লিক   লাল   ·   ডান ক্লিক   সবুজ", "বাম ক্লিক   খুঁড়ুন",
    "কাছের বালিতে তাক করুন", "খোলা আকাশের দিকে তাক করুন",
  ],
  pt: [
    "Binóculos", "Pistola sinalizadora", "Pá", "Mãos livres",
    "Solte U para equipar", "Solte U para guardar", "Segure U para escolher uma ferramenta",
    "Botão esq.   Olhar / baixar", "Botão esq.   Vermelho   ·   Botão dir.   Verde", "Botão esq.   Cavar",
    "Mire na areia ao seu alcance", "Mire para cima, com o céu livre",
  ],
  ru: [
    "Бинокль", "Ракетница", "Лопата", "Свободные руки",
    "Отпустите U, чтобы взять", "Отпустите U, чтобы убрать", "Удерживайте U для выбора предмета",
    "ЛКМ   Смотреть / опустить", "ЛКМ   Красная   ·   ПКМ   Зелёная", "ЛКМ   Копать",
    "Наведите на песок рядом с собой", "Направьте в открытое небо",
  ],
  ur: [
    "دوربین", "فلیئر گن", "بیلچہ", "خالی ہاتھ",
    "ہاتھ میں لینے کے لیے U چھوڑیں", "رکھنے کے لیے U چھوڑیں", "اوزار چننے کے لیے U دبائے رکھیں",
    "بایاں کلک   دیکھیں / نیچے کریں", "بایاں کلک   سرخ   ·   دایاں کلک   سبز", "بایاں کلک   کھودیں",
    "قریب کی ریت پر نشانہ لگائیں", "کھلے آسمان کی طرف نشانہ لگائیں",
  ],
  id: [
    "Teropong", "Pistol suar", "Sekop", "Tangan kosong",
    "Lepas U untuk memegang", "Lepas U untuk menyimpan", "Tahan U untuk memilih alat",
    "Klik kiri   Lihat / turunkan", "Klik kiri   Merah   ·   Klik kanan   Hijau", "Klik kiri   Gali",
    "Arahkan ke pasir dalam jangkauan", "Bidik ke atas, ke langit terbuka",
  ],
  de: [
    "Fernglas", "Signalpistole", "Schaufel", "Freie Hände",
    "U zum Ausrüsten loslassen", "U zum Verstauen loslassen", "U zur Werkzeugwahl halten",
    "LMT   Durchsehen / senken", "LMT   Rot   ·   RMT   Grün", "LMT   Graben",
    "Auf Sand in Reichweite zielen", "Nach oben in den freien Himmel zielen",
  ],
  ja: [
    "双眼鏡", "信号銃", "シャベル", "素手",
    "U を離して装備", "U を離して収納", "U 長押しで道具を選択",
    "左クリック   覗く / 下ろす", "左クリック   赤   ·   右クリック   緑", "左クリック   掘る",
    "手の届く範囲の砂に向けてください", "障害物のない空に向けてください",
  ],
  sw: [
    "Darubini", "Bastola ya ishara", "Koleo", "Mikono mitupu",
    "Achia U ili ushike", "Achia U ili uhifadhi", "Shikilia U ili kuchagua kifaa",
    "Bofya kushoto   Tazama / shusha", "Kushoto   Nyekundu   ·   Kulia   Kijani", "Bofya kushoto   Chimba",
    "Lenga mchanga ulio karibu", "Lenga juu angani bila kizuizi",
  ],
  mr: [
    "दुर्बीण", "फ्लेअर गन", "फावडे", "मोकळे हात",
    "हातात घेण्यासाठी U सोडा", "ठेवण्यासाठी U सोडा", "साधन निवडण्यासाठी U दाबून ठेवा",
    "डावे क्लिक   पहा / खाली करा", "डावे क्लिक   लाल   ·   उजवे क्लिक   हिरवा", "डावे क्लिक   खणा",
    "जवळच्या वाळूवर नेम धरा", "वर मोकळ्या आकाशाकडे नेम धरा",
  ],
  te: [
    "దుర్భిణి", "ఫ్లేర్ గన్", "పార", "ఖాళీ చేతులు",
    "చేతిలోకి తీసుకోవడానికి U వదలండి", "దాచడానికి U వదలండి", "పరికరాన్ని ఎంచుకోవడానికి U నొక్కి పట్టుకోండి",
    "ఎడమ క్లిక్   చూడండి / దించండి", "ఎడమ క్లిక్   ఎరుపు   ·   కుడి క్లిక్   ఆకుపచ్చ", "ఎడమ క్లిక్   తవ్వండి",
    "అందుబాటులోని ఇసుక వైపు గురిపెట్టండి", "పైకి, ఆకాశం వైపు అడ్డంకులు లేని చోట గురిపెట్టండి",
  ],
  tr: [
    "Dürbün", "İşaret tabancası", "Kürek", "Boş eller",
    "Kuşanmak için U’yu bırak", "Kaldırmak için U’yu bırak", "Ekipman seçmek için U’yu basılı tut",
    "Sol tık   Bak / indir", "Sol tık   Kırmızı   ·   Sağ tık   Yeşil", "Sol tık   Kaz",
    "Erişebildiğin kuma nişan al", "Açık gökyüzüne nişan al",
  ],
  ta: [
    "இருகண் தொலைநோக்கி", "சமிக்ஞைத் துப்பாக்கி", "மண்வெட்டி", "வெறும் கைகள்",
    "எடுக்க U விசையை விடுங்கள்", "வைக்க U விசையை விடுங்கள்", "கருவியைத் தேர்வுசெய்ய U விசையை அழுத்திப் பிடிக்கவும்",
    "இடது கிளிக்   பார்க்க / இறக்க", "இடது கிளிக்   சிவப்பு   ·   வலது கிளிக்   பச்சை", "இடது கிளிக்   தோண்ட",
    "எட்டும் தூரத்தில் உள்ள மணலைக் குறிவைக்கவும்", "தடையில்லாத வானத்தை நோக்கிக் குறிவைக்கவும்",
  ],
  vi: [
    "Ống nhòm", "Súng bắn pháo hiệu", "Xẻng", "Tay không",
    "Thả U để trang bị", "Thả U để cất", "Giữ U để chọn dụng cụ",
    "Chuột trái   Nhìn / hạ xuống", "Chuột trái   Đỏ   ·   Chuột phải   Xanh lá", "Chuột trái   Đào",
    "Nhắm vào cát trong tầm với", "Nhắm lên khoảng trời trống",
  ],
  ko: [
    "쌍안경", "신호탄 발사기", "삽", "맨손",
    "U를 놓아 장착", "U를 놓아 장비 해제", "U를 길게 눌러 도구 선택",
    "좌클릭   보기 / 내리기", "좌클릭   빨강   ·   우클릭   초록", "좌클릭   파기",
    "손이 닿는 곳의 모래를 조준하세요", "장애물이 없는 하늘을 향해 조준하세요",
  ],
  it: [
    "Binocolo", "Pistola lanciarazzi", "Pala", "Mani libere",
    "Rilascia U per equipaggiare", "Rilascia U per riporre", "Tieni premuto U per scegliere uno strumento",
    "Clic sinistro   Guarda / abbassa", "Clic sinistro   Rosso   ·   Clic destro   Verde", "Clic sinistro   Scava",
    "Mira alla sabbia a portata di mano", "Mira in alto verso il cielo aperto",
  ],
  fa: [
    "دوربین دوچشمی", "تپانچهٔ منور", "بیل", "دست خالی",
    "برای برداشتن، U را رها کنید", "برای کنار گذاشتن، U را رها کنید", "برای انتخاب ابزار، U را نگه دارید",
    "کلیک چپ   نگاه کردن / پایین آوردن", "کلیک چپ   قرمز   ·   کلیک راست   سبز", "کلیک چپ   کندن",
    "ماسه‌های نزدیک را نشانه بگیرید", "رو به بالا، آسمان باز را نشانه بگیرید",
  ],
  pl: [
    "Lornetka", "Rakietnica", "Łopata", "Wolne ręce",
    "Puść U, aby wziąć do ręki", "Puść U, aby schować", "Przytrzymaj U, aby wybrać narzędzie",
    "LPM   Spójrz / opuść", "LPM   Czerwona   ·   PPM   Zielona", "LPM   Kop",
    "Wyceluj w piasek w zasięgu ręki", "Wyceluj w górę, w otwarte niebo",
  ],
  uk: [
    "Бінокль", "Ракетниця", "Лопата", "Вільні руки",
    "Відпустіть U, щоб узяти", "Відпустіть U, щоб сховати", "Утримуйте U для вибору предмета",
    "ЛКМ   Дивитися / опустити", "ЛКМ   Червона   ·   ПКМ   Зелена", "ЛКМ   Копати",
    "Наведіть на пісок поруч із собою", "Спрямуйте у відкрите небо",
  ],
  nl: [
    "Verrekijker", "Seinpistool", "Schep", "Lege handen",
    "Laat U los om te pakken", "Laat U los om op te bergen", "Houd U ingedrukt om gereedschap te kiezen",
    "Linkermuisknop   Kijken / laten zakken", "Linkermuisknop   Rood   ·   Rechtermuisknop   Groen", "Linkermuisknop   Graven",
    "Richt op zand binnen handbereik", "Richt omhoog naar de open lucht",
  ],
  th: [
    "กล้องสองตา", "ปืนยิงพลุสัญญาณ", "พลั่ว", "มือเปล่า",
    "ปล่อย U เพื่อหยิบ", "ปล่อย U เพื่อเก็บ", "กด U ค้างไว้เพื่อเลือกอุปกรณ์",
    "คลิกซ้าย   ส่อง / ลดกล้อง", "คลิกซ้าย   แดง   ·   คลิกขวา   เขียว", "คลิกซ้าย   ขุด",
    "เล็งไปที่ทรายในระยะเอื้อมถึง", "เล็งขึ้นไปบนท้องฟ้าที่ไม่มีสิ่งกีดขวาง",
  ],
  gu: [
    "દૂરબીન", "ફ્લેર ગન", "પાવડો", "ખાલી હાથ",
    "હાથમાં લેવા U છોડો", "મૂકવા માટે U છોડો", "સાધન પસંદ કરવા U દબાવી રાખો",
    "ડાબી ક્લિક   જુઓ / નીચે કરો", "ડાબી ક્લિક   લાલ   ·   જમણી ક્લિક   લીલો", "ડાબી ક્લિક   ખોદો",
    "પહોંચી શકાય એટલી નજીકની રેતી પર નિશાન તાકો", "ખુલ્લા આકાશ તરફ નિશાન તાકો",
  ],
  fil: [
    "Binokulo", "Pistolang pansenyas", "Pala", "Walang hawak",
    "Bitawan ang U para hawakan", "Bitawan ang U para itago", "Pindutin nang matagal ang U para pumili ng gamit",
    "Kaliwang click   Sumilip / ibaba", "Kaliwang click   Pula   ·   Kanang click   Berde", "Kaliwang click   Maghukay",
    "Itutok sa buhanging abot-kamay", "Itutok pataas sa langit na walang harang",
  ],
  ms: [
    "Teropong", "Pistol suar", "Penyodok", "Tangan kosong",
    "Lepaskan U untuk memegang", "Lepaskan U untuk menyimpan", "Tahan U untuk memilih alat",
    "Klik kiri   Lihat / turunkan", "Klik kiri   Merah   ·   Klik kanan   Hijau", "Klik kiri   Gali",
    "Halakan ke pasir dalam jangkauan", "Halakan ke langit tanpa halangan",
  ],
  he: [
    "משקפת", "אקדח זיקוקים", "את חפירה", "ידיים פנויות",
    "שחררו את U כדי להצטייד", "שחררו את U כדי לאחסן", "החזיקו את U כדי לבחור כלי",
    "לחיצה שמאלית   להביט / להוריד", "לחיצה שמאלית   אדום   ·   לחיצה ימנית   ירוק", "לחיצה שמאלית   לחפור",
    "כוונו לחול בהישג יד", "כוונו מעלה אל השמיים הפתוחים",
  ],
};

export function toolTranslations(code: LanguageCode): Record<string, string> {
  return Object.fromEntries(messages.en.map((source, i) => [source, messages[code][i]]));
}
