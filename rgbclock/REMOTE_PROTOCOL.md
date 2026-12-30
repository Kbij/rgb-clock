# RgbClock bedienen vanaf een Android-app

Dit document beschrijft hoe een app met de RgbClock praat, en wat de app moet doen als de wifi hapert. Het is bedoeld voor wie de Android-app bouwt. De kant van de klok is klaar: [RemoteServer.cpp](RgbLib/src/RemoteServer.cpp) (verbinding) en [RemoteControl.cpp](RgbLib/src/RemoteControl.cpp) (opdrachten). Een werkend voorbeeld van een client staat in [tools/remote_client.py](tools/remote_client.py).

## 1. Wat de app moet kunnen

Eén RgbClock (een Raspberry Pi) stuurt een of meer **units** aan: klokken met elk een display, toetsen, een radio en soms een lamp. Alle units delen één lijst met alarmen en één DAB-zender.

1. **Alarmen:** tonen, toevoegen, wijzigen, aan- en uitzetten, verwijderen.
2. **Afgaand alarm:** snooze en uit.
3. **Per unit:** radio aan/uit en volume, lamp aan/uit en helderheid. Tonen van zender, radiotekst en ontvangst.
4. **Instellingen:** adres, poort en wachtwoord van de klok, met een knop om de verbinding te testen.
5. **Verbinding:** altijd zichtbaar of de app verbonden is, en hoe oud de getoonde gegevens zijn als dat niet zo is.

De zender kiezen, de kleur van de lamp en een alarm testen kunnen niet via dit protocol.

De alarmen gaan af op de klok zelf. De app en de wifi zijn daar niet voor nodig.

## 2. Klok instellen

In `settings.xml`, binnen `<settings>`:

```xml
<remote_port>5577</remote_port>
<remote_password>minstens-12-tekens</remote_password>
```

- Zonder `remote_password`, of met minder dan 12 tekens, staat de bediening op afstand uit.
- `remote_port` mag weg; 5577 is de standaard.
- Neem een lang willekeurig wachtwoord, bijvoorbeeld van `openssl rand -hex 16`.
- Herstart de klok na een wijziging.

De klok automatisch vinden kan met mDNS (Android: `NsdManager`), service `_rgbclock._tcp`. Daarvoor moet op de Pi `avahi-daemon` draaien, met [dit bestand](../linux/Stretch/etc/avahi/services/rgbclock.service) in `/etc/avahi/services/`. De klok luistert **alleen op IPv4**: negeer IPv6-adressen, ook als `rgbclock.local` er een oplevert. mDNS werkt niet op elk netwerk. **De app moet dus altijd ook een adres laten intikken**, en het laatst werkende adres onthouden.

## 3. Verbinding

TCP, één blijvende verbinding zolang de app zichtbaar is. Alles is UTF-8 tekst, **één bericht per regel**, afgesloten met `\n`. Maximaal 16 kB per regel naar de klok, en 512 bytes voor het aanmelden. Regels van de klok kunnen langer zijn. Eén `read` kan een half bericht of meerdere berichten bevatten.

### Aanmelden

`HMAC(sleutel, tekst)` is HMAC-SHA256. `hex` is in kleine letters.

1. De klok stuurt:
   ```json
   {"type":"hello","protocol":1,"nonce":"000102030405060708090a0b0c0d0e0f"}
   ```
   Is `protocol` niet 1, meld dan dat de app en de klok niet bij elkaar passen.
2. De app maakt een eigen `nonce`: 16 willekeurige bytes (`SecureRandom`) als hex, **nieuw voor elke verbinding**. En `beide`, letterlijk met dubbele punten:
   ```
   beide = ":" + nonce van de klok + ":" + nonce van de app + ":" + clientId
   ```
   De app stuurt:
   ```json
   {"type":"login","clientId":"phone-1","nonce":"f0f1...","mac":"hex(HMAC(wachtwoord, "client" + beide))"}
   ```
   `clientId` is een vaste, unieke naam per installatie: 1 tot 64 letters, cijfers of `-`. Maak bij de eerste start een UUID. Meldt dezelfde `clientId` zich opnieuw aan, dan sluit de klok de vorige verbinding.
3. De klok stuurt:
   ```json
   {"type":"welcome","mac":"hex(HMAC(wachtwoord, "server" + beide))"}
   ```
   **De app moet deze `mac` controleren.** Klopt die niet, dan is dit niet de echte klok: verbreek de verbinding.
4. Beide berekenen de sessiesleutel, 32 **binaire** bytes (geen hex):
   ```
   sessie = HMAC(wachtwoord, "session" + beide)
   ```

Aanmelden moet binnen 10 seconden.

### Berichten na het aanmelden

Elke regel, in beide richtingen, is:

