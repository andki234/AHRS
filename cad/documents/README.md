# Data sheets for the air data board

**The PDF files belong to their makers and are not under this project's licence (GPL).** They are copies for our own
work. Check the makers' terms before the PDFs are published or passed on. The two Markdown files are part of the
project.

What the documents say about the layout: [LAYOUT_REQUIREMENTS.md](LAYOUT_REQUIREMENTS.md).

| File | Part | Document, revision | Source | Date | SHA-256 |
|---|---|---|---|---|---|
| [BMP581][f1] | BMP581 (U2, U3, U4) | BST-BMP581-DS004-13 | [address][s1] | 2026-12-25 | Below |
| [BMP5xy][f2] | BMP581, mounting | BST-BMP5xy-HS000-00, rev 1.0, 2021-07 | [address][s2] | 2026-12-25 | Below |
| [LP5907][f3] | LP5907MFX-3.3 (U1) | SNVS798Q, 2025-07 | [address][s3] | 2026-12-25 | Below |
| [TCA9548A][f4] | TCA9548APWR (U5) | SCPS207H, 2024-09 | [address][s4] | 2026-12-25 | Below |
| [USBLC6][f5] | USBLC6-2SC6 (D1) | DS4260 rev 7 | [address][s5] | 2026-12-25 | Below |
| [SM04B][f6] | SM04B-GHS-TB (J1) | eGH, no revision given | [address][s6] | 2026-12-25 | Below |
| [BLM18KG601SN1D][f7] | BLM18KG601SN1D (FB1) | JENF243A-0003AC-01 | [address][s7] | 2026-12-25 | Below |
| [CL05][f8] | CL21A, CL10A, CL05B, CL05A (all C) | MLCC catalogue, 2015-11 | [address][s8] | 2026-12-25 | Below |
| [0402WGF][f9] | 0402WGF (R1 to R12). R13 was 1206W4F | V.3, 2019-02-12 | [address][s9] | 2026-12-25 | Below |
| [ESP32-S3][f10] | The S3 chip on the dev board | Version 2.2 | [address][s10] | 2026-12-25 | Below |
| [WROOM-2][f11] | Module that fits the dev board's memory (not confirmed) | Version 1.7 | [address][s11] | 2026-12-25 | Below |
| [DevKitC-1][f12] | Dev board, schematic V1.1. Ours is not identified | 2022-11-30 | [address][s12] | 2026-12-25 | Below |
| [CRCW-HP][f13] | CRCW120610R0FKEAHP (R13) | 20043, 2026-03-17 | [address][s13] | 2026-12-25 | Below |

## SHA-256 and full file names

```
ddcf4202c4fdf2ab6ad86f22b67ba4d2471d76b9ce510397cacfe398400ab439
    BMP581-Bosch-BST-BMP581-DS004-13.pdf
f551f3226712b34592c448cae77d589fdaccf9361db23eb59a0c4eca2e2c1cb3
    BMP5xy-Bosch-handling-soldering-mounting-BST-BMP5xy-HS000-00.pdf
f5deda2f0cd6f251622fa0fbb57fd0ddff831b797f96b9a0a53ed35059e1c4ba
    LP5907-TI-SNVS798Q.pdf
2137822fd7128945ea44e83f4e100a932b30964d763715eeffe217ee6080a2dc
    TCA9548A-TI-SCPS207H.pdf
bc30154f310cd631043214ed52571daefe04270587ec55072d49a23bd18b9068
    USBLC6-2-ST-DS4260-rev7.pdf
b1dcb317b6b9a4fbbedd2dbf42c64c95306a252d23de8933b85fcf161240b722
    SM04B-GHS-TB-JST-eGH.pdf
f2b3b23d6ae4da86504c9a7e7893101bb1edb7bca93ec37ce86eff580ff8c099
    BLM18KG601SN1D-Murata-JENF243A-0003AC-01.pdf
96baebe4bd0ce363e87be28b5b003f511f1502e084a6fc4f02333ded56c808f6
    CL05-CL10-CL21-Samsung-MLCC-catalogue-2015-11.pdf
11cd644d5d8a34a6d12775afb80bf58d8fc11f0c3b700dbd0f7a59942ceaa5ef
    0402WGF-1206W4F-UNI-ROYAL-thick-film-V3.pdf
2d5a7cb7fd559d8d972bd88db32669c0196d23f22d7afaafb0f63d099b589a3f
    ESP32-S3-Espressif-datasheet-v2.2.pdf
ff9fc6dcfa9be2bb9f31944d6aa40bf0b6185fce69c4bb4e108ff56d54434185
    ESP32-S3-WROOM-2-Espressif-datasheet-v1.7.pdf
f116b5d9f1fdce126e9a63d8450388eb11295d8322d831502fbc9729442b72e4
    ESP32-S3-DevKitC-1-V1.1-schematic-Espressif-2022-11-30.pdf
5d53139a59e9b37a4ea5eec033d759caef9704cb3fdaaa1c457f572b43c7a5f8
    CRCW-HP-Vishay-20043-2026-03-17.pdf
```

