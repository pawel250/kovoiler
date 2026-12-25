# Kovoiler – dokumentacja systemu

Stan na 2026-12-20. Wersja edytowalna: https://claude.ai/artifact/FYXJerdxEn2KSF4wz2dmsv

## Przegląd systemu

Kovoiler to olejarka łańcucha do Kove 800X: STM32F105 co `dose_distance_m` metrów jazdy otwiera zawór oleju na czas zależny od temperatury. Prędkość pochodzi z OBD-II przez CAN. Sterować nią można na dwa sposoby: z konsoli tekstowej na UART4 (komputer) albo z aplikacji Android przez Bluetooth (moduł BM77 na UART5).

| Element | Sprzęt / technologia | Rola |
| --- | --- | --- |
| Firmware | STM32F105RB, C, HAL, 24 MHz | Odczyt prędkości, odmierzanie dystansu, sterowanie zaworem, konfiguracja w flash |
| Zawór oleju | PB15, TIM1 one-pulse | Dawka oleju; koniec impulsu sprzętowo, nawet gdy program się zawiesi |
| Magistrala CAN | CAN2 (PB12/PB13), 500 kbit/s | OBD-II (prędkość, inne PIDy) + ramki rozgłoszeniowe motocykla (akumulator, przebieg) |
| Konsola serwisowa | UART4 (PC10/PC11), 1 Mbit/s 8N1 | Terminal na PC: pełna konfiguracja, diagnostyka, monitor CAN, test BM77 |
| Bluetooth | BM77 na UART5 (PC12/PD2), 115200 (realnie 117647) | Przezroczysty SPP do telefonu; protokół `app_link` |
| Aplikacja Android | Kotlin, Jetpack Compose, minSdk 26 | Ekran jazdy, konfiguracja, serwis, zapis CSV |

Olejarka działa samodzielnie. Aplikacja i konsola tylko czytają stan i zmieniają parametry, a smarowanie nie zależy od połączenia z telefonem.

![Telefon i PC sterują olejarką przez dwa porty UART](architektura.png)

Oba kanały, aplikacja przez BM77 i konsola przez USB-UART, trafiają do tego samego firmware; CAN i zawór obsługuje tylko STM32.

## Firmware STM32: moduły

Firmware to jedna pętla główna w `main.c`, która co obieg woła `*_poll()` każdego modułu; przerwania tylko zbierają bajty i ramki do buforów. Watchdog (ok. 2 s) resetuje MCU, gdy pętla stanie.

| Moduł (`Core/Src`) | Co robi |
| --- | --- |
| `main.c` | Start: zawór (PB15 nisko) najpierw, zegar 24 MHz, inicjalizacja modułów, pętla główna |
| `config.c` | 12 parametrów z zakresami i wartościami domyślnymi; get/set po nazwie; zapis w ostatniej stronie flash (magic, wersja, CRC-32); flaga „zapisane” |
| `oiler.c` | Całkuje dystans z prędkości; przy `dose_distance_m` i prędkości ≥ `min_speed_kmh` otwiera zawór; czas impulsu z krzywej wykładniczej temperatury |
| `valve.c` | Zawór na PB15, TIM1 kanał 3N w trybie one-pulse; liczniki otwarć i czasu |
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
| `status` | Prędkość, temperatura, akumulator, przebieg, olejarka, zawór, liczniki OBD, stan CAN |
| `prime <ms>` | Otwarcie zaworu na ms (napełnianie przewodu), maks. `pulse_max_ms` |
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

