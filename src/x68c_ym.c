// license:GPL-2.0+
// copyright-holders:Jarek Burczynski,Ernesto Corvi
/*
 * MDGME060 "claude060" YM2151 (OPM) core for the MC68060 without FPU.
 *
 * The synthesis model, ROM tables, envelope generator, LFO, noise, timers and
 * CSM behaviour are those of the MAME YM2151 core by Jarek Burczynski
 * (ym2151.c 2.150), as built by MDGME060 from
 * vendor/libvgm/emu/cores/ym2151_fable.c with OPT_ALIGNTAB, OPT_TLSHIFT2 and
 * OPT_EG. Every arithmetic step is kept, so the output is intended to be
 * bit-identical to that core; tests/x68c_compare.c checks this.
 *
 * What changes is the order of work, chosen for the 68060:
 *  - Chip-wide per-sample state (envelope clock, LFO, noise, timer A) is
 *    computed once per block into small arrays.
 *  - Each channel is then rendered for the whole block with its state in
 *    local variables, by a loop specialised for its algorithm (no routing
 *    pointers, no reloads forced by aliasing).
 *  - Envelope clock ticks that cannot change any operator of the channel
 *    are rejected with one AND per tick.
 *  - A channel whose four operators are off is skipped for the block
 *    (one test per channel and block; build with -DX68C_NO_IDLE_SKIP to
 *    disable it for comparison, the output is the same either way).
 *  - Only 32-bit integer arithmetic at run time. Doubles are used only when
 *    the tables are built, exactly as in the original core.
 */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#define _USE_MATH_DEFINES
#include <math.h>
#include "x68c.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

typedef uint8_t U8;
typedef int8_t S8;
typedef uint16_t U16;
typedef int16_t S16;
typedef uint32_t U32;
typedef int32_t S32;

#if defined(__GNUC__)
#define X68C_INLINE static inline __attribute__((always_inline))
#define X68C_NOINLINE static __attribute__((noinline))
#define X68C_ALIGN16 __attribute__((aligned(16)))
#else
#define X68C_INLINE static inline
#define X68C_NOINLINE static
#define X68C_ALIGN16
#endif

#define FREQ_SH     16
#define EG_SH       16
#define LFO_SH      10
#define TIMER_SH    16
#define FREQ_MASK   ((1<<FREQ_SH)-1)
#define ENV_BITS    10
#define ENV_LEN     (1<<ENV_BITS)
#define ENV_STEP    (128.0/ENV_LEN)
#define MAX_ATT_INDEX (ENV_LEN-1)
#define MIN_ATT_INDEX (0)
#define EG_ATT 4
#define EG_DEC 3
#define EG_SUS 2
#define EG_REL 1
#define EG_OFF 0
#define SIN_BITS    10
#define SIN_LEN     (1<<SIN_BITS)
#define TL_RES_LEN  (256)
#define TL_TAB_LEN  (13*2*TL_RES_LEN)
#define ENV_QUIET   (TL_TAB_LEN>>3)
#define RATE_STEPS  (8)
#define ZERO_RATE   (18*RATE_STEPS)

/* Largest block rendered in one pass. Scratch arrays are sized from it. */
#define X68C_BLOCK 256

static const U8 eg_inc[19*RATE_STEPS] = {

	 0,1, 0,1, 0,1, 0,1,
	 0,1, 0,1, 1,1, 0,1,
	 0,1, 1,1, 0,1, 1,1,
	 0,1, 1,1, 1,1, 1,1,

	 1,1, 1,1, 1,1, 1,1,
	 1,1, 1,2, 1,1, 1,2,
	 1,2, 1,2, 1,2, 1,2,
	 1,2, 2,2, 1,2, 2,2,

	 2,2, 2,2, 2,2, 2,2,
	 2,2, 2,4, 2,2, 2,4,
	 2,4, 2,4, 2,4, 2,4,
	 2,4, 4,4, 2,4, 4,4,

	 4,4, 4,4, 4,4, 4,4,
	 4,4, 4,8, 4,4, 4,8,
	 4,8, 4,8, 4,8, 4,8,
	 4,8, 8,8, 4,8, 8,8,

	 8,8, 8,8, 8,8, 8,8,
	 16,16,16,16,16,16,16,16,
	 0,0, 0,0, 0,0, 0,0,
};

#define O(a) (a*RATE_STEPS)
static const U8 eg_rate_select[32+64+32] = {

	O(18),O(18),O(18),O(18),O(18),O(18),O(18),O(18),
	O(18),O(18),O(18),O(18),O(18),O(18),O(18),O(18),
	O(18),O(18),O(18),O(18),O(18),O(18),O(18),O(18),
	O(18),O(18),O(18),O(18),O(18),O(18),O(18),O(18),

	O( 0),O( 1),O( 2),O( 3),
	O( 0),O( 1),O( 2),O( 3),
	O( 0),O( 1),O( 2),O( 3),
	O( 0),O( 1),O( 2),O( 3),
	O( 0),O( 1),O( 2),O( 3),
	O( 0),O( 1),O( 2),O( 3),
	O( 0),O( 1),O( 2),O( 3),
	O( 0),O( 1),O( 2),O( 3),
	O( 0),O( 1),O( 2),O( 3),
	O( 0),O( 1),O( 2),O( 3),
	O( 0),O( 1),O( 2),O( 3),
	O( 0),O( 1),O( 2),O( 3),

	O( 4),O( 5),O( 6),O( 7),

	O( 8),O( 9),O(10),O(11),

	O(12),O(13),O(14),O(15),

	O(16),O(16),O(16),O(16),

	O(16),O(16),O(16),O(16),O(16),O(16),O(16),O(16),
	O(16),O(16),O(16),O(16),O(16),O(16),O(16),O(16),
	O(16),O(16),O(16),O(16),O(16),O(16),O(16),O(16),
	O(16),O(16),O(16),O(16),O(16),O(16),O(16),O(16)
};

#undef O
#define O(a) (a*1)
static const U8 eg_rate_shift[32+64+32] = {

	O(0),O(0),O(0),O(0),O(0),O(0),O(0),O(0),
	O(0),O(0),O(0),O(0),O(0),O(0),O(0),O(0),
	O(0),O(0),O(0),O(0),O(0),O(0),O(0),O(0),
	O(0),O(0),O(0),O(0),O(0),O(0),O(0),O(0),

	O(11),O(11),O(11),O(11),
	O(10),O(10),O(10),O(10),
	O( 9),O( 9),O( 9),O( 9),
	O( 8),O( 8),O( 8),O( 8),
	O( 7),O( 7),O( 7),O( 7),
	O( 6),O( 6),O( 6),O( 6),
	O( 5),O( 5),O( 5),O( 5),
	O( 4),O( 4),O( 4),O( 4),
	O( 3),O( 3),O( 3),O( 3),
	O( 2),O( 2),O( 2),O( 2),
	O( 1),O( 1),O( 1),O( 1),
	O( 0),O( 0),O( 0),O( 0),

	O( 0),O( 0),O( 0),O( 0),

	O( 0),O( 0),O( 0),O( 0),

	O( 0),O( 0),O( 0),O( 0),

	O( 0),O( 0),O( 0),O( 0),

	O( 0),O( 0),O( 0),O( 0),O( 0),O( 0),O( 0),O( 0),
	O( 0),O( 0),O( 0),O( 0),O( 0),O( 0),O( 0),O( 0),
	O( 0),O( 0),O( 0),O( 0),O( 0),O( 0),O( 0),O( 0),
	O( 0),O( 0),O( 0),O( 0),O( 0),O( 0),O( 0),O( 0)
};

#undef O
static const U32 dt2_tab[4] = { 0, 384, 500, 608 };

