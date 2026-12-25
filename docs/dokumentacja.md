# Kovoiler – dokumentacja systemu

Stan na 2026-12-25 (dawkowanie pompką tłoczkową). Wersja edytowalna, jeszcze sprzed tej zmiany: https://claude.ai/artifact/FYXJerdxEn2KSF4wz2dmsv

## Przegląd systemu

Kovoiler to olejarka łańcucha do Kove 800X: STM32F105 co ustalony dystans podaje jeden impuls na pompkę tłoczkową 12 V, a jeden impuls to stała porcja oleju (ok. 0,022 ml). Prędkość pochodzi z OBD-II przez CAN. Sterować nią można na dwa sposoby: z konsoli tekstowej na UART4 (komputer) albo z aplikacji Android przez Bluetooth (moduł BM77 na UART5).

| Element | Sprzęt / technologia | Rola |
| --- | --- | --- |
| Firmware | STM32F105RB, C, HAL, 24 MHz | Odczyt prędkości, odmierzanie dystansu, sterowanie pompką, konfiguracja w flash |
| Pompka oleju | PB15, TIM1 one-pulse, płytka z IRF9530N | 22 ml/1000 impulsów; koniec impulsu sprzętowo, nawet gdy program się zawiesi |
| Magistrala CAN | CAN2 (PB12/PB13), 500 kbit/s | OBD-II (prędkość, inne PIDy) + ramki rozgłoszeniowe motocykla (akumulator, przebieg) |
| Konsola serwisowa | UART4 (PC10/PC11), 1 Mbit/s 8N1 | Terminal na PC: pełna konfiguracja, diagnostyka, monitor CAN, test BM77 |
| Bluetooth | BM77 na UART5 (PC12/PD2), 115200 (realnie 117647) | Przezroczysty SPP do telefonu; protokół `app_link` |
| Aplikacja Android | Kotlin, Jetpack Compose, minSdk 26 | Ekran jazdy, konfiguracja, serwis, zapis CSV |

Olejarka działa samodzielnie. Aplikacja i konsola tylko czytają stan i zmieniają parametry, a smarowanie nie zależy od połączenia z telefonem.

![Telefon i PC sterują olejarką przez dwa porty UART](architektura.png)

Oba kanały, aplikacja przez BM77 i konsola przez USB-UART, trafiają do tego samego firmware; CAN i pompkę obsługuje tylko STM32.

## Firmware STM32: moduły

Firmware to jedna pętla główna w `main.c`, która co obieg woła `*_poll()` każdego modułu; przerwania tylko zbierają bajty i ramki do buforów. Watchdog (ok. 2 s) resetuje MCU, gdy pętla stanie.

| Moduł (`Core/Src`) | Co robi |
| --- | --- |
| `main.c` | Start: wyjście pompki (PB15 nisko) najpierw, zegar 24 MHz, inicjalizacja modułów, pętla główna |
| `config.c` | 10 parametrów z zakresami i wartościami domyślnymi; get/set po nazwie; zapis w ostatniej stronie flash (magic, wersja, CRC-32); flaga „zapisane” |
| `oiler.c` | Całkuje dystans z prędkości; po wyliczonym dystansie i przy prędkości ≥ `min_speed_kmh` robi jeden skok pompki; liczy zużyty olej |
| `valve.c` | Wyjście pompki na PB15 (nazwa pliku została po zaworze), TIM1 kanał 3N w trybie one-pulse: przerwa, potem impuls; serie impulsów, licznik |
| `obd.c` | Zapytania OBD-II usługi 01 na 0x7DF, odpowiedzi 0x7E8–0x7EF; prędkość (PID 0D) co `speed_poll_ms`; dodatkowe listy PIDów dla konsoli lub aplikacji; prędkość ma pierwszeństwo |
| `can_bus.c` | Sterownik CAN2 500 kbit/s; tryb normalny (OBD) i tylko-nasłuch (monitor) |
| `vehicle_data.c` | Ramki rozgłoszeniowe Kove: 0x103 napięcie akumulatora, 0x351 przebieg |
| `can_monitor.c` | Sniffer CAN do szukania ramek przycisków kierownicy (learn/watch/dump) |
| `temperature.c` | Wewnętrzny czujnik STM32 (ADC1 kanał 16), uśrednianie, korekta `temp_offset_c`, symulacja |
| `periodic_timer.c` | TIM6, takt zapytań o prędkość |
| `watchdog.c` | IWDG ok. 2 s, przyczyna ostatniego resetu |
| `serial.c` | UART4 1 Mbit/s, konsola serwisowa |
| `console.c` | Komendy tekstowe konsoli (następna sekcja) |
| `bm77.c` | Moduł BM77 na UART5: reset (PA0), tryb EEPROM (PC0), podgląd ruchu, most konsola–BT; każdy odebrany bajt przekazuje do `app_link.c` |
| `app_link.c` | Protokół aplikacji Android przez Bluetooth (sekcja protokołu) |

