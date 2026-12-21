#include "argon_ai.h"

#include <base/detect.h>
#include <base/math.h>
#include <base/mem.h>
#include <base/time.h>
#include <game/mapitems.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <limits>
#include <numeric>
#include <string>

#ifdef CONF_FAMILY_WINDOWS
#include <windows.h>
#endif

namespace
{
constexpr float PI_F = 3.14159265358979323846f;
constexpr float PHYSICAL_SIZE = 28.0f;
constexpr float HALF_SIZE = PHYSICAL_SIZE * 0.5f;
constexpr float TILE_PX = 32.0f;
constexpr float HOOK_LENGTH = 380.0f;
constexpr float HAMMER_REACH = PHYSICAL_SIZE * 1.5f;
constexpr int HAZARD_HORIZON_TILES = 20;
constexpr uint8_t CEILING_NONE = 255;

// Exact constants from ddnet-ai/src/env/action.ts
constexpr float MAX_AIM_TURN_RAD = PI_F * 0.5f;
constexpr float FLICK_TURN_RAD = PI_F;
constexpr float FLICK_THRESHOLD_RAD = 2.4f;
constexpr float AIM_SMOOTHING = 0.75f;
constexpr float AIM_RADIUS = 300.0f;
constexpr float DIRECTION_SWITCH_MARGIN = 0.15f;
constexpr float AIR_JUMP_PRESS_MARGIN = 0.4f;
constexpr float SNAP_MAX_RAD = 0.45f;

// Exact constants from ddnet-ai/src/env/obs.ts
constexpr int TERRAIN_RAYS = 20;
constexpr float TERRAIN_RANGE = 800.0f;
constexpr float TERRAIN_STEP = 16.0f;
constexpr int HAZARD_RAYS = 8;
constexpr float HAZARD_RANGE = 64.0f;
constexpr float HAZARD_STEP = 8.0f;
constexpr int GRID_W = 9;
constexpr int GRID_H = 7;
constexpr int COARSE_W = 9;
constexpr int COARSE_H = 7;
constexpr int COARSE_STEP = 3;
constexpr int ATTACK_COOLDOWN_CAP = 50;

// Exact constants from ddnet-ai/src/plan/planner.ts
constexpr float LAUNCH_REACH_PX = 96.0f;
constexpr int EDGE_GAP_TILES = 3;
constexpr float EDGE_GAP_PX = EDGE_GAP_TILES * TILE_PX;
constexpr float EDGE_NEARER_PX = 4.0f;
constexpr int THROW_LANDED_TICKS = 5;
constexpr int FROZEN_PLAN_MIN_TICKS = 30;
constexpr int WB_LEASH_TILES = 3;

inline float SafeObs(float v)
{
	if(!std::isfinite(v))
		return 0.0f;
	return std::clamp(v, -5.0f, 5.0f);
}

inline float WrapAngle(float a)
{
	while(a > PI_F)
		a -= 2.0f * PI_F;
	while(a < -PI_F)
		a += 2.0f * PI_F;
	return a;
}

inline int WeaponOneHotIndex(int Weapon)
{
	switch(Weapon)
	{
	case WEAPON_HAMMER: return 0;
	case WEAPON_GUN: return 1;
	case WEAPON_SHOTGUN: return 2;
	case WEAPON_GRENADE: return 3;
	case WEAPON_LASER: return 4;
	default: return -1;
	}
}

inline int HookOneHotIndex(int HookState)
{
	if(HookState == HOOK_FLYING)
		return 1;
	if(HookState == HOOK_GRABBED)
		return 2;
	if(HookState >= HOOK_RETRACT_START && HookState <= HOOK_RETRACT_END)
		return 3;
	return 0;
}

inline void SnapTarget(CNetObj_PlayerInput &In, float Angle)
{
	int tx = round_to_int(std::cos(Angle) * AIM_RADIUS);
	int ty = round_to_int(std::sin(Angle) * AIM_RADIUS);
	if(tx == 0 && ty == 0)
	{
		tx = (int)AIM_RADIUS;
		ty = 0;
	}
	In.m_TargetX = tx;
	In.m_TargetY = ty;
}

inline float ExecutedAimAngle(const CNetObj_PlayerInput &Prev, float Wanted)
{
	if(Prev.m_TargetX == 0 && Prev.m_TargetY == 0)
		return Wanted;
	float Current = std::atan2((float)Prev.m_TargetY, (float)Prev.m_TargetX);
	float Delta = WrapAngle(Wanted - Current);
	float Cap = (std::fabs(Delta) >= FLICK_THRESHOLD_RAD) ? FLICK_TURN_RAD : MAX_AIM_TURN_RAD;
	Delta *= AIM_SMOOTHING;
	Delta = std::clamp(Delta, -Cap, Cap);
	return Current + Delta;
}

inline int ComputeJumpsLeft(const CCharacterCore &Core, const CCollision *pCol)
{
	if(Core.m_Jumps <= 0)
		return 0;
	if(pCol->IsOnGround(Core.m_Pos, PHYSICAL_SIZE))
		return Core.m_Jumps;
	if((Core.m_Jumped & 2) != 0)
		return 0;
	return std::max(0, Core.m_Jumps - std::max(1, Core.m_JumpedTotal + 1));
}

inline void ApplyJumpRules(CCharacterCore &Core)
{
	if(Core.m_Jumps == -1 || Core.m_Jumps == 0)
		Core.m_Jumped |= 2;
	else if(Core.m_Jumps == 1 && Core.m_Jumped > 0)
		Core.m_Jumped |= 2;
	else if(Core.m_JumpedTotal < Core.m_Jumps - 1 && Core.m_Jumped > 1)
		Core.m_Jumped = 1;
}

inline bool ClosestPointOnSegment(vec2 A, vec2 B, vec2 P, vec2 *pOut)
{
	vec2 AB = B - A;
	float LenSq = AB.x * AB.x + AB.y * AB.y;
	if(LenSq < 1e-6f)
	{
		*pOut = A;
		return true;
	}
	float t = ((P.x - A.x) * AB.x + (P.y - A.y) * AB.y) / LenSq;
	if(t < 0.0f || t > 1.0f)
		return false;
	*pOut = A + AB * t;
	return true;
}

inline void DetachAndResetSimCore(CCharacterCore &Core, CCollision *pCol, CTeamsCore *pTeams, int SimId)
{
	Core.SetCoreWorld(nullptr, pCol, pTeams);
	Core.SetAntiPingInterfereCallback([](int, bool) {});
	Core.m_AttachedPlayers.clear();
	Core.m_Id = SimId;
	Core.SetHookedPlayer(-1);
}

inline bool InAnyBox(const std::vector<SArgonTileBox> &vBoxes, int Tx, int Ty)
{
	for(const auto &B : vBoxes)
		if(B.Contains(Tx, Ty))
			return true;
	return false;
}

inline SArgonTileBox ShiftBox(const SArgonTileBox &B, int Dx, int Dy)
{
	return {B.m_X0 + Dx, B.m_Y0 + Dy, B.m_X1 + Dx, B.m_Y1 + Dy};
}

inline SArgonTileBox GrowBox(const SArgonTileBox &B, int N)
{
	return {B.m_X0 - N, B.m_Y0 - N, B.m_X1 + N, B.m_Y1 + N};
}

inline SArgonTileBox MirrorBox(const SArgonTileBox &B, int Mirror)
{
	return {Mirror - B.m_X1, B.m_Y0, Mirror - B.m_X0, B.m_Y1};
}

inline vec2 TileCenter(ivec2 T)
{
	return vec2((float)T.x * TILE_PX + TILE_PX * 0.5f, (float)T.y * TILE_PX + TILE_PX * 0.5f);
}

std::string ToLowerStr(const char *pStr)
{
	std::string Out;
	if(!pStr)
		return Out;
	for(const char *p = pStr; *p; ++p)
		Out.push_back((char)std::tolower((unsigned char)*p));
	return Out;
}

std::string GetExeDir()
{
#ifdef CONF_FAMILY_WINDOWS
	char aBuf[MAX_PATH];
	DWORD Len = GetModuleFileNameA(nullptr, aBuf, MAX_PATH);
	if(Len > 0 && Len < MAX_PATH)
	{
		std::string s(aBuf, Len);
		size_t Pos = s.find_last_of("\\/");
		if(Pos != std::string::npos)
			return s.substr(0, Pos);
	}
#endif
	return ".";
}

// Exact Copy Love Box WB geometry from ddnet-ai/src/bot/wayblock.ts (lines 52-258)
SArgonWbDef BuildCopyLoveBoxDef(int DxL, int DxR, int Dy, bool OneSidedRight, const char *pName)
{
	constexpr int MIRROR = 234;
	SArgonWbDef Def;
	Def.m_Valid = true;
	Def.m_OneSidedRight = OneSidedRight;
	Def.m_Name = pName;

	auto MakeSide = [&](bool Right, int Dx) -> SArgonWbSide {
		SArgonWbSide S;
		SArgonTileBox Z1 = {79, 67, 104, 79};
		SArgonTileBox Z2 = {78, 79, 104, 87};
		SArgonTileBox App = {84, 41, 103, 66};
		SArgonTileBox From1 = {103, 29, 131, 35};
		SArgonTileBox From2 = {107, 36, 127, 50};
		SArgonTileBox Land = {95, 41, 103, 50};
		SArgonTileBox Exit1 = {87, 51, 92, 63};
		SArgonTileBox Exit2 = {87, 64, 91, 65};

		if(Right)
		{
			Z1 = MirrorBox(Z1, MIRROR);
			Z2 = MirrorBox(Z2, MIRROR);
			App = MirrorBox(App, MIRROR);
			Land = MirrorBox(Land, MIRROR);
			Exit1 = MirrorBox(Exit1, MIRROR);
			Exit2 = MirrorBox(Exit2, MIRROR);
		}

		Z1 = ShiftBox(Z1, Dx, Dy);
		Z2 = ShiftBox(Z2, Dx, Dy);
		App = ShiftBox(App, Dx, Dy);

		S.m_vZone = {Z1, Z2};
		S.m_vApproach = {App};
		S.m_vLeash = {GrowBox(Z1, WB_LEASH_TILES), GrowBox(Z2, WB_LEASH_TILES), App};

		auto Pt = [&](int x, int y) -> ivec2 {
			return ivec2((Right ? (MIRROR - x) : x) + Dx, y + Dy);
		};

		// WB_GUARD spots: (83,79), (94,84), (101,84) mirrored for right
		S.m_vSpots = {Pt(83, 79), Pt(94, 84), Pt(101, 84)};
		S.m_Watch = Pt(89, 79);

		S.m_HasCrossing = true;
		S.m_vFrom = {
			{From1.m_X0 + DxL, From1.m_Y0 + Dy, From1.m_X1 + DxR, From1.m_Y1 + Dy},
			{From2.m_X0 + DxL, From2.m_Y0 + Dy, From2.m_X1 + DxR, From2.m_Y1 + Dy},
		};
		S.m_Chamber = {108 + DxL, 36 + Dy, 126 + DxR, 50 + Dy};
		S.m_StartTile = Pt(104, 35);
		S.m_vAnchors = {Pt(107, 37), Pt(107, 38), Pt(107, 39), Pt(105, 40), Pt(106, 40), Pt(107, 40), Pt(103, 39), Pt(102, 38)};
		S.m_vDirectAnchors = {7, 0, 6};
		S.m_vLanding = {ShiftBox(Land, Dx, Dy)};
		S.m_vExit = {ShiftBox(Exit1, Dx, Dy), ShiftBox(Exit2, Dx, Dy)};
		S.m_ExitTile = Pt(89, 60);
		S.m_HallTile = Pt(90, 79);
		S.m_Toward = Right ? 1 : -1;

		// Exact ddnet-ai Route 2 WallRoute (wayblock.ts:61-73 & 121-126)
		S.m_Wall.m_Valid = true;
		S.m_Wall.m_vAnchors = {Pt(95, 56), Pt(95, 55), Pt(95, 54), Pt(95, 57), Pt(95, 53)};
		SArgonTileBox Shelf = {93, 80, 104, 84};
		SArgonTileBox Room = {99, 59, 107, 63};
		if(Right)
		{
			Shelf = MirrorBox(Shelf, MIRROR);
			Room = MirrorBox(Room, MIRROR);
		}
		S.m_Wall.m_vShelf = {ShiftBox(Shelf, Dx, Dy)};
		S.m_Wall.m_vRoom = {ShiftBox(Room, Dx, Dy)};
		S.m_Wall.m_LastRow = 58 + Dy;
		S.m_Wall.m_MissRow = 64 + Dy;
		S.m_vNoRoute = {ShiftBox({96, 51, 138, 63}, Dx, Dy)};
		return S;
	};

	Def.m_Left = MakeSide(false, DxL);
	Def.m_Right = MakeSide(true, DxR);
	if(OneSidedRight)
		Def.m_Left = Def.m_Right;

	Def.m_vAvoid.push_back(ShiftBox({96, 12, 140, 24}, DxL, Dy));
	if(DxR != DxL)
		Def.m_vAvoid.push_back(ShiftBox({96, 12, 140, 24}, DxR, Dy));
	return Def;
}

// Exact Copy Love Box 2s geometry from ddnet-ai/src/bot/wayblock.ts (lines 206-258)
SArgonWbDef BuildCopyLoveBox2sDef(int Dx, int Dy, const char *pName)
{
	SArgonWbDef Def = BuildCopyLoveBoxDef(Dx, Dx, Dy + 10, true, pName);
	SArgonWbSide &R = Def.m_Right;
	R.m_vFrom = {
		ShiftBox({79, 37, 119, 45}, Dx, Dy),
		ShiftBox({88, 46, 127, 60}, Dx, Dy),
	};
	R.m_Chamber = ShiftBox({88, 46, 115, 60}, Dx, Dy);
	R.m_ApproachDepth = 5;
	R.m_StartTile = ivec2(117 + Dx, 45 + Dy);
	R.m_vAnchors = {
		ivec2(119 + Dx, 49 + Dy), ivec2(118 + Dx, 50 + Dy), ivec2(116 + Dx, 50 + Dy),
		ivec2(114 + Dx, 50 + Dy), ivec2(112 + Dx, 50 + Dy), ivec2(111 + Dx, 50 + Dy),
		ivec2(111 + Dx, 49 + Dy), ivec2(111 + Dx, 48 + Dy), ivec2(111 + Dx, 47 + Dy),
		ivec2(111 + Dx, 46 + Dy),
	};
	R.m_vDirectAnchors = {0, 1, 7};
	R.m_LeadAim = true;
	R.m_vLanding = {ShiftBox({132, 51, 139, 60}, Dx, Dy)};
	R.m_vJumpOff = {ShiftBox({84, 45, 87, 45}, Dx, Dy)};
	Def.m_Left = R;
	Def.m_vAvoid = {ShiftBox({81, 6, 113, 19}, Dx, Dy)};
	return Def;
}

// Exact HALL_CORE (83x29 at x0=76, y0=64) from ddnet-ai/src/bot/wayblock.ts:326-358
constexpr int HALL_X0 = 76;
constexpr int HALL_Y0 = 64;
constexpr int HALL_W = 83;
constexpr int HALL_H = 29;
static const char *const s_apHallCore[HALL_H] = {
	".......#~~~.....~~~~....###############~~~~~###############....~~~~.....~~~#.......",
	".......#~~~.....~~~#....#~~~~~~~~~~~...........~~~~~~~~~~~#....#~~~.....~~~#.......",
	"...########~~~~~####....#~...~~.....................~~...~#....####~~~~~########...",
	"...#~~~~~~~~~~~~~~~#~~~~##...~~.....................~~...##~~~~#~~~~~~~~~~~~~~~#...",
	"...#.........................~~.....................~~.........................#...",
	"...#.........................~~.....................~~.........................#...",
	"...#.........................~~.....................~~.........................#...",
	"####.........................~~.....................~~.........................####",
	"~~~~.........................~~.....................~~.........................~~~~",
	"~~~~.........................~~.....................~~.........................~~~~",
	"~~~~.........................~~.....................~~.........................~~~~",
	".~~~.........................##.....................##.........................~~~.",
	".~~~.........................#########################.........................~~~.",
	".~~~.........................~~~~~~~~.........~~~~~~~~.........................~~~.",
	".~~~.........................~~~~~~~...~~~~~...~~~~~~~.........................~~~.",
	".~~~.........................~~~#~...~~~~~~~~~...~#~~~.........................~~~.",
	".################............~~~#...~~~~~~~~~~~...#~~~............################.",
	"..~#~~~~~~~~~~~~~............~~~~###~~~~~~~~~~~###~~~~............~~~~~~~~~~~~~#~..",
	"..~#~~~~~~~~~~~~~............~~~~~~~~~~~~~~~~~~~~~~~~~............~~~~~~~~~~~~~#~..",
	"..~#~~~~~~~~~~~~~............~~.....................~~............~~~~~~~~~~~~~#~..",
	"..~#~~~~~~~~~~~~~............~~.....................~~............~~~~~~~~~~~~~#~..",
	"..~#########~~~##############~~.....................~~##############~~~#########~..",
	"..~~~~~~~~~#~~~#~~~~~~~~~~~~~~~.....................~~~~~~~~~~~~~~~#~~~#~~~~~~~~~..",
	"..~~~~~~~~##~~~##~~~~~~~~~~~~~~.....................~~~~~~~~~~~~~~##~~~##~~~~~~~~..",
	".............................~~.....................~~.............................",
	".............................~~.....................~~.............................",
	".............................~~.....................~~.............................",
	".............................~~.....................~~.............................",
	".............................~~.....................~~.............................",
};

inline uint8_t HallCharClass(char c)
{
	return (c == '#') ? 1 : ((c == '~') ? 2 : ((c == 'X') ? 3 : 0));
}

inline uint8_t TileHallClass(int Tile)
{
	return (Tile == TILE_SOLID || Tile == TILE_NOHOOK) ? 1 : ((Tile == TILE_FREEZE) ? 2 : ((Tile == TILE_DEATH) ? 3 : 0));
}

bool HookableAnchorTile(const CCollision *pCol, int Tx, int Ty)
{
	if(Tx < 0 || Ty < 0 || Tx >= pCol->GetWidth() || Ty >= pCol->GetHeight())
		return false;
	int Idx = Ty * pCol->GetWidth() + Tx;
	int G = pCol->GetTileIndex(Idx);
	if(G != TILE_SOLID)
		return false;
	int F = pCol->GetFrontTileIndex(Idx);
	if(F == TILE_THROUGH_ALL || F == TILE_THROUGH_CUT || F == TILE_THROUGH_DIR)
		return false;
	return true;
}

bool StandableTile(const CCollision *pCol, int Tx, int Ty)
{
	if(Tx < 0 || Ty < 0 || Tx >= pCol->GetWidth() || Ty + 1 >= pCol->GetHeight())
		return false;
	int Idx = Ty * pCol->GetWidth() + Tx;
	int G = pCol->GetTileIndex(Idx);
	int F = pCol->GetFrontTileIndex(Idx);
	if(G == TILE_SOLID || G == TILE_NOHOOK || G == TILE_FREEZE || G == TILE_DFREEZE || G == TILE_DEATH ||
		F == TILE_FREEZE || F == TILE_DFREEZE || F == TILE_DEATH)
		return false;
	int Below = pCol->GetTileIndex((Ty + 1) * pCol->GetWidth() + Tx);
	return Below == TILE_SOLID || Below == TILE_NOHOOK;
}

bool ValidateWbDef(const CCollision *pCol, const SArgonWbDef &Def)
{
	const SArgonWbSide *apSides[2] = {&Def.m_Left, &Def.m_Right};
	for(int si = 0; si < 2; si++)
	{
		if(Def.m_OneSidedRight && si == 0)
			continue;
		const SArgonWbSide &S = *apSides[si];
		for(const auto &Sp : S.m_vSpots)
			if(!StandableTile(pCol, Sp.x, Sp.y))
				return false;
		if(S.m_HasCrossing)
		{
			int GoodAnchors = 0;
			for(const auto &A : S.m_vAnchors)
				if(HookableAnchorTile(pCol, A.x, A.y))
					GoodAnchors++;
			if(GoodAnchors == 0)
				return false;
		}
	}
	return true;
}

void CheckWallRoutes(const CCollision *pCol, SArgonWbDef &Def)
{
	auto CheckSide = [&](SArgonWbSide &S) {
		if(!S.m_Wall.m_Valid)
			return;
		bool AnyHook = false;
		for(const auto &A : S.m_Wall.m_vAnchors)
		{
			if(HookableAnchorTile(pCol, A.x, A.y))
			{
				AnyHook = true;
				break;
			}
		}
		if(!AnyHook || S.m_Wall.m_vShelf.empty() || S.m_Wall.m_vRoom.empty())
			S.m_Wall.m_Valid = false;
	};
	CheckSide(Def.m_Left);
	CheckSide(Def.m_Right);
}
} // namespace

// ============================================================================
// CArgonMlp (1-to-1 port of ddnet-ai/src/nn/mlp.ts)
// ============================================================================

bool CArgonMlp::LoadFromJsonFile(const char *pPath)
{
	std::ifstream File(pPath, std::ios::in | std::ios::binary);
	if(!File.is_open())
		return false;

	std::string Raw((std::istreambuf_iterator<char>(File)), std::istreambuf_iterator<char>());
	if(Raw.empty())
		return false;

	auto FindAfter = [&](const char *pKey, size_t StartPos) -> size_t {
		size_t Pos = Raw.find(pKey, StartPos);
		if(Pos == std::string::npos)
			return std::string::npos;
		Pos += std::strlen(pKey);
		while(Pos < Raw.size() && (Raw[Pos] == ' ' || Raw[Pos] == '\t' || Raw[Pos] == '\r' || Raw[Pos] == '\n' || Raw[Pos] == ':'))
			Pos++;
		return Pos;
	};

	size_t ShapePos = Raw.find("\"shape\"");
	if(ShapePos == std::string::npos)
		return false;

	size_t InPos = FindAfter("\"inputs\"", ShapePos);
	size_t HidPos = FindAfter("\"hidden\"", ShapePos);
	size_t OutPos = FindAfter("\"outputs\"", ShapePos);
	size_t ParamPos = FindAfter("\"params\"", ShapePos);
	if(InPos == std::string::npos || HidPos == std::string::npos || OutPos == std::string::npos || ParamPos == std::string::npos)
		return false;

	int Inputs = std::atoi(Raw.c_str() + InPos);
	int Outputs = std::atoi(Raw.c_str() + OutPos);
	if(Inputs <= 0 || Outputs <= 0)
		return false;

	std::vector<int> vSizes;
	vSizes.push_back(Inputs);
	if(Raw[HidPos] == '[')
	{
		const char *pCur = Raw.c_str() + HidPos + 1;
		while(*pCur && *pCur != ']')
		{
			while(*pCur && (*pCur == ' ' || *pCur == ',' || *pCur == '\t' || *pCur == '\r' || *pCur == '\n'))
				pCur++;
			if(*pCur == ']' || !*pCur)
				break;
			char *pEnd = nullptr;
			long Val = std::strtol(pCur, &pEnd, 10);
			if(pEnd == pCur)
				break;
			if(Val > 0)
				vSizes.push_back((int)Val);
			pCur = pEnd;
		}
	}
	vSizes.push_back(Outputs);

	int Expected = 0;
	std::vector<SLayer> vLayers;
	for(size_t i = 0; i + 1 < vSizes.size(); i++)
	{
		SLayer L;
		L.m_In = vSizes[i];
		L.m_Out = vSizes[i + 1];
		L.m_WOffset = Expected;
		Expected += L.m_In * L.m_Out;
		L.m_BOffset = Expected;
		Expected += L.m_Out;
		vLayers.push_back(L);
	}

	if(Raw[ParamPos] != '[')
		return false;

	std::vector<float> vParams;
	vParams.reserve((size_t)Expected);
	const char *pCur = Raw.c_str() + ParamPos + 1;
	while(*pCur && *pCur != ']')
	{
		while(*pCur && (*pCur == ' ' || *pCur == ',' || *pCur == '\t' || *pCur == '\r' || *pCur == '\n'))
			pCur++;
		if(*pCur == ']' || !*pCur)
			break;
		char *pEnd = nullptr;
		double Val = std::strtod(pCur, &pEnd);
		if(pEnd == pCur)
			break;
		vParams.push_back((float)Val);
		pCur = pEnd;
	}

	if((int)vParams.size() != Expected)
		return false;

	m_Inputs = Inputs;
	m_Outputs = Outputs;
	m_vLayers = std::move(vLayers);
	m_vParams = std::move(vParams);
	m_vScratch.clear();
	for(size_t i = 1; i < vSizes.size(); i++)
		m_vScratch.emplace_back((size_t)vSizes[i], 0.0f);
	m_Loaded = true;
	return true;
}

void CArgonMlp::Forward(const float *pInput, float *pOutput) const
{
	if(!m_Loaded || m_vLayers.empty())
		return;

	const float *pAct = pInput;
	const size_t LastIdx = m_vLayers.size() - 1;
	const float *pP = m_vParams.data();

	for(size_t li = 0; li <= LastIdx; li++)
	{
		const SLayer &L = m_vLayers[li];
		const bool IsLast = (li == LastIdx);
		float *pDst = IsLast ? pOutput : m_vScratch[li].data();

		for(int j = 0; j < L.m_Out; j++)
		{
			float Sum = pP[L.m_BOffset + j];
			const float *pRow = pP + L.m_WOffset + j * L.m_In;
			int i = 0;
			for(; i + 4 <= L.m_In; i += 4)
			{
				Sum += pRow[i] * pAct[i] + pRow[i + 1] * pAct[i + 1] + pRow[i + 2] * pAct[i + 2] + pRow[i + 3] * pAct[i + 3];
			}
			for(; i < L.m_In; i++)
				Sum += pRow[i] * pAct[i];
			pDst[j] = IsLast ? Sum : std::tanh(Sum);
		}
		pAct = pDst;
	}
}

// ============================================================================
// CArgonDdnetAiPlanner
// ============================================================================

uint32_t CArgonDdnetAiPlanner::SRng::NextU32()
{
	uint32_t x = m_State;
	x ^= x << 13;
	x ^= x >> 17;
	x ^= x << 5;
	m_State = x ? x : 0x9E3779B9u;
	return m_State;
}

float CArgonDdnetAiPlanner::SRng::NextFloat()
{
	return (float)(NextU32() & 0x00FFFFFFu) / 16777216.0f;
}

float CArgonDdnetAiPlanner::SRng::NextGaussian()
{
	float u1 = std::max(1e-7f, NextFloat());
	float u2 = NextFloat();
	return std::sqrt(-2.0f * std::log(u1)) * std::cos(2.0f * PI_F * u2);
}

CArgonDdnetAiPlanner::CArgonDdnetAiPlanner()
{
	Reset();
}

void CArgonDdnetAiPlanner::InitModel()
{
	if(m_OpponentDirNet.IsLoaded())
		return;

	std::string ExeDir = GetExeDir();
	const std::string aCandidates[] = {
		ExeDir + "\\opponent.json",
		ExeDir + "\\data\\opponent.json",
		"opponent.json",
		"data\\opponent.json",
		"C:\\Users\\stass\\mybots\\ddnet-ai\\opponent.json",
	};

	for(const auto &Path : aCandidates)
	{
		if(m_OpponentDirNet.LoadFromJsonFile(Path.c_str()))
		{
			if(m_OpponentDirNet.Inputs() == CArgonMlp::OPP_IN_SIZE)
				break;
		}
	}
}

void CArgonDdnetAiPlanner::DetectWayblock(const CCollision *pCol, const char *pMapName)
{
	m_Wb = SArgonWbDef{};
	m_AutoWbSide = 0;
	if(!pCol || pCol->GetWidth() <= 0 || pCol->GetHeight() <= 0)
		return;

	const int W = pCol->GetWidth();
	const int H = pCol->GetHeight();
	std::string Lower = ToLowerStr(pMapName);

	// 1. Fast named exact-size checks (exact wayblock.ts:697-707)
	if(W == 387 && H == 250 && Lower == "copy love box")
	{
		SArgonWbDef Cand = BuildCopyLoveBoxDef(0, 0, 0, false, "Copy Love Box");
		if(ValidateWbDef(pCol, Cand))
		{
			m_Wb = std::move(Cand);
			return;
		}
	}
	if(W == 600 && H == 600 && Lower == "copy love box jonitee")
	{
		SArgonWbDef Cand = BuildCopyLoveBoxDef(182, 182, 212, false, "Copy Love Box JoniTee");
		if(ValidateWbDef(pCol, Cand))
		{
			m_Wb = std::move(Cand);
			return;
		}
	}
	if(W == 650 && H == 400 && Lower == "copy the box tf")
	{
		SArgonWbDef Cand = BuildCopyLoveBoxDef(175, 177, 28, false, "Copy The Box TF");
		if(ValidateWbDef(pCol, Cand))
		{
			m_Wb = std::move(Cand);
			return;
		}
	}

	// 2. Exact HALL_CORE tile pattern matching (1-to-1 wayblock.ts findHallOffset / findHallSides / findHallHalves / find2s)
	// Finds exact (dx, dy) on ALL 30+ Copy Love Box variants (LS, OG, VS, 2s, JoniTee, FDM, IN, Kube, Kotya, 291x213, 600x600, etc.)!
	if(W >= 29 && H >= HALL_H)
	{
		std::vector<uint8_t> vGrid((size_t)(W * H));
		for(int i = 0; i < W * H; i++)
			vGrid[i] = TileHallClass(pCol->GetTileIndex(i));

		auto BuildPattern = [&](int Col0, int Col1, int NonAirMod, int AirMod, std::vector<uint8_t> &vCls, std::vector<int> &vOff, std::vector<uint8_t> &vSc) {
			int Pw = Col1 - Col0 + 1;
			vCls.resize((size_t)(Pw * HALL_H));
			vOff.clear();
			vSc.clear();
			int NonAir = 0, Air = 0;
			for(int y = 0; y < HALL_H; y++)
			{
				for(int x = 0; x < Pw; x++)
				{
					uint8_t c = HallCharClass(s_apHallCore[y][Col0 + x]);
					vCls[y * Pw + x] = c;
					if(c != 0)
					{
						if((NonAir++ % NonAirMod) == 0)
						{
							vOff.push_back(y * W + x);
							vSc.push_back(c);
						}
					}
					else if((Air++ % AirMod) == 0)
					{
						vOff.push_back(y * W + x);
						vSc.push_back(c);
					}
				}
			}
		};

		auto MatchAt = [&](int Ox, int Oy, int Pw, const std::vector<uint8_t> &vCls, const std::vector<int> &vOff, const std::vector<uint8_t> &vSc, int SampleLimit, int Limit) -> int {
			int Base = Oy * W + Ox;
			int Mis = 0;
			for(size_t k = 0; k < vOff.size() && Mis <= SampleLimit; k++)
				if(vGrid[Base + vOff[k]] != vSc[k])
					Mis++;
			if(Mis > SampleLimit)
				return -1;
			Mis = 0;
			for(int y = 0; y < HALL_H && Mis <= Limit; y++)
			{
				const uint8_t *pG = &vGrid[Base + y * W];
				const uint8_t *pC = &vCls[y * Pw];
				for(int x = 0; x < Pw; x++)
					if(pG[x] != pC[x])
						Mis++;
			}
			return (Mis <= Limit) ? Mis : -1;
		};

		// 2a. Whole hall match (HALL_MATCH = 0.95)
		if(W >= HALL_W)
		{
			std::vector<uint8_t> vCls, vSc;
			std::vector<int> vOff;
			BuildPattern(0, HALL_W - 1, 25, 150, vCls, vOff, vSc);
			int SampleLimit = (int)std::floor((double)vSc.size() * 0.20 + 1e-9);
			int BestMis = (int)std::floor((double)(HALL_W * HALL_H) * 0.05 + 1e-9) + 1;
			int BestDx = 0, BestDy = 0;
			bool Found = false;
			for(int oy = 0; oy + HALL_H <= H; oy++)
			{
				for(int ox = 0; ox + HALL_W <= W; ox++)
				{
					int Mis = MatchAt(ox, oy, HALL_W, vCls, vOff, vSc, SampleLimit, BestMis - 1);
					if(Mis >= 0)
					{
						BestMis = Mis;
						BestDx = ox - HALL_X0;
						BestDy = oy - HALL_Y0;
						Found = true;
					}
				}
			}
			if(Found)
			{
				SArgonWbDef Cand = BuildCopyLoveBoxDef(BestDx, BestDx, BestDy, false, "Copy Love Box (auto)");
				if(ValidateWbDef(pCol, Cand))
				{
					m_Wb = std::move(Cand);
					return;
				}
			}
		}

		// 2b. Right-side scan -> both sides match (Mega/FDM/Kube) OR Copy Love Box 2s (one-sided right)!
		{
			std::vector<uint8_t> vRCls, vRSc, vLCls, vLSc;
			std::vector<int> vROff, vLOff;
			constexpr int RCol0 = 54, RCol1 = 82, RW = 29;
			constexpr int LCol0 = 0, LCol1 = 28, LW = 29;
			BuildPattern(RCol0, RCol1, 10, 60, vRCls, vROff, vRSc);
			BuildPattern(LCol0, LCol1, 10, 60, vLCls, vLOff, vLSc);
			int RSampleLim = (int)std::floor((double)vRSc.size() * 0.20 + 1e-9);
			int RLim = (int)std::floor((double)(RW * HALL_H) * 0.05 + 1e-9);
			int LSampleLim = (int)std::floor((double)vLSc.size() * 0.20 + 1e-9);
			int LLim = (int)std::floor((double)(LW * HALL_H) * 0.05 + 1e-9);

			struct SRightHit { int m_Dx; int m_Dy; int m_Mis; };
			std::vector<SRightHit> vRights;
			for(int oy = 0; oy + HALL_H <= H; oy++)
			{
				for(int ox = 0; ox + RW <= W; ox++)
				{
					int Mis = MatchAt(ox, oy, RW, vRCls, vROff, vRSc, RSampleLim, RLim);
					if(Mis >= 0)
						vRights.push_back({ox - (HALL_X0 + RCol0), oy - HALL_Y0, Mis});
				}
			}
			std::sort(vRights.begin(), vRights.end(), [](const SRightHit &A, const SRightHit &B) { return A.m_Mis < B.m_Mis; });

			// Try matching both left & right sides (e.g., FDM, Kube, Mega)
			for(const auto &Rh : vRights)
			{
				int Lx = HALL_X0 + LCol0 + Rh.m_Dx;
				int Ly = HALL_Y0 + Rh.m_Dy;
				if(Lx < 0 || Ly < 0 || Lx + LW > W || Ly + HALL_H > H)
					continue;
				int LMis = MatchAt(Lx, Ly, LW, vLCls, vLOff, vLSc, LSampleLim, LLim);
				if(LMis >= 0)
				{
					SArgonWbDef Cand = BuildCopyLoveBoxDef(Rh.m_Dx, Rh.m_Dx, Rh.m_Dy, false, "Copy Love Box (sides)");
					if(ValidateWbDef(pCol, Cand))
					{
						m_Wb = std::move(Cand);
						return;
					}
				}
			}

			// Try split halves (Copy Love Box VS: dxL = dx - 1, dxR = dx + 1)
			if(W >= 41)
			{
				std::vector<uint8_t> vHLCls, vHLSc, vHRCls, vHRSc;
				std::vector<int> vHLOff, vHROff;
				BuildPattern(0, 40, 10, 60, vHLCls, vHLOff, vHLSc);
				BuildPattern(42, 82, 10, 60, vHRCls, vHROff, vHRSc);
				int HLSample = (int)std::floor((double)vHLSc.size() * 0.20 + 1e-9);
				int HLLim = (int)std::floor((double)(41 * HALL_H) * 0.06 + 1e-9);
				int HRSample = (int)std::floor((double)vHRSc.size() * 0.20 + 1e-9);
				int HRLim = (int)std::floor((double)(41 * HALL_H) * 0.06 + 1e-9);
				for(const auto &Rh : vRights)
				{
					int Oy = HALL_Y0 + Rh.m_Dy;
					if(Oy < 0 || Oy + HALL_H > H)
						continue;
					int Rx = HALL_X0 + 42 + Rh.m_Dx;
					if(Rx < 0 || Rx + 41 > W)
						continue;
					if(MatchAt(Rx, Oy, 41, vHRCls, vHROff, vHRSc, HRSample, HRLim) < 0)
						continue;
					for(int d : {-2, -1, 1, 2})
					{
						int DxL = Rh.m_Dx - d;
						int Lx = HALL_X0 + DxL;
						if(Lx < 0 || Lx + 41 > W)
							continue;
						if(MatchAt(Lx, Oy, 41, vHLCls, vHLOff, vHLSc, HLSample, HLLim) >= 0)
						{
							SArgonWbDef Cand = BuildCopyLoveBoxDef(DxL, Rh.m_Dx, Rh.m_Dy, false, "Copy Love Box (split)");
							if(ValidateWbDef(pCol, Cand))
							{
								CheckWallRoutes(pCol, Cand);
								m_Wb = std::move(Cand);
								return;
							}
						}
					}
				}
			}

			// Try Copy Love Box 2s (one-sided right hall with freeze tube at {129..131, 51..60})
			for(const auto &Rh : vRights)
			{
				int Dx = Rh.m_Dx;
				int Dy = Rh.m_Dy - 10;
				SArgonTileBox Tube = ShiftBox({129, 51, 131, 60}, Dx, Dy);
				if(Tube.m_X0 < 0 || Tube.m_Y0 < 0 || Tube.m_X1 >= W || Tube.m_Y1 >= H)
					continue;
				bool AllFreeze = true;
				for(int y = Tube.m_Y0; y <= Tube.m_Y1 && AllFreeze; y++)
					for(int x = Tube.m_X0; x <= Tube.m_X1 && AllFreeze; x++)
						AllFreeze = IsFreezePos(pCol, vec2((float)x * TILE_PX + 16.0f, (float)y * TILE_PX + 16.0f));
				if(!AllFreeze)
					continue;
				SArgonWbDef Cand = BuildCopyLoveBox2sDef(Dx, Dy, "Copy Love Box 2s (auto)");
				if(ValidateWbDef(pCol, Cand))
				{
					CheckWallRoutes(pCol, Cand);
					m_Wb = std::move(Cand);
					return;
				}
			}
		}
	}

	// 3. Generic fallback for non-Copy-Love-Box maps
	int MidX = W / 2;
	int MidY = H / 2;
	m_Wb.m_Valid = true;
	m_Wb.m_Name = "Generic Arena";
	SArgonTileBox LeftBox = {std::max(2, MidX - 45), std::max(2, MidY - 25), std::max(4, MidX - 4), std::min(H - 3, MidY + 25)};
	SArgonTileBox RightBox = {std::min(W - 5, MidX + 4), std::max(2, MidY - 25), std::min(W - 3, MidX + 45), std::min(H - 3, MidY + 25)};
	m_Wb.m_Left.m_vZone = {LeftBox};
	m_Wb.m_Left.m_vLeash = {GrowBox(LeftBox, 4)};
	m_Wb.m_Left.m_vSpots = {ivec2((LeftBox.m_X0 + LeftBox.m_X1) / 2, MidY)};
	m_Wb.m_Left.m_Watch = ivec2(LeftBox.m_X1, MidY);
	m_Wb.m_Left.m_Toward = -1;

	m_Wb.m_Right.m_vZone = {RightBox};
	m_Wb.m_Right.m_vLeash = {GrowBox(RightBox, 4)};
	m_Wb.m_Right.m_vSpots = {ivec2((RightBox.m_X0 + RightBox.m_X1) / 2, MidY)};
	m_Wb.m_Right.m_Watch = ivec2(RightBox.m_X0, MidY);
	m_Wb.m_Right.m_Toward = 1;
}

