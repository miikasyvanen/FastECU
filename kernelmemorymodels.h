#ifndef KERNELMEMORYMODELS_H
#define KERNELMEMORYMODELS_H

#include <stdint.h>

enum mcu_type {
    M32R_128KB,
    M32R_256KB,
    M32R_384KB,
    M32R_512KB,
    M32R_512KB_1block,
    M32R_512KB_4blocks,
    MC68HC16Y5,
    MC68HC16Y5_TPU,
    SH7051,
    SH7054,
    SH7055,
    SH7058,
    SH7058_1block,
    SH7058d,
    SH7059d,
    SH72543d,
    SH72531,
    N83M_4MB,
    N83M_1_5MB,
    SH72543R,
    SH72544R,
    SH7059,
    RH850_DI,
    MH8104,
    MH5006,
    MH8111,
    M3779x,
    M3775x,
    SH_INVALID
};

struct flashblock {
    uint32_t start;
    uint32_t len;
};

struct ramblock {
    uint32_t start;
    uint32_t len;
};

struct kernelblock {
    uint32_t start;
    uint32_t len;
};

struct eepromblock {
    uint32_t start;
    uint32_t len;
};

struct flashdev_t {
    const char *name;		// like "7058", for UI convenience only
    enum mcu_type mcutype;

    const uint32_t romsize;		//in bytes
    const unsigned numblocks;
    const struct flashblock *fblocks;
    const struct ramblock *rblocks;
    const struct kernelblock *kblocks;
    const struct eepromblock *eblocks;

};

/* list of all defined flash devices */
//extern const struct flashdev_t flashdevices[];

const struct flashblock fblocks_SH72543d[] = {
//    {0x00000000,    0x00008000},
    {0x00008000,    0x001F7F00},
/*
    {0x00000000,    0x00002000},
    {0x00002000,    0x00002000},
    {0x00004000,    0x00002000},
    {0x00006000,    0x00002000},
    {0x00008000,    0x00002000},
    {0x0000A000,    0x00002000},
    {0x0000C000,    0x00002000},
    {0x0000E000,    0x00002000},
    {0x00010000,    0x00010000},
    {0x00020000,    0x00010000},
    {0x00030000,    0x00010000},
    {0x00040000,    0x00010000},
    {0x00050000,    0x00010000},
    {0x00060000,    0x00010000},
    {0x00070000,    0x00010000},
    {0x00080000,    0x00010000},
    {0x00090000,    0x00010000},
    {0x000A0000,    0x00020000},
    {0x000C0000,    0x00020000},
    {0x000E0000,    0x00020000},
    {0x00100000,    0x00020000},
    {0x00120000,    0x00020000},
    {0x00140000,    0x00020000},
    {0x00160000,    0x00020000},
    {0x00180000,    0x00020000},
    {0x001A0000,    0x00020000},
    {0x001C0000,    0x00020000},
    {0x001E0000,    0x00020000},
*/
    };

const struct ramblock rblocks_SH72543d[] = {
    {0xFFF80000,    0x00004000},
    {0xFFF84000,    0x00004000},
    {0xFFF88000,    0x00004000},
    {0xFFF8C000,    0x00004000},
    {0xFFF90000,    0x00004000},
    {0xFFF94000,    0x00004000},
    {0xFFF98000,    0x00004000},
    {0xFFF9C000,    0x00004000},
    };

const struct kernelblock kblocks_SH72543d[] = {
    {0xFFF80000,    0xFFF9FFFF},
    };

const struct eepromblock eblocks_SH72543d[] = {
    {0x00000000,    0x00000100},
    };

/* flash block definitions */
const struct flashblock fblocks_SH7059d[] = {
    {0x00000000,    0x00001000},
    {0x00001000,    0x00001000},
    {0x00002000,    0x00001000},
    {0x00003000,    0x00001000},
    {0x00004000,    0x00001000},
    {0x00005000,    0x00001000},
    {0x00006000,    0x00001000},
    {0x00007000,    0x00001000},
    {0x00008000,    0x00018000},
    {0x00020000,    0x00020000},
    {0x00040000,    0x00020000},
    {0x00060000,    0x00020000},
    {0x00080000,    0x00040000},
    {0x000C0000,    0x00040000},
    {0x00100000,    0x00040000},
    {0x00140000,    0x00040000},
    };