## Konsola serwisowa (UART4)

Konsola to terminal tekstowy na UART4, 1 Mbit/s 8N1 (przejściówka USB-UART, np. FT232/CP2102/CH340). Znaki są odsyłane echem, Enter uruchamia linię, Backspace kasuje; `help` wypisuje listę. Zmiany przez `set` działają od razu, ale po restarcie znikają, jeśli nie wykonasz `save`.

| Komenda | Działanie |
| --- | --- |
| `help` | Lista komend |
| `get` / `get <nazwa>` | Wszystkie parametry z zakresem i jednostką / jeden parametr |
| `set <nazwa> <wartość>` | Zmiana parametru (od razu, bez zapisu) |
| `save` | Zapis parametrów we flash |
| `defaults` | Wartości domyślne (bez zapisu) |
| `status` | Prędkość, temperatura, akumulator, przebieg, olejarka, pompka, zużyty olej, liczniki OBD, stan CAN |
| `pump <liczba>` | Seria 1…250 impulsów pompki (zalewanie przewodu, kalibracja) |
| `pump stop` | Kończy serię |
| `sim` | Stan symulacji |
| `sim speed <km/h\|off>` | Wymuszona prędkość (test na stole) |
| `sim temp <C\|off>` | Wymuszona temperatura |
| `sim off` | Powrót do rzeczywistych odczytów |
| `obd <pid>` | Jedno zapytanie OBD usługi 01 (PID hex); `obd 0`, `20`, `40` = mapy obsługiwanych PIDów |
| `obd fuel` | Zestaw: obroty, obciążenie, MAP, przepustnica, zapłon, lambda, korekty paliwa, ciecz |
| `obd fuel_start <s>` | Ten zestaw co s sekund; dowolny klawisz zatrzymuje |
| `can` | Stan monitora CAN |
| `can on` / `can off` | Tryb tylko-nasłuch (OBD wstrzymane, olejarka pauzuje) / powrót do OBD |
| `can ids` | Tabela widzianych ID: DLC, liczba, okres, dane, maska szumu |
| `can clear` | Kasuje ID i maski szumu |
| `can learn [s]` | Przez s sekund (domyślnie 5) uczy się bitów zmieniających się samoczynnie |
| `can watch [id]` | Pokazuje tylko istotne zmiany bitów i nowe ID |
| `can dump [id]` | Każda ramka w formacie candump |
| `bt` | Stan BM77: prędkość UART, tryb, liczniki bajtów i pakietów |
| `bt reset [eeprom]` | Reset modułu, normalnie lub w trybie zapisu EEPROM |
| `bt baud <rate>` | Prędkość UART5 (9600…460800, nominalne wartości BM77) |
| `bt send <tekst>` | Wysyła tekst + CR LF do telefonu |
| `bt hex <bajty>` | Surowe bajty hex |
| `bt cmd <op> [parametry]` | Pakiet trybu manual (AA, długość, suma dodawane automatycznie) |
| `bt info` | Read Local Information (wersja, adres BT) |
| `bt mon on\|off` | Podgląd ruchu z modułu na konsoli (domyślnie wyłączony) |
| `bt bridge` | Most konsola ↔ BM77, Ctrl+X kończy |

Procedura szukania przycisków kierownicy: zapłon, `can learn`, potem `can watch` i naciskanie po jednym przycisku.

## Protokół Bluetooth (app\_link, wersja 2)

Telefon i olejarka wymieniają linie tekstu ASCII przez klasyczny Bluetooth SPP (UUID `00001101-0000-1000-8000-00805F9B34FB`). BM77 pracuje jako przezroczysty kanał, więc protokół można testować z dowolnego terminala BT. Implementacja: `Core/Src/app_link.c` (opis w `app_link.h`), po stronie Androida `link/Protocol.kt`.