void CArgonDdnetAiPlanner::SetCustomWbSpot(int Side, vec2 Pos)
{
	int Tx = (int)std::floor(Pos.x / TILE_PX);
	int Ty = (int)std::floor(Pos.y / TILE_PX);
	m_Wb.m_Valid = true;
	SArgonWbSide &S = (Side > 0) ? m_Wb.m_Right : m_Wb.m_Left;
	SArgonTileBox Zone = {Tx - 14, Ty - 10, Tx + 14, Ty + 10};
	S.m_vZone = {Zone};
	S.m_vApproach.clear();
	S.m_vLeash = {GrowBox(Zone, WB_LEASH_TILES)};
	S.m_vSpots = {ivec2(Tx, Ty)};
	S.m_Watch = ivec2(Tx + (Side > 0 ? -4 : 4), Ty);
	S.m_HasCrossing = false;
	S.m_Toward = (Side > 0) ? 1 : -1;
}

bool CArgonDdnetAiPlanner::IsInWbZone(int Side, vec2 Pos) const
{
	if(!m_Wb.m_Valid)
		return false;
	int Tx = (int)std::floor(Pos.x / TILE_PX);
	int Ty = (int)std::floor(Pos.y / TILE_PX);
	const SArgonWbSide &S = GetWbSide(Side);
	return InAnyBox(S.m_vZone, Tx, Ty) || InAnyBox(S.m_vApproach, Tx, Ty);
}

bool CArgonDdnetAiPlanner::IsInWbHall(int Side, vec2 Pos) const
{
	if(!m_Wb.m_Valid)
		return false;
	int Tx = (int)std::floor(Pos.x / TILE_PX);
	int Ty = (int)std::floor(Pos.y / TILE_PX);
	const SArgonWbSide &S = GetWbSide(Side);
	for(const auto &B : S.m_vZone)
		if(GrowBox(B, WB_LEASH_TILES).Contains(Tx, Ty))
			return true;
	return false;
}

bool CArgonDdnetAiPlanner::IsInWbLeash(int Side, vec2 Pos) const
{
	if(!m_Wb.m_Valid)
		return false;
	int Tx = (int)std::floor(Pos.x / TILE_PX);
	int Ty = (int)std::floor(Pos.y / TILE_PX);
	if(InAnyBox(m_Wb.m_vAvoid, Tx, Ty))
		return false;
	return InAnyBox(GetWbSide(Side).m_vLeash, Tx, Ty);
}

bool CArgonDdnetAiPlanner::IsInAvoidBox(vec2 Pos) const
{
	if(!m_Wb.m_Valid || m_Wb.m_vAvoid.empty())
		return false;
	return InAnyBox(m_Wb.m_vAvoid, (int)std::floor(Pos.x / TILE_PX), (int)std::floor(Pos.y / TILE_PX));
}

bool CArgonDdnetAiPlanner::IsInTransitZone(vec2 Pos) const
{
	if(!m_Wb.m_Valid)
		return false;
	int Tx = (int)std::floor(Pos.x / TILE_PX);
	int Ty = (int)std::floor(Pos.y / TILE_PX);
	// Never treat the actual WB combat halls as transit!
	if(InAnyBox(m_Wb.m_Left.m_vZone, Tx, Ty) || InAnyBox(m_Wb.m_Right.m_vZone, Tx, Ty))
		return false;
	// Include spawn room AND the vertical drop from spawn into the upper chamber (bridges y=25..28)
	for(const auto &B : m_Wb.m_vAvoid)
	{
		if(Tx >= B.m_X0 && Tx <= B.m_X1 && Ty >= B.m_Y0 && Ty <= B.m_Y1 + 8)
			return true;
	}
	auto InSideTransit = [&](const SArgonWbSide &S) -> bool {
		if(!S.m_HasCrossing)
			return false;
		if(InAnyBox(S.m_vFrom, Tx, Ty) || InAnyBox(S.m_vLanding, Tx, Ty) || InAnyBox(S.m_vExit, Tx, Ty))
			return true;
		if(S.m_Wall.m_Valid && (InAnyBox(S.m_Wall.m_vRoom, Tx, Ty) || InAnyBox(S.m_Wall.m_vShelf, Tx, Ty)))
			return true;
		// Include the freeze bar & drop chute immediately below exit passage (strictly above m_vZone)
		for(const auto &B : S.m_vExit)
		{
			if(Tx >= B.m_X0 - 2 && Tx <= B.m_X1 + 2 && Ty >= B.m_Y0 - 2 && Ty <= B.m_Y1 + 2)
				return true;
		}
		return false;
	};
	return InSideTransit(m_Wb.m_Left) || InSideTransit(m_Wb.m_Right);
}

SArgonWbGuardGeom CArgonDdnetAiPlanner::GetWbGuardGeom(int Side) const
{
	SArgonWbGuardGeom G;
	if(!m_Wb.m_Valid)
		return G;
	const SArgonWbSide &Sd = GetWbSide(Side);
	const int Sign = (m_Wb.m_OneSidedRight || Side > 0) ? -1 : 1;
	auto X = [&](int x) { return Sd.m_Watch.x + Sign * (x - 89); };
	auto Y = [&](int y) { return Sd.m_Watch.y + (y - 79); };
	auto Box = [&](int x0, int y0, int x1, int y1) -> SArgonTileBox {
		int ax = X(x0), bx = X(x1);
		return {std::min(ax, bx), Y(y0), std::max(ax, bx), Y(y1)};
	};
	G.m_Shelf = Box(92, 81, 104, 84);
	G.m_Column = Box(93, 68, 104, 80);
	G.m_Landing = Box(85, 76, 92, 79);
	G.m_Foot = Box(85, 66, 92, 78);
	G.m_Passage = Box(85, 41, 92, 65);
	G.m_Corridor = Box(73, 70, 77, 88);
	G.m_Job = ivec2(X(91), Y(79));
	G.m_StepOff = ivec2(X(86), Y(79));
	return G;
}

int CArgonDdnetAiPlanner::PickAutoWbSide(int LeftCount, int RightCount, vec2 SelfPos)
{
	if(!m_Wb.m_Valid)
		return -1;
	if(m_Wb.m_OneSidedRight)
		return 1;
	if(m_AutoWbSide == 0)
	{
		if(LeftCount < RightCount)
			m_AutoWbSide = -1;
		else if(RightCount < LeftCount)
			m_AutoWbSide = 1;
		else
		{
			vec2 LSpot = !m_Wb.m_Left.m_vSpots.empty() ? TileCenter(m_Wb.m_Left.m_vSpots[0]) : SelfPos;
			vec2 RSpot = !m_Wb.m_Right.m_vSpots.empty() ? TileCenter(m_Wb.m_Right.m_vSpots[0]) : SelfPos;
			m_AutoWbSide = (distance(SelfPos, LSpot) <= distance(SelfPos, RSpot)) ? -1 : 1;
		}
	}
	return m_AutoWbSide;
}

void CArgonDdnetAiPlanner::OnMapLoad(const CCollision *pCollision, const char *pMapName)
{
	m_pCachedCollision = nullptr;
	m_pMemoCollision = nullptr;
	for(auto &E : m_aThawMemo)
		E = SThawMemoEntry{};
	for(auto &E : m_aLaunchMemo)
		E = SLaunchMemoEntry{};
	m_FieldW = 0;
	m_FieldH = 0;
	m_vHazardDist.clear();
	m_vUnfreezeDist.clear();
	m_vCeilingDist.clear();
	m_vTravelDist.clear();
	m_vFreezeMemory.clear();
	m_TravelGoalTile = ivec2(-1, -1);
	Reset();
	if(pCollision && pCollision->GetWidth() > 0 && pCollision->GetHeight() > 0)
	{
		BuildFields(pCollision);
		m_vFreezeMemory.assign((size_t)(pCollision->GetWidth() * pCollision->GetHeight()), 0);
		m_vFreezeCtxMemory.clear();
		DetectWayblock(pCollision, pMapName);
	}
}

bool CArgonDdnetAiPlanner::IsNearFreeze(const CCollision *pCollision, vec2 Pos) const
{
	if(!pCollision)
		return false;
	for(int oy = -2; oy <= 2; oy++)
	{
		for(int ox = -2; ox <= 2; ox++)
		{
			if(IsHazardPos(pCollision, vec2(Pos.x + (float)ox * TILE_PX, Pos.y + (float)oy * TILE_PX)))
				return true;
		}
	}
	return false;
}

void CArgonDdnetAiPlanner::NoteSelfFrozen(vec2 Pos, vec2 Vel)
{
	if(m_FieldW <= 0 || m_FieldH <= 0 || (int)m_vFreezeMemory.size() != m_FieldW * m_FieldH)
		return;
	int Tx = std::clamp((int)std::floor(Pos.x / TILE_PX), 0, m_FieldW - 1);
	int Ty = std::clamp((int)std::floor(Pos.y / TILE_PX), 0, m_FieldH - 1);
	for(int dy = -1; dy <= 1; dy++)
	{
		for(int dx = -1; dx <= 1; dx++)
		{
			int nx = Tx + dx, ny = Ty + dy;
			if(nx < 0 || ny < 0 || nx >= m_FieldW || ny >= m_FieldH)
				continue;
			uint8_t &Cell = m_vFreezeMemory[ny * m_FieldW + nx];
			uint8_t Add = (dx == 0 && dy == 0) ? 2 : 1;
			Cell = (uint8_t)std::min<int>(20, (int)Cell + Add);
		}
	}
	float VL = length(Vel);
	vec2 VDir = (VL > 0.25f) ? (Vel / VL) : vec2(0.0f, 0.0f);
	for(auto &E : m_vFreezeCtxMemory)
	{
		if(std::abs(E.m_Tx - Tx) <= 1 && std::abs(E.m_Ty - Ty) <= 1 && dot(E.m_Dir, VDir) > 0.45f)
		{
			E.m_Count = std::min(20, E.m_Count + 1);
			return;
		}
	}
	if(m_vFreezeCtxMemory.size() >= 128)
		m_vFreezeCtxMemory.erase(m_vFreezeCtxMemory.begin());
	m_vFreezeCtxMemory.push_back({Tx, Ty, VDir, 1});
}

float CArgonDdnetAiPlanner::FreezeMemoryRisk(vec2 Pos) const
{
	if(m_FieldW <= 0 || m_FieldH <= 0 || (int)m_vFreezeMemory.size() != m_FieldW * m_FieldH)
		return 0.0f;
	int Tx = (int)std::floor(Pos.x / TILE_PX);
	int Ty = (int)std::floor(Pos.y / TILE_PX);
	if(Tx < 0 || Ty < 0 || Tx >= m_FieldW || Ty >= m_FieldH)
		return 0.0f;
	uint8_t Cnt = m_vFreezeMemory[Ty * m_FieldW + Tx];
	return std::min(1.0f, (float)Cnt / 6.0f);
}

float CArgonDdnetAiPlanner::FreezeContextSafety(vec2 Pos, vec2 Vel) const
{
	if(m_vFreezeCtxMemory.empty())
		return 0.0f;
	int Tx = (int)std::floor(Pos.x / TILE_PX);
	int Ty = (int)std::floor(Pos.y / TILE_PX);
	float VL = length(Vel);
	vec2 VDir = (VL > 0.25f) ? (Vel / VL) : vec2(0.0f, 0.0f);
	int BestHits = 0;
	for(const auto &E : m_vFreezeCtxMemory)
	{
		if(std::abs(E.m_Tx - Tx) <= 2 && std::abs(E.m_Ty - Ty) <= 2 && (VL <= 0.25f || dot(E.m_Dir, VDir) > 0.4f))
			BestHits = std::max(BestHits, E.m_Count);
	}
	return std::min(1.0f, (float)BestHits / 4.0f);
}

void CArgonDdnetAiPlanner::ResetCombatOnly()
{
	m_vWarmPlan.clear();
	m_vCarriedPlan.clear();
	m_vCarriedGrid.clear();
	m_CarriedAtTick = -1;
	mem_zero(&m_CommittedInput, sizeof(m_CommittedInput));
	m_CommitLeft = 0;
	m_LastEnemyCid = -1;
	m_LastFrozen = false;
	m_LastDir = 0;
	m_DirSinceTick = -1;
}

void CArgonDdnetAiPlanner::Reset()
{
	ResetCombatOnly();
	m_NavStuckTicks = 0;
	m_NavNoPathTicks = 0;
	m_NavSteps = 0;
	m_NavWantsRespawn = false;
	m_ClimbActive = false;
	m_ClimbStartTick = -1;
	m_CrossingProgram = SCrossingProgram{};
	m_CrossingApproachDir = 0;
	m_CrossingStartTick = -1;
	m_CrossingRanOut = false;
	m_CrossingDirectEmpty = false;
	m_CrossingHops = 0;
	m_RoomDrops = 0;
	m_WallThrown = false;
	m_WallDropped = false;
	m_CrossLapKind = 0;
	m_CrossLapAt = 0;
	m_HasAnnouncedKey = false;
	m_AnnouncedTick = -1;
	m_AnnouncedAim = 0.0f;
	m_KeyedAtTick = -1;
	m_WanderDir = 0;
	m_WanderUntilTick = 0;
	m_WanderJumpUntilTick = 0;
	m_WanderHookUntilTick = 0;
}

bool CArgonDdnetAiPlanner::IsFreezePos(const CCollision *pCol, vec2 Pos) const
{
	int Idx = pCol->GetPureMapIndex(Pos);
	if(Idx < 0 || Idx >= pCol->GetWidth() * pCol->GetHeight())
		return false;
	int G = pCol->GetTileIndex(Idx);
	int F = pCol->GetFrontTileIndex(Idx);
	return G == TILE_FREEZE || G == TILE_DFREEZE || F == TILE_FREEZE || F == TILE_DFREEZE;
}

bool CArgonDdnetAiPlanner::IsDeathPos(const CCollision *pCol, vec2 Pos) const
{
	int Idx = pCol->GetPureMapIndex(Pos);
	if(Idx < 0 || Idx >= pCol->GetWidth() * pCol->GetHeight())
		return false;
	int G = pCol->GetTileIndex(Idx);
	int F = pCol->GetFrontTileIndex(Idx);
	return G == TILE_DEATH || F == TILE_DEATH;
}

bool CArgonDdnetAiPlanner::IsHazardPos(const CCollision *pCol, vec2 Pos) const
{
	return IsFreezePos(pCol, Pos) || IsDeathPos(pCol, Pos);
}

bool CArgonDdnetAiPlanner::IsUnfreezePos(const CCollision *pCol, vec2 Pos) const
{
	int Idx = pCol->GetPureMapIndex(Pos);
	if(Idx < 0 || Idx >= pCol->GetWidth() * pCol->GetHeight())
		return false;
	int G = pCol->GetTileIndex(Idx);
	int F = pCol->GetFrontTileIndex(Idx);
	return G == TILE_UNFREEZE || G == TILE_DUNFREEZE || F == TILE_UNFREEZE || F == TILE_DUNFREEZE;
}

bool CArgonDdnetAiPlanner::IsNoHookPos(const CCollision *pCol, vec2 Pos) const
{
	int Idx = pCol->GetPureMapIndex(Pos);
	if(Idx < 0 || Idx >= pCol->GetWidth() * pCol->GetHeight())
		return false;
	return pCol->GetTileIndex(Idx) == TILE_NOHOOK;
}

bool CArgonDdnetAiPlanner::IsGroundedPos(const CCollision *pCol, vec2 Pos) const
{
	return pCol->CheckPoint(Pos.x + HALF_SIZE, Pos.y + HALF_SIZE + 5.0f) ||
		pCol->CheckPoint(Pos.x - HALF_SIZE, Pos.y + HALF_SIZE + 5.0f);
}

void CArgonDdnetAiPlanner::BuildFields(const CCollision *pCol)
{
	const int W = pCol->GetWidth();
	const int H = pCol->GetHeight();
	if(W <= 0 || H <= 0)
		return;
	if(m_pCachedCollision == pCol && m_FieldW == W && m_FieldH == H && (int)m_vHazardDist.size() == W * H)
		return;

	m_pCachedCollision = pCol;
	m_FieldW = W;
	m_FieldH = H;
	const int N = W * H;

	auto RunBfs = [&](std::vector<int> &vDist, bool UnfreezeMode) {
		vDist.assign((size_t)N, 0x3FFFFFFF);
		std::vector<int> vQueue;
		vQueue.reserve((size_t)N / 4);
		for(int idx = 0; idx < N; idx++)
		{
			int G = pCol->GetTileIndex(idx);
			int F = pCol->GetFrontTileIndex(idx);
			bool Seed = UnfreezeMode
				? (G == TILE_UNFREEZE || G == TILE_DUNFREEZE || F == TILE_UNFREEZE || F == TILE_DUNFREEZE)
				: (G == TILE_FREEZE || G == TILE_DFREEZE || G == TILE_DEATH || F == TILE_FREEZE || F == TILE_DFREEZE || F == TILE_DEATH);
			if(Seed)
			{
				vDist[idx] = 0;
				vQueue.push_back(idx);
			}
		}
		static const int aDx[4] = {1, -1, 0, 0};
		static const int aDy[4] = {0, 0, 1, -1};
		for(size_t qi = 0; qi < vQueue.size(); qi++)
		{
			int idx = vQueue[qi];
			int x = idx % W;
			int y = idx / W;
			int d = vDist[idx];
			if(d >= HAZARD_HORIZON_TILES + 4)
				continue;
			for(int k = 0; k < 4; k++)
			{
				int nx = x + aDx[k];
				int ny = y + aDy[k];
				if(nx < 0 || ny < 0 || nx >= W || ny >= H)
					continue;
				int ni = ny * W + nx;
				int nt = pCol->GetTileIndex(ni);
				if(nt == TILE_SOLID || nt == TILE_NOHOOK)
					continue;
				if(vDist[ni] > d + 1)
				{
					vDist[ni] = d + 1;
					vQueue.push_back(ni);
				}
			}
		}
	};

	RunBfs(m_vHazardDist, false);
	RunBfs(m_vUnfreezeDist, true);

	m_vCeilingDist.assign((size_t)N, CEILING_NONE);
	for(int x = 0; x < W; x++)
	{
		uint8_t Dist = CEILING_NONE;
		for(int y = 0; y < H; y++)
		{
			int idx = y * W + x;
			int G = pCol->GetTileIndex(idx);
			int F = pCol->GetFrontTileIndex(idx);
			if(G == TILE_FREEZE || G == TILE_DFREEZE || G == TILE_DEATH || F == TILE_FREEZE || F == TILE_DFREEZE || F == TILE_DEATH)
				Dist = 0;
			else if(G == TILE_SOLID || G == TILE_NOHOOK)
				Dist = CEILING_NONE;
			else if(Dist != CEILING_NONE && Dist < 254)
				Dist++;
			m_vCeilingDist[idx] = Dist;
		}
	}
}

float CArgonDdnetAiPlanner::HazardNearness(vec2 Pos) const
{
	if(m_FieldW <= 0 || m_FieldH <= 0)
		return 0.0f;
	int tx = (int)std::floor(Pos.x / TILE_PX);
	int ty = (int)std::floor(Pos.y / TILE_PX);
	if(tx < 0 || ty < 0 || tx >= m_FieldW || ty >= m_FieldH)
		return 0.0f;
	int d = m_vHazardDist[ty * m_FieldW + tx];
	if(d >= HAZARD_HORIZON_TILES)
		return 0.0f;
	return (float)(HAZARD_HORIZON_TILES - d) / (float)HAZARD_HORIZON_TILES;
}

float CArgonDdnetAiPlanner::UnfreezeNearness(vec2 Pos) const
{
	if(m_FieldW <= 0 || m_FieldH <= 0)
		return 0.0f;
	int tx = (int)std::floor(Pos.x / TILE_PX);
	int ty = (int)std::floor(Pos.y / TILE_PX);
	if(tx < 0 || ty < 0 || tx >= m_FieldW || ty >= m_FieldH)
		return 0.0f;
	int d = m_vUnfreezeDist[ty * m_FieldW + tx];
	if(d >= HAZARD_HORIZON_TILES)
		return 0.0f;
	return (float)(HAZARD_HORIZON_TILES - d) / (float)HAZARD_HORIZON_TILES;
}

float CArgonDdnetAiPlanner::FreezeGapPx(const CCollision *pCol, vec2 Pos) const
{
	int tx = (int)std::floor(Pos.x / TILE_PX);
	int ty = (int)std::floor(Pos.y / TILE_PX);
	float Best = EDGE_GAP_PX;
	for(int oy = -EDGE_GAP_TILES; oy <= EDGE_GAP_TILES; oy++)
	{
		for(int ox = -EDGE_GAP_TILES; ox <= EDGE_GAP_TILES; ox++)
		{
			float Left = (float)(tx + ox) * TILE_PX;
			float Top = (float)(ty + oy) * TILE_PX;
			if(!IsHazardPos(pCol, vec2(Left + TILE_PX * 0.5f, Top + TILE_PX * 0.5f)))
				continue;
			float dx = std::max({Left - Pos.x, 0.0f, Pos.x - (Left + TILE_PX)});
			float dy = std::max({Top - Pos.y, 0.0f, Pos.y - (Top + TILE_PX)});
			float d = std::hypot(dx, dy);
			if(d < Best)
				Best = d;
		}
	}
	return Best;
}

// ============================================================================
// Map-wide BFS Travel Field + Copy Love Box Tube Crossing & Hook Navigation
// ============================================================================

vec2 CArgonDdnetAiPlanner::ComputeTravelWaypoint(const CCollision *pCol, vec2 FromPos, vec2 GoalPos, bool RespectAvoid, int WbNoRouteSide)
{
	if(!pCol || pCol->GetWidth() <= 0 || pCol->GetHeight() <= 0)
		return GoalPos;

	BuildFields(pCol);
	const int W = m_FieldW;
	const int H = m_FieldH;
	int Gx = std::clamp((int)std::floor(GoalPos.x / TILE_PX), 0, W - 1);
	int Gy = std::clamp((int)std::floor(GoalPos.y / TILE_PX), 0, H - 1);

	// Rebuild BFS travel field only when goal moved >= 2 tiles
	if((int)m_vTravelDist.size() != W * H ||
		std::abs(Gx - m_TravelGoalTile.x) >= 2 ||
		std::abs(Gy - m_TravelGoalTile.y) >= 2 ||
		RespectAvoid != m_TravelRespectAvoid ||
		WbNoRouteSide != m_TravelNoRouteSide)
	{
		m_TravelGoalTile = ivec2(Gx, Gy);
		m_TravelRespectAvoid = RespectAvoid;
		m_TravelNoRouteSide = WbNoRouteSide;
		m_vTravelDist.assign((size_t)(W * H), 0x3FFFFFFF);

		const SArgonWbSide *pNoRouteSide = (WbNoRouteSide != 0 && m_Wb.m_Valid) ? &GetWbSide(WbNoRouteSide) : nullptr;
		std::vector<int> vQ;
		vQ.reserve(4096);
		int StartIdx = Gy * W + Gx;
		m_vTravelDist[StartIdx] = 0;
		vQ.push_back(StartIdx);

		static const int aDx[4] = {1, -1, 0, 0};
		static const int aDy[4] = {0, 0, 1, -1};
		for(size_t qi = 0; qi < vQ.size(); qi++)
		{
			int idx = vQ[qi];
			int d = m_vTravelDist[idx];
			int x = idx % W;
			int y = idx / W;
			for(int k = 0; k < 4; k++)
			{
				int nx = x + aDx[k];
				int ny = y + aDy[k];
				if(nx < 0 || ny < 0 || nx >= W || ny >= H)
					continue;
				int ni = ny * W + nx;
				int nt = pCol->GetTileIndex(ni);
				int nf = pCol->GetFrontTileIndex(ni);
				if(nt == TILE_SOLID || nt == TILE_NOHOOK)
					continue;
				if(nt == TILE_FREEZE || nt == TILE_DFREEZE || nt == TILE_DEATH || nf == TILE_FREEZE || nf == TILE_DFREEZE || nf == TILE_DEATH)
					continue;
				if(RespectAvoid && m_Wb.m_Valid && InAnyBox(m_Wb.m_vAvoid, nx, ny))
					continue;
				if(pNoRouteSide && !pNoRouteSide->m_vNoRoute.empty() && InAnyBox(pNoRouteSide->m_vNoRoute, nx, ny))
					continue;
				if(m_vTravelDist[ni] > d + 1)
				{
					m_vTravelDist[ni] = d + 1;
					vQ.push_back(ni);
				}
			}
		}
	}

	int Cx = std::clamp((int)std::floor(FromPos.x / TILE_PX), 0, W - 1);
	int Cy = std::clamp((int)std::floor(FromPos.y / TILE_PX), 0, H - 1);
	int CurD = m_vTravelDist[Cy * W + Cx];
	if(CurD >= 0x3FFFFFFF)
		return GoalPos;

	// Exact navigate.ts traceRoute (LOOKAHEAD_TILES = 4, straight +4, horiz +2, down +1)
	static const int aDx[4] = {1, -1, 0, 0};
	static const int aDy[4] = {0, 0, 1, -1};
	int LastDx = 0, LastDy = 0;
	for(int step = 0; step < 4 && CurD > 0; step++)
	{
		int BestX = Cx, BestY = Cy, BestScore = -1;
		for(int k = 0; k < 4; k++)
		{
			int nx = Cx + aDx[k];
			int ny = Cy + aDy[k];
			if(nx < 0 || ny < 0 || nx >= W || ny >= H)
				continue;
			int nd = m_vTravelDist[ny * W + nx];
			if(nd >= CurD)
				continue;
			int Score = ((aDx[k] == LastDx && aDy[k] == LastDy) ? 4 : 0) + (aDy[k] == 0 ? 2 : 0) + (aDy[k] > 0 ? 1 : 0);
			if(Score > BestScore)
			{
				BestScore = Score;
				BestX = nx;
				BestY = ny;
			}
		}
		if(BestScore < 0)
			break;
		LastDx = BestX - Cx;
		LastDy = BestY - Cy;
		Cx = BestX;
		Cy = BestY;
		CurD = m_vTravelDist[Cy * W + Cx];
	}

	return vec2((float)Cx * TILE_PX + TILE_PX * 0.5f, (float)Cy * TILE_PX + TILE_PX * 0.5f);
}

bool CArgonDdnetAiPlanner::HasTravelPath(vec2 FromPos) const
{
	if(m_FieldW <= 0 || m_FieldH <= 0 || (int)m_vTravelDist.size() != m_FieldW * m_FieldH)
		return true;
	int Cx = std::clamp((int)std::floor(FromPos.x / TILE_PX), 0, m_FieldW - 1);
	int Cy = std::clamp((int)std::floor(FromPos.y / TILE_PX), 0, m_FieldH - 1);
	return m_vTravelDist[Cy * m_FieldW + Cx] < 0x3FFFFFFF;
}