const struct ramblock rblocks_SH7059d[] = {
    {0xFFFE8000,    0x00009000},//0xFFFFBFFF // 36k
};

const struct kernelblock kblocks_SH7059d[] = {
    {0xFFFE8000,    0x00009000},//0xFFFFBFFF // 36k
};

const struct eepromblock eblocks_SH7059d[] = {
    {0x00000000,    0x00000100},
    };

/* flash block definitions */
const struct flashblock fblocks_SH7058d[] = {
    {0x00000000,    0x00001000},
    {0x00001000,    0x00001000},
    {0x00002000,    0x00001000},
    {0x00003000,    0x00001000},
    {0x00004000,    0x00001000},
    {0x00005000,    0x00001000},
    {0x00006000,    0x00001000},
    {0x00007000,    0x00001000},
    {0x00008000,    0x00018000},
    {0x00020000,    0x00020000},
    {0x00040000,    0x00020000},
    {0x00060000,    0x00020000},
    {0x00080000,    0x00020000},
    {0x000A0000,    0x00020000},
    {0x000C0000,    0x00020000},
    {0x000E0000,    0x00020000},
    };

const struct ramblock rblocks_SH7058d[] = {
    {0xFFFF3000,    0x00009000},//0xFFFFBFFF // 36k
};

const struct kernelblock kblocks_SH7058d[] = {
    {0xFFFF4000,    0x00009000},//0xFFFFBFFF // 36k
};

const struct eepromblock eblocks_SH7058d[] = {
    {0x00000000,    0x00000100},
    };

const struct flashblock fblocks_SH7058[] = {
    {0x00000000,    0x00001000},
    {0x00001000,    0x00001000},
    {0x00002000,    0x00001000},
    {0x00003000,    0x00001000},
    {0x00004000,    0x00001000},
    {0x00005000,    0x00001000},
    {0x00006000,    0x00001000},
    {0x00007000,    0x00001000},
    {0x00008000,    0x00018000},
    {0x00020000,    0x00020000},
    {0x00040000,    0x00020000},
    {0x00060000,    0x00020000},
    {0x00080000,    0x00020000},
    {0x000A0000,    0x00020000},
    {0x000C0000,    0x00020000},
    {0x000E0000,    0x00020000},
};

const struct ramblock rblocks_SH7058[] = {
    {0xFFFF3000,    0x00009000},//0xFFFFBFFF // 36k
};

const struct kernelblock kblocks_SH7058[] = {
    {0xFFFF3000,    0x00009000},//0xFFFFBFFF // 36k
};

const struct eepromblock eblocks_SH7058[] = {
    {0x00000000,    0x00000100},
    };

const struct flashblock fblocks_SH7058_1block[] = {
    {0x00000000,    0x00100000},
};

const struct flashblock fblocks_SH72531[] = {
    {0x00000000,    0x00008000},
    {0x00008000,    0x00137F00},
    {0x0013FF00,    0x00000100},
    };

const struct flashblock fblocks_N83M_4MB[] = {
    {0x08F9C000,    0x00010000},
    {0x08FAC000,    0x003D3F00},
    {0x0937FF00,    0x00000100},
    };

const struct flashblock fblocks_N83M_1_5MB[] = {
    {0x08F9C000,    0x00010000},
    {0x08FAC000,    0x00173F00},
    {0x0911FF00,    0x00000100},
    };

const struct flashblock fblocks_SH72543R[] = {
    {0x00000000,    0x00006000},
    {0x00006000,    0x001FA000},
};

// Hitachi SH72544R, 2.5 MB (Subaru 2019+ FA20DIT, e.g. Levorg 2.0 STI LF9F000R, WRX LF9G...):
// the boot block's flash table runs to 0x27FFFF and the diagnostic memory window is 0..0x27FFFF.
const struct flashblock fblocks_SH72544R[] = {
    {0x00000000,    0x00006000},
    {0x00006000,    0x0027A000},
};

// Hitachi SH7059, 1.5 MB (Subaru Forester 2013+ 2.0 turbo SJ, e.g. AF5G200D): the SH72543R boot block design with the window from 0x8000:
// flash blocks 8..15 0x8000-0x17FFFF, 34 limits 0x8000 / 0x180000, markers 0x8000 = 0x5555 / 0x17FFF2 = 0xAAAA, sum 0x8000..0x17FFFF = 0x5AA5.
const struct flashblock fblocks_SH7059[] = {
    {0x00000000,    0x00008000},
    {0x00008000,    0x00178000},
};

