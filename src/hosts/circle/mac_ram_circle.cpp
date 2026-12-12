//
// mac_ram_circle.cpp — see mac_ram_okapia.h.
//
// Copyright (C) 2026  Jonathan Pepin
// SPDX-License-Identifier: GPL-3.0-or-later
//
#include "okapia_circle.h"

#include <circle/memory.h>
#include <circle/alloc.h>
#include <circle/armv8mmu.h>
#include <circle/logger.h>
#include <circle/koptions.h>
#include <circle/synchronize.h>
#include <circle/translationtable64.h>
#include <string.h>

#include "mac_ram_okapia.h"

#define FROM "okapia-macram"

static void  *s_pBlock;
static size_t s_nBytes;

void *MacRamClaim (size_t nBytes)
{
    if (s_pBlock != 0)
    {
        if (nBytes <= s_nBytes)
        {
            CLogger::Get ()->Write (FROM, LogNotice,
                                    "Reusing the %u MB block for the other Macintosh",
                                    (unsigned) (s_nBytes / (1024 * 1024)));
            memset (s_pBlock, 0, s_nBytes);     // as a first claim finds it
            return s_pBlock;
        }
        CLogger::Get ()->Write (FROM, LogError,
                                "The block is %u MB and %u MB are wanted: the first "
                                "claim must be the largest",
                                (unsigned) (s_nBytes / (1024 * 1024)),
                                (unsigned) (nBytes / (1024 * 1024)));
        return 0;
    }

    // HEAP_ANY: above 1 GB when the board has it, low memory otherwise. A raw
    // block and not operator new — there are no constructors to run over a
    // quarter of a gigabyte.
    // On a 64 KB boundary and in whole 64 KB pages, the MMU's: the guest space
    // aliases it page by page (MacGuestSpaceAlias below). Never freed, so the
    // allocation's own start need not be kept.
    const size_t nPages = (nBytes + 0xFFFF) & ~(size_t) 0xFFFF;
    void *pRaw = CMemorySystem::HeapAllocate (nPages + 0x10000, HEAP_ANY);
    s_pBlock = pRaw != 0 ? (void *) (((uintptr) pRaw + 0xFFFF) & ~(uintptr) 0xFFFF) : 0;
    if (s_pBlock == 0)
    {
        CLogger::Get ()->Write (FROM, LogError, "Cannot allocate %u MB for the Mac",
                                (unsigned) (nBytes / (1024 * 1024)));
        return 0;
    }
    s_nBytes = nBytes;
    // Cleared, as the desktop's fresh pages are. DRAM holds noise at power-on and the last Macintosh after a Restart
    // (a board reset keeps it): a start must not meet either. About 50 ms for 280 MB, once per boot.
    memset (s_pBlock, 0, nBytes);
    return s_pBlock;
}

/*
 *  The PowerPC engine's guest space (mac_ram_okapia.h, docs/notes/research/guest-space.md)
 *
 *  4 GB and a page of virtual addresses at GUEST_SPACE, above the RAM Circle
 *  maps 1:1, through level 3 tables of our own hung in Circle's level 2 table
 *  (TTBR0_EL1), whose entries above 4 GB Circle leaves empty on a Pi 4 but for
 *  the PCIe window at 24 GB. Each 512 MB of the space gets its own table when a
 *  region lies in it; the others share one. Every page that nothing aliases is
 *  the stray page, one 64 KB page of plain memory behind all of them, as
 *  vm.hpp's stray page is behind every stray; page 0 is the zero page, memory of
 *  its own. Circle's tables walk with the caches (TCR_EL1 write-back), so a
 *  change needs a barrier and a TLB invalidation, broadcast to the other cores:
 *  core 1's compositor reads the Mac's screen through the space. Only a hole
 *  (MacGuestSpaceHole, the NanoKernel 2 route's devices) is invalid, and the
 *  compositor reads none: every other change turns one valid page into another
 *  of the same attributes, and a table of our own takes the shared table's place
 *  filled as it is.
 *
 *  Off unless cmdline.txt carries guestspace=1. No driver may DMA from a pointer
 *  into the space, which is not a bus address: the SD card is read and written
 *  by the processor (EMMC2 without DMA), the network and sound copy into
 *  Circle's own buffers, and there is no USB disk.
 *
 *  A Pi 4 only: Circle gives a Pi 3, and QEMU's raspi3b, 4 GB of virtual
 *  addresses (TCR_EL1.T0SZ), which the space cannot fit in. There the engine
 *  keeps its windows.
 */
