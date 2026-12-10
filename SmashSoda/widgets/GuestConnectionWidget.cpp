#include "GuestConnectionWidget.h"
#include <cstdio>
#include <cmath>

bool GuestConnectionWidget::s_visible = false;
uint32_t GuestConnectionWidget::s_userID = 0;
std::string GuestConnectionWidget::s_name;

// Unity builds merge .cpp files, so these helpers get names of their own.
static float guestConnectionScale()
{
	const float scale = ThemeController::getInstance().getUiScale();
	return scale > 0.0f ? scale : 1.0f;
}

static GuestNetVerdict::Level guestConnectionLevel(float value, float warn, float bad)
{
	if (bad > 0.0f && value >= bad) return GuestNetVerdict::Level::Bad;
	if (warn > 0.0f && value >= warn) return GuestNetVerdict::Level::Warning;
	return GuestNetVerdict::Level::Good;
}

static std::string guestConnectionDuration(int64_t ms)
{
	const int64_t total = (std::max<int64_t>)(0, ms / 1000);
	char buffer[32];
	if (total >= 3600) {
		snprintf(buffer, sizeof(buffer), "%lld:%02lld:%02lld", total / 3600, (total / 60) % 60, total % 60);
	} else {
		snprintf(buffer, sizeof(buffer), "%lld:%02lld", total / 60, total % 60);
	}
	return buffer;
}

GuestConnectionWidget::GuestConnectionWidget(Hosting& hosting)
	: _hosting(hosting)
{
}

void GuestConnectionWidget::open(const Guest& guest)
{
	s_userID = guest.userID;
	s_name = guest.name;
	s_visible = true;
	ImGui::SetWindowFocus("###GuestConnection");
}

ImVec4 GuestConnectionWidget::levelColour(GuestNetVerdict::Level level)
{
	Theme* theme = ThemeController::getInstance().getActiveTheme();
	switch (level) {
	case GuestNetVerdict::Level::Good: return theme->positive;
	case GuestNetVerdict::Level::Warning: return theme->warning;
	case GuestNetVerdict::Level::Bad: return theme->negative;
	default: return theme->textMuted;
	}
}

void GuestConnectionWidget::sparkline(const std::vector<GuestNetSample>& history, const ImVec2& size, float seconds)
{
	ImDrawList* drawList = ImGui::GetWindowDrawList();
	const ImVec2 p0 = ImGui::GetCursorScreenPos();
	const ImVec2 p1(p0.x + size.x, p0.y + size.y);
	ImGui::Dummy(size);

	const int64_t now = GuestList::netNowMs();
	const float windowMs = seconds * 1000.0f;
	float top = GuestNetThresholds::latencyWarnMs;
	for (const GuestNetSample& s : history) {
		if (now - s.atMs <= windowMs) top = (std::max)(top, s.latencyMs);
	}
	top *= 1.1f;

	std::vector<ImVec2> points;
	for (const GuestNetSample& s : history) {
		const float t = 1.0f - static_cast<float>(now - s.atMs) / windowMs;
		if (t < 0.0f) continue;
		const float y = p1.y - 1.0f - ((std::min)(s.latencyMs, top) / top) * (size.y - 2.0f);
		points.push_back(ImVec2(p0.x + t * size.x, y));
	}
	drawList->AddRectFilled(p0, p1, ImGui::ColorConvertFloat4ToU32(ImVec4(0, 0, 0, 0.12f)), 3.0f);
	if (points.size() >= 2) {
		const GuestNetVerdict::Level level = guestConnectionLevel(history.back().latencyMs,
			GuestNetThresholds::latencyWarnMs, GuestNetThresholds::latencyBadMs);
		drawList->AddPolyline(points.data(), static_cast<int>(points.size()),
			ImGui::ColorConvertFloat4ToU32(levelColour(level)), ImDrawFlags_None, 1.5f * guestConnectionScale());
	}
}