// Renesas RH850 (Subaru 2022+ DIT, "LHB*" calibrations). The image file covers CPU 0x10000-0x3FFFFF (file offset 0 is
// CPU 0x10000, 4032 KB); the boot area 0x0-0xFFFF is not part of it. One block: used for the ROM size check only.
const struct flashblock fblocks_RH850_DI[] = {
    {0x00000000,    0x003F0000},
};

const struct flashblock fblocks_SH7055[] = {
    {0x00000000,    0x00001000},
    {0x00001000,    0x00001000},
    {0x00002000,    0x00001000},
    {0x00003000,    0x00001000},
    {0x00004000,    0x00001000},
    {0x00005000,    0x00001000},
    {0x00006000,    0x00001000},
    {0x00007000,    0x00001000},
    {0x00008000,    0x00008000},
    {0x00010000,    0x00010000},
    {0x00020000,    0x00010000},
    {0x00030000,    0x00010000},
    {0x00040000,    0x00010000},
    {0x00050000,    0x00010000},
    {0x00060000,    0x00010000},
    {0x00070000,    0x00010000},
};

const struct ramblock rblocks_SH7055[] = {
    {0xFFFF6000,    0x00006000},//0xFFFFBFFF // 24k
};

const struct kernelblock kblocks_SH7055[] = {
    {0xFFFF6004,    0x00006000},//0xFFFFBFFF // 24k
};

const struct eepromblock eblocks_SH7055[] = {
    {0x00000000,    0x00000100},
};

// SH7054F (Denso K-Line TCU): 384 kB flash, 4 kB x 8, 32 kB, 64 kB x 5 (EB0..EB13), 16 kB RAM 0xFFFF8000-0xFFFFBFFF
const struct flashblock fblocks_SH7054[] = {
    {0x00000000,    0x00001000},
    {0x00001000,    0x00001000},
    {0x00002000,    0x00001000},
    {0x00003000,    0x00001000},
    {0x00004000,    0x00001000},
    {0x00005000,    0x00001000},
    {0x00006000,    0x00001000},
    {0x00007000,    0x00001000},
    {0x00008000,    0x00008000},
    {0x00010000,    0x00010000},
    {0x00020000,    0x00010000},
    {0x00030000,    0x00010000},
    {0x00040000,    0x00010000},
    {0x00050000,    0x00010000},
};

const struct ramblock rblocks_SH7054[] = {
    {0xFFFF8000,    0x00004000},//0xFFFFBFFF // 16k
};

const struct kernelblock kblocks_SH7054[] = {
    {0xFFFF8004,    0x00003FFC},//0xFFFFBFFF
};

const struct eepromblock eblocks_SH7054[] = {
    {0x00000000,    0x00000100},
};

const struct flashblock fblocks_SH7051[] = {
    {0x00000000,    0x00040000},
};

const struct ramblock rblocks_SH7051[] = {
    {0xFFFFD800,    0x00002800},//0xFFFFFFFF  // 10k
};

const struct kernelblock kblocks_SH7051[] = {
    {0xFFFFD800,    0x00002800},//0xFFFFFFFF  // 10k
};

const struct eepromblock eblocks_SH7051[] = {
    {0x00000000,    0x00000100},
};

const struct flashblock fblocks_M3779x[] = {
    {0x00008000,    0x0000FFFF},
    };

const struct ramblock rblocks_M3779x[] = {
    {0x00001000,    0x000014FF},
    };

const struct kernelblock kblocks_M3779x[] = {
    {0x00000000,    0x00000100},
    };

const struct eepromblock eblocks_M3779x[] = {
    {0x00000000,    0x00000100},
    };

const struct flashblock fblocks_M3775x[] = {
    {0x00001000,    0x0000FFFF},
    };

const struct ramblock rblocks_M3775x[] = {
    {0x00001000,    0x000014FF},
    };

const struct kernelblock kblocks_M3775x[] = {
    {0x00000000,    0x00000100},
    };

const struct eepromblock eblocks_M3775x[] = {
    {0x00000000,    0x00000100},
    };

