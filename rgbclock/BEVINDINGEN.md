# Bevindingen RgbClock

Datum: 30 december 2026

**Status:** gebaseerd op het lezen van de broncode. Tijden zijn berekend uit de code, niet gemeten. De fixes voor 1, 2, 3A, 3B en 3C zijn op de pc getest, maar **nog niet op het toestel**. Regelnummers verwijzen naar de code van vóór die fixes.

## Stand van zaken

| Punt | Status |
|---|---|
| `LCDisplay` weer inschakelen | opgelost in `f3ecd51` |
| 1: `eraseRDS` wist te weinig tekens | opgelost in `f3ecd51` |
| 3B: radio start niet meer na snooze en uit | opgelost |
| 3A: blokkering via het display, watchdog per thread | opgelost |
| 3C: uit en snooze tijdens editeren | opgelost |
| 2: lijst verspringt (verloren schermupdate) | opgelost |
| 1: tekenen zonder mutex | opgelost: alleen de displaythread tekent nog |
| 3D: volumethread | opgelost |
| 5: buildomgeving | opgelost, zie `bootstrap` |
| 1: displaysnelheid, voorstel 1 en 2 | opgelost, nog te bevestigen op het toestel |
| 3D: lamp | opgelost |
| 4: klok of lamp die wegvalt | opgelost, nog te bevestigen op het toestel |

### Extra gevonden en opgelost

- **Alle alarmen geblokkeerd** als een klok wegviel terwijl ze in de alarmlijst zat. De editeermodus wordt nu vrijgegeven.
- **Storing op de bus tijdens een aanraking** telde als loslaten, en kon een extra toetsdruk geven.
- **Relais:** beide klokken stuurden ze aan zonder mutex.
- **Verkeerd uur in zeldzame gevallen.** De displays en de alarmcontrole deelden via `localtime` hetzelfde geheugen. Ze gebruiken nu elk hun eigen kopie (`localtime_r`).
- **Snooze werkte niet na 9 minuten alarm.** De teller werd pas na het uitzetten van de radio op 0 gezet. De alarmthread kon intussen denken dat de snoozetijd al om was, en het alarm meteen herstarten.
- **Radio bleef intern aan na een alarm terwijl hij al speelde.** `pwrOn` telde dan dubbel, `pwrOff` maar één keer.
- **Klok die wegvalt terwijl haar radio speelt:** haar display bleef aangemeld bij de DAB-ontvanger, met kans op een crash.

### Versie op het toestel

`/home/pi/RgbClock` (2094452 bytes, 20 juni 2021 11:50) is vrijwel zeker `f55b54f` plus de fix die nu in `585362b` zit. Die fix was nooit gecommit en stond alleen in de SVN-werkmap `~/bugfixalarm` op de Ubuntu-pc `koen-Ubie`. Daar staat een build van dezelfde grootte, zes minuten ouder. Een checksum is niet vergeleken.

`master` bevat deze fix en is met `LCDisplay` functioneel gelijkwaardig aan die versie.

## Opbouw

RgbClock is een C++-applicatie voor Linux op de Raspberry Pi. Ze bestaat uit `RgbLib`, `RgbApp` en `RgbTest`. Via I2C stuurt ze onder meer toetsenbord, versterker, verlichting en display aan, en via SPI de DAB-tuner.

De map `LcdDriver` en de klasse `FastLCDisplay` horen bij een ontwerp met een ATmega328 als displaydriver. De huidige hardware gebruikt ze niet. Het Eagle-ontwerp, nog zonder gerouteerde print, staat op de branch `atmega-display-driver`.

De rest van dit document gaat uit van `LCDisplay`.

## 1. Display trager dan nodig

`LCDisplay` houdt een kopie van het scherm bij en stuurt alleen gewijzigde woorden van 16 pixels. Dat is goed. De tijd gaat verloren op twee plaatsen.