// Exact physics rollout crossing solver (1-to-1 port of ddnet-ai/src/bot/crossing.ts)
// Simulates FULL freeze/unfreeze physics (150t freeze + thaw), mid-air works()+searchHop(inAir),
// robust lag+nudge checks, direct+landing swings, jumpOff, leadAim, and walkOff drops!
bool CArgonDdnetAiPlanner::StepCrossing(
	CCollision *pCol,
	const CTuningParams &Tuning,
	const CCharacterCore &SelfCore,
	const SArgonWbSide &Side,
	int WbSide,
	int CurrentTick,
	const CNetObj_PlayerInput &PrevInput,
	CNetObj_PlayerInput &OutInput,
	bool SelfFrozen,
	int SelfFreezeTicks,
	vec2 GoalPos)
{
	if(!Side.m_HasCrossing)
		return false;

	const int64_t StartTime = time_get();
	const int64_t BudgetTicks = (time_freq() * 7) / 1000; // Frame-safe crossing slice + laps cursor resume
	bool BudgetHit = false;
	int TriedCount = 0;
	auto OutOfTime = [&]() -> bool {
		if(BudgetHit)
			return true;
		if(TriedCount > 0 && (time_get() - StartTime) > BudgetTicks)
		{
			BudgetHit = true;
			return true;
		}
		return false;
	};

	const int Tx = (int)std::floor(SelfCore.m_Pos.x / TILE_PX);
	const int Ty = (int)std::floor(SelfCore.m_Pos.y / TILE_PX);
	const bool HasGoal = (GoalPos.x != 0.0f || GoalPos.y != 0.0f);

	auto Supported = [&](const CCharacterCore &C) -> bool {
		return pCol->CheckPoint(C.m_Pos.x, C.m_Pos.y + 17.0f) ||
			pCol->CheckPoint(C.m_Pos.x - 14.0f, C.m_Pos.y + 17.0f) ||
			pCol->CheckPoint(C.m_Pos.x + 14.0f, C.m_Pos.y + 17.0f);
	};
	auto InFreezeBox = [&](vec2 P) -> bool {
		static const float aOff[2] = {-14.0f, 14.0f};
		for(float dx : aOff)
			for(float dy : aOff)
				if(IsFreezePos(pCol, P + vec2(dx, dy)))
					return true;
		return false;
	};
	auto NearFreezeBox = [&](vec2 P, float Px) -> bool {
		const float r = 14.0f + Px;
		const float aOff[3] = {-r, 0.0f, r};
		for(float dx : aOff)
			for(float dy : aOff)
				if(IsFreezePos(pCol, P + vec2(dx, dy)))
					return true;
		return false;
	};
	auto NearFreezeAhead = [&](vec2 P, float Px) -> bool {
		const float r = 14.0f + Px;
		const float aDx[2] = {0.0f, (float)Side.m_Toward * r};
		const float aDy[3] = {-r, 0.0f, r};
		for(float dx : aDx)
			for(float dy : aDy)
				if(IsFreezePos(pCol, P + vec2(dx, dy)))
					return true;
		return false;
	};
	auto InChamberFloor = [&](vec2 P) -> bool {
		int cx = (int)std::floor(P.x / TILE_PX);
		int cy = (int)std::floor(P.y / TILE_PX);
		return cx >= Side.m_Chamber.m_X0 && cx <= Side.m_Chamber.m_X1 && cy > Side.m_Chamber.m_Y1;
	};
	auto WalkingOff = [&](const CCharacterCore &C) -> bool {
		return HasGoal && (C.m_Vel.x * (GoalPos.x - C.m_Pos.x) > 0.0f);
	};
	auto ArrivedAt = [&](const CCharacterCore &C, bool Frz) -> bool {
		if(Frz)
			return false;
		int cx = (int)std::floor(C.m_Pos.x / TILE_PX);
		int cy = (int)std::floor(C.m_Pos.y / TILE_PX);
		return (std::fabs(C.m_Vel.x) <= 2.0f || WalkingOff(C)) && Supported(C) && InAnyBox(Side.m_vZone, cx, cy);
	};
	const bool WallActive = Side.m_Wall.m_Valid && !Side.m_Wall.m_vAnchors.empty();
	auto WallStop = [&](const CCharacterCore &C, const std::vector<SArgonTileBox> &vBoxes) -> bool {
		return std::fabs(C.m_Vel.x) <= 1.0f && Supported(C) && !InFreezeBox(C.m_Pos) &&
			InAnyBox(vBoxes, (int)std::floor(C.m_Pos.x / TILE_PX), (int)std::floor(C.m_Pos.y / TILE_PX));
	};
	auto InRoomAt = [&](const CCharacterCore &C, bool Frz) -> bool {
		return WallActive && !Frz && WallStop(C, Side.m_Wall.m_vRoom);
	};
	auto InWallWindowAt = [&](const CCharacterCore &C, bool Frz) -> bool {
		if(!WallActive || Frz || C.m_Vel.y < -1.0f || Supported(C) || C.m_HookState == HOOK_GRABBED)
			return false;
		int cx = (int)std::floor(C.m_Pos.x / TILE_PX);
		int cy = (int)std::floor(C.m_Pos.y / TILE_PX);
		return cy <= Side.m_Wall.m_LastRow && InAnyBox(Side.m_vExit, cx, cy);
	};
	int WallFarX = 0;
	if(WallActive && !Side.m_Wall.m_vRoom.empty())
	{
		WallFarX = (Side.m_Toward < 0) ? Side.m_Wall.m_vRoom[0].m_X1 : Side.m_Wall.m_vRoom[0].m_X0;
		for(const auto &B : Side.m_Wall.m_vRoom)
			WallFarX = (Side.m_Toward < 0) ? std::max(WallFarX, B.m_X1) : std::min(WallFarX, B.m_X0);
	}
	auto WallDone = [&](const CCharacterCore &C, bool Frz, int) -> int {
		if(!WallActive)
			return -1;
		int cx = (int)std::floor(C.m_Pos.x / TILE_PX);
		int cy = (int)std::floor(C.m_Pos.y / TILE_PX);
		int OutDir = -Side.m_Toward;
		int FromCol = (cx - Side.m_Wall.m_vAnchors[0].x) * OutDir;
		if(FromCol < 0 && cy >= Side.m_Wall.m_MissRow)
			return -1;
		if(Frz && FromCol >= -2 && FromCol <= 0 && C.m_Vel.x * (float)OutDir < 1.5f)
			return -1;
		if((cx - WallFarX) * OutDir > 0)
			return -1;
		if(WallStop(C, Side.m_Wall.m_vShelf) || WallStop(C, Side.m_Wall.m_vRoom))
			return 1;
		if(!Frz && std::fabs(C.m_Vel.x) <= 1.0f && Supported(C))
			return -1;
		return 0;
	};
	auto ShelfDone = [&](const CCharacterCore &C, bool Frz, int) -> int {
		if(!WallActive)
			return -1;
		if(WallStop(C, Side.m_Wall.m_vShelf))
			return 1;
		int cx = (int)std::floor(C.m_Pos.x / TILE_PX);
		int cy = (int)std::floor(C.m_Pos.y / TILE_PX);
		if(!Frz && std::fabs(C.m_Vel.x) <= 1.0f && Supported(C) && !InAnyBox(Side.m_Wall.m_vRoom, cx, cy))
			return -1;
		return 0;
	};
	auto InPassageAt = [&](const CCharacterCore &C, bool Frz) -> bool {
		if(Frz)
			return false;
		int cx = (int)std::floor(C.m_Pos.x / TILE_PX);
		int cy = (int)std::floor(C.m_Pos.y / TILE_PX);
		return std::fabs(C.m_Vel.x) <= 3.0f && InAnyBox(Side.m_vExit, cx, cy);
	};
	auto ThroughAt = [&](const CCharacterCore &C, bool Frz) -> bool {
		return ArrivedAt(C, Frz) || InPassageAt(C, Frz);
	};
	auto LandedAt = [&](const CCharacterCore &C, bool Frz) -> bool {
		if(Frz)
			return false;
		int cx = (int)std::floor(C.m_Pos.x / TILE_PX);
		int cy = (int)std::floor(C.m_Pos.y / TILE_PX);
		return std::fabs(C.m_Vel.x) <= 1.0f && Supported(C) && InAnyBox(Side.m_vLanding, cx, cy);
	};
	auto NearFrom = [&](int x, int y) -> bool {
		for(const auto &B : Side.m_vFrom)
			if(x >= B.m_X0 - 2 && x <= B.m_X1 + 2 && y >= B.m_Y0 - 2 && y <= B.m_Y1 + 2)
				return true;
		return false;
	};

	if(m_CrossingProgram.m_Active && m_CrossingProgram.m_Side != WbSide)
	{
		m_CrossingProgram = SCrossingProgram{};
		m_CrossingStartTick = -1;
		m_CrossingApproachDir = 0;
		m_CrossingRanOut = false;
		m_CrossingDirectEmpty = false;
		m_CrossingHops = 0;
		m_RoomDrops = 0;
		m_WallThrown = false;
		m_WallDropped = false;
	}

	// Already inside WB hall & unfrozen -> crossing complete!
	if(ArrivedAt(SelfCore, SelfFrozen))
	{
		m_CrossingProgram = SCrossingProgram{};
		m_CrossingStartTick = -1;
		m_CrossingRanOut = false;
		m_CrossingDirectEmpty = false;
		m_CrossingHops = 0;
		m_RoomDrops = 0;
		m_WallThrown = false;
		m_WallDropped = false;
		return false;
	}

	const bool InFrom = InAnyBox(Side.m_vFrom, Tx, Ty);
	const bool IsNearFrom = NearFrom(Tx, Ty);
	const bool InLanding = InAnyBox(Side.m_vLanding, Tx, Ty);
	const bool InExit = InAnyBox(Side.m_vExit, Tx, Ty);
	const bool InRoomNow = InRoomAt(SelfCore, SelfFrozen);
	const bool InWallWin = InWallWindowAt(SelfCore, SelfFrozen);

	auto MakeProgInput = [&](const SCrossingProgram &P, const CCharacterCore &Cur, int t, bool Frozen, int Lead) -> CNetObj_PlayerInput {
		CNetObj_PlayerInput In = {};
		if(P.m_IsSwing)
		{
			const int RopeFrom = P.m_RopeAt;
			const int RopeTo = P.m_RopeAt + P.m_Hold;
			bool Holding = (t >= RopeFrom && t < RopeTo);
			In.m_Hook = Holding ? 1 : 0;
			In.m_Jump = 0;
			In.m_Direction = (t < RopeFrom)
				? P.m_PreDir
				: ((t < RopeTo + P.m_Push) ? P.m_Dir : ((t < RopeTo + P.m_Push + P.m_Brake) ? -P.m_Dir : 0));
			if(Holding)
			{
				int Ahead = (Side.m_LeadAim && t <= RopeFrom + 1) ? Lead : 0;
				float FromX = Cur.m_Pos.x + Cur.m_Vel.x * (float)Ahead;
				float FromY = Cur.m_Pos.y + Cur.m_Vel.y * (float)Ahead + 0.5f * (float)Tuning.m_Gravity * (float)(Ahead * Ahead);
				vec2 Anchor = TileCenter(P.m_Anchor);
				In.m_TargetX = round_to_int(Anchor.x - FromX);
				In.m_TargetY = round_to_int(Anchor.y - FromY);
				if(In.m_TargetX == 0 && In.m_TargetY == 0)
					In.m_TargetY = -1;
			}
			else
			{
				In.m_TargetX = Side.m_Toward * 300;
				In.m_TargetY = 0;
			}
		}
		else if(P.m_IsRoom)
		{
			bool OnFloor = Supported(Cur);
			In.m_Direction = OnFloor
				? ((t < P.m_Run) ? P.m_Dir : 0)
				: (((Cur.m_Vel.x * (float)P.m_Dir) > P.m_BrakeVx) ? -P.m_Dir : 0);
			In.m_Jump = 0;
			In.m_Hook = 0;
			In.m_TargetX = Side.m_Toward * 300;
			In.m_TargetY = 0;
		}
		else
		{
			int WalkOff = 0;
			if(P.m_IsDrop && Frozen && Supported(Cur) && HasGoal && std::fabs(GoalPos.x - Cur.m_Pos.x) >= TILE_PX)
				WalkOff = (GoalPos.x > Cur.m_Pos.x) ? 1 : -1;
			In.m_Direction = (t < P.m_Run) ? P.m_Dir : WalkOff;
			In.m_Jump = (P.m_JumpAt >= 0 && t >= P.m_JumpAt && t < P.m_JumpAt + P.m_JumpHold) ? 1 : 0;
			In.m_Hook = 0;
			In.m_TargetX = Side.m_Toward * 300;
			In.m_TargetY = 0;
		}
		return In;
	};

	// Full DDNet physics rollout with freeze (150t) + unfreeze + lag/nudge + mid-air t0 support (exact crossing.ts:928-980)
	auto RolloutOnce = [&](const SCrossingProgram &P, int Lag, bool Approaching, int t0, vec2 StartOffset, auto DoneFn, vec2 *pOutEndPos, int *pOutEndTick) -> bool {
		TriedCount++;
		CWorldCore World;
		CTeamsCore Teams;
		Teams.Reset();
		CCharacterCore Core = SelfCore;
		const bool WasHookedPlayer = (SelfCore.HookedPlayer() >= 0);
		Core.m_Pos += StartOffset;
		DetachAndResetSimCore(Core, pCol, &Teams, 0);
		if(WasHookedPlayer)
			Core.m_HookState = HOOK_IDLE;
		Core.SetCoreWorld(&World, pCol, &Teams);
		World.m_apCharacters[0] = &Core;

		int FrzTicks = SelfFrozen ? std::max(1, SelfFreezeTicks) : 0;
		CNetObj_PlayerInput ApproachIn = {};
		ApproachIn.m_Direction = Approaching ? m_CrossingApproachDir : 0;
		ApproachIn.m_TargetX = (Approaching && m_CrossingApproachDir != 0) ? (m_CrossingApproachDir * 300) : (Side.m_Toward * 300);

		const int SimTicks = std::max(Lag + 20, P.m_MaxTicks + Lag - t0);
		for(int t = 0; t < SimTicks; t++)
		{
			bool Frozen = (FrzTicks > 0);
			CNetObj_PlayerInput In = (t < Lag) ? ApproachIn : MakeProgInput(P, Core, t0 + t - Lag, Frozen, Lag);
			if(Frozen)
			{
				Core.m_Input = {};
				Core.m_Input.m_TargetX = In.m_TargetX;
				Core.m_Input.m_TargetY = In.m_TargetY;
			}
			else
			{
				Core.m_Input = In;
			}
			ApplyJumpRules(Core);
			Core.Tick(!Frozen, true);
			Core.Move();

			if(IsDeathPos(pCol, Core.m_Pos))
				return false;
			if(IsFreezePos(pCol, Core.m_Pos))
			{
				FrzTicks = 150;
				Core.m_HookState = HOOK_IDLE;
				Core.SetHookedPlayer(-1);
			}
			else if(IsUnfreezePos(pCol, Core.m_Pos))
			{
				FrzTicks = 0;
			}
			else if(FrzTicks > 0)
			{
				FrzTicks--;
			}

			bool NowFrz = (FrzTicks > 0);
			int Verdict = DoneFn(Core, NowFrz, t);
			if(Verdict < 0)
				return false;
			if(t > Lag + 4 && Verdict > 0)
			{
				if(pOutEndPos)
					*pOutEndPos = Core.m_Pos;
				if(pOutEndTick)
					*pOutEndTick = t;
				return true;
			}

			// Exact crossing.ts:972: fail if stuck lying frozen in chamber floor or stopped inside freeze
			if(t > Lag + 8 && NowFrz && (InChamberFloor(Core.m_Pos) || (length(Core.m_Vel) < 0.3f && InFreezeBox(Core.m_Pos))))
				return false;
			// Exact crossing.ts:974: hops must not touch freeze; mid-air hops also must stay HOP_CLEAR_PX (6px) clear
			if(!P.m_IsSwing && !P.m_IsDrop && t > Lag && (NowFrz || (P.m_InAir && NearFreezeBox(Core.m_Pos, 6.0f))))
				return false;
		}
		return false;
	};

	// Exact crossing.ts:664-685 robust(): lag 0..2 + 4 position nudges (±6px X, ±4px Y)
	auto RolloutRobust = [&](const SCrossingProgram &P, bool Approaching, auto MakeDone) -> bool {
		for(int Lag = 0; Lag <= 2; Lag++)
		{
			if(!RolloutOnce(P, Lag, Approaching, 0, vec2(0.0f, 0.0f), MakeDone(Lag), nullptr, nullptr))
				return false;
		}
		static const vec2 aNudges[4] = {vec2(-6.0f, 0.0f), vec2(6.0f, 0.0f), vec2(0.0f, -4.0f), vec2(0.0f, 4.0f)};
		for(const vec2 &Off : aNudges)
		{
			vec2 Q = SelfCore.m_Pos + Off;
			if(pCol->CheckPoint(Q.x - 14.0f, Q.y - 14.0f) || pCol->CheckPoint(Q.x + 14.0f, Q.y - 14.0f) ||
				pCol->CheckPoint(Q.x - 14.0f, Q.y + 14.0f) || pCol->CheckPoint(Q.x + 14.0f, Q.y + 14.0f))
				continue;
			if(!RolloutOnce(P, 0, Approaching, 0, Off, MakeDone(0), nullptr, nullptr))
				return false;
		}
		return true;
	};

	int ExitTop = 9999;
	for(const auto &B : Side.m_vExit)
		ExitTop = std::min(ExitTop, B.m_Y0);

	auto MakeDirectDone = [&](int RopeLeft) {
		return [&, RopeLeft, ExitTop](int Lag) {
			const int ReleaseAt = Lag + RopeLeft;
			bool Entered = false;
			return [&, ReleaseAt, ExitTop, Entered](const CCharacterCore &C, bool Frz, int rt) mutable -> int {
				if(rt == 0)
					Entered = false;
				int ctx = (int)std::floor(C.m_Pos.x / TILE_PX);
				int cty = (int)std::floor(C.m_Pos.y / TILE_PX);
				if(!Entered)
				{
					if(!Frz && Supported(C) && (InAnyBox(Side.m_vLanding, ctx, cty) || rt > ReleaseAt + 2))
						return -1;
					if(!Frz && InAnyBox(Side.m_vLanding, ctx, cty) && NearFreezeAhead(C.m_Pos, 6.0f))
						return -1;
					if(!InAnyBox(Side.m_vExit, ctx, cty))
					{
						if(rt > ReleaseAt + 50)
							return -1;
						for(const auto &B : Side.m_vExit)
							if((ctx - B.m_X0) * Side.m_Toward > 0 && (ctx - B.m_X1) * Side.m_Toward > 0)
								return -1;
						return 0;
					}
					Entered = true;
				}
				if(Frz || NearFreezeBox(C.m_Pos, 6.0f))
					return -1;
				if(cty > ExitTop + 7)
					return -1;
				return (std::fabs(C.m_Vel.x) <= 3.0f) ? 1 : 0;
			};
		};
	};

	auto ThroughScore = [&](const CCharacterCore &C, bool Frz, int t) -> float {
		if(!ThroughAt(C, Frz))
			return (float)(t + 60);
		return NearFreezeBox(C.m_Pos, 24.0f) ? (float)(t + 120) : (float)t;
	};

	// Exact crossing.ts:910-926 works() + Route 2 searchWall() / searchRoomDrop()
	auto CrossingWorks = [&](const SCrossingProgram &P, int Elapsed) -> bool {
		if(P.m_IsSwing && P.m_IsDirect)
			return RolloutOnce(P, 0, false, Elapsed, vec2(0.0f, 0.0f), MakeDirectDone(P.m_Hold - Elapsed)(0), nullptr, nullptr);
		if(P.m_IsSwing && P.m_IsWall)
			return RolloutOnce(P, 0, false, Elapsed, vec2(0.0f, 0.0f), WallDone, nullptr, nullptr);
		if(P.m_IsRoom)
			return RolloutOnce(P, 0, false, Elapsed, vec2(0.0f, 0.0f), ShelfDone, nullptr, nullptr);
		return RolloutOnce(P, 0, false, Elapsed, vec2(0.0f, 0.0f), [&](const CCharacterCore &C, bool Frz, int) -> int {
			return (P.m_IsDrop ? ArrivedAt(C, Frz) : (ThroughAt(C, Frz) || LandedAt(C, Frz))) ? 1 : 0;
		}, nullptr, nullptr);
	};

	// Exact crossing.ts:881-898 searchWall() (Route 2 through wall anchors -> open room / WB shelf)
	auto SearchWall = [&](SCrossingProgram &OutProg) -> bool {
		if(!WallActive)
			return false;
		static const int aWallHolds[3] = {8, 12, 18};
		static const int aWallSteer[3][2] = {{1, 0}, {1, 20}, {0, 0}};
		static const int aWallDrifts[5] = {0, 2, 4, 6, 8};
		const int OutDir = -Side.m_Toward;
		std::vector<SCrossingProgram> vList;
		vList.reserve(96);
		for(const ivec2 &Anchor : Side.m_Wall.m_vAnchors)
		{
			float Reach = distance(SelfCore.m_Pos, TileCenter(Anchor));
			for(int RopeAt : aWallDrifts)
			{
				if(Reach > HOOK_LENGTH + (3 + RopeAt) * 20.0f + 6.0f)
					continue;
				for(int Hold : aWallHolds)
				{
					for(int si = 0; si < 3; si++)
					{
						SCrossingProgram P;
						P.m_Active = true;
						P.m_IsSwing = true;
						P.m_IsWall = true;
						P.m_Side = WbSide;
						P.m_StartTick = CurrentTick;
						P.m_Anchor = Anchor;
						P.m_Hold = Hold;
						P.m_RopeAt = RopeAt;
						P.m_PreDir = (RopeAt > 0) ? -OutDir : 0;
						P.m_Dir = aWallSteer[si][0] * OutDir;
						P.m_Push = aWallSteer[si][1];
						P.m_Brake = 0;
						P.m_MaxTicks = RopeAt + Hold + 140;
						vList.push_back(P);
					}
				}
			}
		}
		auto MakeWallDone = [&](int) { return WallDone; };
		const int ResumeAt = (m_CrossLapKind == 7) ? m_CrossLapAt : 0;
		const int Count = (int)vList.size();
		for(int i = (ResumeAt < Count ? ResumeAt : 0); i < Count; i++)
		{
			if(OutOfTime())
			{
				m_CrossLapKind = 7;
				m_CrossLapAt = i;
				return false;
			}
			if(RolloutRobust(vList[i], false, MakeWallDone))
			{
				m_CrossLapKind = 0;
				m_CrossLapAt = 0;
				OutProg = vList[i];
				return true;
			}
		}
		if(m_CrossLapKind == 7)
		{
			m_CrossLapKind = 0;
			m_CrossLapAt = 0;
		}
		return false;
	};

	// Exact crossing.ts:900-908 searchRoomDrop() (drop from room under chamber -> WB shelf)
	auto SearchRoomDrop = [&](SCrossingProgram &OutProg) -> bool {
		if(!WallActive)
			return false;
		static const float aBrakeVx[3] = {1e9f, 4.0f, 1.5f};
		static const int aRoomRuns[5] = {6, 12, 24, 48, 80};
		std::vector<SCrossingProgram> vList;
		vList.reserve(16);
		for(float Bvx : aBrakeVx)
		{
			for(int Run : aRoomRuns)
			{
				SCrossingProgram P;
				P.m_Active = true;
				P.m_IsDrop = true;
				P.m_IsRoom = true;
				P.m_Side = WbSide;
				P.m_StartTick = CurrentTick;
				P.m_Dir = Side.m_Toward;
				P.m_Run = Run;
				P.m_BrakeVx = Bvx;
				P.m_MaxTicks = 260;
				vList.push_back(P);
			}
		}
		auto MakeShelfDone = [&](int) { return ShelfDone; };
		const int ResumeAt = (m_CrossLapKind == 8) ? m_CrossLapAt : 0;
		const int Count = (int)vList.size();
		for(int i = (ResumeAt < Count ? ResumeAt : 0); i < Count; i++)
		{
			if(OutOfTime())
			{
				m_CrossLapKind = 8;
				m_CrossLapAt = i;
				return false;
			}
			if(RolloutRobust(vList[i], false, MakeShelfDone))
			{
				m_CrossLapKind = 0;
				m_CrossLapAt = 0;
				OutProg = vList[i];
				return true;
			}
		}
		if(m_CrossLapKind == 8)
		{
			m_CrossLapKind = 0;
			m_CrossLapAt = 0;
		}
		return false;
	};

	// Exact crossing.ts:813-838 searchHop(inAir)
	auto SearchHop = [&](bool InAir, SCrossingProgram &OutProg) -> bool {
		static const int aAirRuns[4] = {4, 10, 20, 40};
		static const int aAirJumps[3] = {-1, 0, 3};
		static const int aHopRuns[3] = {10, 20, 40};
		static const int aHopJumps[7] = {0, 2, 4, 6, 8, 10, 14};
		static const int aJumpHolds[2] = {6, 14};
		const float FromX = SelfCore.m_Pos.x;

		auto MakeHopDone = [&, InAir, FromX](int) {
			return [&, InAir, FromX](const CCharacterCore &C, bool Frz, int) -> int {
				if(InAir)
					return (ThroughAt(C, Frz) || LandedAt(C, Frz)) ? 1 : 0;
				if(ThroughAt(C, Frz))
					return 1;
				if(LandedAt(C, Frz) && (C.m_Pos.x - FromX) * (float)Side.m_Toward > TILE_PX)
					return 1;
				return 0;
			};
		};

		std::vector<SCrossingProgram> vList;
		vList.reserve(64);
		if(InAir)
		{
			const int aDirs[3] = {Side.m_Toward, 0, -Side.m_Toward};
			for(int Pass = 0; Pass < 2; Pass++)
			{
				for(int Dir : aDirs)
				{
					for(int Run : aAirRuns)
					{
						for(int Jat : aAirJumps)
						{
							if((Pass == 0 && Jat >= 0) || (Pass == 1 && Jat < 0) || Jat >= Run)
								continue;
							if(Jat < 0)
							{
								SCrossingProgram P;
								P.m_Active = true;
								P.m_InAir = true;
								P.m_Side = WbSide;
								P.m_StartTick = CurrentTick;
								P.m_Dir = Dir;
								P.m_Run = Run;
								P.m_JumpAt = -1;
								P.m_JumpHold = 0;
								P.m_MaxTicks = 90;
								vList.push_back(P);
							}
							else
							{
								for(int Jhold : aJumpHolds)
								{
									SCrossingProgram P;
									P.m_Active = true;
									P.m_InAir = true;
									P.m_Side = WbSide;
									P.m_StartTick = CurrentTick;
									P.m_Dir = Dir;
									P.m_Run = Run;
									P.m_JumpAt = Jat;
									P.m_JumpHold = Jhold;
									P.m_MaxTicks = 90;
									vList.push_back(P);
								}
							}
						}
					}
				}
			}
			const int ResumeAt = (m_CrossLapKind == (InAir ? 3 : 4)) ? m_CrossLapAt : 0;
			const int Count = (int)vList.size();
			for(int i = (ResumeAt < Count ? ResumeAt : 0); i < Count; i++)
			{
				if(OutOfTime())
				{
					m_CrossLapKind = InAir ? 3 : 4;
					m_CrossLapAt = i;
					return false;
				}
				if(RolloutRobust(vList[i], false, MakeHopDone))
				{
					m_CrossLapKind = 0;
					m_CrossLapAt = 0;
					OutProg = vList[i];
					return true;
				}
			}
			if(m_CrossLapKind == (InAir ? 3 : 4))
			{
				m_CrossLapKind = 0;
				m_CrossLapAt = 0;
			}
			return false;
		}

		// Ground hop: pre-rank by ThroughScore (exact crossing.ts:836)
		struct SScoredProg
		{
			SCrossingProgram m_P;
			float m_Score;
			int m_Idx;
		};
		std::vector<SScoredProg> vScored;
		int Idx = 0;
		for(int Run : aHopRuns)
		{
			for(int Jat : aHopJumps)
			{
				if(Jat >= Run)
					continue;
				for(int Jhold : aJumpHolds)
				{
					if(OutOfTime())
						break;
					SCrossingProgram P;
					P.m_Active = true;
					P.m_Side = WbSide;
					P.m_StartTick = CurrentTick;
					P.m_Dir = Side.m_Toward;
					P.m_Run = Run;
					P.m_JumpAt = Jat;
					P.m_JumpHold = Jhold;
					P.m_MaxTicks = 90;
					float CandScore = 1e9f;
					auto DoneScorer = [&](const CCharacterCore &C, bool Frz, int rt) -> int {
						if(ThroughAt(C, Frz) || (LandedAt(C, Frz) && (C.m_Pos.x - FromX) * (float)Side.m_Toward > TILE_PX))
						{
							CandScore = ThroughScore(C, Frz, rt);
							return 1;
						}
						return 0;
					};
					if(RolloutOnce(P, 0, false, 0, vec2(0.0f, 0.0f), DoneScorer, nullptr, nullptr))
						vScored.push_back({P, CandScore, Idx});
					Idx++;
				}
			}
		}
		std::sort(vScored.begin(), vScored.end(), [](const SScoredProg &A, const SScoredProg &B) {
			return A.m_Score != B.m_Score ? A.m_Score < B.m_Score : A.m_Idx < B.m_Idx;
		});
		const int ResumeAt = (m_CrossLapKind == 5) ? m_CrossLapAt : 0;
		const int Count = (int)vScored.size();
		for(int i = (ResumeAt < Count ? ResumeAt : 0); i < Count; i++)
		{
			if(OutOfTime())
			{
				m_CrossLapKind = 5;
				m_CrossLapAt = i;
				return false;
			}
			if(RolloutRobust(vScored[i].m_P, false, MakeHopDone))
			{
				m_CrossLapKind = 0;
				m_CrossLapAt = 0;
				OutProg = vScored[i].m_P;
				return true;
			}
		}
		if(m_CrossLapKind == 5)
		{
			m_CrossLapKind = 0;
			m_CrossLapAt = 0;
		}
		return false;
	};

	// Exact crossing.ts:840-857 searchDrop() with DROP_TO_GOAL ranking
	auto SearchDrop = [&](SCrossingProgram &OutProg) -> bool {
		static const int aDropRuns[4] = {0, 6, 12, 24};
		auto MakeDropDone = [&](int) {
			return [&](const CCharacterCore &C, bool Frz, int) -> int {
				return ArrivedAt(C, Frz) ? 1 : 0;
			};
		};
		struct SScoredDrop
		{
			SCrossingProgram m_P;
			float m_Score;
			int m_Idx;
		};
		std::vector<SScoredDrop> vScored;
		int Idx = 0;
		const float GSpeed = std::max(1.0f, (float)Tuning.m_GroundControlSpeed);
		for(int Run : aDropRuns)
		{
			int aDirs[2] = {-Side.m_Toward, Side.m_Toward};
			int DirCount = (Run == 0) ? 1 : 2;
			for(int di = 0; di < DirCount; di++)
			{
				if(OutOfTime())
					break;
				SCrossingProgram P;
				P.m_Active = true;
				P.m_IsDrop = true;
				P.m_Side = WbSide;
				P.m_StartTick = CurrentTick;
				P.m_Dir = (Run == 0) ? 0 : aDirs[di];
				P.m_Run = Run;
				P.m_JumpAt = -1;
				P.m_JumpHold = 0;
				P.m_MaxTicks = 260;
				vec2 EndPos(0.0f, 0.0f);
				int EndTick = 0;
				if(RolloutOnce(P, 0, false, 0, vec2(0.0f, 0.0f), MakeDropDone(0), &EndPos, &EndTick))
				{
					float Sc = (float)EndTick + (HasGoal ? std::fabs(EndPos.x - GoalPos.x) / GSpeed : 0.0f);
					vScored.push_back({P, Sc, Idx});
				}
				Idx++;
			}
		}
		std::sort(vScored.begin(), vScored.end(), [](const SScoredDrop &A, const SScoredDrop &B) {
			return A.m_Score != B.m_Score ? A.m_Score < B.m_Score : A.m_Idx < B.m_Idx;
		});
		const int ResumeAt = (m_CrossLapKind == 6) ? m_CrossLapAt : 0;
		const int Count = (int)vScored.size();
		for(int i = (ResumeAt < Count ? ResumeAt : 0); i < Count; i++)
		{
			if(OutOfTime())
			{
				m_CrossLapKind = 6;
				m_CrossLapAt = i;
				return false;
			}
			if(RolloutRobust(vScored[i].m_P, false, MakeDropDone))
			{
				m_CrossLapKind = 0;
				m_CrossLapAt = 0;
				OutProg = vScored[i].m_P;
				return true;
			}
		}
		if(m_CrossLapKind == 6)
		{
			m_CrossLapKind = 0;
			m_CrossLapAt = 0;
		}
		return false;
	};

	auto CommitOut = [&](const CNetObj_PlayerInput &In) -> bool {
		OutInput = In;
		OutInput.m_Fire = (PrevInput.m_Fire & 1) ? (PrevInput.m_Fire + 1) : PrevInput.m_Fire;
		return true;
	};

	// While frozen mid-crossing (exact crossing.ts:466-477): keep executing active program unless lying stuck!
	if(SelfFrozen)
	{
		if(length(SelfCore.m_Vel) < 0.5f && Supported(SelfCore) && (InFreezeBox(SelfCore.m_Pos) || InChamberFloor(SelfCore.m_Pos)))
		{
			m_CrossingProgram.m_Active = false;
			return false;
		}
		if(m_CrossingProgram.m_Active && m_CrossingProgram.m_Side == WbSide)
		{
			m_CrossingProgram.m_Froze = true;
			int Elapsed = CurrentTick - m_CrossingProgram.m_StartTick;
			if(Elapsed >= 0 && Elapsed <= m_CrossingProgram.m_MaxTicks)
				return CommitOut(MakeProgInput(m_CrossingProgram, SelfCore, Elapsed, true, 0));
			m_CrossingProgram.m_Active = false;
		}
		return false;
	}

	// Route 2 wall entry window (exact crossing.ts:479-488): if dropping in shaft, swing through wall into open room!
	if(WallActive && InWallWin && !(m_CrossingProgram.m_Active && m_CrossingProgram.m_IsSwing && m_CrossingProgram.m_IsWall))
	{
		SCrossingProgram Wall;
		if(SearchWall(Wall))
		{
			m_CrossingProgram = Wall;
			m_WallThrown = true;
			m_WallDropped = false;
			return CommitOut(MakeProgInput(Wall, SelfCore, 0, false, 0));
		}
	}

	// Mid-air course-correction (exact crossing.ts:490-514): handle both Route 2 wall recovery & Route 1 in-air hops!
	if(m_CrossingProgram.m_Active && m_CrossingProgram.m_Side == WbSide && !Supported(SelfCore))
	{
		const int Elapsed = CurrentTick - m_CrossingProgram.m_StartTick;
		const int RopeFrom = m_CrossingProgram.m_RopeAt;
		const int RopeTo = m_CrossingProgram.m_RopeAt + m_CrossingProgram.m_Hold;
		const bool Roped = m_CrossingProgram.m_IsSwing && Elapsed >= RopeFrom && Elapsed < RopeTo && SelfCore.m_HookState == HOOK_GRABBED;
		if(m_CrossingProgram.m_IsSwing && m_CrossingProgram.m_IsWall)
		{
			if(Elapsed > 0 && !CrossingWorks(m_CrossingProgram, Elapsed))
			{
				SCrossingProgram Again;
				if(SearchWall(Again))
				{
					Again.m_Froze = m_CrossingProgram.m_Froze;
					m_CrossingProgram = Again;
					m_WallDropped = false;
				}
				else if(!BudgetHit)
				{
					SCrossingProgram Drop;
					if(SearchDrop(Drop))
					{
						Drop.m_Froze = m_CrossingProgram.m_Froze;
						m_CrossingProgram = Drop;
						m_WallDropped = true;
					}
				}
			}
		}
		else if(!Roped && Elapsed > 0 && !( !m_CrossingProgram.m_IsSwing && m_CrossingProgram.m_IsRoom ) && !CrossingWorks(m_CrossingProgram, Elapsed))
		{
			SCrossingProgram Fix;
			if(SearchHop(true, Fix))
			{
				Fix.m_Froze = m_CrossingProgram.m_Froze;
				m_CrossingProgram = Fix;
			}
		}
	}

	// 1. Continue executing active physics-verified crossing program (exact crossing.ts:515-535)
	if(m_CrossingProgram.m_Active && m_CrossingProgram.m_Side == WbSide)
	{
		int Elapsed = CurrentTick - m_CrossingProgram.m_StartTick;
		if(m_CrossingProgram.m_IsSwing)
		{
			const int RopeFrom = m_CrossingProgram.m_RopeAt;
			const int RopeTo = m_CrossingProgram.m_RopeAt + m_CrossingProgram.m_Hold;
			bool LostHook = !m_CrossingProgram.m_Froze && Elapsed > RopeFrom + 12 && Elapsed < RopeTo && SelfCore.m_HookState != HOOK_GRABBED;
			bool DoneSwing = Elapsed >= RopeTo && (LandedAt(SelfCore, false) || InPassageAt(SelfCore, false) || (m_CrossingProgram.m_IsWall && InRoomAt(SelfCore, false)));
			bool Expired = (Elapsed < 0 || Elapsed > RopeTo + m_CrossingProgram.m_Push + m_CrossingProgram.m_Brake + (m_CrossingProgram.m_IsWall ? 140 : 110));
			if(LostHook || DoneSwing || Expired)
				m_CrossingProgram.m_Active = false;
			else if(Elapsed < RopeTo + m_CrossingProgram.m_Push + m_CrossingProgram.m_Brake || !InFrom)
				return CommitOut(MakeProgInput(m_CrossingProgram, SelfCore, Elapsed, false, 0));
			else
				m_CrossingProgram.m_Active = false;
		}
		else
		{
			bool DoneRoom = m_CrossingProgram.m_IsRoom && Elapsed > m_CrossingProgram.m_Run + 8 && InRoomAt(SelfCore, false);
			bool DoneHop = !m_CrossingProgram.m_IsDrop && Elapsed > 4 && (LandedAt(SelfCore, false) || InPassageAt(SelfCore, false));
			bool Expired = (Elapsed < 0 || Elapsed > m_CrossingProgram.m_MaxTicks);
			if(DoneRoom || DoneHop || Expired)
				m_CrossingProgram.m_Active = false;
			else
				return CommitOut(MakeProgInput(m_CrossingProgram, SelfCore, Elapsed, false, 0));
		}
	}

	// Only activate crossing solver when near spawn chamber, tube landing, tube exit passage, or Route 2 wall/room
	if(!IsNearFrom && !InLanding && !InExit && !InRoomNow && !InWallWin)
		return false;

	if(m_CrossingStartTick < 0 || CurrentTick < m_CrossingStartTick)
	{
		m_CrossingStartTick = CurrentTick;
		m_CrossingRanOut = false;
		m_CrossingDirectEmpty = false;
		m_CrossingHops = 0;
		m_RoomDrops = 0;
	}

	// Stage R2: In room under chamber -> searchRoomDrop() onto lower WB shelf (crossing.ts:537-546)
	if(InRoomNow)
	{
		if(m_RoomDrops >= 3)
		{
			m_NavWantsRespawn = true;
			m_RoomDrops = 0;
			return false;
		}
		SCrossingProgram RDrop;
		if(SearchRoomDrop(RDrop))
		{
			m_RoomDrops++;
			m_CrossingProgram = RDrop;
			return CommitOut(MakeProgInput(RDrop, SelfCore, 0, false, 0));
		}
		if(BudgetHit)
		{
			CNetObj_PlayerInput Wait = {};
			Wait.m_TargetX = Side.m_Toward * 300;
			return CommitOut(Wait);
		}
		CNetObj_PlayerInput Walk = {};
		Walk.m_Direction = Side.m_Toward;
		Walk.m_TargetX = Side.m_Toward * 300;
		return CommitOut(Walk);
	}

	// Stage C: In exit passage -> search physics drop THROUGH lower freeze bar into WB hall (DROP_TICKS=260)
	if(InPassageAt(SelfCore, false))
	{
		SCrossingProgram Drop;
		if(SearchDrop(Drop))
		{
			m_CrossingProgram = Drop;
			return CommitOut(MakeProgInput(Drop, SelfCore, 0, false, 0));
		}
		if(BudgetHit)
		{
			CNetObj_PlayerInput Wait = {};
			Wait.m_TargetX = Side.m_Toward * 300;
			return CommitOut(Wait);
		}
		// Fallback inside exit passage: drop carefully toward hall center
		CNetObj_PlayerInput Fall = {};
		vec2 HallPt = TileCenter(Side.m_HallTile);
		Fall.m_Direction = (HallPt.x > SelfCore.m_Pos.x + 8.0f) ? 1 : ((HallPt.x < SelfCore.m_Pos.x - 8.0f) ? -1 : 0);
		Fall.m_TargetX = Side.m_Toward * 300;
		return CommitOut(Fall);
	}
	if(InExit)
	{
		// Moving fast horizontally inside exit passage without a program -> brake gently so InPassageAt triggers
		CNetObj_PlayerInput Brake = {};
		Brake.m_Direction = (SelfCore.m_Vel.x > 1.0f) ? -1 : ((SelfCore.m_Vel.x < -1.0f) ? 1 : 0);
		Brake.m_TargetX = Side.m_Toward * 300;
		return CommitOut(Brake);
	}

	// Stage B: Landed on tube landing -> exact crossing.ts searchHop across freeze lip (ONLY when LandedAt!)
	if(LandedAt(SelfCore, false))
	{
		if(m_CrossingHops >= 3)
		{
			m_NavWantsRespawn = true;
			m_CrossingHops = 0;
			return false;
		}
		SCrossingProgram Hop;
		if(SearchHop(false, Hop))
		{
			m_CrossingHops++;
			m_CrossingProgram = Hop;
			return CommitOut(MakeProgInput(Hop, SelfCore, 0, false, 0));
		}
		if(BudgetHit)
		{
			CNetObj_PlayerInput Wait = {};
			Wait.m_TargetX = Side.m_Toward * 300;
			return CommitOut(Wait);
		}
	}
	if(InLanding)
	{
		// Airborne or sliding on landing without active program: recover mid-air or brake to LandedAt
		if(!Supported(SelfCore))
		{
			SCrossingProgram Fix;
			if(SearchHop(true, Fix))
			{
				m_CrossingProgram = Fix;
				return CommitOut(MakeProgInput(Fix, SelfCore, 0, false, 0));
			}
			CNetObj_PlayerInput Coast = {};
			Coast.m_TargetX = Side.m_Toward * 300;
			return CommitOut(Coast);
		}
		CNetObj_PlayerInput Brake = {};
		Brake.m_Direction = (SelfCore.m_Vel.x > 0.5f) ? -1 : ((SelfCore.m_Vel.x < -0.5f) ? 1 : 0);
		Brake.m_TargetX = Side.m_Toward * 300;
		return CommitOut(Brake);
	}

	// Stage A: Inside/near spawn chamber -> exact crossing.ts approach + searchDirect + searchLanding!
	if(IsNearFrom)
	{
		const int NearEdge = (Side.m_Toward < 0) ? Side.m_Chamber.m_X0 : Side.m_Chamber.m_X1;
		const int Depth = (Tx - NearEdge) * (-Side.m_Toward);
		const int ReqDepth = (Side.m_ApproachDepth > 0) ? Side.m_ApproachDepth : 5;
		if(Tx < Side.m_Chamber.m_X0 - 3 || Tx > Side.m_Chamber.m_X1 + 3)
			m_CrossingApproachDir = (Tx < Side.m_Chamber.m_X0) ? 1 : -1;
		else if(Depth < ReqDepth && (Supported(SelfCore) || m_CrossingApproachDir == -Side.m_Toward))
			m_CrossingApproachDir = -Side.m_Toward;
		else
			m_CrossingApproachDir = Side.m_Toward;
		if(m_CrossingApproachDir == -Side.m_Toward)
			m_CrossingRanOut = true;

		const int Waited = CurrentTick - m_CrossingStartTick;
		const bool TurnedBack = m_CrossingRanOut && m_CrossingApproachDir == Side.m_Toward;
		const bool Late = (Waited >= 45) || TurnedBack;

		auto SearchDirect = [&](SCrossingProgram &OutProg) -> bool {
			m_CrossingDirectEmpty = Side.m_vDirectAnchors.empty();
			if(Depth < 0 || Side.m_vDirectAnchors.empty())
				return false;
			static const int aDirectHolds[2] = {32, 40};
			static const int aDirectSteer[8][2] = {{12, 0}, {16, 3}, {8, 0}, {16, 6}, {24, 6}, {30, 6}, {30, 10}, {12, 3}};
			const int ResumeAt = (m_CrossLapKind == 1) ? m_CrossLapAt : 0;
			int CandIdx = 0;
			int AnyReachable = 0;
			for(int AnchorIdx : Side.m_vDirectAnchors)
			{
				if(AnchorIdx < 0 || AnchorIdx >= (int)Side.m_vAnchors.size())
					continue;
				ivec2 Anchor = Side.m_vAnchors[AnchorIdx];
				if(distance(SelfCore.m_Pos, TileCenter(Anchor)) > HOOK_LENGTH + 32.0f)
					continue;
				AnyReachable++;
				for(int Hold : aDirectHolds)
				{
					for(int si = 0; si < 8; si++)
					{
						int CurCand = CandIdx++;
						if(CurCand < ResumeAt)
							continue;
						if(OutOfTime())
						{
							m_CrossLapKind = 1;
							m_CrossLapAt = CurCand;
							return false;
						}
						SCrossingProgram P;
						P.m_Active = true;
						P.m_IsSwing = true;
						P.m_IsDirect = true;
						P.m_Side = WbSide;
						P.m_StartTick = CurrentTick;
						P.m_Anchor = Anchor;
						P.m_Hold = Hold;
						P.m_Dir = Side.m_Toward;
						P.m_Push = aDirectSteer[si][0];
						P.m_Brake = aDirectSteer[si][1];
						P.m_MaxTicks = Hold + 70;
						if(RolloutRobust(P, true, MakeDirectDone(Hold)))
						{
							m_CrossLapKind = 0;
							m_CrossLapAt = 0;
							OutProg = P;
							return true;
						}
					}
				}
			}
			if(m_CrossLapKind == 1)
			{
				m_CrossLapKind = 0;
				m_CrossLapAt = 0;
			}
			m_CrossingDirectEmpty = (AnyReachable == 0);
			return false;
		};

		auto SearchLanding = [&](SCrossingProgram &OutProg) -> bool {
			static const int aHolds[4] = {10, 16, 24, 40};
			auto MakeLandDone = [&](int) {
				return [&](const CCharacterCore &C, bool Frz, int) -> int {
					return (ThroughAt(C, Frz) || LandedAt(C, Frz)) ? 1 : 0;
				};
			};
			struct SScoredSwing
			{
				SCrossingProgram m_P;
				float m_Score;
				int m_Idx;
			};
			std::vector<SScoredSwing> vScored;
			int Idx = 0;
			for(const auto &Anchor : Side.m_vAnchors)
			{
				if(distance(SelfCore.m_Pos, TileCenter(Anchor)) > HOOK_LENGTH + 32.0f)
					continue;
				for(int Hold : aHolds)
				{
					for(int Dir : {Side.m_Toward, 0})
					{
						if(OutOfTime())
							break;
						SCrossingProgram P;
						P.m_Active = true;
						P.m_IsSwing = true;
						P.m_Side = WbSide;
						P.m_StartTick = CurrentTick;
						P.m_Anchor = Anchor;
						P.m_Hold = Hold;
						P.m_Dir = Dir;
						P.m_Push = 30;
						P.m_Brake = 0;
						P.m_MaxTicks = Hold + 110;
						float CandScore = 1e9f;
						auto DoneScorer = [&](const CCharacterCore &C, bool Frz, int rt) -> int {
							if(ThroughAt(C, Frz) || LandedAt(C, Frz))
							{
								CandScore = ThroughScore(C, Frz, rt);
								return 1;
							}
							return 0;
						};
						if(RolloutOnce(P, 0, true, 0, vec2(0.0f, 0.0f), DoneScorer, nullptr, nullptr))
							vScored.push_back({P, CandScore, Idx});
						Idx++;
					}
				}
			}
			std::sort(vScored.begin(), vScored.end(), [](const SScoredSwing &A, const SScoredSwing &B) {
				return A.m_Score != B.m_Score ? A.m_Score < B.m_Score : A.m_Idx < B.m_Idx;
			});
			const int ResumeAt = (m_CrossLapKind == 2) ? m_CrossLapAt : 0;
			const int Count = (int)vScored.size();
			for(int i = (ResumeAt < Count ? ResumeAt : 0); i < Count; i++)
			{
				if(OutOfTime())
				{
					m_CrossLapKind = 2;
					m_CrossLapAt = i;
					return false;
				}
				if(RolloutRobust(vScored[i].m_P, true, MakeLandDone))
				{
					m_CrossLapKind = 0;
					m_CrossLapAt = 0;
					OutProg = vScored[i].m_P;
					return true;
				}
			}
			if(m_CrossLapKind == 2)
			{
				m_CrossLapKind = 0;
				m_CrossLapAt = 0;
			}
			return false;
		};

		SCrossingProgram Found;
		bool GotSwing = SearchDirect(Found);
		if(!GotSwing && !BudgetHit && (m_CrossingDirectEmpty || Late))
			GotSwing = SearchLanding(Found);

		if(GotSwing)
		{
			m_CrossingProgram = Found;
			return CommitOut(MakeProgInput(Found, SelfCore, 0, false, 0));
		}

		if(Waited > 200)
		{
			m_NavWantsRespawn = true;
			m_CrossingStartTick = CurrentTick;
		}
		CNetObj_PlayerInput App = {};
		App.m_Direction = m_CrossingApproachDir;
		App.m_TargetX = (m_CrossingApproachDir != 0) ? (m_CrossingApproachDir * 300) : (Side.m_Toward * 300);
		if(!Side.m_vJumpOff.empty() && m_CrossingApproachDir == Side.m_Toward && Supported(SelfCore) && InAnyBox(Side.m_vJumpOff, Tx, Ty))
			App.m_Jump = 1;
		return CommitOut(App);
	}

	return false;
}

