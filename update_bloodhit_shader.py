#!/usr/bin/env python3
# -*- coding: utf-8 -*-
r"""
update_bloodhit_shader.py - replaces the BloodHit shader in PostEffectsGame.cfx with version 10
(red blood drops on the sides, wave distortion, black and white, contrast, eye darkening).
Only the BloodHit block is replaced, the rest of the file is not touched.
A copy of the file is kept as PostEffectsGame.cfx.bloodhit.bak (made once).

  python update_bloodhit_shader.py [--cfx <path>] [--apply]
Without --apply it only checks that the old block is found.
"""
import argparse, os, re, shutil, sys

SHADER_BLOCK = r"""////////////////////////////////////////////////////////////////////////////////////////////////////
/// Blood Hit technique (blood drops on the sides of the lens, wave distortion, black and white,
/// contrast, eye darkening). The drops are the drop engine of LensRain, painted red. ///////////////
/// shader version 10: blur on the sides of the screen (follows the blood level) ////////////////////

float4 vBloodHit0;      // x: blood level, y: black and white level, z: contrast, w: image distortion
float4 vBloodHit1;      // x: eye darkening, y: fade (0..1), z: seconds since the hit started, w: seed
float4 vBloodCounts;    // x: number of drops

// drops (see CBloodHitPass): xy position, z radius, w visibility / z seed
float4 vBloodDropsA[64];
float4 vBloodDropsB[64];

Texture2D bhScreenTex : register(t0);

SamplerState bhPointClampSampler  : register(s0);
SamplerState bhLinearClampSampler : register(s1);

struct vtxOutBloodHit
{
	float4 HPosition  : SV_POSITION;
	float2 baseTC     : TEXCOORDN;
	float2 time       : TEXCOORDN;
};

vtxOutBloodHit BloodHitVS(uint VertexID : SV_VertexID)
{
	vtxOutBloodHit vout = (vtxOutBloodHit)0;
	vout.HPosition = GetHPos_FromTriVertexID(VertexID);
	vout.baseTC.xy = GetBaseTC_FromTriVertexID(VertexID);
	vout.time.x = g_VS_AnimGenParams.z; // seconds
	return vout;
}

// Mirrored coordinates: the picture is never read outside of the screen,
// clamping would stretch the border pixels into straight lines
float2 BloodHitMirror(float2 uv)
{
	return 1.0 - abs(1.0 - frac(uv * 0.5) * 2.0);
}

float3 BloodHitScene(float2 uv)
{
	return bhScreenTex.SampleLevel(bhLinearClampSampler, BloodHitMirror(uv), 0.0f).rgb;
}

// Slow wave that bends the whole picture
float2 BloodHitWave(float2 uv, float time, float amount)
{
	float edge = 0.45 + 0.55 * saturate(length(uv - 0.5) * 1.6);
	float pulse = 0.65 + 0.35 * sin(time * 1.7);

	float2 w;
	w.x = sin(uv.y * 11.0 + time * 2.3 + sin(uv.x * 4.0 - time * 0.9) * 1.6);
	w.y = sin(uv.x * 9.0 - time * 1.9 + sin(uv.y * 5.0 + time * 1.1) * 1.4);
	return w * float2(1.0, 0.75) * (0.014 * amount * edge * pulse);
}

// Weights of a spectrum from red (s = 0) to blue (s = 1)
float3 BloodHitSpectrum(float s)
{
	return float3(saturate(1.0 - s * 1.8), saturate(1.0 - abs(s - 0.5) * 2.4), saturate(1.0 - (1.0 - s) * 1.8));
}

float3 BloodHitGrade(float3 col, float bw, float contrast)
{
	float lum = dot(col, float3(0.299, 0.587, 0.114));
	col = lerp(col, lum.xxx, bw);
	col = (col - 0.5) * contrast + 0.5;
	return saturate(col);
}

float3 BloodHitHash3(float2 p)
{
	float3 p3 = frac(float3(p.xyx) * float3(0.1031, 0.1030, 0.0973));
	p3 += dot(p3, p3.yxz + 33.33);
	return frac((p3.xxy + p3.yzz) * p3.zyx);
}

// Irregular drop outline (same as in LensRain): rotation, stretching, sharp corners.
// d is in drop radius units, the result has length 1 on the outline of the drop
float2 BloodHitShape(float2 d, float3 h1, float3 h2, float dist)
{
	float a0 = h1.x * 6.2832;
	float2 c = float2(cos(a0), sin(a0));
	float2 dd = float2(dot(d, c), dot(d, float2(-c.y, c.x)));

	float stretch = min(1.0 + dist * 0.8 * h2.y * h2.y, 2.0);
	dd.x /= stretch;
	dd.y *= sqrt(stretch);

	float sharp = saturate(dist * (h1.y - 0.4) * 1.3);
	float p = lerp(2.0, 1.2, sharp);
	float m = pow(pow(abs(dd.x), p) + pow(abs(dd.y), p), 1.0 / p);

	float ang = atan2(dd.y, dd.x);
	float wobble = 1.0 + (0.05 + 0.1 * dist * h2.z) * sin(ang * 3.0 + h2.z * 6.28)
	                   + (0.03 + 0.07 * dist * h1.z) * sin(ang * 5.0 + h1.x * 6.28);

	return dd * (m * wobble / max(length(dd), 0.00001));
}

// Defocus blur with chromatic aberration (same as in LensRain)
float3 BloodHitBlur(float2 uv, float2 split, float radiusUV, float aspect, float noise, int SAMPLES)
{
	float3 sum = 0;
	float weight = 0;

	[loop]
	for (int i = 0; i < SAMPLES; ++i)
	{
		float a = float(i) * 2.39996323 + (noise - 0.5) * 0.5;
		float r = sqrt((float(i) + 0.5) / float(SAMPLES)) * radiusUV;
		float2 tap = uv + float2(cos(a) / aspect, sin(a)) * r;

		float3 c;
		c.r = bhScreenTex.SampleLevel(bhLinearClampSampler, BloodHitMirror(tap + split), 0.0f).r;
		c.g = bhScreenTex.SampleLevel(bhLinearClampSampler, BloodHitMirror(tap), 0.0f).g;
		c.b = bhScreenTex.SampleLevel(bhLinearClampSampler, BloodHitMirror(tap - split), 0.0f).b;

		float lum = dot(c, float3(0.299, 0.587, 0.114));
		float w = 1.0 + lum * lum * 0.8;
		sum += c * w;
		weight += w;
	}
	return sum / weight;
}

// Estimate of the main light on the screen: where the picture is brightest (sun, lamps, bright sky).
// xy: position of the light on the screen, z: how strong the light is (0 = dark scene).
// Every sample is an average of 4 wide spread taps, and the result is pulled to a default light from
// above, so rain, particles and small bright spots do not make the highlight jump.
float3 BloodHitLight()
{
	float2 sumPos = 0;
	float sumW = 0;

	[unroll]
	for (int iy = 0; iy < 4; ++iy)
	{
		[unroll]
		for (int ix = 0; ix < 6; ++ix)
		{
			float2 q = float2((float(ix) + 0.5) / 6.0, (float(iy) + 0.5) / 4.0);
			float lum = 0;
			[unroll]
			for (int k = 0; k < 4; ++k)
			{
				float2 o = float2(float(k & 1) * 2.0 - 1.0, float(k >> 1) * 2.0 - 1.0) * 0.045;
				lum += dot(BloodHitScene(q + o), float3(0.299, 0.587, 0.114));
			}
			float w = saturate(lum * 0.25 - 0.2);
			sumPos += q * w;
			sumW += w;
		}
	}

	float2 defaultPos = float2(0.3, -0.25);                                  // light from above on the left
	float2 pos = (sumW > 0.0001) ? sumPos / sumW : defaultPos;
	pos = lerp(defaultPos, pos, saturate(sumW * 0.12));
	return float3(pos, saturate(sumW * 0.08));
}

// All drops are added to one soft field: where drops overlap, the field adds up and the drops
// melt into one bigger drop (same as in LensRain)
struct SBloodField
{
	float  field;
	float2 pull;      // points to the middle of the drops
	float  radius;    // sum of radius * weight
	float  strength;  // sum of strength * weight
	float  halo;      // wide soft field around the drops: the picture there is out of focus
};

void BloodHitDrops(float2 p, inout SBloodField f)
{
	int count = (int)vBloodCounts.x;

	[loop]
	for (int i = 0; i < count; ++i)
	{
		float4 a = vBloodDropsA[i];
		float2 delta = p - a.xy;
		float r = a.z;
		float dd2 = dot(delta, delta);

		if (a.w > 0.0 && dd2 < r * r * 4.84)
		{
			float hk = saturate(1.0 - dd2 / (r * r * 4.84));
			f.halo += hk * hk * a.w;

			if (dd2 < r * r * 3.9)
			{
				float4 b = vBloodDropsB[i];
				float3 h1 = BloodHitHash3(float2(b.z, 1.7));
				float3 h2 = BloodHitHash3(float2(b.z, 4.3));

				float2 d = BloodHitShape(delta / r, h1, h2, 0.25);
				float s2 = dot(d, d) / (1.6 * 1.6);

				if (s2 < 1.0)
				{
					float w = 1.0 - s2;
					float k = w * w * w * a.w;
					f.field += k;
					f.pull -= delta * (w * w * a.w);
					f.radius += k * r;
					f.strength += k * lerp(0.6, 1.0, h1.x);
				}
			}
		}
	}
}

pixout BloodHitPS(vtxOutBloodHit vin)
{
	pixout res;

	float2 uv = vin.baseTC.xy;
	float time = vin.time.x;

	float fade = saturate(vBloodHit1.y);
	float bwK = saturate(vBloodHit0.y) * fade;
	float contrastK = lerp(1.0, vBloodHit0.z, fade);
	float waveK = vBloodHit0.w * fade;
	float darkK = saturate(vBloodHit1.x) * fade;

	float width, height;
	bhScreenTex.GetDimensions(width, height);
	float aspect = width / height;

	float2 p = uv * float2(aspect, 1.0);
	float noise = frac(52.9829189 * frac(dot(vin.HPosition.xy, float2(0.06711056, 0.00583715)))); // interleaved gradient noise

	// wave distortion of the picture (the drops stay fixed on the lens), black and white, contrast
	float2 uvw = uv + BloodHitWave(uv, time, waveK);
	float3 base = BloodHitGrade(BloodHitScene(uvw), bwK, contrastK);
	float3 col = base;

	SBloodField f = (SBloodField)0;
	[branch]
	if (fade > 0.001)
	{
		BloodHitDrops(p, f);
	}

	// blur on the sides of the screen (a little in the top and bottom corners), the middle stays sharp;
	// the strength follows the blood level, so it fades together with the blood
	float2 sideA = abs(uv - 0.5) * 2.0;
	float sideK = saturate(smoothstep(0.35, 1.0, sideA.x) + 0.35 * smoothstep(0.65, 1.0, sideA.y));
	sideK *= saturate(vBloodHit0.x * 1.6) * fade;
	[branch]
	if (sideK > 0.01)
	{
		float3 sideSoft = BloodHitGrade(BloodHitBlur(uvw, 0, 0.014 * sideK, aspect, noise, 20), bwK, contrastK);
		base = lerp(base, sideSoft, saturate(sideK * 1.2));
		col = base;
	}

	// the picture around the drops is out of focus (like the background blur of LensRain)
	float haloK = saturate(f.halo) * fade;
	[branch]
	if (haloK > 0.01)
	{
		float3 soft = BloodHitGrade(BloodHitBlur(uvw, 0, 0.004 * haloK, aspect, noise, 16), bwK, contrastK);
		base = lerp(base, soft, saturate(haloK * 1.2));
		col = base;
	}

	// soft feathered edge of the drops
	float mask = smoothstep(0.04, 0.6, f.field); // wide soft edge: the drops are out of focus
	mask *= saturate(f.strength / max(f.field, 0.0001)) * fade;

	[branch]
	if (mask > 0.003)
	{
		float R = f.radius / max(f.field, 0.0001);

		// points away from the middle of the drops and becomes zero between two drops
		float2 outward = -f.pull / (0.25 * R + length(f.pull));

		// refraction: every drop is a small lens, the picture inside is pulled to its middle
		float2 offs = f.pull * 2.4;
		offs.x /= aspect;
		offs /= 1.0 + length(offs) / 0.09;

		float blurR = max(R * 0.75, 0.004);                              // strong defocus inside the drop
		float2 split = outward * float2(1.0 / aspect, 1.0) * R * 0.14;   // chromatic aberration

		float3 seen = BloodHitGrade(BloodHitBlur(uvw + offs, split, blurR, aspect, noise, 48), bwK, contrastK);
		float lum = dot(seen, float3(0.299, 0.587, 0.114));

		// diffraction: the spectrum is split along the slope, a colored fringe near the soft border of the drop
		float rim = smoothstep(0.1, 0.4, f.field) * (1.0 - smoothstep(0.4, 0.9, f.field));
		float3 fringe = 0;
		float3 fringeW = 0;
		[unroll]
		for (int i = 0; i < 7; ++i)
		{
			float s = float(i) / 6.0;
			float3 ws = BloodHitSpectrum(s);
			fringe += BloodHitScene(uvw + offs + outward * float2(1.0 / aspect, 1.0) * R * 0.8 * (s * 2.0 - 1.0)) * ws;
			fringeW += ws;
		}
		fringe = BloodHitGrade(fringe / fringeW, bwK, contrastK);

		// light: found in the picture (sun, lamps, bright sky), the blood reacts to it
		float3 lt = BloodHitLight();
		float2 toLight = (lt.xy - uv) * float2(aspect, 1.0);
		float3 lightDir = normalize(float3(toLight, 0.55));
		float lightI = lt.z;

		// blood is translucent: the blurred picture shines through in red and orange, thick places are darker
		float thick = f.field;
		float thickAbs = 1.0 * (1.0 - exp(-thick));
		float3 transmit = seen * exp(-float3(0.35, 2.2, 2.6) * thickAbs * 1.4);
		float3 bloodBase = float3(0.40, 0.025, 0.03) * (0.45 + 1.1 * lum);
		float3 blood = lerp(transmit, bloodBase, 0.55 * saturate(thick * 2.0));
		blood += fringe * float3(1.0, 0.45, 0.4) * (rim * 0.2);

		// edge that faces the light is brighter, the opposite edge is darker
		float edge = 1.0 - smoothstep(0.1, 0.8, f.field);
		float side = dot(outward, normalize(toLight + 0.0001));
		blood *= 1.0 + edge * (0.1 * max(side, 0.0) * (0.3 + lightI) - 0.15 * max(-side, 0.0));

		// light goes through the drop and makes a bright red spot on the side away from the light
		float inner = smoothstep(0.15, 0.5, f.field) * (1.0 - smoothstep(0.6, 1.4, f.field));
		float spot = pow(saturate(-side), 2.0) * inner;
		blood += float3(0.95, 0.13, 0.08) * spot * (0.3 + 0.7 * lightI) * 0.6;

		// wet surface: the normal comes from the slope of the field, the highlight follows the light
		float3 n = normalize(float3(-f.pull / max(R, 0.001) * 2.0, 1.0));
		float3 halfDir = normalize(lightDir + float3(0.0, 0.0, 1.0));
		float diffuse = saturate(dot(n, lightDir));
		float spec = pow(saturate(dot(n, halfDir)), 22.0) * 0.55 * (0.5 + 0.8 * lightI);
		blood *= 0.75 + 0.5 * diffuse * (0.6 + 0.4 * lightI);
		blood += float3(1.0, 0.95, 0.9) * spec * saturate(thick * 2.0);

		col = lerp(base, blood, mask);
	}

	// darkening in the eyes: vignette that closes in, with a slow pulse
	float rrScreen = length((uv - 0.5) * float2(aspect, 1.0)) / (0.5 * length(float2(aspect, 1.0)));
	float vignette = smoothstep(0.35 - 0.2 * darkK, 1.0, rrScreen);
	float pulse = 0.88 + 0.12 * sin(time * 5.0);
	col *= 1.0 - darkK * 0.95 * vignette * pulse;

	res.Color = float4(col, 1);
	return res;
}

technique BloodHit
{
	pass p0
	{
		VertexShader = BloodHitVS();
		PixelShader = BloodHitPS();
		CullMode = None;
	}
}
"""


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--cfx", help="path to PostEffectsGame.cfx")
    ap.add_argument("--apply", action="store_true")
    a = ap.parse_args()

    cfx = a.cfx
    if not cfx:
        here = os.path.dirname(os.path.abspath(__file__))
        for root in (here, r"E:\GitHub\CRYENGINE-5.6.7"):
            cand = os.path.join(root, "Engine", "Shaders", "HWScripts", "CryFX", "PostEffectsGame.cfx")
            if os.path.isfile(cand):
                cfx = cand
                break
    if not cfx or not os.path.isfile(cfx):
        sys.exit("PostEffectsGame.cfx not found, give --cfx <path>")
    print("file: " + cfx)

    raw = open(cfx, "rb").read()
    bom = raw.startswith(b"\xef\xbb\xbf")
    if bom:
        raw = raw[3:]
    try:
        enc = "utf-8"
        text = raw.decode(enc)
    except UnicodeDecodeError:
        enc = "cp1251"
        text = raw.decode(enc)
    nl = "\r\n" if "\r\n" in text else "\n"
    text = text.replace("\r\n", "\n")

    head = re.search(r"^/{20,}\n/// Blood Hit technique", text, re.M)
    if not head:
        sys.exit("ERROR: the BloodHit block (/// Blood Hit technique) is not found. Nothing was written.")
    tech = re.compile(r"technique BloodHit\s*\{.*?\n\}[ \t]*\n?", re.S).search(text, head.start())
    if not tech:
        sys.exit("ERROR: technique BloodHit { ... } is not found. Nothing was written.")

    new_text = text[:head.start()] + SHADER_BLOCK.strip("\n") + "\n" + text[tech.end():]
    print("old BloodHit block found (%d lines), will be replaced by version 10" % text[head.start():tech.end()].count("\n"))
    if not a.apply:
        print("OK, nothing was written. Add --apply to write the changes.")
        return

    mybak = cfx + ".bloodhit.bak"
    if not os.path.exists(mybak):
        shutil.copy2(cfx, mybak)
        print("backup:  " + mybak)
    data = new_text.replace("\n", nl).encode(enc)
    if bom:
        data = b"\xef\xbb\xbf" + data
    open(cfx, "wb").write(data)
    print("patched: " + cfx)
    print("done (shader version 10). Restart the editor.")


if __name__ == "__main__":
    main()