const struct flashblock fblocks_MC68HC16Y5_TPU[] = {
    {0x00060000,    0x00001000},
    {0x00061000,    0x00001000},
    {0x00062000,    0x00001000},
    {0x00063000,    0x00001000},
    };

const struct flashblock fblocks_MC68HC16Y5[] = {
    {0x00000000,    0x00004000},
    {0x00004000,    0x00004000},
    {0x00008000,    0x00004000},
    {0x0000C000,    0x00004000},
    {0x00010000,    0x00004000},
    {0x00014000,    0x00004000},
    {0x00018000,    0x00004000},
    {0x0001C000,    0x00004000},
    {0x00028000,    0x00004000},
    {0x0002C000,    0x00004000},
    };

const struct ramblock rblocks_MC68HC16Y5[] = {
    {0x00020000,    0x00008000},
};

const struct kernelblock kblocks_MC68HC16Y5[] = {
    {0x00020000,    0x00008000},
};

const struct eepromblock eblocks_MC68HC16Y5[] = {
    {0x00000000,    0x00000100},
};

const struct flashblock fblocks_M32R_128KB[] = {
    {0x00000000,    0x00010000},
    {0x00010000,    0x00010000},
};

const struct ramblock rblocks_M32R_128KB[] = {
    {0x00801000,    0x00001800},
};

const struct kernelblock kblocks_M32R_128KB[] = {
    {0x00801000,    0x00001800},
};

const struct eepromblock eblocks_M32R_128KB[] = {
    {0x00000000,    0x00000100},
};

const struct flashblock fblocks_M32R_256KB[] = {
    {0x00000000,    0x00004000},
    {0x00004000,    0x00002000},
    {0x00006000,    0x00002000},
    {0x00008000,    0x00008000},
    {0x00010000,    0x00010000},
    {0x00020000,    0x00010000},
    {0x00030000,    0x00010000},
};

const struct ramblock rblocks_M32R_256KB[] = {
    {0x00804000,    0x00004000},
};

const struct kernelblock kblocks_M32R_256KB[] = {
    {0x00804000,    0x00004000},
};

const struct eepromblock eblocks_M32R_256KB[] = {
    {0x00000000,    0x00000100},
};

const struct flashblock fblocks_M32R_384KB[] = {
    {0x00000000,    0x00004000},
    {0x00004000,    0x00002000},
    {0x00006000,    0x00002000},
    {0x00008000,    0x00008000},
    {0x00010000,    0x00010000},
    {0x00020000,    0x00010000},
    {0x00030000,    0x00010000},
    {0x00040000,    0x00010000},
    {0x00050000,    0x00010000},
};

const struct ramblock rblocks_M32R_384KB[] = {
    {0x00804000,    0x00008000},
};

const struct kernelblock kblocks_M32R_384KB[] = {
    {0x00804000,    0x00008000},
};

const struct eepromblock eblocks_M32R_384KB[] = {
    {0x00000000,    0x00000100},
};

const struct flashblock fblocks_M32R_512KB[] = {
    {0x00000000,    0x00004000},
    {0x00004000,    0x00002000},
    {0x00006000,    0x00002000},
    {0x00008000,    0x00008000},
    {0x00010000,    0x00010000},
    {0x00020000,    0x00010000},
    {0x00030000,    0x00010000},
    {0x00040000,    0x00010000},
    {0x00050000,    0x00010000},
    {0x00060000,    0x00010000},
    {0x00070000,    0x00010000},
};

const struct flashblock fblocks_M32R_512KB_1block[] = {
    {0x00000000,    0x00080000},
};

const struct flashblock fblocks_M32R_512KB_4blocks[] = {
    {0x00000000,    0x00004000},
    {0x00004000,    0x00002000},
    {0x00006000,    0x00002000},
    {0x00008000,    0x00078000},
};

const struct ramblock rblocks_M32R_512KB[] = {
    {0x00804000,    0x0000A000},
};

const struct kernelblock kblocks_M32R_512KB[] = {
    {0x00804000,    0x0000A000},
};

const struct eepromblock eblocks_M32R_512KB[] = {
    {0x00000000,    0x00000100},
};

const struct flashblock fblocks_MH8104[] = {
    {0x00000000,    0x00004000},
    {0x00004000,    0x00002000},
    {0x00006000,    0x00002000},
    {0x00008000,    0x00078000},
};