static const u64      GUEST_SPACE  = 0x200000000UL;        // 8 GB, below Circle's PCIe window (24 GB)
static const unsigned SPACE_PAGES  = 0x10000 + 1;          // 64 KB pages: 4 GB and the page past it
static const unsigned SPACE_TABLES = (SPACE_PAGES + 8191) / 8192;  // 512 MB each
static const unsigned OWN_TABLES   = 8;                     // for the first 4 GB; the last page's is shared

// Descriptors as the 64-bit words the MMU reads (Circle's unions have no such view)
static u64 *s_pOwn[OWN_TABLES];    // 0 until a region needs it
static u64 *s_pShared;             // every entry the stray page
static u8                          *s_pStrayPage;
static u8                          *s_pZeroPage;
static bool                         s_bSpaceRefused;

static u64 PageDescriptor (uintptr nPhysical)
{
    TARMV8MMU_LEVEL3_PAGE_DESCRIPTOR Desc;
    memset (&Desc, 0, sizeof Desc);
    TARMV8MMU_LEVEL3_PAGE_DESCRIPTOR *p = &Desc;
    p->Value11       = 3;
    p->AttrIndx      = ATTRINDX_NORMAL;
    p->AP            = ATTRIB_AP_RW_EL1;
    p->SH            = ATTRIB_SH_INNER_SHAREABLE;
    p->AF            = 1;
    p->OutputAddress = ARMV8MMUL3PAGEADDR ((u64) nPhysical);
    p->PXN           = 1;       // data only: the translator's code is elsewhere
    p->UXN           = 1;
    u64 nValue;
    memcpy (&nValue, &Desc, sizeof nValue);
    return nValue;
}

static u64 TableDescriptor (uintptr nTable)
{
    TARMV8MMU_LEVEL2_TABLE_DESCRIPTOR Desc;
    memset (&Desc, 0, sizeof Desc);
    Desc.Value11      = 3;
    Desc.TableAddress = ARMV8MMUL2TABLEADDR ((u64) nTable);
    Desc.APTable      = AP_TABLE_ALL_ACCESS;
    u64 nValue;
    memcpy (&nValue, &Desc, sizeof nValue);
    return nValue;
}

// Circle's level 2 table, from TTBR0_EL1 (the same on every core)
static volatile u64 *Level2 (void)
{
    u64 nTTBR;
    asm volatile ("mrs %0, ttbr0_el1" : "=r" (nTTBR));
    return (volatile u64 *) (uintptr) (nTTBR & 0x0000FFFFFFFF0000UL);
}

static void SpaceSync (void)
{
    asm volatile ("dsb ishst\n"
                  "tlbi vmalle1is\n"
                  "dsb ish\n"
                  "isb\n" ::: "memory");
}

static void FillStray (u64 *pTable)
{
    const u64 nStray = PageDescriptor ((uintptr) s_pStrayPage);
    for (unsigned i = 0; i < ARMV8MMU_TABLE_ENTRIES; i++)
    {
        pTable[i] = nStray;
    }
}

// One 64 KB page of the space; its 512 MB stretch gets a table of its own first
static bool SetPage (unsigned nPage, u64 nDescriptor)
{
    const unsigned nTable = nPage >> 13;
    if (s_pOwn[nTable] == 0)
    {
        s_pOwn[nTable] = (u64 *) palloc ();
        if (s_pOwn[nTable] == 0)
        {
            CLogger::Get ()->Write (FROM, LogError, "Guest space: no memory for a table");
            return false;
        }
        FillStray (s_pOwn[nTable]);
        DataSyncBarrier ();
        Level2 ()[(unsigned) (GUEST_SPACE >> 29) + nTable] = TableDescriptor ((uintptr) s_pOwn[nTable]);
    }
    s_pOwn[nTable][nPage & 8191] = nDescriptor;
    return true;
}

