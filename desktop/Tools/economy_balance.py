"""Generate the desktop economy study. No Unreal runtime or extra packages required."""
from __future__ import annotations

import argparse
import math
import random
import re
from collections import Counter
from dataclasses import dataclass
from pathlib import Path
from statistics import mean, median

from seabed_relief import tile_pose

DESKTOP = Path(__file__).resolve().parents[1]
SRC = DESKTOP / "Source/SailingSimulatorDesktop"
OUTPUT = DESKTOP.parent / "docs/desktop/economy-balance.md"
RUNS = 51


def source(name):
    return (SRC / name).read_text(encoding="utf-8")


def match(pattern, text):
    hit = re.search(pattern, text)
    if not hit:
        raise ValueError(f"Check Unreal source format for {pattern}")
    return hit[1]


def array(name, text):
    return tuple(map(int, match(rf"\b{name}\s*\[\]\s*=\s*\{{([\d,\s]+)\}}", text).strip(", ").split(",")))


def number(name, text):
    return int(match(rf"\b{name}\s*=\s*(\d+)\b", text))


# Parse the narrow set of literal tables used by the game. A missing constant
# must stop the study rather than silently reverting to an old balance.
PORT = source("SailingPortBalance.h")
RULES = PORT + source("SailingCargo.h") + source("SailingCollection.h")
START = number("StartingCoins", (DESKTOP / "Config/DefaultGame.ini").read_text())
FARE = number("TravelFare", RULES)
PERIOD = number("PayoutSeconds", RULES)
BOOST = number("SetBonusPercent", RULES)
PAIR = number("SurveyPairCredit", RULES)
BATCH = {h: number(h + "Batch", RULES) for h in ("Coast", "Reef", "Deep")}
DISCOVERY = {i: (h, int(v)) for i, h, v in re.findall(
    r"\{(\w+),\s*(Coast|Reef|Deep),\s*(\d+)\}", source("SailingCollection.cpp"))}
SETS = dict(zip(BATCH, [(int(n), int(v)) for n, v in re.findall(
    r'\{TEXT\("[^"]+"\),\s*(\d+),\s*(\d+),', source("SailingCollection.cpp"))], strict=True))
ORDERS = {i: (int(n), int(v)) for i, n, v in re.findall(
    r"EItem::(\w+),\s*(\d+),\s*(\d+)\}", source("SailingPhone.cpp"))}


def read_items():
    cargo = source("SailingCargo.cpp")
    names = match(r"enum class EItem[^\{]+\{([^}]+)\}", RULES).replace(" ", "").replace("\n", "").split(",")
    rows = re.findall(r'\{TEXT\("([^"]+)"\),.*?,\s*(Common|Uncommon|Rare|VeryRare),\s*(\w+),\s*(\d+),\s*(\d+)\}', cargo)
    russian = dict(re.findall(r'"([^"]+)": "([^"]+)"', (DESKTOP / "Tools/inventoryRussian.ts").read_text()))
    weights = dict(zip(("Common", "Uncommon", "Rare", "VeryRare"), array("Weights", cargo), strict=True))
    buy, sell, labels = {}, {}, {}
    pool = {"Beach": [], "Reef": []}
    for item, (label, rarity, habitat, price, value) in zip(names[:-1], rows, strict=True):
        buy[item], sell[item] = int(price), int(value)
        if habitat != "Gear":
            labels[item] = russian[label]
        if habitat in pool:
            pool[habitat].extend([item] * weights[rarity])
    return buy, sell, pool, labels


BUY, SELL, POOL, LABELS = read_items()
REWARD = array("DeliveryRewards", PORT)
PAR = array("DeliveryParSeconds", PORT)
CACHE = array("CacheRewards", PORT)
SURVEY = array("ExpeditionRewards", PORT)
FIRST = number("FirstDeliveryBonus", PORT)
GALLERY = number("GalleryReward", PORT)
RACE = number("RaceFirst", PORT)
LOCAL = source("SailingLocalMissions.h")
TRIALS = {k: number(k + "Reward", LOCAL) for k in ("Photo", "Helm", "Dive")}
DISTANCE = number("TrialMeters", LOCAL)
DEPTH = number("TrialDepthM", LOCAL)
CHAPTER_DISCOUNT = number("ChapterDiscount", PORT)
PROJECT_DISCOUNT = number("ProjectDiscount", PORT)
RESORT_DISCOUNT = number("ResortDiscount", PORT)


def routes():
    # Project FCay::Pier() for the starting harbour into world metres.
    layout = source("MegaIslandLayout.inl")
    origin = match(r"OriginM\(([^)]+)\)", layout)
    ox, oy = map(float, origin.split(","))
    row = match(r'TEXT\("Skipper Cay"\),([^\n]+)E::Port', source("SailingArchipelago.cpp"))
    x, y, _, ry, _, phase = map(float, re.findall(r"-?[\d.]+", row))
    a = -math.pi / 2
    scale = (1 + .16 * math.sin(3*a + phase) + .095 * math.cos(2*a - phase)
             + .065 * math.sin(5*a + 2*phase) + .032 * math.cos(9*a - phase))
    pier = (ox + x, oy + y - ry * scale - 24)
    posts = match(r"Outposts\[\]\s*=\s*\{([^;]+)", layout)
    return [(name, math.dist(pier, (float(x), float(y)))) for name, x, y in re.findall(
        r'TEXT\("([^"]+)"\),\s*\{([\d.-]+),\s*([\d.-]+)\}', posts)]


