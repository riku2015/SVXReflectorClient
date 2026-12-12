# SVXReflectorClient – käyttöopas

**Kieli:** [English](USER_GUIDE.md) · Suomi · [Projektin README](../README.md)

Käytännön opas tämän julkaisuversiokopion käyttöön. Asiakasohjelma yhdistää yhteensopivaan SvxReflector-palvelimeen **vain V1-protokollalla**. Opas kuvaa tässä lähdepuussa varmistetut toiminnot; käyttöliittymän säätimet voivat vaihdella alustan ja näyttötilan mukaan.

> [!CAUTION]
> **V1-liikenne ei ole salattua. Käytä vain eristettyä testireflektoria ja testitunnuksia.** Älä käytä tuotantopalveluita, oikeita tunnuksia tai henkilötietoja. Asiakasohjelman mukana ei toimiteta palvelinta eikä käyttäjätiliä.

**Kolme hyödyllistä pikatoimintoa:** napauta kaiutinta avataksesi **Ääniasetukset**; mykistä tai poista live-vastaanoton mykistys pitämällä sitä painettuna. Avaa kellokuvake ja toista tallennettu puheenvuoro kaksoisnapsauttamalla tai -napauttamalla sitä. Jos haluat kuunnella vain uusimman puheenvuoron, valitse päänäytöltä **Kuuntele viimeisin**.

