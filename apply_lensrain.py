# -*- coding: utf-8 -*-
"""Adds the LensRain post effect to the CRYENGINE 5.6.7 renderer.

Usage:  python apply_lensrain.py [engine_root]
Originals are saved next to the files as *.bak. Nothing is written if any step fails.
"""
import io, os, shutil, sys

ROOT = sys.argv[1] if len(sys.argv) > 1 else r"E:\GitHub\CRYENGINE-5.6.7"
RD = os.path.join(ROOT, "Code", "CryEngine", "RenderDll")
COMMON = os.path.join(RD, "Common", "PostProcess")
PIPE = os.path.join(RD, "XRenderD3D9", "GraphicsPipeline")

EFFECT_CLASS = 'class CLensRain : public CPostEffect\n{\npublic:\n\tCLensRain()\n\t{\n\t\tm_nID = EPostEffectID::LensRain;\n\n\t\tAddParamFloat("LensRain_Amount", m_pAmount, 0.0f);\n\t\tAddParamFloatNoTransition("LensRain_Size", m_pSize, 1.0f);\n\t\tAddParamFloatNoTransition("LensRain_Blur", m_pBlur, 0.7f);\n\t\tAddParamFloatNoTransition("LensRain_Density", m_pDensity, 0.5f);\n\t\tAddParamFloatNoTransition("LensRain_Speed", m_pSpeed, 1.0f);\n\t\tAddParamFloatNoTransition("LensRain_Refraction", m_pRefraction, 1.0f);\n\t\tAddParamFloatNoTransition("LensRain_Highlight", m_pHighlight, 1.0f);\n\t\tAddParamFloatNoTransition("LensRain_Chroma", m_pChroma, 1.0f);\n\t\tAddParamFloatNoTransition("LensRain_Inertia", m_pInertia, 1.0f);\n\t\tAddParamFloatNoTransition("LensRain_Trails", m_pTrails, 1.0f);\n\t\tAddParamFloatNoTransition("LensRain_Light", m_pLight, 1.0f);\n\t\tAddParamFloatNoTransition("LensRain_Realism", m_pRealism, 0.7f);\n\t\tAddParamFloatNoTransition("LensRain_Distortion", m_pDistortion, 0.6f);\n\t\tAddParamFloatNoTransition("LensRain_BgBlur", m_pBgBlur, 0.35f);\n\t\tAddParamFloatNoTransition("LensRain_SizeVar", m_pSizeVar, 1.0f);\n\t\tAddParamFloatNoTransition("LensRain_Glass", m_pGlass, 0.5f);\n\t\tAddParamFloatNoTransition("LensRain_Stickiness", m_pStickiness, 1.0f);\n\t\tAddParamFloatNoTransition("LensRain_DripRate", m_pDripRate, 1.0f);\n\t\tAddParamFloatNoTransition("LensRain_HangTime", m_pHangTime, 20.0f);\n\t\tAddParamFloatNoTransition("LensRain_DryTime", m_pDryTime, 12.0f);\n\t\tAddParamFloatNoTransition("LensRain_CenterClear", m_pCenterClear, 0.0f);\n\t}\n\n\tvirtual bool        Preprocess(const SRenderViewInfo& viewInfo);\n\tvirtual void        Execute() {} // rendered by CLensRainPass\n\tvirtual void        Reset(bool bOnSpecChange = false);\n\n\tvirtual const char* GetName() const\n\t{\n\t\treturn "LensRain";\n\t}\n\nprivate:\n\tCEffectParam* m_pAmount;\n\tCEffectParam* m_pSize;\n\tCEffectParam* m_pBlur;\n\tCEffectParam* m_pDensity;\n\tCEffectParam* m_pSpeed;\n\tCEffectParam* m_pRefraction;\n\tCEffectParam* m_pHighlight;\n\tCEffectParam* m_pChroma;\n\tCEffectParam* m_pInertia;\n\tCEffectParam* m_pTrails;\n\tCEffectParam* m_pLight;\n\tCEffectParam* m_pRealism;\n\tCEffectParam* m_pDistortion;\n\tCEffectParam* m_pBgBlur;\n\tCEffectParam* m_pSizeVar;\n\tCEffectParam* m_pGlass;\n\tCEffectParam* m_pStickiness;\n\tCEffectParam* m_pDripRate;\n\tCEffectParam* m_pHangTime;\n\tCEffectParam* m_pDryTime;\n\tCEffectParam* m_pCenterClear;\n};\n\n'