const struct ramblock rblocks_MH8104[] = {
    {0x00804000,    0x0000A000},
};

const struct kernelblock kblocks_MH8104[] = {
    {0x00804000,    0x0000A000},
};

const struct eepromblock eblocks_MH8104[] = {
    {0x00000000,    0x00000100},
};

const struct flashblock fblocks_MH5006[] = {
    {0x00000000,    0x00004000},
    {0x00004000,    0x00002000},
    {0x00006000,    0x00002000},
    {0x00008000,    0x000F8000},
};

const struct ramblock rblocks_MH5006[] = {
    {0x00804000,    0x0000A000},
};

const struct kernelblock kblocks_MH5006[] = {
    {0x00804000,    0x0000A000},
};

const struct eepromblock eblocks_MH5006[] = {
    {0x00000000,    0x00000100},
};

const struct flashblock fblocks_MH8111[] = {
    {0x00000000,    0x00040000},
    {0x00040000,    0x00020000},
    {0x00060000,    0x00020000},
    {0x00080000,    0x00100000},
};

const struct ramblock rblocks_MH8111[] = {
    {0x00804000,    0x0000A000},
};

const struct kernelblock kblocks_MH8111[] = {
    {0x00804000,    0x0000A000},
};

const struct eepromblock eblocks_MH8111[] = {
    {0x00000000,    0x00000100},
};

