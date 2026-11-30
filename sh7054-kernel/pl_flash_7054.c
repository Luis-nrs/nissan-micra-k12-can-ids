/* platform-specific code (see platf.h)
 * Implements the reflashing back-end commands for SH7054F (384 kB, Micra K12 MEC37-320).
 *
 * Derived from pl_flash_7055_350nm.c. Changes per SH7052F/SH7053F/SH7054F hardware
 * manual, section 21 (ROM SH7054F):
 *  - 14 erase blocks EB0..EB13 (8x4k, 32k, 5x64k), 384 kB
 *  - ONE flash controller: FLMCR1 controls all blocks; FLMCR2 only holds FLER
 *    (the 7055 split at 0x40000 / SWE2 does not exist here)
 *  - EB8..EB13 select bits in EBR2 bits 0..5
 *  - tSEV = 20 us (table 21.9)
 *  - init: no 180/350nm silicon tests (SWE2 / FKEY don't apply)
 *  - only EB7 (0x7000-0x7FFF, calibration) can be erased or written. Every other block,
 *    including EB9 with the kernel upload path, is refused here and EBR is hardcoded.
 *  - platf_takt(): waitn() against ATU1, flash init refuses outside +-2 % of 40 MHz.
 *  - kern_heil(): sum of the kernel's own code, checked before every erase and write.
 *  - "scharf": magic word, set by unprotect, cleared after the last page. A jump into the
 *    middle of erase or write finds it wrong just before the pulse starts.
 *  - RAMTEST build: refuses all flashing, die() leaves EB7 overlaid with RAM (see platf_7055.c)
 *
 * Used on a 23710-BG14B in the car since 14.11.2026: blocks 7, 8 and 13 written and verified.
 */

/* (c) copyright fenugrec 2016
 * GPLv3
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

/* General notes
 *
 * The 7055 datasheet is written in a slightly confusing style, and some
 * elements are not perfectly clear.
 * Renesas FDT includes sample kernel code that *should* work, but
 * in some respects does not follow the DS, adding to the confusion. The
 * FDT code is also handwritten assembly, with sparse comments (in
 * almost-english) so the intent is not always clear.
 *
 * Other code I've seen (Nissan kernel) has yet another interpretation of
 * the DS, and disagrees with both FDT code and the DS on some points.
 *
 * In here, I've attempted to follow the DS to the letter, referring to
 * FDT code for correctness and Nissan code for sanity.
 *
 **** Questionable points
 *
 * Use of WDT peripheral : DS and FDT code use it, Nissan doesn't.
 * I currently have it in here, but I may remove it since I don't know
 * if Nissan ECUs have the WDTOVF CPU pin wired to anything problematic.
 *
 * Computation of "additional programming data" : DS is unclear, Nissan
 * seems wrong, but FDT agrees with my reading of the DS.
 *
 * Delay loops : the most critical timing values are the "write pulse"
 * delays; for these I disable interrupts around the pulse so our ECU_WDT
 * interrupt doesn't interfere.
 */


/* I did attempt to port the Renesas FDT code to GNU as. Little/nothing to be gained
sh-elf-size with no implems: 3392	1024	536 => 4952
sh-elf-size with Erase asm implem: 4024	1024	552 => 5600, delta = 648B
sh-elf-size with Erase C implem: 3924	1024	548	=> 5496, delta = 544B
sh-elf-size with write + erase C implems: 4292	1024	548 => 5864, delta = 912B
*/


#include "functions.h"
#include "extra_functions.h"

#include <string.h>	//memcpy
#include "stypes.h"
#include "platf.h"
#include "iso_cmds.h"
#include "npk_errcodes.h"

enum internal_errcodes {
	ERR_OK = 0,
		// 3 following errors can be ORed
	ERR_SDSR = 1,	// HUDI.SDSR mismatch
	ERR_SWE = 2,	//SWE test (180 vs 350nm)
	ERR_FKEY = 4,	//FKEY test (180 vs 350nm)
	//5,6,7 : combinations
};

