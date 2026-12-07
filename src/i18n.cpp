#include "i18n.h"
#include "features.h"
#include "log.h"
#include <windows.h>
#include <set>
#include <string>
#include <unordered_map>

namespace {
struct Pair { const char* en; const char* pl; };
const Pair kPolish[] = {
    // Pages, categories, accent colours
    { "Player", "Gracz" }, { "Vehicle", "Pojazd" }, { "World", "Świat" }, { "Settings", "Ustawienia" },
    { "Sports", "Sportowe" }, { "Muscle", "Muscle cars" }, { "Sedans & coupes", "Sedany i coupé" },
    { "SUVs & pickups", "SUV-y i pikapy" }, { "Emergency", "Służby" }, { "Motorcycles", "Motocykle" },
    { "Commercial", "Użytkowe" }, { "Helicopters", "Helikoptery" }, { "Boats", "Łodzie" },
    { "Episodes (TLAD / TBoGT)", "Dodatki (TLAD / TBoGT)" },
    { "Liberty amber", "Bursztyn Liberty" }, { "Broker blue", "Błękit Brokera" }, { "Statue teal", "Turkus Statuy" },
    { "Algonquin red", "Czerwień Algonquin" }, { "Dukes green", "Zieleń Dukes" },

    // Shell
    { "GTA IV trainer", "Trener do GTA IV" },
    { "Search", "Szukaj" },
    { "Search features", "Szukaj funkcji" },
    { "No matches", "Brak wyników" },
    { "Load a save to use the trainer.", "Wczytaj zapis gry, aby używać trenera." },
    { "ScriptHook isn't running - game features are off. See the log.", "ScriptHook nie działa - funkcje gry są wyłączone. Zajrzyj do logu." },
    { "ON", "WŁ." }, { "OFF", "WYŁ." },

    // Player
    { "Toggles", "Przełączniki" },
    { "God mode", "Nieśmiertelność" },
    { "Bullet, fire, explosion, collision and melee proof, and health stays full.", "Odporność na kule, ogień, wybuchy, zderzenia i ciosy, a zdrowie zawsze jest pełne." },
    { "Infinite ammo", "Nieskończona amunicja" },
    { "Keeps the magazine and the reserve of the weapon in your hands full - no reloading.", "Magazynek i zapas broni, którą trzymasz, są zawsze pełne - bez przeładowywania." },
    { "Never wanted", "Nigdy poszukiwany" },
    { "The police never chase you: any wanted level is cleared at once.", "Policja nigdy cię nie ściga: każdy poziom poszukiwania znika od razu." },
    { "Health & armour", "Zdrowie i kamizelka" },
    { "Health %d / 200", "Zdrowie %d / 200" },
    { "Armour %d", "Kamizelka %d" },
    { "Full health", "Pełne zdrowie" },
    { "Full armour", "Pełna kamizelka" },
    { "Health refilled", "Zdrowie uzupełnione" },
    { "Armour refilled", "Kamizelka uzupełniona" },
    { "Wanted level", "Poziom poszukiwania" },
    { "%d stars", "Gwiazdki: %d" },
    { "Clear wanted level", "Wyczyść poszukiwanie" },
    { "Six stars", "Sześć gwiazdek" },
    { "Wanted level cleared", "Poziom poszukiwania wyczyszczony" },
    { "Turn off Never wanted to change your wanted level.", "Wyłącz \"Nigdy poszukiwany\", aby zmienić poziom poszukiwania." },

    // Noclip, game speed
    { "Noclip", "Noclip" },
    { "Fly through anything: W A S D to move where the camera looks, Space up, Ctrl down, Shift faster. It has its own key in Settings.",
      "Przelatuj przez wszystko: W A S D w stronę kamery, Spacja w górę, Ctrl w dół, Shift szybciej. Ma własny klawisz w Ustawieniach." },
    { "Speed %.0f", "Prędkość %.0f" },
    { "Noclip speed", "Prędkość noclipa" },
    { "Game speed", "Prędkość gry" },
    { "Normal", "Normalna" }, { "Slow", "Wolna" }, { "Very slow", "Bardzo wolna" },
    { "Slow motion while aiming", "Spowolnienie przy celowaniu" },
    { "Aiming speed %.2fx", "Prędkość przy celowaniu %.2fx" },
    { "Aiming speed", "Prędkość przy celowaniu" },
    { "Time slows down while you hold the right mouse button on foot.", "Czas zwalnia, gdy pieszo trzymasz prawy przycisk myszy." },

    // Player (batch 1)
    { "Infinite armour", "Nieskończona kamizelka" },
    { "Your armour stays full.", "Kamizelka jest zawsze pełna." },
    { "Unlimited sprint", "Nieograniczony sprint" },
    { "You never get tired from running or swimming.", "Nigdy się nie męczysz biegając ani pływając." },
    { "Freeze wanted level", "Zamroź poziom poszukiwania" },
    { "Your wanted level stays where it is: it can't rise or drop.", "Poziom poszukiwania stoi w miejscu: nie rośnie ani nie spada." },
    { "Regeneration", "Regeneracja" },
    { "Health regeneration", "Regeneracja zdrowia" },
    { "Armour regeneration", "Regeneracja kamizelki" },
    { "Slowly refills your health.", "Powoli uzupełnia zdrowie." },
    { "Slowly refills your armour.", "Powoli uzupełnia kamizelkę." },
    { "%d per second", "%d na sekundę" },
    { "Regeneration speed", "Szybkość regeneracji" },
    { "Money", "Pieniądze" },
    { "Cash: $%d", "Gotówka: $%d" },
    { "Amount", "Kwota" },
    { "Set money", "Ustaw pieniądze" },
    { "Max money", "Maksimum pieniędzy" },
    { "Money set to $%d", "Ustawiono pieniądze: $%d" },

    // Vehicle
    { "Auto flip", "Automatyczne obracanie" },
    { "Puts the vehicle you're in back on its wheels when it lands on its roof.", "Stawia twój pojazd na koła, gdy wyląduje na dachu." },
    { "Boost", "Przyspieszenie" },
    { "A push forward for the vehicle you're in.", "Pcha twój pojazd do przodu." },
    { "Colours", "Kolory" },
    { "Primary", "Główny" },
    { "Secondary", "Dodatkowy" },
    { "Colour %d", "Kolor %d" },
    { "Get in a vehicle to change its colours.", "Wsiądź do pojazdu, aby zmienić jego kolory." },
    { "Current vehicle", "Obecny pojazd" },
    { "%s  -  body %d / 1000", "%s  -  karoseria %d / 1000" },
    { "Vehicle  -  body %d / 1000", "Pojazd  -  karoseria %d / 1000" },
    { "Not in a vehicle", "Nie jesteś w pojeździe" },
    { "Indestructible vehicle", "Niezniszczalny pojazd" },
    { "The vehicle you're in takes no damage, its tyres can't burst, and any damage is repaired.", "Pojazd, którym jedziesz, nie odnosi obrażeń, opony nie pękają, a każde uszkodzenie jest naprawiane." },
    { "Auto repair", "Automatyczna naprawa" },
    { "Repairs the vehicle you're in as soon as it gets damaged.", "Naprawia pojazd, którym jedziesz, gdy tylko zostanie uszkodzony." },
    { "Repair", "Napraw" },
    { "Vehicle repaired", "Pojazd naprawiony" },
    { "Flip upright", "Postaw na koła" },
    { "Spawner", "Przywoływanie" },
    { "Search vehicles...", "Szukaj pojazdów..." },
    { "All", "Wszystkie" },
    { "Favorites", "Ulubione" },
    { "Spawn inside", "Przywołaj ze mną w środku" },
    { "Puts you in the driver's seat of the new vehicle.", "Sadza cię za kierownicą nowego pojazdu." },
    { "Add to or remove from favorites", "Dodaj do ulubionych lub usuń z nich" },
    { "No favorites yet - click a star to add one.", "Brak ulubionych - kliknij gwiazdkę, aby dodać." },
    { "No vehicles match.", "Żaden pojazd nie pasuje." },
    { "Pick a vehicle", "Wybierz pojazd" },
    { "Spawn the selected vehicle (or double-click it in the list).", "Przywołaj wybrany pojazd (albo kliknij go dwukrotnie na liście)." },
    { "Spawning %s", "Przywoływanie: %s" },
    { "That vehicle isn't available in this episode", "Ten pojazd nie jest dostępny w tym epizodzie" },
    { "The vehicle took too long to load - try again", "Pojazd ładował się zbyt długo - spróbuj ponownie" },
    { "The game refused to spawn that vehicle", "Gra nie pozwoliła przywołać tego pojazdu" },

    // Weapons
    { "Weapons", "Broń" },
    { "Ammo", "Amunicja" },
    { "Refill ammo", "Uzupełnij amunicję" },
    { "Ammo refilled", "Amunicja uzupełniona" },
    { "Remove all weapons", "Usuń całą broń" },
    { "All weapons removed", "Usunięto całą broń" },
    { "Packs", "Zestawy" },
    { "Gangster pack", "Zestaw gangstera" },
    { "Military pack", "Zestaw wojskowy" },
    { "Baseball bat, pistol, micro SMG, pump shotgun, assault rifle, combat sniper and molotov cocktails.",
      "Kij baseballowy, pistolet, mikro PM, strzelba pompka, karabin szturmowy, bojowy karabin snajperski i koktajle Mołotowa." },
    { "Knife, combat pistol, combat shotgun, SMG, carbine rifle, sniper rifle, rocket launcher and grenades.",
      "Nóż, pistolet bojowy, strzelba bojowa, PM, karabinek, karabin snajperski, wyrzutnia rakiet i granaty." },
    { "Got %s", "Otrzymano: %s" },
    { "You carry one weapon of each type: a new one replaces the one you have of the same type.",
      "Nosisz jedną broń każdego rodzaju: nowa zastępuje tę, którą masz w tym samym rodzaju." },
    { "Melee", "Broń biała" }, { "Handguns", "Pistolety" }, { "Shotguns", "Strzelby" }, { "SMGs", "Pistolety maszynowe" },
    { "Rifles", "Karabiny" }, { "Sniper rifles", "Karabiny snajperskie" }, { "Heavy", "Ciężka" }, { "Thrown", "Miotane" },
    { "Special", "Specjalne" },
    { "Baseball bat", "Kij baseballowy" }, { "Knife", "Nóż" }, { "Pool cue", "Kij bilardowy" },
    { "Pistol", "Pistolet" }, { "Combat pistol", "Pistolet bojowy" }, { "Automatic 9mm", "Automatyczny 9 mm" }, { ".44 pistol", "Pistolet .44" },
    { "Pump shotgun", "Strzelba pompka" }, { "Combat shotgun", "Strzelba bojowa" }, { "Assault shotgun", "Strzelba szturmowa" },
    { "Sawn-off shotgun", "Obrzyn" }, { "Automatic shotgun", "Strzelba automatyczna" }, { "Explosive shotgun", "Strzelba wybuchowa" },
    { "Micro SMG", "Mikro PM" }, { "SMG", "Pistolet maszynowy" }, { "Assault SMG", "Szturmowy PM" }, { "Gold SMG", "Złoty PM" },
    { "Assault rifle", "Karabin szturmowy" }, { "Carbine rifle", "Karabinek" }, { "Advanced MG", "Zaawansowany KM" },
    { "Sniper rifle", "Karabin snajperski" }, { "Combat sniper", "Bojowy karabin snajperski" }, { "Advanced sniper", "Zaawansowany snajperski" },
    { "Rocket launcher", "Wyrzutnia rakiet" }, { "Grenade launcher", "Granatnik" },
    { "Grenades", "Granaty" }, { "Molotov cocktails", "Koktajle Mołotowa" }, { "Pipe bombs", "Bomby rurowe" }, { "Sticky bombs", "Bomby przylepne" },
    { "Parachute", "Spadochron" },

    // Teleport
    { "Waypoint", "Znacznik" },
    { "Saved locations", "Zapisane miejsca" },
    { "Position: %.1f, %.1f, %.1f", "Pozycja: %.1f, %.1f, %.1f" },
    { "Location name", "Nazwa miejsca" },
    { "Save here", "Zapisz tutaj" },
    { "No saved locations yet.", "Brak zapisanych miejsc." },
    { "Go", "Przenieś" },
    { "Deleted '%s'", "Usunięto '%s'" },
    { "Coordinates", "Współrzędne" },
    { "Leave Z empty to land on the ground.", "Zostaw Z puste, aby wylądować na ziemi." },
    { "Use my position", "Użyj mojej pozycji" },
    { "Teleported", "Przeniesiono" },
    { "Teleport there", "Teleportuj tam" },
    { "Type X and Y first", "Najpierw wpisz X i Y" },

    // World
    { "Teleport", "Teleportacja" },
    { "Teleport to waypoint", "Teleportuj do znacznika" },
    { "Mark a spot on the map in the pause menu first. If you're driving, your vehicle comes with you.",
      "Najpierw zaznacz punkt na mapie w menu pauzy. Jeśli prowadzisz, pojazd przeniesie się z tobą." },
    { "Teleported to the waypoint", "Przeniesiono do znacznika" },
    { "Set a waypoint on the map first", "Najpierw ustaw znacznik na mapie" },
    { "Time", "Czas" },
    { "Time %02d:%02d", "Godzina %02d:%02d" },
    { "Morning", "Rano" }, { "Noon", "Południe" }, { "Evening", "Wieczór" }, { "Midnight", "Północ" },
    { "Freeze time", "Zatrzymaj czas" },
    { "The clock stops at the time it shows now. Picking a new time moves it there.",
      "Zegar staje na obecnej godzinie. Wybranie innej godziny przestawia go." },
    { "Weather", "Pogoda" },
    { "Weather: %s", "Pogoda: %s" },
    { "Extra sunny", "Bezchmurnie" }, { "Sunny", "Słonecznie" }, { "Sunny and windy", "Słonecznie i wietrznie" },
    { "Cloudy", "Pochmurno" }, { "Rain", "Deszcz" }, { "Drizzle", "Mżawka" }, { "Fog", "Mgła" }, { "Thunderstorm", "Burza" },
    { "Lock weather", "Zablokuj pogodę" },
    { "The weather you pick stays until you turn this off.", "Wybrana pogoda zostaje, dopóki tego nie wyłączysz." },

    // Settings
    { "Settings files", "Pliki ustawień" },
    { "Save settings automatically", "Zapisuj ustawienia automatycznie" },
    { "Saves when you close the menu.", "Zapisuje przy zamykaniu menu." },
    { "Use multiple configs", "Używaj wielu konfiguracji" },
    { "Your settings save automatically when you close the menu.", "Ustawienia zapisują się automatycznie przy zamykaniu menu." },
    { "Save settings", "Zapisz ustawienia" },
    { "Settings saved", "Ustawienia zapisane" },
    { "Changes are lost when you quit unless you save them.", "Niezapisane zmiany przepadną po wyjściu z gry." },
    { "New config name", "Nazwa nowej konfiguracji" },
    { "Save", "Zapisz" },
    { "Type a name first", "Najpierw wpisz nazwę" },
    { "Saved '%s'", "Zapisano '%s'" },
    { "Loaded '%s'", "Wczytano '%s'" },
    { "AUTOLOAD", "AUTOWCZYT." },
    { "loaded", "wczytana" },
    { "No configs yet.", "Brak konfiguracji." },
    { "Load", "Wczytaj" },
    { "Overwrite", "Nadpisz" },
    { "Autoload", "Autowczytywanie" },
    { "No autoload", "Bez autowczytywania" },
    { "Delete", "Usuń" },
    { "Interface", "Interfejs" },
    { "Language", "Język" },
    { "Text scale %.2f", "Rozmiar tekstu %.2f" },
    { "Opacity %.2f", "Krycie %.2f" },
    { "Accent colour", "Kolor akcentu" },
    { "Animations", "Animacje" },
    { "Smooth movement for switches, pages and the menu itself.", "Płynny ruch przełączników, stron i samego menu." },
    { "Frosted glass", "Matowe szkło" },
    { "Blurs the game behind the menu. Turn it off if the menu costs you frames.", "Rozmywa grę za menu. Wyłącz, jeśli menu obniża liczbę klatek." },
    { "Keys", "Klawisze" },
    { "Open menu", "Otwórz menu" },
    { "Press a key...", "Naciśnij klawisz..." },
    { "Mouse side button 1", "Boczny przycisk myszy 1" },
    { "Mouse side button 2", "Boczny przycisk myszy 2" },
    { "Middle mouse button", "Środkowy przycisk myszy" },
    { "Reset", "Resetuj" },
    { "Reset to defaults", "Przywróć domyślne" },
    { "Clear everything", "Wyczyść wszystko" },
    { "Cancel", "Anuluj" },
    { "Turn every option back to its default?", "Przywrócić wszystkie opcje do domyślnych?" },
    { "Your saved configs, favorites, locations and language stay.", "Zapisane konfiguracje, ulubione, miejsca i język zostaną." },
    { "Settings reset to defaults", "Przywrócono ustawienia domyślne" },
    { "Put RiffedMenu IV back as if it was just installed?", "Przywrócić RiffedMenu IV do stanu jak po instalacji?" },
    { "This deletes all your settings, favorites, saved locations and configs. It can't be undone.", "To usunie wszystkie ustawienia, ulubione, zapisane miejsca i konfiguracje. Nie da się tego cofnąć." },
    { "Everything cleared", "Wszystko wyczyszczone" },
    { "Diagnostics", "Diagnostyka" },
    { "ScriptHook: %s", "ScriptHook: %s" },
    { "running", "działa" },
    { "waiting for the game", "czeka na grę" },
    { "not available", "niedostępny" },
    { "In game: %s", "W grze: %s" },
    { "yes", "tak" },
    { "no", "nie" },
    { "Game ticks: %u", "Klatki skryptu: %u" },
    { "FPS: %.0f", "FPS: %.0f" },
    { "Log: %sRiffedMenuIV.log", "Log: %sRiffedMenuIV.log" },
    { "Menu build: %s", "Kompilacja menu: %s" },
    { "Menu updated", "Menu zaktualizowane" },
};

const std::unordered_map<std::string, const char*>& Table()
{
    static const auto map = [] {
        std::unordered_map<std::string, const char*> m;
        for (const Pair& p : kPolish) m[p.en] = p.pl;
        return m;
    }();
    return map;
}
} // namespace

const char* T(const char* en)
{
    if (g_toggles.language != 1 || !en) return en;
    auto it = Table().find(en);
    if (it != Table().end()) return it->second;
    // Report each untranslated string once, so gaps show up in the log.
    static SRWLOCK lock = SRWLOCK_INIT;
    static std::set<std::string> reported;
    AcquireSRWLockExclusive(&lock);
    bool fresh = reported.insert(en).second;
    ReleaseSRWLockExclusive(&lock);
    if (fresh) Log("i18n: no Polish text for \"%s\"", en);
    return en;
}

const char* MissingTranslation() { return nullptr; }