unsigned char *MacGuestSpaceReserve (void)
{
    if (s_bSpaceRefused)
    {
        return 0;
    }
    // Off unless cmdline.txt says guestspace=1, as the desktop's OKAPIA_GUEST_SPACE=1:
    // one kernel measures both ways
    CKernelOptions *pOptions = CKernelOptions::Get ();
    if (pOptions == 0 || pOptions->GetAppOptionDecimal ("guestspace", 0) != 1)
    {
        return 0;
    }
    u64 nTCR;
    asm volatile ("mrs %0, tcr_el1" : "=r" (nTCR));
    if ((nTCR & TCR_EL1_T0SZ__MASK) > TCR_EL1_T0SZ_64GB)
    {
        s_bSpaceRefused = true;
        CLogger::Get ()->Write (FROM, LogNotice,
                                "No guest space: %u bits of virtual address (a Pi 3, QEMU); the PowerPC engine keeps its windows",
                                64 - (unsigned) (nTCR & TCR_EL1_T0SZ__MASK));
        return 0;
    }
    volatile u64 *pLevel2 = Level2 ();
    const unsigned nFirst = (unsigned) (GUEST_SPACE >> 29);

    if (s_pShared == 0)
    {
        // Once per power-on: the pages, the shared table, and the level 2 entries
        // that hang the space in Circle's table, which must be empty
        for (unsigned i = 0; i < SPACE_TABLES; i++)
        {
            if (pLevel2[nFirst + i] != 0)
            {
                s_bSpaceRefused = true;
                CLogger::Get ()->Write (FROM, LogError, "No guest space: Circle maps %#lx already",
                                        (unsigned long) (GUEST_SPACE + ((u64) i << 29)));
                return 0;
            }
        }
        s_pStrayPage = (u8 *) palloc ();
        s_pZeroPage  = (u8 *) palloc ();
        s_pShared    = (u64 *) palloc ();
        if (s_pStrayPage == 0 || s_pZeroPage == 0 || s_pShared == 0)
        {
            s_bSpaceRefused = true;
            CLogger::Get ()->Write (FROM, LogError, "No guest space: no memory for its tables");
            return 0;
        }
        FillStray (s_pShared);
        DataSyncBarrier ();
        for (unsigned i = 0; i < SPACE_TABLES; i++)
        {
            pLevel2[nFirst + i] = TableDescriptor ((uintptr) s_pShared);
        }
        SpaceSync ();
        CLogger::Get ()->Write (FROM, LogNotice, "Guest space at %#lx: 4 GB and a page of virtual addresses",
                                (unsigned long) GUEST_SPACE);
    }

    // Fresh at each start: no alias left from the last Macintosh, every page the
    // stray page again but page 0, and both pages cleared
    for (unsigned i = 0; i < OWN_TABLES; i++)
    {
        if (s_pOwn[i] != 0)
        {
            FillStray (s_pOwn[i]);
        }
    }
    memset (s_pStrayPage, 0, 0x10000);
    memset (s_pZeroPage, 0, 0x10000);
    if (!MacGuestSpaceAlias ((unsigned char *) (uintptr) GUEST_SPACE, 0, s_pZeroPage, 0x10000))
    {
        return 0;
    }
    return (unsigned char *) (uintptr) GUEST_SPACE;
}

bool MacGuestSpaceAlias (unsigned char *pSpace, unsigned nGuest, void *pHost, size_t nBytes)
{
    if ((uintptr) pSpace != GUEST_SPACE || s_pShared == 0
        || (((uintptr) pHost | nGuest | nBytes) & 0xFFFF) != 0 || (u64) nGuest + nBytes > ((u64) 1 << 32))
    {
        CLogger::Get ()->Write (FROM, LogError, "Guest space: %#x, %u bytes from %p is not in whole pages of it",
                                nGuest, (unsigned) nBytes, pHost);
        return false;
    }
    for (size_t nDone = 0; nDone < nBytes; nDone += 0x10000)
    {
        if (!SetPage ((unsigned) ((nGuest + nDone) >> 16), PageDescriptor ((uintptr) pHost + nDone)))
        {
            return false;
        }
    }
    SpaceSync ();
    return true;
}

