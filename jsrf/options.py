import json
import logging
import os
import random
from dataclasses import make_dataclass
from typing import Any, Dict, List, Tuple, Type

from Options import (Choice, DeathLink, DefaultOnToggle, Option, OptionGroup, PerGameCommonOptions, Range, Toggle,
                     Visibility)

# What players see of the options lives in options_layout.json, next to this file: the Options Creator's panels and
# their order, the options in each panel in order, and each option's name, tooltip, default, choice names and whether
# it is shown. The same names and tooltips go into the YAML template and the website. Edit that file (the JSRF Options
# Creator layout page writes it); the classes below only say what each option is and which values it takes.
#
# Tooltips: lines under ~76 characters (the Options Creator's tooltip does not wrap), a blank line between the
# descriptions of a choice's values, **bold** and *italic* work.

LAYOUT_FILE = "options_layout.json"
GAME_OPTIONS = "Game Options"           # Archipelago's own first panel (Progression Balancing, Accessibility)
TOOLTIP_WIDTH = 76

logger = logging.getLogger("JSRF")


class NamedChoice(Choice):
    """A Choice whose values have hand-written names in the Options Creator and the website (Archipelago's automatic
    names would read "99Th Street", "Rokkaku Dai Heights", "Nt 3000"). The YAML keys stay the option_ names."""
    display_names: Dict[str, str] = {}

    @classmethod
    def get_option_name(cls, value) -> str:
        key = value if isinstance(value, str) else cls.name_lookup.get(value, str(value))
        return cls.display_names.get(key, key.replace("_", " ").title())


class SoulsRequiredPercent(Range):
    range_start = 0
    range_end = 100
    default = 70


class SoulsInPool(Range):
    range_start = 1
    range_end = 300
    default = 70


class TagsNeededPercent(Range):
    range_start = 0
    range_end = 100
    default = 0


class ChallengesNeeded(Range):
    range_start = 0
    range_end = 65
    default = 0


class StartingArea(NamedChoice):
    option_dogenzaka_hill = 0
    option_shibuya_terminal = 1
    option_rokkaku_dai_heights = 2
    option_99th_street = 3
    # A real default, not "random": with "random" the Options Creator kept writing random after Random? was unticked,
    # whatever the list showed (user, 2026-11-19 20:11). Its Random? button still writes "random".
    default = option_dogenzaka_hill


class StartingCharacter(NamedChoice):
    option_beat = 0
    option_corn = 1
    option_gum = 2
    option_combo = 3
    option_rhyth = 4
    option_soda = 5
    option_yoyo = 6
    option_nt_3000 = 7
    option_garam = 8
    option_boogie = 9
    option_cube = 10
    option_love_shockers = 11
    option_poison_jam = 12
    option_noise_tanks = 13
    option_immortals = 14
    option_doom_riders = 15
    option_rapid_99 = 16
    option_pots = 17
    option_gouji = 18
    option_roboy = 19
    option_clutch = 20
    option_jazz = 21
    option_a_ku_mu = 22
    option_zero_beat = 23
    option_classic = 24
    default = option_beat             # not "random" (see StartingArea)

    @classmethod
    def from_text(cls, text: str) -> "StartingCharacter":
        # "random" (the Options Creator's Random? button, or a YAML) means one random character, never Classic.
        # "random_character" is the old name of that choice (YAMLs from before 2026-11-17).
        if text.lower() in ("random", "random_character"):
            return cls(random.choice(range(cls.option_classic)))
        return super().from_text(text)


class IncludeTags(Toggle):
    pass


class IncludeMysteryTapes(DefaultOnToggle):
    pass


class IncludeStreetChallenges(DefaultOnToggle):
    pass


class IncludeRivalBattles(DefaultOnToggle):
    pass


class JSRFDeathLink(DeathLink):
    pass


class CharacterUnlocks(NamedChoice):
    option_off = 0
    option_recruits = 1
    option_all = 2
    default = 1


class IncludeJetRanks(DefaultOnToggle):
    pass


class Goal(NamedChoice):
    option_defeat_gouji = 0
    option_jet_ranks = 1
    default = 0


class JetRanksNeeded(Range):
    range_start = 1
    range_end = 39
    default = 39


class TrapMode(NamedChoice):
    option_percent_of_filler = 0
    option_set_number = 1
    default = 0


class TrapPercent(Range):
    range_start = 0
    range_end = 100
    default = 0