ROUTES = routes()


@dataclass(frozen=True)
class Goal:
    label: str
    price: int
    influence: int = 0
    income: int = 0
    requires: tuple[str, ...] = ()
    route: int | None = None


def catalog():
    goals = {}
    for key, name in (("Tank", "Увеличенный баллон"), ("Phone", "Полевой телефон"), ("Sonar", "Сонар"),
                      ("Car", "Спорткар"), ("Buggy", "Багги"), ("Offroad", "Внедорожник"),
                      ("Launch", "Портовый катер"), ("Captain", "Капитан"), ("Traversal", "Крюк и глайдер"),
                      ("Drone", "Дрон"), ("Sub", "Батискаф"), ("Resort", "Курорт"),
                      ("Penthouse", "Пентхаус")):
        gate = number(key + "Influence", PORT) if key in ("Drone", "Sub", "Resort", "Penthouse") else 0
        price = number(key + "Price", PORT)
        goals[key] = Goal(name, price, gate, number("ResortIncome", PORT) if key == "Resort" else 0)
        if key in ("Car", "Buggy", "Offroad", "Launch"):
            goals[key + "Kit"] = Goal(name + " · мотор", price // 5, requires=(key,))
    for key, names in (("Project", ["Проект I", "Проект II", "Проект III"]),
                       ("Stake", ["Доля 25%", "Доля до 50%", "Доля до 75%", "Доля до 100%"]),
                       ("Crew", ["Экипаж 2", "Экипаж 3", "Экипаж 4"]),
                       ("Ship", ["Экспедиционное судно", "Мегаяхта"])):
        for i, (name, price) in enumerate(zip(names, array(key + "Prices", PORT), strict=True)):
            gate = number("StakeInfluence", PORT) if key == "Stake" else (
                0 if key == "Crew" else array(key + "Influence", PORT)[i])
            income = array(key + "Income", PORT)[i] if key in ("Project", "Stake") else 0
            prereq = {"Ship": ("Launch",), "Crew": ("Launch", "Captain")}.get(key, ())
            goals[key + str(i+1)] = Goal(name, price, gate, income, (key + str(i),) if i else prereq)
    for i, ((name, _), price, income) in enumerate(zip(
            ROUTES, array("LicencePrices", PORT), array("RouteIncome", PORT), strict=True)):
        goals["Line" + str(i+1)] = Goal("Линия " + name, price, 0, income, ("Launch", "Captain"), i)
    return goals


GOALS = catalog()
PLAN = """Tank Phone Sonar Car CarKit Launch Captain Line1 Traversal Drone LaunchKit
          Crew1 Line2 Project1 Buggy BuggyKit Sub Crew2 Line3 Stake1 Offroad OffroadKit
          Crew3 Line4 Project2 Stake2 Ship1 Stake3 Project3 Stake4 Resort Ship2 Penthouse""".split()
STYLES = ("Поиск", "Рейсы", "Смешанный", "Свободный")
COUNTERS = {"Captain": "Lounge", "Crew": "Lounge", "Traversal": "Gallery", "Drone": "Yard",
            "Sub": "Yard", "Ship": "Yard", "Project": "Tower", "Line": "Port"}


def prerequisites(key):
    return [step for item in GOALS[key].requires for step in prerequisites(item)] + [key]


def quote(key, chapters, owned):
    price = GOALS[key].price
    if key == "Ship2":
        price -= chapters * CHAPTER_DISCOUNT
    elif key == "Penthouse":
        price -= sum(k.startswith("Project") for k in owned) * PROJECT_DISCOUNT
        if "Resort" in owned:
            price -= RESORT_DISCOUNT
    assert price > 0
    return price


def sailing(i, speed):
    # The bonus clock starts when the boat leaves the port zone. The 120 s
    # allowance includes 60 s before departure and 60 s for arrival & unloading.
    time = 2 * ROUTES[i][1] * 1.16 / speed + 120
    x = min(1., max(0., (time - 60) / PAR[i] - 1))
    pay = math.floor(REWARD[i] * (1 + .2 * (1 - x*x*(3-2*x))) + .5)
    return time, pay


class Run:
    """One new save. Events settle on completion. Purchases never use future earnings."""

    def __init__(self, style, seed, plan):
        self.style = style
        self.novice = style == 3
        self.rng = random.Random(seed)
        self.pace = self.rng.uniform(.85, 1.20)
        self.speed = (7., 9.5, 8., 5.)[style] / self.pace
        self.place = "Port"
        self.plan = plan
        self.time = 0.
        self.cash, self.influence = START, 0
        self.purchased = {}
        self.paid = {}
        self.payments = set()
        self.final_leg = None
        self.ledger = Counter()
        self.timers = {}
        self.manual = set()
        self.deliveries = self.cache = self.chapter = self.reports = 0
        self.journal, self.batch = set(), set()
        self.types, self.reserved = Counter(), Counter()

    def post(self, source, value, at=None):
        self.cash += value
        self.ledger[source] += value
        if value > 0:
            self.payments.add(self.time if at is None else at)
        assert self.cash >= 0

    def advance(self, seconds):
        self.time += seconds
        for key, (due, value) in self.timers.items():
            while due <= self.time:
                self.post("Пассивные выплаты", value, due)
                due += PERIOD
            self.timers[key] = (due, value)

    def reports_due(self):
        if "Phone" in self.purchased:
            pairs = min(self.types["Coast"], self.types["Reef"] + self.types["Deep"])
            self.post("Отчёты телефона", (pairs - self.reports) * PAIR)
            self.reports = pairs

    def practice(self):
        # Local exercises are optional, paid once and completed near the start.
        # Include steering and getting back aboard, even when buying via phone.
        seconds = {
            "Photo": (50 if self.novice else 25) * self.pace,
            "Helm": (40 if self.novice else 20) * self.pace + DISTANCE / self.speed,
            "Dive": (90 if self.novice else 60) * self.pace,
        }
        for key, reward in TRIALS.items():
            self.advance(seconds[key])
            self.post("Практика", reward)
            self.shop()
            if len(self.purchased) == len(self.plan):
                return

    def shop(self):
        while len(self.purchased) < len(self.plan):
            key = self.plan[len(self.purchased)]
            item = GOALS[key]
            price = quote(key, self.chapter, self.purchased)
            counter = COUNTERS.get(key.rstrip("1234"))
            travel = counter and self.place != counter
            fare = FARE if travel and counter != "Port" else 0
            if self.cash < price + fare or self.influence < item.influence:
                break
            if item.route is not None and item.route not in self.manual:
                break
            assert all(k in self.purchased for k in item.requires)
            if travel:
                # The starting harbour is already discovered and free on return.
                self.post("Переходы к стойкам", -fare)
                self.advance((180 if self.novice else 90) * self.pace)
                self.place = counter
            self.post("Покупки", -price)
            self.paid[key] = price
            self.purchased[key] = self.time / 60
            if key == "Resort":
                self.final_leg = (self.time, self.cash, self.ledger["Пассивные выплаты"])
            if item.income:
                timer = key if item.route is not None else "Investments"
                due, value = self.timers.get(timer, (self.time + PERIOD, 0))
                self.timers[timer] = (due, value + item.income)
            if key == "Phone":
                self.reports_due()

    def outing(self):
        # Budget one paid crossing. If broke, cover the distance under sail.
        if self.cash >= FARE:
            self.post("Переходы", -FARE)
        else:
            self.advance(120 * self.pace)

    def find(self, item, seconds):
        self.place = "Field"
        self.advance(seconds * self.pace)
        habitat, credit = DISCOVERY[item]
        if item not in self.journal:
            self.journal.add(item)
            self.types[habitat] += 1
            self.post("Открытия и наборы", credit)
            target, reward = SETS[habitat]
            if self.types[habitat] == target:
                self.post("Открытия и наборы", reward)
                self.influence += 2
            self.reports_due()
        self.batch.add(item)
        if len(self.batch) == 3:
            value = max(BATCH[DISCOVERY[i][0]] for i in self.batch)
            completed = sum(self.types[h] >= target for h, (target, _) in SETS.items())
            self.post("Тройки", value * (100 + BOOST * completed) // 100)
            self.influence += 1
            self.batch.clear()
        if item in ORDERS and self.reserved[item] < ORDERS[item][0]:
            count, pay = ORDERS[item]
            self.reserved[item] += 1
            if self.reserved[item] == count:
                self.post("Заказы", pay)
                self.influence += 1
        else:
            self.post("Продажа артефактов" if habitat == "Deep" else "Продажа", SELL[item])
        self.shop()

    def delivery(self, index):
        duration, pay = sailing(index, self.speed)
        if self.place != "Port":
            self.advance((90 if self.novice else 45) * self.pace)
        self.advance(duration)
        self.place = "Port"
        first = index not in self.manual
        self.manual.add(index)
        self.deliveries += 1
        self.influence += 4 if first else 2
        self.post("Доставки", pay)
        if first:
            self.post("Первые рейсы", FIRST)
        self.shop()

    def explore(self, leg):
        beach = leg % 2 == 0
        if leg:
            self.outing()
        if self.novice:
            if leg % 4 == 2:  # an unsuccessful search before moving on
                self.advance(120 * self.pace)
            if not beach and self.cash >= BUY["FullFlask"]:
                self.post("Резерв воздуха", -BUY["FullFlask"])
                self.post("Резерв воздуха", SELL["EmptyFlask"])
        pool = POOL["Beach" if beach else "Reef"]
        picks, seconds = (11, 21) if beach else (8, 30)
        if self.novice:
            picks, seconds = (6, 48) if beach else (4, 60)
        for n in range(picks):
            if n in ((0, 4, 8) if beach else (0, 4)):
                item = "ShoreCrab" if beach else "SeabedCrab"
            else:
                item = self.rng.choice(pool)
            self.find(item, seconds)
            if len(self.purchased) == len(self.plan):
                return
        if self.novice:
            return
        if leg == 1:  # One cave, then two unique Moon Shell houses. No respawn.
            self.find("Pearl", 200)
            self.find("Token", 55)
        elif leg == 3:
            self.find("Token", 145)
            self.find("Pendant", 95)

    def extra(self):
        pace = self.pace * (1.5 if self.novice else 1)
        if len(self.manual) == len(ROUTES) and not self.ledger["Галерея"]:
            self.outing()
            self.advance(150 * pace)
            self.place = "Gallery"
            self.post("Галерея", GALLERY)
            self.influence += 6
        elif self.cache < len(CACHE) and "Sonar" in self.purchased:
            self.outing()
            self.advance(240 * pace)
            self.place = "Cache"
            self.post("Тайники", CACHE[self.cache])
            self.cache += 1
            self.influence += 3
        elif self.chapter < len(SURVEY) and ("Sub" if self.chapter % 2 else "Drone") in self.purchased:
            self.outing()
            self.advance((7, 10, 11, 13)[self.chapter] * 60 * pace)
            self.place = "Survey"
            self.post("Экспедиции", SURVEY[self.chapter])
            self.chapter += 1
            self.influence += 8
        self.shop()

    def simulate(self):
        self.advance((120 if self.novice else 60) * self.pace)
        if self.style in (2, 3):
            self.practice()
        leg = 0
        while len(self.purchased) < len(self.plan):
            assert self.time < 48 * 3600, "Inaccessible goal: " + self.plan[len(self.purchased)]
            needed = GOALS[self.plan[len(self.purchased)]].route
            if needed is not None and needed not in self.manual:
                self.delivery(needed)
            elif self.style == 1 or (self.style == 2 and self.deliveries < leg) or (self.novice and self.deliveries < leg // 4):
                self.delivery(self.deliveries % len(ROUTES))
            elif self.style == 2 and leg == 3 and not self.ledger["Гонка"]:
                self.outing()
                self.advance(210 * self.pace)
                self.place = "Garage"
                self.post("Гонка", RACE)
                self.shop()
            else:
                self.explore(leg)
                leg += 1
            if len(self.purchased) < len(self.plan):
                self.extra()
        assert self.cash == START + sum(self.ledger.values())
        assert self.ledger["Покупки"] == -sum(self.paid.values())
        if self.plan != PLAN:
            assert all(p == GOALS[k].price for k, p in self.paid.items())
        assert self.ledger["Открытия и наборы"] <= sum(v for _, v in DISCOVERY.values()) + sum(v for _, v in SETS.values())
        assert self.reports <= min(self.types["Coast"], self.types["Reef"] + self.types["Deep"])
        return self


def deposits():
    """Upper bound before USailingFinds::PlaceDeposit checks actual collision hits."""
    extent = number("Extent", source("SailingSeabed.h"))
    counts = Counter()
    mask = 0xffffffff
    for x in range(-extent, extent):
        for y in range(-extent, extent):
            kind = tile_pose(x, y)[0]
            counts[kind] += 1
            if kind == "Cave":
                counts.update(("Pearl", "Token"))
            elif kind == "Trench":
                # Sailing::Seabed::Deposit draws two jitter values, then the prize.
                a, b = x & mask, y & mask
                tile = (a ^ (b + 0x9e3779b9 + (a << 6) + (a >> 2)) ^ 0x693bd71b) & mask
                for slot, salt in enumerate((0xbf61243b, 0x863edadf)):
                    seed = tile ^ salt
                    for _ in range(3):
                        seed = (196314165 * seed + 907633515) & mask
                    roll = (seed >> 9) / 8388608.
                    if slot == 0:
                        counts["Token" if roll < .65 else "Pendant"] += 1
                    elif roll < .40:
                        counts["Pendant"] += 1
    return counts


def stats(runs):
    active, passive, unique = [], [], []
    for r in runs:
        t, cash, previous = r.final_leg
        last_cost = r.paid["Ship2"] + r.paid["Penthouse"]
        earned = r.cash - cash + last_cost - (r.ledger["Пассивные выплаты"] - previous)
        active.append(earned * 60 / (r.time - t))
        total = sum(v for v in r.ledger.values() if v > 0)
        repeat = sum(r.ledger[key] for key in ("Продажа", "Тройки", "Доставки", "Пассивные выплаты"))
        passive.append(100 * r.ledger["Пассивные выплаты"] / total)
        unique.append(100 * (total - repeat) / total)
    return median(active), median(passive), median(unique)


def checks(series, direct):
    assert set(PLAN) == set(GOALS) and len(PLAN) == len(GOALS)
    assert len(ORDERS) == 3 and len(DISCOVERY) == 16 and len(ROUTES) == 4
    assert all(SELL[k] < price for k, price in BUY.items() if price)
    assert SELL["FullFlask"] < BUY["EmptyFlask"]  # includes the free refill at the counter
    assert all(SELL[k] * n < reward for k, (n, reward) in ORDERS.items())
    assert all(g.price > START for g in GOALS.values())
    assert quote("Ship2", 1, []) == GOALS["Ship2"].price - CHAPTER_DISCOUNT
    assert quote("Penthouse", 0, ["Project1", "Resort"]) == GOALS["Penthouse"].price - PROJECT_DISCOUNT - RESORT_DISCOUNT
    assert all(price <= START for price in BUY.values())
    assert deposits()["Pearl"] == 4
    assert sum(g.income for g in GOALS.values()) * 60 / PERIOD <= 400
    for i, reward in enumerate(REWARD):
        assert reward == sailing(i, 1.)[1] < sailing(i, 11.)[1] <= reward * 1.2
    # Repeated samples preserve the batch. The third distinct type pays once.
    test = Run(0, 0, [])
    for k in ("Fibre", "Fibre", "Salt", "Kelp", "Kelp"):
        test.find(k, 0)
    assert test.ledger["Тройки"] == BATCH["Reef"] and test.batch == {"Kelp"}
    for runs in series:
        # A single cumulative spend column is meaningful only if every career
        # really qualifies for both maximum discounts at the point of sale.
        assert all(r.paid == {k: quote(k, len(SURVEY), PLAN) for k in PLAN} for r in runs)
        assert all(r.ledger["Практика"] == (sum(TRIALS.values()) if r.style in (2, 3) else 0) for r in runs)
        assert all(r.chapter == len(SURVEY) and r.cache == len(CACHE) for r in runs)
        assert all(len(r.manual) == len(ROUTES) and r.reports <= 8 for r in runs)
        assert all(sum(value for due, value in r.timers.values()) == sum(g.income for g in GOALS.values()) for r in runs)
        assert 6 * 60 < median(r.purchased["Penthouse"] for r in runs) < (18 if runs[0].novice else 14) * 60
        # A long career can still hide a grind at the end. Bound each of the
        # two discounted milestones separately, leaving time for a few outings.
        for start, finish in (("Resort", "Ship2"), ("Ship2", "Penthouse")):
            gap = median(r.purchased[finish] - r.purchased[start] for r in runs)
            assert 30 < gap < (120 if runs[0].novice else 90), (runs[0].style, finish, gap)
        active, share, _ = stats(runs)
        assert (225 if runs[0].novice else 450) < active < 1100 and 10 < share < 45
    for key, low, high in (("Tank", 1, 10), ("Launch", 6, 20), ("Ship1", 50, 180), ("Ship2", 180, 480)):
        assert all(low <= median(times) <= high for times in direct[key][:-1]), key
        assert low <= median(direct[key][-1]) <= 2 * high, key


def interval(minutes):
    times = sorted(minutes)
    tail = (len(times) - 1) // 10
    return f"{median(times):.0f} ({times[tail]:.0f}–{times[-tail-1]:.0f})"


def ingredients():
    # Use the first option of each ingredient (two shore crabs for a ration).
    entries = re.findall(r"\{EItem::(\w+),\s*\{(\{EItem::.*)\}\},", source("SailingCargo.cpp"))
    raw = {}
    for result, recipe in entries:
        parts = re.findall(r"\{EItem::(\w+)(?:,\s*(\d+))?", recipe)
        raw[result] = [part for key, n in parts for part in raw.get(key, [key]) * int(n or 1)]
    assert len(raw) == 5
    return raw


def report():
    series = [[Run(style, seed, PLAN).simulate() for seed in range(RUNS)] for style in range(len(STYLES))]
    direct = {key: [[Run(style, seed, prerequisites(key)).simulate().purchased[key] for seed in range(RUNS)]
                    for style in range(len(STYLES))] for key in PLAN}
    checks(series, direct)
    paid = series[0][0].paid
    lines = []
    write = lines.append

    def row(*values):
        cells = [f"{v:,}".replace(",", " ") if isinstance(v, int) else re.sub(r"(?<=\d)\.(?=\d)", ",", str(v))
                 for v in values]
        write("| " + " | ".join(cells) + " |")

    def header(*labels):
        row(*labels)
        row("---", *["---:"] * (len(labels) - 1))

    write(f"""# Экономика Coral Pass на компьютере

Стартовый счёт — **{START} монет**. Время дано в минутах активной игры. Для каждой цели и каждого стиля рассчитан {RUNS} вариант маршрута, темпа и добычи. В таблицах показана медиана, в скобках — 10-й и 90-й процентили. Это прогноз по правилам игры и допущениям ниже. Разброс описывает сценарии модели. Телеметрия игроков не использовалась.

## Если копить на одну цель

Каждая строка начинается с новой игры. «С условиями» включает обязательные предыдущие покупки. Цены указаны без скидок за дополнительные занятия. Стоимость переходов и расходников учитывается при расчёте времени отдельно. Например, для мегаяхты нужны катер и экспедиционное судно. Для мотора нужна соответствующая машина или катер. Для линии оплачиваются катер, капитан и лицензия, а рейс по этому направлению нужно пройти вручную. Любая линия может стать первой. Влияние накапливается и не расходуется.
""")
    header("Цель", "Цена", "С условиями", "Влияние", *STYLES)
    for k in PLAN:
        g = GOALS[k]
        row(g.label, g.price, sum(GOALS[j].price for j in prerequisites(k)), g.influence or "—",
            *(interval(minutes) for minutes in direct[k]))
    write(f"""
## Если покупать по очереди

Один счёт на всю таблицу. Каждая покупка оплачена к указанной минуте, все предыдущие уже сделаны. Совпадающие отметки возможны после крупной выплаты. Здесь запускаются все четыре линии. Расход на постоянные покупки составляет **{sum(paid.values())} монет** плюс переходы и расходники.

Каждая сданная глава экспедиции снижает цену мегаяхты на {CHAPTER_DISCOUNT}. После четырёх глав верфь берёт {paid['Ship2']} вместо {GOALS['Ship2'].price}. Каждый из трёх проектов снижает цену пентхауса на {PROJECT_DISCOUNT}, курорт даёт ещё {RESORT_DISCOUNT} скидки. В этой последовательности пентхаус стоит {paid['Penthouse']} вместо {GOALS['Penthouse'].price}. Обе скидки учтены в момент оплаты, в доходы они не попадают.
""")
    header("Шаг", "Потрачено на покупки", *STYLES)
    spent = 0
    for k in PLAN:
        spent += paid[k]
        row(GOALS[k].label, spent, *(interval(r.purchased[k] for r in runs) for runs in series))
    write("""
## Откуда берутся деньги

После курорта остаются две крупные цели. К этому моменту открыты все линии и завершены экспедиции. В колонке «Активно» приведена медиана заработка на этом отрезке за минуту после вычета переходов и расходников, без пассивных выплат. Проценты отражают доли в поступлениях за всю серию. Продажа использованных баллонов уменьшает затраты на запас воздуха. Разовые поступления включают практику, первые открытия, наборы, артефакты, заказы, отчёты, первые премии за рейсы, выставку, тайники, экспедиции и первый заезд.
""")
    header("Стиль", "Активно", "Пассивные выплаты", "Разовые поступления", "Покупок за первый час")
    for style, runs in zip(STYLES, series):
        active, passive, unique = stats(runs)
        row(style, round(active), f"{passive:.1f}%", f"{unique:.1f}%",
            median(sum(t <= 60 for t in r.purchased.values()) for r in runs))
    write("\nСредние суммы за серию округлены до монеты. Стартовый счёт показан отдельно.\n")
    header("Статья", *STYLES)
    row("На старте", *([START] * len(series)))
    for category in ("Практика", "Продажа", "Продажа артефактов", "Тройки", "Открытия и наборы", "Заказы", "Отчёты телефона",
                     "Доставки", "Первые рейсы", "Галерея", "Тайники", "Экспедиции", "Гонка",
                     "Пассивные выплаты", "Переходы", "Переходы к стойкам", "Резерв воздуха", "Покупки"):
        row(category, *(round(mean(r.ledger[category] for r in runs)) for runs in series))
    row("Остаток", *(round(mean(r.cash for r in runs)) for runs in series))
    write("""
## Интервалы между наградами и покупками

Медианы по полным прохождениям. Начисления в один и тот же момент считаются одним поступлением. Учитываются продажи, награды и автоматические выплаты в момент срабатывания таймера. Первый интервал начинается на старте игры. Колонка «90%» показывает границу, в которую укладываются девять из десяти интервалов между поступлениями. Время на последние две покупки показано отдельно, поскольку на них приходится копить дольше.
""")
    header("Стиль", "Между поступлениями, с", "90%, с", "Между покупками 1–31, мин",
           "От курорта до мегаяхты, мин", "От мегаяхты до пентхауса, мин")
    for style, runs in zip(STYLES, series):
        samples = []
        for r in runs:
            paid = sorted(r.payments)
            gaps = sorted(b-a for a, b in zip([0., *paid[:-1]], paid, strict=True))
            times = list(r.purchased.values())
            steps = [b-a for a, b in zip([0., *times[:-1]], times, strict=True)]
            samples.append((median(gaps), gaps[math.ceil(.9*len(gaps))-1], median(steps[:-2]), *steps[-2:]))
        row(style, *(f"{median(values):.1f}" for values in zip(*samples, strict=True)))
    write(f"""
## Выбор занятия и темп

* **Поиск.** По очереди берег и риф. На берегу 11 подборов по 21 с, из них 3 краба. На рифе 8 по 30 с, из них 2 краба. Остальное разыгрывается по весам из `SailingCargo.cpp`. Время на один подбор включает поиск, перемещение и продажу. По одному рейсу только перед открытием соответствующей линии.
* **Рейсы.** Сразу из гавани по четырём направлениям по кругу. Без подбора предметов и заказов. В полной серии учтены также тайники и экспедиции, поэтому купленные приборы приносят доход.
* **Смешанный.** После каждого участка поиска следует рейс. После трёх участков и рейсов запланирован один заезд на Манго. Гонка на своём спорткаре или на бесплатном такси вместе с подходом занимает 3,5 мин.
* **Свободный.** Новичок пропускает глубоководные и домашние находки. Участок берега даёт 6 подборов по 48 с, риф — 4 по 60 с. Перед каждым третьим из четырёх участком учтено 2 мин безуспешного поиска. После каждых четырёх — рейс. Перед погружением на риф при наличии денег игрок покупает резервный баллон, использует и продаёт пустой. На старте уходит 2 мин, на побочные задачи — в полтора раза больше обычного.
* Для первых трёх профилей в начале уходит 1 мин на подход. На прохождение каждого варианта действует единый случайный множитель длительности от 0,85 до 1,20. Скорость на переходе равна 7, 9,5, 8 и 5 м/с соответственно, делённым на этот множитель. Один и тот же набор начальных значений 0–{RUNS-1} даёт сопоставимые сценарии.
* В смешанном и свободном стилях вначале проходят практику рядом с яхтой, в двух остальных её пропускают. Заложено 25 и 50 с на фото, 20 и 40 с на манёвры плюс путь за штурвалом, 60 и 90 с на погружение с возвращением. Время указано до применения множителя.
* В поиске и смешанном стиле первый заход на риф включает одну пещеру за 255 с, второй — два дома на Moon Shell за 240 с. Предметы для заказов откладываются и отправляются сразу, остальные продаются один раз. После покупки телефона подаются все доступные отчёты.
* После основного занятия выполняется одна доступная побочная задача. Сначала выставка за 2,5 мин после четырёх разных рейсов, затем по одному тайнику за 4 мин и по одному этапу экспедиции за 7, 10, 11 и 13 мин. Главы чередуют дрон и батискаф. Отчёт отправляется с телефона на месте. Быстрые переходы происходят только вне рейса.
* В бюджет заложен один платный переход за {FARE} на новый участок поиска после первого, заезд, выставку, тайник и главу экспедиции. Если денег нет, закладываются 2 мин под парусом. Базовый запас воздуха восстанавливается на поверхности. Помимо баллонов в свободном стиле, добровольные траты на расходники и аукцион в серию не входят.
* Покупка проверяется после каждого упражнения, подбора, рейса и побочной задачи. Доступные со смартфона покупки оформляются сразу. На посещение нужной стойки в другом месте заложены {FARE} монет и 90 с, у новичка — 180 с. На той же стойке повторных затрат нет. В открытую гавань возвращаются бесплатно, перед рейсом из другой точки добавляется 45 с, у новичка — 90 с. Время получения транспорта после оплаты не добавляется. Экспедиционное судно остаётся у причала со свободной палубой для следующего улучшения. Встречный ветер, неудачные попытки, пропущенные находки и паузы могут удлинить путь. Модель не проверяет физическую достижимость каждой точки.

## Первые задания без поездок

В телефоне откройте «Задания» через **I → 7** и выберите практику клавишей **4**. В таблице показан счёт без покупок и других доходов. Награду за каждое упражнение можно получить один раз, влияние не меняется. Пройти их можно в любом порядке.
""")
    header("Действие", "Выплата", "На счету")
    cash = START
    for goal, value in zip(("Сохранить фото над водой", f"Пройти {DISTANCE} м за штурвалом",
                            f"Нырнуть на {DEPTH} м и всплыть"), TRIALS.values(), strict=True):
        cash += value
        row(goal, value, cash)
    write(f"""
После практики можно купить увеличенный баллон и оставить {cash-GOALS['Tank'].price} на расходы. Если копить на телефон, останется найти {GOALS['Phone'].price-cash} монет. Заказы открываются через **I → 1**. Выбор заказа с нехваткой товара ставит метку, а готовый заказ можно отправить с места. Для стекла и перламутра при отсутствии ближайшей находки доступна покупка. За оба заказа после закупки всего сырья остаётся {sum(ORDERS[k][1] - ORDERS[k][0]*BUY[k] for k in ("SeaGlass", "Nacre"))} монет до оплаты дороги. Покупки не дают открытий и троек. В таблицах времени на заказы расходуются только находки.

## Доставка с причала Skipper Cay

Расстояния по прямой от причала рассчитаны по `SailingArchipelago.cpp` и `MegaIslandLayout.inl`. На рейс отводится двойное расстояние с запасом 16% на обходы, ещё 120 с на швартовку и оформление. Первая минута не входит в таймер премии. В ячейке указаны минуты на рейс и монеты в минуту при повторном выполнении. За первое выполнение дополнительно платят {FIRST} и дают 4 очка влияния, затем 2. Премия 20% действует до норматива и плавно снижается до нуля к двойному времени.
""")
    header("Направление", "м", "База", "Норматив, с", "5 м/с", "8 м/с", "11 м/с")
    for i, (name, distance) in enumerate(ROUTES):
        scenarios = [sailing(i, speed) for speed in (5, 8, 11)]
        row(name, round(distance), REWARD[i], PAR[i],
            *(f"{t / 60:.1f} мин · {p * 60 / t:.0f}/мин" for t, p in scenarios))
    finds = deposits()
    pairs = min(sum(h == "Coast" for h, _ in DISCOVERY.values()), sum(h != "Coast" for h, _ in DISCOVERY.values()))
    write(f"""
## Находки и разовые награды

За три разные физические находки платят автоматически, товары остаются в трюме. Повтор внутри тройки можно продать, но счётчик он не продвигает. Ставку определяет самый глубокий тип в тройке. Каждый закрытый набор прибавляет {BOOST}% базовой ставки уже на текущей находке. Тройка даёт одно очко влияния, закрытие набора ещё два.
""")
    header("Среда", "Порог", "Первое открытие всех видов", "Бонус набора", "Тройка", "1 набор", "2 набора", "3 набора")
    for h, title in zip(SETS, ("Берег", "Риф", "Глубины")):
        n, amount = SETS[h]
        row(title, n, sum(v for k, v in DISCOVERY.values() if k == h), amount,
            *(BATCH[h] * (100 + i * BOOST) // 100 for i in range(4)))
    write(f"""
* Журнал хранит {len(DISCOVERY)} видов. Отчёт по паре из береговой и подводной находок стоит {PAIR}, всего доступно {pairs} пар на {pairs*PAIR}. Телефон окупается после {math.ceil(GOALS["Phone"].price / PAIR)} пар. Выплата не забирает предметы.
* В сетке дна {finds["Cave"]} пещеры и {finds["Trench"]} впадин. По генератору до проверки пересечений в них {finds["Pearl"]} чёрные жемчужины, {finds["Token"]} жетона и {finds["Pendant"]} кулонов. В домах есть ещё жетон и кулон. В расчёте используются только одна жемчужина, два жетона и кулон. Аукцион и крафт не открывают записи журнала.
* Заказы на крабов, стекло и перламутр платят {', '.join(str(v) for _, v in ORDERS.values())} и по единице влияния. При продаже тех же предметов получилось бы лишь {sum(n * SELL[k] for k, (n, _) in ORDERS.items())}. За выставку дают {GALLERY} и 6 очков влияния.
* Четыре тайника приносят {', '.join(map(str, CACHE))} и по 3 очка влияния. После покупки сонара и четырёх платных переходов остаётся {sum(CACHE)-GOALS["Sonar"].price-4*FARE}. Главы экспедиции платят {', '.join(map(str, SURVEY))} и по 8 очков влияния. После дрона, батискафа и четырёх переходов остаётся {sum(SURVEY)-GOALS["Drone"].price-GOALS["Sub"].price-4*FARE}. Без батискафа после первой главы продолжить нельзя.
* За первый финиш на Манго платят {RACE}, за новый рекорд {number("RaceRecord", PORT)}, за обычный повтор {number("RaceFinish", PORT)}. Заработок на круге длительностью 90 с без учёта подхода — {number("RaceFinish", PORT)*2/3:.0f} монет в минуту при обычных повторах. Нужны все ворота.

## Доход от бизнеса

Максимум — {sum(g.income for g in GOALS.values())} монет каждые {PERIOD // 60} мин игры. У каждой линии собственный таймер. У проектов, долей и курорта один общий таймер даже без линий. В затраты на первую линию здесь включён капитан, катер уже куплен для плавания. Для каждой следующей учтён новый экипаж. Окупаемость округлена до полного числа выплат, отсчёт на общем таймере может оказаться короче.
""")
    header("Покупка", "Вложение", "Прирост за период", "До окупаемости, мин")
    for k in PLAN:
        g = GOALS[k]
        if g.income:
            price = g.price
            if g.route is not None:
                price += GOALS["Crew" + str(g.route) if g.route else "Captain"].price
            row(g.label, price, g.income, math.ceil(price / g.income) * PERIOD // 60)
    enterprise = sum(g.price for k, g in GOALS.items() if g.income or k.startswith("Crew") or k in ("Captain", "Launch"))
    lot = number("AuctionPrice", PORT)
    minutes = number("AuctionPeriod", source("SailingPortEconomy.cpp")) // 60
    expected = .60 * SELL["FullFlask"] + .30 * SELL["Token"] + .10 * SELL["Pearl"]
    write(f"""
Если покупать флот специально для заработка, все линии и вложения вместе с катером стоят {enterprise}. Пентхаус даёт доступ к жилью, регулярных выплат за него нет.

## Расходники и крафт

Все продающиеся поштучно расходники доступны на стартовые деньги. Лоцманский талон за {BUY['Ticket']} экономит {FARE-BUY['Ticket']} за платный переход. Возврат в открытую гавань или к точке выполненной доставки бесплатный. В инвентаре заправка запасного баллона стоит {number("RefillPrice", RULES)}, у стойки верфи и порта она бесплатна. Продажа после бесплатной заправки купленного пустого баллона даёт убыток {BUY['EmptyFlask']-SELL['FullFlask']}.

Лот за {lot} доступен раз в {minutes} мин. При продаже приза средняя выплата по вероятностям 60/30/10% равна {expected:.0f}. За три марки повторов можно получить кулон. Даже если все призы будут повторами, расчётная прибавка с учётом марок и затрат на лоты составит около {(expected + SELL['Pendant']/3 - lot)/minutes:.1f} монеты в минуту до стоимости поездок. В отдельном лоте возможен убыток.

В правой колонке показан прирост выручки по сравнению с продажей найденного сырья. Для пайка взяты два береговых краба, для буя — сырьё до сборки промежуточных деталей.
""")
    header("Товар", "Купить", "Продать", "Выгода сборки")
    recipes = ingredients()
    for key, label in LABELS.items():
        margin = "—"
        if key in recipes:
            parts = recipes[key]
            margin = SELL[key] - sum(SELL[i] for i in parts)
            assert margin > 0
            if all(BUY[i] for i in parts):
                assert SELL[key] < sum(BUY[i] for i in parts)
        row(label, BUY[key] or "—", SELL[key], margin)
    write("""
## Воспроизведение

Из корня проекта запустите `python3 -B desktop/Tools/economy_balance.py --check` для проверки расчётов и совпадения с этой таблицей. Уберите `--check`, чтобы обновить её. Нужен Python 3.10 или новее. Скрипт читает цены, награды, настройки старта, вес предметов и геометрию прямо из файлов игры. При изменении механик отдельно сверяйте правила симуляции, пороги и допущения со способами начисления в C++.
""")
    return "\n".join(lines)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true", help="Fail if the checked-in study is outdated.")
    options = parser.parse_args()
    if not __debug__:
        parser.error("Use normal Python mode to enable the balance checks.")
    document = report()
    if options.check:
        if not OUTPUT.exists() or OUTPUT.read_text(encoding="utf-8") != document:
            raise SystemExit(f"Regenerate {OUTPUT.name} with {Path(__file__).name}")
    else:
        OUTPUT.write_text(document, encoding="utf-8")
    print(f"{RUNS * len(STYLES) * (1 + len(PLAN))} scenarios passed · {OUTPUT.name}")