bool MacGuestSpaceHole (unsigned char *pSpace, unsigned nGuest, size_t nBytes)
{
    if ((uintptr) pSpace != GUEST_SPACE || s_pShared == 0
        || ((nGuest | nBytes) & 0xFFFF) != 0 || (u64) nGuest + nBytes > ((u64) 1 << 32))
    {
        CLogger::Get ()->Write (FROM, LogError, "Guest space: no hole at %#x, %u bytes", nGuest, (unsigned) nBytes);
        return false;
    }
    for (size_t nDone = 0; nDone < nBytes; nDone += 0x10000)
    {
        if (!SetPage ((unsigned) ((nGuest + nDone) >> 16), 0))     // invalid: a load or store faults
        {
            return false;
        }
    }
    SpaceSync ();
    return true;
}

/*
 *  A hole's fault (step 4). Circle's synchronous stub keeps no register and its
 *  ExceptionHandler never returns: no fault resumes there. Core 0, where the
 *  engines run, gets a vector table of its own, Circle's but for its synchronous
 *  exceptions at EL1. Circle's code runs in EL1t, on SP_EL0 (startup64.S), so
 *  its faults come by the first entry, "current EL with SP_EL0", not by the
 *  SP_ELx one (which a fault in an exception handler takes); both go to
 *  OkapiaSyncStub, which runs on SP_EL1, as every exception does. It keeps every register
 *  the C code may change (x0-x30, q0-q7, q16-q31), asks OkapiaGuestAbort, and
 *  resumes at the PC it answers; on 0 it puts every register back and goes on to
 *  Circle's SynchronousStub, which stops as it always did. Core 1 keeps Circle's.
 */
static TMacGuestFault *s_pFault;

extern "C" u64 OkapiaGuestAbort (u64 nESR, u64 nFAR, u64 nELR)
{
    // A data abort at EL1 (EC 0x25) in the space: the engine's, if a site of its code faulted
    if (((nESR >> 26) & 0x3F) == 0x25 && nFAR - GUEST_SPACE < (u64) SPACE_PAGES << 16 && s_pFault != 0)
    {
        return (*s_pFault) ((uintptr_t) nELR);
    }
    return 0;
}

