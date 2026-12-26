// LUMETRI_CURVES: curve data shared by the 3D engine and the Environment Editor.
#pragma once

#include <CrySerialization/IArchive.h>
#include <CrySerialization/STL.h>
#include <algorithm>
#include <cmath>
#include <vector>

enum
{
	eLumetriCurve_Master, eLumetriCurve_Red, eLumetriCurve_Green, eLumetriCurve_Blue,
	eLumetriCurve_HueVsHue, eLumetriCurve_HueVsSat, eLumetriCurve_HueVsLuma, eLumetriCurve_LumaVsSat,
	eLumetriCurve_Count
};

struct SLumetriPoint
{
	int   id = 0; // stays the same while the point is moved
	float x = 0.0f;
	float y = 0.0f;

	void Serialize(Serialization::IArchive& ar)
	{
		ar(id, "id");
		ar(x, "x");
		ar(y, "y");
	}
};

struct SLumetriCurveKey
{
	float                      hour = 12.0f;
	std::vector<SLumetriPoint> points[eLumetriCurve_Count]; // sorted by x

	void Serialize(Serialization::IArchive& ar)
	{
		static const char* const names[eLumetriCurve_Count] = { "Master", "Red", "Green", "Blue", "HueVsHue", "HueVsSat", "HueVsLuma", "LumaVsSat" };
		ar(hour, "hour");
		for (int i = 0; i < eLumetriCurve_Count; ++i)
			ar(points[i], names[i]);
	}

	// Value of a curve at x (0..1), monotone cubic interpolation.
	float Evaluate(int channel, float x) const
	{
		const bool tone = channel <= eLumetriCurve_Blue;
		const bool periodic = channel >= eLumetriCurve_HueVsHue && channel <= eLumetriCurve_HueVsLuma;
		std::vector<SLumetriPoint> p = points[channel];

		if (p.empty())
			return tone ? x : 0.5f;

		auto make = [](float px, float py) { SLumetriPoint q; q.x = px; q.y = py; return q; };
		if (periodic)
		{
			const std::vector<SLumetriPoint> src = p;
			p.clear();
			for (int turn = -1; turn <= 1; ++turn)
				for (const SLumetriPoint& q : src)
					p.push_back(make(q.x + turn, q.y));
		}
		else
		{
			if (p.front().x > 0.001f) p.insert(p.begin(), make(0.0f, tone ? 0.0f : p.front().y));
			if (p.back().x < 0.999f)  p.push_back(make(1.0f, tone ? 1.0f : p.back().y));
		}

		if (x <= p.front().x) return p.front().y;
		if (x >= p.back().x)  return p.back().y;

		size_t i = 0;
		while (i + 2 < p.size() && x > p[i + 1].x) ++i;

		auto slope = [&p](size_t k) { return (p[k + 1].y - p[k].y) / std::max(p[k + 1].x - p[k].x, 0.0001f); };
		auto tangent = [&](size_t k) -> float
		{
			if (k == 0) return slope(0);
			if (k + 1 == p.size()) return slope(k - 1);
			const float a = slope(k - 1), b = slope(k);
			return a * b <= 0.0f ? 0.0f : 2.0f * a * b / (a + b);
		};

		const float h = std::max(p[i + 1].x - p[i].x, 0.0001f);
		const float t = (x - p[i].x) / h, t2 = t * t, t3 = t2 * t;
		const float y = (2 * t3 - 3 * t2 + 1) * p[i].y + (t3 - 2 * t2 + t) * h * tangent(i)
		                + (-2 * t3 + 3 * t2) * p[i + 1].y + (t3 - t2) * h * tangent(i + 1);
		return std::min(std::max(y, 0.0f), 1.0f);
	}
};

struct SLumetriCurves
{
	std::vector<SLumetriCurveKey> keys;
	int                           nextId = 1;

	void Serialize(Serialization::IArchive& ar)
	{
		ar(nextId, "NextPointId");
		ar(keys, "Keys");
	}

	// Bakes the curves for an hour into a 256x8 RGBA8 image (one row per curve), wrapping over midnight.
	bool Bake(float hour, std::vector<unsigned char>& out) const
	{
		const SLumetriCurveKey* pPrev = nullptr;
		const SLumetriCurveKey* pNext = nullptr;
		float toPrev = 25.0f, toNext = 25.0f;
		for (const SLumetriCurveKey& key : keys)
		{
			const float back = std::fmod(hour - key.hour + 48.0f, 24.0f);
			const float ahead = std::fmod(key.hour - hour + 48.0f, 24.0f);
			if (back < toPrev) { toPrev = back; pPrev = &key; }
			if (ahead < toNext) { toNext = ahead; pNext = &key; }
		}
		if (!pPrev || !pNext)
			return false;

		const float blend = toPrev + toNext > 0.001f ? toPrev / (toPrev + toNext) : 0.0f;
		out.assign(256 * eLumetriCurve_Count * 4, 255);
		for (int ch = 0; ch < eLumetriCurve_Count; ++ch)
			for (int i = 0; i < 256; ++i)
			{
				const float x = i / 255.0f;
				const float a = pPrev->Evaluate(ch, x);
				const float v = a + (pNext->Evaluate(ch, x) - a) * blend;
				unsigned char* dst = &out[4 * (ch * 256 + i)];
				dst[0] = dst[1] = dst[2] = static_cast<unsigned char>(v * 255.0f + 0.5f);
			}
		return true;
	}
};
