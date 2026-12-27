/* Archipelago fork: reading the game's memory safely.
 *
 * The engine maps the Xbox's RAM flat and makes a range the game has freed unreadable (its NtFreeVirtualMemory
 * MEM_DECOMMIT is VirtualProtect PAGE_NOACCESS, src/kernel/kernel_memory.c). A pointer the fork keeps from an earlier
 * frame, or reads out of a game object that has just gone, can point there, and reading it is an access violation that
 * takes the whole program down (an early build crashed this way on the way back to the title after a lost
 * rival fight, reading the fight's freed mission object). So every pointer the fork follows is checked first.
 *
 * Since 2026-12-24 the engine makes a freed range read-only instead (the game itself reads a little past what it has
 * freed). For the fork a freed range is still gone: only writable pages count, so the fork neither acts on a freed
 * object nor writes into one (a write there would fault). */
#ifndef JSRF_RANDO_MEM_H
#define JSRF_RANDO_MEM_H
#include <stdint.h>
#ifdef _WIN32
#include <windows.h>
#endif

/* 1 when [addr, addr + span) is inside guest RAM and, on Windows, committed, readable and writable right now (not a
   range the game has freed). */
static inline int rando_readable(uint32_t addr, uint32_t span)
{
    if (addr < 0x10000u || span > (1u << 20) || addr >= (64u << 20) - span) return 0;
#ifdef _WIN32
    {
        uintptr_t p = (uintptr_t)&MEM8(addr), end = p + span;
        while (p < end) {
            MEMORY_BASIC_INFORMATION mbi;
            if (!VirtualQuery((const void *)p, &mbi, sizeof mbi)) return 0;
            if (mbi.State != MEM_COMMIT || !mbi.Protect || (mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD))) return 0;
            if (!(mbi.Protect & (PAGE_READWRITE | PAGE_EXECUTE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_WRITECOPY)))
                return 0;                                  /* read-only: a range the game has freed */
            p = (uintptr_t)mbi.BaseAddress + mbi.RegionSize;
        }
    }
#endif
    return 1;
}
#endif
