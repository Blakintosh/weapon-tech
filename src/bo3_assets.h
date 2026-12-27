// BO3 asset pools (DB_XAssetPool) and rawfiles, shared by bo3_stencil.h (technique sets), stub_boot (persist=) and
// weapon_tech (its cfg baked into the map zone as a rawfile).
//
// DB_XAssetPool is filled in at runtime. It's taken from its known address on the two supported exes, else found as a
// run of plausible 32-byte pool entries in the exe's writable data with the item sizes of four known types.
//
// Extended pools: engine_fixes.dll (pool.<type>=<total>) VirtualAllocs more slots for a type and hangs them off the end
// of its free list, leaving pool and itemCount alone. Once the stock slots are used up, freeHead and the assets
// allocated after that live outside the static array. So freeHead is only checked for alignment, and walks over a
// type's items (ForEachPoolSlot) also cover the blocks found on its free list (FindPoolBlocks).
#pragma once
#include "bo3_zone.h"
#include "bo3_build.h"

namespace
{
	struct XAssetPool
	{
		uint8_t *pool;
		uint32_t itemSize;
		int32_t itemCount;
		uint8_t isSingleton[4];
		int32_t itemAllocCount;
		void *freeHead;
	};
	static_assert(sizeof(XAssetPool) == 32, "XAssetPool layout");

	constexpr int kAssetTypeCount = 0x67;
	constexpr int kTechsetType = 8;
	constexpr uint32_t kTechsetSize = 0x70;  // name, flags, 12 technique pointers

	bool InExeImage(const void *p)
	{
		auto *nt = reinterpret_cast<IMAGE_NT_HEADERS *>(g_base + reinterpret_cast<IMAGE_DOS_HEADER *>(g_base)->e_lfanew);
		return p >= g_base && p < g_base + nt->OptionalHeader.SizeOfImage;
	}

	// The pools are static arrays in the exe. The free list head may be outside the array once the pool is extended.
	bool PlausiblePool(const XAssetPool &p)
	{
		if (!p.pool)
			return !p.itemSize && !p.itemCount;
		return InExeImage(p.pool) && p.itemSize >= 4 && p.itemSize <= 0x40000 && p.itemCount > 0 &&
		       p.itemCount <= (1 << 22) && !(reinterpret_cast<uintptr_t>(p.freeHead) & 7);
	}

	// Item sizes the table has at these types on both exes: techset, rawfile, attachmentunique, weapon.
	bool LooksLikePoolTable(const XAssetPool *pools)
	{
		if (pools[kTechsetType].itemSize != kTechsetSize || pools[0x2F].itemSize != 0x18 || pools[32].itemSize != 0x840 ||
		    pools[23].itemSize != 0x300 || !pools[0].pool)
			return false;
		for (int i = 0; i < kAssetTypeCount; i++)
			if (!PlausiblePool(pools[i]))
				return false;
		return true;
	}