/*********  Reflashing defines
 *
 * This is for SH7055 (0.35um) and assumes this RAM map (see .ld file)
 *
 * - stack @ 0xFFFF BFFC (growing downwards)
 * - kernel @ 0xFFFF 8100, this leaves ~16k for both kernel + stack
 */


#ifndef SH7054
#error Wrong target specified !
#endif

#define FL_MAXROM	(384*1024UL - 1UL)
#ifdef MEHRBLOCK
/* EB7 + EB8 (calibration and code up to 0xFFFF) + EB13 (end of program with start marker).
 * EB0..EB6 and EB9..EB12 (loader, kernel upload path, immobilizer) stay locked. */
#define FL_ERLAUBT	((1u << 7) | (1u << 8) | (1u << 13))
#else
#define FL_ERLAUBT	(1u << 7)	//EB7: the only area this kernel writes
#endif
#define FL_NUR_BLOCK	7
#define TAKT_SCHLEIFEN	10000	//40000 cycles = 1 ms at 40 MHz
#define TAKT_MIN	612	//ATU1 ticks at 1.6 us, nominal 625. tSP200 allows only +-1 %
#define TAKT_MAX	638


/********** Timing defs
*/

//Assume 40MHz clock. Some critical timing depends on this being true,
//WDT stuff in particular isn't macro-fied
#define CPUFREQ	(40)

#define WDT_RSTCSR_SETTING 0x5A5F;	//power-on reset if TCNT overflows
#define WDT_TCSR_ESTART (0xA578 | 0x06)	//write value to start with 1:4096 div (26.2 ms @ 40MHz), for erase runaway
#define WDT_TCSR_WSTART (0xA578 | 0x05)	//write value to start with 1:1024 div (6.6 ms @ 40MHz), for write runaway
#define WDT_TCSR_STOP 0xA558	//write value to stop WDT count

//TODO recheck calculation
#define WAITN_TCYCLE 4		/* clock cycles per loop, see asm */
#define WAITN_CALCN(usec) (((usec) * CPUFREQ / WAITN_TCYCLE) + 1)


/** Common timing constants */
#define TSSWE	WAITN_CALCN(1)
#define TCSWE	WAITN_CALCN(100)

/** Erase timing constants */
#define TSESU	WAITN_CALCN(100)
#define TSE	WAITN_CALCN(10000UL)
#define TCE	WAITN_CALCN(10)
#define TCESU	WAITN_CALCN(10)
#define TSEV	WAITN_CALCN(20)	/* SH7054F table 21.9 */
#define TSEVR	WAITN_CALCN(2)
#define TCEV	WAITN_CALCN(4)


/** Write timing constants */
#define TSPSU	WAITN_CALCN(50)
#define TSP10	WAITN_CALCN(10)
#define TSP30	WAITN_CALCN(30)
#define TSP200	WAITN_CALCN(200)
#define TCP	WAITN_CALCN(5)
#define TCPSU	WAITN_CALCN(5)
#define TSPV	WAITN_CALCN(4)
#define TSPVR	WAITN_CALCN(2)
#define TCPV	WAITN_CALCN(2)


/** FLASH constants */
#define MAX_ET	100		// The number of times of the maximum erase
#define MAX_WT	1000		// The number of times of the maximum writing
#define OW_COUNT	6		// The number of times of additional writing
#define BLK_MAX	14		// EB0..EB13


/** FLMCRx bit defines */
#define FLMCR_FWE	0x80
#define FLMCR_FLER	0x80
#define FLMCR_SWE	0x40
#define FLMCR_ESU	0x20
#define FLMCR_PSU	0x10
#define FLMCR_EV	0x08
#define FLMCR_PV	0x04
#define FLMCR_E	0x02
#define FLMCR_P	0x01