CNetObj_PlayerInput CArgonDdnetAiPlanner::NavigateTo(
	CCollision *pCol,
	const CTuningParams &Tuning,
	const CCharacterCore &SelfCore,
	vec2 GoalPos,
	const CNetObj_PlayerInput &PrevInput,
	int CurrentTick,
	int WbSideForCrossing,
	bool SelfFrozen,
	int SelfFreezeTicks)
{
	CNetObj_PlayerInput Out = PrevInput;
	if((Out.m_Fire & 1) != 0)
		Out.m_Fire = (Out.m_Fire + 1) & ~1;
	Out.m_Direction = 0;
	Out.m_Jump = 0;
	Out.m_Hook = 0;

	if(!pCol)
		return Out;

	m_NavSteps++;

	// 1. Copy Love Box exact physics-verified freeze-tube crossing (spawn -> Left/Right WB)
	if(WbSideForCrossing != 0 && m_Wb.m_Valid)
	{
		const SArgonWbSide &Side = GetWbSide(WbSideForCrossing);
		CNetObj_PlayerInput CrossIn;
		if(StepCrossing(pCol, Tuning, SelfCore, Side, WbSideForCrossing, CurrentTick, PrevInput, CrossIn, SelfFrozen, SelfFreezeTicks, GoalPos))
		{
			m_NavStuckTicks = 0;
			m_NavNoPathTicks = 0;
			m_ClimbActive = false;
			return CrossIn;
		}
	}
	if(SelfFrozen)
		return Out;

	// 2. General BFS Travel Field + exact navigate.ts follow() / climb() + physics jump/hook rollout
	vec2 Waypoint = ComputeTravelWaypoint(pCol, SelfCore.m_Pos, GoalPos, WbSideForCrossing != 0, WbSideForCrossing);
	bool HasPath = HasTravelPath(SelfCore.m_Pos);

	if(!HasPath)
	{
		m_NavNoPathTicks++;
		if(m_NavNoPathTicks >= 180)
			m_NavWantsRespawn = true;
	}
	else
	{
		m_NavNoPathTicks = 0;
	}

	if(distance(SelfCore.m_Pos, m_NavLastPos) < 2.5f)
	{
		m_NavStuckTicks++;
		if(m_NavStuckTicks >= 220)
			m_NavWantsRespawn = true;
	}
	else
	{
		m_NavStuckTicks = 0;
	}
	m_NavLastPos = SelfCore.m_Pos;

	// Exact navigate.ts:153-167 hazardWithinPx
	auto HazardWithinPx = [&](vec2 Pos, int Dir, float Px) -> bool {
		if(Dir == 0)
			return false;
		float First = std::min(24.0f, Px);
		for(float Ahead = First;; Ahead += TILE_PX)
		{
			float Step = (Ahead < Px) ? Ahead : Px;
			float X = Pos.x + (float)Dir * Step;
			if(pCol->CheckPoint(X, Pos.y))
				return false;
			for(int dy = 0; dy <= 4; dy++)
			{
				float Y = Pos.y + (float)dy * TILE_PX;
				if(IsHazardPos(pCol, vec2(X, Y)))
					return true;
				if(pCol->CheckPoint(X, Y))
					break;
			}
			if(Step >= Px)
				break;
		}
		return false;
	};

	const int W = m_FieldW;
	const int H = m_FieldH;
	const int Tx = std::clamp((int)std::floor(SelfCore.m_Pos.x / TILE_PX), 0, std::max(0, W - 1));
	const int Ty = std::clamp((int)std::floor(SelfCore.m_Pos.y / TILE_PX), 0, std::max(0, H - 1));

	// Trace up to 4 tiles along BFS gradient (exact navigate.ts traceRoute)
	std::vector<ivec2> vRoute;
	if(W > 0 && H > 0 && (int)m_vTravelDist.size() == W * H)
	{
		int Cx = Tx, Cy = Ty;
		int CurD = m_vTravelDist[Cy * W + Cx];
		if(CurD >= 0x3FFFFFFF)
		{
			// Exact navigate.ts nearestOnRoute (±3 tiles)
			int BestD = 0x3FFFFFFF;
			ivec2 Rescue(-1, -1);
			for(int dy = -3; dy <= 3; dy++)
			{
				for(int dx = -3; dx <= 3; dx++)
				{
					int nx = Tx + dx, ny = Ty + dy;
					if(nx < 0 || ny < 0 || nx >= W || ny >= H)
						continue;
					int nd = m_vTravelDist[ny * W + nx];
					if(nd < BestD)
					{
						BestD = nd;
						Rescue = ivec2(nx, ny);
					}
				}
			}
			if(Rescue.x >= 0)
				vRoute.push_back(Rescue);
		}
		else
		{
			static const int aDx[4] = {1, -1, 0, 0};
			static const int aDy[4] = {0, 0, 1, -1};
			int LastDx = 0, LastDy = 0;
			for(int step = 0; step < 4 && CurD > 0; step++)
			{
				int BestX = Cx, BestY = Cy, BestScore = -1;
				for(int k = 0; k < 4; k++)
				{
					int nx = Cx + aDx[k];
					int ny = Cy + aDy[k];
					if(nx < 0 || ny < 0 || nx >= W || ny >= H)
						continue;
					int nd = m_vTravelDist[ny * W + nx];
					if(nd >= CurD)
						continue;
					int Sc = ((aDx[k] == LastDx && aDy[k] == LastDy) ? 4 : 0) + (aDy[k] == 0 ? 2 : 0) + (aDy[k] > 0 ? 1 : 0);
					if(Sc > BestScore)
					{
						BestScore = Sc;
						BestX = nx;
						BestY = ny;
					}
				}
				if(BestScore < 0)
					break;
				LastDx = BestX - Cx;
				LastDy = BestY - Cy;
				Cx = BestX;
				Cy = BestY;
				CurD = m_vTravelDist[Cy * W + Cx];
				vRoute.push_back(ivec2(Cx, Cy));
			}
		}
	}

	auto AimToward = [&](vec2 Target) {
		vec2 D = Target - SelfCore.m_Pos;
		if(length(D) > 1.0f)
		{
			vec2 N = normalize(D) * 300.0f;
			Out.m_TargetX = round_to_int(N.x);
			Out.m_TargetY = round_to_int(N.y);
		}
		else
		{
			Out.m_TargetX = 300;
			Out.m_TargetY = 0;
		}
		if(Out.m_TargetX == 0 && Out.m_TargetY == 0)
			Out.m_TargetX = 300;
	};

	// Exact navigate.ts:831-921 climb() when route rises >= 3 tiles (13 upward rays, non-nohook solid)
	if(!vRoute.empty())
	{
		const ivec2 Wp = vRoute.back();
		const ivec2 Next = vRoute.front();
		const vec2 WpPos = TileCenter(Wp);
		int Dir = 0;
		if(SelfCore.m_Pos.x < WpPos.x - 8.0f)
			Dir = 1;
		else if(SelfCore.m_Pos.x > WpPos.x + 8.0f)
			Dir = -1;

		const int RiseTiles = Ty - Wp.y;
		const bool WantClimb = (RiseTiles >= 3) && !HazardWithinPx(SelfCore.m_Pos, Dir, 24.0f);
		if(m_ClimbActive || WantClimb)
		{
			if(!m_ClimbActive)
			{
				bool FoundAnc = false;
				vec2 BestAnc(0.0f, 0.0f);
				float BestSc = -1e9f;
				for(int r = 0; r < 13; r++)
				{
					float Ang = -PI_F + (PI_F * ((float)r + 0.5f)) / 13.0f;
					float dx = std::cos(Ang);
					float dy = std::sin(Ang);
					for(float t = TILE_PX; t <= HOOK_LENGTH; t += 12.0f)
					{
						vec2 P(SelfCore.m_Pos.x + dx * t, SelfCore.m_Pos.y + dy * t);
						if(!pCol->CheckPoint(P))
							continue;
						if(IsNoHookPos(pCol, P))
							break;
						float Rise = SelfCore.m_Pos.y - P.y;
						if(Rise < TILE_PX)
							break;
						float Sc = Rise + ((Dir != 0 && ((P.x - SelfCore.m_Pos.x) * (float)Dir > 0.0f)) ? 40.0f : 0.0f);
						if(Sc > BestSc)
						{
							BestSc = Sc;
							BestAnc = P;
							FoundAnc = true;
						}
						break;
					}
				}
				if(FoundAnc)
				{
					m_ClimbActive = true;
					m_ClimbAnchor = BestAnc;
					m_ClimbStartTick = CurrentTick;
				}
			}

			if(m_ClimbActive)
			{
				const bool Stalled = (CurrentTick - m_ClimbStartTick > 120) || (CurrentTick < m_ClimbStartTick);
				const bool Arrived = (SelfCore.m_Pos.y <= m_ClimbAnchor.y + 40.0f);
				if(Arrived || Stalled)
				{
					m_ClimbActive = false;
					Out.m_Direction = Dir;
					Out.m_Jump = Arrived ? 1 : 0;
					Out.m_Hook = 0;
					AimToward(vec2(WpPos.x, SelfCore.m_Pos.y - 200.0f));
					return Guard(pCol, Tuning, SelfCore, Out, PrevInput);
				}
				int Lean = Dir;
				if(Dir != 0 && HazardWithinPx(SelfCore.m_Pos, Dir, 24.0f + std::fabs(SelfCore.m_Vel.x) * 6.0f))
					Lean = (SelfCore.m_Vel.x * (float)Dir > 0.5f) ? -Dir : 0;
				Out.m_Direction = Lean;
				Out.m_Jump = 0;
				Out.m_Hook = (SelfCore.m_HookState != HOOK_RETRACTED) ? 1 : 0;
				AimToward(m_ClimbAnchor);
				return Guard(pCol, Tuning, SelfCore, Out, PrevInput);
			}
		}

		// Exact navigate.ts:813-851 clean follow() when no freeze pit ahead and not stalled!
		const float BrakePx = 24.0f + std::max(0.0f, SelfCore.m_Vel.x * (float)Dir) * 3.0f;
		const bool PitAhead = (Dir != 0) && HazardWithinPx(SelfCore.m_Pos, Dir, BrakePx);
		if(HasPath && !PitAhead && m_NavStuckTicks < 18)
		{
			bool WallAhead = (Dir != 0) && (pCol->CheckPoint(SelfCore.m_Pos + vec2((float)Dir * 24.0f, 0.0f)) ||
				pCol->CheckPoint(SelfCore.m_Pos + vec2((float)Dir * 24.0f, -14.0f)));
			bool WantUp = (Next.y < Ty) || WallAhead;
			bool GroundedNow = IsGroundedPos(pCol, SelfCore.m_Pos);
			int Jump = 0;
			if(WantUp)
			{
				if(GroundedNow)
					Jump = (PrevInput.m_Jump == 0) ? 1 : 0;
				else if(!GroundedNow && SelfCore.m_Vel.y >= -0.1f && PrevInput.m_Jump != 0)
					Jump = 0;
				else
					Jump = (WpPos.y < SelfCore.m_Pos.y - 16.0f && SelfCore.m_Vel.y >= -0.5f && PrevInput.m_Jump == 0) ? 1 : 0;
			}
			Out.m_Direction = Dir;
			Out.m_Jump = Jump;
			Out.m_Hook = 0;
			AimToward(WpPos);
			return Guard(pCol, Tuning, SelfCore, Out, PrevInput);
		}
	}

	// 3. Freeze-pit / gap / stalled / off-flood fallback: 26-tick physics rollout with proper double-jump rising edge!
	struct SNavCand
	{
		int m_Dir;
		int m_JumpMode; // 0=none, 1=jump, 2=double-jump (t=0, release, air-jump t=9)
		int m_Hook;
		int m_Tx;
		int m_Ty;
	};
	std::vector<SNavCand> vCands;
	vCands.reserve(28);
	vec2 Diff = Waypoint - SelfCore.m_Pos;
	int PreferDir = (Diff.x >= 0.0f) ? 1 : -1;
	int LookX = (length(Diff) > 1.0f) ? round_to_int(normalize(Diff).x * 260.0f) : (PreferDir * 260);
	int LookY = (length(Diff) > 1.0f) ? round_to_int(normalize(Diff).y * 260.0f) : 0;

	for(int Dir : {-1, 0, 1})
	{
		vCands.push_back({Dir, 0, 0, LookX, LookY});
		vCands.push_back({Dir, 1, 0, LookX, LookY});
		vCands.push_back({Dir, 2, 0, LookX, LookY});
	}

	static const float aHookAngs[7] = {-1.57f, -1.15f, -2.0f, -0.75f, -2.4f, -0.4f, -2.75f};
	for(float Ang : aHookAngs)
	{
		vec2 RDir(std::cos(Ang), std::sin(Ang));
		vec2 HitPos;
		int Flag = pCol->IntersectLineTeleHook(SelfCore.m_Pos, SelfCore.m_Pos + RDir * (HOOK_LENGTH - 12.0f), &HitPos, nullptr);
		if(Flag != 0 && Flag != TILE_NOHOOK)
		{
			int Hx = round_to_int(RDir.x * 280.0f);
			int Hy = round_to_int(RDir.y * 280.0f);
			vCands.push_back({PreferDir, 0, 1, Hx, Hy});
			vCands.push_back({PreferDir, 1, 1, Hx, Hy});
		}
	}

	auto SampleTravelDist = [&](vec2 P) -> float {
		if(W > 0 && H > 0 && (int)m_vTravelDist.size() == W * H)
		{
			int tx = std::clamp((int)std::floor(P.x / TILE_PX), 0, W - 1);
			int ty = std::clamp((int)std::floor(P.y / TILE_PX), 0, H - 1);
			int d = m_vTravelDist[ty * W + tx];
			if(d < 0x3FFFFFFF)
				return (float)d * TILE_PX + distance(P, Waypoint) * 0.25f;
		}
		return distance(P, GoalPos);
	};

	const bool NeedJumpReleaseFirst = (PrevInput.m_Jump != 0) && !IsGroundedPos(pCol, SelfCore.m_Pos);
	auto CandJumpAtTick = [&](int JumpMode, int t) -> int {
		if(JumpMode == 0)
			return 0;
		if(JumpMode == 1)
			return NeedJumpReleaseFirst ? ((t == 1) ? 1 : 0) : ((t == 0) ? 1 : 0);
		// JumpMode == 2: ground jump + apex air-jump with clean 0->1 edge
		return NeedJumpReleaseFirst ? ((t == 1 || t == 10) ? 1 : 0) : ((t == 0 || t == 9) ? 1 : 0);
	};

	float BestScore = -1e30f;
	SNavCand BestCand = {0, 0, 0, LookX, LookY};
	bool FoundSafe = false;
	float BestUnsafeScore = -1e30f;
	SNavCand BestUnsafeCand = {PreferDir, 1, 0, LookX, LookY};
	bool FoundUnsafe = false;

	for(const auto &C : vCands)
	{
		CWorldCore World;
		CTeamsCore Teams;
		Teams.Reset();
		CCharacterCore Core = SelfCore;
		bool WasHookedPlayer = (SelfCore.HookedPlayer() >= 0);
		DetachAndResetSimCore(Core, pCol, &Teams, 0);
		if(WasHookedPlayer && Core.m_HookState == HOOK_GRABBED)
			Core.m_HookState = HOOK_IDLE;
		Core.SetCoreWorld(&World, pCol, &Teams);
		World.m_apCharacters[0] = &Core;

		bool HitHazard = false;
		int SurvivedTicks = 0;
		float HazardPen = 0.0f;
		for(int t = 0; t < 26; t++)
		{
			CNetObj_PlayerInput In = {};
			In.m_Direction = C.m_Dir;
			In.m_Jump = CandJumpAtTick(C.m_JumpMode, t);
			In.m_Hook = (C.m_Hook && t < 14 && Core.m_HookState != HOOK_RETRACTED) ? 1 : 0;
			In.m_TargetX = C.m_Tx;
			In.m_TargetY = C.m_Ty;
			Core.m_Input = In;
			ApplyJumpRules(Core);
			Core.Tick(true, true);
			Core.Move();
			if(IsHazardPos(pCol, Core.m_Pos))
			{
				HitHazard = true;
				break;
			}
			SurvivedTicks++;
			float HN = HazardNearness(Core.m_Pos);
			if(HN > 0.75f)
				HazardPen += (HN - 0.75f) * 35.0f;
		}
		if(HitHazard)
		{
			float UnsafeSc = (float)SurvivedTicks * 120.0f - SampleTravelDist(Core.m_Pos) - HazardPen;
			if(C.m_Dir == PreferDir)
				UnsafeSc += 8.0f;
			if(C.m_JumpMode != 0)
				UnsafeSc += 4.0f;
			if(!FoundUnsafe || UnsafeSc > BestUnsafeScore)
			{
				FoundUnsafe = true;
				BestUnsafeScore = UnsafeSc;
				BestUnsafeCand = C;
			}
			continue;
		}

		float Score = -SampleTravelDist(Core.m_Pos) - HazardPen;
		if(C.m_Hook == 0)
			Score += 6.0f;
		if(C.m_JumpMode == 0)
			Score += 3.0f;
		if(!FoundSafe || Score > BestScore)
		{
			FoundSafe = true;
			BestScore = Score;
			BestCand = C;
		}
	}

	const SNavCand &PickCand = FoundSafe ? BestCand : BestUnsafeCand;
	Out.m_Direction = PickCand.m_Dir;
	Out.m_Jump = CandJumpAtTick(PickCand.m_JumpMode, 0);
	Out.m_Hook = (PickCand.m_Hook && SelfCore.m_HookState != HOOK_RETRACTED) ? 1 : 0;
	Out.m_TargetX = PickCand.m_Tx;
	Out.m_TargetY = PickCand.m_Ty;
	return Guard(pCol, Tuning, SelfCore, Out, PrevInput);
}

CNetObj_PlayerInput CArgonDdnetAiPlanner::WanderStep(
	CCollision *pCol,
	const CTuningParams &Tuning,
	const CCharacterCore &SelfCore,
	const CNetObj_PlayerInput &PrevInput,
	int CurrentTick,
	bool HasAnchorX,
	float AnchorX,
	bool HasLookAt,
	vec2 LookAt,
	bool Still)
{
	CNetObj_PlayerInput Out = PrevInput;
	if((Out.m_Fire & 1) != 0)
		Out.m_Fire = (Out.m_Fire + 1) & ~1;
	Out.m_Direction = 0;
	Out.m_Jump = 0;
	Out.m_Hook = 0;
	if(!pCol)
		return Out;

	BuildFields(pCol);

	if(CurrentTick >= m_WanderUntilTick || CurrentTick < m_WanderUntilTick - 400)
	{
		m_WanderDir = (m_Rng.NextFloat() < 0.22f) ? 0 : ((m_Rng.NextFloat() < 0.5f) ? -1 : 1);
		m_WanderUntilTick = CurrentTick + 25 + (int)(m_Rng.NextFloat() * 175.0f);
		m_WanderLook = m_Rng.NextFloat() * 2.0f - 1.0f;
		m_WanderAim = m_WanderLook * PI_F;
	}

	float Aim = m_WanderAim;
	if(HasLookAt)
	{
		vec2 D = LookAt - SelfCore.m_Pos;
		if(length(D) > 2.0f)
			Aim = std::atan2(D.y, D.x) + (Still ? 0.0f : (m_WanderLook * 0.2f));
	}

	if(Still && HasAnchorX)
	{
		float Off = AnchorX - SelfCore.m_Pos.x;
		bool Grounded = IsGroundedPos(pCol, SelfCore.m_Pos);
		if(Grounded)
		{
			float PredX = SelfCore.m_Pos.x + SelfCore.m_Vel.x * 2.0f;
			float Diff = AnchorX - PredX;
			if(std::fabs(Off) <= 8.0f && std::fabs(SelfCore.m_Vel.x) <= 1.2f)
				m_WanderDir = 0;
			else
				m_WanderDir = (Diff > 2.0f) ? 1 : ((Diff < -2.0f) ? -1 : 0);
		}
		else
		{
			m_WanderDir = (std::fabs(Off) > 8.0f) ? ((Off > 0.0f) ? 1 : -1) : 0;
		}
	}
	else if(HasAnchorX && m_WanderDir != 0 && std::fabs(SelfCore.m_Pos.x - AnchorX) > 48.0f)
	{
		float ToAnchor = AnchorX - SelfCore.m_Pos.x;
		if(ToAnchor * (float)m_WanderDir < 0.0f)
		{
			m_WanderDir = (ToAnchor > 0.0f) ? 1 : -1;
			m_WanderUntilTick = CurrentTick + 40;
		}
	}

	auto HazardAhead = [&](int Dir, float FarPx) -> bool {
		if(Dir == 0)
			return false;
		vec2 Ahead(SelfCore.m_Pos.x + (float)Dir * 40.0f, SelfCore.m_Pos.y);
		if(pCol->CheckPoint(Ahead) || IsHazardPos(pCol, Ahead))
			return true;
		for(float d = 24.0f; d <= FarPx; d += TILE_PX)
		{
			float X = SelfCore.m_Pos.x + (float)Dir * d;
			if(pCol->CheckPoint(X, SelfCore.m_Pos.y))
				return false;
			for(int dy = 0; dy <= 5; dy++)
			{
				float Y = SelfCore.m_Pos.y + (float)dy * TILE_PX;
				if(IsHazardPos(pCol, vec2(X, Y)))
					return true;
				if(pCol->CheckPoint(X, Y))
					break;
			}
		}
		bool NoFloor = !pCol->CheckPoint(Ahead.x, SelfCore.m_Pos.y + 40.0f) && !pCol->CheckPoint(Ahead.x, SelfCore.m_Pos.y + 80.0f);
		return NoFloor && Still;
	};

	if(m_WanderDir != 0)
	{
		float Brake = std::max(40.0f, 32.0f + std::max(0.0f, SelfCore.m_Vel.x * (float)m_WanderDir) * 8.0f);
		if(HazardAhead(m_WanderDir, Brake))
		{
			m_WanderDir = Still ? 0 : -m_WanderDir;
			m_WanderUntilTick = CurrentTick + 40;
		}
	}
	if(std::fabs(SelfCore.m_Vel.x) > 0.5f)
	{
		int Going = (SelfCore.m_Vel.x > 0.0f) ? 1 : -1;
		float Brake = std::max(40.0f, 32.0f + std::fabs(SelfCore.m_Vel.x) * 8.0f);
		if(HazardAhead(Going, Brake))
		{
			m_WanderDir = IsGroundedPos(pCol, SelfCore.m_Pos) ? 0 : -Going;
			m_WanderUntilTick = CurrentTick + 25;
		}
	}

	if(!HasAnchorX && CurrentTick >= m_WanderJumpUntilTick && m_Rng.NextFloat() < 0.03f)
		m_WanderJumpUntilTick = CurrentTick + 3 + (int)(m_Rng.NextFloat() * 8.0f);
	if(!HasAnchorX && CurrentTick >= m_WanderHookUntilTick && m_Rng.NextFloat() < 0.02f)
		m_WanderHookUntilTick = CurrentTick + 12 + (int)(m_Rng.NextFloat() * 25.0f);

	Out.m_Direction = m_WanderDir;
	Out.m_Jump = (CurrentTick < m_WanderJumpUntilTick) ? 1 : 0;
	Out.m_Hook = (CurrentTick < m_WanderHookUntilTick) ? 1 : 0;
	SnapTarget(Out, Aim);
	return Guard(pCol, Tuning, SelfCore, Out, PrevInput);
}

// ============================================================================
// Exact obs.ts (214 floats) + humanImitate.ts (10 floats) -> opponent.json MLP
// ============================================================================