```
<64 tekens hex mac> <JSON>
```

```
mac = hex(HMAC(sessie, richting + nummer + ":" + JSON))
```

- `richting` is `C` van de app naar de klok, en `S` van de klok naar de app.
- `nummer` is een teller per richting, decimaal. Hij begint bij 0 en gaat met elk bericht 1 omhoog. Hij wordt niet meegestuurd.
- De `mac` gaat over **precies de bytes** op de lijn. Controleer hem dus voordat je de JSON verwerkt, en zet de JSON niet eerst om.

Klopt een `mac` niet, verbreek dan de verbinding en begin opnieuw. De klok doet dat ook.

### Testwaarden

Maak hier een unittest van. Wachtwoord `correct-horse-battery`, nonce klok `000102030405060708090a0b0c0d0e0f`, nonce app `f0f1f2f3f4f5f6f7f8f9fafbfcfdfeff`, clientId `phone-1`:

| | Hex |
|---|---|
| `mac` in `login` | `dd7111f78d1000c6045962a181c0467204f5b1f9419a1165ddb188e837f81165` |
| `mac` in `welcome` | `dde0f1a6e8824f7372b0e15ed52c0f80b2d8632d44fb181a0c76971f3f019d9a` |
| `sessie` | `cec568661afab1dfdd74eb6a927bce8804372fe71e5d636adbb406b0b25448d3` |
| Eerste bericht, `{"id":1,"cmd":"ping"}` | `4c2a745c5b7f4f3232c75fa9baf5244f7a0d2ee676de1b3b4d9dc726d82dfe4d` |

### Fouten in de verbinding

De klok kan een regel **zonder mac** sturen en daarna de verbinding sluiten. Zo'n regel begint met `{`:

```json
{"type":"error","code":"wrong_password"}
```

| `code` | Betekenis | App |
|---|---|---|
| `wrong_password` | Wachtwoord klopt niet | Vraag het wachtwoord. **Niet** automatisch opnieuw proberen |
| `invalid_login` | Login ontbreekt of heeft een verkeerde vorm | Fout in de app |
| `invalid_mac` | Verkeerde mac of teller | Opnieuw verbinden |
| `line_too_long` | Regel te lang | Fout in de app |

Deze regel is niet beveiligd. Gebruik hem alleen om te tonen wat er mis is. Na het aanmelden telt elke regel zonder geldige mac gewoon als een verbroken verbinding.

### Wat de beveiliging wel en niet doet

Zonder wachtwoord kan niemand iets bedienen, en berichten kunnen niet worden gewijzigd of herhaald. Het wachtwoord gaat nooit over de lijn. De inhoud is **niet versleuteld**: wie op hetzelfde netwerk meeluistert, kan de alarmtijden lezen en een zwak wachtwoord proberen te raden. Zet de poort dus niet open naar het internet; gebruik daarvoor een VPN.

## 4. Berichten

### Toestand

De klok stuurt dit bericht meteen na het aanmelden, en daarna uit zichzelf bij elke wijziging (hooguit 2 keer per seconde). Het bevat altijd **alles**. Vervang dus de hele toestand in de app; er is niets samen te voegen.

```json
{"type":"state","state":{
  "alarmsLocked":false,
  "alarms":[
    {"id":"cfce166dcb5168c489ed422974e163b5","enabled":true,"unit":"","hour":6,"minute":59,
     "type":"weekly","days":["mon","tue","wed","thu","fri"],"volume":50}
  ],
  "units":[
    {"name":"Koen","connected":true,"alarmState":"normal","nextAlarm":"06:59",
     "radio":{"on":true,"volume":20,"station":"StuBru","text":"Artiest - Titel","signal":80},
     "light":{"on":false,"brightness":37}},
    {"name":"Unit1","connected":false,"alarmState":"normal","nextAlarm":null,"radio":null,"light":null}
  ]}}
```

| Veld | Betekenis |
|---|---|
| `alarmsLocked` | Iemand wijzigt de alarmen met de toetsen van een klok. De app kan ze nu niet wijzigen. Eindigt vanzelf, uiterlijk 1 minuut na de laatste toets |
| `connected` | `false`: unit niet aangesloten. `radio` en `light` zijn dan `null` |
| `alarmState` | `normal`, `ringing` of `snooze` |
| `nextAlarm` | Eerstvolgend alarm van deze unit, `HH:MM`, of `null`. Kijkt minder dan een dag vooruit |
| `radio.volume` | 1 tot 99. Radio uit: het volume voor de volgende keer |
| `radio.station`, `radio.text` | Leeg als de radio uit is. Tijdens het zoeken: `Tune...` / `Search Station`. Zonder ontvangst: leeg / `No reception, retrying` |
| `radio.signal` | Ontvangst, 0 tot 100 |
| `light` | `null` als de unit geen lamp heeft |
| `light.brightness` | 1 tot 100. Loopt mee tijdens het langzaam aangaan. Lamp uit: de helderheid voor de volgende keer |