[Palaa projektin README-tiedostoon](../README.md) · [Koontiohjeet alustoittain](../README.md#building-per-platform)

## Sisällys

- [Aloitus](#aloitus)
- [Työpöydän säätimet](#työpöydän-säätimet)
- [Päänäyttö ja ääni](#päänäyttö-ja-ääni)
- [Yhteys ja profiilit](#yhteys-ja-profiilit)
- [Lähetys: PTT, lukitus ja ajastimet](#lähetys-ptt-lukitus-ja-ajastimet)
- [Puhehistoria](#puhehistoria)
- [Asetusten ohje](#asetusten-ohje)
- [Alustojen erot](#alustojen-erot)
- [Vianmääritys](#vianmääritys)

## Aloitus

1. Avaa **Asetukset** ja luo tai valitse palvelinprofiili. Anna eristetyn testireflektorin ylläpitäjältä saamasi osoite, portti, käyttäjätunnus ja salasana. Valmiiksi täytetty portti `5300` ei ole palvelimen osoite.
2. Valitse profiili ja paina **Tallenna**. Työpöydän ja Androidin palvelinasetuksissa tallennus tarkistaa ja tallentaa profiilin **sekä muodostaa yhteyden**; se ei vain tallenna luonnosta. **Poista** poistaa valitun profiilin heti eikä muodosta yhteyttä uudelleen. Päänäytön **Yhdistä**-painike kytkee yhteyden päälle tai pois, kun yhteys halutaan ohjata käsin.
3. Odota, kunnes tila on **Online** ja mikrofoni/PTT on käyttövalmis, ennen lähettämistä. Tarkista **RX**/**TX**-mittarit sekä kaiuttimen/mykistyksen tila.
4. Kuuntele viimeisin tallennettu puheenvuoro valitsemalla **Kuuntele viimeisin**, tai pidä PTT-pintaa painettuna puhuaksesi, kun kanava on vapaa.

### Työpöydän säätimet

Kuvassa on macOS-version päänäyttö. Samat yhdeksän kohtaa löytyvät myös Linuxista ja Windowsista, vaikka asettelu voi hieman poiketa kuvasta.

![Työpöydän säätimien numerokartta](images/controls-map-fi.png)

| # | Säädin | Toiminto |
| ---: | --- | --- |
| 1 | Kello / historia | Avaa paikallisen puhehistorian ikkunan. |
| 2 | Kaiutin / mykistys | Napsauta, niin ääniasetukset avautuvat. Mykistä vastaanotto tai palauta ääni pitämällä painiketta pohjassa puoli sekuntia. Tämä ei mykistä mikrofonia eikä historiatoistoa. |
| 3 | Hammasratas / asetukset | Avaa asetusvalikon. Sieltä löydät palvelinprofiilit, ääni-, PTT- ja yleisasetukset sekä sovelluksen tiedot. |
| 4 | Palvelin ja yhteyden tila | Napsauta profiilikorttia avataksesi palvelinvalitsimen. Sen vieressä oleva tilapaneeli on erillinen säädin: napsauttamalla yhdistät tai katkaiset yhteyden. |
| 5 | Kutsutunnus ja puhuja | Näyttää määritetyn käyttäjän ja mahdollisuuksien mukaan parhaillaan puhuvan aseman. |
| 6 | RX/TX-tasomittari | Näyttää vastaanotto- ja lähetysäänen tason sekä leikkautumisen; se on mittari, ei äänenvoimakkuussäädin. |
| 7 | Päänäytön PTT / varattu-tila | Pidä painiketta pohjassa puhuessasi. Jos PTT-lukko on päällä, aloita ja lopeta lähetys erillisillä napsautuksilla. Odota, että yhteys on valmis ja kanava vapaa. |
| 8 | Kuuntele viimeisin / pysäytä | Toistaa uusimman tallennetun puheenvuoron, myös oman lähetyksesi. Pysäytä toisto napsauttamalla uudelleen. |
| 9 | PTT-lukitus | **Pois** = pidä PTT:tä puhuaksesi ja lopeta vapauttamalla. **Päällä** = aloita painamalla PTT:tä kerran ja lopeta painamalla uudelleen. Kytkin vaihtaa ohjaustapaa; se ei mykistä mikrofonia. |

## Päänäyttö ja ääni

### Kaiutin, mykistys ja äänitaso

Mykistys-/ääniasetuspikatoiminnon ele vaihtelee alustan mukaan:

| Alusta | Lyhyt painallus / napautus | Pitkä painallus | Mykistyksen kohde |
| --- | --- | --- | --- |
| macOS-, Linux- ja Windows-työpöytä | Avaa Ääniasetukset | 500 ms:n kohdalla vaihtaa mykistystä; sormen tai osoittimen siirtyminen ulos peruuttaa | Vain live-vastaanoton ääni |
| Android Full ja POC | Avaa Ääniasetukset | Vaihtaa mykistystä | Vain live-vastaanoton ääni |
| iOS | Avaa Ääniasetukset | 500 ms:n kohdalla vaihtaa mykistystä | Vain live-vastaanoton ääni |

Mykistys ei katkaise yhteyttä, mykistä mikrofonia, pysäytä historian tallennusta eikä poista tallenteita. **Tallennetun historian toistoa tämä säädin ei mykistä** tarkistetuissa toteutuksissa: työpöytä kohdistaa asetuksen live-äänen taustajärjestelmään, Android muuttaa live-RX:n `AudioTrack`-voimakkuutta historian soittimen käyttäessä omaa äänilähtöään ja iOS vaimentaa mykistyslipulla vain live-RX-ääntä. Historian toisto käyttää erillistä äänipolkua. Live-RX voidaan lisäksi vaimentaa historian toiston aikana tai lähetyksen aikana kilpailevan äänen välttämiseksi. Säädä vastaanoton voimakkuutta Ääniasetusten **RX-voimakkuus**-asetuksella; pikatoiminto ei ole äänenvoimakkuussäädin.

Androidissa **Mikrofonin vahvistus**- ja **RX-voimakkuus**-liukusäätimet löytyvät **Ääniasetuksista**; nimikkeet ja kuvaukset kertovat, kumpaan suuntaan säätö vaikuttaa. RX-voimakkuus ei ole mikrofonin vahvistus. Työpöydän Ääniasetusten TX-**Basso** ja **Diskantti** muokkaavat lähetysääntä. Liukusäätimien asteikot ja yksiköt riippuvat käyttöliittymästä; käytä näytettyjä arvoja äläkä tulkitse niitä kalibroiduiksi radiomittauksiksi. Muutokset tulevat käyttöön heti.

<a href="images/macos-audio-fi.png"><img src="images/macos-audio-fi.png" width="300" alt="macOS:n ääniasetukset suomeksi: RX ÄÄNI ja MIC TASO"></a>

<sub>RX ÄÄNI säätää vastaanoton voimakkuutta ja MIC TASO mikrofonin vahvistusta. Muutokset vaikuttavat heti.</sub>

RX/TX-mittari näyttää äänitason ja voi ilmaista leikkautumisen. Se ei näytä verkkoyhteyden laatua tai radiosignaalin voimakkuutta eikä takaa, että etäkuuntelija kuulee lähetyksen. Historian tallennus sisältää sekä vastaanotetut (RX) että omat lähetetyt (TX) puheenvuorot, kun tallennus on käytössä; riveillä näkyy suunta.

### Kuuntelu

Päänäytön uusimman toiston painike soittaa uusimman säilytetyn historiavuoron (RX tai TX) ja muuttuu toiston aikana pysäytyspainikkeeksi. Historiassa on lisää toistosäätimiä, kuten tauko/jatka, pysäytys ja nopeus. Historiatallenteen kuuntelu on paikallista toistoa; sitä ei lähetetä uudelleen.

## Yhteys ja profiilit

Profiili sisältää nimen ja yhteystiedot. Ohjelman mukana ei toimiteta palvelinta. Työpöytä- ja Android-käyttöliittymässä voi olla useita nimettyjä profiileja. Kun valitset profiilin palvelinasetusten muokkaimessa, sen tiedot täyttävät muokattavan luonnoksen. Näissä asetuksissa **Tallenna** tarkistaa ja tallentaa profiilin ja muodostaa sitten yhteyden; **Peruuta** hylkää keskeneräisen luonnoksen. **Poista** vaikuttaa heti eikä muodosta yhteyttä uudelleen; Android pyytää vahvistuksen. Androidin päänäytön erillisestä tallennettujen profiilien valitsimesta valittu profiili yhdistyy heti. Päänäytön **Yhdistä** / **Katkaise yhteys** aloittaa tai lopettaa yhteyden. Käyttöliittymä tarkistaa pakolliset osoite- ja käyttäjätunnuskentät sekä portin sallitun alueen. Tallennettu profiili ei takaa, että etäpalvelimeen saa yhteyden.

<img src="images/macos-server.png" width="340" alt="macOS-palvelinprofiilin asetukset">

<sub>Profiilinäkymä englanniksi. Tallenna muodostaa yhteyden; Poista vaikuttaa heti eikä yhdistä uudelleen.</sub>

Tilan tavallisia vaiheita ovat **Yhdistetään**, todennus-/rekisteröintitilat, **Online** sekä vastaanotto-, lähetys- tai varattu-tilat. Asiakas muodostaa ensin V1-istunnon ja ottaa sitten käyttöön UDP-rekisteröinnin/sykkeen. PTT ei välttämättä ole käytettävissä ennen rekisteröinnin ja mikrofonin valmiuden valmistumista. **Katkaise yhteys** sulkee istunnon; **Yhdistä** aloittaa sen. Kun **Automaattinen uudelleenyhdistäminen** on käytössä, asiakas yrittää palauttaa katkenneen yhteyden. Uudelleenyhdistäminen ei tarkoita, että yhteys olisi jo online-tilassa tai lähetysvalmis.

Tilanimet vaihtelevat alustan ja kielen mukaan. Tarkempi yhteysvirhe voi ilmaista DNS/nimipalvelun, aikakatkaisun, TCP-yhteyden, tunnistuksen hylkäyksen, virheellisen kutsutunnuksen, palvelimen hylkäyksen tai suljetun yhteyden. Ilmoitus kuvaa asiakkaan tai palvelimen raportoimaa virhettä; se ei päättele syitä, joita yhteys ei paljastanut. Erityisesti kirjautumis- tai tunnistusvirhe **ei yksin osoita salasanaa vääräksi**: reflektori voi ilmoittaa samalla tavalla tuntemattomasta tai jo yhdistetystä käyttäjätunnuksesta. Tarkista palvelimen osoite, käyttäjätunnus/kutsutunnus ja palvelimen tilanne olettamatta salasanan olevan syy. Luota näytettyyn tilaan ja PTT-valmiusilmaisimeen. Varattu kanava tarkoittaa, että toinen asema lähettää; odota kanavan vapautumista sen sijaan, että painaisit PTT:tä toistuvasti.

## Lähetys: PTT, lukitus ja ajastimet

PTT:n toiminta riippuu valitusta tilasta ja syöttölaitteesta. Lopeta lähetys aina vapauttamalla painettuna pidetty säädin. Kun automaattinen turvaraja tulee vastaan, käyttöliittymä näyttää lähtölaskennan tai lähetyksen päättymisvaiheen; anna lähetyksen päättyä äläkä oleta äänen katkeavan heti ajastimen käynnistyessä.

| Syöte/tila | Aloitus | Lopetus | Huomioita |
| --- | --- | --- | --- |
| Työpöydän hiiri/kosketus, painallustila | Paina päänäytön PTT-pintaa ja pidä painettuna | Vapauta | Painallus on hetkellinen; pinnalta siirtymistä ei ole dokumentoitu turvalliseksi tavaksi vapauttaa PTT. |
| Työpöydän näppäimistö, painallustila | Pidä määritettyä PTT-näppäintä (oletus **Space**) painettuna | Vapauta näppäin | Määritä tai palauta näppäin PTT-asetuksissa. `Escape` peruuttaa määrityksen. `Q` on varattu. |
| Android-kosketus, painallustila | Paina PTT-painiketta ja pidä painettuna | Vapauta | Edellyttää mikrofonilupaa ja valmista yhteyttä. |
| Vaihtotila (kun käytettävissä) | Napauta/napsauta PTT:tä kerran | Napauta/napsauta uudelleen | Näytön ohje muuttuu kertomaan, että napautus lopettaa lähetyksen. Tarkista TX-tila ennen näkymästä poistumista. |
| iOS-kosketus | Noudata näytön **Paina puhuaksesi** / **Napauta lähettääksesi** -ohjetta | Vapauta painallustilassa; napauta uudelleen vaihtotilassa | iOS näyttää PTT-asetuksissa erilliset painallus- ja vaihtotilan ohjeet. |

**Työpöydän ajastimet:** Pidä-puhu-tilassa käytetään **TX-ajastinta** (1–300 sekuntia). Vaihtotilassa ja työpöytäkonsolissa käytetään sen sijaan **PTT-lukituksen ajastinta** (1–60 sekuntia). Esimerkiksi 4 sekunnin PTT-lukitusajastin rajaa vaihtotilan ja konsolin PTT:n neljään sekuntiin; 13 sekunnin TX-ajastin rajaa painallustilan 13 sekuntiin. Ajastimen pidentäminen ei jatka jo käynnissä olevaa lähetystä.

Aktiivisen ajastetun lähetyksen aikana asiakas voi soittaa **paikallisen PTT-äänimerkin** 10, 8, 6, 4 ja 2 sekuntia ennen kyseisen ajastimen määräaikaa. Äänimerkki seuraa käytössä olevan TX-/lukitusajastimen määräaikaa eikä muuta sitä. Äänimerkki ajoitetaan vain, jos jäljellä oleva aika on lyhyempi kuin ajastimen kokonaiskesto, joten lyhyt ajastin ei anna merkkiä heti alussa; myöhässä havaittuja merkkejä ei soiteta jälkikäteen jonona. Kyse on paikallisesta muistutuksesta, ei palvelimen varoituksesta tai takuusta äänen katkeamisesta juuri äänimerkin kohdalla.

<a href="images/macos-ptt-fi.png"><img src="images/macos-ptt-fi.png" width="300" alt="macOS:n suomenkieliset PTT-asetukset ja lukitus- sekä TX-ajastimet"></a>

<sub>Kuvassa PTT-näppäin on välilyönti. Ajastimien arvot (4 s ja 13 s) ovat esimerkkejä, eivät oletusarvoja.</sub>

**Laitteistonäppäimet:** Androidissa avaa **Asetukset → PTT-asetukset**, valitse **Määritä PTT-näppäin** ja paina pyydettäessä haluamaasi fyysistä painiketta. **Takaisin** peruuttaa näppäimen tallennuksen. Laitteen on välitettävä sovellukselle käyttökelpoinen näppäinkoodi. iOS:ssä voi määrittää ulkoisen näppäimistön näppäimen, ei iPhonen sivupainikkeita.

Lukitus on käyttömukavuusominaisuus, ei korvaa lähetyksen seuraamista. Tarkkaile lukituksen tilaa ja lähtölaskentaa. Vapauta syöte, kun lukitus umpeutuu tai olet valmis. Varattu tila, UDP-rekisteröinti, yhteyden tila, mikrofonilupa ja TX-turvatoiminnot voivat kukin estää tai lopettaa lähetyksen.

## Puhehistoria

Historia on **paikallinen** puheenvuorojen arkisto. Se sisältää vastaanotetun RX-äänen ja omat TX-lähetyksesi, jos tallennus on käytössä ja tallennustilaa on saatavilla. Se ei ole palvelimen puheluloki. Tallennuksen voi poistaa käytöstä; vanhoja merkintöjä voidaan poistaa määritetyn tallennusrajan tai historian tyhjennyksen vuoksi. Historia ei ole käytettävissä, jos paikallista palvelua tai tallennustilaa ei saada avattua. Älä tallenna yksityisiä keskusteluja ilman lupaa.

![macOS-puhehistoria](images/macos-history.png)

<sub>Työpöydän suomenkieliset säätimet vasemmalta oikealle: Toista · Pysäytä · toistonopeudet · Supista päivät · Tänään · Uusin. Korostettu rivi on valittuna. RX tarkoittaa vastaanotettua ääntä; TX omaa lähetystäsi.</sub>

<img src="images/android-history.png" width="360" alt="Android Full -puhehistoria, rajattu kuva esimerkkitiedoilla">

<sub>Android Fullin puhehistoria on kuvassa suomeksi. Säätimet ovat Toista, Pysäytä, nopeus, Sulje päivät, Tänään ja Uusin.</sub>

<img src="images/android-poc-history.png" width="320" alt="Android POC -puhehistoria esimerkkitiedoilla">

<sub>Android POC -puhehistoria. Vasemmalta löytyvät Toista/tauko, Pysäytä, nopeus ja Sulje päivät; niiden jälkeen tulevat Tänään ja Uusin. Vieritä vaakasuunnassa, jos kaikki säätimet eivät mahdu näkyviin.</sub>

### Toisto ja säätimet

![Historian toiston vaiheet](images/guide-history-flow-fi.svg)

| Toiminto | Tulos |
| --- | --- |
| Valitse tallenne-rivi | Valitsee merkinnän. Työpöydällä kaksoisnapsautus, Androidissa saman merkinnän kaksoisnapautus 450 ms:n sisällä ja iOS:ssä kaksoisnapautus käynnistävät myös toiston; yksi napautus/napsautus vain valitsee. Erillinen Toista-säädin on käytettävissä kaikilla kolmella. |
| **Toista** | Toistaa valitun merkinnän tai jatkaa tauolla olevaa toistoa, jos nykyinen valinta sallii sen. |
| **Tauko** | Keskeyttää toiston; valitse toinen merkintä ja paina Toista soittaaksesi uuden valinnan. |
| **Pysäytä** | Pysäyttää historian toiston. |
| Nopeus | Valitsee yhteisessä työpöytähistoriassa nopeuden **0.75×, 1×, 1.5× tai 2×**; Android ja iOS tarjoavat historiassaan tuetut nopeussäätimet. |
| **Toista tänään** | Aloittaa aikaisimmasta tänään päivätystä säilytetystä puheenvuorosta; työpöytä ilmoittaa, jos tältä päivältä ei ole tallenteita, Android/iOS ei tee mitään. |
| **Siirry uusimpaan** | Avaa uusimman puheenvuoron päivän, valitsee sen, vierittää sen näkyviin tuetuissa näkymissä ja aloittaa toiston. |
| **Supista kaikki** | Supistaa päiväryhmät. Uusin/nykyinen päivä voidaan avata tarvittaessa siirtymis- tai toistotoiminnolla. |
| Päänäytön **Kuuntele viimeisin** | Aloittaa uusimman tallennetun merkinnän toiston; toiston aikana painike tarjoaa pysäytystä. |

Työpöydän historia ryhmittelee merkinnät paikallisen kalenteripäivän mukaan, uusin päivä ensin. Aluksi uusin päivä on avattu ja vanhemmat supistettu. Avaa tai supista päivä napsauttamalla sen otsikkoa. Yksi napsautus valitsee tallenterivin; kaksoisnapsautus käynnistää toiston. Android käyttää yhden valinnan luetteloa: päivän otsikon napautus avaa/supistaa sen ja saman tallenterivin napauttaminen kahdesti 450 ms:n sisällä valitsee sen ja aloittaa toiston. iOS:ssä rivin napautus valitsee ja kaksoisnapautus toistaa. Tarkistetuissa käsittelijöissä historian riveillä ei ollut pitkän painalluksen toimintoa.

**Toista tänään** etsii aikaisimman tänään (paikallinen kalenteripäivä) tallennetun puheenvuoron, avaa tämän päivän ryhmän, valitsee sen ja aloittaa toiston alusta. Jos tältä päivältä ei ole merkintöjä, työpöytä ilmoittaa tallenteiden puuttumisesta; Android ja iOS jättävät toiston ennalleen. **Siirry uusimpaan** etsii uusimman säilytetyn puheenvuoron kaikilta päiviltä, avaa sen päivän, valitsee tallenteen, vierittää sen näkyviin tuetuissa näkymissä ja toistaa sen. ”Uusin” ei välttämättä ole vastaanotto, sillä TX tallennetaan myös: uusin voi olla oma lähetyksesi. Merkinnän valitseminen ei poista sitä. Toistonopeus muuttaa kuuntelunopeutta, ei alkuperäistä tallennetta.

### Tallennus, tallennustila ja poistaminen

Ota tallennus käyttöön tai pois käytöstä kohdassa **Asetukset → Yleiset asetukset → Historian tallennus** ja aseta tallennustilan raja kohdassa **Historian raja**. Käyttöliittymä näyttää myös kohdan **Historia käytössä**. Tallennusrajat rajoittavat paikallisten merkintöjen säilymistä; arkisto ei ole rajaton. Valitse **Tyhjennä historia** vain, kun haluat poistaa tallenteet. Käyttöliittymä pyytää vahvistuksen; vahvista vasta varoituksen luettuasi. Historian tyhjennys poistaa tallenteet peruuttamattomasti, eikä niitä voi palauttaa asiakasohjelmalla. Tallennuksen tarkka toteutus ja säilytyksen ajoitus voivat vaihdella alustoittain; tallenteiden säilymistä sovelluksen poiston tai laitteen siivouksen jälkeen ei taata.

## Asetusten ohje

Avaa **Asetukset → Yleiset asetukset**, kun haluat vaihtaa kieltä, säätää puhehistorian tallennusta tai ottaa automaattisen uudelleenyhdistämisen käyttöön.

<a href="images/macos-menu-fi.png"><img src="images/macos-menu-fi.png" width="320" alt="macOS:n Asetukset-valikko suomeksi"></a> <a href="images/macos-general-fi.png"><img src="images/macos-general-fi.png" width="320" alt="macOS:n yleisasetukset suomeksi: kieli, historia ja uudelleenyhdistäminen"></a>

<details>
<summary>Näytä Windowsin asetusvalikko ja sen englanninkieliset nimikkeet</summary>

<img src="images/windows-settings.png" width="310" alt="Windowsin asetusvalikko suomeksi">

Ylhäältä alas: **Palvelinasetukset**, **Ääniasetukset**, **PTT-asetukset**, **Yleiset asetukset**, **Tietoja** ja alimpana **Takaisin**.

</details>

| Asetus | Käyttötarkoitus |
| --- | --- |
| **Palvelin / Profiilit** | Luo, valitse, muokkaa, tallenna tai poista nimettyjä yhteysprofiileja. Profiili tallentaa osoitteen ja kirjautumistiedot. |
| **Mikrofonin vahvistus** | Säätää paikallisen mikrofonitulon tasoa, joka lähetetään TX-äänenä. |
| **RX-voimakkuus** | Säätää vastaanotetun äänen paikallista toistovoimakkuutta. |
| **TX-basso / TX-diskantti** | Säätää lähetysäänen sointia alustoilla, joilla nämä säädöt ovat käytettävissä. |
| **PTT-näppäin** | Tallentaa työpöydälle PTT-näppäimen; palautus valitsee Space-näppäimen. Escape peruuttaa tallennuksen; varatut tai käyttökelvottomat näppäimet hylätään. |
| **PTT-tila** | Painalluksella puhuminen tai vaihtotila, kun tarjolla; lue viereinen ohje ennen lähetystä. |
| **PTT-lukituksen ajastin** | Asettaa ajastetun PTT-lukituksen keston, kun asetus on käytettävissä. |
| **TX-ajastin** | Asettaa lähetyksen turva-aikakatkaisun, kun asetus on käytettävissä. |
| **Automaattinen uudelleenyhdistäminen** | Ohjaa automaattisia yrityksiä palauttaa yhteys. |
| **Historian tallennus / raja / käytössä / tyhjennä** | Hallitsee paikallista historian tallennusta ja tallennustilaa. Tyhjennys vaatii vahvistuksen. |
| **Kieli** | Valitsee englannin tai suomen, jos asetus on käytettävissä. |
| **Tietoja** | Näyttää asiakasohjelman ja version tiedot. |

<img src="images/android-poc-settings.png" width="320" alt="Android POC -asetusvalikko">

<sub>Android POC -asetuksissa näkyvät **FULL / ROIP** -näyttötilakytkin, **Palvelinasetukset** ja **Ääniasetukset**. Vieritä nähdäksesi lisää asetuksia.</sub>

## Alustojen erot

| Alusta | Varmistetut käyttöliittymähuomiot |
| --- | --- |
| **macOS, Linux, Windows (työpöytä)** | Yhteinen SDL-työpöytäkäyttöliittymä. Asetukset ja historia ovat erillisissä ikkunoissa. Hiiri- ja kosketussyötteet ovat käytettävissä; näppäimistökohdistus/-navigointi ja määritettävä oletuksena Space-näppäintä käyttävä PTT ovat tuettuja. Työpöydän historiassa on päiväryhmät, neljä nopeusvaihtoehtoa, erilliset toistosäätimet, vieritys ja vierityspalkki. |
| **Android Full** | Täysi asettelu, asetukset, historian valintaikkuna, kosketus-PTT ja valinnainen laitteiston PTT-näppäimen määritys. Profiili-, ääni- ja yleiset/historia-asetukset ovat Androidin näkymissä. Etualan radiopalvelun ilmoitus voi näyttää aktiivisen/yhdistämistilan. |
| **Android POC** | Saman Android-sovelluksen pienikokoinen näyttötila, ei erillinen ominaisuusversio. Nimikkeet ja toiminnot on tiivistetty; uusimmalle historiatallenteelle käytetään lyhyttä nimeä. Avaa hammasrataskuvake ja vaihda Asetuksissa näyttötilaksi **FULL / ROIP**. |
| **iOS** | SwiftUI-käyttöliittymä, jossa on yhteyden/puhujan tila, kosketus-PTT, painallus-/vaihtotilan ohjeet, määritettävä näppäimistö-PTT, palvelinprofiilit, äänisäädöt ja saatavilla oleva järjestelmän Live Activity. Historian omassa näkymässä on päiväryhmät ja toistosäätimet. |

### Alustakuvat

#### Android Full

<img src="images/android-full.png" width="290" alt="Android Full -pystynäkymä">

Full-tilan puhehistoria: [katso Android-historiakuva](images/android-history.png).

#### Android POC

<img src="images/android-poc.png" width="320" alt="Android POC -pienoisnäyttö, 160 × 128">

[Android POC -radion kuva](images/poc-radio.jpg)

160 × 128 -näytössä oikean yläkulman kolme kuvaketta ovat **Historia**, **Ääni** ja **Asetukset**. Suuri vihreä alue on PTT. Pieni vasemman alakulman painike toistaa viimeisimmän puheenvuoron; sen vieressä oleva kytkin valitsee PTT-lukituksen. Suomenkielisessä kuvassa viimeisin puheenvuoro on **KUUNT.VIIM.** ja PTT-lukitus **PTT-LUKKO**.

#### iPhone

<img src="images/ios-main.png" width="320" alt="iPhonen päänäyttö: online-ilmaisin, aaltomuotokuvake, kaiutin ja asetuspikakuvake">

IPhonessa yhteyden ilmaisimen vieressä oleva **aaltomuoto** avaa puhehistorian. Avaa Ääniasetukset napauttamalla **kaiutinta** tai mykistä/poista live-vastaanoton mykistys pitämällä sitä painettuna. **Hammasratas** avaa Asetukset. Päänäytön PTT-painikkeen alla **Kuuntele viimeisin** toistaa uusimman tallennetun puheenvuoron ja **PTT-lukitus** vaihtaa painallus- ja vaihtotilan välillä.

## Vianmääritys

| Mitä näet | Mitä tarkistaa |
| --- | --- |
| **Yhdistetään** tai uudelleenyhdistämisen lähtölaskenta jatkuu | Tarkista valittu profiili, osoite ja portti. DNS-virhe kertoo nimipalvelun epäonnistumisesta; TCP-virhe hylätystä tai saavuttamattomasta yhteydestä; aikakatkaisu siitä, ettei vastausta saatu ajoissa. Tarkista verkko ja että palvelin on yhteensopiva eristetty V1-testireflektori. |
| Kirjautuminen/tunnistus hylättiin | Tämä kertoo palvelimen hylkäyksestä, ei välttämättä väärästä salasanasta. Tarkista käyttäjätunnus/kutsutunnus ja onko sama tunnus jo yhdistetty; kysy hylkäyksen syystä reflektorin ylläpitäjältä. |
| Yhteys on muodostettu, mutta PTT ei ole käytettävissä | Odota UDP-rekisteröintiä ja mikrofonin valmiutta; tarkista mikrofonilupa ja onko toinen asema äänessä. |
| **Live-vastaanotosta ei kuulu ääntä** | Tarkista live-mykistys, RX-voimakkuus, käyttöjärjestelmän äänilähtö ja onko joku puhumassa. Jos vain historia kuuluu, live-RX voi olla vaimennettu historian käyttäessä äänilähtöä. |
| Lähetysääntä ei kuulu | Tarkista mikrofonilupa ja syöttölaite sekä mikrofonin vahvistus; varmista PTT-valmius ja yritä uudelleen vasta kanavan vapauduttua. |
| Historiassa ei ole merkintöjä | Tarkista, että historian tallennus on käytössä, paikallinen tallennustila toimii ja tallennusraja ei ole rajoittanut säilytystä. |
| **Historia ei toistu / ääni puuttuu** | Valitse merkintä ja käytä Toista-toimintoa (tai tuettua kaksoisnapautusta). Tarkista historian tila ja äänilähtölaite. Live-mykyistyspikatoiminto ei mykistä tallennettua historiaa; tarkista järjestelmän äänilähtö ja pysäytä aktiivinen TX/live-prioriteettitoiminto, jos toisto ilmoittaa äänilähteen olevan varattu. |

## Tarkistetut lähteet

Tämä opas tarkistettiin `SVXReflectorClient/`-julkaisukopiosta, ei rinnakkaisesta kehityspuusta. Käyttöliittymän nimikkeet ovat tiedostossa `svxreflector_client_ui/ui_texts.json`; yhteisen työpöydän toiminta tiedostossa `svxreflector_client_macos/src/simple_gui.cpp`; Androidin toiminta tiedostossa `svxreflector_client_android/app/src/main/java/fi/svxlink/client/MainActivity.java`; iOS-historia tiedostoissa `svxreflector_client_ios/src/VoiceHistoryView.swift` ja `VoiceHistoryModel.swift`. Lähteessä yksiselitteisesti vahvistamattomat käyttöliittymän yksityiskohdat kuvataan tarkoituksella varovaisesti.