void CArgonDdnetAiPlanner::EncodeObs(
	const CCollision *pCol,
	const SSimTee &Self,
	const SSimTee &Enemy,
	int SelfId,
	int EnemyId,
	int Tick,
	const std::vector<SArgonAiProjectile> &vProjectiles,
	float *pOut) const
{
	int i = 0;
	const CCharacterCore &S = Self.m_Core;
	const CCharacterCore &E = Enemy.m_Core;

	pOut[i++] = SafeObs(S.m_Vel.x / 10.0f);
	pOut[i++] = SafeObs(S.m_Vel.y / 10.0f);
	pOut[i++] = IsGroundedPos(pCol, S.m_Pos) ? 1.0f : 0.0f;
	pOut[i++] = SafeObs((float)ComputeJumpsLeft(S, pCol) / 2.0f);
	pOut[i++] = Self.m_FreezeTicks > 0 ? 1.0f : 0.0f;
	pOut[i++] = SafeObs((float)Self.m_FreezeTicks / 150.0f);

	int HookIdx = HookOneHotIndex(S.m_HookState);
	for(int h = 0; h < 4; h++)
		pOut[i++] = (h == HookIdx) ? 1.0f : 0.0f;

	pOut[i++] = SafeObs((S.m_HookPos.x - S.m_Pos.x) / 380.0f);
	pOut[i++] = SafeObs((S.m_HookPos.y - S.m_Pos.y) / 380.0f);
	pOut[i++] = (S.HookedPlayer() == EnemyId) ? 1.0f : 0.0f;

	int WeapIdx = WeaponOneHotIndex(S.m_ActiveWeapon);
	for(int w = 0; w < 5; w++)
		pOut[i++] = (w == WeapIdx) ? 1.0f : 0.0f;

	float OwnAngle = (float)S.m_Angle / 256.0f;
	pOut[i++] = SafeObs(std::cos(OwnAngle));
	pOut[i++] = SafeObs(std::sin(OwnAngle));

	int SinceAttack = std::clamp(Tick - Self.m_AttackTick, 0, ATTACK_COOLDOWN_CAP);
	pOut[i++] = SafeObs((float)SinceAttack / (float)ATTACK_COOLDOWN_CAP);

	vec2 EnPos = Enemy.m_Alive ? E.m_Pos : S.m_Pos;
	vec2 EnVel = Enemy.m_Alive ? E.m_Vel : S.m_Vel;
	pOut[i++] = SafeObs((EnPos.x - S.m_Pos.x) / 512.0f);
	pOut[i++] = SafeObs((EnPos.y - S.m_Pos.y) / 512.0f);
	pOut[i++] = SafeObs(distance(S.m_Pos, EnPos) / 512.0f);
	pOut[i++] = SafeObs((EnVel.x - S.m_Vel.x) / 10.0f);
	pOut[i++] = SafeObs((EnVel.y - S.m_Vel.y) / 10.0f);
	pOut[i++] = (Enemy.m_Alive && Enemy.m_FreezeTicks > 0) ? 1.0f : 0.0f;
	pOut[i++] = Enemy.m_Alive ? 1.0f : 0.0f;
	pOut[i++] = (Enemy.m_Alive && E.HookedPlayer() == SelfId) ? 1.0f : 0.0f;
	if(Enemy.m_Alive)
	{
		float EnAngle = (float)E.m_Angle / 256.0f;
		pOut[i++] = SafeObs(std::cos(EnAngle));
		pOut[i++] = SafeObs(std::sin(EnAngle));
	}
	else
	{
		pOut[i++] = 1.0f;
		pOut[i++] = 0.0f;
	}
	bool Los = Enemy.m_Alive && (pCol->IntersectLine(S.m_Pos, E.m_Pos, nullptr, nullptr) == 0);
	pOut[i++] = Los ? 1.0f : 0.0f;

	for(int r = 0; r < TERRAIN_RAYS; r++)
	{
		float Angle = ((float)r / (float)TERRAIN_RAYS) * 2.0f * PI_F;
		float dx = std::cos(Angle);
		float dy = std::sin(Angle);
		float Dist = TERRAIN_RANGE;
		float NoHook = 0.0f;
		for(float t = TERRAIN_STEP; t <= TERRAIN_RANGE; t += TERRAIN_STEP)
		{
			vec2 P(S.m_Pos.x + dx * t, S.m_Pos.y + dy * t);
			if(pCol->CheckPoint(P))
			{
				Dist = t;
				NoHook = IsNoHookPos(pCol, P) ? 1.0f : 0.0f;
				break;
			}
		}
		pOut[i++] = SafeObs(Dist / TERRAIN_RANGE);
		pOut[i++] = NoHook;
	}

	for(int r = 0; r < HAZARD_RAYS; r++)
	{
		float Angle = ((float)r / (float)HAZARD_RAYS) * 2.0f * PI_F;
		float dx = std::cos(Angle);
		float dy = std::sin(Angle);
		float Hazard = 0.0f;
		for(float t = HAZARD_STEP; t <= HAZARD_RANGE; t += HAZARD_STEP)
		{
			if(IsHazardPos(pCol, vec2(S.m_Pos.x + dx * t, S.m_Pos.y + dy * t)))
			{
				Hazard = 1.0f;
				break;
			}
		}
		pOut[i++] = Hazard;
	}

	int BestIdx = -1, SecondIdx = -1;
	float BestDist = 1e9f, SecondDist = 1e9f;
	for(int p = 0; p < (int)vProjectiles.size(); p++)
	{
		float d = distance(S.m_Pos, vProjectiles[p].m_Pos);
		if(d < BestDist)
		{
			SecondIdx = BestIdx;
			SecondDist = BestDist;
			BestIdx = p;
			BestDist = d;
		}
		else if(d < SecondDist)
		{
			SecondIdx = p;
			SecondDist = d;
		}
	}
	auto WriteProj = [&](int Idx) {
		if(Idx >= 0)
		{
			const auto &Pr = vProjectiles[Idx];
			pOut[i++] = SafeObs((Pr.m_Pos.x - S.m_Pos.x) / 512.0f);
			pOut[i++] = SafeObs((Pr.m_Pos.y - S.m_Pos.y) / 512.0f);
			pOut[i++] = SafeObs(Pr.m_Vel.x / 20.0f);
			pOut[i++] = SafeObs(Pr.m_Vel.y / 20.0f);
		}
		else
		{
			pOut[i++] = 0.0f;
			pOut[i++] = 0.0f;
			pOut[i++] = 0.0f;
			pOut[i++] = 0.0f;
		}
	};
	WriteProj(BestIdx);
	WriteProj(SecondIdx);

	float OriginX = S.m_Pos.x - ((GRID_W - 1) * 0.5f) * TILE_PX;
	float OriginY = S.m_Pos.y - ((GRID_H - 1) * 0.5f) * TILE_PX;
	for(int gy = 0; gy < GRID_H; gy++)
	{
		float py = OriginY + gy * TILE_PX;
		for(int gx = 0; gx < GRID_W; gx++)
		{
			float px = OriginX + gx * TILE_PX;
			vec2 P(px, py);
			float v = 0.0f;
			if(IsHazardPos(pCol, P))
				v = 1.0f;
			else if(pCol->CheckPoint(P) || IsNoHookPos(pCol, P))
				v = 0.5f;
			pOut[i++] = v;
		}
	}

	float CoarseOriginX = S.m_Pos.x - ((COARSE_W - 1) * 0.5f) * COARSE_STEP * TILE_PX;
	float CoarseOriginY = S.m_Pos.y - ((COARSE_H - 1) * 0.5f) * COARSE_STEP * TILE_PX;
	for(int gy = 0; gy < COARSE_H; gy++)
	{
		for(int gx = 0; gx < COARSE_W; gx++)
		{
			float v = 0.0f;
			for(int sy = 0; sy < COARSE_STEP && v < 1.0f; sy++)
			{
				for(int sx = 0; sx < COARSE_STEP && v < 1.0f; sx++)
				{
					vec2 P(
						CoarseOriginX + (gx * COARSE_STEP + sx) * TILE_PX,
						CoarseOriginY + (gy * COARSE_STEP + sy) * TILE_PX);
					if(IsHazardPos(pCol, P))
						v = 1.0f;
					else if(v < 0.5f && (pCol->CheckPoint(P) || IsNoHookPos(pCol, P)))
						v = 0.5f;
				}
			}
			pOut[i++] = v;
		}
	}
}

void CArgonDdnetAiPlanner::EncodeHumanTarget(const CNetObj_PlayerInput &Input, bool Fired, int ActiveWeapon, float *pOut)
{
	pOut[0] = (Input.m_Direction == -1) ? 1.0f : -1.0f;
	pOut[1] = (Input.m_Direction == 0) ? 1.0f : -1.0f;
	pOut[2] = (Input.m_Direction == 1) ? 1.0f : -1.0f;
	pOut[3] = Input.m_Jump ? 1.0f : -1.0f;
	pOut[4] = Input.m_Hook ? 1.0f : -1.0f;
	pOut[5] = Fired ? 1.0f : -1.0f;
	pOut[6] = (ActiveWeapon == WEAPON_HAMMER) ? 1.0f : -1.0f;
	pOut[7] = (ActiveWeapon == WEAPON_HAMMER) ? -1.0f : 1.0f;
	float Len = std::hypot((float)Input.m_TargetX, (float)Input.m_TargetY);
	if(Len > 1e-6f)
	{
		pOut[8] = (float)Input.m_TargetX / Len;
		pOut[9] = (float)Input.m_TargetY / Len;
	}
	else
	{
		pOut[8] = 1.0f;
		pOut[9] = 0.0f;
	}
}

int CArgonDdnetAiPlanner::PredictOpponentDir(
	const CCollision *pCol,
	const SSimTee &Self,
	const SSimTee &Enemy,
	int SelfId,
	int EnemyId,
	int Tick,
	const CNetObj_PlayerInput &EnemyInput,
	const std::vector<SArgonAiProjectile> &vProjectiles) const
{
	if(!m_OpponentDirNet.IsLoaded() || !Enemy.m_Alive)
		return EnemyInput.m_Direction;

	float aIn[CArgonMlp::OPP_IN_SIZE];
	float aOut[CArgonMlp::ACTION_SIZE];
	EncodeObs(pCol, Enemy, Self, EnemyId, SelfId, Tick, vProjectiles, aIn);
	EncodeHumanTarget(EnemyInput, (EnemyInput.m_Fire & 1) != 0, Enemy.m_Core.m_ActiveWeapon, aIn + CArgonMlp::OBS_SIZE);
	m_OpponentDirNet.Forward(aIn, aOut);

	int Best = 0;
	if(aOut[1] > aOut[Best])
		Best = 1;
	if(aOut[2] > aOut[Best])
		Best = 2;
	return Best - 1;
}

// Exact ddnet-ai scriptedAction() from src/env/scripted.ts
CNetObj_PlayerInput CArgonDdnetAiPlanner::ReactiveOpponentInput(const CCollision *pCol, const SSimTee &En, const SSimTee &Me, const CNetObj_PlayerInput &Prev)
{
	CNetObj_PlayerInput Out = {};
	if(!En.m_Alive || !Me.m_Alive || En.m_FreezeTicks > 0)
	{
		Out.m_Fire = (Prev.m_Fire & 1) ? (Prev.m_Fire + 1) : Prev.m_Fire;
		return Out;
	}
	const float Dx = Me.m_Core.m_Pos.x - En.m_Core.m_Pos.x;
	const float Dy = Me.m_Core.m_Pos.y - En.m_Core.m_Pos.y;
	const float Dist = std::hypot(Dx, Dy);
	const float AimDy = (Dist < 60.0f) ? Dy : (Me.m_Core.m_Pos.y + HALF_SIZE - En.m_Core.m_Pos.y);
	const float AimAng = std::atan2(AimDy, Dx);
	Out.m_TargetX = round_to_int(std::cos(AimAng) * 300.0f);
	Out.m_TargetY = round_to_int(std::sin(AimAng) * 300.0f);
	if(Out.m_TargetX == 0 && Out.m_TargetY == 0)
		Out.m_TargetX = 300;

	Out.m_Direction = (Dx > 5.0f) ? 1 : ((Dx < -5.0f) ? -1 : 0);

	const float AheadX = En.m_Core.m_Pos.x + ((Dx >= 0.0f) ? 1.0f : -1.0f) * 24.0f;
	const bool WallAhead = pCol && (pCol->CheckPoint(AheadX, En.m_Core.m_Pos.y) || pCol->CheckPoint(AheadX, En.m_Core.m_Pos.y - 16.0f));
	Out.m_Jump = (WallAhead || Dy < -80.0f) ? 1 : 0;

	const bool Los = !pCol || (pCol->IntersectLine(En.m_Core.m_Pos, Me.m_Core.m_Pos, nullptr, nullptr) == 0);
	Out.m_Hook = (Dist > 80.0f && Dist < 380.0f && Los) ? 1 : 0;

	Out.m_WantedWeapon = ((Dist < 60.0f) ? WEAPON_HAMMER : WEAPON_GUN) + 1;
	Out.m_Fire = (Prev.m_Fire & 1) ? (Prev.m_Fire + 2) : (Prev.m_Fire + 1);
	return Out;
}

// Exact ddnet-ai ceilingRiskKind() from src/plan/threat.ts:110-132
int CArgonDdnetAiPlanner::CeilingRiskKind(const CCollision *pCol, const SSimTee &Me, const SSimTee &En) const
{
	if(!Me.m_Alive || Me.m_FreezeTicks > 0 || !En.m_Alive || En.m_FreezeTicks > 0)
		return 0;
	int Tx = (int)std::floor(Me.m_Core.m_Pos.x / TILE_PX);
	int Ty = (int)std::floor(Me.m_Core.m_Pos.y / TILE_PX);
	if(Tx < 0 || Ty < 0 || Tx >= m_FieldW || Ty >= m_FieldH)
		return 0;
	uint8_t CeilDist = m_vCeilingDist[Ty * m_FieldW + Tx];
	float Sep = distance(Me.m_Core.m_Pos, En.m_Core.m_Pos);
	if(CeilDist != CEILING_NONE && CeilDist <= 8)
	{
		if(Sep < 200.0f && En.m_Core.m_Pos.y >= Me.m_Core.m_Pos.y - 64.0f)
			return 1;
		if(Sep < HOOK_LENGTH - 20.0f && En.m_Core.m_Pos.y <= Me.m_Core.m_Pos.y + 64.0f)
			return 1;
	}
	if(Sep < 200.0f && RestsInFreeze(pCol, Me.m_Core.m_Pos, Me.m_Core.m_Vel) == 0.0f)
	{
		if(LaunchFlightLandsInHazard(pCol, Me.m_Core.m_Pos, En.m_Core.m_Pos, Sep, Me.m_Core.m_Vel) >= 1.0f)
			return 2;
	}
	return 0;
}

// Exact ddnet-ai adversaryInput() from src/plan/threat.ts:178-218
CNetObj_PlayerInput CArgonDdnetAiPlanner::AdversarialOpponentInput(
	const CCollision *pCol,
	const SSimTee &En,
	const SSimTee &Me,
	const CNetObj_PlayerInput &Held,
	int RolloutTick,
	bool &InOutReleasedHook,
	bool &InOutThrewHook,
	bool &InOutPressedFire,
	int &InOutFireState) const
{
	if(RolloutTick < 2)
		return Held;
	if(!En.m_Alive || !Me.m_Alive || En.m_FreezeTicks > 0 || Me.m_FreezeTicks > 0)
	{
		if(InOutReleasedHook && Held.m_Hook != 0)
		{
			CNetObj_PlayerInput Out = Held;
			Out.m_Hook = 0;
			return Out;
		}
		return Held;
	}

	CNetObj_PlayerInput Out = Held;
	if(InOutReleasedHook)
	{
		Out.m_Hook = 0;
	}
	else if(En.m_Core.HookedPlayer() == 0 && Me.m_Core.m_Vel.y < 0.0f)
	{
		int Tx = (int)std::floor(Me.m_Core.m_Pos.x / TILE_PX);
		int Ty = (int)std::floor(Me.m_Core.m_Pos.y / TILE_PX);
		if(Tx >= 0 && Ty >= 0 && Tx < m_FieldW && Ty < m_FieldH)
		{
			uint8_t Cd = m_vCeilingDist[Ty * m_FieldW + Tx];
			if(Cd != CEILING_NONE)
			{
				float Gap = Me.m_Core.m_Pos.y - (float)(Ty - (int)Cd + 1) * TILE_PX;
				float Rise = (Me.m_Core.m_Vel.y * Me.m_Core.m_Vel.y) / (2.0f * 0.5f);
				if(Rise - Gap + 48.0f > 0.0f)
				{
					InOutReleasedHook = true;
					Out.m_Hook = 0;
				}
			}
		}
	}
	else
	{
		vec2 R = Me.m_Core.m_Pos - En.m_Core.m_Pos;
		float Rd = length(R);
		float InvRd = (Rd > 1e-4f) ? (1.0f / Rd) : 1.0f;
		if(InOutThrewHook)
		{
			Out.m_Hook = 1;
			Out.m_TargetX = round_to_int(R.x * InvRd * 300.0f);
			if(Out.m_TargetX == 0)
				Out.m_TargetX = 1;
			Out.m_TargetY = round_to_int(R.y * InvRd * 300.0f);
		}
		else if(Held.m_Hook == 0 && En.m_Core.m_HookState == HOOK_IDLE && En.m_Core.HookedPlayer() != 0 &&
			En.m_Core.m_Pos.y < Me.m_Core.m_Pos.y - 64.0f && Rd < HOOK_LENGTH - 20.0f &&
			pCol->IntersectLineTeleHook(En.m_Core.m_Pos, Me.m_Core.m_Pos, nullptr, nullptr) == 0)
		{
			InOutThrewHook = true;
			Out.m_Hook = 1;
			Out.m_TargetX = round_to_int(R.x * InvRd * 300.0f);
			if(Out.m_TargetX == 0)
				Out.m_TargetX = 1;
			Out.m_TargetY = round_to_int(R.y * InvRd * 300.0f);
		}
	}

	auto PressFire = [](int PrevF, bool On) -> int {
		bool Down = (PrevF & 1) != 0;
		if(On)
			return Down ? (PrevF + 2) : (PrevF + 1);
		return Down ? (PrevF + 1) : PrevF;
	};

	if(InOutPressedFire)
	{
		InOutPressedFire = false;
		InOutFireState = PressFire(InOutFireState, false);
		Out.m_Fire = InOutFireState;
		return Out;
	}

	vec2 D = Me.m_Core.m_Pos - En.m_Core.m_Pos;
	float Sep = length(D);
	if(Sep < PHYSICAL_SIZE * 2.25f && En.m_ReloadTimer == 0)
	{
		if(LaunchFlightLandsInHazard(pCol, Me.m_Core.m_Pos, En.m_Core.m_Pos, Sep, Me.m_Core.m_Vel) >= 1.0f)
		{
			InOutPressedFire = true;
			InOutFireState = PressFire(InOutFireState, true);
			float InvS = (Sep > 1e-4f) ? (1.0f / Sep) : 1.0f;
			Out.m_Fire = InOutFireState;
			Out.m_TargetX = round_to_int(D.x * InvS * 300.0f);
			if(Out.m_TargetX == 0)
				Out.m_TargetX = 1;
			Out.m_TargetY = round_to_int(D.y * InvS * 300.0f);
			Out.m_WantedWeapon = WEAPON_HAMMER + 1;
		}
	}
	return Out;
}
// ============================================================================

CNetObj_PlayerInput CArgonDdnetAiPlanner::DecodeAction(const float *pRaw, const CNetObj_PlayerInput &Prev, bool Airborne)
{
	CNetObj_PlayerInput Dst;
	mem_zero(&Dst, sizeof(Dst));

	int DirIdx = 0;
	if(pRaw[1] > pRaw[DirIdx])
		DirIdx = 1;
	if(pRaw[2] > pRaw[DirIdx])
		DirIdx = 2;
	int HeldIdx = std::clamp(Prev.m_Direction + 1, 0, 2);
	if(DirIdx != HeldIdx && (pRaw[DirIdx] - pRaw[HeldIdx]) < DIRECTION_SWITCH_MARGIN)
		DirIdx = HeldIdx;
	Dst.m_Direction = DirIdx - 1;

	float JumpWanted = pRaw[3];
	if(Prev.m_Jump != 0)
		Dst.m_Jump = (JumpWanted > 0.0f) ? 1 : 0;
	else
		Dst.m_Jump = (JumpWanted > (Airborne ? AIR_JUMP_PRESS_MARGIN : 0.0f)) ? 1 : 0;

	Dst.m_Hook = (pRaw[4] > 0.0f) ? 1 : 0;

	bool Held = (Prev.m_Fire & 1) != 0;
	if(pRaw[5] > 0.0f)
		Dst.m_Fire = Held ? (Prev.m_Fire + 2) : (Prev.m_Fire + 1);
	else
		Dst.m_Fire = Held ? (Prev.m_Fire + 1) : Prev.m_Fire;

	int WantedWeaponId = (pRaw[7] > pRaw[6]) ? WEAPON_GUN : WEAPON_HAMMER;
	Dst.m_WantedWeapon = WantedWeaponId + 1;
	Dst.m_NextWeapon = 0;
	Dst.m_PrevWeapon = 0;
	Dst.m_PlayerFlags = Prev.m_PlayerFlags;

	float ax = std::isfinite(pRaw[8]) ? pRaw[8] : 0.0f;
	float ay = std::isfinite(pRaw[9]) ? pRaw[9] : 0.0f;
	float Len = std::hypot(ax, ay);
	float Wanted = (Len < 1e-6f) ? 0.0f : std::atan2(ay, ax);
	float PrevLen = std::hypot((float)Prev.m_TargetX, (float)Prev.m_TargetY);
	float Current = (PrevLen < 1e-6f) ? Wanted : std::atan2((float)Prev.m_TargetY, (float)Prev.m_TargetX);

	float Delta = WrapAngle(Wanted - Current);
	float Cap = (std::fabs(Delta) >= FLICK_THRESHOLD_RAD) ? FLICK_TURN_RAD : MAX_AIM_TURN_RAD;
	Delta *= AIM_SMOOTHING;
	Delta = std::clamp(Delta, -Cap, Cap);
	SnapTarget(Dst, Current + Delta);
	return Dst;
}

bool CArgonDdnetAiPlanner::HammerWouldHit(vec2 MePos, vec2 EnPos, vec2 EnVel, int TargetX, int TargetY)
{
	float Len = std::hypot((float)TargetX, (float)TargetY);
	if(Len < 1e-6f)
		return false;
	float sx = MePos.x + ((float)TargetX / Len) * PHYSICAL_SIZE * 0.75f;
	float sy = MePos.y + ((float)TargetY / Len) * PHYSICAL_SIZE * 0.75f;
	if(std::hypot(EnPos.x - sx, EnPos.y - sy) < HAMMER_REACH)
		return true;
	return std::hypot(EnPos.x + EnVel.x * 2.0f - sx, EnPos.y + EnVel.y * 2.0f - sy) < HAMMER_REACH;
}

// Exact ddnet-ai ropeIntercept() from src/plan/planner.ts:67-96 (2-iteration wall-clipped hook lead)
vec2 CArgonDdnetAiPlanner::RopeIntercept(const CCollision *pCol, vec2 From, vec2 EnPos, vec2 EnVel)
{
	float X = EnPos.x;
	float Y = EnPos.y;
	const bool Moving = (std::fabs(EnVel.x) + std::fabs(EnVel.y)) > 0.01f;
	for(int i = 0; i < 2 && Moving; i++)
	{
		const float HookSpeed = 80.0f;
		const float t = std::clamp((std::hypot(X - From.x, Y - From.y) - PHYSICAL_SIZE * 1.5f - HookSpeed * 0.5f) / HookSpeed, 0.0f, HOOK_LENGTH / HookSpeed);
		if(!pCol)
		{
			X = EnPos.x + EnVel.x * t;
			Y = EnPos.y + EnVel.y * t;
			continue;
		}
		vec2 ProjPos = EnPos;
		vec2 ProjVel = EnVel;
		for(float Left = t; Left > 0.0f; Left -= 1.0f)
		{
			float f = std::min(1.0f, Left);
			vec2 Step = ProjVel * f;
			pCol->MoveBox(&ProjPos, &Step, vec2(PHYSICAL_SIZE, PHYSICAL_SIZE), vec2(0.0f, 0.0f));
			if(f == 1.0f)
				ProjVel = Step;
		}
		X = ProjPos.x;
		Y = ProjPos.y;
	}
	return vec2(X, Y);
}

bool CArgonDdnetAiPlanner::HookWouldReach(const CCollision *pCol, const SSimTee &Me, const SSimTee &En, float Angle) const
{
	vec2 Dir(std::cos(Angle), std::sin(Angle));
	vec2 To = Me.m_Core.m_Pos + Dir * HOOK_LENGTH;
	vec2 HitPos = To;
	int Hit = pCol->IntersectLineTeleHook(Me.m_Core.m_Pos, To, &HitPos, nullptr);
	bool WallHit = (Hit != 0);
	if(WallHit && Hit != TILE_NOHOOK)
		return true;
	if(!En.m_Alive)
		return false;

	float WallDist = WallHit ? distance(Me.m_Core.m_Pos, HitPos) : HOOK_LENGTH;
	vec2 Meet = RopeIntercept(pCol, Me.m_Core.m_Pos, En.m_Core.m_Pos, En.m_Core.m_Vel);
	vec2 Start = Me.m_Core.m_Pos + Dir * (PHYSICAL_SIZE * 1.5f);
	vec2 End = Me.m_Core.m_Pos + Dir * std::min(HOOK_LENGTH, WallDist);
	vec2 Closest;
	return ClosestPointOnSegment(Start, End, Meet, &Closest) && distance(Meet, Closest) < PHYSICAL_SIZE + 4.0f;
}

// Exact ddnet-ai ropeCatchesSpare(): prevents hooking a friend / !team player standing in the hook line
bool CArgonDdnetAiPlanner::RopeCatchesSpare(const CCollision *pCol, const SSimTee &Me, const SSimTee &En, float Angle, const std::vector<SArgonSpare> &vSpares) const
{
	if(vSpares.empty())
		return false;
	vec2 Dir(std::cos(Angle), std::sin(Angle));
	vec2 HitPos;
	int Hit = pCol->IntersectLineTeleHook(Me.m_Core.m_Pos, Me.m_Core.m_Pos + Dir * HOOK_LENGTH, &HitPos, nullptr);
	float Stop = (Hit != 0) ? distance(Me.m_Core.m_Pos, HitPos) : HOOK_LENGTH;

	auto CatchAlong = [&](vec2 TargetPos) -> float {
		vec2 R = TargetPos - Me.m_Core.m_Pos;
		float Along = R.x * Dir.x + R.y * Dir.y;
		if(Along < 0.0f || Along > HOOK_LENGTH)
			return 1e9f;
		float Perp = std::fabs(R.x * Dir.y - R.y * Dir.x);
		return (Perp <= PHYSICAL_SIZE + 6.0f) ? Along : 1e9f;
	};

	if(En.m_Alive)
		Stop = std::min(Stop, CatchAlong(En.m_Core.m_Pos));
	for(const auto &Sp : vSpares)
		if(CatchAlong(Sp.m_Pos) < Stop)
			return true;
	return false;
}

bool CArgonDdnetAiPlanner::SnapAim(
	const CCollision *pCol,
	const SSimTee &Me,
	const SSimTee &En,
	const SPlanStep &Step,
	const CNetObj_PlayerInput &Prev,
	float PlannedAim,
	float *pOutAngle) const
{
	if(Step.m_Hook != 1 || !Me.m_Alive || !En.m_Alive || Me.m_Core.m_HookState != HOOK_IDLE)
		return false;

	const float ExecAim = ExecutedAimAngle(Prev, PlannedAim);
	vec2 Meet = RopeIntercept(pCol, Me.m_Core.m_Pos, En.m_Core.m_Pos, En.m_Core.m_Vel);
	vec2 Rel = Meet - Me.m_Core.m_Pos;
	float Dist = length(Rel);
	if(Dist < 1.0f || Dist > HOOK_LENGTH)
		return false;

	vec2 Dir(std::cos(ExecAim), std::sin(ExecAim));
	float Along = Rel.x * Dir.x + Rel.y * Dir.y;
	float Perp = std::fabs(Rel.x * Dir.y - Rel.y * Dir.x);
	if(Along < 0.0f || Perp > PHYSICAL_SIZE * 2.0f)
		return false;

	vec2 HitPos;
	int Hit = pCol->IntersectLineTeleHook(Me.m_Core.m_Pos, Meet, &HitPos, nullptr);
	if(Hit != 0 && distance(Me.m_Core.m_Pos, HitPos) < Dist - 4.0f)
		return false;

	if(Perp >= PHYSICAL_SIZE + 2.0f)
	{
		vec2 GrabPos;
		int GrabHit = pCol->IntersectLineTeleHook(Me.m_Core.m_Pos, Me.m_Core.m_Pos + Dir * HOOK_LENGTH, &GrabPos, nullptr);
		if(GrabHit != 0 && GrabHit != TILE_NOHOOK)
			return false;
	}

	float Turn = std::clamp(WrapAngle(std::atan2(Rel.y, Rel.x) - ExecAim), -SNAP_MAX_RAD, SNAP_MAX_RAD);
	float Angle = ExecAim + Turn;
	if(Prev.m_TargetX != 0 || Prev.m_TargetY != 0)
	{
		float StepTurn = WrapAngle(Angle - std::atan2((float)Prev.m_TargetY, (float)Prev.m_TargetX));
		if(std::fabs(StepTurn) > MAX_AIM_TURN_RAD)
			return false;
	}
	vec2 SnapHit;
	int SnapCol = pCol->IntersectLineTeleHook(Me.m_Core.m_Pos, Me.m_Core.m_Pos + vec2(std::cos(Angle), std::sin(Angle)) * Dist, &SnapHit, nullptr);
	if(SnapCol != 0 && distance(Me.m_Core.m_Pos, SnapHit) < Dist - 4.0f)
		return false;
	*pOutAngle = Angle;
	return true;
}

// Exact ddnet-ai thawEscapable() from src/plan/planner.ts:2770-2817 & 1104-1157
// Tests if hammering a frozen enemy lets them escape freeze via idle/strafe/jump/up-hook/rope-on-us!
bool CArgonDdnetAiPlanner::ThawEscapable(CCollision *pCol, const CTuningParams &Tuning, const SSimTee &En, vec2 MePos, bool Strict) const
{
	if(!pCol || !En.m_Alive)
		return false;

	if(m_pMemoCollision != pCol)
	{
		m_pMemoCollision = pCol;
		for(auto &E : m_aThawMemo)
			E = SThawMemoEntry{};
		for(auto &E : m_aLaunchMemo)
			E = SLaunchMemoEntry{};
	}

	const int Qx = round_to_int(En.m_Core.m_Pos.x * 0.25f);
	const int Qy = round_to_int(En.m_Core.m_Pos.y * 0.25f);
	const int Vx = round_to_int(En.m_Core.m_Vel.x);
	const int Vy = round_to_int(En.m_Core.m_Vel.y);
	const int Rx = round_to_int((En.m_Core.m_Pos.x - MePos.x) * 0.125f);
	const int Ry = round_to_int((En.m_Core.m_Pos.y - MePos.y) * 0.125f);
	const int Jl = ComputeJumpsLeft(En.m_Core, pCol);
	const int Fgt = (En.m_FreezeTicks > 40) ? 1 : 0;
	uint64_t ThawKey = 14695981039346656037ULL;
	auto MixThaw = [&](uint64_t v) {
		ThawKey ^= v;
		ThawKey *= 1099511628211ULL;
	};
	MixThaw((uint64_t)(Strict ? 1 : 0));
	MixThaw((uint64_t)(uint32_t)Qx);
	MixThaw((uint64_t)(uint32_t)Qy);
	MixThaw((uint64_t)(uint32_t)Vx);
	MixThaw((uint64_t)(uint32_t)Vy);
	MixThaw((uint64_t)(uint32_t)Rx);
	MixThaw((uint64_t)(uint32_t)Ry);
	MixThaw((uint64_t)(uint32_t)Jl);
	MixThaw((uint64_t)(uint32_t)Fgt);
	const size_t Slot = (size_t)(ThawKey & 511ULL);
	if(m_aThawMemo[Slot].m_Valid && m_aThawMemo[Slot].m_Key == ThawKey)
		return m_aThawMemo[Slot].m_Escapable;

	auto CacheReturn = [&](bool Val) -> bool {
		m_aThawMemo[Slot] = {ThawKey, true, Val};
		return Val;
	};

	const float Sep = std::max(1.0f, distance(En.m_Core.m_Pos, MePos));
	// Fast path: if passive knockback doesn't even land in freeze, idle escape definitely succeeds!
	if(LaunchFlightLandsInHazard(pCol, En.m_Core.m_Pos, MePos, Sep, En.m_Core.m_Vel) == 0.0f)
		return CacheReturn(true);

	const float Hx = (En.m_Core.m_Pos.x - MePos.x) / Sep;
	const float Hy = (En.m_Core.m_Pos.y - MePos.y) / Sep;
	const vec2 B(Hx, Hy - 1.1f);
	const float BL = std::max(1e-6f, length(B));
	const float Strength = ((float)Tuning.m_HammerStrength > 0.0f) ? (float)Tuning.m_HammerStrength : 1.0f;
	const int MoveRestr = pCol->GetMoveRestrictions(En.m_Core.m_Pos);
	const vec2 Temp = ClampVel(MoveRestr, En.m_Core.m_Vel + (B / BL) * 10.0f);
	const vec2 Force((Temp.x - En.m_Core.m_Vel.x) * Strength, (-1.0f + (Temp.y - En.m_Core.m_Vel.y)) * Strength);
	const vec2 KnockedVel = ClampVel(MoveRestr, En.m_Core.m_Vel + Force);

	auto TestEscape = [&](int Dir, int JumpMode, int Hook, int Tx, int Ty) -> bool {
		CWorldCore World;
		CTeamsCore Teams;
		Teams.Reset();
		CCharacterCore Victim = En.m_Core;
		DetachAndResetSimCore(Victim, pCol, &Teams, 0);
		Victim.m_HookState = HOOK_IDLE;
		Victim.m_Vel = KnockedVel;
		Victim.SetCoreWorld(&World, pCol, &Teams);
		World.m_apCharacters[0] = &Victim;

		CCharacterCore Attacker;
		Attacker.Reset();
		if(Strict)
		{
			Attacker.Init(&World, pCol, &Teams);
			Attacker.m_Id = 1;
			Attacker.m_Pos = MePos;
			Attacker.m_Vel = vec2(0.0f, 0.0f);
			Attacker.m_Tuning = Tuning;
			World.m_apCharacters[1] = &Attacker;
		}

		for(int t = 0; t < 40; t++)
		{
			CNetObj_PlayerInput In = {};
			In.m_Direction = Dir;
			if(JumpMode == 1)
				In.m_Jump = (t == 0 || t == 6) ? 1 : 0;
			else if(JumpMode == 2)
				In.m_Jump = ((t & 1) == 0) ? 1 : 0;
			In.m_Hook = Hook;
			In.m_TargetX = Tx;
			In.m_TargetY = Ty;
			Victim.m_Input = In;
			ApplyJumpRules(Victim);
			Victim.Tick(true, !Strict);
			if(Strict)
			{
				Attacker.m_Input = {};
				Attacker.Tick(true, false);
				Victim.TickDeferred();
				Attacker.TickDeferred();
			}
			Victim.Move();
			if(IsHazardPos(pCol, Victim.m_Pos))
				return false; // Caught in freeze/death -> this escape failed
		}
		return true; // Survived all 40 ticks -> escapable!
	};

	// Exact THAW_ESCAPES (9 lines: idle, L, R, jump+dir x3, hook-up x3)
	if(TestEscape(0, 0, 0, 0, -300))
		return CacheReturn(true);
	for(int d : {-1, 1})
		if(TestEscape(d, 0, 0, 0, -300))
			return CacheReturn(true);
	for(int d : {0, -1, 1})
		if(TestEscape(d, 1, 0, 0, -300))
			return CacheReturn(true);
	for(int ax : {0, -1, 1})
		if(TestEscape(ax, 2, 1, ax * 200, -300))
			return CacheReturn(true);

	// Exact ropeEscapes when noThawRope is active (hook attacker tee to stay out of freeze)
	if(Strict)
	{
		int Rx2 = round_to_int(MePos.x - En.m_Core.m_Pos.x);
		if(Rx2 == 0)
			Rx2 = 1;
		int Ry2 = round_to_int(MePos.y - En.m_Core.m_Pos.y);
		for(int d : {0, -1, 1})
		{
			if(TestEscape(d, 0, 1, Rx2, Ry2))
				return CacheReturn(true);
			if(TestEscape(d, 2, 1, Rx2, Ry2))
				return CacheReturn(true);
		}
	}
	return CacheReturn(false);
}