static const U8 dt1_tab[4*32] = {

  0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
  0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,

  0, 0, 0, 0, 1, 1, 1, 1, 1, 1, 1, 1, 2, 2, 2, 2,
  2, 3, 3, 3, 4, 4, 4, 5, 5, 6, 6, 7, 8, 8, 8, 8,

  1, 1, 1, 1, 2, 2, 2, 2, 2, 3, 3, 3, 4, 4, 4, 5,
  5, 6, 6, 7, 8, 8, 9,10,11,12,13,14,16,16,16,16,

  2, 2, 2, 2, 2, 3, 3, 3, 4, 4, 4, 5, 5, 6, 6, 7,
  8, 8, 9,10,11,12,13,14,16,17,19,20,22,22,22,22
};

static const U16 phaseinc_rom[768] = {
	1299,1300,1301,1302,1303,1304,1305,1306,1308,1309,1310,1311,1313,1314,1315,1316,
	1318,1319,1320,1321,1322,1323,1324,1325,1327,1328,1329,1330,1332,1333,1334,1335,
	1337,1338,1339,1340,1341,1342,1343,1344,1346,1347,1348,1349,1351,1352,1353,1354,
	1356,1357,1358,1359,1361,1362,1363,1364,1366,1367,1368,1369,1371,1372,1373,1374,
	1376,1377,1378,1379,1381,1382,1383,1384,1386,1387,1388,1389,1391,1392,1393,1394,
	1396,1397,1398,1399,1401,1402,1403,1404,1406,1407,1408,1409,1411,1412,1413,1414,
	1416,1417,1418,1419,1421,1422,1423,1424,1426,1427,1429,1430,1431,1432,1434,1435,
	1437,1438,1439,1440,1442,1443,1444,1445,1447,1448,1449,1450,1452,1453,1454,1455,
	1458,1459,1460,1461,1463,1464,1465,1466,1468,1469,1471,1472,1473,1474,1476,1477,
	1479,1480,1481,1482,1484,1485,1486,1487,1489,1490,1492,1493,1494,1495,1497,1498,
	1501,1502,1503,1504,1506,1507,1509,1510,1512,1513,1514,1515,1517,1518,1520,1521,
	1523,1524,1525,1526,1528,1529,1531,1532,1534,1535,1536,1537,1539,1540,1542,1543,
	1545,1546,1547,1548,1550,1551,1553,1554,1556,1557,1558,1559,1561,1562,1564,1565,
	1567,1568,1569,1570,1572,1573,1575,1576,1578,1579,1580,1581,1583,1584,1586,1587,
	1590,1591,1592,1593,1595,1596,1598,1599,1601,1602,1604,1605,1607,1608,1609,1610,
	1613,1614,1615,1616,1618,1619,1621,1622,1624,1625,1627,1628,1630,1631,1632,1633,
	1637,1638,1639,1640,1642,1643,1645,1646,1648,1649,1651,1652,1654,1655,1656,1657,
	1660,1661,1663,1664,1666,1667,1669,1670,1672,1673,1675,1676,1678,1679,1681,1682,
	1685,1686,1688,1689,1691,1692,1694,1695,1697,1698,1700,1701,1703,1704,1706,1707,
	1709,1710,1712,1713,1715,1716,1718,1719,1721,1722,1724,1725,1727,1728,1730,1731,
	1734,1735,1737,1738,1740,1741,1743,1744,1746,1748,1749,1751,1752,1754,1755,1757,
	1759,1760,1762,1763,1765,1766,1768,1769,1771,1773,1774,1776,1777,1779,1780,1782,
	1785,1786,1788,1789,1791,1793,1794,1796,1798,1799,1801,1802,1804,1806,1807,1809,
	1811,1812,1814,1815,1817,1819,1820,1822,1824,1825,1827,1828,1830,1832,1833,1835,
	1837,1838,1840,1841,1843,1845,1846,1848,1850,1851,1853,1854,1856,1858,1859,1861,
	1864,1865,1867,1868,1870,1872,1873,1875,1877,1879,1880,1882,1884,1885,1887,1888,
	1891,1892,1894,1895,1897,1899,1900,1902,1904,1906,1907,1909,1911,1912,1914,1915,
	1918,1919,1921,1923,1925,1926,1928,1930,1932,1933,1935,1937,1939,1940,1942,1944,
	1946,1947,1949,1951,1953,1954,1956,1958,1960,1961,1963,1965,1967,1968,1970,1972,
	1975,1976,1978,1980,1982,1983,1985,1987,1989,1990,1992,1994,1996,1997,1999,2001,
	2003,2004,2006,2008,2010,2011,2013,2015,2017,2019,2021,2022,2024,2026,2028,2029,
	2032,2033,2035,2037,2039,2041,2043,2044,2047,2048,2050,2052,2054,2056,2058,2059,
	2062,2063,2065,2067,2069,2071,2073,2074,2077,2078,2080,2082,2084,2086,2088,2089,
	2092,2093,2095,2097,2099,2101,2103,2104,2107,2108,2110,2112,2114,2116,2118,2119,
	2122,2123,2125,2127,2129,2131,2133,2134,2137,2139,2141,2142,2145,2146,2148,2150,
	2153,2154,2156,2158,2160,2162,2164,2165,2168,2170,2172,2173,2176,2177,2179,2181,
	2185,2186,2188,2190,2192,2194,2196,2197,2200,2202,2204,2205,2208,2209,2211,2213,
	2216,2218,2220,2222,2223,2226,2227,2230,2232,2234,2236,2238,2239,2242,2243,2246,
	2249,2251,2253,2255,2256,2259,2260,2263,2265,2267,2269,2271,2272,2275,2276,2279,
	2281,2283,2285,2287,2288,2291,2292,2295,2297,2299,2301,2303,2304,2307,2308,2311,
	2315,2317,2319,2321,2322,2325,2326,2329,2331,2333,2335,2337,2338,2341,2342,2345,
	2348,2350,2352,2354,2355,2358,2359,2362,2364,2366,2368,2370,2371,2374,2375,2378,
	2382,2384,2386,2388,2389,2392,2393,2396,2398,2400,2402,2404,2407,2410,2411,2414,
	2417,2419,2421,2423,2424,2427,2428,2431,2433,2435,2437,2439,2442,2445,2446,2449,
	2452,2454,2456,2458,2459,2462,2463,2466,2468,2470,2472,2474,2477,2480,2481,2484,
	2488,2490,2492,2494,2495,2498,2499,2502,2504,2506,2508,2510,2513,2516,2517,2520,
	2524,2526,2528,2530,2531,2534,2535,2538,2540,2542,2544,2546,2549,2552,2553,2556,
	2561,2563,2565,2567,2568,2571,2572,2575,2577,2579,2581,2583,2586,2589,2590,2593
};