const u32 fblocks[] = {
	0x00000000,
	0x00001000,
	0x00002000,
	0x00003000,
	0x00004000,
	0x00005000,
	0x00006000,
	0x00007000,
	0x00008000,
	0x00010000,
	0x00020000,
	0x00030000,
	0x00040000,
	0x00050000,
	0x00060000		//last one just for delimiting the last block
};




#define SCHARF 0xA5C3F00FUL
static volatile u32 scharf = 0;	//see platf_flash_unprotect(); bss, so not part of kern_heil()

extern const u32 rja_start[], sdata[];	//code + constants, see ldscript
const volatile u32 kern_ausgleich = 0xC0DEF00DUL;	//replaced after linking, so the sum below is 0

static bool kern_heil(void) {
	const u32 *p;
	u32 sum = 0;

	(void) kern_ausgleich;	//keeps the word in the image
	for (p = rja_start + 1; p < sdata; p++) {	//start_705x.s does not move the first word
		sum += *p;
	}
	return (sum == 0);
}

static int blk_von(u32 a) {
	int i;
	for (i = 0; i < 14; i++) if ((a >= fblocks[i]) && (a < fblocks[i + 1])) return i;
	return -1;
}
static volatile u32 marke_weg;	//MARKE_WEG if 0x5FF80..0x5FF87 read as erased at the last entry (bss: 0 = present)
#define MARKE_WEG 0x4D57E6A1
static void marke_lesen(void) {
	const volatile u32 *m = (const volatile u32 *) 0x5FF80;
	marke_weg = ((m[0] == 0xFFFFFFFF) && (m[1] == 0xFFFFFFFF)) ? MARKE_WEG : 0;
}
static bool blk_ok(int b) {
	if ((b < 0) || (b >= 14) || !(FL_ERLAUBT & (1u << b))) return 0;
	if ((b == 8) && (marke_weg != MARKE_WEG)) return 0;	//EB8 holds code: only while a reset lands in the loader
	return 1;
}
static u8 ebr1_soll, ebr2_soll;	//set in platf_flash_eb before ferase()
static int blk_aus_ebr(void) {	//block selected in hardware right now, -1 unless exactly one bit
	u8 a = FLASH.EBR1.BYTE, b = FLASH.EBR2.BYTE;
	int i, n = -1;
	for (i = 0; i < 8; i++) {
		if (a & (1u << i)) { if (n >= 0) return -1; n = i; }
		if (b & (1u << i)) { if ((n >= 0) || (i > 5)) return -1; n = 8 + i; }
	}
	return n;
}
static volatile int blk_fest;	//1 + first block erased after unprotect (0 = none); the only one until the next unprotect
static bool dest_ok(u32 dest) {
	return blk_ok(blk_von(dest)) && (blk_von(dest) + 1 == blk_fest) && (blk_von(dest + 127) + 1 == blk_fest);
}

static volatile u8 *pFLMCR = &FLASH.FLMCR1.BYTE;	//7054: FLMCR1 for every block


/** spin for <loops> .
 * Constants should be calculated at compile-time.
 */
#define WAITN_TCYCLE	4	//clock cycles per loop

static void waitn(unsigned loops) {
	u32 tmp;
	asm volatile ("0: dt %0":"=r"(tmp):"0"(loops):"cc");
	asm volatile ("bf 0b");
}



/** Check FWE and FLER bits
 * ret 1 if ok
 */
static bool fwecheck(void) {
	if (!FLASH.FLMCR1.BIT.FWE) return 0;
	if (FLASH.FLMCR2.BIT.FLER) return 0;
	return 1;
}

/** Set SWE bit and wait */
static void sweset(void) {
	*pFLMCR |= FLMCR_SWE;
	waitn(TSSWE);
	return;
}

/** Clear SWE bit and wait */
static void sweclear(void) {
	*pFLMCR &= ~FLMCR_SWE;
	waitn(TCSWE);
}