void GuestConnectionWidget::render()
{
	if (!s_visible) {
		return;
	}

	Theme* theme = ThemeController::getInstance().getActiveTheme();
	const float scale = guestConnectionScale();

	// Follow the guest by user ID, so a reconnect (new Parsec guest ID) keeps the window useful.
	Guest guest;
	bool found = false;
	for (const Guest& g : _hosting.getGuests()) {
		if (g.userID == s_userID) {
			guest = g;
			found = true;
			break;
		}
	}

	_title = s_name + " - Connection###GuestConnection";
	ImGui::SetNextWindowSize(ImVec2(440.0f * scale, 700.0f * scale), ImGuiCond_FirstUseEver);
	startWidget(_title.c_str(), s_visible, 1190, 10, 640, 1100, 360, 420);
	startBody();

	const float wrapWidth = ImGui::GetContentRegionAvail().x - 20.0f * scale;

	ImGui::PushStyleColor(ImGuiCol_Text, theme->panelText);
	ImGui::Text("%s", s_name.c_str());
	ImGui::PopStyleColor();
	ImGui::SameLine();
	ImGui::PushStyleColor(ImGuiCol_Text, theme->formHelpText);
	ImGui::Text("#%u", s_userID);
	ImGui::PopStyleColor();

	if (!found) {
		ImGui::Dummy(ImVec2(0, 8.0f * scale));
		ImGui::PushStyleColor(ImGuiCol_Text, theme->textMuted);
		ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + wrapWidth);
		ImGui::TextWrapped("%s", "Not in the room right now. This window picks them up again if they rejoin.");
		ImGui::PopTextWrapPos();
		ImGui::PopStyleColor();
		endBody();
		endWidget();
		return;
	}

	const std::vector<GuestNetSample> history = GuestList::instance.getNetHistory(guest.id);
	const MyMetrics metrics = GuestList::instance.getMetrics(guest.id);
	const GuestNetVerdict verdict = guestNetVerdict(history);

	// Verdict
	ImGui::Dummy(ImVec2(0, 6.0f * scale));
	ImGui::PushStyleColor(ImGuiCol_Text, levelColour(verdict.level));
	ImGui::Text("%s", verdict.headline.c_str());
	ImGui::PopStyleColor();
	ImGui::PushFont(AppFonts::input);
	ImGui::PushStyleColor(ImGuiCol_Text, theme->textMuted);
	ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + wrapWidth);
	ImGui::TextWrapped("%s", verdict.detail.c_str());
	ImGui::PopTextWrapPos();
	ImGui::PopStyleColor();
	ImGui::PopFont();

	ImGui::Dummy(ImVec2(0, 10.0f * scale));
	renderTiles(history, verdict, metrics);

	ImGui::Dummy(ImVec2(0, 12.0f * scale));
	renderChart("Latency", history, [](const GuestNetSample& s) { return s.latencyMs; }, "%.0f ms",
		GuestNetThresholds::latencyWarnMs, GuestNetThresholds::latencyBadMs, GuestNetThresholds::latencyWarnMs);
	ImGui::Dummy(ImVec2(0, 8.0f * scale));
	renderChart("Video resent", history, [](const GuestNetSample& s) { return s.resentPercent; }, "%.1f%%",
		GuestNetThresholds::resentWarnPercent, GuestNetThresholds::resentBadPercent, GuestNetThresholds::resentBadPercent);
	ImGui::Dummy(ImVec2(0, 8.0f * scale));
	renderChart("Bitrate", history, [](const GuestNetSample& s) { return s.bitrateMbps; }, "%.1f Mbps", 0.0f, 0.0f, 5.0f);

	ImGui::Dummy(ImVec2(0, 10.0f * scale));
	ImGui::PushFont(AppFonts::input);
	ImGui::PushStyleColor(ImGuiCol_Text, theme->formHelpText);
	ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + wrapWidth);
	ImGui::TextWrapped("%s",
		"Last 5 minutes, updated every 2 seconds. \"Video resent\" is the share of video packets Parsec had to send again: "
		"a sign of packet loss between you and this guest. Lines mark the warning and problem levels.");
	ImGui::PopTextWrapPos();
	ImGui::PopStyleColor();
	ImGui::PopFont();
	ImGui::Dummy(ImVec2(0, 16.0f * scale));

	endBody();
	endWidget();
}