static const U8 lfo_noise_waveform[256] = {
	0xFF,0xEE,0xD3,0x80,0x58,0xDA,0x7F,0x94,0x9E,0xE3,0xFA,0x00,0x4D,0xFA,0xFF,0x6A,
	0x7A,0xDE,0x49,0xF6,0x00,0x33,0xBB,0x63,0x91,0x60,0x51,0xFF,0x00,0xD8,0x7F,0xDE,
	0xDC,0x73,0x21,0x85,0xB2,0x9C,0x5D,0x24,0xCD,0x91,0x9E,0x76,0x7F,0x20,0xFB,0xF3,
	0x00,0xA6,0x3E,0x42,0x27,0x69,0xAE,0x33,0x45,0x44,0x11,0x41,0x72,0x73,0xDF,0xA2,

	0x32,0xBD,0x7E,0xA8,0x13,0xEB,0xD3,0x15,0xDD,0xFB,0xC9,0x9D,0x61,0x2F,0xBE,0x9D,
	0x23,0x65,0x51,0x6A,0x84,0xF9,0xC9,0xD7,0x23,0xBF,0x65,0x19,0xDC,0x03,0xF3,0x24,
	0x33,0xB6,0x1E,0x57,0x5C,0xAC,0x25,0x89,0x4D,0xC5,0x9C,0x99,0x15,0x07,0xCF,0xBA,
	0xC5,0x9B,0x15,0x4D,0x8D,0x2A,0x1E,0x1F,0xEA,0x2B,0x2F,0x64,0xA9,0x50,0x3D,0xAB,

	0x50,0x77,0xE9,0xC0,0xAC,0x6D,0x3F,0xCA,0xCF,0x71,0x7D,0x80,0xA6,0xFD,0xFF,0xB5,
	0xBD,0x6F,0x24,0x7B,0x00,0x99,0x5D,0xB1,0x48,0xB0,0x28,0x7F,0x80,0xEC,0xBF,0x6F,
	0x6E,0x39,0x90,0x42,0xD9,0x4E,0x2E,0x12,0x66,0xC8,0xCF,0x3B,0x3F,0x10,0x7D,0x79,
	0x00,0xD3,0x1F,0x21,0x93,0x34,0xD7,0x19,0x22,0xA2,0x08,0x20,0xB9,0xB9,0xEF,0x51,

	0x99,0xDE,0xBF,0xD4,0x09,0x75,0xE9,0x8A,0xEE,0xFD,0xE4,0x4E,0x30,0x17,0xDF,0xCE,
	0x11,0xB2,0x28,0x35,0xC2,0x7C,0x64,0xEB,0x91,0x5F,0x32,0x0C,0x6E,0x00,0xF9,0x92,
	0x19,0xDB,0x8F,0xAB,0xAE,0xD6,0x12,0xC4,0x26,0x62,0xCE,0xCC,0x0A,0x03,0xE7,0xDD,
	0xE2,0x4D,0x8A,0xA6,0x46,0x95,0x0F,0x8F,0xF5,0x15,0x97,0x32,0xD4,0x28,0x1E,0x55
};

/* Compact log-sine and exponent tables, same values as the OPT_TLSHIFT2
 * tables of the original core, stored as 32-bit words (3 KB) so the 68060
 * needs no zero-extension after each load. */
/* The AmigaOS loader does not promise 16-byte alignment of static data,
 * so the tables are aligned by hand inside a larger array. */
static U32 table_storage[TL_RES_LEN + SIN_LEN/2 + 4];
static U32 *tl_base;
static U32 *sin_mag;
static U32 d1l_tab[16];
static int tables_ready;
static int tables_good;

typedef struct X68C_ALIGN16 {
    /* hot: read every sample */
    U32 phase;
    U32 freq;
    S32 volume;
    U32 tl;
    U32 AMmask;
    U32 state;
    U32 d1l;
    U32 key;
    /* register-derived */
    S32 dt1;
    U32 mul;
    U32 dt1_i;
    U32 dt2;
    U32 kc;
    U32 kc_i;
    U32 ks;
    U32 ar;
    U32 d1r;
    U32 d2r;
    U32 rr;
    U8 eg_sh_ar, eg_sel_ar, eg_sh_d1r, eg_sel_d1r;
    U8 eg_sh_d2r, eg_sel_d2r, eg_sh_rr, eg_sel_rr;
    U32 pad[1];
} Op;

typedef struct X68C_ALIGN16 {
    Op op[4];            /* M1, M2, C1, C2 (register slot order 0,8,16,24) */
    S32 fb_prev;
    S32 fb_curr;
    S32 mem_value;
    U32 fb_shift;
    U32 alg;
    U32 pms;
    U32 ams;
    U32 cmask;           /* AND of per-operator envelope tick masks */
    U32 panl;
    U32 panr;
    S32 pm_mod;
    U32 pm_inc[4];
    U32 pad[1];
} Chan;

typedef char x68c_op_size[(sizeof(Op)%16)==0 ? 1 : -1];
typedef char x68c_chan_size[(sizeof(Chan)%16)==0 ? 1 : -1];

struct X68cYM {
    Chan ch[8];

    U32 eg_cnt;
    U32 eg_timer;
    U32 eg_timer_add;
    U32 eg_timer_overflow;

    U32 lfo_phase;
    U32 lfo_timer;
    U32 lfo_timer_add;
    U32 lfo_overflow;
    U32 lfo_counter;
    U32 lfo_counter_add;
    U8  lfo_wsel;
    U8  amd;
    S8  pmd;
    U8  test;
    U32 lfa;
    S32 lfp;

    U32 noise;
    U32 noise_rng;
    U32 noise_p;
    U32 noise_f;

    U32 csm_req;
    U32 irq_enable;
    U32 status;
    U8  tim_A;
    U8  tim_B;
    S32 tim_A_val;
    S32 tim_B_val;
    U32 timer_A_index;
    U32 timer_B_index;

    U32 clock;
    U32 sampfreq;

    /* block scratch: chip-wide per-sample values */
    U16 egcum[X68C_BLOCK+1];   /* envelope ticks before sample s */
    U16 am[X68C_BLOCK];        /* LFO AM depth seen by sample s */
    S16 lfp_s[X68C_BLOCK];     /* LFO PM value used by the phase step of s */
    U8  nz[X68C_BLOCK];        /* noise output bit seen by sample s */
    U16 lchg[X68C_BLOCK+1];    /* samples where the LFO PM value changes */
    unsigned nruns;            /* runs of constant PM value in the block */
    U32 runinc[X68C_BLOCK][4]; /* phase steps of one PM channel per run */

    U32 tim_A_tab[1024];
    U32 tim_B_tab[256];
    U32 freq[11*768];
    S32 dt1_freq[8*32];
    U32 noise_tab[32];
};

/* ------------------------------------------------------------------ */
/* Tables: same formulas and conversions as the original core.         */

static void init_tables(void)
{
    signed int i, x, n;
    double o, m;
    static S32 tl_row[TL_RES_LEN];
    static U32 sin_tab[SIN_LEN];

    if (tables_ready)
        return;
    tables_ready = 1;
    tl_base = (U32 *)(((uintptr_t)table_storage + 15) & ~(uintptr_t)15);
    sin_mag = tl_base + TL_RES_LEN;

    for (x = 0; x < TL_RES_LEN; x++)
    {
        m = (1<<16) / pow(2, (x+1) * (ENV_STEP/4.0) / 8.0);
        m = floor(m);
        n = (int)m;
        n >>= 4;
        if (n&1)
            n = (n>>1)+1;
        else
            n = n>>1;
        n <<= 2;
        tl_row[x] = n;
    }

    for (i = 0; i < SIN_LEN; i++)
    {
        m = sin( ((i*2)+1) * M_PI / SIN_LEN );
        o = 8*log(1.0/fabs(m))/log(2.0);
        o = o / (ENV_STEP/4);
        n = (int)(2.0*o);
        if (n&1)
            n = (n>>1)+1;
        else
            n = n>>1;
        sin_tab[i] = n*2 + (m>=0.0? 0: 1 );
    }

    for (x = 0; x < TL_RES_LEN; x++) tl_base[x] = (U32)tl_row[x];
    for (i = 0; i < SIN_LEN/2; i++) sin_mag[i] = sin_tab[i]>>1;

    for (i = 0; i < 16; i++)
        d1l_tab[i] = (i!=15 ? i : i+16) * (4.0/ENV_STEP);

    /* Same identities the original core verifies for OPT_TLSHIFT2: the
     * compact form must equal the full 13-octave table it replaces. */
    tables_good = 1;
    for (i = 0; i < SIN_LEN; i++)
        if (sin_tab[i] != (U32)(sin_mag[i&(SIN_LEN/2-1)]*2 + (i>=SIN_LEN/2)))
            tables_good = 0;
    for (x = 0; x < TL_RES_LEN; x++)
    {
        if (tl_row[x] < 0 || tl_row[x] >= 8192) tables_good = 0;
        for (i = 1; i < 13; i++)
        {
            S32 full = tl_row[x] >> i;
            S32 compact = (S32)(tl_base[x] >> i);
            if (full != compact) tables_good = 0;
        }
    }
    if (((uintptr_t)tl_base & 15) || ((uintptr_t)sin_mag & 15))
        tables_good = 0;
}