Negeer onbekende velden en onbekende berichttypes, dan blijft de app werken met een nieuwere klok.

### Alarm

| Veld | Waarde |
|---|---|
| `id` | Vaste naam, 1 tot 64 letters, cijfers of `-` |
| `enabled` | Aan of uit |
| `unit` | Naam van een unit, of `""` voor alle units |
| `hour`, `minute` | 0-23 en 0-59, lokale tijd van de klok |
| `type` | `weekly`: elke week op `days`, volume stijgt langzaam in 5 minuten. `once_smooth`: één keer, volume stijgt langzaam. `once_loud`: één keer, meteen op volume |
| `days` | Lijst met `sun mon tue wed thu fri sat`. Alleen voor `weekly`. Leeg: gaat nooit af, waarschuw de gebruiker |
| `volume` | 1 tot 99. Een alarm dat op de klok zelf is gemaakt kan 0 hebben: dan wordt het laatste volume van de radio gebruikt |

Een eenmalig alarm gaat af op de eerstvolgende keer dat het zo laat is, vandaag of morgen. Daarna wordt het `enabled: false`, maar het blijft in de lijst staan. Heeft de unit een lamp, dan gaat die mee aan.

### Opdrachten

```json
{"id":12,"cmd":"radio.set","args":{"unit":"Koen","volume":25}}
```

`id` kiest de app; het komt terug in het antwoord. Tussen de vraag en het antwoord kunnen `state`-berichten komen.

```json
{"type":"response","id":12,"ok":true,"result":{}}
{"type":"response","id":12,"ok":false,"error":{"code":"busy","message":"The alarms are being edited on a clock"}}
```

| `cmd` | `args` | Opmerking |
|---|---|---|
| `ping` | | `result`: `time` (lokale tijd van de klok) en `version` |
| `state.get` | | `result` is hetzelfde als `state` hierboven. Meestal niet nodig |
| `alarm.add` | `id`, `hour`, `minute`, `type` verplicht; andere velden mogen | De **app** kiest het `id`: een nieuwe UUID. Standaard: `enabled` true, alle units, geen dagen, volume 40. Bestaat het `id` al, dan wordt dat alarm vervangen |
| `alarm.update` | `id` en de velden die wijzigen | Andere velden blijven zoals ze zijn |
| `alarm.delete` | `id` | Ook `ok` als het al weg is |
| `alarm.snooze` | | 9 minuten, voor alle units. Doet niets als er geen alarm is |
| `alarm.stop` | | Voor alle units, ook tijdens snooze. Doet niets als er geen alarm is |
| `radio.set` | `unit`, en `on` en/of `volume` (1-99) | Gaat na 60 minuten vanzelf uit |
| `light.set` | `unit`, en `on` en/of `brightness` (1-100) | Gaat na 60 minuten vanzelf uit |

`ok` betekent dat de klok de opdracht heeft aanvaard. Alarmen zijn dan ook opgeslagen. `alarm.stop` en `alarm.snooze` werken pas na enkele seconden: toon "bezig" tot `alarmState` wijzigt.

| `error.code` | Betekenis |
|---|---|
| `busy` | Alarmen worden op een klok gewijzigd. Bewaar de invoer en laat de gebruiker later opnieuw proberen |
| `not_found` | Alarm bestaat niet meer, bijvoorbeeld op de klok verwijderd |
| `unit_not_connected`, `unknown_unit`, `no_light` | Unit niet aangesloten, onbekend, of zonder lamp |
| `alarm_active` | Radio aan of uit kan niet tijdens een alarm of snooze. Volume wel |
| `save_failed` | Niet opgeslagen, er is niets gewijzigd |
| `too_many_alarms` | Maximaal 50 alarmen |
| `invalid_argument`, `invalid_request`, `unknown_command`, `internal` | Fout in de app of de klok. Toon `message` |

## 5. Slechte wifi

De wifi van de Pi valt soms weg **zonder dat TCP iets meldt**. Volg daarom deze regels.