CNetObj_PlayerInput CArgonDdnetAiPlanner::StepToInput(
	CCollision *pCol,
	const CTuningParams &Tuning,
	const SPlanStep &Step,
	const CNetObj_PlayerInput &Prev,
	float EnemyDist,
	bool HookOk,
	vec2 MePos,
	const SSimTee &En,
	bool HookedEnemy,
	float Aim,
	bool Snapped,
	const SArgonAiConfig &Cfg) const
{
	float aRaw[CArgonMlp::ACTION_SIZE] = {};
	aRaw[0] = (Step.m_Dir == -1) ? 1.0f : -1.0f;
	aRaw[1] = (Step.m_Dir == 0) ? 1.0f : -1.0f;
	aRaw[2] = (Step.m_Dir == 1) ? 1.0f : -1.0f;
	aRaw[3] = Step.m_Jump ? 1.0f : -1.0f;
	aRaw[4] = (Step.m_Hook && HookOk) ? 1.0f : -1.0f;
	aRaw[6] = 1.0f;
	aRaw[7] = -1.0f;
	aRaw[8] = std::cos(Aim);
	aRaw[9] = std::sin(Aim);

	const vec2 EnPos = En.m_Core.m_Pos;
	const vec2 EnVel = En.m_Core.m_Vel;
	const bool EnFrozen = (En.m_FreezeTicks > 0);

	float HammerMaxRange = Cfg.m_FastHammer ? 92.0f : 80.0f;
	bool CanSwing = Cfg.m_AllowHammer && (EnemyDist <= HammerMaxRange);
	if(CanSwing && Step.m_Fire != 0)
	{
		aRaw[5] = -1.0f;
		CNetObj_PlayerInput Dry = DecodeAction(aRaw, Prev, false);
		if(Snapped)
			SnapTarget(Dry, Aim);
		CanSwing = HammerWouldHit(MePos, EnPos, EnVel, Dry.m_TargetX, Dry.m_TargetY);
	}
	if(CanSwing && Step.m_Fire != 0 && Cfg.m_NoHammerUnfreeze && EnFrozen)
	{
		if((Cfg.m_NoThawRope && HookedEnemy && Step.m_Hook != 0) ||
			ThawEscapable(pCol, Tuning, En, MePos, Cfg.m_NoThawRope))
			CanSwing = false;
	}
	// Exact ddnet-ai spares check: never hammer if a friend / !team player is inside our hammer swing!
	if(CanSwing && Step.m_Fire != 0 && !Cfg.m_vSpares.empty())
	{
		aRaw[5] = -1.0f;
		CNetObj_PlayerInput Dry = DecodeAction(aRaw, Prev, false);
		if(Snapped)
			SnapTarget(Dry, Aim);
		for(const auto &Sp : Cfg.m_vSpares)
		{
			if(distance(MePos, Sp.m_Pos) <= LAUNCH_REACH_PX * 1.5f &&
				HammerWouldHit(MePos, Sp.m_Pos, Sp.m_Vel, Dry.m_TargetX, Dry.m_TargetY))
			{
				CanSwing = false;
				break;
			}
		}
	}

	aRaw[5] = (Step.m_Fire && CanSwing) ? 1.0f : -1.0f;
	CNetObj_PlayerInput Out = DecodeAction(aRaw, Prev, false);
	if(Snapped)
		SnapTarget(Out, Aim);
	return Out;
}

float CArgonDdnetAiPlanner::DragCrossesHazard(const CCollision *pCol, vec2 At, vec2 From, float Sep) const
{
	if(Sep < 1e-3f)
		return 0.0f;
	vec2 Dir = (From - At) / Sep;
	static const float aSteps[3] = {TILE_PX, 2.0f * TILE_PX, 3.0f * TILE_PX};
	for(float Px : aSteps)
	{
		if(Px >= Sep)
			return 0.0f;
		vec2 P = At + Dir * Px;
		if(pCol->CheckPoint(P))
			return 0.0f;
		if(IsHazardPos(pCol, P))
			return 1.0f;
	}
	return 0.0f;
}

float CArgonDdnetAiPlanner::LaunchLandsInHazard(const CCollision *pCol, vec2 At, vec2 From, float Sep) const
{
	float hx = (Sep > 0.0f) ? (At.x - From.x) / Sep : 0.0f;
	float hy = (Sep > 0.0f) ? (At.y - From.y) / Sep : -1.0f;
	float bx = hx;
	float by = hy - 1.1f;
	float bl = std::hypot(bx, by);
	if(bl < 1e-6f)
		bl = 1.0f;
	vec2 Dir(bx / bl, by / bl);
	static const float aSteps[3] = {3.0f * TILE_PX, 5.0f * TILE_PX, 7.0f * TILE_PX};
	for(float Px : aSteps)
	{
		vec2 P = At + Dir * Px;
		if(pCol->CheckPoint(P))
			return 0.0f;
		if(IsHazardPos(pCol, P))
			return 1.0f;
	}
	return 0.0f;
}

// Exact ddnet-ai launchFlightLandsInHazard() (planner.ts:995-1080) with LaunchMemo caching
float CArgonDdnetAiPlanner::LaunchFlightLandsInHazard(const CCollision *pCol, vec2 At, vec2 From, float Sep, vec2 Vel) const
{
	if(m_pMemoCollision != pCol)
	{
		m_pMemoCollision = pCol;
		for(auto &E : m_aThawMemo)
			E = SThawMemoEntry{};
		for(auto &E : m_aLaunchMemo)
			E = SLaunchMemoEntry{};
	}
	uint64_t LKey = 14695981039346656037ULL;
	auto MixL = [&](uint64_t v) {
		LKey ^= v;
		LKey *= 1099511628211ULL;
	};
	MixL((uint64_t)(uint32_t)round_to_int(At.x * 0.25f));
	MixL((uint64_t)(uint32_t)round_to_int(At.y * 0.25f));
	MixL((uint64_t)(uint32_t)round_to_int(From.x * 0.25f));
	MixL((uint64_t)(uint32_t)round_to_int(From.y * 0.25f));
	MixL((uint64_t)(uint32_t)round_to_int(Vel.x * 2.0f));
	MixL((uint64_t)(uint32_t)round_to_int(Vel.y * 2.0f));
	const size_t Slot = (size_t)(LKey & 511ULL);
	if(m_aLaunchMemo[Slot].m_Valid && m_aLaunchMemo[Slot].m_Key == LKey)
		return m_aLaunchMemo[Slot].m_Result;

	float hx = (Sep > 0.0f) ? (At.x - From.x) / Sep : 0.0f;
	float hy = (Sep > 0.0f) ? (At.y - From.y) / Sep : -1.0f;
	float bx = hx;
	float by = hy - 1.1f;
	float bl = std::hypot(bx, by);
	if(bl < 1e-6f)
		bl = 1.0f;
	float vx = Vel.x + (10.0f * bx) / bl;
	float vy = Vel.y + (-1.0f + (10.0f * by) / bl);
	float x = At.x;
	float y = At.y;
	bool Grounded = IsGroundedPos(pCol, At);

	for(int t = 0; t < 40; t++)
	{
		vy += 0.5f;
		vx *= Grounded ? 0.5f : 0.95f;
		Grounded = false;

		int n = std::max(1, (int)std::ceil(std::max(std::fabs(vx), std::fabs(vy)) / 16.0f));
		float sx = vx / (float)n;
		float sy = vy / (float)n;
		for(int i = 0; i < n; i++)
		{
			if(sx != 0.0f)
			{
				if(pCol->TestBox(vec2(x + sx, y), vec2(PHYSICAL_SIZE, PHYSICAL_SIZE)))
					vx = 0.0f;
				else
					x += sx;
			}
			bool Landed = false;
			if(sy != 0.0f)
			{
				if(pCol->TestBox(vec2(x, y + sy), vec2(PHYSICAL_SIZE, PHYSICAL_SIZE)))
				{
					Landed = (vy > 0.0f);
					vy = 0.0f;
				}
				else
				{
					y += sy;
				}
			}
			if(IsHazardPos(pCol, vec2(x, y)))
			{
				m_aLaunchMemo[Slot] = {LKey, true, 1.0f};
				return 1.0f;
			}
			if(Landed)
			{
				m_aLaunchMemo[Slot] = {LKey, true, 0.0f};
				return 0.0f;
			}
		}
	}
	m_aLaunchMemo[Slot] = {LKey, true, 0.0f};
	return 0.0f;
}

float CArgonDdnetAiPlanner::RestsInFreeze(const CCollision *pCol, vec2 Pos, vec2 Vel) const
{
	if(IsHazardPos(pCol, Pos))
		return 1.0f;
	vec2 P = Pos;
	vec2 V = Vel;
	for(int t = 0; t < 18; t++)
	{
		V.y += 0.5f;
		V.x *= 0.95f;
		P += V;
		if(IsHazardPos(pCol, P))
			return 1.0f;
		if(pCol->CheckPoint(P))
			return 0.0f;
	}
	return 0.0f;
}

float CArgonDdnetAiPlanner::FlightEndsInHazard(const CCollision *pCol, vec2 Pos, vec2 Vel) const
{
	bool Grounded = IsGroundedPos(pCol, Pos);
	static const int aTicks[4] = {6, 12, 18, 24};
	for(int t : aTicks)
	{
		float x = Pos.x + Vel.x * (float)t;
		float y = Grounded ? Pos.y : (Pos.y + Vel.y * (float)t + 0.5f * 0.5f * (float)(t * t));
		vec2 P(x, y);
		if(pCol->CheckPoint(P))
			return 0.0f;
		if(IsHazardPos(pCol, P))
			return 1.0f;
	}
	return 0.0f;
}

bool CArgonDdnetAiPlanner::InRopeThreat(const CCollision *pCol, const SSimTee &Me, const SSimTee &En, int EnSimId, int SelfSimId, float Sep) const
{
	if(!Me.m_Alive || Me.m_FreezeTicks > 0 || !En.m_Alive || En.m_FreezeTicks > 0)
		return false;
	if(En.m_Core.HookedPlayer() == SelfSimId || En.m_Core.m_HookState < HOOK_RETRACTED || En.m_Core.m_HookState > HOOK_RETRACT_END)
		return false;
	if(Sep <= 70.0f || Sep >= 360.0f)
		return false;
	float Dy = Me.m_Core.m_Pos.y - En.m_Core.m_Pos.y;
	if(Dy <= 16.0f)
	{
		if(Dy <= -16.0f)
			return false;
		if(IsGroundedPos(pCol, Me.m_Core.m_Pos))
			return false;
	}
	(void)EnSimId;
	return pCol->IntersectLineTeleHook(En.m_Core.m_Pos, Me.m_Core.m_Pos, nullptr, nullptr) == 0;
}

// ============================================================================
// Native DDNet CWorldCore / CCharacterCore Physics Stepper
// ============================================================================

void CArgonDdnetAiPlanner::StepSimPair(
	CCollision *pCol,
	const CTuningParams &Tuning,
	CWorldCore &World,
	SSimTee &Me,
	SSimTee &En,
	SSimTee *pPartner,
	const CNetObj_PlayerInput &MeIn,
	const CNetObj_PlayerInput &EnIn,
	int &OutSelfHammerMiss,
	int &OutEnemyHammerHit,
	bool &OutEnemyDied,
	bool &OutSelfDied,
	SSimTee *pThirds,
	const CNetObj_PlayerInput *pThirdIns,
	int NumThirds) const
{
	OutSelfHammerMiss = 0;
	OutEnemyHammerHit = 0;
	OutEnemyDied = false;
	OutSelfDied = false;

	auto StepOne = [&](SSimTee &T, const CNetObj_PlayerInput &In) {
		if(!T.m_Alive)
			return;
		if(T.m_ReloadTimer > 0)
			T.m_ReloadTimer--;
		bool Frozen = (T.m_FreezeTicks > 0);
		if(Frozen)
		{
			T.m_Core.m_Input = {};
			T.m_Core.m_Input.m_TargetX = In.m_TargetX;
			T.m_Core.m_Input.m_TargetY = In.m_TargetY;
		}
		else
		{
			T.m_Core.m_Input = In;
		}
		ApplyJumpRules(T.m_Core);
		T.m_Core.Tick(!Frozen, false);
	};

	StepOne(Me, MeIn);
	StepOne(En, EnIn);
	if(pPartner && pPartner->m_Alive)
	{
		CNetObj_PlayerInput Idle = {};
		StepOne(*pPartner, Idle);
	}
	for(int ti = 0; ti < NumThirds; ti++)
	{
		if(pThirds[ti].m_Alive)
			StepOne(pThirds[ti], pThirdIns ? pThirdIns[ti] : CNetObj_PlayerInput{});
	}

	if(Me.m_Alive)
		Me.m_Core.TickDeferred();
	if(En.m_Alive)
		En.m_Core.TickDeferred();
	if(pPartner && pPartner->m_Alive)
		pPartner->m_Core.TickDeferred();
	for(int ti = 0; ti < NumThirds; ti++)
		if(pThirds[ti].m_Alive)
			pThirds[ti].m_Core.TickDeferred();

	if(Me.m_Alive)
		Me.m_Core.Move();
	if(En.m_Alive)
		En.m_Core.Move();
	if(pPartner && pPartner->m_Alive)
		pPartner->m_Core.Move();
	for(int ti = 0; ti < NumThirds; ti++)
		if(pThirds[ti].m_Alive)
			pThirds[ti].m_Core.Move();

	auto ProcessHammer = [&](SSimTee &Attacker, SSimTee &Target, const CNetObj_PlayerInput &In, bool IsSelf) {
		if(!Attacker.m_Alive || Attacker.m_FreezeTicks > 0 || Attacker.m_Core.m_HammerHitDisabled)
		{
			Attacker.m_PrevFire = In.m_Fire;
			return;
		}
		int Presses = CountInput(Attacker.m_PrevFire, In.m_Fire).m_Presses;
		Attacker.m_PrevFire = In.m_Fire;
		if(Presses <= 0 || Attacker.m_ReloadTimer > 0)
			return;

		int Weapon = (In.m_WantedWeapon > 0) ? (In.m_WantedWeapon - 1) : Attacker.m_Core.m_ActiveWeapon;
		if(Weapon != WEAPON_HAMMER)
			return;

		vec2 Aim((float)In.m_TargetX, (float)In.m_TargetY);
		float Len = length(Aim);
		vec2 Dir = (Len > 1e-6f) ? (Aim / Len) : vec2(1.0f, 0.0f);
		vec2 StrikeStart = Attacker.m_Core.m_Pos + Dir * (PHYSICAL_SIZE * 0.75f);

		bool HitAny = false;
		if(Target.m_Alive && distance(Target.m_Core.m_Pos, StrikeStart) < HAMMER_REACH)
		{
			vec2 Diff = Target.m_Core.m_Pos - Attacker.m_Core.m_Pos;
			float DL = length(Diff);
			vec2 HDir = (DL > 1e-6f) ? (Diff / DL) : vec2(0.0f, -1.0f);
			vec2 B(HDir.x, HDir.y - 1.1f);
			float BL = length(B);
			if(BL < 1e-6f)
				BL = 1.0f;
			float Strength = (float)Tuning.m_HammerStrength;
			if(Strength <= 0.0f)
				Strength = 1.0f;
			int MoveRestr = pCol->GetMoveRestrictions(Target.m_Core.m_Pos);
			vec2 Temp = ClampVel(MoveRestr, Target.m_Core.m_Vel + (B / BL) * 10.0f);
			vec2 Force((Temp.x - Target.m_Core.m_Vel.x) * Strength, (-1.0f + (Temp.y - Target.m_Core.m_Vel.y)) * Strength);
			Target.m_Core.m_Vel = ClampVel(MoveRestr, Target.m_Core.m_Vel + Force);
			if(Target.m_FreezeTicks > 0)
				Target.m_FreezeTicks = 0;
			HitAny = true;
			if(!IsSelf)
				OutEnemyHammerHit++;
		}

		Attacker.m_ReloadTimer = HitAny ? 16 : 6;
		if(IsSelf && !HitAny)
			OutSelfHammerMiss++;
	};

	ProcessHammer(Me, En, MeIn, true);
	ProcessHammer(En, Me, EnIn, false);

	auto HandleTiles = [&](SSimTee &T, bool &DiedFlag) {
		if(!T.m_Alive)
			return;
		if(IsDeathPos(pCol, T.m_Core.m_Pos))
		{
			T.m_Alive = false;
			T.m_Core.m_HookState = HOOK_IDLE;
			T.m_Core.SetHookedPlayer(-1);
			DiedFlag = true;
			return;
		}
		if(IsFreezePos(pCol, T.m_Core.m_Pos))
		{
			T.m_FreezeTicks = 150;
			T.m_Core.m_HookState = HOOK_IDLE;
			T.m_Core.SetHookedPlayer(-1);
		}
		else if(IsUnfreezePos(pCol, T.m_Core.m_Pos))
		{
			T.m_FreezeTicks = 0;
		}
		else if(T.m_FreezeTicks > 0)
		{
			T.m_FreezeTicks--;
		}
	};

	HandleTiles(Me, OutSelfDied);
	HandleTiles(En, OutEnemyDied);
	if(pPartner && pPartner->m_Alive)
	{
		bool DummyDied = false;
		HandleTiles(*pPartner, DummyDied);
	}
	for(int ti = 0; ti < NumThirds; ti++)
	{
		if(pThirds[ti].m_Alive)
		{
			bool DummyDied = false;
			HandleTiles(pThirds[ti], DummyDied);
		}
	}
	(void)World;
}

// ============================================================================
// Exact planner.ts EvaluatePlan + CEM + Wide/Movement/Throw/WallSwing/AirChain
// ============================================================================

float CArgonDdnetAiPlanner::EvaluatePlan(
	CCollision *pCol,
	const CTuningParams &Tuning,
	const SSimTee &StartMe,
	const SSimTee &StartEn,
	const SSimTee *pStartPartner,
	bool PartnerStartFrozen,
	const CNetObj_PlayerInput &PrevInput,
	const std::vector<SPlanStep> &vPlan,
	const std::vector<int> &vStepTicks,
	const CNetObj_PlayerInput &EnemyInput,
	int EnemyMode,
	int LateTicks,
	const SArgonAiConfig &Cfg,
	float SelfFreezeBias,
	int *pOutSelfOut,
	int *pOutEnemyOut,
	bool *pOutEnemySealed,
	float *pOutMinGap,
	int *pOutSelfOutAt) const
{
	CWorldCore World;
	CTeamsCore Teams;
	Teams.Reset();
	SSimTee Me = StartMe;
	SSimTee En = StartEn;
	SSimTee Partner;
	SSimTee *pPartner = nullptr;

	const int MeLiveId = StartMe.m_Core.m_Id;
	const int EnLiveId = StartEn.m_Core.m_Id;
	const int PartnerLiveId = (pStartPartner && pStartPartner->m_Alive) ? pStartPartner->m_Core.m_Id : -1;
	const int MeOrigHooked = StartMe.m_Core.HookedPlayer();
	const int EnOrigHooked = StartEn.m_Core.HookedPlayer();

	auto RemapHook = [&](int OrigHooked) -> int {
		if(OrigHooked < 0)
			return -1;
		if(OrigHooked == MeLiveId)
			return 0;
		if(OrigHooked == EnLiveId && En.m_Alive)
			return 1;
		if(PartnerLiveId >= 0 && OrigHooked == PartnerLiveId)
			return 2;
		return -1;
	};

	const int MeNewHooked = RemapHook(MeOrigHooked);
	const int EnNewHooked = RemapHook(EnOrigHooked);

	DetachAndResetSimCore(Me.m_Core, pCol, &Teams, 0);
	if(MeOrigHooked >= 0 && MeNewHooked < 0 && Me.m_Core.m_HookState == HOOK_GRABBED)
		Me.m_Core.m_HookState = HOOK_IDLE;
	Me.m_Core.SetCoreWorld(&World, pCol, &Teams);
	World.m_apCharacters[0] = &Me.m_Core;

	DetachAndResetSimCore(En.m_Core, pCol, &Teams, 1);
	if(EnOrigHooked >= 0 && EnNewHooked < 0 && En.m_Core.m_HookState == HOOK_GRABBED)
		En.m_Core.m_HookState = HOOK_IDLE;
	En.m_Core.SetCoreWorld(&World, pCol, &Teams);
	World.m_apCharacters[1] = En.m_Alive ? &En.m_Core : nullptr;

	if(pStartPartner && pStartPartner->m_Alive)
	{
		Partner = *pStartPartner;
		DetachAndResetSimCore(Partner.m_Core, pCol, &Teams, 2);
		if(Partner.m_Core.m_HookState == HOOK_GRABBED)
			Partner.m_Core.m_HookState = HOOK_IDLE;
		Partner.m_Core.SetCoreWorld(&World, pCol, &Teams);
		World.m_apCharacters[2] = &Partner.m_Core;
		pPartner = &Partner;
	}

	if(MeNewHooked >= 0 && MeNewHooked != 0)
		Me.m_Core.SetHookedPlayer(MeNewHooked);
	if(En.m_Alive && EnNewHooked >= 0 && EnNewHooked != 1)
		En.m_Core.SetHookedPlayer(EnNewHooked);

	// Up to 2 nearby non-target third tees (planOthers = 2 from bot.ts / planner.ts)
	SSimTee aThirds[2];
	CNetObj_PlayerInput aThirdIns[2] = {};
	int NumThirds = 0;
	for(size_t ti = 0; ti < Cfg.m_vThirdTees.size() && NumThirds < 2; ti++)
	{
		int Id = 3 + NumThirds;
		aThirds[NumThirds].m_Core = Cfg.m_vThirdTees[ti].m_Core;
		if(aThirds[NumThirds].m_Core.m_Jumps <= 0)
			aThirds[NumThirds].m_Core.m_Jumps = 2;
		aThirds[NumThirds].m_Alive = true;
		aThirds[NumThirds].m_FreezeTicks = Cfg.m_vThirdTees[ti].m_FreezeTicks;
		aThirdIns[NumThirds] = Cfg.m_vThirdTees[ti].m_Input;
		DetachAndResetSimCore(aThirds[NumThirds].m_Core, pCol, &Teams, Id);
		if(aThirds[NumThirds].m_Core.m_HookState == HOOK_GRABBED)
			aThirds[NumThirds].m_Core.m_HookState = HOOK_IDLE;
		aThirds[NumThirds].m_Core.SetCoreWorld(&World, pCol, &Teams);
		World.m_apCharacters[Id] = &aThirds[NumThirds].m_Core;
		NumThirds++;
	}

	float Score = 0.0f;
	CNetObj_PlayerInput Input = PrevInput;
	CNetObj_PlayerInput OppInput = EnemyInput;
	int PrevDir = PrevInput.m_Direction;
	for(const auto &St : vPlan)
	{
		if(St.m_Dir != PrevDir)
			Score -= 0.4f;
		PrevDir = St.m_Dir;
	}

	bool HookWasFlying = false;
	bool HookGrabbed = false;
	bool HeldEnemy = (Cfg.m_HookReleaseCost > 0.0f && Me.m_Core.HookedPlayer() == 1);
	int SelfOut = 0;
	int EnemyOut = 0;
	int SelfOutAt = -1;
	float MinGap = EDGE_GAP_PX;
	bool AdvReleasedHook = false;
	bool AdvThrewHook = false;
	bool AdvPressedFire = false;
	int AdvFireState = EnemyInput.m_Fire;

	// Exact ddnet-ai lateGuard probe: replay PrevInput for LateTicks before executing vPlan
	for(int lt = 0; lt < LateTicks; lt++)
	{
		if(EnemyMode == 2)
			OppInput = AdversarialOpponentInput(pCol, En, Me, EnemyInput, lt, AdvReleasedHook, AdvThrewHook, AdvPressedFire, AdvFireState);
		else if(EnemyMode == 1)
			OppInput = ReactiveOpponentInput(pCol, En, Me, OppInput);

		int DummyMiss = 0, DummyEnHit = 0;
		bool DummyEnDied = false, DummySelfDied = false;
		StepSimPair(pCol, Tuning, World, Me, En, pPartner, Input, OppInput, DummyMiss, DummyEnHit, DummyEnDied, DummySelfDied);
		if(!Me.m_Alive || Me.m_FreezeTicks > 0)
		{
			SelfOut++;
			if(SelfOutAt < 0)
				SelfOutAt = 0;
		}
		if(!En.m_Alive || En.m_FreezeTicks > 0)
			EnemyOut++;
	}

	const float StartEnemyNear = En.m_Alive ? HazardNearness(En.m_Core.m_Pos) : 0.0f;
	float PrevEnemyNear = StartEnemyNear;
	const bool VictimRests = En.m_Alive && En.m_FreezeTicks > 0 && RestsInFreeze(pCol, En.m_Core.m_Pos, En.m_Core.m_Vel) > 0.0f;
	int RolloutTick = 0;

	const int NumSteps = (int)vPlan.size();
	for(int s = 0; s < NumSteps; s++)
	{
		const SPlanStep &St = vPlan[s];
		float EnemyDist = (Me.m_Alive && En.m_Alive) ? distance(Me.m_Core.m_Pos, En.m_Core.m_Pos) : 0.0f;
		float Aim = St.m_Aim;
		if(Me.m_Alive && En.m_Alive)
			Aim += std::atan2(En.m_Core.m_Pos.y - Me.m_Core.m_Pos.y, En.m_Core.m_Pos.x - Me.m_Core.m_Pos.x);

		float SnapAngle = Aim;
		bool Snapped = SnapAim(pCol, Me, En, St, Input, Aim, &SnapAngle);
		if(Snapped)
			Aim = SnapAngle;

		bool AlreadyOut = (Me.m_Core.m_HookState == HOOK_FLYING || Me.m_Core.m_HookState == HOOK_GRABBED);
		float HookCheckAim = Snapped ? Aim : ExecutedAimAngle(Input, Aim);
		bool HookOk = (!St.m_Hook) || AlreadyOut || (HookWouldReach(pCol, Me, En, HookCheckAim) && !RopeCatchesSpare(pCol, Me, En, HookCheckAim, Cfg.m_vSpares));
		if(Snapped && !HookOk)
		{
			Snapped = false;
			Aim = St.m_Aim + ((Me.m_Alive && En.m_Alive) ? std::atan2(En.m_Core.m_Pos.y - Me.m_Core.m_Pos.y, En.m_Core.m_Pos.x - Me.m_Core.m_Pos.x) : 0.0f);
			HookCheckAim = ExecutedAimAngle(Input, Aim);
			HookOk = HookWouldReach(pCol, Me, En, HookCheckAim) && !RopeCatchesSpare(pCol, Me, En, HookCheckAim, Cfg.m_vSpares);
		}

		Input = StepToInput(
			pCol, Tuning, St, Input, EnemyDist, HookOk,
			Me.m_Core.m_Pos, En, Me.m_Core.HookedPlayer() == 1,
			Aim, Snapped, Cfg);

		if(EnemyMode == 1)
			OppInput = ReactiveOpponentInput(pCol, En, Me, OppInput);

		const float Discount = 1.0f - (float)s / (float)(NumSteps * 2);
		const int StepTicks = vStepTicks[std::min(s, (int)vStepTicks.size() - 1)];

		for(int t = 0; t < StepTicks; t++)
		{
			RolloutTick++;
			if(EnemyMode == 2)
				OppInput = AdversarialOpponentInput(pCol, En, Me, EnemyInput, RolloutTick - 1, AdvReleasedHook, AdvThrewHook, AdvPressedFire, AdvFireState);
			// Exact ddnet-ai releaseDeadHook=false: do NOT force m_Hook=0 during HOOK_RETRACTED so hooks don't auto-re-fire every retract!
			int SelfMiss = 0, EnHit = 0;
			bool EnDied = false, SelfDied = false;
			StepSimPair(pCol, Tuning, World, Me, En, pPartner, Input, OppInput, SelfMiss, EnHit, EnDied, SelfDied, NumThirds > 0 ? aThirds : nullptr, NumThirds > 0 ? aThirdIns : nullptr, NumThirds);

			if(Me.m_Alive)
			{
				if(Cfg.m_HookReleaseCost > 0.0f)
				{
					bool HoldsNow = (Me.m_Core.HookedPlayer() == 1);
					if(HeldEnemy && !HoldsNow && En.m_Alive && En.m_FreezeTicks == 0)
						Score -= Cfg.m_HookReleaseCost;
					HeldEnemy = HoldsNow;
				}
				if(Me.m_Core.m_HookState == HOOK_FLYING)
					HookWasFlying = true;
				if(Me.m_Core.m_HookState == HOOK_GRABBED)
					HookGrabbed = true;
				if(HookWasFlying && !HookGrabbed && Me.m_Core.m_HookState >= HOOK_RETRACT_START && Me.m_Core.m_HookState < HOOK_FLYING)
				{
					Score -= 0.05f;
					HookWasFlying = false;
				}
				if(Me.m_Core.m_HookState <= 0)
				{
					HookWasFlying = false;
					HookGrabbed = false;
				}
			}

			if(!En.m_Alive || En.m_FreezeTicks > 0)
				EnemyOut++;
			if(!Me.m_Alive || Me.m_FreezeTicks > 0)
			{
				SelfOut++;
				if(SelfOutAt < 0)
					SelfOutAt = RolloutTick - 1;
			}
			if(pOutMinGap && Me.m_Alive)
			{
				float g = (Me.m_FreezeTicks > 0) ? 0.0f : FreezeGapPx(pCol, Me.m_Core.m_Pos);
				if(g < MinGap)
					MinGap = g;
			}

			float TickScore = 0.0f;
			if(!En.m_Alive)
				TickScore += 15.0f;
			if(!Me.m_Alive)
				TickScore -= 15.0f;
			if(En.m_FreezeTicks > 0)
				TickScore += 0.5f;
			if(Me.m_FreezeTicks > 0)
				TickScore -= 0.5f * SelfFreezeBias;
			if(Me.m_Core.HookedPlayer() == 1)
				TickScore += 0.08f;
			if(En.m_Core.HookedPlayer() == 0)
				TickScore -= 0.06f;

			if(SelfMiss > 0)
				TickScore -= 0.03f * (float)SelfMiss;
			if(EnHit > 0)
				TickScore -= 0.3f * (float)EnHit;
			if(EnDied)
				TickScore += 15.0f;
			if(SelfDied)
				TickScore -= 15.0f;

			if(Me.m_FreezeTicks > 0)
				TickScore += 0.08f * UnfreezeNearness(Me.m_Core.m_Pos);
			if(En.m_FreezeTicks > 0)
				TickScore -= 0.06f * UnfreezeNearness(En.m_Core.m_Pos);

			if(Me.m_Core.m_Direction != 0 && std::fabs(Me.m_Core.m_Vel.x) < 0.2f && Me.m_FreezeTicks == 0)
				TickScore -= 0.05f;

			if(Me.m_FreezeTicks == 0 && ComputeJumpsLeft(Me.m_Core, pCol) == 0)
				TickScore -= (Cfg.m_WallDir != 0 ? 0.15f : 0.4f) * HazardNearness(Me.m_Core.m_Pos);

			float EnNear = HazardNearness(En.m_Core.m_Pos);
			float EnFloor = std::max(0.3f, StartEnemyNear);
			if(EnNear > EnFloor)
				TickScore += 2.0f * (EnNear - EnFloor);

			// Reward actively dragging enemy closer to freeze (hookDragWeight)
			if(Me.m_Core.HookedPlayer() == 1 && En.m_FreezeTicks == 0 && EnNear > PrevEnemyNear)
				TickScore += 0.85f * (EnNear - PrevEnemyNear);
			PrevEnemyNear = EnNear;

			float MeNear = HazardNearness(Me.m_Core.m_Pos);
			if(MeNear > 0.55f)
			{
				float Trusted = (Cfg.m_MemoryTrust > 0.0f) ? Cfg.m_MemoryTrust * FreezeContextSafety(Me.m_Core.m_Pos, Me.m_Core.m_Vel) : 0.0f;
				TickScore -= 0.6f * (MeNear - 0.55f) * std::max(0.0f, 1.0f - Trusted);
			}

			if(En.m_Core.HookedPlayer() == 0 && Me.m_Core.m_Vel.y < 0.0f && Me.m_FreezeTicks == 0 && Me.m_Alive)
			{
				int tx = (int)std::floor(Me.m_Core.m_Pos.x / TILE_PX);
				int ty = (int)std::floor(Me.m_Core.m_Pos.y / TILE_PX);
				if(tx >= 0 && ty >= 0 && tx < m_FieldW && ty < m_FieldH)
				{
					uint8_t cd = m_vCeilingDist[ty * m_FieldW + tx];
					if(cd != CEILING_NONE)
					{
						float Gap = Me.m_Core.m_Pos.y - (float)(ty - (int)cd + 1) * TILE_PX;
						float Rise = (Me.m_Core.m_Vel.y * Me.m_Core.m_Vel.y) / (2.0f * 0.5f);
						float Over = (Rise - Gap + 48.0f) / 48.0f;
						if(Over > 0.0f)
							TickScore -= std::min(1.0f, Over);
					}
				}
			}

			float Sep = distance(Me.m_Core.m_Pos, En.m_Core.m_Pos);
			if(Me.m_FreezeTicks == 0 && En.m_FreezeTicks == 0)
			{
				// Defensive exposure penalties + Offensive threat bonuses (exact planner.ts + 40-tick LaunchFlightLandsInHazard)
				if(Sep < 100.0f)
				{
					bool ExactSelf = (Me.m_Core.m_Pos.y < En.m_Core.m_Pos.y || Me.m_Core.m_Vel.y < -4.0f);
					if(ExactSelf)
						TickScore -= (Cfg.m_WallDir != 0 ? 1.3f : 2.0f) * LaunchFlightLandsInHazard(pCol, Me.m_Core.m_Pos, En.m_Core.m_Pos, Sep, Me.m_Core.m_Vel);
					else if(Sep < LAUNCH_REACH_PX)
						TickScore -= (Cfg.m_WallDir != 0 ? 1.0f : 1.5f) * LaunchLandsInHazard(pCol, Me.m_Core.m_Pos, En.m_Core.m_Pos, Sep);

					if(Sep < LAUNCH_REACH_PX)
					{
						bool ExactEn = (En.m_Core.m_Pos.y < Me.m_Core.m_Pos.y || En.m_Core.m_Vel.y < -4.0f);
						float OffLaunch = ExactEn
							? LaunchFlightLandsInHazard(pCol, En.m_Core.m_Pos, Me.m_Core.m_Pos, Sep, En.m_Core.m_Vel)
							: LaunchLandsInHazard(pCol, En.m_Core.m_Pos, Me.m_Core.m_Pos, Sep);
						TickScore += 0.45f * OffLaunch;
					}
				}
				if(Sep < HOOK_LENGTH)
				{
					TickScore -= 0.5f * DragCrossesHazard(pCol, Me.m_Core.m_Pos, En.m_Core.m_Pos, Sep);
					TickScore += 0.35f * DragCrossesHazard(pCol, En.m_Core.m_Pos, Me.m_Core.m_Pos, Sep);
				}
				if(Cfg.m_RopeExposure > 0.0f && Sep > 160.0f && Me.m_Core.HookedPlayer() != 1 && InRopeThreat(pCol, Me, En, 1, 0, Sep))
				{
					TickScore -= Cfg.m_RopeExposure * (ComputeJumpsLeft(Me.m_Core, pCol) == 0 ? 2.0f : 1.0f);
				}
			}

			if(Cfg.m_ThirdTeeExposure > 0.0f && Me.m_Alive && Me.m_FreezeTicks == 0 && NumThirds > 0)
			{
				for(int ti = 0; ti < NumThirds; ti++)
				{
					if(!aThirds[ti].m_Alive || aThirds[ti].m_FreezeTicks > 0)
						continue;
					float Td = distance(Me.m_Core.m_Pos, aThirds[ti].m_Core.m_Pos);
					if(Td >= 1.0f && Td < HOOK_LENGTH)
						TickScore -= Cfg.m_ThirdTeeExposure * DragCrossesHazard(pCol, Me.m_Core.m_Pos, aThirds[ti].m_Core.m_Pos, Td);
				}
			}

			if(Me.m_Alive && Me.m_FreezeTicks == 0)
				TickScore -= 0.45f * std::max(FreezeMemoryRisk(Me.m_Core.m_Pos), FreezeContextSafety(Me.m_Core.m_Pos, Me.m_Core.m_Vel));

			TickScore -= 0.06f * (std::max(0.0f, Sep - Cfg.m_StandoffPx) / TILE_PX);
			if(Cfg.m_HasGoal)
				TickScore -= Cfg.m_TravelWeight * (distance(Me.m_Core.m_Pos, Cfg.m_Goal) / TILE_PX);

			if(VictimRests && Cfg.m_WallDir == 0 && Me.m_Core.HookedPlayer() == 1)
				TickScore -= 0.5f;

			Score += TickScore * Discount;
		}
	}

	const float Tail = 1.0f - (float)(NumSteps - 1) / (float)(NumSteps * 2);
	const float W = 0.5f * 0.5f * Tail;
	if(Me.m_Alive && Me.m_FreezeTicks == 0)
		Score -= 0.8f * FlightEndsInHazard(pCol, Me.m_Core.m_Pos, Me.m_Core.m_Vel);
	if(Me.m_FreezeTicks > 0)
	{
		Score -= W * SelfFreezeBias * (float)Me.m_FreezeTicks;
		Score -= W * SelfFreezeBias * 150.0f * RestsInFreeze(pCol, Me.m_Core.m_Pos, Me.m_Core.m_Vel);
	}
	const float EnSealed = (En.m_FreezeTicks > 0) ? RestsInFreeze(pCol, En.m_Core.m_Pos, En.m_Core.m_Vel) : 0.0f;
	if(En.m_FreezeTicks > 0)
	{
		Score += W * (EnSealed > 0.0f ? 150.0f : (float)En.m_FreezeTicks);
		Score += W * 150.0f * EnSealed;
	}
	if(pPartner && !PartnerStartFrozen && pPartner->m_Alive && pPartner->m_FreezeTicks > 0)
	{
		Score -= 1.5f * 0.5f * 0.5f * Tail * (float)pPartner->m_FreezeTicks;
	}

	if(pOutSelfOut)
		*pOutSelfOut = SelfOut;
	if(pOutEnemyOut)
		*pOutEnemyOut = EnemyOut;
	if(pOutEnemySealed)
		*pOutEnemySealed = (!En.m_Alive || (En.m_FreezeTicks > 0 && EnSealed > 0.0f));
	if(pOutMinGap)
		*pOutMinGap = MinGap;
	if(pOutSelfOutAt)
		*pOutSelfOutAt = SelfOutAt;
	return Score;
}