int x68c_ym_tables_ok(void)
{
    init_tables();
    return tables_good;
}

static void init_chip_tables(struct X68cYM *chip)
{
    int i, j;
    double mult, phaseinc;
    double scaler;

    scaler = ( (double)chip->clock / 64.0 ) / ( (double)chip->sampfreq );
    if (fabs(scaler - 1.0) < 0.00005)
        scaler = 1.0;

    mult = (1<<(FREQ_SH-10));
    for (i = 0; i < 768; i++)
    {
        phaseinc = phaseinc_rom[i];
        phaseinc *= scaler;
        chip->freq[ 768+2*768+i ] = ((int)(phaseinc*mult)) & 0xffffffc0;
        for (j = 0; j < 2; j++)
            chip->freq[768 + j*768 + i] = (chip->freq[ 768+2*768+i ] >> (2-j) ) & 0xffffffc0;
        for (j = 3; j < 8; j++)
            chip->freq[768 + j*768 + i] = chip->freq[ 768+2*768+i ] << (j-2);
    }
    for (i = 0; i < 768; i++)
        chip->freq[ 0*768 + i ] = chip->freq[1*768+0];
    for (j = 8; j < 10; j++)
        for (i = 0; i < 768; i++)
            chip->freq[768+ j*768 + i ] = chip->freq[768 + 8*768 -1];

    mult = (1<<FREQ_SH) * scaler / (double)(1<<20);
    for (j = 0; j < 4; j++)
        for (i = 0; i < 32; i++)
        {
            phaseinc = ( dt1_tab[j*32+i] * SIN_LEN);
            chip->dt1_freq[ (j+0)*32 + i ] = phaseinc * mult;
            chip->dt1_freq[ (j+4)*32 + i ] = -chip->dt1_freq[ (j+0)*32 + i ];
        }

    mult = (1<<TIMER_SH) * (double)chip->sampfreq / chip->clock;
    for (i = 0; i < 1024; i++)
        chip->tim_A_tab[i] = (64 * (1024 - i)) * mult;
    for (i = 0; i < 256; i++)
        chip->tim_B_tab[i] = (1024 * (256 - i)) * mult;

    for (i = 0; i < 32; i++)
    {
        j = (i!=31 ? i : 30);
        j = 32-j;
        j = (65536.0 / (double)(j*32.0));
        chip->noise_tab[i] = j * 64 * scaler;
    }
}

/* ------------------------------------------------------------------ */
/* Envelope generator                                                   */

/* Tick mask used to reject envelope clock ticks for one operator.
 * Exactly the original per-state mask, except that an operator whose next
 * step provably changes nothing (zero rate and no state change possible)
 * gets an all-ones mask. Such a step is a no-op in the original core. */
static U32 op_tick_mask(const Op *o)
{
    switch (o->state)
    {
    case EG_ATT:
        if (o->eg_sel_ar == ZERO_RATE && o->volume > MIN_ATT_INDEX) return 0xffffffffu;
        return (1u<<o->eg_sh_ar)-1;
    case EG_DEC:
        if (o->eg_sel_d1r == ZERO_RATE && o->volume < (S32)o->d1l) return 0xffffffffu;
        return (1u<<o->eg_sh_d1r)-1;
    case EG_SUS:
        if (o->eg_sel_d2r == ZERO_RATE && o->volume < MAX_ATT_INDEX) return 0xffffffffu;
        return (1u<<o->eg_sh_d2r)-1;
    case EG_REL:
        if (o->eg_sel_rr == ZERO_RATE && o->volume < MAX_ATT_INDEX) return 0xffffffffu;
        return (1u<<o->eg_sh_rr)-1;
    }
    return 0xffffffffu;
}

static void chan_refresh(Chan *c)
{
    c->cmask = op_tick_mask(&c->op[0]) & op_tick_mask(&c->op[1])
             & op_tick_mask(&c->op[2]) & op_tick_mask(&c->op[3]);
}

/* One envelope clock tick for one operator: original advance_eg body. */
X68C_INLINE void eg_step(Op *op, U32 cnt)
{
    switch (op->state)
    {
    case EG_ATT:
        if (cnt & ((1u<<op->eg_sh_ar)-1)) break;
        op->volume += (~op->volume *
                       (eg_inc[op->eg_sel_ar + ((cnt>>op->eg_sh_ar)&7)])
                      ) >>4;
        if (op->volume <= MIN_ATT_INDEX)
        {
            op->volume = MIN_ATT_INDEX;
            op->state = EG_DEC;
        }
        break;
    case EG_DEC:
        if (cnt & ((1u<<op->eg_sh_d1r)-1)) break;
        op->volume += eg_inc[op->eg_sel_d1r + ((cnt>>op->eg_sh_d1r)&7)];
        if ( op->volume >= (S32)op->d1l )
            op->state = EG_SUS;
        break;
    case EG_SUS:
        if (cnt & ((1u<<op->eg_sh_d2r)-1)) break;
        op->volume += eg_inc[op->eg_sel_d2r + ((cnt>>op->eg_sh_d2r)&7)];
        if ( op->volume >= MAX_ATT_INDEX )
        {
            op->volume = MAX_ATT_INDEX;
            op->state = EG_OFF;
        }
        break;
    case EG_REL:
        if (cnt & ((1u<<op->eg_sh_rr)-1)) break;
        op->volume += eg_inc[op->eg_sel_rr + ((cnt>>op->eg_sh_rr)&7)];
        if ( op->volume >= MAX_ATT_INDEX )
        {
            op->volume = MAX_ATT_INDEX;
            op->state = EG_OFF;
        }
        break;
    }
}

/* Slow path, taken only when a tick can change an operator. */
X68C_NOINLINE void chan_eg(Chan *c, U32 cnt)
{
    eg_step(&c->op[0], cnt);
    eg_step(&c->op[1], cnt);
    eg_step(&c->op[2], cnt);
    eg_step(&c->op[3], cnt);
    chan_refresh(c);
}

X68C_INLINE void KEY_ON(Op *op, U32 key_set, U32 eg_cnt)
{
    if (!op->key)
    {
        op->phase = 0;
        op->state = EG_ATT;
        op->volume += (~op->volume *
                       (eg_inc[op->eg_sel_ar + ((eg_cnt >> op->eg_sh_ar)&7)])
                      ) >>4;
        if (op->volume <= MIN_ATT_INDEX)
        {
            op->volume = MIN_ATT_INDEX;
            op->state = EG_DEC;
        }
    }
    op->key |= key_set;
}

X68C_INLINE void KEY_OFF(Op *op, U32 key_clr)
{
    if (op->key)
    {
        op->key &= ~key_clr;
        if (!op->key)
        {
            if (op->state>EG_REL)
                op->state = EG_REL;
        }
    }
}