	void *g_hostAssetPools;  // LibreOps3 hands its table over (weapon_tech.cpp, before the cfg is read)
	XAssetPool *FindAssetPools()
	{
		static XAssetPool *s_pools;
		if (s_pools)
			return s_pools;
		if (g_hostAssetPools)
			return s_pools = static_cast<XAssetPool *>(g_hostAssetPools);
		if (!g_base)
			g_base = reinterpret_cast<uint8_t *>(GetModuleHandleA(nullptr));
		const size_t tableSize = sizeof(XAssetPool) * kAssetTypeCount;
		const uintptr_t known = IsEnhancedExe() ? 0xF3B0C70 : IsRetailExe() ? 0x93883F0 : 0;
		if (known && Readable(At<uint8_t>(known), tableSize) && LooksLikePoolTable(At<XAssetPool>(known)))
			return s_pools = At<XAssetPool>(known);
		// Runs of adjacent writable regions, not one region at a time: on retail Arxan leaves the image's pages with mixed
		// protections, and the table straddles a region boundary.
		auto *nt = reinterpret_cast<IMAGE_NT_HEADERS *>(g_base + reinterpret_cast<IMAGE_DOS_HEADER *>(g_base)->e_lfanew);
		uint8_t *end = g_base + nt->OptionalHeader.SizeOfImage;
		uint8_t *runStart = nullptr;
		MEMORY_BASIC_INFORMATION mbi;
		for (uint8_t *r = g_base; r <= end; r = static_cast<uint8_t *>(mbi.BaseAddress) + mbi.RegionSize)
		{
			const bool ok = r < end && VirtualQuery(r, &mbi, sizeof(mbi)) && mbi.State == MEM_COMMIT &&
			                (mbi.Protect & (PAGE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY)) &&
			                !(mbi.Protect & (PAGE_GUARD | PAGE_NOACCESS));
			if (ok && !runStart)
				runStart = r;
			if (ok)
				continue;
			if (runStart)
			{
				for (uint8_t *q = runStart; q + tableSize <= r; q += 8)
				{
					auto *pools = reinterpret_cast<XAssetPool *>(q);
					if (pools[kTechsetType].itemSize == kTechsetSize && LooksLikePoolTable(pools))
						return s_pools = pools;
				}
				runStart = nullptr;
			}
			if (r >= end || !VirtualQuery(r, &mbi, sizeof(mbi)))
				break;
		}
		return nullptr;
	}

	// ---- extension blocks ----------------------------------------------------------------------------------------------
	// Slots outside a pool's static array, found by walking its free list: a link that leaves the array lands in a block
	// another DLL allocated, which is taken whole (its VirtualAlloc allocation, at most 256 MB, the link at a slot
	// boundary). Remembered once seen, so a block whose slots are all in use later is still walked. A block is only
	// seen while one of its slots is free; one filled completely before the first walk is missed.
	struct PoolBlock
	{
		const XAssetPool *pool;
		uint8_t *mem;
		int count;
	};
	constexpr int kMaxPoolBlocks = 64;
	PoolBlock g_poolBlocks[kMaxPoolBlocks];
	volatile LONG g_poolBlockCount;  // entries are only appended, each written before the count goes up
	SRWLOCK g_poolBlockLock = SRWLOCK_INIT;  // one walk adds blocks at a time

	bool InPoolArray(const XAssetPool &p, const void *slot)
	{
		auto *s = static_cast<const uint8_t *>(slot);
		return s >= p.pool && s < p.pool + static_cast<size_t>(p.itemSize) * p.itemCount && (s - p.pool) % p.itemSize == 0;
	}

	const PoolBlock *PoolBlockOf(const XAssetPool &p, const void *slot)
	{
		auto *s = static_cast<const uint8_t *>(slot);
		for (int i = 0; i < g_poolBlockCount; i++)
		{
			const PoolBlock &b = g_poolBlocks[i];
			if (b.pool == &p && s >= b.mem && s < b.mem + static_cast<size_t>(p.itemSize) * b.count)
				return (s - b.mem) % p.itemSize == 0 ? &b : nullptr;
		}
		return nullptr;
	}

	// A slot of the pool: in its static array or in a block found so far.
	bool IsPoolSlot(const XAssetPool &p, const void *slot) { return InPoolArray(p, slot) || PoolBlockOf(p, slot); }