## Protokół Bluetooth (app\_link, wersja 1)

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
| `HELLO` | `HELLO kovoiler 1 <data kompilacji>` | Trzecie słowo = wersja protokołu |
| `PARAMS` | `PRM <nazwa> <wartość> <min> <max> <domyślna> <jednostka>` dla każdego parametru, na końcu `END PARAMS <0\|1>` | Jednostka `-` = brak; `END PARAMS 1` = flash zgodny z RAM |
| `SET <nazwa> <wartość>` | `OK SET <nazwa> <wartość>` / `ERR SET <nazwa> unknown parameter` / `ERR SET <nazwa> value out of range` | Działa od razu, bez zapisu |
| `SAVE` | `OK SAVE` / `ERR SAVE flash write error` | Zapis we flash |
| `DEFAULTS` | `OK DEFAULTS` | Bez zapisu; aplikacja potem wysyła `PARAMS` |
| `STATUS` | Jedna linia `STA klucz=wartość …` | Aplikacja wysyła co 1 s |
| `OBD <pid,pid,…> <ms>` | `OK OBD <liczba> <ms>`, potem linie `PID` | PIDy hex, maks. 16; `ms` = 0 (raz) lub 500…60000 |
| `OBD STOP` | `OK OBD STOP` | Kończy listę uruchomioną przez aplikację |
| `PRIME <ms>` | `OK PRIME <ms>` / `ERR PRIME …` | 1…`pulse_max_ms`; błąd, gdy zawór już otwarty |
| `SIM SPEED <km/h\|OFF>` | `OK SIM <on\|off> <on\|off>` | Prędkość 0…255; odpowiedź = stan symulacji prędkości i temperatury |
| `SIM TEMP <C\|OFF>` | jak wyżej | −40…125 °C |
| `SIM OFF` | jak wyżej | Wyłącza obie symulacje |
| inne | `ERR <polecenie> unknown` |  |

### Linia STATUS

Przykład: `STA t=12345 spd=52 spd_age=120 spd_sim=0 tmp=215 tmp_sim=0 bat=138 odo=6285 dist=420 dose=1000 run=1 doses=3 last=500 pulse=480 valve=0 pulses=3 open_ms=1500 obd_req=100 obd_resp=98 obd_to=2 can=ok saved=1`. Wartość `-` oznacza brak odczytu.

| Klucz | Znaczenie | Jednostka |
| --- | --- | --- |
| `t` | Czas od włączenia | ms |
| `spd`, `spd_age`, `spd_sim` | Prędkość, wiek odczytu, 1 = symulowana | km/h, ms, 0/1 |
| `tmp`, `tmp_sim` | Temperatura olejarki, 1 = symulowana | 0,1 °C, 0/1 |
| `bat` | Akumulator (CAN 0x103) | 0,1 V |
| `odo` | Przebieg (CAN 0x351) | km |
| `dist`, `dose` | Metry od ostatniej dawki, dystans między dawkami | m |
| `run` | 1 = jest świeża prędkość i olejarka liczy dystans | 0/1 |
| `doses`, `last` | Dawki od włączenia, długość ostatniej | szt., ms |
| `pulse` | Czas dawki przy obecnej temperaturze | ms |
| `valve`, `pulses`, `open_ms` | Zawór otwarty, liczba otwarć, łączny czas | 0/1, szt., ms |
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
| `ui/Format.kt`, `Theme.kt` | Formatowanie liczb, wzór czasu impulsu (jak w firmware), kolory |

### Przebieg połączenia

1. Użytkownik paruje BM77 w ustawieniach Bluetooth telefonu (jednorazowo).
2. „Połącz” → wybór modułu z listy sparowanych; startuje usługa z powiadomieniem.
3. Po otwarciu gniazda aplikacja wysyła `HELLO`, `PARAMS` i `OBD <wybrane PIDy> <okres>`.
4. Co sekundę `STATUS`; odpowiedzi odświeżają ekrany i ewentualnie CSV.
5. Po zerwaniu połączenia aplikacja łączy się ponownie i powtarza krok 3.

### Ekrany