static void refresh_EG(Op *op)
{
    int i;
    for (i = 0; i < 4; i++, op++)
    {
        U32 v = op->kc >> op->ks;
        if ((op->ar+v) < 32+62)
        {
            op->eg_sh_ar  = eg_rate_shift [op->ar  + v ];
            op->eg_sel_ar = eg_rate_select[op->ar  + v ];
        }
        else
        {
            op->eg_sh_ar  = 0;
            op->eg_sel_ar = 17*RATE_STEPS;
        }
        op->eg_sh_d1r = eg_rate_shift [op->d1r + v];
        op->eg_sel_d1r= eg_rate_select[op->d1r + v];
        op->eg_sh_d2r = eg_rate_shift [op->d2r + v];
        op->eg_sel_d2r= eg_rate_select[op->d2r + v];
        op->eg_sh_rr  = eg_rate_shift [op->rr  + v];
        op->eg_sel_rr = eg_rate_select[op->rr  + v];
    }
}

X68C_INLINE U32 op_freq(const struct X68cYM *chip, const Op *op, U32 kc_channel)
{
    return ( (chip->freq[ kc_channel + op->dt2 ] + op->dt1) * op->mul ) >> 1;
}

/* ------------------------------------------------------------------ */
/* Registers: same effects as the original ym2151_write_reg.            */

void x68c_ym_write(struct X68cYM *chip, unsigned r, unsigned v)
{
    Chan *c;
    Op *op;
    r &= 0xff;
    v &= 0xff;
    c = &chip->ch[r & 7];
    op = &c->op[(r & 0x18) >> 3];

    if ((r>=0x28 && r<=0x5f) || (r>=0xc0 && r<=0xdf))
        c->pm_mod = 0x7fffffff;

    switch (r & 0xe0)
    {
    case 0x00:
        switch (r)
        {
        case 0x01:
            chip->test = (U8)v;
            if (v&2) chip->lfo_phase = 0;
            break;
        case 0x08:
        {
            Chan *k = &chip->ch[v & 7];
            if (v&0x08) KEY_ON (&k->op[0], 1, chip->eg_cnt); else KEY_OFF(&k->op[0], 1);
            if (v&0x20) KEY_ON (&k->op[1], 1, chip->eg_cnt); else KEY_OFF(&k->op[1], 1);
            if (v&0x10) KEY_ON (&k->op[2], 1, chip->eg_cnt); else KEY_OFF(&k->op[2], 1);
            if (v&0x40) KEY_ON (&k->op[3], 1, chip->eg_cnt); else KEY_OFF(&k->op[3], 1);
            chan_refresh(k);
            break;
        }
        case 0x0f:
            chip->noise = v;
            chip->noise_f = chip->noise_tab[ v & 0x1f ];
            break;
        case 0x10:
            chip->timer_A_index = (chip->timer_A_index & 0x003) | (v<<2);
            break;
        case 0x11:
            chip->timer_A_index = (chip->timer_A_index & 0x3fc) | (v & 3);
            break;
        case 0x12:
            chip->timer_B_index = v;
            break;
        case 0x14:
            chip->irq_enable = v;
            if (v&0x10) chip->status &= ~1;
            if (v&0x20) chip->status &= ~2;
            if (v&0x02)
            {
                if (!chip->tim_B)
                {
                    chip->tim_B = 1;
                    chip->tim_B_val = chip->tim_B_tab[ chip->timer_B_index ];
                }
            }
            else
                chip->tim_B = 0;
            if (v&0x01)
            {
                if (!chip->tim_A)
                {
                    chip->tim_A = 1;
                    chip->tim_A_val = chip->tim_A_tab[ chip->timer_A_index ];
                }
            }
            else
                chip->tim_A = 0;
            break;
        case 0x18:
            chip->lfo_overflow    = ( 1 << ((15-(v>>4))+3) ) * (1<<LFO_SH);
            chip->lfo_counter_add = 0x10 + (v & 0x0f);
            break;
        case 0x19:
            if (v&0x80)
                chip->pmd = (S8)(v & 0x7f);
            else
                chip->amd = (U8)(v & 0x7f);
            break;
        case 0x1b:
            chip->lfo_wsel = (U8)(v & 3);
            break;
        default:
            break;
        }
        break;

    case 0x20:
        op = &c->op[0];
        switch (r & 0x18)
        {
        case 0x00:
            c->fb_shift = ((v>>3)&7) ? ((v>>3)&7)+6:0;
            c->panl = (v & 0x40) ? ~0u : 0;
            c->panr = (v & 0x80) ? ~0u : 0;
            c->alg = v & 7;
            break;
        case 0x08:
            v &= 0x7f;
            if (v != op->kc)
            {
                U32 kc, kc_channel;
                int i;
                kc_channel = (v - (v>>2))*64;
                kc_channel += 768;
                kc_channel |= (op->kc_i & 63);
                kc = v>>2;
                for (i = 0; i < 4; i++)
                {
                    Op *o = &c->op[i];
                    o->kc = v;
                    o->kc_i = kc_channel;
                    o->dt1 = chip->dt1_freq[ o->dt1_i + kc ];
                    o->freq = op_freq(chip, o, kc_channel);
                }
                refresh_EG(op);
            }
            break;
        case 0x10:
            v >>= 2;
            if (v != (op->kc_i & 63))
            {
                U32 kc_channel = v | (op->kc_i & ~63u);
                int i;
                for (i = 0; i < 4; i++)
                {
                    Op *o = &c->op[i];
                    o->kc_i = kc_channel;
                    o->freq = op_freq(chip, o, kc_channel);
                }
            }
            break;
        case 0x18:
            c->pms = (v>>4) & 7;
            c->ams = (v & 3);
            break;
        }
        break;

    case 0x40:
        {
            U32 olddt1_i = op->dt1_i;
            U32 oldmul = op->mul;
            op->dt1_i = (v&0x70)<<1;
            op->mul   = (v&0x0f) ? (v&0x0f)<<1: 1;
            if (olddt1_i != op->dt1_i)
                op->dt1 = chip->dt1_freq[ op->dt1_i + (op->kc>>2) ];
            if ( (olddt1_i != op->dt1_i) || (oldmul != op->mul) )
                op->freq = op_freq(chip, op, op->kc_i);
        }
        break;

    case 0x60:
        op->tl = (v&0x7f)<<(ENV_BITS-7);
        break;

    case 0x80:
        {
            U32 oldks = op->ks;
            U32 oldar = op->ar;
            op->ks = 5-(v>>6);
            op->ar = (v&0x1f) ? 32 + ((v&0x1f)<<1) : 0;
            if ( (op->ar != oldar) || (op->ks != oldks) )
            {
                if ((op->ar + (op->kc>>op->ks)) < 32+62)
                {
                    op->eg_sh_ar  = eg_rate_shift [op->ar  + (op->kc>>op->ks) ];
                    op->eg_sel_ar = eg_rate_select[op->ar  + (op->kc>>op->ks) ];
                }
                else
                {
                    op->eg_sh_ar  = 0;
                    op->eg_sel_ar = 17*RATE_STEPS;
                }
            }
            if (op->ks != oldks)
            {
                op->eg_sh_d1r = eg_rate_shift [op->d1r + (op->kc>>op->ks) ];
                op->eg_sel_d1r= eg_rate_select[op->d1r + (op->kc>>op->ks) ];
                op->eg_sh_d2r = eg_rate_shift [op->d2r + (op->kc>>op->ks) ];
                op->eg_sel_d2r= eg_rate_select[op->d2r + (op->kc>>op->ks) ];
                op->eg_sh_rr  = eg_rate_shift [op->rr  + (op->kc>>op->ks) ];
                op->eg_sel_rr = eg_rate_select[op->rr  + (op->kc>>op->ks) ];
            }
        }
        break;

    case 0xa0:
        op->AMmask = (v&0x80) ? ~0u : 0;
        op->d1r    = (v&0x1f) ? 32 + ((v&0x1f)<<1) : 0;
        op->eg_sh_d1r = eg_rate_shift [op->d1r + (op->kc>>op->ks) ];
        op->eg_sel_d1r= eg_rate_select[op->d1r + (op->kc>>op->ks) ];
        break;

    case 0xc0:
        {
            U32 olddt2 = op->dt2;
            op->dt2 = dt2_tab[ v>>6 ];
            if (op->dt2 != olddt2)
                op->freq = op_freq(chip, op, op->kc_i);
        }
        op->d2r = (v&0x1f) ? 32 + ((v&0x1f)<<1) : 0;
        op->eg_sh_d2r = eg_rate_shift [op->d2r + (op->kc>>op->ks) ];
        op->eg_sel_d2r= eg_rate_select[op->d2r + (op->kc>>op->ks) ];
        break;

    case 0xe0:
        op->d1l = d1l_tab[ v>>4 ];
        op->rr  = 34 + ((v&0x0f)<<2);
        op->eg_sh_rr  = eg_rate_shift [op->rr  + (op->kc>>op->ks) ];
        op->eg_sel_rr = eg_rate_select[op->rr  + (op->kc>>op->ks) ];
        break;
    }

    if (r >= 0x20)
        chan_refresh(c);
}