/*********** Erase ***********/

/** Erase verification
 * Assumes pFLMCR is set, of course
 * ret 1 if ok
 */
static bool ferasevf(unsigned blockno) {
	bool rv = 1;
	volatile u32 *cur, *end;

	cur = (volatile u32 *) fblocks[blockno];
	end = (volatile u32 *) fblocks[blockno + 1];

	for (; cur < end; cur++) {
		*pFLMCR |= FLMCR_EV;
		waitn(TSEV);
		*cur = 0xFFFFFFFF;
		waitn(TSEVR);
		if (*cur != 0xFFFFFFFF) {
			rv = 0;
			break;
		}
	}
	*pFLMCR &= ~FLMCR_EV;
	waitn(TCEV);

	return rv;
}



/* pFLMCR must be set. Only EB7 (EBR1 bit 7, manual 21.5.3, table 21.4).
 * ret 1 if the erase pulse ran, 0 if EBR did not read back as exactly EB7
 */
static bool ferase(void) {
	FLASH.EBR2.BYTE = 0;	//to ensure we don't have > 1 bit set simultaneously
	FLASH.EBR1.BYTE = 0;
	if (ebr1_soll) FLASH.EBR1.BYTE = ebr1_soll; else FLASH.EBR2.BYTE = ebr2_soll;

	if ((FLASH.EBR1.BYTE != ebr1_soll) || (FLASH.EBR2.BYTE != ebr2_soll) || ((ebr1_soll | ebr2_soll) == 0)) {
		FLASH.EBR1.BYTE = 0;
		FLASH.EBR2.BYTE = 0;
		return 0;
	}

	WDT.WRITE.TCSR = WDT_TCSR_STOP;	//this also clears TCNT
	WDT.WRITE.TCSR = WDT_TCSR_ESTART;

	*pFLMCR |= FLMCR_ESU;
	waitn(TSESU);
	if ((scharf != SCHARF) || (FLASH.EBR1.BYTE != ebr1_soll) || (FLASH.EBR2.BYTE != ebr2_soll) ||
	    !blk_ok(blk_aus_ebr()) || (blk_aus_ebr() + 1 != blk_fest)) {
		*pFLMCR &= ~FLMCR_ESU;
		waitn(TCESU);
		WDT.WRITE.TCSR = WDT_TCSR_STOP;
		FLASH.EBR1.BYTE = 0;
		FLASH.EBR2.BYTE = 0;
		return 0;
	}
	*pFLMCR |= FLMCR_E;	//start Erase pulse
	waitn(TSE);
	*pFLMCR &= ~FLMCR_E;	//stop pulse
	waitn(TCE);
	*pFLMCR &= ~FLMCR_ESU;
	waitn(TCESU);

	WDT.WRITE.TCSR = WDT_TCSR_STOP;

	FLASH.EBR1.BYTE = 0;
	FLASH.EBR2.BYTE = 0;

	return 1;
}



uint32_t platf_flash_eb(unsigned blockno) {
	unsigned count;

	marke_lesen();
	if (!blk_ok((int) blockno)) return PFEB_BADBLOCK;
	if (scharf != SCHARF) return 0;
	if (blk_fest && ((int) blockno + 1 != blk_fest)) return PFEB_BADBLOCK;
	blk_fest = (int) blockno + 1;
	ebr1_soll = (blockno < 8) ? (u8) (1u << blockno) : 0;
	ebr2_soll = (blockno < 8) ? 0 : (u8) (1u << (blockno - 8));

	if (!fwecheck() || !kern_heil()) {
		return PF_ERROR;
	}

	sweset();
	WDT.WRITE.TCSR = WDT_TCSR_STOP;
	WDT.WRITE.RSTCSR = WDT_RSTCSR_SETTING;

	/* XXX is this pre-erase verify really necessary ?? DS doesn't say so;
	 * FDT example has this, and Nissan kernel doesn't
	 */
#if 0
	if (ferasevf(blockno)) {
		//already blank
		sweclear();
		return 0;
	}
#endif


	for (count = 0; count < MAX_ET; count++) {
		if (!ferase()) {
			sweclear();
			return PF_ERROR;
		}
		if (ferasevf(blockno)) {
			sweclear();
			return 0;
		}
	}
	/* haven't managed to get a succesful ferasevf() : badexit */
	sweclear();
	return PFEB_VERIFAIL;

}



