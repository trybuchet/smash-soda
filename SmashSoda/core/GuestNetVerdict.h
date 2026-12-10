#pragma once

#include <string>
#include <vector>
#include <algorithm>
#include "GuestList.h"

/// What the guest list and connection panel say about one guest's link,
/// worked out from the last few metric polls (GuestList::getNetHistory).
struct GuestNetVerdict
{
	enum class Level { Measuring, Good, Warning, Bad };

	Level level{ Level::Measuring };
	std::string headline;
	std::string detail;

	// Averages over the recent window used for the verdict.
	float latencyMs{ 0 };
	float resentPercent{ 0 };
	float decodeMs{ 0 };
	float encodeMs{ 0 };
	uint32_t queuedFrames{ 0 };
	bool sendingVideo{ false };
};

namespace GuestNetThresholds
{
	constexpr float latencyWarnMs = 120.0f;
	constexpr float latencyBadMs = 200.0f;
	constexpr float resentWarnPercent = 1.5f;
	constexpr float resentBadPercent = 5.0f;
	constexpr float decodeWarnMs = 10.0f;
	constexpr float decodeBadMs = 20.0f;
	constexpr float encodeWarnMs = 12.0f;
	constexpr float encodeBadMs = 20.0f;
	constexpr uint32_t queuedWarn = 2;
	constexpr uint32_t queuedBad = 3;
	/// Polls (2 s apart) averaged for the verdict: the last ~10 seconds.
	constexpr size_t windowSamples = 5;
}

inline GuestNetVerdict guestNetVerdict(const std::vector<GuestNetSample>& history)
{
	using namespace GuestNetThresholds;
	GuestNetVerdict v;
	if (history.empty()) {
		v.headline = "Measuring...";
		v.detail = "Connection numbers appear a few seconds after a guest joins.";
		return v;
	}

	const size_t count = (std::min)(history.size(), windowSamples);
	for (size_t i = history.size() - count; i < history.size(); ++i) {
		const GuestNetSample& s = history[i];
		v.latencyMs += s.latencyMs;
		v.resentPercent += s.resentPercent;
		v.decodeMs += s.decodeMs;
		v.encodeMs += s.encodeMs;
		v.queuedFrames = (std::max)(v.queuedFrames, s.queuedFrames);
		v.sendingVideo = v.sendingVideo || s.sendingVideo;
	}
	v.latencyMs /= count;
	v.resentPercent /= count;
	v.decodeMs /= count;
	v.encodeMs /= count;

	auto set = [&v](GuestNetVerdict::Level level, const char* headline, const char* detail) {
		v.level = level;
		v.headline = headline;
		v.detail = detail;
	};

	if (v.resentPercent >= resentBadPercent) {
		set(GuestNetVerdict::Level::Bad, "Heavy packet loss",
			"Lots of video is being resent, so they'll see stutter or blocky video. Usually Wi-Fi or a busy connection on their side.");
	} else if (v.latencyMs >= latencyBadMs) {
		set(GuestNetVerdict::Level::Bad, "Very high latency",
			"Their inputs will feel delayed. Usually distance to you or a slow connection.");
	} else if (v.decodeMs >= decodeBadMs || v.queuedFrames >= queuedBad) {
		set(GuestNetVerdict::Level::Bad, "Their device can't keep up",
			"Frames are decoding slowly or piling up on their side. A lower resolution or bitrate may help.");
	} else if (v.encodeMs >= encodeBadMs) {
		set(GuestNetVerdict::Level::Bad, "Your encoder is struggling",
			"Encoding is slow on this PC, which affects every guest. Try a lower resolution, FPS or bitrate.");
	} else if (v.resentPercent >= resentWarnPercent) {
		set(GuestNetVerdict::Level::Warning, "Some packet loss",
			"Some video is being resent. They may see the odd stutter.");
	} else if (v.latencyMs >= latencyWarnMs) {
		set(GuestNetVerdict::Level::Warning, "High latency",
			"Playable, but fast games will feel a little behind.");
	} else if (v.decodeMs >= decodeWarnMs || v.queuedFrames >= queuedWarn) {
		set(GuestNetVerdict::Level::Warning, "Slow decoding",
			"Their device is taking a while to decode frames.");
	} else if (v.encodeMs >= encodeWarnMs) {
		set(GuestNetVerdict::Level::Warning, "Slow encoding",
			"Encoding on this PC is slower than ideal.");
	} else if (!v.sendingVideo) {
		set(GuestNetVerdict::Level::Warning, "No video being sent",
			"No video packets went to this guest recently.");
	} else {
		set(GuestNetVerdict::Level::Good, "Good connection", "Nothing to worry about.");
	}
	return v;
}