/* ------------------------------------------------------------------ */
/* Life cycle                                                           */

struct X68cYM *x68c_ym_create(unsigned clock, unsigned rate)
{
    struct X68cYM *chip;
    init_tables();
    {
        /* 16-byte aligned so each channel starts on a cache line */
        unsigned char *raw = (unsigned char *)calloc(1, sizeof(struct X68cYM) + 16 + sizeof(void *));
        if (raw == NULL)
            return NULL;
        chip = (struct X68cYM *)(((uintptr_t)raw + sizeof(void *) + 15) & ~(uintptr_t)15);
        ((unsigned char **)chip)[-1] = raw;   /* the original pointer, for free() */
    }
    chip->clock = clock;
    chip->sampfreq = rate;
    init_chip_tables(chip);
    chip->tim_A = 0;
    chip->tim_B = 0;
    chip->lfo_timer_add = (1<<LFO_SH) * (clock/64.0) / chip->sampfreq;
    chip->eg_timer_add  = (1<<EG_SH)  * (clock/64.0) / chip->sampfreq;
    chip->eg_timer_overflow = 3 * (1<<EG_SH);
    x68c_ym_reset(chip);
    return chip;
}

void x68c_ym_close(struct X68cYM *chip)
{
    if (chip)
        free(((unsigned char **)chip)[-1]);
}

void x68c_ym_reset(struct X68cYM *chip)
{
    int i, j;
    for (i = 0; i < 8; i++)
    {
        Chan *c = &chip->ch[i];
        memset(c, 0, sizeof(*c));
        for (j = 0; j < 4; j++)
        {
            c->op[j].volume = MAX_ATT_INDEX;
            c->op[j].kc_i = 768;
        }
    }
    chip->eg_timer = 0;
    chip->eg_cnt   = 0;
    chip->lfo_timer  = 0;
    chip->lfo_counter= 0;
    chip->lfo_phase  = 0;
    chip->lfo_wsel   = 0;
    chip->pmd = 0;
    chip->amd = 0;
    chip->lfa = 0;
    chip->lfp = 0;
    chip->test= 0;
    chip->irq_enable = 0;
    chip->tim_A      = 0;
    chip->tim_B      = 0;
    chip->tim_A_val  = 0;
    chip->tim_B_val  = 0;
    chip->timer_A_index = 0;
    chip->timer_B_index = 0;
    chip->noise     = 0;
    chip->noise_rng = 0;
    chip->noise_p   = 0;
    chip->noise_f   = chip->noise_tab[0];
    chip->csm_req   = 0;
    chip->status    = 0;
    x68c_ym_write(chip, 0x1b, 0);
    x68c_ym_write(chip, 0x18, 0);
    for (i = 0x20; i < 0x100; i++)
        x68c_ym_write(chip, i, 0);
    for (i = 0; i < 8; i++)
        chan_refresh(&chip->ch[i]);
}

/* ------------------------------------------------------------------ */
/* Operator output: OPT_TLSHIFT2 form of op_calc / op_calc1.            */

/* e4 is the attenuation times 4. For e4 >= ENV_QUIET*4 the original core
 * skips the operator and uses 0; this formula also gives exactly 0 there
 * (q >= 3328, so the shift is >= 13 and every tl_base value is < 8192,
 * checked in init_tables), as long as the shift stays below 32. Callers
 * guarantee e4 <= ENV_QUIET*4 + 4*1012 only on the checked path. */
X68C_INLINE S32 op_out(U32 idx, U32 e4)
{
    U32 q = e4 + sin_mag[idx & (SIN_LEN/2-1)];
    S32 v = (S32)(tl_base[q & (TL_RES_LEN-1)] >> (q>>8));
    return (idx & (SIN_LEN/2)) ? -v : v;
}

#define QUIET4 (ENV_QUIET<<2)
/* op_calc(OP, env, pm). Without AM the attenuation is clamped to QUIET4
 * beforehand, so no test is needed; with AM it is tested as in the
 * original. */
#define CALC(ph, e4, pm) \
    ((AMON && (e4) >= QUIET4) ? 0 : op_out(((ph) >> FREQ_SH) + (U32)((S32)(pm) >> 1), (e4)))

/* ------------------------------------------------------------------ */
/* Chip-wide per-sample values for one block.                           */
/* Returns the number of samples to render (may be cut short by CSM).  */
/* *csm receives the CSM key request processed after the last sample.   */

static unsigned prepare_block(struct X68cYM *chip, unsigned n, U32 *csm, U32 *am_any)
{
    unsigned s;
    U32 cum = 0;
    U32 any = 0;
    U32 eg_timer = chip->eg_timer;
    const U32 eg_add = chip->eg_timer_add;
    const U32 eg_ovf = chip->eg_timer_overflow;

    const int lfo_depth = chip->amd != 0 || chip->pmd != 0;

    *csm = 0;
    for (s = 0; s < n; s++)
    {
        int a, p;
        U32 i;

        /* advance_eg: count the ticks; operators are stepped per channel */
        chip->egcum[s] = (U16)cum;
        eg_timer += eg_add;
        while (eg_timer >= eg_ovf)
        {
            eg_timer -= eg_ovf;
            cum++;
        }

        /* values seen by chan_calc of this sample */
        chip->am[s] = (U16)chip->lfa;
        any |= chip->lfa;
        chip->nz[s] = (chip->noise_rng & 0x10000) ? 1 : 0;

        /* advance(): LFO */
        if (chip->test&2)
            chip->lfo_phase = 0;
        else
        {
            chip->lfo_timer += chip->lfo_timer_add;
            if (chip->lfo_timer >= chip->lfo_overflow)
            {
                chip->lfo_timer   -= chip->lfo_overflow;
                chip->lfo_counter += chip->lfo_counter_add;
                chip->lfo_phase   += (chip->lfo_counter>>4);
                chip->lfo_phase   &= 255;
                chip->lfo_counter &= 15;
            }
        }
        if (!lfo_depth)
        {
            /* AMD = PMD = 0: a*0/128 and p*0/128 are 0 for every waveform */
            chip->lfa = 0;
            chip->lfp = 0;
            chip->lfp_s[s] = 0;
            goto lfo_done;
        }
        i = chip->lfo_phase;
        switch (chip->lfo_wsel)
        {
        case 0:
            a = 255 - i;
            if (i<128) p = i; else p = i - 255;
            break;
        case 1:
            if (i<128) { a = 255; p = 128; }
            else { a = 0; p = -128; }
            break;
        case 2:
            if (i<128) a = 255 - (i*2); else a = (i*2) - 256;
            if (i<64) p = i*2;
            else if (i<128) p = 255 - i*2;
            else if (i<192) p = 256 - i*2;
            else p = i*2 - 511;
            break;
        case 3:
        default:
            a = lfo_noise_waveform[i];
            p = a-128;
            break;
        }
        chip->lfa = a * chip->amd / 128;
        chip->lfp = p * chip->pmd / 128;
        chip->lfp_s[s] = (S16)chip->lfp;
lfo_done:

        /* advance(): noise */
        chip->noise_p += chip->noise_f;
        i = (chip->noise_p>>16);
        chip->noise_p &= 0xffff;
        while (i)
        {
            U32 j = ( (chip->noise_rng ^ (chip->noise_rng>>3) ) & 1) ^ 1;
            chip->noise_rng = (j<<16) | (chip->noise_rng>>1);
            i--;
        }

        /* advance(): CSM request issued by timer A on an earlier sample.
         * It is applied after this sample's phase step, so the block ends
         * here and the caller applies it. */
        if (chip->csm_req)
        {
            *csm = chip->csm_req;
            chip->csm_req = (chip->csm_req == 2) ? 1 : 0;
        }

        /* timer A */
        if (chip->tim_A)
        {
            chip->tim_A_val -= ( 1 << TIMER_SH );
            if (chip->tim_A_val <= 0)
            {
                chip->tim_A_val += chip->tim_A_tab[ chip->timer_A_index ];
                if (chip->irq_enable & 0x04)
                    chip->status |= 1;
                if (chip->irq_enable & 0x80)
                    chip->csm_req = 2;
            }
        }

        if (*csm)
        {
            s++;
            break;
        }
    }
    chip->egcum[s] = (U16)cum;
    chip->eg_timer = eg_timer;
    *am_any = any;
    {
        unsigned k, r = 1;
        chip->lchg[0] = 0;
        for (k = 1; k < s; k++)
            if (chip->lfp_s[k] != chip->lfp_s[k-1])
                chip->lchg[r++] = (U16)k;
        chip->lchg[r] = 0xffff;
        chip->nruns = r;
    }
    return s;
}