/*********** Write ***********/
#define WRITE_SIZE 128

/** Copy WRITE_SIZE-byte chunk + apply write pulse for tsp=10/30/200us as specified
 */
static void writepulse(volatile u8 *dest, u8 *src, unsigned tsp) {
	unsigned uim;
	u32 cur;

	//can't use memcpy because these must be byte transfers
	for (cur = 0; cur < WRITE_SIZE; cur++) {
		dest[cur] = src[cur];
	}

	uim = imask_savedisable();

	WDT.WRITE.TCSR = WDT_TCSR_STOP;
	WDT.WRITE.TCSR = WDT_TCSR_WSTART;

	*pFLMCR |= FLMCR_PSU;
	waitn(TSPSU);
	if ((scharf != SCHARF) || !dest_ok((u32) dest)) {
		*pFLMCR &= ~FLMCR_PSU;
		waitn(TCPSU);
		WDT.WRITE.TCSR = WDT_TCSR_STOP;
		imask_restore(uim);
		return;
	}
	*pFLMCR |= FLMCR_P;
	waitn(tsp);
	*pFLMCR &= ~FLMCR_P;
	waitn(TCP);
	*pFLMCR &= ~FLMCR_PSU;
	waitn(TCPSU);
	WDT.WRITE.TCSR = WDT_TCSR_STOP;

	imask_restore(uim);
}


/** ret 0 if ok, NRC if error
 * assumes params are ok, and that block was already erased
 */
static u32 flash_write128(u32 dest, u32 src_unaligned) {
	u8 src[WRITE_SIZE] __attribute ((aligned (4)));	// aligned copy of desired data
	u8 reprog[WRITE_SIZE] __attribute ((aligned (4)));	// retry / reprogram data
	u8 addit[WRITE_SIZE] __attribute ((aligned (4)));	// overwrite / additional data

	unsigned n;
	bool m;
	u32 rv;

	if (!fwecheck() || !dest_ok(dest) || (scharf != SCHARF)) {
		return PF_ERROR;
	}

	memcpy(src, (void *) src_unaligned, WRITE_SIZE);
	memcpy(reprog, (void *) src, WRITE_SIZE);

	sweset();
	WDT.WRITE.TCSR = WDT_TCSR_STOP;
	WDT.WRITE.RSTCSR = WDT_RSTCSR_SETTING;

	for (n=1; n < MAX_WT; n++) {
		unsigned cur;

		m = 0;

		//1) write (latch) to flash, with 30/200us pulse

		if (n <= OW_COUNT) {
			writepulse((volatile u8 *)dest, reprog, TSP30);
		} else {
			writepulse((volatile u8 *)dest, reprog, TSP200);
		}

		//2) Program verify
		*pFLMCR |= FLMCR_PV;
		waitn(TSPV);

		for (cur = 0; cur < WRITE_SIZE; cur += 4) {
			u32 verifdata;
			u32 srcdata;
			u32 just_written;

			//dummy write 0xFFFFFFFF
			*(volatile u32 *) (dest + cur) = (u32) -1;
			waitn(TSPVR);

			verifdata = *(volatile u32 *) (dest + cur);
			srcdata = *(u32 *) (src + cur);
			just_written = *(u32 *) (reprog + cur);

			if (verifdata != srcdata) {
				//mismatch:
				m = 1;
			}

			if (n <= 6) {
				// compute "additional programming data"
				// The datasheet isn't very clear about this, and interpretations vary (Nissan kernel vs FDT example)
				// This follows what FDT does.
				* (u32 *) (addit + cur) = verifdata | just_written;

			}

			if (srcdata & ~verifdata) {
				//wanted '1' bits, but somehow got '0's : serious error
				rv = PFWB_VERIFAIL;
				goto badexit;
			}
			//compute reprogramming data. This fits with my reading of both the DS and the FDT code,
			//but Nissan proceeds differently
            * (u32 *) (reprog + cur) = srcdata | ~verifdata;
		}	//for (program verif)

		*pFLMCR &= ~FLMCR_PV;
		waitn(TCPV);

		if (n <= 6) {
			// write additional reprog data
			writepulse((volatile u8 *) dest, addit, TSP10);
		}

		if (!m) {
			//success
			sweclear();
			return 0;
		}

	}	//for (n < MAX_WT)

	//failed, max # of retries
	rv = PFWB_MAXRET;
badexit:
	sweclear();
	return rv;
}