	// The block holding `slot` (a link off the free list) as a new PoolBlock; false if it doesn't look like one.
	bool ProbePoolBlock(const XAssetPool &p, uint8_t *slot)
	{
		MEMORY_BASIC_INFORMATION mbi;
		if (!VirtualQuery(slot, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT || mbi.Type != MEM_PRIVATE ||
		    mbi.Protect != PAGE_READWRITE)
			return false;
		auto *base = static_cast<uint8_t *>(mbi.AllocationBase);
		if ((slot - base) % p.itemSize)
			return false;
		// The allocation's size: its regions, from its base on.
		constexpr size_t kMaxBlock = 256u << 20;
		size_t size = 0;
		for (uint8_t *r = base; size <= kMaxBlock && VirtualQuery(r, &mbi, sizeof(mbi)) && mbi.AllocationBase == base;
		     r += mbi.RegionSize)
		{
			if (mbi.State != MEM_COMMIT)
				return false;
			size += mbi.RegionSize;
		}
		if (size > kMaxBlock || slot + p.itemSize > base + size || g_poolBlockCount == kMaxPoolBlocks)
			return false;
		g_poolBlocks[g_poolBlockCount] = {&p, base, static_cast<int>(size / p.itemSize)};
		InterlockedIncrement(&g_poolBlockCount);
		return true;
	}

	// Walks the pool's free list and records the blocks it leads into. Read-only and unlocked: a slot taken mid-walk has
	// its first qword overwritten by the asset (its name pointer), and the walk stops at the first link it can't place.
	void FindPoolBlocks(const XAssetPool &p)
	{
		AcquireSRWLockExclusive(&g_poolBlockLock);
		const int maxSteps = p.itemCount + (1 << 22);
		auto *cur = static_cast<uint8_t *>(p.freeHead);
		for (int steps = 0; cur && steps < maxSteps; steps++)
		{
			if ((reinterpret_cast<uintptr_t>(cur) & 7) || (!IsPoolSlot(p, cur) && !ProbePoolBlock(p, cur)))
				break;
			cur = *reinterpret_cast<uint8_t *volatile *>(cur);
		}
		ReleaseSRWLockExclusive(&g_poolBlockLock);
	}

	// Calls fn(slot) for every slot of the pool, the static array first, then the blocks found on its free list, until fn
	// returns false. Free slots are included: their first qword is a free-list link (IsPoolSlot), not a name.
	template <typename Fn>
	void ForEachPoolSlot(const XAssetPool &p, Fn fn)
	{
		if (!p.pool)
			return;
		for (int i = 0; i < p.itemCount; i++)
			if (!fn(p.pool + static_cast<size_t>(p.itemSize) * i))
				return;
		FindPoolBlocks(p);
		const int blocks = g_poolBlockCount;
		for (int b = 0; b < blocks; b++)
			if (g_poolBlocks[b].pool == &p)
				for (int i = 0; i < g_poolBlocks[b].count; i++)
					if (!fn(g_poolBlocks[b].mem + static_cast<size_t>(p.itemSize) * i))
						return;
	}

	// ---- rawfiles ------------------------------------------------------------------------------------------------------
	struct RawFile
	{
		const char *name;
		int32_t len;
		int32_t pad;
		const char *buffer;
	};
	constexpr int kRawFileType = 0x2F;

	// The rawfile pool (nullptr if the pools aren't found or entry 0x2F isn't rawfile-shaped).
	const XAssetPool *RawFilePool()
	{
		XAssetPool *pools = FindAssetPools();
		if (!pools || pools[kRawFileType].itemSize != sizeof(RawFile))
			return nullptr;
		return &pools[kRawFileType];
	}

	// Calls fn(RawFile &) for every loaded rawfile named `name` whose buffer is readable; returns how many there were.
	template <typename Fn>
	int ForEachRawFile(const XAssetPool &pool, const char *name, Fn fn)
	{
		size_t want = strlen(name) + 1;
		int n = 0;
		ReadCache rc;  // one VirtualQuery per region, resident pages from the working set (was a VirtualQuery per name)
		ForEachPoolSlot(pool, [&](uint8_t *slot) {
			RawFile &item = *reinterpret_cast<RawFile *>(slot);
			if (!item.name || IsPoolSlot(pool, item.name) || !rc.Readable(item.name, want) || memcmp(item.name, name, want) != 0)
				return true;
			if (item.len <= 0 || item.len > 0x1000000 || !Readable(item.buffer, item.len))  // once, for the match
				return true;
			fn(item);
			n++;
			return true;
		});
		return n;
	}
}