EFFECT_CPP = 'bool CLensRain::Preprocess(const SRenderViewInfo& viewInfo)\n{\n\tif (!CPostEffectsMgr::CheckPostProcessQuality(eRQ_Medium, eSQ_Medium))\n\t\treturn false;\n\n\treturn m_pAmount->GetParam() > 0.005f;\n}\n\nvoid CLensRain::Reset(bool bOnSpecChange)\n{\n\tm_pAmount->ResetParam(0.0f);\n\tm_pSize->ResetParam(1.0f);\n\tm_pBlur->ResetParam(0.7f);\n\tm_pDensity->ResetParam(0.5f);\n\tm_pSpeed->ResetParam(1.0f);\n\tm_pRefraction->ResetParam(1.0f);\n\tm_pHighlight->ResetParam(1.0f);\n\tm_pChroma->ResetParam(1.0f);\n\tm_pInertia->ResetParam(1.0f);\n\tm_pTrails->ResetParam(1.0f);\n\tm_pLight->ResetParam(1.0f);\n\tm_pRealism->ResetParam(0.7f);\n\tm_pDistortion->ResetParam(0.6f);\n\tm_pBgBlur->ResetParam(0.35f);\n\tm_pSizeVar->ResetParam(1.0f);\n\tm_pGlass->ResetParam(0.5f);\n\tm_pStickiness->ResetParam(1.0f);\n\tm_pDripRate->ResetParam(1.0f);\n\tm_pHangTime->ResetParam(20.0f);\n\tm_pDryTime->ResetParam(12.0f);\n\tm_pCenterClear->ResetParam(0.0f);\n}\n\n'

PASS_CLASS = '#include <algorithm>\n#include <map>\n#include <vector>\n\n// Soft rain drops on the lens. Drops fall on the screen, stay for a while, dry up, new ones\n// fall. The drops are simulated here and sent to the shader as an array, the shader draws them.\nclass CLensRainPass : public IPostEffectPass\n{\npublic:\n\tCLensRainPass(CGraphicsPipeline* pGraphicsPipeline) : m_passLensRain(pGraphicsPipeline)\n\t{\n\t\tCryLogAlways("[LensRain] renderer pass created, version 10 (soft drops, timing, clear zone)");\n\t}\n\n\tvirtual void Init(CPostEffectContext* p) final { m_pContext = p; }\n\tvirtual void Execute() final;\n\nprivate:\n\tenum { MAX_DROPS = 64 };\n\n\tstruct SDrop\n\t{\n\t\tVec2  pos = Vec2(0, 0);   // screen heights, x is multiplied by the aspect ratio\n\t\tfloat radius = 0.05f;\n\t\tfloat seed = 0.0f;\n\t\tfloat age = 0.0f;         // seconds on the glass\n\t\tfloat hang = 20.0f;       // seconds the drop stays as it is\n\t\tfloat dry = 12.0f;        // seconds it takes to dry up after that\n\t\tfloat kill = 0.0f;        // 0..1, the drop is pushed out of the clear zone\n\t};\n\n\tstruct SParams\n\t{\n\t\tfloat size, density, sizeVar, dripRate, hangTime, dryTime, centerClear;\n\t};\n\n\t// Everything is kept per render target size, so secondary views (scope, mirror, preview)\n\t// get their own drops\n\tstruct SState\n\t{\n\t\tstd::vector<SDrop> drops;\n\t\tfloat  lastTime = -1.0f;\n\t\tuint32 rng = 2463534242u;\n\t};\n\n\tSState& Simulate(uint32 key, float time, float aspect, const SParams& params);\n\tvoid    SpawnDrop(SState& st, float aspect, const SParams& params, bool bInitial);\n\tstatic float ClearDistance(const Vec2& pos, float aspect, const SParams& params);\n\n\tCFullscreenPass          m_passLensRain;\n\tstd::map<uint32, SState> m_states;\n};\n\n//////////////////////////////////////////////////////////////////////////\n'

