#pragma once

#include <vector>
#include <sstream>
#include "parsec.h"
#include "Guest.h"
#include "Stringer.h"
#include <map>
#include <algorithm>
#include <random>
#include <deque>
#include <mutex>
#include <cstdint>

using namespace std;

#define GUESTLIST_MAX_GUESTS 64

/// How much per-guest connection history is kept for the guest list and connection panel.
constexpr int64_t GUEST_NET_HISTORY_MS = 5 * 60 * 1000;

/// One metrics poll (every 2 s) for one guest: Parsec's numbers plus the
/// resend rates worked out from its cumulative counters since the last poll.
struct GuestNetSample
{
	int64_t atMs{ 0 };               ///< GuestList::netNowMs() when polled.
	float latencyMs{ 0 };            ///< Round trip, host <-> guest.
	float bitrateMbps{ 0 };          ///< Video bitrate to this guest.
	float encodeMs{ 0 };             ///< Host encode time per frame.
	float decodeMs{ 0 };             ///< Guest decode time per frame.
	uint32_t queuedFrames{ 0 };      ///< Frames waiting to be decoded on the guest.
	float resentPercent{ 0 };        ///< Video packets resent (fast + slow) since the last poll, % of packets sent.
	float slowResentPercent{ 0 };    ///< Slow resends only: most likely real packet loss.
	bool sendingVideo{ false };      ///< Any video packets were sent since the last poll.
};

typedef struct MyMetrics
{
	ParsecMetrics metrics{ 0, 0, 0, 0, 0.0, 0.0, 0.0, 0.0 };
	int congested{ 0 };
	float averageNetworkLatency{ 0 };
	uint32_t averageNetworkLatencySize{ 0 };
	float peakNetworkLatency{ 0 };
	int64_t connectedAtMs{ 0 };      ///< When metrics were first seen for this guest.
	uint32_t resendSpikes{ 0 };      ///< Polls with slow resends (likely loss), since connecting.
} MyMetrics;

class GuestList
{
public:
	static GuestList& instance;

	void setGuests(ParsecGuest* guests, int guestCount);
	vector<Guest> &getGuests();
	vector<Guest> getPlayingGuests();
	vector<Guest> getRandomGuests(int count = 1, bool ignoreSpectators = true);
	vector<Guest> getGuestsAfterGuest(uint32_t targetGuestID, int count = 1, bool ignoreSpectators = true);
	
	void toggleSpectator(uint32_t targetGuestID);

	void clear();
	const bool find(uint32_t targetGuestID, Guest *result);
	const bool find(const char* targetName, Guest* result);
	const bool find(string targetName, Guest* result);
	const int findIndex(uint32_t targetGuestID);
	MyMetrics getMetrics(uint32_t id);
	void deleteMetrics(uint32_t id);
	void updateMetrics(ParsecGuest* guests, int guestCount);
	/// Up to the last GUEST_NET_HISTORY_MS of samples for a guest, oldest first.
	vector<GuestNetSample> getNetHistory(uint32_t id);
	/// Monotonic clock used for sample times.
	static int64_t netNowMs();
	bool pop(uint32_t userID);
	bool setInputPermissions(uint32_t userID, bool gamepad, bool keyboard, bool mouse);

	const char* guestNames[GUESTLIST_MAX_GUESTS];
private:
	vector<Guest> _guests;
	// Some chat commands keep a copy of the guest list, so the lock must survive
	// copying: a copy gets its own unlocked mutex.
	struct CopyableMutex {
		mutex m;
		CopyableMutex() = default;
		CopyableMutex(const CopyableMutex&) {}
		CopyableMutex& operator=(const CopyableMutex&) { return *this; }
	};
	// Written by the latency poll thread, read by the UI: guarded by _metricsMutex.
	CopyableMutex _metricsMutex;
	map<uint32_t, MyMetrics> _metrics;
	map<uint32_t, deque<GuestNetSample>> _netHistory;
	map<uint32_t, ParsecPermissions> _inputPermissions;
};



