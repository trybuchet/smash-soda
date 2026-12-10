#pragma once

#include <string>
#include <vector>
#include "../imgui/imgui.h"
#include "../Hosting.h"
#include "../core/GuestList.h"
#include "../core/GuestNetVerdict.h"
#include "Widget.h"
#include "../services/ThemeController.h"
#include "../models/Theme.h"

/// Floating window with one guest's connection in detail: a verdict, the
/// current numbers and the last five minutes as graphs. Opened from the
/// guest list (double-click a guest, or "Connection details" on right-click).
class GuestConnectionWidget : public Widget
{
public:
	GuestConnectionWidget(Hosting& hosting);

	/// Shows the window for this guest (follows them by user ID if they reconnect).
	static void open(const Guest& guest);

	/// Colour for a verdict level.
	static ImVec4 levelColour(GuestNetVerdict::Level level);

	/// Small latency line for the guest list rows: the last `seconds` of history.
	static void sparkline(const std::vector<GuestNetSample>& history, const ImVec2& size, float seconds);

	void render();

private:
	void renderTiles(const std::vector<GuestNetSample>& history, const GuestNetVerdict& verdict, const MyMetrics& metrics);
	void renderChart(const char* label, const std::vector<GuestNetSample>& history,
		float (*pick)(const GuestNetSample&), const char* format, float warn, float bad, float floorMax);

	Hosting& _hosting;
	std::string _title;

	static bool s_visible;
	static uint32_t s_userID;
	static std::string s_name;
};