### Zasady

- Polecenie = jedna linia zakończona CR, LF lub CR LF; maks. 95 znaków, dłuższa linia jest odrzucana w całości.
- Słowa polecenia bez względu na wielkość liter (`status` = `STATUS`); nazwy parametrów jak w `config.c`.
- Odpowiedź = linie zakończone CR LF, zaczynające się od znacznika: `HELLO`, `PRM`, `END`, `STA`, `PID`, `OK`, `ERR`.
- Brak numerów sekwencji i sum kontrolnych: SPP gwarantuje poprawność danych. Odpowiedzi przychodzą w kolejności poleceń, a linie `PID` asynchronicznie.
- Bajty spoza ASCII (np. pakiety trybu manual BM77) są ignorowane.

### Polecenia

| Polecenie | Odpowiedź | Uwagi |
| --- | --- | --- |
| `HELLO` | `HELLO kovoiler 2 <data kompilacji>` | Trzecie słowo = wersja protokołu |
| `PARAMS` | `PRM <nazwa> <wartość> <min> <max> <domyślna> <jednostka>` dla każdego parametru, na końcu `END PARAMS <0\|1>` | Jednostka `-` = brak; `END PARAMS 1` = flash zgodny z RAM |
| `SET <nazwa> <wartość>` | `OK SET <nazwa> <wartość>` / `ERR SET <nazwa> unknown parameter` / `ERR SET <nazwa> value out of range` | Działa od razu, bez zapisu |
| `SAVE` | `OK SAVE` / `ERR SAVE flash write error` | Zapis we flash |
| `DEFAULTS` | `OK DEFAULTS` | Bez zapisu; aplikacja potem wysyła `PARAMS` |
| `STATUS` | Jedna linia `STA klucz=wartość …` | Aplikacja wysyła co 1 s |
| `OBD <pid,pid,…> <ms>` | `OK OBD <liczba> <ms>`, potem linie `PID` | PIDy hex, maks. 16; `ms` = 0 (raz) lub 500…60000 |
| `OBD STOP` | `OK OBD STOP` | Kończy listę uruchomioną przez aplikację |
| `PUMP <liczba>` | `OK PUMP <liczba>` / `ERR PUMP …` | 1…250 impulsów; błąd, gdy pompka zajęta. Zastąpiło `PRIME <ms>` z wersji 1 |
| `PUMP STOP` | `OK PUMP STOP` | Kończy serię |
| `SIM SPEED <km/h\|OFF>` | `OK SIM <on\|off> <on\|off>` | Prędkość 0…255; odpowiedź = stan symulacji prędkości i temperatury |
| `SIM TEMP <C\|OFF>` | jak wyżej | −40…125 °C |
| `SIM OFF` | jak wyżej | Wyłącza obie symulacje |
| inne | `ERR <polecenie> unknown` |  |

### Linia STATUS

Przykład: `STA t=12345 spd=52 spd_age=120 spd_sim=0 tmp=215 tmp_sim=0 bat=138 odo=6285 dist=420 dose=1000 run=1 doses=3 pulse=300 valve=0 pulses=103 left=0 oil=2266 obd_req=100 obd_resp=98 obd_to=2 can=ok saved=1`. Wartość `-` oznacza brak odczytu.

| Klucz | Znaczenie | Jednostka |
| --- | --- | --- |
| `t` | Czas od włączenia | ms |
| `spd`, `spd_age`, `spd_sim` | Prędkość, wiek odczytu, 1 = symulowana | km/h, ms, 0/1 |
| `tmp`, `tmp_sim` | Temperatura olejarki, 1 = symulowana | 0,1 °C, 0/1 |
| `bat` | Akumulator (CAN 0x103) | 0,1 V |
| `odo` | Przebieg (CAN 0x351) | km |
| `dist`, `dose` | Metry od ostatniej dawki, dystans między dawkami | m |
| `run` | 1 = jest świeża prędkość i olejarka liczy dystans | 0/1 |
| `doses` | Dawki od włączenia | szt. |
| `pulse` | Czas impulsu pompki (`pulse_ms`) | ms |
| `valve`, `pulses` | Pompka pod napięciem, impulsy od włączenia (dawki i serie) | 0/1, szt. |
| `left` | Impulsy pozostałe w serii `PUMP` | szt. |
| `oil` | Olej podany od włączenia (`pulses` × `pump_ml_1000p`) | µl |
| `obd_req`, `obd_resp`, `obd_to` | Zapytania o prędkość, odpowiedzi, braki odpowiedzi | szt. |
| `can` | `ok`, `passive` (błędy), `off` (bus-off), `listen` (monitor CAN) | tekst |
| `saved` | 1 = parametry we flash równe aktywnym | 0/1 |