void CArgonDdnetAiPlanner::BuildDist(std::vector<SStepDist> &vDist, int Steps, float AimAt, bool TrackAim) const
{
	vDist.resize((size_t)Steps);
	bool HasWarm = (!m_vWarmPlan.empty());
	// Exact planner.ts:2303-2323 warm/cold distributions
	for(int s = 0; s < Steps; s++)
	{
		SStepDist &D = vDist[s];
		if(HasWarm)
		{
			const SPlanStep &W = m_vWarmPlan[std::min(s + 1, (int)m_vWarmPlan.size() - 1)];
			D.m_PLeft = (W.m_Dir == -1) ? 0.70f : 0.15f;
			D.m_PRight = (W.m_Dir == 1) ? 0.70f : 0.15f;
			D.m_PJump = W.m_Jump ? 0.70f : 0.10f;
			D.m_PHook = W.m_Hook ? 0.70f : 0.15f;
			D.m_PFire = W.m_Fire ? 0.60f : 0.15f;
			D.m_Aim = W.m_Aim;
			D.m_AimSpread = 0.9f;
		}
		else
		{
			D.m_PLeft = 0.33f;
			D.m_PRight = 0.33f;
			D.m_PJump = 0.15f;
			D.m_PHook = 0.30f;
			D.m_PFire = 0.20f;
			D.m_Aim = TrackAim ? 0.0f : AimAt;
			D.m_AimSpread = 1.2f;
		}
	}
}

void CArgonDdnetAiPlanner::SamplePlan(const std::vector<SStepDist> &vDist, std::vector<SPlanStep> &vOut)
{
	vOut.resize(vDist.size());
	for(size_t s = 0; s < vDist.size(); s++)
	{
		const SStepDist &D = vDist[s];
		float r = m_Rng.NextFloat();
		vOut[s].m_Dir = (r < D.m_PLeft) ? -1 : ((r < D.m_PLeft + D.m_PRight) ? 1 : 0);
		vOut[s].m_Jump = (m_Rng.NextFloat() < D.m_PJump) ? 1 : 0;
		vOut[s].m_Hook = (m_Rng.NextFloat() < D.m_PHook) ? 1 : 0;
		vOut[s].m_Fire = (m_Rng.NextFloat() < D.m_PFire) ? 1 : 0;
		vOut[s].m_Aim = D.m_Aim + m_Rng.NextGaussian() * D.m_AimSpread;
	}
}

void CArgonDdnetAiPlanner::Refit(std::vector<SStepDist> &vDist, const std::vector<std::vector<SPlanStep>> &vElites) const
{
	if(vElites.empty())
		return;
	const float InvN = 1.0f / (float)vElites.size();
	for(size_t s = 0; s < vDist.size(); s++)
	{
		float Left = 0.0f, Right = 0.0f, Jump = 0.0f, Hook = 0.0f, Fire = 0.0f, Ax = 0.0f, Ay = 0.0f;
		for(const auto &Plan : vElites)
		{
			const SPlanStep &St = Plan[s];
			if(St.m_Dir == -1)
				Left += 1.0f;
			else if(St.m_Dir == 1)
				Right += 1.0f;
			Jump += (float)St.m_Jump;
			Hook += (float)St.m_Hook;
			Fire += (float)St.m_Fire;
			Ax += std::cos(St.m_Aim);
			Ay += std::sin(St.m_Aim);
		}
		SStepDist &D = vDist[s];
		D.m_PLeft = 0.1f + 0.8f * (Left * InvN);
		D.m_PRight = 0.1f + 0.8f * (Right * InvN);
		D.m_PJump = 0.05f + 0.9f * (Jump * InvN);
		D.m_PHook = 0.05f + 0.9f * (Hook * InvN);
		D.m_PFire = 0.05f + 0.9f * (Fire * InvN);
		D.m_Aim = std::atan2(Ay * InvN, Ax * InvN);
		D.m_AimSpread = std::max(0.25f, D.m_AimSpread * 0.7f);
	}
}

void CArgonDdnetAiPlanner::BuildSeedPlans(
	const CCollision *pCol,
	const SSimTee &Me,
	const SSimTee &En,
	float AimAt,
	int Steps,
	std::vector<std::vector<SPlanStep>> &vOut) const
{
	vOut.clear();
	int Toward = (En.m_Core.m_Pos.x >= Me.m_Core.m_Pos.x) ? 1 : -1;

	int HazardDir = Toward;
	float BestNear = 0.0f;
	static const int aAngles[6] = {0, 1, 3, 4, 5, 7};
	for(int a : aAngles)
	{
		float Ang = (float)a * PI_F * 0.25f;
		float Near = HazardNearness(En.m_Core.m_Pos + vec2(std::cos(Ang) * 96.0f, std::sin(Ang) * 96.0f));
		if(Near > BestNear)
		{
			BestNear = Near;
			HazardDir = (std::cos(Ang) > 0.0f) ? 1 : -1;
		}
	}

	auto Add = [&](auto Fn) {
		std::vector<SPlanStep> Plan((size_t)Steps);
		for(int s = 0; s < Steps; s++)
			Plan[s] = Fn(s);
		vOut.push_back(std::move(Plan));
	};

	const float Up = WrapAngle(-PI_F * 0.5f + 0.4f * (float)Toward - AimAt);
	const float Away = WrapAngle(std::atan2(0.0f, -(float)Toward) - AimAt);
	const int Third = std::max(2, Steps / 3);

	// Jump + double-jump combat seeds so air-jumps / dodges are explored on it==0
	Add([&](int s) { return SPlanStep{Toward, (s == 0 || s == 3) ? 1 : 0, 0, s > 2 ? 1 : 0, 0.0f}; });
	Add([&](int s) { return SPlanStep{-Toward, (s == 0 || s == 3) ? 1 : 0, 0, 0, 0.0f}; });
	Add([&](int s) { return SPlanStep{s < 3 ? Toward : HazardDir, s == 2 ? 1 : 0, s >= 2 ? 1 : 0, s > Steps - 4 ? 1 : 0, 0.0f}; });
	Add([&](int s) { return SPlanStep{HazardDir, 0, (s >= 1 && s < Steps / 2) ? 1 : 0, (s >= Steps / 2 && s < Steps / 2 + 3) ? 1 : 0, 0.0f}; });
	Add([&](int s) { return SPlanStep{Toward, (s % 6 == 0) ? 1 : 0, 0, s > 2 ? 1 : 0, 0.0f}; });
	Add([&](int s) { return SPlanStep{Toward, s == 0 ? 1 : 0, 1, 0, Up}; });
	Add([&](int) { return SPlanStep{-Toward, 0, 0, 0, 0.0f}; });

	// Wide book (exact planner.ts lines 2453-2474)
	Add([&](int) { return SPlanStep{HazardDir, 0, 1, 0, 0.0f}; });
	Add([&](int s) { return SPlanStep{HazardDir, 0, s < Third ? 1 : 0, 0, 0.0f}; });
	Add([&](int s) { return SPlanStep{HazardDir, s == 1 ? 1 : 0, s < 2 * Third ? 1 : 0, 0, 0.0f}; });
	Add([&](int s) { return SPlanStep{0, 0, s < 2 * Third ? 1 : 0, s >= Third ? 1 : 0, 0.0f}; });
	Add([&](int s) { return SPlanStep{s < Third ? 0 : HazardDir, 0, s < 2 * Third ? 1 : 0, s >= Third ? 1 : 0, 0.0f}; });
	Add([&](int s) { return SPlanStep{Toward, 0, 0, s >= 1 ? 1 : 0, 0.0f}; });
	Add([&](int s) { return SPlanStep{s < Third ? Toward : -Toward, (s == 0 || s == 2) ? 1 : 0, 0, s >= Third + 1 ? 1 : 0, 0.0f}; });
	Add([&](int s) { return SPlanStep{-Toward, (s == 0 || s == 3) ? 1 : 0, 0, 0, 0.0f}; });
	Add([&](int s) { return SPlanStep{-Toward, 0, s < Third ? 1 : 0, 0, Away}; });
	Add([&](int) { return SPlanStep{0, 0, 0, 0, 0.0f}; });

	// Movement / wall-hook swing seeds (exact planner.ts lines 2487-2513)
	int Travel = (std::fabs(Me.m_Core.m_Vel.x) >= 1.0f) ? (Me.m_Core.m_Vel.x > 0 ? 1 : -1) : Toward;
	float UpAhead = WrapAngle(std::atan2(-1.0f, 0.8f * (float)Travel) - AimAt);
	float UpSteep = WrapAngle(std::atan2(-1.0f, 0.4f * (float)Travel) - AimAt);
	float Ceiling = WrapAngle(std::atan2(-1.0f, 0.15f * (float)Travel) - AimAt);
	Add([&](int s) { return SPlanStep{Travel, s == 3 ? 1 : 0, s < 3 ? 1 : 0, 0, s < 3 ? UpAhead : 0.0f}; });
	Add([&](int s) { return SPlanStep{Travel, s == 4 ? 1 : 0, s < 4 ? 1 : 0, 0, s < 4 ? UpSteep : 0.0f}; });
	Add([&](int s) { return SPlanStep{s < 2 ? Travel : (s < 4 ? -Travel : Travel), s == 6 ? 1 : 0, s < 6 ? 1 : 0, 0, s < 6 ? Ceiling : 0.0f}; });
	Add([&](int) { return SPlanStep{Travel, 0, 0, 0, 0.0f}; });
	(void)pCol;
}

// Exact port of ddnet-ai/src/plan/throwLines.ts (throwLines, frozenThrowLines, wallSwingLines, airChainLines)
void CArgonDdnetAiPlanner::BuildThrowCandidates(
	const CCollision *pCol,
	const SSimTee &Me,
	const SSimTee &En,
	int Steps,
	const std::vector<int> &vStepTicks,
	int WallDir,
	std::vector<std::vector<SPlanStep>> &vOut) const
{
	vOut.clear();
	if(!Me.m_Alive || !En.m_Alive || Me.m_FreezeTicks > 0)
		return;
	float Sep = distance(Me.m_Core.m_Pos, En.m_Core.m_Pos);
	if(Sep > HOOK_LENGTH)
		return;

	auto Add = [&](auto Fn) {
		std::vector<SPlanStep> Plan((size_t)Steps);
		for(int s = 0; s < Steps; s++)
			Plan[s] = Fn(s);
		vOut.push_back(std::move(Plan));
	};

	const int Mid = std::max(3, Steps / 3);
	const int TwoThird = std::max(5, (2 * Steps) / 3);
	const int aRel[4] = {2, Mid, TwoThird, Steps};

	if(En.m_FreezeTicks >= FROZEN_PLAN_MIN_TICKS)
	{
		// Wall-swing & air-chain lines when holding Left WB (-1) or Right WB (+1)
		if(WallDir != 0)
		{
			std::vector<int> vStart((size_t)Steps);
			for(int s = 0, t = 0; s < Steps; s++)
			{
				vStart[s] = t;
				t += vStepTicks[std::min(s, (int)vStepTicks.size() - 1)];
			}
			int d = (WallDir > 0) ? 1 : -1;
			if(!IsGroundedPos(pCol, Me.m_Core.m_Pos))
			{
				static const int aAir[4][2] = {{6, 10}, {8, 12}, {8, 14}, {11, 16}};
				for(int i = 0; i < 4; i++)
				{
					int Flip = aAir[i][0], Rel = aAir[i][1];
					Add([&](int s) { return SPlanStep{vStart[s] < Flip ? d : -d, 0, vStart[s] < Rel ? 1 : 0, 0, 0.0f}; });
					if(i >= 2 && ComputeJumpsLeft(Me.m_Core, pCol) > 0)
						Add([&](int s) { return SPlanStep{vStart[s] < Flip ? d : -d, s == 1 ? 1 : 0, vStart[s] < Rel ? 1 : 0, 0, 0.0f}; });
				}
			}
			static const int aWallJumps[2] = {4, 6};
			static const int aWallRels[3] = {18, 22, 26};
			for(int jt : aWallJumps)
			{
				int js = 1;
				for(int s = 0; s < Steps; s++)
					if(vStart[s] <= jt)
						js = s;
				for(int rt : aWallRels)
					Add([&](int s) { return SPlanStep{vStart[s] < 11 ? d : -d, s == js ? 1 : 0, vStart[s] < rt ? 1 : 0, 0, 0.0f}; });
			}
		}

		// frozenThrowLines
		for(int dir : {-1, 1})
		{
			for(int r : aRel)
				Add([&](int s) { return SPlanStep{dir, 0, s < r ? 1 : 0, 0, 0.0f}; });
			Add([&](int s) { return SPlanStep{dir, s == 1 ? 1 : 0, s < Mid + 1 ? 1 : 0, 0, 0.0f}; });
		}
		for(int dir : {-1, 0, 1})
		{
			for(int h : {2, 3, 5})
			{
				if(h + 1 < Steps)
					Add([&](int s) { return SPlanStep{dir, s == h - 1 ? 1 : 0, s < h ? 1 : 0, (s == h || s == h + 1) ? 1 : 0, 0.0f}; });
			}
			Add([&](int s) { return SPlanStep{dir, (s == 0 || s == Mid) ? 1 : 0, s < Mid + 1 ? 1 : 0, 0, 0.0f}; });
		}
	}
	else if(HazardNearness(En.m_Core.m_Pos) >= 0.4f)
	{
		// throwLines for live unfrozen enemy near freeze
		for(int dir : {-1, 1})
		{
			for(int r : aRel)
				Add([&](int s) { return SPlanStep{dir, 0, s < r ? 1 : 0, 0, 0.0f}; });
			Add([&](int s) { return SPlanStep{dir, s == 1 ? 1 : 0, s < Mid + 1 ? 1 : 0, 0, 0.0f}; });
			Add([&](int s) { return SPlanStep{dir, 0, s < Mid ? 1 : 0, s >= Mid ? 1 : 0, 0.0f}; });
		}
	}
}

// ============================================================================
// Exact ddnet-ai/src/plan/shield.ts EscapeExists & bot.ts Guard()
// ============================================================================

bool CArgonDdnetAiPlanner::EscapeExists(
	CCollision *pCol,
	const CTuningParams &Tuning,
	const CCharacterCore &StartCore,
	const CNetObj_PlayerInput &Candidate,
	int HorizonTicks) const
{
	CWorldCore World;
	CTeamsCore Teams;
	Teams.Reset();
	CCharacterCore Core = StartCore;
	bool WasHookedPlayer = (StartCore.HookedPlayer() >= 0);
	DetachAndResetSimCore(Core, pCol, &Teams, 0);
	if(WasHookedPlayer && Core.m_HookState == HOOK_GRABBED)
		Core.m_HookState = HOOK_IDLE;
	Core.SetCoreWorld(&World, pCol, &Teams);
	World.m_apCharacters[0] = &Core;

	for(int t = 0; t < HorizonTicks; t++)
	{
		Core.m_Input = Candidate;
		ApplyJumpRules(Core);
		Core.Tick(true, true);
		Core.Move();
		if(IsHazardPos(pCol, Core.m_Pos))
			return false;
	}

	const int BrakeDir = (std::fabs(Core.m_Vel.x) < 0.5f) ? 0 : ((Core.m_Vel.x > 0.0f) ? -1 : 1);
	struct SEsc { int m_Dir; int m_Jump; int m_Hook; int m_Tx; int m_Ty; };
	SEsc aEscapes[6];
	int NumEsc = 0;
	aEscapes[NumEsc++] = {0, 0, 0, Candidate.m_TargetX, Candidate.m_TargetY};
	aEscapes[NumEsc++] = {0, 1, 0, Candidate.m_TargetX, Candidate.m_TargetY};
	if(BrakeDir != 0)
	{
		aEscapes[NumEsc++] = {BrakeDir, 0, 0, Candidate.m_TargetX, Candidate.m_TargetY};
		aEscapes[NumEsc++] = {BrakeDir, 1, 0, Candidate.m_TargetX, Candidate.m_TargetY};
	}
	aEscapes[NumEsc++] = {BrakeDir, 1, 1, 0, -300};
	if(BrakeDir != 0)
		aEscapes[NumEsc++] = {BrakeDir, 1, 1, BrakeDir * 150, -300};

	const int PressTick = (Candidate.m_Jump != 0) ? 1 : 0;
	const CCharacterCore Saved = Core;
	for(int ei = 0; ei < NumEsc; ei++)
	{
		const SEsc &Esc = aEscapes[ei];
		Core = Saved;
		DetachAndResetSimCore(Core, pCol, &Teams, 0);
		Core.SetCoreWorld(&World, pCol, &Teams);
		World.m_apCharacters[0] = &Core;
		bool Safe = true;
		for(int t = 0; t < 36; t++)
		{
			CNetObj_PlayerInput In = {};
			In.m_Direction = Esc.m_Dir;
			In.m_Jump = (Esc.m_Jump && t == PressTick) ? 1 : 0;
			In.m_Hook = Esc.m_Hook;
			In.m_TargetX = Esc.m_Tx;
			In.m_TargetY = Esc.m_Ty;
			Core.m_Input = In;
			ApplyJumpRules(Core);
			Core.Tick(true, true);
			Core.Move();
			if(IsHazardPos(pCol, Core.m_Pos))
			{
				Safe = false;
				break;
			}
		}
		if(!Safe)
			continue;
		// Exact shield.ts settlesSafe (90 ticks): coast until standing safely on solid ground
		for(int t = 0; t < 90; t++)
		{
			if(IsHazardPos(pCol, Core.m_Pos))
			{
				Safe = false;
				break;
			}
			if(std::fabs(Core.m_Vel.y) < 0.5f &&
				(pCol->CheckPoint(Core.m_Pos.x - HALF_SIZE + 1.0f, Core.m_Pos.y + HALF_SIZE + 2.0f) ||
					pCol->CheckPoint(Core.m_Pos.x + HALF_SIZE - 1.0f, Core.m_Pos.y + HALF_SIZE + 2.0f)))
			{
				return true;
			}
			CNetObj_PlayerInput Coast = {};
			Coast.m_Hook = Esc.m_Hook;
			Coast.m_TargetX = Esc.m_Tx;
			Coast.m_TargetY = Esc.m_Ty;
			Core.m_Input = Coast;
			ApplyJumpRules(Core);
			Core.Tick(true, true);
			Core.Move();
		}
		if(Safe)
			return true;
	}
	(void)Tuning;
	return false;
}

CNetObj_PlayerInput CArgonDdnetAiPlanner::Guard(
	CCollision *pCol,
	const CTuningParams &Tuning,
	const CCharacterCore &SelfCore,
	const CNetObj_PlayerInput &WantedInput,
	const CNetObj_PlayerInput &PrevInput) const
{
	if(!pCol || IsHazardPos(pCol, SelfCore.m_Pos))
		return WantedInput;

	if(EscapeExists(pCol, Tuning, SelfCore, WantedInput, 1))
		return WantedInput;

	const int BrakeDir = (std::fabs(SelfCore.m_Vel.x) < 0.5f) ? 0 : ((SelfCore.m_Vel.x > 0.0f) ? -1 : 1);
	struct SAlt { int m_Dir; int m_Jump; int m_Hook; int m_Tx; int m_Ty; };
	SAlt aAlts[6];
	int NumAlt = 0;
	aAlts[NumAlt++] = {0, 0, 0, WantedInput.m_TargetX, WantedInput.m_TargetY};
	aAlts[NumAlt++] = {0, 1, 0, WantedInput.m_TargetX, WantedInput.m_TargetY};
	if(BrakeDir != 0)
	{
		aAlts[NumAlt++] = {BrakeDir, 0, 0, WantedInput.m_TargetX, WantedInput.m_TargetY};
		aAlts[NumAlt++] = {BrakeDir, 1, 0, WantedInput.m_TargetX, WantedInput.m_TargetY};
	}
	aAlts[NumAlt++] = {BrakeDir, 1, 1, 0, -300};
	if(BrakeDir != 0)
		aAlts[NumAlt++] = {BrakeDir, 1, 1, BrakeDir * 150, -300};

	const CNetObj_PlayerInput &BaseAim = (PrevInput.m_TargetX != 0 || PrevInput.m_TargetY != 0) ? PrevInput : WantedInput;
	const float FromAng = std::atan2((float)BaseAim.m_TargetY, (float)BaseAim.m_TargetX);
	for(int i = 0; i < NumAlt; i++)
	{
		CNetObj_PlayerInput Cand = WantedInput;
		Cand.m_Direction = aAlts[i].m_Dir;
		Cand.m_Jump = aAlts[i].m_Jump;
		Cand.m_Hook = aAlts[i].m_Hook;
		float D = WrapAngle(std::atan2((float)aAlts[i].m_Ty, (float)aAlts[i].m_Tx) - FromAng);
		float A = FromAng + std::clamp(D, -1.5f, 1.5f);
		SnapTarget(Cand, A);
		if(EscapeExists(pCol, Tuning, SelfCore, Cand, 2))
			return Cand;
	}

	return WantedInput;
}

// ============================================================================
// Main Decision Entrypoint (Full 1-to-1 ddnet-ai Strong CEM + Polish + NotNow)
// ============================================================================