/* Phase steps for a channel with LFO phase modulation: original advance()
 * logic, including its per-channel increment cache, evaluated once per run
 * of samples with the same LFO PM value. */
static void pm_steps(struct X68cYM *chip, Chan *c)
{
    unsigned r;
    for (r = 0; r < chip->nruns; r++)
    {
        U32 *inc = chip->runinc[r];
        S32 mod_ind = chip->lfp_s[chip->lchg[r]];
        if (c->pms < 6)
            mod_ind >>= (6 - c->pms);
        else
            mod_ind = (S32)((U32)mod_ind << (c->pms - 5));
        if (mod_ind)
        {
            if (c->pm_mod != mod_ind)
            {
                U32 kc_channel = c->op[0].kc_i + mod_ind;
                c->pm_inc[0] = op_freq(chip, &c->op[0], kc_channel);
                c->pm_inc[1] = op_freq(chip, &c->op[1], kc_channel);
                c->pm_inc[2] = op_freq(chip, &c->op[2], kc_channel);
                c->pm_inc[3] = op_freq(chip, &c->op[3], kc_channel);
                c->pm_mod = mod_ind;
            }
            inc[0] = c->pm_inc[0];
            inc[1] = c->pm_inc[1];
            inc[2] = c->pm_inc[2];
            inc[3] = c->pm_inc[3];
        }
        else
        {
            inc[0] = c->op[0].freq;
            inc[1] = c->op[1].freq;
            inc[2] = c->op[2].freq;
            inc[3] = c->op[3].freq;
        }
    }
}

/* ------------------------------------------------------------------ */
/* Envelope clock inside a block. Ticks are numbered 1..egcum[n] from    */
/* eg_base. Only ticks with (cnt & cmask) == 0 can change an operator,   */
/* and the next such tick is computed directly.                          */

X68C_INLINE U32 next_tick(const Chan *c, U32 eg_base, U32 done)
{
    U32 cnt = eg_base + done;
    if (c->cmask == 0xffffffffu)
        return 0xffffffffu;
    return ((cnt | c->cmask) + 1) - eg_base;
}

/* Process ticks from+1..to (original order), return the next useful tick. */
X68C_NOINLINE U32 chan_ticks(Chan *c, U32 eg_base, U32 from, U32 to)
{
    U32 t;
    for (t = from + 1; t <= to; t++)
    {
        U32 cnt = eg_base + t;
        if (!(cnt & c->cmask))
            chan_eg(c, cnt);
    }
    return next_tick(c, eg_base, to);
}

/* Attenuation (times 4) entering op_out. Without AM it is clamped to
 * QUIET4, where op_out returns exactly 0 like the skipped operator. */
X68C_INLINE U32 base4(const Op *o, int AMON)
{
    U32 e = o->tl + (U32)o->volume;
    if (!AMON && e > ENV_QUIET) e = ENV_QUIET;
    return e << 2;
}

/* ------------------------------------------------------------------ */
/* Channel kernel. ALG, AMON and NOISE are compile-time constants at     */
/* every call site, so each combination becomes its own tight loop.      */

X68C_INLINE void chan_block(Chan *c, const struct X68cYM *chip, unsigned n,
                            int *outl, int *outr, const U16 *chg, const U32 (*sets)[4],
                            const U32 eg_base, const int ALG, const int AMON, const int NOISE)
{
    Op *o0 = &c->op[0], *o1 = &c->op[1], *o2 = &c->op[2], *o3 = &c->op[3];
    U32 p0 = o0->phase, p1 = o1->phase, p2 = o2->phase, p3 = o3->phase;
    U32 b0 = base4(o0, AMON), b1 = base4(o1, AMON), b2 = base4(o2, AMON);
    U32 b3 = NOISE ? o3->tl + (U32)o3->volume : base4(o3, AMON);
    S32 fp = c->fb_prev, fc = c->fb_curr, mv = c->mem_value;
    const U32 fbs = c->fb_shift;
    const U32 fbm = fbs ? 0xffffffffu : 0;
    const U32 pl = c->panl, pr = c->panr;
    const U32 amsh = AMON ? c->ams - 1 + 2 : 0;
    const U32 m0 = o0->AMmask, m1 = o1->AMmask, m2 = o2->AMmask, m3 = o3->AMmask;
    const U16 *egcum = chip->egcum;
    const U16 *am = chip->am;
    const U8 *nz = chip->nz;
    U32 tq = next_tick(c, eg_base, 0);
    unsigned s = 0;

    /* outer loop: runs with constant phase steps (one run unless the
     * channel uses LFO phase modulation); inner loop: samples */
    while (s < n)
    {
    const U32 i0 = sets[0][0], i1 = sets[0][1], i2 = sets[0][2], i3 = sets[0][3];
    unsigned end = chg[1] < n ? chg[1] : n;
    ++sets; ++chg;
    for (; s < end; s++)
    {
        U32 e0, e1, e2, e3;
        S32 in, P, out, x1, x2, x3;

        /* envelope clock ticks of this sample (advance_eg) */
        if (egcum[s+1] >= tq)
        {
            tq = chan_ticks(c, eg_base, egcum[s], egcum[s+1]);
            b0 = base4(o0, AMON); b1 = base4(o1, AMON); b2 = base4(o2, AMON);
            b3 = NOISE ? o3->tl + (U32)o3->volume : base4(o3, AMON);
        }

        e0 = b0; e1 = b1; e2 = b2; e3 = b3;
        if (AMON)
        {
            U32 AM4 = (U32)am[s] << amsh;           /* (lfa << (ams-1)) * 4 */
            e0 += AM4 & m0; e1 += AM4 & m1; e2 += AM4 & m2;
            if (NOISE) e3 += (AM4 >> 2) & m3; else e3 += AM4 & m3;
        }

        /* M1 with self-feedback (op_calc1) */
        in = fp + fc;
        P = fc;
        fp = fc;
        if (AMON && e0 >= QUIET4)
            fc = 0;
        else
        {
            U32 pm = ((U32)in << fbs) & fbm;
            fc = op_out(((p0 & ~(U32)FREQ_MASK) + pm) >> FREQ_SH, e0);
        }

        /* connections: same signal flow as set_connect()/chan_calc() */
        switch (ALG)
        {
        case 0:
            x1 = CALC(p1, e1, mv);
            x2 = CALC(p2, e2, P);
            out = 0; mv = x2;
            break;
        case 1:
            x1 = CALC(p1, e1, mv);
            x2 = CALC(p2, e2, 0);
            out = 0; mv = P + x2;
            break;
        case 2:
            x1 = CALC(p1, e1, mv);
            x2 = CALC(p2, e2, 0);
            out = 0; mv = x2;
            x1 = P + x1;
            break;
        case 3:
            x1 = CALC(p1, e1, 0);
            x2 = CALC(p2, e2, P);
            x1 = mv + x1;
            out = 0; mv = x2;
            break;
        case 4:
            x1 = CALC(p1, e1, 0);
            x2 = CALC(p2, e2, P);
            out = x2;
            break;
        case 5:
            x1 = CALC(p1, e1, mv);
            x2 = CALC(p2, e2, P);
            out = x1 + x2; x1 = P;
            mv = P;
            break;
        case 6:
            x1 = CALC(p1, e1, 0);
            x2 = CALC(p2, e2, P);
            out = x1 + x2; x1 = 0;
            break;
        default:
            x1 = CALC(p1, e1, 0);
            x2 = CALC(p2, e2, 0);
            out = P + x1 + x2; x1 = 0;
            break;
        }
        /* x1 now holds the C2 modulation input */
        if (NOISE)
        {
            S32 noiseout = 0;
            if (e3 < 0x3ff)
                noiseout = (e3 ^ 0x3ff) * 2;
            x3 = nz[s] ? noiseout : -noiseout;
        }
        else
            x3 = CALC(p3, e3, x1);
        out += x3;

        outl[s] += out & pl;
        outr[s] += out & pr;

        /* phase generator (advance) */
        p0 += i0; p1 += i1; p2 += i2; p3 += i3;
    }
    }

    o0->phase = p0; o1->phase = p1; o2->phase = p2; o3->phase = p3;
    c->fb_prev = fp; c->fb_curr = fc; c->mem_value = mv;
}