### Linie PID

| Linia | Znaczenie |
| --- | --- |
| `PID 0C 1A F8` | Odpowiedź pozytywna: bajty danych po PID (tu 0x1AF8 / 4 = 1726 rpm); dekoduje aplikacja |
| `PID 5C NR` | Brak odpowiedzi w `obd_timeout_ms` |
| `PID 99 NEG 12` | ECU odmówiło, kod 0x12 = PID nieobsługiwany |

Lista obsługiwanych PIDów: `OBD 00,20,40 0` zwraca mapy bitowe (bit 7 bajtu A = PID+1 … bit 0 bajtu D = PID+32).

### Bezpieczeństwo i czasy

- Pytanie o prędkość dla olejarki ma pierwszeństwo przed PIDami z aplikacji, więc wolny lub nieobsługiwany PID nie wstrzyma smarowania.
- Gdy przez 10 s nie przyjdzie żadna linia od telefonu, firmware sam zatrzymuje cykliczne OBD (telefon zniknął). Aplikacja wysyła `STATUS` co 1 s, co służy też jako sygnał życia.
- Nowe `OBD …` zastępuje poprzednią listę, także uruchomioną z konsoli (`obd fuel_start`).
- Gdy włączony jest monitor CAN (`can on`), `OBD` odpowiada `ERR OBD CAN monitor is on`.

## Aplikacja Android

Aplikacja (Kotlin, Jetpack Compose, Android 8+) ma trzy ekrany i jedno połączenie z olejarką wspólne dla całej aplikacji. Źródła: katalog `android/` w projekcie, pakiet `pl.kovoiler.app`.

### Moduły

| Plik | Rola |
| --- | --- |
| `MainActivity.kt` | Nawigacja (Jazda / Konfiguracja / Serwis), uprawnienia Bluetooth i powiadomień, wybór sparowanego modułu, wygaszanie ekranu |
| `KovoilerApp.kt` | Tworzy jeden `LinkManager` dla całej aplikacji |
| `Prefs.kt` | Ustawienia w telefonie: ostatni moduł, wybrane PIDy, okres OBD, obsługiwane PIDy, ponowne łączenie, ekran, CSV |
| `link/BtTransport.kt` | Gniazdo RFCOMM/SPP; trzy próby otwarcia (standard, insecure, kanał 1); dzielenie na linie |
| `link/Protocol.kt` | Budowanie poleceń i parsowanie odpowiedzi; `OilerStatus` z linii `STA` |
| `link/LinkManager.kt` | Łączenie i ponowne łączenie (3 s, po 5 próbach 10 s), `STATUS` co 1 s, uruchamianie listy OBD, odkrywanie obsługiwanych PIDów, stan dla ekranów |
| `link/LinkService.kt` | Usługa pierwszoplanowa z powiadomieniem; trzyma połączenie przy wygaszonym ekranie |
| `link/CsvLogger.kt` | Zapis przejazdu: wiersz co sekundę, separator `;` |
| `obd/ObdPids.kt` | Katalog 31 PIDów z polskimi nazwami, jednostkami i wzorami; dekoder map obsługiwanych PIDów |
| `ui/DriveScreen.kt`, `ConfigScreen.kt`, `ServiceScreen.kt` | Ekrany |
| `ui/Format.kt`, `Theme.kt` | Formatowanie liczb, wzór dystansu między dawkami (jak w firmware), kolory |

### Przebieg połączenia

1. Użytkownik paruje BM77 w ustawieniach Bluetooth telefonu (jednorazowo).
2. „Połącz” → wybór modułu z listy sparowanych; startuje usługa z powiadomieniem.
3. Po otwarciu gniazda aplikacja wysyła `HELLO`, `PARAMS` i `OBD <wybrane PIDy> <okres>`.
4. Co sekundę `STATUS`; odpowiedzi odświeżają ekrany i ewentualnie CSV.
5. Po zerwaniu połączenia aplikacja łączy się ponownie i powtarza krok 3.

### Ekrany

