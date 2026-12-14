# Sibling SN32F24xB firmwares for PCB 130-95102-01 (static analysis only, nothing flashed)

All images below are 65536 B, Cortex-M0 (SP 0x2000xxxx, odd reset vector). Source: SonixQMK/Mechanical-Keyboard-Database stockFWs/240B (raw .bin) plus one embedded copy in a vendor updater. Local copies: local-copy/<name>/.
Columns sim361/sim3104 = share of 24-byte code windows (first 40 KiB) equal to our donor-ek361w / donor-ek3104.

## Key findings
- Redragon K582 'K582 Update Program.exe' (inside Redragon_K582-BA_Software.zip, https://cdn.shopify.com/s/files/1/0012/4957/4961/files/Redragon_K582-BA_Software.zip, 9.4 MB) embeds ONE image at file offset 0x28fe30, 64 KiB, byte-identical to MKDB Redragon_K582_RGB_240B.bin (sha256 ead28fcd9cc5c01ef50f8c0c8a007e98c103d420de1342f191ab367e6c0726ea). Updater itself is the generic SONiX USB MCU ISP tool (checks SN32F24xB/248B).
- SonixQMK K582 keyboard.json: 21 cols A0-A14,B0-B5 (P0.0-14,P1.0-5), rows C15,D11-D7, indicators B13-15 active low, MATRIX_UNSELECT_DRIVE_HIGH (columns active LOW), RGB row pins C0,C1,C3-C12,B6-B11 (18 lines), 104 LEDs, RGB output active LOW. K556 identical pins (106 LEDs). Our verified board has columns P0.8-15,P1.0-12 driven HIGH, so K582-family firmware most likely has the EK3104 pin map that already failed (lights, no keys). K582 is the best source of the per-key LED x/y layout, not of a drop-in matrix.
- Two code families by similarity: (a) EK361W-like (our working donor): NOS C450, Blitzwolf BW-KB1, FlashQuark Horizon Z (~40% shared), LTC NB681, Rakk Lam-Ang Pro (~20%). The three ~40% ones were checked at the equivalent of donor 0x38D8: all have the 14-column limit (cmp #0xe), so none gives a 21-column scan. (b) EK3104/K582-like: all Redragon K55x/K58x, IQUNIX SLIM87/108, DareU EK1280, Perixx 428, Gamepower Ogre, SPCGear GK630, Montech MK105/TKL, Ajazz AK33 Rev2 (24-37% shared with EK3104).
- Duplicates: K557=K559=K563 (d8f0491a...), K582-PRO=K592-PRO (dd7c8470...).
- MKDB README has no USB PID column, so 0c45:8006 entries cannot be listed from it. 104/105/108-key RGB SN32F248B entries: DareU EK1280, E-Dra EK3104, Gamepower Ogre, Redragon K556/K557/K559/K563/K578/K579/K580/K580-PRO/K582/K582-PRO/K586/K586-PRO/K591/K592-PRO, Montech MK105, IQUNIX SLIM108.

## Ranking (likelihood of matching our matrix + LED map)
1. Redragon K582 (and K556): exact row pins and indicators as ours, 104/106 LEDs, but columns A0-A14/B0-B5 differ from verified P0.8-15/P1.0-12 -> likely EK3104 behaviour (lights ok, keys no). Use for LED coordinates.
2. NOS C450 / Blitzwolf BW-KB1 / FlashQuark Horizon Z: same code and pins as donor EK361W, but only 14 columns -> same numpad problem; useful only as alternate code bases for patching.
3. Redragon K580, K587, K586, K579, IQUNIX SLIM108, DareU EK1280, Gamepower Ogre, Perixx 428: other 104/108-key boards, EK3104-like family, unverified pins.
4. K582-PRO/K592-PRO, K587-PRO/K588-PRO, K586-PRO, K580-PRO: bigger code (SP 0x20000b..1b88), different generation.

## Table

| family | model | sha256 | SP | reset | sim361 | sim3104 |
|---|---|---|---|---|---|---|
| 3104/K582-like | Ajazz_AK33_RGB_Rev2_240B | 9cc152b30feee54a12dc52b6209f7633860c1449550086c46dc5d97c0d55fdee | 20000ad8 | 000076a1 | 0.02 | 0.24 |
| 3104/K582-like | DareU_EK1280_RGB_240B | 70a38de170bccb9bfbe4ff3192e59c05b6c35c7d933d66cd6b35df3f34b8bb99 | 20000aa8 | 00007c0d | 0.02 | 0.31 |
| 3104/K582-like | E-Dra_EK3104_RGB_240B | 3b975cae9961524aab0c3fb80ad3aabcfefb33ecdbd742b27a4870f50ee618ad | 20000ad0 | 00007859 | 0.02 | 1.00 |
| 3104/K582-like | Gamepower_Ogre_RGB_240B | 60023508c8f042e03d028677c30f27fb4f66e9358a2a18f9ebeefe3a5b06c6df | 20000ac0 | 0000743d | 0.02 | 0.27 |
| 3104/K582-like | IQUNIX_F60_RGB_240B | 21e6452f9dd2099da15b9ab0e444aed566a59ca5564c8b9b27688b030c3426ab | 20000aa0 | 000070b5 | 0.02 | 0.24 |
| 3104/K582-like | IQUNIX_F60_RGB_v6.17_240B | b67a6b99084dfccabace0e88eef60c9569cf440c7ecd4b8c17663dda605447a8 | 20000aa0 | 000070a5 | 0.02 | 0.24 |
| 3104/K582-like | IQUNIX_SLIM108_RGB_240B | cbaf7126e68ff7222b069f7d850e319196cf842601fe5db426956cf41630c0de | 20000aa0 | 00006e69 | 0.02 | 0.34 |
| 3104/K582-like | IQUNIX_SLIM87_RGB_240B | 6b64969483c8489e56dc1fa2d9e7ca509412ae98593dfb2d4d25c6b340957d66 | 20000aa0 | 00006e39 | 0.02 | 0.31 |
| 3104/K582-like | K582_updater_fw | ead28fcd9cc5c01ef50f8c0c8a007e98c103d420de1342f191ab367e6c0726ea | 20000ae8 | 00006fe5 | 0.02 | 0.24 |
| 3104/K582-like | Montech_MK105_RGB_ISO_240B | bbd82abd07d60d418fb6496ab1b169d892f9e8479062fa688ec1f0cd0d07f217 | 20000af8 | 00007e1d | 0.02 | 0.25 |
| 3104/K582-like | Montech_TKL_RGB_ISO_240B | 30ed7a0245dcb9ad5541d7244c89f6ce1c79235107e953ecff8e6f9595edcf8a | 20000af8 | 00007e39 | 0.02 | 0.24 |
| 3104/K582-like | Perixx_PERIBOARD428-RGB_ANSI_240B | 57cfa1911e50808be8d8ddf1cc43c5d17c9ce0b3c7a98a062a5eace5803f9954 | 20000aa0 | 00007d39 | 0.02 | 0.28 |
| 3104/K582-like | Redragon_K552_LATAM_RGB_Rev1_240B | 7529ea58748604eb0055ca26877135406c7ed5eac2c5a4e4f32fd51419f62444 | 20000aa0 | 00006a49 | 0.02 | 0.37 |
| 3104/K582-like | Redragon_K552_RGB_Rev2_240B | 4dcc5b2f9b1b18c22b57db4c4bb9f0231d27c24428ccbad261067ca2ecb35d91 | 20000aa0 | 000069d1 | 0.02 | 0.32 |
| 3104/K582-like | Redragon_K553_RGB_Rev1_240B | ac2f967571a0fb9f1b25c99ba780c292611ec899c025293cb37de598c9a06f1a | 20000aa0 | 00006a49 | 0.02 | 0.37 |
| 3104/K582-like | Redragon_K556-DE_RGB_240B | 6f247ca34b3d57bcbdfdf7866bfe10602e7dc23868982987b4442c35ee910e8a | 20000ae8 | 00006fc5 | 0.02 | 0.23 |
| 3104/K582-like | Redragon_K556_RGB_240B | 3ad8560482ecaacb62691b54dac808abe7d45c80d70d5d7fe0a00e6e46e0657e | 20000ae8 | 00006f41 | 0.02 | 0.24 |
| 3104/K582-like | Redragon_K557_RGB_240B | d8f0491aad9017a83287a8c89e484923f139517711a735c7b4a0e082dc47ce1c | 20000ae8 | 00006fe5 | 0.02 | 0.23 |
| 3104/K582-like | Redragon_K559_RGB_240B | d8f0491aad9017a83287a8c89e484923f139517711a735c7b4a0e082dc47ce1c | 20000ae8 | 00006fe5 | 0.02 | 0.23 |
| 3104/K582-like | Redragon_K563_RGB_240B | d8f0491aad9017a83287a8c89e484923f139517711a735c7b4a0e082dc47ce1c | 20000ae8 | 00006fe5 | 0.02 | 0.23 |
| 3104/K582-like | Redragon_K578_RGB_240B | 632872ccf6ca5db902015dffe0292cd334a9c210649e5cbc70c0ad27ef037e8b | 20000ae8 | 00006fe5 | 0.02 | 0.24 |
| 3104/K582-like | Redragon_K579_RGB_240B | 4ae14fcbfd0d6596610cac5edf74b0ce22ba50414dab7de251e61ab2ba7f2656 | 20000aa8 | 00007629 | 0.02 | 0.25 |
| 3104/K582-like | Redragon_K580-PRO_RGB_240B | c2591b40a77a1ffd9a34e4394ad327cc1caf103abadc10711682819dbd2a0731 | 20000b70 | 00008429 | 0.02 | 0.19 |
| 3104/K582-like | Redragon_K580_RGB_240B | 186868e35fa13d826e6d6e510a675c7eb6ed776ea6a74c524dfd007875df2ecc | 20000ab0 | 00007995 | 0.02 | 0.24 |
| 3104/K582-like | Redragon_K582-PRO_RGB_240B | dd7c8470c527f66843f46c1066f21610b488b8ecdf914fd5bc3b94df36ffba29 | 20000ae0 | 000073a1 | 0.02 | 0.27 |
| 3104/K582-like | Redragon_K582_RGB_240B | ead28fcd9cc5c01ef50f8c0c8a007e98c103d420de1342f191ab367e6c0726ea | 20000ae8 | 00006fe5 | 0.02 | 0.24 |
| 3104/K582-like | Redragon_K586-PRO_RGB_240B | 61cd7bbcfc1a8525b0dbcdf1619de0bba96395731d784d83a300ccb795ee36fa | 20000c18 | 00009079 | 0.02 | 0.17 |
| 3104/K582-like | Redragon_K586_RGB_240B | 0c6a43a0c3ef149bfade657515cd9d63e8e9cbad275f68e920b45b26230664a1 | 20000b48 | 00008625 | 0.02 | 0.22 |
| 3104/K582-like | Redragon_K587-PRO_RGB_240B | 04e6ea0219603e2a19fdf6a6c44f989a6fe5a282a181e325f3ea1a048d3bc4ce | 20001b88 | 00009335 | 0.02 | 0.16 |
| 3104/K582-like | Redragon_K587_RGB_240B | 7f311b9810b8c7e0d695695cd2da85c993245dc1a3776b4a36f9413d49f9147d | 20000ab8 | 00007ff1 | 0.02 | 0.23 |
| 3104/K582-like | Redragon_K588-PRO_RGB_240B | 3d3faa5c03d0a5326b6941b91705bcf7c4c2f156d754909cc67bd2468bc2c59d | 20001b88 | 00009289 | 0.02 | 0.16 |
| 3104/K582-like | Redragon_K591_RGB_240B | 74d1d6aef97ed460f7513e4d80b12cd4444e24303619a1f70512c64b8145db84 | 20000ab0 | 000071ed | 0.02 | 0.32 |
| 3104/K582-like | Redragon_K592-PRO_RGB_240B | dd7c8470c527f66843f46c1066f21610b488b8ecdf914fd5bc3b94df36ffba29 | 20000ae0 | 000073a1 | 0.02 | 0.27 |
| 3104/K582-like | Redragon_K607_RGB_240B | 27ab5f41108d3afc3564d1d07843ba9078993b6ca2cfa6b3a603afd0b8dada3c | 20000aa0 | 00006b41 | 0.02 | 0.31 |
| 3104/K582-like | Redragon_K630_RGB_240B | 9edf1d902a356b4f2d3b0ddb0990013a12194c79d0cb1ccb90786ed6d3ea3f8e | 20000ad8 | 000073d9 | 0.02 | 0.20 |
| 3104/K582-like | SPCGear_GK630_RGB_240B | 9fcdd8b4d8370a33e10f272045e9cdd5aa55d73824d39b79b50c302c7c114463 | 20000ae0 | 000077f1 | 0.02 | 0.27 |
| 361W-like | Blitzwolf_BW-KB1_RGB_v1.01_240B | 9d114740cb2c399da5eef41c56830029785786af58b69c4b9cc53d2b32a5eae6 | 200015a8 | 000065d1 | 0.41 | 0.02 |
| 361W-like | E-Dra_EK361W_RGB_240B | 2ed2b2aea2c9358919f5fb5bae290405b99e5667d64d74e34c2ab4dd609bed2c | 200015a0 | 0000602d | 1.00 | 0.03 |
| 361W-like | FlashQuark_Horizon_Z_v1.1_240B | 0c96e582a4bad5ac172d4a4af62214c8dcb44d1a670d44baaeeaf9aedb9ff946 | 200015c0 | 00006571 | 0.40 | 0.02 |
| 361W-like | LTC_NB681_RGB_Rev1_240B | 7164b90a35ef67ea71c30e7218190b3c0ba32370c5759d141f65e59c3f28bc2f | 200015c8 | 0000692d | 0.21 | 0.02 |
| 361W-like | NOS_C450_RGB_240B | 3ee8d9116b94405f194df67c3d4389829ecc2150df95d8c78f3f069511f3ef09 | 20001598 | 000060f9 | 0.42 | 0.03 |
| 361W-like | Rakk_Lam_Ang_Pro_RGB_REV01_240B | 10bc2d4e91b14c959eeb454f912ed5dcb95d40a0e854258eb4383bc8b04392fb | 20001880 | 00006fcd | 0.18 | 0.02 |
| other | E-Dra_EK308_RGB_240B | f287c707dbc8776af29a963e58e8292cd5c2f1a0e743b8bd492ca0005fdea6d1 | 20001678 | 00007d9d | 0.02 | 0.01 |
| other | FLesports_FL980_RGB_BT5_240B | a50c9b55ca8fc73e3aacb7f5af83645140275ace1fd0b5f5241dd56e851822a9 | 20000eb0 | 000001cd | 0.02 | 0.01 |
| other | Keychron_K1-104_RGB_Rev1_v1.0_240B | f811a82490228ba7a9f5f43970199960886c451c2161fd5fe947703e0589be24 | 20001a10 | 00007fcd | 0.02 | 0.01 |
| other | Keychron_K1-104_RGB_Rev1_v1.1_240B | 37cf054844adf7e779c2fd80dec5b32db560a53ada4fa82062b2867a9392ed64 | 20001a10 | 00007fcd | 0.02 | 0.01 |
| other | Keychron_K1-104_RGB_Rev1_v1.2_240B | 0d7945ca6ac63ebb5163cf1999f4215533476198888cf19b7323f07f4c3f251c | 20001a18 | 00006fc5 | 0.01 | 0.01 |
| other | Keychron_K1-104_RGB_Rev4_ANSI_v1.04_240B | 4c01cb0f1a8ccf59635f2f77692a89eb84afd97e975800358aa04242ca4e0205 | 20001758 | 00005c69 | 0.04 | 0.01 |
| other | Keychron_K10_RGB_v1.05_240B | bb887749c8191cf7675bddb5164d440524e8b24dfb7fddf1aa95bb6e37410d46 | 20001768 | 00005ff9 | 0.06 | 0.01 |
| other | Redragon_K530_RGB_240B | 46a65c95e1191c864b6e8368a298cd386406f052b9fd01fac96bd999a231c4cc | 20000e90 | 00009f75 | 0.01 | 0.11 |

## Searches / fetches that failed or were dead ends
- github.com/cvbicwh/rk918_rk919_re: 404 via API, 404 via github.yxlr123.workers.dev proxy mirror; no repo found by gh search (rk918/rk919).
- Weeabo-Inc/keyboard-research: SN32F290 Aula S98Pro (0c45:800A), different MCU; no usable image. Weeabo-Inc/sonix-rs and menaceXnadin/sonix-kb-flasher: tools only, no firmware blobs.
- Redragon K556 driver (Redragon_K556RGB_Mechanical_Keyboard.exe, 6.3 MB) and K582 RGB driver exe: no embedded firmware (no vector table, no HEX).
- DaCukiMonsta/ck104-patch update_firmware.exe (Motospeed CK104): Sinowealth (VID 258A), not SONiX; no image found. Discard.
- Web searches for E-Dra EK361W/EK3104 drivers, VSG Alnilam VG-KM983 driver, Aula/Havit/Ajazz/Motospeed SONiX updaters, archive.org captures: nothing usable. redragonshop.com pages only list drivers/manuals; K582 is the only Redragon page with an 'Update Program'.