#define CHAN_CASES(AMON, NOISE) \
    switch (c->alg) { \
    case 0: chan_block(c, chip, n, l, r, chg, sets, eg0, 0, AMON, NOISE); break; \
    case 1: chan_block(c, chip, n, l, r, chg, sets, eg0, 1, AMON, NOISE); break; \
    case 2: chan_block(c, chip, n, l, r, chg, sets, eg0, 2, AMON, NOISE); break; \
    case 3: chan_block(c, chip, n, l, r, chg, sets, eg0, 3, AMON, NOISE); break; \
    case 4: chan_block(c, chip, n, l, r, chg, sets, eg0, 4, AMON, NOISE); break; \
    case 5: chan_block(c, chip, n, l, r, chg, sets, eg0, 5, AMON, NOISE); break; \
    case 6: chan_block(c, chip, n, l, r, chg, sets, eg0, 6, AMON, NOISE); break; \
    default: chan_block(c, chip, n, l, r, chg, sets, eg0, 7, AMON, NOISE); break; \
    }

X68C_NOINLINE void render_chan(struct X68cYM *chip, Chan *c, unsigned n,
                               int *l, int *r, U32 eg0, U32 am_any, int noise)
{
    static const U16 nochg[2] = { 0, 0xffff };
    const U16 *chg;
    const U32 (*sets)[4];
    int amon = c->ams && am_any;

#ifndef X68C_NO_IDLE_SKIP
    /* All four operators off and no feedback history: the original core
     * computes zero output and no envelope change for this channel; only
     * phases of silent operators move, and KEY_ON resets them before they
     * can be heard again. Only the delayed M1 value needs updating. */
    if (!noise && !(c->op[0].state | c->op[1].state | c->op[2].state | c->op[3].state)
        && !c->fb_prev && !c->fb_curr)
    {
        switch (c->alg)
        {
        case 0: case 1: case 2: case 3: case 5:
            c->mem_value = 0;
            break;
        }
        return;
    }
#endif

    if (c->pms)
    {
        pm_steps(chip, c);
        chg = chip->lchg;
        sets = (const U32 (*)[4])chip->runinc;
    }
    else
    {
        c->pm_inc[0] = c->op[0].freq; c->pm_inc[1] = c->op[1].freq;
        c->pm_inc[2] = c->op[2].freq; c->pm_inc[3] = c->op[3].freq;
        chg = nochg;
        sets = (const U32 (*)[4])&c->pm_inc;
        /* pm_inc doubles as the constant step store; keep the cache key
         * invalid so a later PM block recomputes it. */
        c->pm_mod = 0x7fffffff;
    }

    if (noise)
    {
        /* Channel 7 with noise is rare: one generic loop per AM mode, with
         * the algorithm selected at run time, keeps the code small. */
        if (amon) chan_block(c, chip, n, l, r, chg, sets, eg0, (int)c->alg, 1, 1);
        else chan_block(c, chip, n, l, r, chg, sets, eg0, (int)c->alg, 0, 1);
    }
    else
    {
        if (amon) { CHAN_CASES(1, 0) } else { CHAN_CASES(0, 0) }
    }
}

void x68c_ym_render(struct X68cYM *chip, unsigned length, int *left, int *right)
{
    unsigned done = 0;
    while (done < length)
    {
        unsigned n = length - done, i;
        U32 csm, am_any, eg0 = chip->eg_cnt;
        int *l = left + done, *r = right + done;
        if (n > X68C_BLOCK)
            n = X68C_BLOCK;
        n = prepare_block(chip, n, &csm, &am_any);

        for (i = 0; i < n; i++) { l[i] = 0; r[i] = 0; }
        for (i = 0; i < 8; i++)
            render_chan(chip, &chip->ch[i], n, l, r, eg0, am_any,
                        i == 7 && (chip->noise & 0x80));
        chip->eg_cnt = eg0 + chip->egcum[n];

        if (csm)
        {
            unsigned ch, k;
            for (ch = 0; ch < 8; ch++)
            {
                Chan *c = &chip->ch[ch];
                for (k = 0; k < 4; k++)
                {
                    if (csm == 2) KEY_ON(&c->op[k], 2, chip->eg_cnt);
                    else KEY_OFF(&c->op[k], 2);
                }
                chan_refresh(c);
            }
        }
        done += n;
    }

    if (chip->tim_B)
    {
        chip->tim_B_val -= ( length << TIMER_SH );
        if (chip->tim_B_val<=0)
        {
            chip->tim_B_val += chip->tim_B_tab[ chip->timer_B_index ];
            if ( chip->irq_enable & 0x08 )
                chip->status |= 2;
        }
    }
}

/* Same rule as x68_ym_activity(): channel panned and an audible carrier. */
unsigned x68c_ym_activity(const struct X68cYM *chip)
{
    static const unsigned carriers[] = {8,8,8,8,12,14,14,15};
    unsigned ch, op, result = 0;
    for (ch = 0; ch < 8; ++ch)
    {
        const Chan *c = &chip->ch[ch];
        unsigned mask;
        if (!c->panl && !c->panr) continue;
        mask = carriers[c->alg & 7];
        for (op = 0; op < 4; ++op)
        {
            const Op *o = &c->op[op];
            if ((mask & (1U<<op)) && o->state && o->volume + (int)o->tl < ENV_QUIET)
            {
                result |= 1U<<ch;
                break;
            }
        }
    }
    return result;
}