class TrapCount(Range):
    range_start = 0
    range_end = 500
    default = 0


class TrapWeighting(NamedChoice):
    option_equal = 0
    option_random_weights = 1
    default = 0


class HintPointsPercent(Range):
    range_start = 0
    range_end = 100
    default = 10


class HintPointsValue(Range):
    range_start = 10
    range_end = 100
    default = 25


class ProgressiveHealth(Toggle):
    pass


class ProgressiveSprayCans(Toggle):
    pass


# Every JSRF option by its YAML key, in the order used when the layout file is missing or leaves one out.
OPTION_CLASSES: Dict[str, Type[Option]] = {
    "goal": Goal,
    "jet_ranks_needed": JetRanksNeeded,
    "souls_required_percent": SoulsRequiredPercent,
    "souls_in_pool": SoulsInPool,
    "tags_needed_percent": TagsNeededPercent,
    "challenges_needed": ChallengesNeeded,
    "starting_area": StartingArea,
    "starting_character": StartingCharacter,
    "progressive_health": ProgressiveHealth,
    "progressive_spray_cans": ProgressiveSprayCans,
    "include_tags": IncludeTags,
    "include_mystery_tapes": IncludeMysteryTapes,
    "include_street_challenges": IncludeStreetChallenges,
    "include_rival_battles": IncludeRivalBattles,
    "include_jet_ranks": IncludeJetRanks,
    "character_unlocks": CharacterUnlocks,
    "death_link": JSRFDeathLink,
    "trap_mode": TrapMode,
    "trap_percent": TrapPercent,
    "trap_count": TrapCount,
    "trap_weighting": TrapWeighting,
    "hint_points_percent": HintPointsPercent,
    "hint_points_value": HintPointsValue,
}


def choice_values(cls: Type[Option]) -> Dict[str, int]:
    """A Choice's values by YAML key, without aliases (Archipelago's own table when there is one)."""
    lookup = getattr(cls, "name_lookup", None)
    if isinstance(lookup, dict) and lookup:
        return {key: value for value, key in lookup.items()}
    return {name[7:]: value for name, value in vars(cls).items() if name.startswith("option_")}


def option_kind(cls: Type[Option]) -> str:
    if issubclass(cls, Choice):
        return "choice"
    if issubclass(cls, Range):
        return "range"
    if issubclass(cls, Toggle):
        return "toggle"
    return "other"


def read_layout_text() -> str:
    """options_layout.json from beside this file, in a folder or inside the .apworld (the zip's loader reads it)."""
    path = os.path.join(os.path.dirname(os.path.abspath(__file__)), LAYOUT_FILE)
    loader = globals().get("__loader__")
    if loader is not None and hasattr(loader, "get_data"):
        try:
            return loader.get_data(path).decode("utf-8")
        except (OSError, AttributeError):
            pass
    with open(path, encoding="utf-8") as f:
        return f.read()


