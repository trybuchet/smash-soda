#include "GuestList.h"
#include <chrono>

// Singleton instance (Meyer's singleton pattern)
static GuestList _guestListInstance;
GuestList& GuestList::instance = _guestListInstance;

void GuestList::setGuests(ParsecGuest* guests, int guestCount)
{
	stringstream comboStringStream;
	_guests.clear();

	for (size_t i = 0; i < guestCount; i++)
	{
		Guest guest(guests[i]);

		auto it = _inputPermissions.find(guest.userID);
		if (it != _inputPermissions.end()) {
			guest.allowGamepadInput = it->second.gamepad;
			guest.allowKeyboardInput = it->second.keyboard;
			guest.allowMouseInput = it->second.mouse;
		}
		else {
			ParsecPermissions perms{};
			perms.gamepad = guest.allowGamepadInput;
			perms.keyboard = guest.allowKeyboardInput;
			perms.mouse = guest.allowMouseInput;
			_inputPermissions[guest.userID] = perms;
		}

		_guests.push_back(guest);

		if (i < GUESTLIST_MAX_GUESTS)
		{
			guestNames[i] = guests[i].name;
		}
	}

}

vector<Guest>& GuestList::getGuests()
{
    return _guests;
}

void GuestList::clear()
{
	_guests.clear();
	_inputPermissions.clear();
}

const int GuestList::findIndex(uint32_t targetGuestID) {
	for (int i = 0; i != _guests.size(); ++i) {
		if (_guests[i].userID == targetGuestID)
			return i;
	}

	return -1;
}

const bool GuestList::find(uint32_t targetGuestID, Guest* result) {
	vector<Guest>::iterator i;
	for (i = _guests.begin(); i != _guests.end(); ++i) {
		if ((*i).userID == targetGuestID) {
			*result = *i;
			return true;
		}
	}

	return false;
}

const bool GuestList::find(string targetName, Guest* result) {
	static const uint64_t MINIMUM_MATCH = 3;
	uint64_t closestDistance = STRINGER_MAX_DISTANCE;
	uint64_t distance = STRINGER_MAX_DISTANCE;
	bool found = false;

	if (targetName.length() < MINIMUM_MATCH)
	{
		return false;
	}

	vector<Guest>::iterator gi;
	for (gi = _guests.begin(); gi != _guests.end(); ++gi)
	{
		distance = Stringer::fuzzyDistance((*gi).name, targetName);
		if (distance <= closestDistance && distance <= STRINGER_DISTANCE_CHARS(MINIMUM_MATCH))
		{
			// If this is a draw, choose one based on following criteria...
			if (distance == closestDistance)
			{
				std::string candidateName = (*gi).name;
				std::string currentName = result->name;

				// If search tag is shorter than both
				if (targetName.length() < candidateName.length() && targetName.length() < currentName.length())
				{
					// Pick the shortest
					if (candidateName.length() < currentName.length())
					{
						*result = *gi;
					}
				}
				// If search tag is larger than any of them
				else
				{
					// Pick the largest
					if (candidateName.length() > currentName.length())
					{
						*result = *gi;
					}
				}
			}
			else
			{
				*result = *gi;
			}

			closestDistance = distance;
			found = true;
		}
	}

	return found;
}

int64_t GuestList::netNowMs()
{
	return chrono::duration_cast<chrono::milliseconds>(chrono::steady_clock::now().time_since_epoch()).count();
}

MyMetrics GuestList::getMetrics(uint32_t id)
{
	lock_guard<mutex> lock(_metricsMutex.m);
	auto it = _metrics.find(id);
	if (it != _metrics.end()) {
		return it->second;
	}
	MyMetrics defaultValues;
	return defaultValues;
}

vector<GuestNetSample> GuestList::getNetHistory(uint32_t id)
{
	lock_guard<mutex> lock(_metricsMutex.m);
	auto it = _netHistory.find(id);
	if (it == _netHistory.end()) {
		return {};
	}
	return vector<GuestNetSample>(it->second.begin(), it->second.end());
}

void GuestList::deleteMetrics(uint32_t id)
{
	lock_guard<mutex> lock(_metricsMutex.m);
	_metrics.erase(id);
	_netHistory.erase(id);
}