void GuestConnectionWidget::renderTiles(const std::vector<GuestNetSample>& history, const GuestNetVerdict& verdict, const MyMetrics& metrics)
{
	using namespace GuestNetThresholds;
	Theme* theme = ThemeController::getInstance().getActiveTheme();
	const float scale = guestConnectionScale();
	const float width = ImGui::GetContentRegionAvail().x - 20.0f * scale;
	const int columns = width < 330.0f * scale ? 2 : 3;
	const bool measuring = history.empty();
	const GuestNetSample latest = measuring ? GuestNetSample{} : history.back();

	struct TileData {
		const char* label;
		std::string value;
		std::string sub;
		GuestNetVerdict::Level level;
	};
	char value[48];
	char sub[64];
	std::vector<TileData> tiles;

	snprintf(value, sizeof(value), "%.0f ms", latest.latencyMs);
	snprintf(sub, sizeof(sub), "avg %.0f / peak %.0f", metrics.averageNetworkLatency, metrics.peakNetworkLatency);
	tiles.push_back({ "Latency", value, sub, guestConnectionLevel(verdict.latencyMs, latencyWarnMs, latencyBadMs) });

	snprintf(value, sizeof(value), "%.1f%%", verdict.resentPercent);
	snprintf(sub, sizeof(sub), "%u loss spikes", metrics.resendSpikes);
	tiles.push_back({ "Video resent", value, sub, guestConnectionLevel(verdict.resentPercent, resentWarnPercent, resentBadPercent) });

	snprintf(value, sizeof(value), "%.1f Mbps", latest.bitrateMbps);
	tiles.push_back({ "Bitrate", value, latest.sendingVideo ? "" : "no video", GuestNetVerdict::Level::Good });

	snprintf(value, sizeof(value), "%.1f ms", verdict.decodeMs);
	snprintf(sub, sizeof(sub), "%u frames queued", latest.queuedFrames);
	tiles.push_back({ "Their decode", value, sub,
		(std::max)(guestConnectionLevel(verdict.decodeMs, decodeWarnMs, decodeBadMs),
			guestConnectionLevel(static_cast<float>(verdict.queuedFrames), static_cast<float>(queuedWarn), static_cast<float>(queuedBad))) });

	snprintf(value, sizeof(value), "%.1f ms", verdict.encodeMs);
	tiles.push_back({ "Your encode", value, "this PC", guestConnectionLevel(verdict.encodeMs, encodeWarnMs, encodeBadMs) });

	tiles.push_back({ "Connected", metrics.connectedAtMs > 0 ? guestConnectionDuration(GuestList::netNowMs() - metrics.connectedAtMs) : "-",
		"", GuestNetVerdict::Level::Good });

	if (!ImGui::BeginTable("##guestConnectionTiles", columns, ImGuiTableFlags_SizingStretchSame, ImVec2(width, 0))) {
		return;
	}
	for (const TileData& tile : tiles) {
		ImGui::TableNextColumn();
		ImGui::PushFont(AppFonts::input);
		ImGui::PushStyleColor(ImGuiCol_Text, theme->textMuted);
		ImGui::Text("%s", tile.label);
		ImGui::PopStyleColor();
		ImGui::PopFont();

		ImGui::PushStyleColor(ImGuiCol_Text, measuring ? theme->textMuted : levelColour(tile.level));
		ImGui::Text("%s", measuring ? "-" : tile.value.c_str());
		ImGui::PopStyleColor();

		ImGui::PushFont(AppFonts::input);
		ImGui::PushStyleColor(ImGuiCol_Text, theme->formHelpText);
		ImGui::Text("%s", measuring ? " " : (tile.sub.empty() ? " " : tile.sub.c_str()));
		ImGui::PopStyleColor();
		ImGui::PopFont();
		ImGui::Dummy(ImVec2(0, 4.0f * scale));
	}
	ImGui::EndTable();
}