1. **Ping:** stuur elke 10 seconden een `ping`. De klok sluit een verbinding na 30 seconden zonder bericht van de app.
2. **Geen antwoord binnen 10 seconden** op een ping of opdracht: sluit de socket en verbind opnieuw. Wacht niet op een fout van TCP.
3. **Opnieuw verbinden:** meteen, en daarna met een wachttijd van 1, 2, 4, 8, 16 en verder 30 seconden, met wat willekeur. Zet de wachttijd terug na een geslaagde aanmelding. Probeer ook meteen als Android meldt dat er weer wifi is, of als de gebruiker de app opent. Verbinden zelf: maximaal 5 seconden wachten.
4. **Antwoord kwijt:** de app weet dan niet of de opdracht is uitgevoerd. Elke opdracht mag veilig twee keer worden verstuurd. Stuur hem na het verbinden opnieuw, met **hetzelfde alarm-`id`** bij `alarm.add`.
5. **Niet te laat:** herhaal een opdracht voor radio, lamp, snooze of uit alleen als hij minder dan 10 seconden oud is. Anders gaat 's nachts opeens de radio aan. Toon anders dat hij mislukt is. Een alarmwijziging mag langer blijven wachten, zolang de gebruiker ziet dat ze nog niet is opgeslagen.
6. **Schuifregelaars:** stuur maximaal 5 keer per seconde en alleen de laatste waarde, en altijd de eindwaarde. Negeer `volume` en `brightness` uit `state` zolang de gebruiker schuift, en tot het antwoord op de laatste waarde er is.
7. **Geen verbinding:** blijf de laatste toestand tonen, duidelijk als verouderd en niet te bedienen.
8. **App naar de achtergrond:** sluit de verbinding. Bij het openen opnieuw verbinden.

## 6. Android

- Kotlin met coroutines. Eén klasse beheert de socket en het opnieuw verbinden, en geeft de toestand door als `StateFlow`. Eén coroutine leest; schrijven gaat via één wachtrij, zodat `nummer` en de volgorde op de lijn altijd kloppen.
- `INTERNET` en `ACCESS_NETWORK_STATE` als permissies. Nieuwe Android-versies vragen ook toestemming voor apparaten op het lokale netwerk; controleer dit voor de gekozen `targetSdk`.
- Gebruik `Network.getSocketFactory()` van het wifi-netwerk. Anders kan Android mobiele data kiezen als de wifi geen internet heeft.
- `Mac.getInstance("HmacSHA256")` met `SecretKeySpec(bytes, "HmacSHA256")`. Het wachtwoord als UTF-8 bytes. Vergelijk met `MessageDigest.isEqual`.
- Bewaar het wachtwoord versleuteld met een sleutel uit de Android Keystore, en sluit het uit van back-ups. Zet het niet in logs.
- Taal van de app: Nederlands.

## 7. Testen zonder klok

De pc-versie van RgbClock (Linux x86_64) werkt als simulator, met alle units en lampen aangesloten:

```bash
./bootstrap x86
mkdir -p /tmp/rgbsim && cd /tmp/rgbsim
cat > settings.xml <<'EOF'
<settings>
  <hw_revision>2</hw_revision>
  <centralio_addr>32</centralio_addr>
  <remote_password>simulator-password</remote_password>
  <clockunit name="Koen"><light_addr>67</light_addr><backlight_addr>66</backlight_addr><keyboard_addr>91</keyboard_addr><amplifier_addr>109</amplifier_addr><lcd_addr>34</lcd_addr><lightsensor_addr>57</lightsensor_addr></clockunit>
  <clockunit name="Unit1"><light_addr>65</light_addr><backlight_addr>64</backlight_addr><keyboard_addr>90</keyboard_addr><amplifier_addr>108</amplifier_addr><lcd_addr>33</lcd_addr><lightsensor_addr>41</lightsensor_addr></clockunit>
</settings>
EOF
<pad naar rgbclock>/bin-x86/RgbClock -logtostderr -v=1 -disablewatchdog
```

Wacht op `Remote control listens on port 5577` (ongeveer 15 seconden). Foutmeldingen over SPI en `ntpq` zijn normaal. Er is geen tuner, dus de radio blijft zoeken, en radio uit, snooze en uit duren enkele seconden langer dan op de echte klok. Start de simulator niet als root: hij kan dan de tijd van de pc wijzigen.

Vanaf de Android-emulator is de pc `10.0.2.2`. In een andere terminal:

```bash
export RGBCLOCK_PASSWORD=simulator-password
tools/remote_client.py 127.0.0.1 state
tools/remote_client.py 127.0.0.1 watch
tools/remote_client.py 127.0.0.1 send light.set '{"unit":"Koen","on":true,"brightness":70}'
```

Test zeker deze gevallen:

- De testwaarden uit deel 3, en een fout wachtwoord.
- Simulator stoppen en weer starten: de app verbindt vanzelf opnieuw.
- Simulator bevriezen met `kill -STOP <pid>`, en na een minuut `kill -CONT <pid>`. Zo gedraagt weggevallen wifi zich: TCP meldt niets.
- Verbinding verbreken net na `alarm.add`: er mag maar één alarm bijkomen.
- Een alarm over 1 minuut: `ringing`, snooze, uit.
- Twee toestellen tegelijk: een wijziging op het ene verschijnt op het andere.