void GuestList::updateMetrics(ParsecGuest* guests, int guestCount)
{
	const int64_t now = netNowMs();
	lock_guard<mutex> lock(_metricsMutex.m);
	for (int i = 0; i < guestCount; i++)
	{
		const ParsecMetrics& fresh = guests[i].metrics[0];
		auto it = _metrics.find(guests[i].id);
		if (it == _metrics.end())
		{
			// First poll: a baseline for the cumulative counters, not yet a sample.
			MyMetrics m;
			m.metrics = fresh;
			m.connectedAtMs = now;
			m.peakNetworkLatency = fresh.networkLatency;
			_metrics.emplace(guests[i].id, m);
			continue;
		}

		MyMetrics& m = it->second;
		const ParsecMetrics previous = m.metrics;

		if (fresh.slowRTs > previous.slowRTs)
			m.congested = 2;
		else if (fresh.fastRTs > previous.fastRTs)
			m.congested = 1;
		else
			m.congested = 0;

		GuestNetSample sample;
		sample.atMs = now;
		sample.latencyMs = fresh.networkLatency;
		sample.bitrateMbps = fresh.bitrate;
		sample.encodeMs = fresh.encodeLatency;
		sample.decodeMs = fresh.decodeLatency;
		sample.queuedFrames = fresh.queuedFrames;

		// Counters only go up during a connection; if any went down, treat
		// this poll as a new baseline rather than a huge bogus delta.
		if (fresh.packetsSent >= previous.packetsSent &&
			fresh.fastRTs >= previous.fastRTs &&
			fresh.slowRTs >= previous.slowRTs)
		{
			const uint32_t sent = fresh.packetsSent - previous.packetsSent;
			const uint32_t fast = fresh.fastRTs - previous.fastRTs;
			const uint32_t slow = fresh.slowRTs - previous.slowRTs;
			sample.sendingVideo = sent > 0;
			if (sent > 0) {
				sample.resentPercent = (std::min)(100.0f, 100.0f * static_cast<float>(fast + slow) / static_cast<float>(sent));
				sample.slowResentPercent = (std::min)(100.0f, 100.0f * static_cast<float>(slow) / static_cast<float>(sent));
			}
			if (slow > 0) {
				++m.resendSpikes;
			}
		}

		m.metrics = fresh;
		++m.averageNetworkLatencySize;
		m.averageNetworkLatency = m.averageNetworkLatency + (fresh.networkLatency - m.averageNetworkLatency) / m.averageNetworkLatencySize;
		m.peakNetworkLatency = (std::max)(m.peakNetworkLatency, fresh.networkLatency);

		deque<GuestNetSample>& history = _netHistory[guests[i].id];
		history.push_back(sample);
		while (!history.empty() && now - history.front().atMs > GUEST_NET_HISTORY_MS) {
			history.pop_front();
		}
	}
}

/// <summary>
/// Gets a list of all the guests that are playing.
/// </summary>
/// <returns></returns>
vector<Guest> GuestList::getPlayingGuests() {

	// Get all the guests not spectating
	vector<Guest> playingGuests;
	for (int i = 0; i < _guests.size(); i++) {
		if (!_guests[i].spectator) {
			playingGuests.push_back(_guests[i]);
		}
	}

	return playingGuests;
	
}

/// <summary>
/// Gets a vector of random guests
/// </summary>
/// <param name="count">Number of guests to get</param>
/// <param name="ignoreSpectators">Whether specators should not be included</param>
/// <returns>Vector of guests</returns>
vector<Guest> GuestList::getRandomGuests(int count, bool ignoreSpectators) {
	vector<Guest> randomGuests;
	vector<Guest> guests = _guests;
	
	// Shuffle the guests
	random_device rd;
	mt19937 g(rd());
	shuffle(guests.begin(), guests.end(), g);

	// Get the first count guests
	for (int i = 0; i < guests.size() && randomGuests.size() < count; i++) {
		
		if (ignoreSpectators && guests[i].spectator)
			continue;
		
		randomGuests.push_back(guests[i]);
	}
	
	return randomGuests;
}

/// <summary>
/// Gets a vector of guests after a certain guest (by their ID)
/// </summary>
vector<Guest> GuestList::getGuestsAfterGuest(uint32_t targetGuestID, int count, bool ignoreSpectators) {

	vector<Guest> selectedGuests;
	vector<Guest> guests = _guests;

	// Find the guest index by their ID
	int targetIndex = findIndex(targetGuestID);
	
	// If the guest was not found, return an empty vector
	if (targetIndex == -1)
		return selectedGuests;

	// Get the guests after the target guest
	for (int i = 1; i <= guests.size(); i++) {
		int currentIndex = (targetIndex + i) % guests.size();

		if (ignoreSpectators && guests[currentIndex].spectator)
			continue;

		// Make sure we don't add duplicates
		bool found = false;
		for (const auto& guest : selectedGuests) {
			if (guest.id == guests[currentIndex].id) {
				found = true;
				break;
			}
		}

		if (!found) {
			selectedGuests.push_back(guests[currentIndex]);
		}

		// If we have enough guests, break out of the loop
		if (selectedGuests.size() >= count)
			break;
	}
	
	return selectedGuests;
}

/// <summary>
/// Toggles a guest's spectator status
/// </summary>
/// <param name="id"></param>
void GuestList::toggleSpectator(uint32_t id) {
	auto it = find_if(_guests.begin(), _guests.end(), [id](Guest& guest) { return guest.id == id; });
	if (it != _guests.end()) {
		it->spectator = !it->spectator;
	}
}

bool GuestList::pop(uint32_t userID) {
	auto it = find_if(_guests.begin(), _guests.end(), [userID](Guest& guest) { return guest.userID == userID; });
	if (it != _guests.end()) {
		_guests.erase(it);
		_inputPermissions.erase(userID);
		return true;
	}
	return false;
}

bool GuestList::setInputPermissions(uint32_t userID, bool gamepad, bool keyboard, bool mouse) {
	ParsecPermissions perms{};
	perms.gamepad = gamepad;
	perms.keyboard = keyboard;
	perms.mouse = mouse;
	_inputPermissions[userID] = perms;

	auto it = std::find_if(_guests.begin(), _guests.end(), [userID](Guest& guest) { return guest.userID == userID; });
	if (it != _guests.end()) {
		it->allowGamepadInput = gamepad;
		it->allowKeyboardInput = keyboard;
		it->allowMouseInput = mouse;
		return true;
	}

	return false;
}