// name mcutype romsize numblocks fblocks rblocks kblocks eblocks;
const struct flashdev_t flashdevices[] = {
    { "M32R_128KB", M32R_128KB, 128 * 1024, 2, fblocks_M32R_128KB, rblocks_M32R_128KB, kblocks_M32R_128KB, eblocks_M32R_128KB },
    { "M32R_256KB", M32R_256KB, 256 * 1024, 7, fblocks_M32R_256KB, rblocks_M32R_256KB, kblocks_M32R_256KB, eblocks_M32R_256KB },
    { "M32R_384KB", M32R_384KB, 384 * 1024, 9, fblocks_M32R_384KB, rblocks_M32R_384KB, kblocks_M32R_384KB, eblocks_M32R_384KB },
    { "M32R_512KB", M32R_512KB, 512 * 1024, 11, fblocks_M32R_512KB, rblocks_M32R_512KB, kblocks_M32R_512KB, eblocks_M32R_512KB },
    { "M32R_512KB_1block", M32R_512KB_1block, 512 * 1024, 1, fblocks_M32R_512KB_1block, rblocks_M32R_512KB, kblocks_M32R_512KB, eblocks_M32R_512KB },
    { "M32R_512KB_4blocks", M32R_512KB_4blocks, 512 * 1024, 4, fblocks_M32R_512KB_4blocks, rblocks_M32R_512KB, kblocks_M32R_512KB, eblocks_M32R_512KB },
    { "MC68HC16Y5", MC68HC16Y5, 160 * 1024, 10, fblocks_MC68HC16Y5, rblocks_MC68HC16Y5, kblocks_MC68HC16Y5, eblocks_MC68HC16Y5 },
    { "MC68HC16Y5_TPU", MC68HC16Y5_TPU, 4 * 1024, 4, fblocks_MC68HC16Y5_TPU, rblocks_MC68HC16Y5, kblocks_MC68HC16Y5, eblocks_MC68HC16Y5 },
    { "SH7051", SH7051, 256 * 1024, 1, fblocks_SH7051, rblocks_SH7051, kblocks_SH7051, eblocks_SH7051 },
    { "SH7054", SH7054, 384 * 1024, 14, fblocks_SH7054, rblocks_SH7054, kblocks_SH7054, eblocks_SH7054 },
    { "SH7055", SH7055, 512 * 1024, 16, fblocks_SH7055, rblocks_SH7055, kblocks_SH7055, eblocks_SH7055 },
    { "SH7058", SH7058, 1024 * 1024, 16, fblocks_SH7058, rblocks_SH7058, kblocks_SH7058, eblocks_SH7058 },
    { "SH7058_1block", SH7058, 1024 * 1024, 1, fblocks_SH7058_1block, rblocks_SH7058, kblocks_SH7058, eblocks_SH7058 },
    { "SH7058d", SH7058d, 1024 * 1024, 16, fblocks_SH7058d, rblocks_SH7058d, kblocks_SH7058d, eblocks_SH7058d },
    { "SH7059d", SH7059d, 1536 * 1024, 16, fblocks_SH7059d, rblocks_SH7059d, kblocks_SH7059d, eblocks_SH7059d },
    { "SH72543d", SH72543d, 2 * 1024 * 1024, 1, fblocks_SH72543d, rblocks_SH72543d, kblocks_SH72543d, eblocks_SH72543d },
    { "SH72531", SH72531, 1280 * 1024, 3, fblocks_SH72531, rblocks_SH7058, kblocks_SH7058, eblocks_SH7058 },  // rblocks, kblocks, eblocks not updated
    { "N83M_4MB",     N83M_4MB, 3984 * 1024, 3, fblocks_N83M_4MB,   rblocks_SH7058, kblocks_SH7058, eblocks_SH7058 },  // rblocks, kblocks, eblocks not updated
    { "N83M_1_5MB", N83M_1_5MB, 1488 * 1024, 3, fblocks_N83M_1_5MB, rblocks_SH7058, kblocks_SH7058, eblocks_SH7058 },  // rblocks, kblocks, eblocks not updated
    { "SH72543R", SH72543R, 2 * 1024 * 1024, 2, fblocks_SH72543R, rblocks_SH7058, kblocks_SH7058, eblocks_SH7058 },  // rblocks, kblocks, eblocks not updated
    { "SH72544R", SH72544R, 2560 * 1024, 2, fblocks_SH72544R, rblocks_SH7058, kblocks_SH7058, eblocks_SH7058 },  // rblocks, kblocks, eblocks not updated
    { "SH7059", SH7059, 1536 * 1024, 2, fblocks_SH7059, rblocks_SH7058, kblocks_SH7058, eblocks_SH7058 },  // Hitachi SH7059; rblocks, kblocks, eblocks not updated
    { "RH850_DI", RH850_DI, 4032 * 1024, 1, fblocks_RH850_DI, rblocks_SH7058, kblocks_SH7058, eblocks_SH7058 },  // image size for the checksum module; rblocks, kblocks, eblocks not used
    { "MH8104", MH8104, 512 * 1024, 4, fblocks_MH8104, rblocks_MH8104, kblocks_MH8104, eblocks_MH8104 },
    { "MH5006", MH5006, 1024 * 1024, 4, fblocks_MH5006, rblocks_MH5006, kblocks_MH5006, eblocks_MH5006 },
    { "MH8111", MH8111, 3 * 512 * 1024, 4, fblocks_MH8111, rblocks_MH8111, kblocks_MH8111, eblocks_MH8111 },
    { "M3779x", M3779x, 64 * 1024, 1, fblocks_M3779x, rblocks_M3779x, kblocks_M3779x, eblocks_M3779x },
    { "M3775x", M3775x, 64 * 1024, 1, fblocks_M3775x, rblocks_M3775x, kblocks_M3775x, eblocks_M3775x },
    { 0, SH_INVALID, 0, 0, 0, 0, 0, 0},
};

/*
 * Where the Denso boot code (the unit's own bootloader) ends, for the external-kernel flashers: a write that changes a block starting
 * below this address asks first (boot_block_guard.h). 0 = no boot area guarded.
 * - SH7054 / SH7055 / SH7058 / SH7058d / SH7059d: the eight 4 KB blocks 0x0000-0x7FFF (the SH7054 TCU boot code was traced at
 *   0x900-0x3500; the others are not traced yet, so the whole small-block area).
 * - MC68HC16Y5: block 0 (0x0000-0x3FFF), the reset vector and start-up code; the boot code itself is in the TPU flash.
 * - MC68HC16Y5_TPU: the whole TPU flash is the boot code.
 */
static inline uint32_t denso_boot_area_end(const struct flashdev_t *fd)
{
    switch (fd->mcutype)
    {
        case SH7054:
        case SH7055:
        case SH7058:
        case SH7058d:
        case SH7059d:
            return 0x8000;
        case MC68HC16Y5:
            return 0x4000;
        case MC68HC16Y5_TPU:
            return 0xFFFFFFFF;
        default:
            return 0;
    }
}

#endif // KERNELMEMORYMODELS_H
