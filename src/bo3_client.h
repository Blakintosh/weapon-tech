// Per local client (splitscreen player) state for the viewmodel layers. Included by bo3_additive.h.
//
// The engine draws one viewport after the other on the same thread, and every viewmodel hook runs once per viewport. The
// layers keep their state (fades, springs, clip history, the DObj caches) in plain globals, so in splitscreen the two
// players shared it: every hook saw "another gun / another playerState" and started over. Sway and recoil reset twice a
// frame, fades got a dt of 0, and the one-entry caches (bone rigs, ammohide, leaf checks) were rebuilt and logged twice a
// frame. Now each such global is a block here, and a hook first selects its client: the live values go to the old
// client's copy and the new client's come back. The layers' own code is unchanged. With one player nothing is ever
// copied: the select is one compare.
//
//   VmPerClient g_vpcX(g_x);   registers g_x (trivially copyable). Its value at registration is what a client starts with.
//   VmClientEnter(lc, ps)      the anim hooks, which know the local client number
//   VmClientFor(ps)            the hooks that only have a cg / playerState (camera, gun placement, shots)
//
// State the skeleton hook reads isn't swapped, as that hook may run on another thread: it is an array by client, found
// by its DObj (bo3_ik.h IkView, RgView below).
#pragma once
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <type_traits>

namespace
{
	constexpr int kVmClients = 4;
	int g_vmClient;                          // whose state is in the globals
	const uint8_t *g_vmClientPs[kVmClients];  // each client's predicted playerState
	double g_vmClientSeen[kVmClients] = {-1, -1, -1, -1};

	struct VmBlock
	{
		void *live;
		size_t size;
		uint8_t *fresh;               // the value at registration
		uint8_t *saved[kVmClients];
	};
	constexpr int kVmMaxBlocks = 48;
	VmBlock g_vmBlocks[kVmMaxBlocks];
	int g_vmBlockCount;
	bool g_vmSavedOk[kVmClients];
	void (*g_vmClientSwap)(int from, int to, bool fresh);  // state inside the config tables (bo3_additive.h)

	struct VmPerClient
	{
		template <typename T> explicit VmPerClient(T &live)
		{
			static_assert(std::is_trivially_copyable<T>::value, "per-client state is copied as bytes");
			if (g_vmBlockCount >= kVmMaxBlocks)
				abort();  // a build error in practice: raise kVmMaxBlocks
			VmBlock &b = g_vmBlocks[g_vmBlockCount++];
			b.live = &live, b.size = sizeof(T);
			b.fresh = static_cast<uint8_t *>(malloc(sizeof(T)));
			if (!b.fresh)
				abort();
			memcpy(b.fresh, &live, sizeof(T));
		}
	};

	void VmClientSwitch(int to)
	{
		const int from = g_vmClient;
		if (to == from)
			return;
		const bool fresh = !g_vmSavedOk[to];
		for (int i = 0; i < g_vmBlockCount; i++)
		{
			VmBlock &b = g_vmBlocks[i];
			if (!b.saved[from] && !(b.saved[from] = static_cast<uint8_t *>(malloc(b.size))))
				return;  // out of memory on the very first switch: stay shared
			memcpy(b.saved[from], b.live, b.size);
		}
		if (g_vmClientSwap)
			g_vmClientSwap(from, to, fresh);  // the globals are still the old client's here
		for (int i = 0; i < g_vmBlockCount; i++)
			memcpy(g_vmBlocks[i].live, fresh ? g_vmBlocks[i].fresh : g_vmBlocks[i].saved[to], g_vmBlocks[i].size);
		g_vmSavedOk[from] = true;
		g_vmClient = to;
	}

	void VmClientEnter(int lc, const uint8_t *ps)
	{
		if (lc < 0 || lc >= kVmClients)
			lc = 0;
		VmClientSwitch(lc);
		g_vmClientPs[lc] = ps;
	}

	// An unknown playerState keeps the current client.
	void VmClientFor(const uint8_t *ps)
	{
		if (ps == g_vmClientPs[g_vmClient])
			return;
		for (int i = 0; i < kVmClients; i++)
			if (g_vmClientPs[i] && g_vmClientPs[i] == ps)
				return VmClientSwitch(i);
	}

	// The config tables were re-read: the other clients' copies point into the old ones, so they start over.
	void VmClientForget()
	{
		for (bool &ok : g_vmSavedOk)
			ok = false;
	}
}