PASS_CPP = 'static float LensRainRand(uint32& s)\n{\n\ts ^= s << 13;\n\ts ^= s >> 17;\n\ts ^= s << 5;\n\treturn (s & 0xFFFFFF) / 16777216.0f;\n}\n\n// how far the drop is outside of the clear zone in the middle of the screen, negative = inside\nfloat CLensRainPass::ClearDistance(const Vec2& pos, float aspect, const SParams& prm)\n{\n\tconst float zone = prm.centerClear * 0.5f; // screen heights\n\tif (zone <= 0.0f)\n\t\treturn 1.0f;\n\n\t// the zone is a bit wider than high, like the screen\n\tconst Vec2 c((pos.x - aspect * 0.5f) / 1.25f, pos.y - 0.5f);\n\treturn c.GetLength() - zone;\n}\n\nvoid CLensRainPass::SpawnDrop(SState& st, float aspect, const SParams& prm, bool bInitial)\n{\n\tSDrop d;\n\n\t// medium and big drops, log-uniform size\n\tconst float u = LensRainRand(st.rng);\n\td.radius = clamp_tpl(0.05f * prm.size * exp2f((u * 2.0f - 1.0f) * (0.3f + 0.9f * prm.sizeVar)), 0.02f, 0.13f);\n\n\t// a drop never lands in the clear zone\n\tfor (int tries = 0; tries < 16; ++tries)\n\t{\n\t\td.pos = Vec2(LensRainRand(st.rng) * aspect, LensRainRand(st.rng));\n\t\tif (ClearDistance(d.pos, aspect, prm) > d.radius)\n\t\t\tbreak;\n\t\tif (tries == 15)\n\t\t\treturn; // no room, try again later\n\t}\n\n\td.seed = LensRainRand(st.rng) * 100.0f;\n\td.hang = prm.hangTime * (0.6f + 0.8f * LensRainRand(st.rng));\n\td.dry = max(prm.dryTime * (0.8f + 0.4f * LensRainRand(st.rng)), 0.1f);\n\td.age = bInitial ? LensRainRand(st.rng) * (d.hang + 0.5f * d.dry) : 0.0f;\n\tst.drops.push_back(d);\n}\n\nCLensRainPass::SState& CLensRainPass::Simulate(uint32 key, float time, float aspect, const SParams& prm)\n{\n\tSState& st = m_states[key];\n\n\tfloat dt = time - st.lastTime;\n\tconst bool bRestart = st.lastTime < 0.0f || dt > 0.5f; // first frame or the effect was off\n\tif (bRestart)\n\t{\n\t\tst.drops.clear();\n\t\tst.lastTime = time;\n\t\tdt = 0.0f;\n\t}\n\telse\n\t{\n\t\tif (dt < 0.002f) // same frame\n\t\t\treturn st;\n\t\tdt = min(dt, 0.05f);\n\t\tst.lastTime = time;\n\t}\n\n\tfor (SDrop& d : st.drops)\n\t{\n\t\td.age += dt;\n\n\t\t// drops in the clear zone dry up quickly (the zone can be changed while the game runs)\n\t\tif (ClearDistance(d.pos, aspect, prm) < d.radius * 0.8f)\n\t\t\td.kill += dt / 1.5f;\n\t}\n\tst.drops.erase(std::remove_if(st.drops.begin(), st.drops.end(), [](const SDrop& d) { return d.age >= d.hang + d.dry || d.kill >= 1.0f; }), st.drops.end());\n\n\t// new drops fall on the screen, "dripRate" drops per second while there are fewer than wanted\n\tconst int target = static_cast<int>(prm.density * 40.0f + 0.5f);\n\tconst int alive = static_cast<int>(st.drops.size());\n\tif (bRestart)\n\t{\n\t\tfor (int i = 0; i < target; ++i)\n\t\t\tSpawnDrop(st, aspect, prm, true);\n\t}\n\telse if (alive < target && alive < MAX_DROPS)\n\t{\n\t\tif (LensRainRand(st.rng) < min(prm.dripRate * dt, 1.0f))\n\t\t\tSpawnDrop(st, aspect, prm, false);\n\t}\n\n\treturn st;\n}\n\nvoid CLensRainPass::Execute()\n{\n\tauto param = [this](const char* szName)\n\t{\n\t\tconst CEffectParam* pParam = m_pContext->GetEffectParamByName(szName);\n\t\tCRY_ASSERT(pParam != nullptr);\n\t\treturn pParam ? pParam->GetParam() : 0.0f;\n\t};\n\n\tstatic bool bLogged = false;\n\tif (!bLogged)\n\t{\n\t\tbLogged = true;\n\t\tCryLogAlways("[LensRain] first frame, LensRain_Stickiness param: %s", m_pContext->GetEffectParamByName("LensRain_Stickiness") ? "found" : "MISSING");\n\t}\n\n\tauto& pass = m_passLensRain;\n\n\tCTexture* pSrcTex = m_pContext->GetSrcBackBufferTexture();\n\tCTexture* pDstTex = m_pContext->GetDstBackBufferTexture();\n\n\tif (pass.IsDirty(pDstTex->GetID(), pSrcTex->GetID()))\n\t{\n\t\tstatic CCryNameTSCRC techName("LensRain");\n\t\tpass.SetPrimitiveFlags(CRenderPrimitive::eFlags_ReflectShaderConstants_PS);\n\t\tpass.SetTechnique(CShaderMan::s_shPostEffectsGame, techName, 0);\n\t\tpass.SetState(GS_NODEPTHTEST);\n\n\t\tpass.SetRenderTarget(0, pDstTex);\n\t\tpass.SetTexture(0, pSrcTex);\n\t\tpass.SetSampler(0, EDefaultSamplerStates::PointClamp);\n\t\tpass.SetSampler(1, EDefaultSamplerStates::LinearClamp);\n\n\t\tpass.SetRequirePerViewConstantBuffer(true);\n\t}\n\n\tconst float time = gEnv->pTimer->GetAsyncCurTime();\n\tconst float aspect = static_cast<float>(pSrcTex->GetWidth()) / max(1.0f, static_cast<float>(pSrcTex->GetHeight()));\n\n\tSParams sim;\n\tsim.size = param("LensRain_Size");\n\tsim.density = param("LensRain_Density");\n\tsim.dripRate = param("LensRain_DripRate");\n\tsim.hangTime = param("LensRain_HangTime");\n\tsim.dryTime = param("LensRain_DryTime");\n\tsim.centerClear = param("LensRain_CenterClear");\n\tsim.sizeVar = param("LensRain_SizeVar");\n\n\tconst SState& st = Simulate((pSrcTex->GetWidth() << 16) ^ pSrcTex->GetHeight(), time, aspect, sim);\n\n\t// drops for the shader: a new drop lands big and settles, an old one shrinks and fades while it dries\n\tVec4 dropsA[MAX_DROPS], dropsB[MAX_DROPS];\n\tint numDrops = 0;\n\tfor (const SDrop& d : st.drops)\n\t{\n\t\tif (numDrops >= MAX_DROPS)\n\t\t\tbreak;\n\n\t\tconst float landing = clamp_tpl(d.age / 0.35f, 0.0f, 1.0f);\n\t\tconst float land = 1.0f - (1.0f - landing) * (1.0f - landing) * (1.0f - landing);\n\n\t\tconst float dryT = clamp_tpl((d.age - d.hang) / d.dry, 0.0f, 1.0f);\n\t\tconst float dry = dryT * dryT * (3.0f - 2.0f * dryT);\n\t\tconst float kill = clamp_tpl(d.kill, 0.0f, 1.0f);\n\n\t\tconst float scale = (1.35f - 0.35f * land) * (1.0f - 0.3f * dry);\n\t\tconst float alpha = land * (1.0f - dry) * (1.0f - kill);\n\n\t\tdropsA[numDrops] = Vec4(d.pos.x, d.pos.y, d.radius * scale, alpha);\n\t\tdropsB[numDrops] = Vec4(0.0f, 0.0f, d.seed, 0.0f);\n\t\t++numDrops;\n\t}\n\n\tpass.BeginConstantUpdate();\n\n\tstatic CCryNameR param0Name("vLensRain0");\n\tstatic CCryNameR param1Name("vLensRain1");\n\tstatic CCryNameR param2Name("vLensRain2");\n\tstatic CCryNameR param3Name("vLensRain3");\n\tstatic CCryNameR countsName("vLensCounts");\n\tstatic CCryNameR dropsAName("vLensDropsA");\n\tstatic CCryNameR dropsBName("vLensDropsB");\n\n\tpass.SetConstant(param0Name, Vec4(param("LensRain_Amount"), param("LensRain_Size"), param("LensRain_Blur"), param("LensRain_Density")));\n\tpass.SetConstant(param1Name, Vec4(param("LensRain_Speed"), param("LensRain_Refraction"), param("LensRain_Highlight"), param("LensRain_Chroma")));\n\tpass.SetConstant(param2Name, Vec4(param("LensRain_Trails"), param("LensRain_Light"), fmodf(time, 65536.0f), param("LensRain_Glass")));\n\tpass.SetConstant(param3Name, Vec4(param("LensRain_Distortion"), param("LensRain_BgBlur"), param("LensRain_SizeVar"), param("LensRain_Realism")));\n\tpass.SetConstant(countsName, Vec4(static_cast<float>(numDrops), 0.0f, 0.0f, 0.0f));\n\tpass.SetConstantArray(dropsAName, dropsA, MAX_DROPS);\n\tpass.SetConstantArray(dropsBName, dropsB, MAX_DROPS);\n\n\tpass.Execute();\n}\n\n//////////////////////////////////////////////////////////////////////////\n\n'