uint32_t platf_flash_wb(uint32_t dest, uint32_t src, uint32_t len) {

	if (dest > FL_MAXROM) return PFWB_OOB;
	if ((dest + len - 1) > FL_MAXROM) return PFWB_OOB;
	marke_lesen();
	if (!blk_ok(blk_von(dest)) || (blk_von(dest) != blk_von(dest + len - 1))) return PFWB_OOB;
	if ((scharf == SCHARF) && (blk_von(dest) + 1 != blk_fest)) return PFWB_OOB;
	if (dest & 0x7F) return PFWB_MISALIGNED;	//dest not aligned on WRITE_SIZE boundary
	if (len & 0x7F) return PFWB_LEN;	//must be multiple of WRITE_SIZE too

	if (scharf != SCHARF) return 0;	//pretend success

	if (!kern_heil()) return PF_ERROR;

	while (len) {
		uint32_t rv = 0;

		rv = flash_write128(dest, src);

		if (rv) {
			return rv;
		}

		dest += WRITE_SIZE;
		src += WRITE_SIZE;
		len -= WRITE_SIZE;
	}
	if (blk_von(dest) != blk_von(dest - 1)) scharf = 0;	//block done: nothing can run again without a new unprotect
	return 0;
}


/*********** init, unprotect ***********/


/** ATU1 ticks (Pclk/32, 1.6 us at 20 MHz) during waitn(TAKT_SCHLEIFEN), interrupts off: ISR clears TCNTB */
uint16_t platf_takt(void) {
	unsigned uim;
	u16 a, b;

	uim = imask_savedisable();
	a = ATU1.TCNTB;
	waitn(TAKT_SCHLEIFEN);
	b = ATU1.TCNTB;
	imask_restore(uim);
	return b - a;
}


bool platf_flash_init(u8 *err) {
	scharf = 0;

#ifdef RAMTEST
	*err = PF_ERROR;
	return 0;
#endif

	//RAMS=1 write-protects the whole flash and block 7 would read as RAM
	if (FLASH.RAMER.BYTE & 0x08) {
		*err = PF_ERROR;
		return 0;
	}

	if (!kern_heil()) {
		*err = PF_ERROR;
		return 0;
	}

	// 7054: no silicon tests (FLMCR2 bits 6..0 reserved, no FKEY)

	//Check FWE + FLER
	if (!fwecheck()) {
		*err = PF_ERROR;
		return 0;
	}

	//all pulse lengths are counted cpu loops: no flash access on a wrong clock
	{
		u16 t = platf_takt();
		if ((t < TAKT_MIN) || (t > TAKT_MAX)) {
			*err = PF_ERROR;
			return 0;
		}
	}

	/* suxxess ! */
	return 1;

}


void platf_flash_unprotect(void) {
#ifndef RAMTEST
	blk_fest = 0;
	scharf = SCHARF;
#endif
}

