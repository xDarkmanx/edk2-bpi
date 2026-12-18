# Board artifacts (BPI-R4)

English | [Русская версия](README_ru.md)

Reference captures from the Banana Pi BPI-R4 taken on 2026-12-11, before the
port had its own TF-A build. They are what the firmware is compared against.

| File | What it is |
|---|---|
| `netrix-live.dtb` / `.dts` | device tree the board runs with under the netrix kernel (live tree, decompiled) |
| `bpi-r4-boot.dtb` / `.dts` | device tree handed to the kernel at boot (the loader's tree, decompiled) |
| `config-6.12.92-netrix` | kernel configuration of the netrix kernel 6.12.92 running on the board |
| `docstext/datasheet.txt`, `registers-part1.txt`, `registers-part2.txt` | text extracts of the MT7988A datasheet and the Registers Part 1 / Part 2 documents (the PDFs are in `references/docs`); the register chapters the drivers were written from |
| `sd-bl2.img`, `sd-fip.bin` | raw dumps of the `bl2` and `fip` areas of a working SD card: the reference BL2 (DRAM init, 8 GiB DDR4) and the reference FIP (BL31 + U-Boot) |