**Jazda.** Karta „Do następnej dawki” z paskiem postępu i stanem (liczy dystans / pauza / pompka pracuje), kafelki: prędkość, akumulator (kolor ostrzegawczy poniżej 12,5 V), temperatura olejarki, zużyty olej, dawki, przebieg oraz wybrane PIDy. Szary kafelek = brak świeżej wartości, „SYM” = symulacja. Przycisk „Wybierz” otwiera listę PIDów (maks. 16, okres 0,5 / 1 / 2 / 5 s, „Sprawdź obsługiwane”). Przełącznik zapisu CSV.

**Konfiguracja.** Wszystkie parametry pogrupowane, z polskimi opisami i zakresami; dotknięcie otwiera edycję z walidacją. Podsumowanie: co ile metrów impuls i na ile km wystarczy 100 ml oleju. Baner „niezapisane”, przyciski „Zapisz w olejarce”, „Domyślne”, „Odśwież”.

**Serwis.** Seria impulsów pompki z potwierdzeniem i przyciskiem „Zatrzymaj” (zalewanie przewodu, kalibracja), symulacja prędkości i temperatury, diagnostyka (firmware, czas pracy, CAN, liczniki OBD, pompka), ustawienia aplikacji, lista plików CSV z udostępnianiem, terminal protokołu do ręcznych poleceń.

Pliki CSV: `Android/data/pl.kovoiler.app/files/logs/kovoiler_RRRRMMDD_GGMMSS.csv`. Kolumny: czas, uptime, prędkość, temperatura, akumulator, przebieg, metry od dawki, dawki, impulsy pompki, zużyty olej w ml, pompka i po jednej kolumnie na wybrany PID.

## Parametry konfiguracji

Olejarka ma 10 parametrów (`config.c`, wersja zapisu 5; starszy zapis we flash jest pomijany i wracają wartości domyślne). Wszystkie są liczbami całkowitymi; zmienia się je `set` w konsoli, `SET` w protokole albo na ekranie Konfiguracja, a utrwala `save` / `SAVE`.

| Parametr | Znaczenie | Zakres | Domyślnie |
| --- | --- | --- | --- |
| `oil_ml_1000km` | Zużycie oleju na 1000 km | 1…200 ml | 22 ml |
| `min_speed_kmh` | Poniżej tej prędkości dawka czeka | 0…100 km/h | 10 km/h |
| `pump_ml_1000p` | Wydajność pompki na 1000 impulsów (kalibracja) | 1…200 ml | 22 ml |
| `pulse_ms` | Czas impulsu pompki | 20…3000 ms | 300 ms |
| `pause_ms` | Przerwa przed każdym impulsem (powrót tłoczka) | 100…5000 ms | 700 ms |
| `speed_poll_ms` | Okres zapytań o prędkość | 100…10000 ms | 1000 ms |
| `obd_timeout_ms` | Czas oczekiwania na odpowiedź OBD | 100…10000 ms | 1000 ms |
| `temp_period_ms` | Okres pomiaru temperatury | 500…60000 ms | 5000 ms |
| `temp_offset_c` | Korekta wewnętrznego czujnika | −50…50 °C | 0 °C |
| `log_level` | Komunikaty konsoli: 0 błędy, 1 info, 2 debug | 0…2 | 1 |

Jeden impuls to jeden skok tłoczka, więc ilość oleju reguluje się dystansem między impulsami, a nie czasem impulsu ani temperaturą:

```latex
dystans\,[m] = \frac{pump\_ml\_1000p \cdot 1000}{oil\_ml\_1000km}
```

Dla wartości domyślnych daje to impuls co 1000 m, a dla 11 ml/1000 km co 2000 m. Czasy 300 i 700 ms to wartości startowe, jeszcze niezmierzone z tą pompką i olejem 10W50. `pulse_ms` musi wystarczyć na pełny skok przy zimnym oleju.

Kalibracja: zalej przewód, wykonaj `pump 100` i zmierz zebrany olej. Wynik w ml × 10 wpisz jako `pump_ml_1000p`. Zrób to dla 150, 300 i 600 ms i wybierz najkrótszy czas, powyżej którego oleju już nie przybywa, z zapasem.

Dawka startuje, gdy olejarka przejedzie ten dystans przy świeżej prędkości (starszej niż `speed_poll_ms` + `obd_timeout_ms` = pauza) i prędkości co najmniej `min_speed_kmh`.