void GuestConnectionWidget::renderChart(const char* label, const std::vector<GuestNetSample>& history,
	float (*pick)(const GuestNetSample&), const char* format, float warn, float bad, float floorMax)
{
	Theme* theme = ThemeController::getInstance().getActiveTheme();
	const float scale = guestConnectionScale();
	const float width = ImGui::GetContentRegionAvail().x - 20.0f * scale;
	const float height = 80.0f * scale;
	const float pad = 4.0f * scale;
	const int64_t now = GuestList::netNowMs();
	const float windowMs = static_cast<float>(GUEST_NET_HISTORY_MS);

	float peak = 0.0f;
	for (const GuestNetSample& s : history) peak = (std::max)(peak, pick(s));
	const float top = (std::max)(peak, floorMax) * 1.15f;
	const float current = history.empty() ? 0.0f : pick(history.back());

	char currentText[48];
	char peakText[64];
	snprintf(currentText, sizeof(currentText), format, current);
	char peakValue[48];
	snprintf(peakValue, sizeof(peakValue), format, peak);
	snprintf(peakText, sizeof(peakText), "peak %s", peakValue);

	ImGui::PushFont(AppFonts::input);
	const float lineStartX = ImGui::GetCursorPosX();
	ImGui::PushStyleColor(ImGuiCol_Text, theme->textMuted);
	ImGui::Text("%s", label);
	ImGui::PopStyleColor();
	ImGui::SameLine();
	ImGui::PushStyleColor(ImGuiCol_Text, history.empty() ? theme->textMuted : levelColour(guestConnectionLevel(current, warn, bad)));
	ImGui::Text("%s", history.empty() ? "-" : currentText);
	ImGui::PopStyleColor();
	if (!history.empty()) {
		const float peakWidth = ImGui::CalcTextSize(peakText).x;
		ImGui::SameLine(lineStartX + width - peakWidth);
		ImGui::PushStyleColor(ImGuiCol_Text, theme->formHelpText);
		ImGui::Text("%s", peakText);
		ImGui::PopStyleColor();
	}
	ImGui::PopFont();

	ImDrawList* drawList = ImGui::GetWindowDrawList();
	const ImVec2 p0 = ImGui::GetCursorScreenPos();
	const ImVec2 p1(p0.x + width, p0.y + height);
	ImGui::InvisibleButton(label, ImVec2(width, height));
	const bool hovered = ImGui::IsItemHovered();

	auto yOf = [&](float v) { return p1.y - pad - ((std::min)(v, top) / top) * (height - pad * 2.0f); };
	auto xOf = [&](int64_t at) { return p0.x + (1.0f - static_cast<float>(now - at) / windowMs) * width; };

	drawList->AddRectFilled(p0, p1, ImGui::ColorConvertFloat4ToU32(ImVec4(0, 0, 0, 0.12f)), 6.0f * scale);
	auto threshold = [&](float value, ImVec4 colour) {
		if (value <= 0.0f || value >= top) return;
		colour.w = 0.45f;
		drawList->AddLine(ImVec2(p0.x, yOf(value)), ImVec2(p1.x, yOf(value)), ImGui::ColorConvertFloat4ToU32(colour), 1.0f * scale);
	};
	threshold(warn, theme->warning);
	threshold(bad, theme->negative);

	std::vector<ImVec2> points;
	points.reserve(history.size());
	for (const GuestNetSample& s : history) {
		if (now - s.atMs > GUEST_NET_HISTORY_MS) continue;
		points.push_back(ImVec2(xOf(s.atMs), yOf(pick(s))));
	}
	const ImU32 lineColour = ImGui::ColorConvertFloat4ToU32(theme->buttonPrimary);
	if (points.size() >= 2) {
		drawList->AddPolyline(points.data(), static_cast<int>(points.size()), lineColour, ImDrawFlags_None, 2.0f * scale);
	} else if (points.size() == 1) {
		drawList->AddCircleFilled(points[0], 2.5f * scale, lineColour);
	}
	// Mark problem points so short spikes stand out.
	if (bad > 0.0f) {
		const ImU32 badColour = ImGui::ColorConvertFloat4ToU32(theme->negative);
		for (size_t i = 0, p = 0; i < history.size(); ++i) {
			if (now - history[i].atMs > GUEST_NET_HISTORY_MS) continue;
			if (pick(history[i]) >= bad) drawList->AddCircleFilled(points[p], 2.5f * scale, badColour);
			++p;
		}
	}

	if (hovered && !history.empty()) {
		const float mouseX = ImGui::GetIO().MousePos.x;
		size_t best = 0;
		float bestDistance = 1e9f;
		for (size_t i = 0; i < history.size(); ++i) {
			const float d = std::fabs(xOf(history[i].atMs) - mouseX);
			if (d < bestDistance) { bestDistance = d; best = i; }
		}
		const GuestNetSample& s = history[best];
		const float x = xOf(s.atMs);
		drawList->AddLine(ImVec2(x, p0.y), ImVec2(x, p1.y), ImGui::ColorConvertFloat4ToU32(ImVec4(1, 1, 1, 0.25f)), 1.0f);
		char tip[48];
		snprintf(tip, sizeof(tip), format, pick(s));
		ImGui::BeginTooltip();
		ImGui::Text("%s", tip);
		ImGui::Text("%llds ago", static_cast<long long>((now - s.atMs) / 1000));
		ImGui::EndTooltip();
	}
}