## Notes

- Each file was opened, and its text or pages show the part it is named after.
- The four files already here (BMP581, LP5907, TCA9548A, USBLC6-2) were first fetched on 2026-12-24, and again on
  2026-12-25 from the address in the table, with the same SHA-256.
- **Samsung:** the only sheet LCSC links to for all four capacitors is a general catalogue from 2015. It lists all
  four without the last letter, and has no curve for each part of how the capacitance falls with voltage.
- **Murata:** the sheet LCSC links to. Murata's own server answered with an error (500). A search shows a later
  revision, JENF243A_0003AL-01, that was not fetched.
- **Bosch and JST:** their PDFs limit copying and changes. They open without a password.
- **Not stored:** JLCPCB's limits and stackup are web pages. The values, addresses and date are in
  LAYOUT_REQUIREMENTS.md.

[f1]: BMP581-Bosch-BST-BMP581-DS004-13.pdf
[s1]: https://www.bosch-sensortec.com/media/boschsensortec/downloads/datasheets/bst-bmp581-ds004.pdf
[f2]: BMP5xy-Bosch-handling-soldering-mounting-BST-BMP5xy-HS000-00.pdf
[s2]: https://www.bosch-sensortec.com/media/boschsensortec/downloads/handling_soldering_mounting_instructions/bst-bmp5xy-hs000.pdf
[f3]: LP5907-TI-SNVS798Q.pdf
[s3]: https://www.ti.com/lit/ds/symlink/lp5907.pdf
[f4]: TCA9548A-TI-SCPS207H.pdf
[s4]: https://www.ti.com/lit/ds/symlink/tca9548a.pdf
[f5]: USBLC6-2-ST-DS4260-rev7.pdf
[s5]: https://www.st.com/resource/en/datasheet/usblc6-2.pdf
[f6]: SM04B-GHS-TB-JST-eGH.pdf
[s6]: https://www.jst-mfg.com/product/pdf/eng/eGH.pdf
[f7]: BLM18KG601SN1D-Murata-JENF243A-0003AC-01.pdf
[s7]: https://datasheet.lcsc.com/datasheet/pdf/2d503a4b167da9bb5d0eb4a3fa711314.pdf?productCode=C85833
[f8]: CL05-CL10-CL21-Samsung-MLCC-catalogue-2015-11.pdf
[s8]: https://datasheet.lcsc.com/datasheet/pdf/02336ea48ea44ca18c72517dd3cb7b47.pdf?productCode=C15850
[f9]: 0402WGF-1206W4F-UNI-ROYAL-thick-film-V3.pdf
[s9]: https://datasheet.lcsc.com/datasheet/pdf/0a975aaa49b7c97f38a963127be4a823.pdf?productCode=C25879
[f10]: ESP32-S3-Espressif-datasheet-v2.2.pdf
[s10]: https://documentation.espressif.com/esp32-s3_datasheet_en.pdf
[f11]: ESP32-S3-WROOM-2-Espressif-datasheet-v1.7.pdf
[s11]: https://documentation.espressif.com/esp32-s3-wroom-2_datasheet_en.pdf
[f12]: ESP32-S3-DevKitC-1-V1.1-schematic-Espressif-2022-11-30.pdf
[s12]: https://dl.espressif.com/dl/schematics/SCH_ESP32-S3-DevKitC-1_V1.1_20221130.pdf
[f13]: CRCW-HP-Vishay-20043-2026-03-17.pdf
[s13]: https://www.vishay.com/docs/20043/crcwhpe3.pdf