asm (
"	.text\n"
"	.align	11\n"
"	.globl	OkapiaVectorTable\n"
"OkapiaVectorTable:\n"
"	.align	7\n	b	OkapiaSyncStub\n"           // current EL with SP_EL0, synchronous: Circle's EL1t code
"	.align	7\n	b	IRQStub\n"
"	.align	7\n	b	FIQStub\n"
"	.align	7\n	b	SErrorStub\n"
"	.align	7\n	b	OkapiaSyncStub\n"           // current EL with SP_EL1, synchronous: a fault in a handler
"	.align	7\n	b	IRQStub\n"
"	.align	7\n	b	FIQStub\n"
"	.align	7\n	b	SErrorStub\n"
"	.align	7\n	b	UnexpectedStub\n"           // from EL0: none under Circle (an HVC from EL1 goes to EL2's table)
"	.align	7\n	b	UnexpectedStub\n"
"	.align	7\n	b	UnexpectedStub\n"
"	.align	7\n	b	UnexpectedStub\n"
"	.align	7\n	b	UnexpectedStub\n"
"	.align	7\n	b	UnexpectedStub\n"
"	.align	7\n	b	UnexpectedStub\n"
"	.align	7\n	b	UnexpectedStub\n"
"	.align	2\n"
"OkapiaSyncStub:\n"
"	sub	sp, sp, #(16 * 16 + 24 * 16)\n"      // x0-x30 and a spare, q0-q7 and q16-q31
"	stp	x0, x1, [sp, #0]\n"
"	stp	x2, x3, [sp, #16]\n"
"	stp	x4, x5, [sp, #32]\n"
"	stp	x6, x7, [sp, #48]\n"
"	stp	x8, x9, [sp, #64]\n"
"	stp	x10, x11, [sp, #80]\n"
"	stp	x12, x13, [sp, #96]\n"
"	stp	x14, x15, [sp, #112]\n"
"	stp	x16, x17, [sp, #128]\n"
"	stp	x18, x19, [sp, #144]\n"
"	stp	x20, x21, [sp, #160]\n"
"	stp	x22, x23, [sp, #176]\n"
"	stp	x24, x25, [sp, #192]\n"
"	stp	x26, x27, [sp, #208]\n"
"	stp	x28, x29, [sp, #224]\n"
"	str	x30, [sp, #240]\n"
"	add	x9, sp, #256\n"
"	stp	q0, q1, [x9, #0]\n"
"	stp	q2, q3, [x9, #32]\n"
"	stp	q4, q5, [x9, #64]\n"
"	stp	q6, q7, [x9, #96]\n"
"	stp	q16, q17, [x9, #128]\n"
"	stp	q18, q19, [x9, #160]\n"
"	stp	q20, q21, [x9, #192]\n"
"	stp	q22, q23, [x9, #224]\n"
"	stp	q24, q25, [x9, #256]\n"
"	stp	q26, q27, [x9, #288]\n"
"	stp	q28, q29, [x9, #320]\n"
"	stp	q30, q31, [x9, #352]\n"
"	mrs	x0, esr_el1\n"
"	mrs	x1, far_el1\n"
"	mrs	x2, elr_el1\n"
"	bl	OkapiaGuestAbort\n"
"	cbz	x0, 1f\n"
"	msr	elr_el1, x0\n"
"1:	mov	x10, x0\n"                              // kept for the choice below (x10 is put back last)
"	add	x9, sp, #256\n"
"	ldp	q0, q1, [x9, #0]\n"
"	ldp	q2, q3, [x9, #32]\n"
"	ldp	q4, q5, [x9, #64]\n"
"	ldp	q6, q7, [x9, #96]\n"
"	ldp	q16, q17, [x9, #128]\n"
"	ldp	q18, q19, [x9, #160]\n"
"	ldp	q20, q21, [x9, #192]\n"
"	ldp	q22, q23, [x9, #224]\n"
"	ldp	q24, q25, [x9, #256]\n"
"	ldp	q26, q27, [x9, #288]\n"
"	ldp	q28, q29, [x9, #320]\n"
"	ldp	q30, q31, [x9, #352]\n"
"	ldp	x0, x1, [sp, #0]\n"
"	ldp	x2, x3, [sp, #16]\n"
"	ldp	x4, x5, [sp, #32]\n"
"	ldp	x6, x7, [sp, #48]\n"
"	ldp	x12, x13, [sp, #96]\n"
"	ldp	x14, x15, [sp, #112]\n"
"	ldp	x16, x17, [sp, #128]\n"
"	ldp	x18, x19, [sp, #144]\n"
"	ldp	x20, x21, [sp, #160]\n"
"	ldp	x22, x23, [sp, #176]\n"
"	ldp	x24, x25, [sp, #192]\n"
"	ldp	x26, x27, [sp, #208]\n"
"	ldp	x28, x29, [sp, #224]\n"
"	ldr	x30, [sp, #240]\n"
"	cbz	x10, 2f\n"
"	ldp	x8, x9, [sp, #64]\n"
"	ldp	x10, x11, [sp, #80]\n"
"	add	sp, sp, #(16 * 16 + 24 * 16)\n"
"	eret\n"
"2:	ldp	x8, x9, [sp, #64]\n"
"	ldp	x10, x11, [sp, #80]\n"
"	add	sp, sp, #(16 * 16 + 24 * 16)\n"
"	b	SynchronousStub\n"
);

extern "C" char OkapiaVectorTable[];

bool MacGuestSpaceOnFault (TMacGuestFault *pHandler)
{
    if (s_pShared == 0)
    {
        return false;       // no space: the board refused it before
    }
    s_pFault = pHandler;
    static bool s_bInstalled;
    if (!s_bInstalled)
    {
        // The engine's core, the one this runs on
        asm volatile ("msr vbar_el1, %0\n"
                      "isb\n" :: "r" (OkapiaVectorTable) : "memory");
        s_bInstalled = true;
        CLogger::Get ()->Write (FROM, LogNotice, "Guest space: the holes' faults come to the engine (core 0's vectors)");
    }
    return true;
}