| Oorzaak | Plaats |
|---|---|
| Elke displaybyte kost 2 aparte I2C-berichten van samen 6 bytes | [LCDisplay.cpp:379](RgbLib/src/lib/LCDisplay.cpp#L379) |
| Elke tekst en rechthoek wordt meteen verstuurd. De lijst wordt eerst zichtbaar gewist en daarna opnieuw getekend, dus veel gaat dubbel over de bus | [ClockDisplay.cpp:678](RgbLib/src/lib/ClockDisplay.cpp#L678) |

Berekend voor een volledig scherm op 100 kHz (de gebruikelijke standaardsnelheid op de Pi): 704 displaybytes, ongeveer 1470 I2C-berichten, ongeveer 0,4 seconde. Wissen en hertekenen van de alarmlijst kan dus tot ongeveer 0,8 seconde duren.

### Resultaat

Voorstel 1 en 2 hieronder zijn uitgevoerd. Gemeten met een gesimuleerd display, bustijd op 100 kHz:

| | Voor | Na |
|---|---|---|
| Volledig scherm | 1471 berichten, 397 ms | 32 berichten, 144 ms |
| Bladeren in de alarmlijst | 2990 berichten, 807 ms | 21 berichten, 30 ms |

Toont het display rommel, start dan met `-lcdburst=false`. Dan gaan de bytes weer een voor een over de bus.

### Voorstel

1. **Eén keer versturen per schermupdate.** Eerst alles in het geheugen tekenen, dan vergelijken met wat het laatst verstuurd is, en alleen het verschil sturen. Scheelt tot de helft en neemt het flikkeren weg.
2. **Displaybytes bundelen in één I2C-bericht.** De registers wijzen op een MCP23017. In de ingestelde modus (`IOCON = 0x20`) wisselt die na elke byte tussen poort A en B. Data en stuursignaal kunnen dan achter elkaar: 2 bytes per displaybyte in plaats van 6, dus ongeveer 3 keer sneller.
3. **I2C op 400 kHz: niet doen.** De bedrading is te lang; de bus blijft op 100 kHz.

Punten 1 en 2 samen brengen de lijst naar schatting van maximaal 0,8 naar ongeveer 0,15 seconde. Punt 2 moet op de hardware bevestigd worden.

### Andere displayfouten

- `drawSignal` en `drawNTPState` tekenen en versturen zonder `mDisplayMutex` ([LCDisplay.cpp:178](RgbLib/src/lib/LCDisplay.cpp#L178)). Schrijft de toetsenbordthread tegelijk, dan kan het beeld verminkt raken.
- **Opgelost in `f3ecd51`:** `eraseRDS` wiste maar 3 van de 7 tekens van de zendernaam en 2 van de 26 van de tekst, waardoor tekst bleef staan na het uitzetten van de radio.

## 2. Alarmlijst verspringt soms 2 lijnen

**Oorzaak:** een verloren schermupdate in [ClockDisplay.cpp:964](RgbLib/src/lib/ClockDisplay.cpp#L964).

```cpp
if (mUpdateEditDisplay)
{
    updateEditDisplay();         // duurt lang
    mUpdateEditDisplay = false;  // wist ook een toets die intussen kwam
}
```

Een toets tijdens het tekenen verhoogt de index, maar het scherm wordt niet hertekend. Bij de volgende toets lijkt de lijst 2 lijnen te springen.

**Oplossing:** de vlag wissen vóór het tekenen.

```cpp
if (mUpdateEditDisplay.exchange(false))
{
    updateEditDisplay();
}
```

Ontdenderen in software is niet nodig: de touchchip (MPR121) filtert zelf.

## 3. Vastlopen bij alarm uitzetten

Zonder logs staat niet vast welke van deze oorzaken is opgetreden.

De code voor uitzetten bevat met `LCDisplay` geen deadlock die altijd optreedt. **B leek de meest waarschijnlijke verklaring**, omdat snooze en daarna uit genoeg was om die fout te krijgen. Voor B zit de belangrijkste fix al in de versie op het toestel. Treedt het probleem daar nog op, kijk dan eerst naar A en C.

| | Wat je ziet |
|---|---|
| A | Klok op het scherm bevriest, toetsen reageren niet meer |
| B | Klok loopt door, radio blijft stil |
| C | Alarm blijft rinkelen, uit en snooze doen niets |

### A. Blokkering via het display

1. `drawRDS` en `drawVolume` houden `mRadioInfoMutex` vast terwijl ze naar het display schrijven ([ClockDisplay.cpp:808](RgbLib/src/lib/ClockDisplay.cpp#L808)).
2. `Radio::pwrOff()` houdt `mRadioMutex` vast en wacht via `radioStateUpdate` op `mRadioInfoMutex` ([Radio.cpp:149](RgbLib/src/lib/Radio.cpp#L149)).
3. Een nieuwe druk op de linkertoets wacht op `mRadioMutex`. Dan wacht ook de toetsenbordthread.

Normaal duurt dit hooguit even. Loopt de I2C-bus vast, dan wordt elk bericht tot 4 keer geprobeerd en kan het zo lang duren dat alles lijkt te hangen. In de log staan dan veel regels met `Retry (address: ...`.

De watchdog ziet een vastgelopen toetsenbordthread niet. Beide toetsenbordthreads gebruiken dezelfde sleutel (`this`), waardoor de leesthread zich ook voor de andere meldt ([Keyboard.cpp:383](RgbLib/src/lib/Keyboard.cpp#L383)).

**Oplossing:** gegevens kopiëren en de mutex vrijgeven vóór het tekenen, en een eigen watchdogmelding per thread.

### B. Radio start niet meer

**Opgelost.** Een eerste deel zat in `585362b`.

`Radio::pwrOff()` controleert niet of de radio al uit is. Bij snooze en daarna uit wordt hij twee keer uitgevoerd. `mPowerCounter` zakte dan naar -1 ([DABReceiver.cpp:118](RgbLib/src/lib/DABReceiver.cpp#L118)), waarna de DAB-ontvanger niet meer startte en ook het volgende alarm stil was. De teller gaat nu nooit meer onder 0.

Met meerdere klokken telde een dubbele `pwrOff()` van de ene klok nog altijd dubbel. De radio van een andere klok kon daardoor stilvallen.

**Oplossing:** in `Radio::pwrOff()` niets doen als de radio al uit is, met die controle binnen de mutex.

### C. Uit en snooze genegeerd tijdens editeren

`AlarmManager` verwerkt niets zolang `mCurrentEditor` is ingevuld ([AlarmManager.cpp:363](RgbLib/src/AlarmManager.cpp#L363)). Met meerdere klokken blijft een alarm rinkelen zolang een andere klok in editeermodus staat.

Door een zeldzame race bij het verlaten van de editeermodus kan `mCurrentEditor` ingevuld blijven. Dan gaan ook nieuwe alarmen niet meer af.

**Oplossing:** uit en snooze altijd verwerken, en de editeermodus alleen bij het openen claimen, niet bij elke `editAlarms()`-oproep.

### D. Zeldzamere deadlocks

- **Opgelost:** **lamp aan- of afmelden terwijl een alarm start:** drie threads kunnen in een kring wachten op `mLightMutex`, `mKeyboardObserversMutex` en `mAlarmsMutex`.
- **Opgelost:** **nieuw alarm met langzaam stijgend volume terwijl de vorige volumethread nog loopt:** `pwrOn` wacht met `mRadioMutex` vast op die thread, die zelf `mRadioMutex` nodig kan hebben.

## 4. Andere fouten

**Alle drie opgelost.** Een klok wordt nu pas verwijderd als ze langer dan 2 seconden onbereikbaar is, of als haar touchchip zijn instellingen kwijt is (stroom weggevallen). Ze wordt daarna vanzelf opnieuw aangemaakt. Valt een klok echt weg tijdens een alarm, dan start dat alarm niet opnieuw als ze terugkomt.

- **Klok valt weg na één leesfout:** `mAttached` wordt nooit opnieuw `true` ([Keyboard.cpp:280](RgbLib/src/lib/Keyboard.cpp#L280)). Als de leespoging inclusief herhalingen mislukt, wordt de klok verwijderd.
- **Ongeldige iterator:** na `erase(unit_it)` volgt nog `unit_it++` ([main.cpp:328](RgbApp/src/main.cpp#L328)). Hetzelfde gebeurt bij de lampen op regel 349.
- **Alarmthread niet gestopt:** de destructor van `AlarmClock` stopt `mAlarmMaintenanceThread` niet.

## 5. Buildomgeving op de andere pc

**Achterhaald:** `./bootstrap` bouwt nu alles met een gedownloade musl-toolchain. De mappen hieronder zijn niet meer nodig.

Op `koen-Ubie` staat in `~/bugfixalarm/rgbclock` de omgeving waarmee in 2021 gebouwd is: `toolchain/cross-pi-gcc-6.3.0-0`, `libraries/sysroot-arm` en `libraries/buildlibs`. Die mappen staan niet in Git. Bewaar ze en gebruik ze bij voorkeur als vertrekpunt.

De build van `master` is nog niet geprobeerd. Dit valt op in de scripts:

| Aandachtspunt | Plaats |
|---|---|
| Linux nodig (native, VM of WSL) | hele project |
| Drie verschillende toolchains: 4.9 in de map `toolchain`, 6.3.1 wordt gedownload, maar `cross-pi-gcc-6.3.0-0` wordt gebruikt | [bootstrap:10](bootstrap#L10), [toolchain-arm.cmake:11](build-arm/toolchain-arm.cmake#L11), [build:45](libraries/build#L45) |
| `cd libraries` gebeurt vanuit de map `toolchain` en mislukt; moet `cd $cwd/libraries` zijn | [bootstrap:14](bootstrap#L14) |
| Vast pad `/home/qbus/hcb/...` van een andere pc | [toolchain-arm.cmake:17](libraries/toolchain-arm.cmake#L17) |
| ARM-build kopieert `RgbTest` met `scp` naar `pi@motioncam.lan` en faalt als die niet bereikbaar is | [RgbTest/CMakeLists.txt:16](RgbTest/CMakeLists.txt#L16) |
| CMake 4 weigert de oude `cmake_minimum_required`; gebruik CMake 3.x of pas de versie aan | [CMakeLists.txt:1](CMakeLists.txt#L1) |
| Geen CMake-bestand definieert `HOSTBUILD`, dus ook de x86-build opent de echte I2C-bus | [I2C.cpp:46](RgbLib/src/lib/I2C.cpp#L46) |

Bibliotheken die het script ophaalt: gflags 2.2.2, glog 0.4.0, googletest 1.10.0 en jsoncpp 1.9.6.

### Stappen

1. Raspberry Pi-model en OS-versie noteren. Die bepalen de toolchain: een Pi 1 of Zero heeft ARMv6-code nodig, en de glibc van de toolchain mag niet nieuwer zijn dan die op de Pi.
2. Linux-omgeving opzetten met `git`, `cmake` 3.x, `make` en `g++`.
3. Eén toolchain kiezen en alle paden daarop afstemmen.
4. `bootstrap` herstellen en de `scp`-stap optioneel maken.
5. Eerst de x86-build en `RgbTest` laten slagen, daarna de ARM-build.
6. Een back-up maken van het programma op de Pi en deze versie daar testen, als vertrekpunt voor de verdere fixes. Test zeker: alarm, snooze, uit, en daarna een nieuw alarm met geluid.

`settings.json` en de map `firmware` (DAB-images) staan niet in deze projectmap. Neem ze over van het toestel.

## 6. Volgorde van de fixes

1. ~~`LCDisplay` weer inschakelen~~ (gedaan)
2. ~~3B: resterende controle in `Radio::pwrOff()`~~ (gedaan)
3. ~~3A: blokkering via het display, plus de watchdog~~ (gedaan)
4. ~~3C: uit en snooze tijdens editeren~~ (gedaan)
5. ~~2: verspringen van de lijst~~ (gedaan)
6. ~~1: displaysnelheid~~ (gedaan)
7. ~~3D: deadlocks~~ (gedaan)
8. ~~4: overige fouten~~ (gedaan)