# file -> list of (mode, anchor, text)
PATCHES = [
    (os.path.join(COMMON, "PostProcess.h"), [("after", "\tWaterDroplets,\n", "\tLensRain,\n")]),
    (os.path.join(COMMON, "PostEffects.h"), [("before", "class CWaterFlow : public CPostEffect\n", EFFECT_CLASS)]),
    (os.path.join(COMMON, "PostEffects.cpp"), [("before", "bool CWaterDroplets::Preprocess(", EFFECT_CPP)]),
    (os.path.join(COMMON, "PostProcess.cpp"), [("after", "AddEffect(CWaterDroplets);\n", "\tAddEffect(CLensRain);\n")]),
    (os.path.join(PIPE, "PostEffects.h"), [("before", "class CWaterFlowPass : public IPostEffectPass\n", PASS_CLASS)]),
    (os.path.join(PIPE, "PostEffects.cpp"), [
        ("after_line", "m_postEffectArray[EPostEffectID::WaterDroplets",
         "\t    m_postEffectArray[EPostEffectID::LensRain            ] = stl::make_unique<CLensRainPass            >(&m_graphicsPipeline);\n"),
        ("before", "CWaterFlowPass::~CWaterFlowPass()", PASS_CPP),
    ]),
]

def main():
    results, errors = [], []
    for path, edits in PATCHES:
        if not os.path.isfile(path):
            errors.append("file not found: " + path)
            continue
        current = io.open(path, "r", encoding="latin-1", newline="").read()
        raw = current
        if "LensRain" in current:
            # an older LensRain version is installed: start again from the original
            if not os.path.isfile(path + ".bak"):
                errors.append("already patched and no .bak: " + path)
                continue
            raw = io.open(path + ".bak", "r", encoding="latin-1", newline="").read()
        crlf = "\r\n" in raw
        text = raw.replace("\r\n", "\n")
        if "LensRain" in text:
            errors.append(".bak already contains LensRain: " + path + ".bak")
            continue
        for mode, anchor, add in edits:
            count = text.count(anchor)
            if count != 1:
                errors.append("%s: anchor found %d times: %r" % (path, count, anchor))
                break
            pos = text.index(anchor)
            if mode == "after":
                pos += len(anchor)
            elif mode == "after_line":
                pos = text.index("\n", pos) + 1
            text = text[:pos] + add + text[pos:]
        else:
            new = text.replace("\n", "\r\n") if crlf else text
            if new == current:
                print("up to date: " + path)
            else:
                results.append((path, new))

    if errors:
        print("\n".join(errors))
        print("Nothing was changed.")
        return 1

    for path, text in results:
        if not os.path.isfile(path + ".bak"):
            shutil.copy2(path, path + ".bak")
        io.open(path, "w", encoding="latin-1", newline="").write(text)
        print("patched: " + path)
    return 0

if __name__ == "__main__":
    sys.exit(main())