def check_layout(layout: Any) -> Tuple[List[Tuple[str, List[str]]], Dict[str, Dict[str, Any]], List[str]]:
    """The layout as (panels, settings by option, problems). Panels list every option once, in order; an option the
    layout leaves out is added to Game Options. A setting that does not fit its option is dropped, with a problem."""
    problems: List[str] = []
    if not isinstance(layout, dict):
        return [(GAME_OPTIONS, list(OPTION_CLASSES))], {}, ["the layout is not a JSON object"]
    panels: List[Tuple[str, List[str]]] = []
    seen = set()
    for group in layout.get("groups") or []:
        name = str(group.get("name", "")).strip() if isinstance(group, dict) else ""
        if not name:
            problems.append("a group without a name was left out")
            continue
        if name.title() in (GAME_OPTIONS, "Item & Location Options") and name != name.title():
            name = name.title()
        if name == "Item & Location Options":
            problems.append("\"Item & Location Options\" is Archipelago's own group; it was left out")
            continue
        keys = []
        for key in group.get("options") or []:
            if key not in OPTION_CLASSES:
                problems.append("unknown option %r in group %r" % (key, name))
            elif key in seen:
                problems.append("option %r is in more than one group" % key)
            else:
                seen.add(key)
                keys.append(key)
        if any(n == name for n, _ in panels):
            next(k for n, k in panels if n == name).extend(keys)
        elif keys or name == GAME_OPTIONS:
            panels.append((name, keys))
    missing = [key for key in OPTION_CLASSES if key not in seen]
    if missing:
        problems.append("not in any group, added to %s: %s" % (GAME_OPTIONS, ", ".join(missing)))
        if any(n == GAME_OPTIONS for n, _ in panels):
            next(k for n, k in panels if n == GAME_OPTIONS).extend(missing)
        else:
            panels.insert(0, (GAME_OPTIONS, missing))

    settings: Dict[str, Dict[str, Any]] = {}
    given = layout.get("options") or {}
    for key, cls in OPTION_CLASSES.items():
        entry = given.get(key) if isinstance(given, dict) else None
        if not isinstance(entry, dict):
            problems.append("no settings for %r" % key)
            continue
        out: Dict[str, Any] = {}
        name = entry.get("display_name")
        if isinstance(name, str) and name.strip():
            out["display_name"] = name.strip()
        else:
            problems.append("%r has no name" % key)
        text = entry.get("description")
        if isinstance(text, str) and text.strip():
            out["description"] = text.strip("\n")
            for line in text.split("\n"):
                if len(line) > TOOLTIP_WIDTH:
                    problems.append("%r: tooltip line longer than %d characters: %r" % (key, TOOLTIP_WIDTH, line))
        else:
            problems.append("%r has no description" % key)
        if "shown" in entry:
            out["shown"] = bool(entry["shown"])
        kind = option_kind(cls)
        default = entry.get("default")
        if default is not None:
            if kind == "choice" and default in choice_values(cls):
                out["default"] = choice_values(cls)[default]
            elif kind == "range" and isinstance(default, int) and not isinstance(default, bool) \
                    and cls.range_start <= default <= cls.range_end:
                out["default"] = default
            elif kind == "toggle" and isinstance(default, bool):
                out["default"] = int(default)
            else:
                problems.append("%r: default %r does not fit" % (key, default))
        names = entry.get("choice_names")
        if kind == "choice" and isinstance(names, dict):
            values = choice_values(cls)
            good = {k: v.strip() for k, v in names.items() if k in values and isinstance(v, str) and v.strip()}
            if len(good) != len(names):
                problems.append("%r: some choice names do not fit" % key)
            out["choice_names"] = good
        settings[key] = out
    return panels, settings, problems


def apply_layout(settings: Dict[str, Dict[str, Any]]) -> None:
    for key, out in settings.items():
        cls = OPTION_CLASSES[key]
        if "display_name" in out:
            cls.display_name = out["display_name"]
        if "description" in out:
            cls.__doc__ = out["description"]
        if "default" in out:
            cls.default = out["default"]
        if "choice_names" in out:
            cls.display_names = dict(out["choice_names"])
        if out.get("shown") is False:
            cls.visibility = Visibility.all & ~Visibility.simple_ui
        elif "visibility" in vars(cls):
            del cls.visibility


def load_layout() -> Tuple[List[Tuple[str, List[str]]], List[str]]:
    try:
        layout = json.loads(read_layout_text())
    except (OSError, ValueError) as e:
        layout = None
        problem = "%s could not be read (%s)" % (LAYOUT_FILE, e)
    else:
        problem = None
    panels, settings, problems = check_layout(layout if layout is not None else {"groups": [], "options": {}})
    if problem:
        problems.insert(0, problem)
    apply_layout(settings)
    for cls_key, cls in OPTION_CLASSES.items():            # never leave an option without a name or a tooltip
        if not getattr(cls, "display_name", None) or getattr(cls, "display_name", None) == cls.__name__:
            cls.display_name = cls_key.replace("_", " ").title()
        if not cls.__doc__:
            cls.__doc__ = cls.display_name
    for p in problems:
        logger.warning("JSRF options layout: %s" % p)
    return panels, problems


LAYOUT_PANELS, LAYOUT_PROBLEMS = load_layout()

# The options dataclass is built in layout order: the Options Creator lists the options of a panel in this order.
JSRFOptions = make_dataclass("JSRFOptions", [(key, OPTION_CLASSES[key]) for _, keys in LAYOUT_PANELS for key in keys],
                             bases=(PerGameCommonOptions,))
JSRFOptions.__module__ = __name__

# Panels in the Options Creator and sections on the website / YAML template. Archipelago's own "Game Options" (with
# Progression Balancing and Accessibility, plus any option the layout puts there) comes first, "Item & Location
# Options" last.
OPTION_GROUPS = [OptionGroup(name, [OPTION_CLASSES[key] for key in keys])
                 for name, keys in LAYOUT_PANELS if name != GAME_OPTIONS and keys]