CNetObj_PlayerInput CArgonDdnetAiPlanner::Decide(
	CCollision *pCol,
	const CTuningParams &Tuning,
	const CCharacterCore &SelfCore,
	int SelfFreezeTicks,
	int SelfReloadTicks,
	const CCharacterCore &EnemyCore,
	bool EnemyAlive,
	int EnemyFreezeTicks,
	const CNetObj_PlayerInput &EnemyInput,
	const CCharacterCore *pPartnerCore,
	bool PartnerFrozen,
	const std::vector<SArgonAiProjectile> &vProjectiles,
	const CNetObj_PlayerInput &PrevInput,
	int CurrentTick,
	int EnemyCid,
	const SArgonAiConfig &Cfg)
{
	if(!pCol || pCol->GetWidth() <= 0 || pCol->GetHeight() <= 0)
		return PrevInput;

	InitModel();
	BuildFields(pCol);

	const bool FrozenNow = (SelfFreezeTicks > 0);
	const bool Urgent = (FrozenNow != m_LastFrozen) || (EnemyCore.HookedPlayer() == SelfCore.m_Id) || (EnemyCid != m_LastEnemyCid);
	m_LastFrozen = FrozenNow;
	m_LastEnemyCid = EnemyCid;

	// Strong mode runs fresh every single tick (commit=0); light mode commits 1 tick
	if(!Cfg.m_Strong && !Urgent && m_CommitLeft > 0)
	{
		m_CommitLeft--;
		CNetObj_PlayerInput Out = m_CommittedInput;
		if((Out.m_Fire & 1) != 0)
			Out.m_Fire = (PrevInput.m_Fire + 1) & ~1;
		else
			Out.m_Fire = PrevInput.m_Fire;
		return Cfg.m_UseGuardShield ? Guard(pCol, Tuning, SelfCore, Out, PrevInput) : Out;
	}

	// Full-limit 1-to-1 ddnet-ai Strong CEM (PLANNER_BOLD: pop=64, it=3, frozenTargetSteps=16 in WB/frozen)
	const bool LongFrozenPlan = Cfg.m_Strong && EnemyAlive && EnemyFreezeTicks >= FROZEN_PLAN_MIN_TICKS;
	const int Steps = LongFrozenPlan ? 16 : 9;
	std::vector<int> vStepTicks;
	if(LongFrozenPlan)
		vStepTicks.assign(16, 3);
	else if(Cfg.m_Strong)
		vStepTicks = {2, 2, 3, 3, 3, 3, 3, 4, 4};
	else
		vStepTicks = {3, 3, 3, 3, 3, 3, 3, 3, 3};
	const int Population = Cfg.m_Strong ? 64 : 24;
	const int Elite = Cfg.m_Strong ? 10 : 6;
	const int Iterations = Cfg.m_Strong ? 3 : 2;
	const double BudgetMs = Cfg.m_Strong ? 7.5 : 3.5;
	const double HardMs = Cfg.m_Strong ? 11.0 : 5.5;

	const int64_t StartTime = time_get();
	const int64_t Freq = time_freq();
	const int64_t BudgetTicks = (int64_t)(BudgetMs * (double)Freq / 1000.0);
	const int64_t HardTicks = (int64_t)(HardMs * (double)Freq / 1000.0);
	auto OverBudget = [&]() { return (time_get() - StartTime) > BudgetTicks; };
	auto OverHard = [&]() { return (time_get() - StartTime) > HardTicks; };

	SSimTee StartMe;
	StartMe.m_Core = SelfCore;
	if(StartMe.m_Core.m_Jumps <= 0)
		StartMe.m_Core.m_Jumps = 2;
	StartMe.m_Alive = true;
	StartMe.m_FreezeTicks = SelfFreezeTicks;
	StartMe.m_ReloadTimer = SelfReloadTicks;
	StartMe.m_PrevFire = PrevInput.m_Fire;
	StartMe.m_AttackTick = CurrentTick;

	SSimTee StartEn;
	StartEn.m_Core = EnemyCore;
	if(StartEn.m_Core.m_Jumps <= 0)
		StartEn.m_Core.m_Jumps = 2;
	StartEn.m_Alive = EnemyAlive;
	StartEn.m_FreezeTicks = EnemyFreezeTicks;
	StartEn.m_ReloadTimer = 0;
	StartEn.m_PrevFire = EnemyInput.m_Fire;
	StartEn.m_AttackTick = CurrentTick;

	SSimTee StartPartner;
	const SSimTee *pStartPartner = nullptr;
	if(pPartnerCore)
	{
		StartPartner.m_Core = *pPartnerCore;
		StartPartner.m_Alive = true;
		StartPartner.m_FreezeTicks = PartnerFrozen ? 100 : 0;
		pStartPartner = &StartPartner;
	}

	// Exact syncPlanningWorld in-flight input latency playback for unpredicted slots (Dummy)
	if(!Cfg.m_vSelfInFlight.empty())
	{
		CWorldCore LagWorld;
		CTeamsCore LagTeams;
		LagTeams.Reset();
		int MeOrigH = StartMe.m_Core.HookedPlayer();
		int EnOrigH = StartEn.m_Core.HookedPlayer();
		DetachAndResetSimCore(StartMe.m_Core, pCol, &LagTeams, 0);
		DetachAndResetSimCore(StartEn.m_Core, pCol, &LagTeams, 1);
		StartMe.m_Core.SetCoreWorld(&LagWorld, pCol, &LagTeams);
		StartEn.m_Core.SetCoreWorld(&LagWorld, pCol, &LagTeams);
		LagWorld.m_apCharacters[0] = &StartMe.m_Core;
		LagWorld.m_apCharacters[1] = StartEn.m_Alive ? &StartEn.m_Core : nullptr;
		if(MeOrigH == EnemyCore.m_Id && StartEn.m_Alive)
			StartMe.m_Core.SetHookedPlayer(1);
		if(EnOrigH == SelfCore.m_Id)
			StartEn.m_Core.SetHookedPlayer(0);
		for(const auto &FlightIn : Cfg.m_vSelfInFlight)
		{
			int m0 = 0, m1 = 0;
			bool d0 = false, d1 = false;
			StepSimPair(pCol, Tuning, LagWorld, StartMe, StartEn, nullptr, FlightIn, EnemyInput, m0, m1, d0, d1);
		}
		int PostMeH = StartMe.m_Core.HookedPlayer();
		int PostEnH = StartEn.m_Core.HookedPlayer();
		DetachAndResetSimCore(StartMe.m_Core, pCol, &LagTeams, SelfCore.m_Id);
		DetachAndResetSimCore(StartEn.m_Core, pCol, &LagTeams, EnemyCore.m_Id);
		if(PostMeH == 1)
			StartMe.m_Core.SetHookedPlayer(EnemyCore.m_Id);
		if(PostEnH == 0)
			StartEn.m_Core.SetHookedPlayer(SelfCore.m_Id);
	}

	CNetObj_PlayerInput PredictedEnemyIn = EnemyInput;
	if(EnemyAlive && EnemyFreezeTicks == 0)
	{
		PredictedEnemyIn.m_Direction = PredictOpponentDir(
			pCol, StartMe, StartEn, SelfCore.m_Id, EnemyCore.m_Id, CurrentTick, EnemyInput, vProjectiles);
	}

	const float AimAt = EnemyAlive ? std::atan2(EnemyCore.m_Pos.y - SelfCore.m_Pos.y, EnemyCore.m_Pos.x - SelfCore.m_Pos.x) : 0.0f;

	std::vector<SStepDist> vDist;
	BuildDist(vDist, Steps, AimAt, true);

	std::vector<SPlanStep> vBest;
	std::vector<int> vBestGrid = vStepTicks;
	float BestScore = -1e30f;
	std::vector<SPlanStep> vBestStay;
	float BestStayScore = -1e30f;

	struct SScoredPlan
	{
		std::vector<SPlanStep> m_Plan;
		float m_Score;
	};

	// Exact ddnet-ai frozenCarry (LIVE_PLANNER_CFG=true)
	if(EnemyAlive && EnemyFreezeTicks >= FROZEN_PLAN_MIN_TICKS && !m_vCarriedPlan.empty() && m_CarriedAtTick >= 0 && CurrentTick > m_CarriedAtTick)
	{
		int Elapsed = CurrentTick - m_CarriedAtTick;
		if(Elapsed > 0 && Elapsed < 30 && m_vCarriedPlan.size() == m_vCarriedGrid.size())
		{
			std::vector<SPlanStep> vCutPlan;
			std::vector<int> vCutGrid;
			int Skip = Elapsed;
			for(size_t i = 0; i < m_vCarriedPlan.size(); i++)
			{
				int Gt = m_vCarriedGrid[i];
				if(Skip >= Gt)
				{
					Skip -= Gt;
					continue;
				}
				vCutPlan.push_back(m_vCarriedPlan[i]);
				vCutGrid.push_back(Gt - Skip);
				Skip = 0;
			}
			if(!vCutPlan.empty())
			{
				int CutSelfOut = 0, CutEnOut = 0;
				bool CutEnSealed = false;
				float CutSc = EvaluatePlan(pCol, Tuning, StartMe, StartEn, pStartPartner, PartnerFrozen, PrevInput, vCutPlan, vCutGrid, PredictedEnemyIn, 0, 0, Cfg, 1.5f, &CutSelfOut, &CutEnOut, &CutEnSealed);
				if(CutSelfOut == 0 && (CutEnSealed || CutEnOut >= THROW_LANDED_TICKS))
				{
					BestScore = CutSc;
					vBest = std::move(vCutPlan);
					vBestGrid = std::move(vCutGrid);
				}
			}
		}
	}

	std::vector<std::vector<SPlanStep>> vThreatPool;
	std::vector<std::vector<SPlanStep>> vLatePool;

	bool OutOfTime = false;
	for(int it = 0; it < Iterations && !OutOfTime; it++)
	{
		// Exact opponentMix from planner.ts: pass 0 uses opponent.json MLP, later passes mix reactive opponent
		const int PassEnemyMode = (Cfg.m_Strong && it > 0) ? 1 : 0;
		std::vector<SScoredPlan> vScored;
		vScored.reserve((size_t)Population + 40);

		if(it == 0)
		{
			std::vector<std::vector<SPlanStep>> vSeeds;
			BuildSeedPlans(pCol, StartMe, StartEn, AimAt, Steps, vSeeds);
			if((int)m_vWarmPlan.size() == Steps)
			{
				std::vector<SPlanStep> Carry(m_vWarmPlan.begin() + 1, m_vWarmPlan.end());
				Carry.push_back(m_vWarmPlan.back());
				vSeeds.push_back(std::move(Carry));
			}
			for(auto &Seed : vSeeds)
			{
				if(!vBest.empty() && OverHard())
				{
					OutOfTime = true;
					break;
				}
				float Sc = EvaluatePlan(pCol, Tuning, StartMe, StartEn, pStartPartner, PartnerFrozen, PrevInput, Seed, vStepTicks, PredictedEnemyIn, 0, 0, Cfg, 1.5f);
				if(Sc > BestScore)
				{
					BestScore = Sc;
					vBest = Seed;
					vBestGrid = vStepTicks;
				}
				if(Seed[0].m_Dir == PrevInput.m_Direction && Sc > BestStayScore)
				{
					BestStayScore = Sc;
					vBestStay = Seed;
				}
				vScored.push_back({std::move(Seed), Sc});
			}

			// Exact landedThrows() from ddnet-ai/src/plan/planner.ts + throwLines.ts
			if(!OutOfTime && !OverBudget())
			{
				std::vector<std::vector<SPlanStep>> vThrows;
				BuildThrowCandidates(pCol, StartMe, StartEn, Steps, vStepTicks, Cfg.m_WallDir, vThrows);
				std::vector<SScoredPlan> vKept;
				for(auto &Th : vThrows)
				{
					if(OverHard())
						break;
					int SelfOut = 0, EnOut = 0;
					bool EnSealed = false;
					float Sc = EvaluatePlan(pCol, Tuning, StartMe, StartEn, pStartPartner, PartnerFrozen, PrevInput, Th, vStepTicks, PredictedEnemyIn, 0, 0, Cfg, 1.5f, &SelfOut, &EnOut, &EnSealed);
					bool Good = (EnemyFreezeTicks >= FROZEN_PLAN_MIN_TICKS)
						? (EnSealed && SelfOut == 0)
						: (EnOut >= THROW_LANDED_TICKS && (EnOut - SelfOut) > 0);
					if(Good)
						vKept.push_back({std::move(Th), Sc});
				}
				std::sort(vKept.begin(), vKept.end(), [](const SScoredPlan &A, const SScoredPlan &B) { return A.m_Score > B.m_Score; });
				for(size_t k = 0; k < std::min<size_t>(3, vKept.size()); k++)
				{
					if(vKept[k].m_Score > BestScore)
					{
						BestScore = vKept[k].m_Score;
						vBest = vKept[k].m_Plan;
						vBestGrid = vStepTicks;
					}
					if(vKept[k].m_Plan[0].m_Dir == PrevInput.m_Direction && vKept[k].m_Score > BestStayScore)
					{
						BestStayScore = vKept[k].m_Score;
						vBestStay = vKept[k].m_Plan;
					}
					vScored.push_back(std::move(vKept[k]));
				}
			}
		}

		for(int i = 0; i < Population && !OutOfTime; i++)
		{
			if((i & 3) == 3 && OverBudget())
			{
				OutOfTime = true;
				break;
			}
			std::vector<SPlanStep> Cand;
			SamplePlan(vDist, Cand);
			float Sc = EvaluatePlan(pCol, Tuning, StartMe, StartEn, pStartPartner, PartnerFrozen, PrevInput, Cand, vStepTicks, PredictedEnemyIn, PassEnemyMode, 0, Cfg, 1.5f);
			if(Sc > BestScore)
			{
				BestScore = Sc;
				vBest = Cand;
				vBestGrid = vStepTicks;
			}
			if(Cand[0].m_Dir == PrevInput.m_Direction && Sc > BestStayScore)
			{
				BestStayScore = Sc;
				vBestStay = Cand;
			}
			vScored.push_back({std::move(Cand), Sc});
		}

		std::sort(vScored.begin(), vScored.end(), [](const SScoredPlan &A, const SScoredPlan &B) {
			return A.m_Score > B.m_Score;
		});

		vThreatPool.clear();
		vLatePool.clear();
		for(size_t p = 0; p < std::min<size_t>(4, vScored.size()); p++)
			vThreatPool.push_back(vScored[p].m_Plan);
		for(size_t p = 0; p < std::min<size_t>(6, vScored.size()); p++)
			vLatePool.push_back(vScored[p].m_Plan);

		int NumElites = std::min(Elite, (int)vScored.size());
		std::vector<std::vector<SPlanStep>> vElites;
		vElites.reserve((size_t)NumElites);
		for(int e = 0; e < NumElites; e++)
			vElites.push_back(vScored[e].m_Plan);
		Refit(vDist, vElites);
	}

	if(vBest.empty())
		return PrevInput;

	// Exact notNow() edge-turn stability near freeze edges (planner.ts:2152)
	bool Flips = (vBest[0].m_Dir != PrevInput.m_Direction);
	if(Flips && !FrozenNow && !OverHard() && FreezeGapPx(pCol, SelfCore.m_Pos) < EDGE_GAP_PX)
	{
		float TurnGap = EDGE_GAP_PX;
		EvaluatePlan(pCol, Tuning, StartMe, StartEn, pStartPartner, PartnerFrozen, PrevInput, vBest, vBestGrid, PredictedEnemyIn, 0, 0, Cfg, 1.5f, nullptr, nullptr, nullptr, &TurnGap);

		std::vector<SPlanStep> Later = vBest;
		for(int i = (int)Later.size() - 1; i >= 1; i--)
			Later[i].m_Dir = vBest[i - 1].m_Dir;
		Later[0].m_Dir = PrevInput.m_Direction;

		std::vector<SPlanStep> Kept = vBest;
		Kept[0].m_Dir = PrevInput.m_Direction;

		for(const auto &Alt : {Later, Kept})
		{
			float AltGap = EDGE_GAP_PX;
			float AltSc = EvaluatePlan(pCol, Tuning, StartMe, StartEn, pStartPartner, PartnerFrozen, PrevInput, Alt, vBestGrid, PredictedEnemyIn, 0, 0, Cfg, 1.5f, nullptr, nullptr, nullptr, &AltGap);
			if(AltGap >= TurnGap - EDGE_NEARER_PX && AltSc > BestStayScore)
			{
				BestStayScore = AltSc;
				vBestStay = Alt;
			}
		}
	}

	if(Flips && !vBestStay.empty() && (BestScore - BestStayScore) < 0.6f)
	{
		vBest = vBestStay;
		vBestGrid = (vBestStay.size() == vBestGrid.size()) ? vBestGrid : vStepTicks;
		BestScore = BestStayScore;
	}

	// Exact polishRope() from ddnet-ai/src/plan/planner.ts:2243 (strictly requires reaching enemy & clear score gain — no hook spam!)
	if(vBest[0].m_Hook == 0 && !FrozenNow && EnemyAlive && EnemyFreezeTicks == 0 && !OverHard())
	{
		bool Holding = (SelfCore.HookedPlayer() == EnemyCore.m_Id);
		bool Free = (SelfCore.m_HookState == HOOK_IDLE);
		bool Flying = (SelfCore.m_HookState == HOOK_FLYING);
		bool EnemyHookClear = Holding || Flying ||
			(Free && distance(SelfCore.m_Pos, EnemyCore.m_Pos) < HOOK_LENGTH &&
				pCol->IntersectLineTeleHook(SelfCore.m_Pos, EnemyCore.m_Pos, nullptr, nullptr) == 0 &&
				!RopeCatchesSpare(pCol, StartMe, StartEn, AimAt, Cfg.m_vSpares));
		if(EnemyHookClear)
		{
			const int PlanLen = (int)vBest.size();
			const int aKs[3] = {Flying ? 1 : 2, Flying ? 2 : 4, Flying ? 3 : PlanLen};
			for(int k : aKs)
			{
				if(k > PlanLen || OverHard())
					break;
				std::vector<SPlanStep> Pol = vBest;
				for(int i = 0; i < k; i++)
				{
					Pol[i].m_Hook = 1;
					if(!Holding && !Flying)
						Pol[i].m_Aim = 0.0f;
				}
				float Sc = EvaluatePlan(pCol, Tuning, StartMe, StartEn, pStartPartner, PartnerFrozen, PrevInput, Pol, vBestGrid, PredictedEnemyIn, 0, 0, Cfg, 1.5f);
				if(Sc >= BestScore)
				{
					BestScore = Sc;
					vBest = std::move(Pol);
				}
			}
		}
	}

	// Escape search if best plan still freezes self (exact planner.ts escapeBias)
	int BestSelfOut = 0, BestEnemyOut = 0;
	EvaluatePlan(pCol, Tuning, StartMe, StartEn, pStartPartner, PartnerFrozen, PrevInput, vBest, vBestGrid, PredictedEnemyIn, 0, 0, Cfg, 1.5f, &BestSelfOut, &BestEnemyOut);
	if(BestSelfOut > 0 && !OverHard())
	{
		std::vector<SStepDist> vEscDist;
		BuildDist(vEscDist, Steps, AimAt, true);
		std::vector<SPlanStep> vEscBest;
		float EscBestScore = -1e30f;
		for(int i = 0; i < Population / 2; i++)
		{
			if(OverHard())
				break;
			std::vector<SPlanStep> Cand;
			SamplePlan(vEscDist, Cand);
			float Sc = EvaluatePlan(pCol, Tuning, StartMe, StartEn, pStartPartner, PartnerFrozen, PrevInput, Cand, vStepTicks, PredictedEnemyIn, 0, 0, Cfg, 3.75f);
			if(Sc > EscBestScore)
			{
				EscBestScore = Sc;
				vEscBest = std::move(Cand);
			}
		}
		if(!vEscBest.empty())
		{
			int EscSelfOut = 0;
			float Fair = EvaluatePlan(pCol, Tuning, StartMe, StartEn, pStartPartner, PartnerFrozen, PrevInput, vEscBest, vStepTicks, PredictedEnemyIn, 0, 0, Cfg, 1.5f, &EscSelfOut, nullptr);
			if(EscSelfOut == 0 && Fair >= BestScore - 1.5f)
			{
				vBest = std::move(vEscBest);
				vBestGrid = vStepTicks;
				BestScore = Fair;
			}
		}
	}

	// Exact ddnet-ai hammerBackStage (threat.ts ceilingRiskKind + hammerBackPick + planner.ts:2074-2135)
	// ONLY runs when ceilingRiskKind != 0 (freeze ceiling above or enemy hammer launches us into freeze)!
	const int RiskKind = (Cfg.m_Strong && !FrozenNow && EnemyAlive && EnemyFreezeTicks == 0)
		? CeilingRiskKind(pCol, StartMe, StartEn)
		: 0;
	if(RiskKind != 0 && !OverHard())
	{
		struct SHbCand
		{
			std::vector<SPlanStep> m_Plan;
			std::vector<int> m_Grid;
			float m_Hold = 0.0f;
			float m_Adv = 0.0f;
		};
		std::vector<SHbCand> vHbCands;
		vHbCands.reserve(8);
		vHbCands.push_back({vBest, vBestGrid, BestScore, 0.0f});
		for(const auto &Tp : vThreatPool)
			vHbCands.push_back({Tp, vStepTicks, -1e30f, 0.0f});

		// Exact breakContactSeeds() from planner.ts:2126-2135
		const bool BelowUs = (EnemyCore.m_Pos.y > SelfCore.m_Pos.y);
		const float DownAim = BelowUs ? 0.0f : WrapAngle(PI_F * 0.5f - AimAt);
		std::vector<SPlanStep> BreakStop((size_t)Steps, SPlanStep{0, 0, 0, 0, 0.0f});
		std::vector<SPlanStep> BreakDown((size_t)Steps, SPlanStep{0, 0, 1, 0, DownAim});
		vHbCands.push_back({std::move(BreakStop), vStepTicks, -1e30f, 0.0f});
		vHbCands.push_back({std::move(BreakDown), vStepTicks, -1e30f, 0.0f});

		int ScoredCount = 0;
		for(int c = 0; c < (int)vHbCands.size(); c++)
		{
			if(c > 0 && OverHard())
				break;
			if(c > 0)
				vHbCands[c].m_Hold = EvaluatePlan(pCol, Tuning, StartMe, StartEn, pStartPartner, PartnerFrozen, PrevInput, vHbCands[c].m_Plan, vHbCands[c].m_Grid, PredictedEnemyIn, 0, 0, Cfg, 1.5f);
			vHbCands[c].m_Adv = EvaluatePlan(pCol, Tuning, StartMe, StartEn, pStartPartner, PartnerFrozen, PrevInput, vHbCands[c].m_Plan, vHbCands[c].m_Grid, PredictedEnemyIn, 2, 0, Cfg, 1.5f);
			ScoredCount++;
		}

		// Exact hammerBackPick(scored, lambda=0.5) from threat.ts:146-164: hold - 0.5 * max(0, hold - adv)
		if(ScoredCount > 1)
		{
			float TopHold = -1e30f;
			for(int c = 0; c < ScoredCount; c++)
				TopHold = std::max(TopHold, vHbCands[c].m_Hold);
			int BestIdx = 0;
			float PickVal = TopHold - 0.5f * std::max(0.0f, vHbCands[0].m_Hold - vHbCands[0].m_Adv);
			for(int c = 1; c < ScoredCount; c++)
			{
				float V = vHbCands[c].m_Hold - 0.5f * std::max(0.0f, vHbCands[c].m_Hold - vHbCands[c].m_Adv);
				if(V > PickVal)
				{
					PickVal = V;
					BestIdx = c;
				}
			}
			if(BestIdx > 0)
			{
				vBest = std::move(vHbCands[BestIdx].m_Plan);
				vBestGrid = std::move(vHbCands[BestIdx].m_Grid);
				BestScore = vHbCands[BestIdx].m_Hold;
			}
		}
	}

	// Exact ddnet-ai lateGuard (LIVE_PLANNER_CFG.lateGuard = 1): protect against 1-tick latency into freeze
	if(Cfg.m_Strong && !FrozenNow && RiskKind != 1 && !OverHard())
	{
		int OnOutAt = -1, LateOutAt = -1;
		float OnBest = EvaluatePlan(pCol, Tuning, StartMe, StartEn, pStartPartner, PartnerFrozen, PrevInput, vBest, vBestGrid, PredictedEnemyIn, 0, 0, Cfg, 1.5f, nullptr, nullptr, nullptr, nullptr, &OnOutAt);
		float LateBest = EvaluatePlan(pCol, Tuning, StartMe, StartEn, pStartPartner, PartnerFrozen, PrevInput, vBest, vBestGrid, PredictedEnemyIn, 0, 1, Cfg, 1.5f, nullptr, nullptr, nullptr, nullptr, &LateOutAt);
		if(OnOutAt < 0 && LateOutAt >= 0)
		{
			struct SLgCand
			{
				std::vector<SPlanStep> m_Plan;
				std::vector<int> m_Grid;
			};
			std::vector<SLgCand> vLgCands;
			vLgCands.reserve(14);
			for(const auto &Lp : vLatePool)
				vLgCands.push_back({Lp, vStepTicks});
			if(!vBestStay.empty())
				vLgCands.push_back({vBestStay, (vBestStay.size() == vBestGrid.size()) ? vBestGrid : vStepTicks});
			if(PrevInput.m_Jump == 0 && !vBest.empty())
			{
				if(vBest[0].m_Jump == 0)
				{
					std::vector<SPlanStep> JumpNow = vBest;
					JumpNow[0].m_Jump = 1;
					vLgCands.push_back({std::move(JumpNow), vBestGrid});
				}
				for(size_t j = 0; j < std::min<size_t>(4, vLatePool.size()); j++)
				{
					if(!vLatePool[j].empty() && vLatePool[j][0].m_Jump == 0)
					{
						std::vector<SPlanStep> Jp = vLatePool[j];
						Jp[0].m_Jump = 1;
						vLgCands.push_back({std::move(Jp), vStepTicks});
					}
				}
			}

			float BestGuard = 0.5f * OnBest + 0.5f * LateBest + 1.0f;
			int PickIdx = -1;
			float PickOn = OnBest;
			for(int c = 0; c < (int)vLgCands.size(); c++)
			{
				if(OverHard())
					break;
				int COnAt = -1, CLateAt = -1;
				float COn = EvaluatePlan(pCol, Tuning, StartMe, StartEn, pStartPartner, PartnerFrozen, PrevInput, vLgCands[c].m_Plan, vLgCands[c].m_Grid, PredictedEnemyIn, 0, 0, Cfg, 1.5f, nullptr, nullptr, nullptr, nullptr, &COnAt);
				if(COnAt >= 0)
					continue;
				float CLate = EvaluatePlan(pCol, Tuning, StartMe, StartEn, pStartPartner, PartnerFrozen, PrevInput, vLgCands[c].m_Plan, vLgCands[c].m_Grid, PredictedEnemyIn, 0, 1, Cfg, 1.5f, nullptr, nullptr, nullptr, nullptr, &CLateAt);
				float GuardSc = 0.5f * COn + 0.5f * CLate;
				if(GuardSc > BestGuard)
				{
					BestGuard = GuardSc;
					PickIdx = c;
					PickOn = COn;
				}
			}
			if(PickIdx >= 0)
			{
				vBest = std::move(vLgCands[PickIdx].m_Plan);
				vBestGrid = std::move(vLgCands[PickIdx].m_Grid);
				BestScore = PickOn;
			}
		}
	}

	if((int)vBest.size() == Steps)
		m_vWarmPlan = vBest;
	m_vCarriedPlan = vBest;
	m_vCarriedGrid = vBestGrid;
	m_CarriedAtTick = CurrentTick;

	// Exact ddnet-ai aimKeep (keepAnnounced) & aimTidy (planner.ts:1871-2032, 2990-3091)
	auto IsKeyPressStep = [&](const std::vector<SPlanStep> &Plan, int s, int PrevHook) -> bool {
		if(s < 0 || s >= (int)Plan.size())
			return false;
		bool HookEdge = (Plan[s].m_Hook == 1) && ((s == 0) ? (PrevHook == 0) : (Plan[s - 1].m_Hook == 0));
		return (Plan[s].m_Fire == 1) || HookEdge;
	};

	if(Cfg.m_WallDir == 0 && Cfg.m_AimKeepMargin > 0.0f && m_HasAnnouncedKey && !OverHard())
	{
		int KeyStep = -1, KeyAtTicks = 0;
		for(int k = 0, t = 0; k < (int)vBest.size(); t += vBestGrid[std::min(k, (int)vBestGrid.size() - 1)], k++)
		{
			if(IsKeyPressStep(vBest, k, PrevInput.m_Hook))
			{
				KeyStep = k;
				KeyAtTicks = t;
				break;
			}
		}
		if(KeyStep >= 0 && KeyAtTicks <= 10 && std::abs(CurrentTick + KeyAtTicks - m_AnnouncedTick) <= 2)
		{
			const float CurAimAbs = vBest[KeyStep].m_Aim + AimAt;
			float Off = WrapAngle(m_AnnouncedAim - CurAimAbs);
			if(std::fabs(Off) > (4.0f * PI_F / 180.0f))
			{
				int Led = 0;
				for(int k = KeyStep - 1, ticks = 0; k >= 0; k--)
				{
					ticks += vBestGrid[std::min(k, (int)vBestGrid.size() - 1)];
					if(ticks > 6 || vBest[k].m_Hook != 0 || IsKeyPressStep(vBest, k, PrevInput.m_Hook))
						break;
					Led++;
				}
				float Gain = 1.0f - std::pow(1.0f - AIM_SMOOTHING, (float)(Led + 1));
				std::vector<SPlanStep> vVar = vBest;
				vVar[KeyStep].m_Aim = WrapAngle(vVar[KeyStep].m_Aim + Off / std::max(0.1f, Gain));
				float VarScore = EvaluatePlan(pCol, Tuning, StartMe, StartEn, pStartPartner, PartnerFrozen, PrevInput, vVar, vBestGrid, PredictedEnemyIn, 0, 0, Cfg, 1.5f);
				if(VarScore >= BestScore - Cfg.m_AimKeepMargin)
				{
					vBest = std::move(vVar);
					BestScore = VarScore;
				}
			}
		}
	}

	const SPlanStep &First = vBest[0];
	float Aim = First.m_Aim + AimAt;
	if(Cfg.m_WallDir == 0 && Cfg.m_UseAimTidy && !IsKeyPressStep(vBest, 0, PrevInput.m_Hook) &&
		!(First.m_Hook == 1 && StartMe.m_Core.m_HookState != HOOK_GRABBED))
	{
		bool Tidied = false;
		for(int j = 1, ticks = 0; j < (int)vBest.size(); j++)
		{
			ticks += vBestGrid[std::min(j - 1, (int)vBestGrid.size() - 1)];
			if(ticks > 6)
				break;
			if(IsKeyPressStep(vBest, j, PrevInput.m_Hook))
			{
				Aim = vBest[j].m_Aim + AimAt;
				Tidied = true;
				break;
			}
		}
		if(!Tidied && m_KeyedAtTick >= 0 && CurrentTick >= m_KeyedAtTick && (CurrentTick - m_KeyedAtTick) <= 6 &&
			(PrevInput.m_TargetX != 0 || PrevInput.m_TargetY != 0))
		{
			Aim = std::atan2((float)PrevInput.m_TargetY, (float)PrevInput.m_TargetX);
		}
	}

	float SnapAngle = Aim;
	bool Snapped = SnapAim(pCol, StartMe, StartEn, First, PrevInput, Aim, &SnapAngle);
	if(Snapped)
		Aim = SnapAngle;

	bool AlreadyOut = (StartMe.m_Core.m_HookState == HOOK_FLYING || StartMe.m_Core.m_HookState == HOOK_GRABBED);
	float HookCheckAim = Snapped ? Aim : ExecutedAimAngle(PrevInput, Aim);
	bool HookOk = (!First.m_Hook) || AlreadyOut || (HookWouldReach(pCol, StartMe, StartEn, HookCheckAim) && !RopeCatchesSpare(pCol, StartMe, StartEn, HookCheckAim, Cfg.m_vSpares));
	if(Snapped && !HookOk)
	{
		Snapped = false;
		Aim = First.m_Aim + AimAt;
		HookCheckAim = ExecutedAimAngle(PrevInput, Aim);
		HookOk = HookWouldReach(pCol, StartMe, StartEn, HookCheckAim) && !RopeCatchesSpare(pCol, StartMe, StartEn, HookCheckAim, Cfg.m_vSpares);
	}

	// Update announce memory (aimKeep / aimTidy)
	int KeyAt = -1;
	float KeyAim = Aim;
	for(int i = 0, at = 0; i < (int)vBest.size(); at += vBestGrid[std::min(i, (int)vBestGrid.size() - 1)], i++)
	{
		if(IsKeyPressStep(vBest, i, PrevInput.m_Hook))
		{
			KeyAt = at;
			KeyAim = (i == 0) ? Aim : (vBest[i].m_Aim + AimAt);
			break;
		}
	}
	if(KeyAt == 0)
		m_KeyedAtTick = CurrentTick;
	if(Cfg.m_WallDir == 0 && Cfg.m_AimKeepMargin > 0.0f)
	{
		if(KeyAt > 0)
		{
			m_HasAnnouncedKey = true;
			m_AnnouncedTick = CurrentTick + KeyAt;
			m_AnnouncedAim = KeyAim;
		}
		else if(KeyAt == 0 || CurrentTick > m_AnnouncedTick + 6)
		{
			m_HasAnnouncedKey = false;
		}
	}
	else
	{
		m_HasAnnouncedKey = false;
	}

	float EnemyDist = EnemyAlive ? distance(SelfCore.m_Pos, EnemyCore.m_Pos) : 0.0f;
	CNetObj_PlayerInput Out = StepToInput(
		pCol, Tuning, First, PrevInput, EnemyDist, HookOk,
		SelfCore.m_Pos, StartEn, SelfCore.HookedPlayer() == EnemyCore.m_Id,
		Aim, Snapped, Cfg);

	if(Cfg.m_SpinHammer && (Out.m_Fire & 1) != 0 && EnemyAlive && EnemyDist <= 90.0f)
	{
		vec2 Diff = EnemyCore.m_Pos - SelfCore.m_Pos;
		float SpinAngle = std::atan2(Diff.y, Diff.x) + ((CurrentTick & 1) ? 0.25f : -0.25f);
		SnapTarget(Out, SpinAngle);
	}

	// Only apply greedy Guard() shield when CEM failed to find a 0-freeze survival path (BestSelfOut > 0),
	// matching ddnet-ai bot.ts:7836-7840 where planner handles jumps/dodges directly without Guard() vetoing jump arcs.
	if(Cfg.m_UseGuardShield && BestSelfOut > 0)
		Out = Guard(pCol, Tuning, SelfCore, Out, PrevInput);

	m_CommittedInput = Out;
	m_CommitLeft = Cfg.m_Strong ? 0 : 1;
	if(Out.m_Direction != m_LastDir)
	{
		m_LastDir = Out.m_Direction;
		m_DirSinceTick = CurrentTick;
	}
	return Out;
}

// ============================================================================
// Exact DDNet Physics Predictors for Manual Block PvP Assist (Copy Love Box)
// ============================================================================

bool CArgonDdnetAiPlanner::HammerHitsTarget(vec2 AttackerPos, vec2 VictimPos, vec2 AimDir)
{
	float Len = length(AimDir);
	vec2 Dir = (Len > 1e-6f) ? (AimDir / Len) : vec2(1.0f, 0.0f);
	vec2 StrikeStart = AttackerPos + Dir * (PHYSICAL_SIZE * 0.75f);
	return distance(VictimPos, StrikeStart) < HAMMER_REACH;
}

SArgonFreezeSimResult CArgonDdnetAiPlanner::SimulateFlightFreeze(
	CCollision *pCol,
	const CCharacterCore &VictimCore,
	int MaxTicks,
	bool CheckStrafeEscape,
	bool RecordArc) const
{
	SArgonFreezeSimResult Res;
	if(!pCol || MaxTicks <= 0)
		return Res;

	auto RunSim = [&](int EscapeDir, int EscapeJumpTick, std::vector<vec2> *pOutArc, int *pOutTicks, vec2 *pOutPos) -> bool {
		CWorldCore World;
		CTeamsCore Teams;
		Teams.Reset();
		CCharacterCore Core = VictimCore;
		DetachAndResetSimCore(Core, pCol, &Teams, 0);
		Core.m_HookState = HOOK_IDLE;
		Core.SetCoreWorld(&World, pCol, &Teams);
		World.m_apCharacters[0] = &Core;

		if(pOutArc)
		{
			pOutArc->clear();
			pOutArc->reserve((size_t)MaxTicks + 1);
			pOutArc->push_back(Core.m_Pos);
		}

		for(int t = 1; t <= MaxTicks; t++)
		{
			CNetObj_PlayerInput In = {};
			In.m_Direction = EscapeDir;
			In.m_Jump = (EscapeJumpTick >= 0 && t == EscapeJumpTick) ? 1 : 0;
			Core.m_Input = In;
			ApplyJumpRules(Core);
			Core.Tick(true, true);
			Core.Move();

			if(pOutArc)
				pOutArc->push_back(Core.m_Pos);

			if(IsHazardPos(pCol, Core.m_Pos))
			{
				if(pOutTicks)
					*pOutTicks = t;
				if(pOutPos)
					*pOutPos = Core.m_Pos;
				return true;
			}
			if(t >= 4 && IsGroundedPos(pCol, Core.m_Pos) && std::fabs(Core.m_Vel.x) < 2.5f && std::fabs(Core.m_Vel.y) < 0.5f)
				return false;
		}
		return false;
	};

	int BaseTicks = 0;
	vec2 BasePos(0.0f, 0.0f);
	if(!RunSim(0, -1, RecordArc ? &Res.m_vArc : nullptr, &BaseTicks, &BasePos))
		return Res;

	Res.m_WillFreeze = true;
	Res.m_TicksToFreeze = BaseTicks;
	Res.m_FreezePos = BasePos;

	if(!CheckStrafeEscape)
	{
		Res.m_Guaranteed = true;
		return Res;
	}

	int CounterDir = (BasePos.x >= VictimCore.m_Pos.x) ? -1 : 1;
	bool FreezesEvenWithStrafe = RunSim(CounterDir, -1, nullptr, nullptr, nullptr);
	bool FreezesEvenWithJump = true;
	if(ComputeJumpsLeft(VictimCore, pCol) > 0)
		FreezesEvenWithJump = RunSim(CounterDir, 3, nullptr, nullptr, nullptr);

	Res.m_Guaranteed = FreezesEvenWithStrafe && FreezesEvenWithJump;
	return Res;
}

SArgonFreezeSimResult CArgonDdnetAiPlanner::SimulateHammerFreeze(
	CCollision *pCol,
	const CTuningParams &Tuning,
	const CCharacterCore &AttackerCore,
	const CCharacterCore &VictimCore,
	int MaxTicks,
	bool CheckStrafeEscape,
	bool RecordArc) const
{
	SArgonFreezeSimResult Res;
	if(!pCol || AttackerCore.m_HammerHitDisabled)
		return Res;

	vec2 Diff = VictimCore.m_Pos - AttackerCore.m_Pos;
	float Dist = length(Diff);
	if(Dist > HAMMER_REACH + PHYSICAL_SIZE * 0.75f + 2.0f)
		return Res;

	vec2 Dir = (Dist > 1e-6f) ? (Diff / Dist) : vec2(0.0f, -1.0f);
	if(!HammerHitsTarget(AttackerCore.m_Pos, VictimCore.m_Pos, Dir))
		return Res;

	vec2 B(Dir.x, Dir.y - 1.1f);
	float BL = length(B);
	if(BL < 1e-6f)
		BL = 1.0f;
	float Strength = (float)Tuning.m_HammerStrength;
	if(Strength <= 0.0f)
		Strength = 1.0f;

	CCharacterCore Knocked = VictimCore;
	int MoveRestr = pCol->GetMoveRestrictions(Knocked.m_Pos);
	vec2 Temp = ClampVel(MoveRestr, Knocked.m_Vel + (B / BL) * 10.0f);
	vec2 Force((Temp.x - Knocked.m_Vel.x) * Strength, (-1.0f + (Temp.y - Knocked.m_Vel.y)) * Strength);
	Knocked.m_Vel = ClampVel(MoveRestr, Knocked.m_Vel + Force);

	return SimulateFlightFreeze(pCol, Knocked, MaxTicks, CheckStrafeEscape, RecordArc);
}

bool CArgonDdnetAiPlanner::FindWallRescueHook(
	CCollision *pCol,
	const CCharacterCore &SelfCore,
	vec2 FreezePos,
	int *pOutTargetX,
	int *pOutTargetY,
	int *pOutDir) const
{
	if(!pCol)
		return false;

	const int AwayDir = (SelfCore.m_Pos.x >= FreezePos.x) ? 1 : -1;
	// Try 9 upward/side hook angles (prioritizing away from freeze)
	static const float aAngles[9] = {-1.57f, -1.15f, -2.00f, -0.80f, -2.35f, -0.45f, -2.70f, -0.20f, -2.95f};
	for(float Ang : aAngles)
	{
		vec2 Dir(std::cos(Ang), std::sin(Ang));
		vec2 HitPos;
		int Flag = pCol->IntersectLineTeleHook(SelfCore.m_Pos, SelfCore.m_Pos + Dir * (HOOK_LENGTH - 12.0f), &HitPos, nullptr);
		if(Flag == 0 || Flag == TILE_NOHOOK)
			continue;

		// Simulate 14 ticks holding this hook to verify it genuinely saves us from freeze!
		CWorldCore World;
		CTeamsCore Teams;
		Teams.Reset();
		CCharacterCore Core = SelfCore;
		DetachAndResetSimCore(Core, pCol, &Teams, 0);
		Core.m_HookState = HOOK_IDLE;
		Core.SetCoreWorld(&World, pCol, &Teams);
		World.m_apCharacters[0] = &Core;

		bool Safe = true;
		for(int t = 0; t < 14; t++)
		{
			CNetObj_PlayerInput In = {};
			In.m_Direction = AwayDir;
			In.m_Jump = (t == 0) ? 1 : 0;
			In.m_Hook = 1;
			In.m_TargetX = round_to_int(Dir.x * 280.0f);
			In.m_TargetY = round_to_int(Dir.y * 280.0f);
			Core.m_Input = In;
			ApplyJumpRules(Core);
			Core.Tick(true, true);
			Core.Move();
			if(IsHazardPos(pCol, Core.m_Pos))
			{
				Safe = false;
				break;
			}
		}
		if(Safe && (Core.m_Vel.y < 1.5f || Core.m_Pos.y < SelfCore.m_Pos.y + 16.0f))
		{
			if(pOutTargetX)
				*pOutTargetX = round_to_int(Dir.x * 280.0f);
			if(pOutTargetY)
				*pOutTargetY = round_to_int(Dir.y * 280.0f);
			if(pOutDir)
				*pOutDir = AwayDir;
			return true;
		}
	}
	return false;
}

bool CArgonDdnetAiPlanner::AssistTubeCrossing(
	CCollision *pCol,
	const CTuningParams &Tuning,
	const CCharacterCore &SelfCore,
	int WbSide,
	int CurrentTick,
	const CNetObj_PlayerInput &PrevInput,
	CNetObj_PlayerInput &OutInput,
	bool SelfFrozen,
	int SelfFreezeTicks)
{
	if(!pCol || !m_Wb.m_Valid || WbSide == 0)
		return false;
	const SArgonWbSide &Side = GetWbSide(WbSide);
	vec2 GoalPos = !Side.m_vSpots.empty() ? TileCenter(Side.m_vSpots[0]) : vec2(0.0f, 0.0f);
	return StepCrossing(pCol, Tuning, SelfCore, Side, WbSide, CurrentTick, PrevInput, OutInput, SelfFrozen, SelfFreezeTicks, GoalPos);
}
