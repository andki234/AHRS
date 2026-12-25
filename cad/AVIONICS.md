# Avionics: hoses, nipples and installation

Owner: avionics-expert. 2026-12-25. For the [air data board](airdata/README.md) and its [block](MECHANICS.md).

**Never a primary flight reference. No hose has been tried on, nothing is built, measured or ordered.** All web pages
were read on 2026-12-25. Numbers in square brackets are [sources](#sources). *Experience* means trade practice without
a source. *Calculated* means our own sum.

## Result

- **The nipple rev A fits. Keep it.** The hose is **5 mm inside, 8 mm outside** (3/16 x 5/16 inch in the USA).
- **6 mm and 1/4 inch hoses do not fit.** They go on, but they do not hold or seal.
- **Our port order is LXNAV's order mirrored.** Mount the unit with the board above the block, and it agrees.
- **Before flight, the customer must decide where the pressures come from**, together with the responsible technician.

## Hoses that are sold for glider instruments

| Source | Inside x outside, mm | Material | Colours | Note |
|---|---|---|---|---|
| Winter 9001, sold by Cumulus [1] | 5 x 8 (wall 1.5) | PVC | Clear | "For connecting instruments" |
| Siebert 78004 [2] | 5 x 8 ("8 x 1,5 mm") | Soft PVC | Clear, yellow, red | EUR 1.90. Read as outside x wall |
| Streckenflug [3] | 5 x 8 | Silicone, firmer mix | 7: also blue, green, red | EUR 4 per m. Can be refitted |
| Cumulus, own [4] | 4.76 x 7.94 | PVC, Shore A 68 | Red, blue, green, yellow | -27 to +71 °C |
| Wings and Wheels [5] | 4.76 x 7.94 | Vinyl (PVC) | Several | Read in a search result only |
| DeRosa, guide of 2026 [6] | "3/16 (5mm)", "almost always" | PVC | See below | Warns against hose from ordinary shops |
| ILEC filter [7] | For 5 or 4.76 | | | Made for this hose |
| Aircraft Spruce, Tygon [8] | 6.35 x 9.53 | PVC | | **Powered aircraft. Does not fit us** |

**What instrument makers say:** the LXNAV S8x/S10x [9], LX Navigation Eos [10] and Zeus manuals name the ports, but
give neither hose size nor port diameter. The 5 mm comes from the hose trade. Winter sells 5 mm hose itself.

**Choice.** PVC for long runs. Silicone is easy to refit, but softer: only for short pieces at the instruments. No very
soft hose in the TE line, because the hose then works as a pump when the aircraft pulls up [11]. PVC gets stiff in the
cold (*experience*): the PVC in [4] is rated to -27 °C, so ask before flying colder.

## The nipple, checked

Measured in `hose_nipple.step`. The drawing agrees.

| What | Ours | Judgement |
|---|---|---|
| Barbs | 3 x Ø6.2 ±0.05, 4.5 apart, sharp side towards the block | Good. Hose over all three |
| Root, end | Ø5.0, Ø4.8 | Good. The end enters a 5 mm hose freely, a 3/16 hose with 0.04 press |
| Lead-in | 7.3 degrees over 5.5 mm | Good, no extra chamfer needed |
| Length for the hose | 16.5 | Room for the hose and a spring clamp |
| Bore, wall | Ø3.0; 1.0 at a root, 0.9 at the end | Good. Eldon James's 3/16 inch fitting has 3.2 [12] |
| Stop for the hose | Ø8, flats 7 | Good. Hose outside over a barb: 8.8 (*calculated*) |
| Material | Aluminium 6061, bare | Good on the bench. Clear anodising is better against damp, optional |

| Hose inside | Barb is larger by | Verdict |
|---|---|---|
| 5 mm, PVC or silicone | 24 % | **Fits.** 17 % left if the hose is 0.3 too wide (assumed) |
| 3/16 inch, 4.76 | 30 % | **Fits**, tight. Warm the hose |
| 6 mm | 3 % | **Does not fit**: slips, leaks |
| 1/4 inch, 6.35 | -2 % | **Does not fit**: loose |

For comparison: Eldon James's catalogue barbs are 39 % larger than a 3/16 inch hose and 26 % larger than 1/4 inch [12].
Ours is milder. That makes it easier to fit, and the pressure is only some kPa.
Silicone holds less than PVC: use a clamp.

**One nipple cannot serve both 5 and 6 mm.** If the aircraft has 6 mm or 1/4 inch, join it with a reducer, or make this
variant: barbs 3 x Ø7.5 ±0.05, root Ø6.0 ±0.1, end Ø5.8 ±0.1, bore Ø4.0, everything else as today. It is 25 % larger
than 6 mm and 18 % larger than 1/4 inch. A proposal by calculation, not drawn and not needed now.

**Bought nipple.** The README's type is right: G1/8, **parallel**, for 5 mm hose. But we did **not find one for sale**:
the G1/8 types found are for 4, 6, 8 and 9 mm. So our own nipple is the first choice. Thread at most 7.5 mm with a 1 mm
washer, 6.5 mm with its own seal ([MECHANICS.md](MECHANICS.md)). Never NPT or R: Cumulus's 1/8 inch barb is NPT [1].

## Port order

Seen from the hose side, left to right:

| Instrument | Left | Middle | Right |
|---|---|---|---|
| LXNAV S8x/S10x [9], LX Navigation Eos [10] | Pstatic | Ptotal | TE |
| Ours, block on top of the board | **TE** | Ptotal | **Pstatic** |
| Ours, **board above the block** | Pstatic | Ptotal | TE |

Other LXNAV models were not checked. Go by the name, never by the place. After every job: test one port at a time.

## Shopping list

**Prepared only, nothing ordered.** Measure the hose in the aircraft first. Prices as read.

| What | Type | Shop |
|---|---|---|
| Hose 5 x 8, red, blue, green | Silicone, EUR 4 per m | Streckenflug [3] |
| Hose 5 x 8, clear, yellow, red | Soft PVC, 78004, EUR 1.90 | Siebert [2] |
| Hose 3/16 inch, red, blue, green | PVC, USD 1.50 per foot | Cumulus [4] |
| T-piece, metal | Winter: Siebert 78002, EUR 6.50; Cumulus 9003, USD 7 | [2] [1] |
| Straight joint, metal | Winter: Siebert 78001, EUR 4.20; Cumulus 9002, USD 5 | [2] [1] |
| Water trap | Winter 9006, 76 x 39 mm, USD 35. Siebert 78012, EUR 35.70 | [1] [2] |
| Filter with water trap | ILEC, 103 x 35 mm, USD 4.95 | Cumulus [7] |
| Spring clamps for 8 mm hose, or cinch rings | Rings: USD 2 for 10 | Cumulus [1] |
| 60 ml syringe, smooth hose clamp | For the leak test [11] | Laboratory or pharmacy |

Metal joints before plastic: plastic can have burrs [6] or be nicked, and then it leaks [1].

## Installation rules

1. **Source of pressure.** Best: own probes, or lines that no required instrument uses. A T-piece in the line of the
   airspeed indicator or altimeter makes our hoses part of **their** system: a hose that falls off here gives a wrong
   airspeed **there**. The README forbids it. If the customer wants it anyway, the technician must accept it first.
2. **TE line.** A T-piece at the panel is only allowed when all varios have pressure sensors, like ours. A vario with a
   flask must have its own branch, split near the probe. No restrictor or gust filter before the split. A filter in
   the TE line must have a rigid body [11].
3. **No TE probe:** the TE port goes to static with a T-piece, as on LXNAV [9].
   Use the static hose of our unit. Never leave the port open.
4. **Equal lengths of Pstatic and Ptotal.** Our own part: within 0.5 m, see "Conflicts".
5. **Water.** The aircraft's system must drain (CS 22.1325) [13]. Give each line a low point with a trap, below our
   unit, where it can be seen and emptied. Nipples down is right only if the hose does not then rise again without a
   trap. 10 mm of water in a line is 98 Pa: a third of the dynamic pressure at 80 km/h (*calculated*). Use the same
   type of trap in Pstatic and Ptotal.
6. **Fitting.** Cut square. Warm the hose with a hair dryer [6]. Push it over all three barbs, and hold the nipple with
   a spanner. No oil, and **no silicone sealant**: its fumes corrode instruments [11]. When removing, do not just pull.
   Cut the hose lengthwise without scratching the barbs.
7. **Clamps.** Not needed on new, tight hose. As extra safety use spring clamps or rings. **No cable ties and no wire**
   on a nipple: they press unevenly and cause leaks [6] [11].
8. **Strain relief and vibration.** Fasten each hose within about 100 mm of the block (*experience*), with a loose
   clip, not at the nipple. No kinks and no chafing (CS 22.1325) [13]. **Nothing may come near the controls.** Tie the
   TE line down over its whole length [11].
9. **Colours:** pitot red, TE green, static blue, flask yellow (slide 35 in [6]). This is a common habit, not a
   standard. Also mark both ends with the name. The aircraft may use other colours: trace every line.
10. **Never blow or suck by mouth, never use compressed air** on a line with an instrument on it. Before a line is
    blown clean, **everything** is disconnected from it, our board too.

## Tests

**Before each: tell the technician, photograph and label all hoses, change one hose at a time.**

1. **Our unit alone**, on the bench: which port is which, then the leak test in MECHANICS.md.
2. **Mind the temperature.** In a closed hose 1 °C changes the pressure by about 350 Pa (*calculated*). Our limit of
   20 Pa a minute therefore needs a temperature steady within 0.06 °C. Test in the shade, wait 5 minutes, and test with
   both pressure and suction: a leak changes direction, a temperature change does not. Half the difference is the leak.
3. **In the aircraft, each system alone.** Airspeed indicator alone first, then static with taped ports, pitot, and
   last TE. About 100 knots on the indicator (1.6 kPa), clamp, one minute, no visible movement [11]. **Slowly**: at
   least 40 s to 2 kPa, or a vario sees more than 4 m/s (*calculated*). Stay inside the range of every instrument.
   Suction on static, pressure on pitot.
4. **Limits.** No limit for gliders was found: CS-22 gives none, only drainage, no chafing, durable material [13]. For
   small aeroplanes FAR 23.1325, 2014 edition, allowed 100 feet lost in one minute, starting 1000 feet up [14]. That is
   366 Pa, far too much for a vario. **The aircraft's maintenance manual decides.**
5. **Without and with our unit** the aircraft's own instruments must show the same. Then loosen one of our hoses on
   purpose and see what they show.
6. **Remove all tape. Count the pieces.** Then test that each line is open: no pressure may be trapped.
7. An independent check before the flight, and a written record. First flight: compare airspeed with the normal
   indicator, which always decides.

## Conflicts with our other documents

| Document | What | Advice |
|---|---|---|
| [AIRDATA_SENSOR_SETTINGS.md](AIRDATA_SENSOR_SETTINGS.md), skew at most 5 ms | 3.6 ms in the board leaves **0.5 m** of hose | Keep to 0.5 m |
| The same | Pitot is often in the nose, static far back. 4 m difference alone is 12 ms | See below |
| [MECHANICS.md](MECHANICS.md), 20 Pa a minute | Hidden by temperature | Test 2 above |
| [README](airdata/README.md), "seen from the hose side" | LXNAV's order mirrored | Board above the block. The README now gives both orders |
| README, "5 mm, also sold as 3/16 inch" | Right | None |

The 12 ms is not dangerous: AIRDATA_SENSOR_SETTINGS.md's own table gives 0.16 km/h for 20 ms at 5 m/s.
So the 5 ms is a good target
for our unit, not a demand on the aircraft. LXNAV too asks for sources close together and lines about equally long for
electronic TE [9]. algorithm-engineer can measure the delay and correct for it.
Nothing else in AIRDATA_SENSOR_SETTINGS.md is against practice.

## Rules that may matter

**This is not legal advice. The customer must ask the responsible technician or the authority before anything is
connected to an aircraft.**

- **EASA aircraft:** CS-STAN issue 4, standard change CS-SC402c, covers "electrical variometers", flight computers and
  TE probes in sailplanes (ELA2). It asks for a fuse, a separate switch, crash safety, and a use that is only advisory.
  The **pilot-owner may not release it** [15]. It does not name attitude displays or self-built units. Whether ours is
  covered is **not** clear. A newer issue may exist.
- **Annex I aircraft** (for example amateur-built, or made for research) follow national rules, not EASA's [16].
- **CS 22.1325** for the static system stands in "Installation rules" 5 and 8.

## Open questions

State: [STATUS.md](team/STATUS.md), rows 9, 16 and 17. Number 4 is answered: no, the board is under the block.

1. Which aircraft, and is it an EASA or Annex I aircraft?
2. Which hose is in it? Measure inside and outside, and look for a TE probe.
3. Own probes, or a T-piece in the existing lines?
4. Board above the block: does the customer agree?
5. Try a real 5 mm hose on the first nipple: leak, pulling force, and again after a night in a freezer.

## Not verified

The outer diameter of LXNAV's and Winter's own ports. Hose tolerances. Real grip and leaks, in cold too. Leak limits of
any glider maker. Wings and Wheels refused automated reading, so it was not read directly.

## Sources

1. [Cumulus, tubing and connectors](https://www.cumulus-soaring.com/store/tubing-connectors), with
   [Winter 9001](https://www.cumulus-soaring.com/store/winter-9001),
   [Winter 9006](https://www.cumulus-soaring.com/store/winter-9006),
   [T-piece](https://www.cumulus-soaring.com/store/tubing-connector-tee) and
   [cinch rings](https://www.cumulus-soaring.com/store/tubing-cinch-ring-10-pack)
2. [Siebert, accessories for instruments][siebert]: [hose][siebert-hose], [T-piece][siebert-t]
3. [Streckenflug shop, hose 5 mm silicone](https://shop.streckenflug.at/?p=1398)
4. [Cumulus, red PVC tubing 3/16](https://www.cumulus-soaring.com/store/tubing-red-3-16)
5. [Wings and Wheels, vinyl instrument tubing](https://wingsandwheels.com/vinyl-instrument-tubing.html)
6. [J. DeRosa, Working with glider pneumatic air lines, 2026-02-23][derosa], slides 8, 22 to 27, 29, 34, 35
7. [Cumulus, ILEC air filter](https://www.cumulus-soaring.com/store/ilec-airfilter?tag=Air)
8. [Aircraft Spruce, Tygon tubing](https://www.aircraftspruce.com/catalog/appages/tygon.php)
9. [LXNAV S8x/S10x manual, rev 71, August 2025][lxnav], pages 48, 49, 89, 101
10. [LX Navigation Eos manual 1.5](https://pngc.co.uk/wp-content/uploads/2024/03/LXEos_users_manual_1_5.pdf), page 32
11. Borgelt: [installation guide, December 2008][borgelt] and
    [leak checking](http://www.borgeltinstruments.com/?page_id=252)
12. [Eldon James barb table][eldon]: 3/16 inch: barb 0.260, hole 0.127 inch; 1/4 inch: barb 0.314
13. [EASA CS-22 amendment 3](https://www.easa.europa.eu/en/downloads/131414/en), page 91
14. [14 CFR 23.1325, edition 2014][far23], paragraph (b)(2)(i)
15. [EASA CS-STAN issue 4][csstan], pages 168 and 169
16. Regulation (EU) 2018/1139, Annex I, in the
    [FAA's extract](https://www.faa.gov/sites/faa.gov/files/Annex_I_aircraft_extract.pdf)

[siebert]: https://www.siebert.aero/en/aircraft-and-airfield/aircraft-instruments/accessories-for-aircraft-instruments/
[siebert-hose]: https://www.siebert.aero/en/aircraft-and-airfield/aircraft-instruments/accessories-for-aircraft-instruments/instrument-tube/transparent
[siebert-t]: https://www.siebert.aero/en/connectors-and-branches-for-instrument-hose/t-connector
[derosa]: https://presentations.derosaweb.net/documents/Air_Lines_Working_With.pdf
[lxnav]: https://gliding.lxnav.com/wp-content/uploads/manuals/S8x-S10xManualEnglishRev71.pdf
[borgelt]: https://wingsandwheels.com/media/wysiwyg/PDF/Borgelt/instrumentinstallation.pdf
[eldon]: https://www.usplastic.com/catalog/files/specsheets/SS%20HB%20Fittings.pdf
[far23]: https://www.govinfo.gov/content/pkg/CFR-2014-title14-vol1/pdf/CFR-2014-title14-vol1-sec23-1325.pdf
[csstan]: https://www.easa.europa.eu/sites/default/files/dfu/cs-stan_issue_4.pdf