**Jazda.** Karta „Do następnej dawki” z paskiem postępu i stanem (liczy dystans / pauza / zawór otwarty), kafelki: prędkość, akumulator (kolor ostrzegawczy poniżej 12,5 V), temperatura olejarki, impuls teraz, dawki, przebieg oraz wybrane PIDy. Szary kafelek = brak świeżej wartości, „SYM” = symulacja. Przycisk „Wybierz” otwiera listę PIDów (maks. 16, okres 0,5 / 1 / 2 / 5 s, „Sprawdź obsługiwane”). Przełącznik zapisu CSV.

**Konfiguracja.** Wszystkie parametry pogrupowane, z polskimi opisami i zakresami; dotknięcie otwiera edycję z walidacją. Wykres czasu impulsu od temperatury z bieżącym punktem. Baner „niezapisane”, przyciski „Zapisz w olejarce”, „Domyślne”, „Odśwież”.

**Serwis.** Otwarcie zaworu na zadany czas (z potwierdzeniem), symulacja prędkości i temperatury, diagnostyka (firmware, czas pracy, CAN, liczniki OBD, zawór), ustawienia aplikacji, lista plików CSV z udostępnianiem, terminal protokołu do ręcznych poleceń.

Pliki CSV: `Android/data/pl.kovoiler.app/files/logs/kovoiler_RRRRMMDD_GGMMSS.csv`. Kolumny: czas, uptime, prędkość, temperatura, akumulator, przebieg, metry od dawki, dawki, ostatni impuls, impuls teraz, zawór i po jednej kolumnie na wybrany PID.

## Parametry konfiguracji

Olejarka ma 12 parametrów (`config.c`, wersja zapisu 4). Wszystkie są liczbami całkowitymi; zmienia się je `set` w konsoli, `SET` w protokole albo na ekranie Konfiguracja, a utrwala `save` / `SAVE`.

| Parametr | Znaczenie | Zakres | Domyślnie |
| --- | --- | --- | --- |
| `dose_distance_m` | Dystans między dawkami | 100…50000 m | 1000 m |
| `min_speed_kmh` | Poniżej tej prędkości dawka czeka | 0…100 km/h | 10 km/h |
| `temp_cold_c` | Temperatura „zimno” | −40…50 °C | 0 °C |
| `pulse_cold_ms` | Impuls przy zimnie | 10…10000 ms | 2000 ms |
| `temp_hot_c` | Temperatura „ciepło” | −40…80 °C | 40 °C |
| `pulse_hot_ms` | Impuls przy cieple | 10…10000 ms | 125 ms |
| `pulse_max_ms` | Limit każdego otwarcia, także `prime` | 10…10000 ms | 3000 ms |
| `speed_poll_ms` | Okres zapytań o prędkość | 100…10000 ms | 1000 ms |
| `obd_timeout_ms` | Czas oczekiwania na odpowiedź OBD | 100…10000 ms | 1000 ms |
| `temp_period_ms` | Okres pomiaru temperatury | 500…60000 ms | 5000 ms |
| `temp_offset_c` | Korekta wewnętrznego czujnika | −50…50 °C | 0 °C |
| `log_level` | Komunikaty konsoli: 0 błędy, 1 info, 2 debug | 0…2 | 1 |

Czas impulsu między `temp_cold_c` a `temp_hot_c` biegnie po krzywej wykładniczej (jak lepkość oleju), poza tym zakresem jest stały, zawsze ograniczony do 1…`pulse_max_ms`. Bez odczytu temperatury olejarka używa `pulse_cold_ms`:

```latex
t_{imp}(T) = t_{zimno} \cdot \left(\frac{t_{cieplo}}{t_{zimno}}\right)^{\frac{T - T_{zimno}}{T_{cieplo} - T_{zimno}}}
```

Dla wartości domyślnych daje to 2000 ms przy 0 °C, 500 ms przy 20 °C i 125 ms od 40 °C wzwyż. Dawka startuje, gdy olejarka przejedzie `dose_distance_m` przy świeżej prędkości (starszej niż `speed_poll_ms` + `obd_timeout_ms` = pauza) i prędkości co najmniej `min_speed_kmh`.
