#ifndef GAME_CLIENT_COMPONENTS_ARGON_AI_H
#define GAME_CLIENT_COMPONENTS_ARGON_AI_H

#include <base/vmath.h>

#include <generated/protocol.h>

#include <game/collision.h>
#include <game/gamecore.h>

#include <array>
#include <cstdint>
#include <string>
#include <vector>

// Full 1-to-1 C++ port of ddnet-ai:
// - src/nn/mlp.ts + opponent.json (224->192->96->10 opponent direction MLP)
// - src/env/obs.ts (214 features) + src/train/humanImitate.ts (10 features)
// - src/env/action.ts (DecodeAction)
// - src/plan/planner.ts (CEM, Strong mode, wide/movement/hook seeds, polishRope, notNow, escapeSearch, opponentMix)
// - src/plan/throwLines.ts (throwLines, frozenThrowLines, wallSwingLines, airChainLines)
// - src/bot/wayblock.ts + crossing.ts (Copy Love Box / Mega / TF / 2s Left & Right WB, tube crossing, WbSideChooser)
// - src/bot/bot.ts guard() freeze/death escape shield & BFS map-wide navigation

class CArgonMlp
{
public:
	static constexpr int OBS_SIZE = 214;
	static constexpr int ACTION_SIZE = 10;
	static constexpr int OPP_IN_SIZE = 224;

	bool LoadFromJsonFile(const char *pPath);
	bool IsLoaded() const { return m_Loaded; }
	int Inputs() const { return m_Inputs; }
	int Outputs() const { return m_Outputs; }

	void Forward(const float *pInput, float *pOutput) const;

private:
	struct SLayer
	{
		int m_WOffset;
		int m_BOffset;
		int m_In;
		int m_Out;
	};

	bool m_Loaded = false;
	int m_Inputs = 0;
	int m_Outputs = 0;
	std::vector<SLayer> m_vLayers;
	std::vector<float> m_vParams;
	mutable std::vector<std::vector<float>> m_vScratch;
};

struct SArgonAiProjectile
{
	vec2 m_Pos;
	vec2 m_Vel;
};

struct SArgonSpare
{
	vec2 m_Pos;
	vec2 m_Vel;
};

struct SArgonThirdTee
{
	CCharacterCore m_Core;
	int m_FreezeTicks = 0;
	CNetObj_PlayerInput m_Input = {};
};

struct SArgonFreezeSimResult
{
	bool m_WillFreeze = false;
	bool m_Guaranteed = false;
	int m_TicksToFreeze = 0;
	vec2 m_FreezePos = vec2(0.0f, 0.0f);
	std::vector<vec2> m_vArc;
};

struct SArgonTileBox
{
	int m_X0, m_Y0, m_X1, m_Y1;
	bool Contains(int Tx, int Ty) const { return Tx >= m_X0 && Tx <= m_X1 && Ty >= m_Y0 && Ty <= m_Y1; }
};

struct SArgonWallRoute
{
	bool m_Valid = false;
	std::vector<ivec2> m_vAnchors;
	std::vector<SArgonTileBox> m_vShelf;
	std::vector<SArgonTileBox> m_vRoom;
	int m_LastRow = 58;
	int m_MissRow = 64;
};

struct SArgonWbGuardGeom
{
	SArgonTileBox m_Shelf = {0, 0, 0, 0};
	SArgonTileBox m_Column = {0, 0, 0, 0};
	SArgonTileBox m_Landing = {0, 0, 0, 0};
	SArgonTileBox m_Foot = {0, 0, 0, 0};
	SArgonTileBox m_Passage = {0, 0, 0, 0};
	SArgonTileBox m_Corridor = {0, 0, 0, 0};
	ivec2 m_Job = ivec2(0, 0);
	ivec2 m_StepOff = ivec2(0, 0);
};

struct SArgonWbSide
{
	std::vector<SArgonTileBox> m_vZone;
	std::vector<SArgonTileBox> m_vApproach;
	std::vector<SArgonTileBox> m_vLeash;
	std::vector<ivec2> m_vSpots;
	ivec2 m_Watch = ivec2(0, 0);
	// Freeze tube crossing data (spawn -> WB hall)
	bool m_HasCrossing = false;
	std::vector<SArgonTileBox> m_vFrom;
	SArgonTileBox m_Chamber = {0, 0, 0, 0};
	ivec2 m_StartTile = ivec2(0, 0);
	std::vector<ivec2> m_vAnchors;
	std::vector<int> m_vDirectAnchors;
	std::vector<SArgonTileBox> m_vLanding;
	std::vector<SArgonTileBox> m_vExit;
	std::vector<SArgonTileBox> m_vJumpOff;
	std::vector<SArgonTileBox> m_vNoRoute;
	SArgonWallRoute m_Wall;
	ivec2 m_ExitTile = ivec2(0, 0);
	ivec2 m_HallTile = ivec2(0, 0);
	int m_Toward = -1; // -1 = left, +1 = right
	bool m_LeadAim = false;
	int m_ApproachDepth = 0; // 0 = default 5 tiles
};

struct SArgonWbDef
{
	bool m_Valid = false;
	bool m_OneSidedRight = false;
	std::string m_Name;
	SArgonWbSide m_Left;
	SArgonWbSide m_Right;
	std::vector<SArgonTileBox> m_vAvoid;
};

struct SArgonAiConfig
{
	bool m_Strong = true;
	bool m_AllowHammer = true;
	bool m_NoHammerUnfreeze = true;
	bool m_NoThawRope = true;
	bool m_SpinHammer = false;
	bool m_FastHammer = false;
	bool m_UseGuardShield = true;
	int m_WallDir = 0; // -1 = Left WB, +1 = Right WB, 0 = open map
	float m_StandoffPx = 250.0f;
	bool m_HasGoal = false;
	vec2 m_Goal = vec2(0.0f, 0.0f);
	float m_TravelWeight = 0.35f;
	std::vector<SArgonSpare> m_vSpares; // Friends / !team tees to never clip with hook or hammer
	std::vector<SArgonThirdTee> m_vThirdTees; // Up to 2 nearby non-target tees simulated in CEM rollouts
	std::vector<CNetObj_PlayerInput> m_vSelfInFlight; // Buffered sent inputs for unpredicted latency compensation
	bool m_UseAimTidy = true;
	float m_AimKeepMargin = 0.6f;
	float m_RopeExposure = 0.6f;
	float m_HookReleaseCost = 0.35f;
	float m_MemoryTrust = 0.9f;
	float m_ThirdTeeExposure = 0.35f;
};

class CArgonDdnetAiPlanner
{
public:
	CArgonDdnetAiPlanner();

	void InitModel();
	void OnMapLoad(const CCollision *pCollision, const char *pMapName = "");
	void Reset();
	void ResetCombatOnly();
	bool HasNeuralModel() const { return m_OpponentDirNet.IsLoaded(); }
	// Exact ddnet-ai bot.ts noteSelfFrozen + velocity context risk (memoryTrust)
	void NoteSelfFrozen(vec2 Pos, vec2 Vel = vec2(0.0f, 0.0f));

	// Wayblock (Left WB / Right WB / Auto WB)
	const SArgonWbDef &WbDef() const { return m_Wb; }
	bool HasWb() const { return m_Wb.m_Valid; }
	bool IsMapLoadedFor(const CCollision *pCollision) const { return pCollision != nullptr && m_pCachedCollision == pCollision && m_FieldW == pCollision->GetWidth() && m_FieldH == pCollision->GetHeight(); }
	void SetCustomWbSpot(int Side, vec2 Pos); // Side: -1 = left, +1 = right
	const SArgonWbSide &GetWbSide(int Side) const { return (m_Wb.m_OneSidedRight || Side > 0) ? m_Wb.m_Right : m_Wb.m_Left; }
	SArgonWbGuardGeom GetWbGuardGeom(int Side) const;
	bool IsInWbLeash(int Side, vec2 Pos) const;
	bool IsInWbHall(int Side, vec2 Pos) const;
	bool IsInWbZone(int Side, vec2 Pos) const;
	bool IsInAvoidBox(vec2 Pos) const;
	bool IsInTransitZone(vec2 Pos) const;
	bool IsCrossingActive() const { return m_CrossingProgram.m_Active; }
	void CancelCrossing()
	{
		m_CrossingProgram.m_Active = false;
		m_CrossingStartTick = -1;
		m_CrossingRanOut = false;
		m_CrossingHops = 0;
		m_RoomDrops = 0;
		m_WallThrown = false;
		m_WallDropped = false;
		m_CrossLapKind = 0;
		m_CrossLapAt = 0;
	}
	int PickAutoWbSide(int LeftCount, int RightCount, vec2 SelfPos);

	// Full-map & WB BFS navigation (with real-physics Copy Love Box tube crossing & 20-tick rollout Nav)
	vec2 ComputeTravelWaypoint(const CCollision *pCollision, vec2 FromPos, vec2 GoalPos, bool RespectAvoid = false, int WbNoRouteSide = 0);
	// Exact ddnet-ai isSealed(tee) & nearFreeze(pos) wrappers for ExecuteBlockerBot target picking
	bool IsSealedFreeze(const CCollision *pCollision, vec2 Pos, vec2 Vel) const { return RestsInFreeze(pCollision, Pos, Vel) > 0.0f; }
	bool IsNearFreeze(const CCollision *pCollision, vec2 Pos) const;
	// Exact ddnet-ai bot.ts wander() idle/watch movement + wbStillSettle + Guard()
	CNetObj_PlayerInput WanderStep(
		CCollision *pCollision,
		const CTuningParams &Tuning,
		const CCharacterCore &SelfCore,
		const CNetObj_PlayerInput &PrevInput,
		int CurrentTick,
		bool HasAnchorX,
		float AnchorX,
		bool HasLookAt,
		vec2 LookAt,
		bool Still);
	bool HasTravelPath(vec2 FromPos) const;
	bool NeedsRespawnForNav() const { return m_NavWantsRespawn; }
	void ClearNavRespawn()
	{
		m_NavWantsRespawn = false;
		m_NavStuckTicks = 0;
		m_CrossingProgram.m_Active = false;
		m_RoomDrops = 0;
		m_WallThrown = false;
		m_WallDropped = false;
		m_CrossLapKind = 0;
		m_CrossLapAt = 0;
	}
	CNetObj_PlayerInput NavigateTo(
		CCollision *pCollision,
		const CTuningParams &Tuning,
		const CCharacterCore &SelfCore,
		vec2 GoalPos,
		const CNetObj_PlayerInput &PrevInput,
		int CurrentTick,
		int WbSideForCrossing = 0,
		bool SelfFrozen = false,
		int SelfFreezeTicks = 0);

	// Runs full 1-to-1 ddnet-ai Strong CEM + throwLines + wallSwingLines + polishRope + notNow + opponent.json MLP + Guard()
	CNetObj_PlayerInput Decide(
		CCollision *pCollision,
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
		const SArgonAiConfig &Cfg);

	// 1-to-1 port of ddnet-ai bot.ts guard() freeze/death escape shield
	CNetObj_PlayerInput Guard(
		CCollision *pCollision,
		const CTuningParams &Tuning,
		const CCharacterCore &SelfCore,
		const CNetObj_PlayerInput &WantedInput,
		const CNetObj_PlayerInput &PrevInput) const;

	float HazardNearness(vec2 Pos) const;
	float UnfreezeNearness(vec2 Pos) const;

	// Exact DDNet physics simulation for manual Block PvP Assist (Copy Love Box)
	SArgonFreezeSimResult SimulateFlightFreeze(
		CCollision *pCollision,
		const CCharacterCore &VictimCore,
		int MaxTicks = 30,
		bool CheckStrafeEscape = true,
		bool RecordArc = false) const;

	SArgonFreezeSimResult SimulateHammerFreeze(
		CCollision *pCollision,
		const CTuningParams &Tuning,
		const CCharacterCore &AttackerCore,
		const CCharacterCore &VictimCore,
		int MaxTicks = 35,
		bool CheckStrafeEscape = true,
		bool RecordArc = false) const;

	static bool HammerHitsTarget(vec2 AttackerPos, vec2 VictimPos, vec2 AimDir);

	// Manual Block Movement Helpers (ddnet-ai physics-verified):
	bool FindWallRescueHook(
		CCollision *pCollision,
		const CCharacterCore &SelfCore,
		vec2 FreezePos,
		int *pOutTargetX,
		int *pOutTargetY,
		int *pOutDir) const;

	bool AssistTubeCrossing(
		CCollision *pCollision,
		const CTuningParams &Tuning,
		const CCharacterCore &SelfCore,
		int WbSide,
		int CurrentTick,
		const CNetObj_PlayerInput &PrevInput,
		CNetObj_PlayerInput &OutInput,
		bool SelfFrozen = false,
		int SelfFreezeTicks = 0);

private:
	struct SPlanStep
	{
		int m_Dir = 0;
		int m_Jump = 0;
		int m_Hook = 0;
		int m_Fire = 0;
		float m_Aim = 0.0f;
	};

	struct SStepDist
	{
		float m_PLeft = 0.33f;
		float m_PRight = 0.33f;
		float m_PJump = 0.15f;
		float m_PHook = 0.25f;
		float m_PFire = 0.15f;
		float m_Aim = 0.0f;
		float m_AimSpread = 1.4f;
	};

	struct SSimTee
	{
		CCharacterCore m_Core;
		bool m_Alive = true;
		int m_FreezeTicks = 0;
		int m_ReloadTimer = 0;
		int m_PrevFire = 0;
		int m_AttackTick = 0;
	};

	struct SRng
	{
		uint32_t m_State = 0x9E3779B9u;
		uint32_t NextU32();
		float NextFloat();
		float NextGaussian();
	};

	void BuildFields(const CCollision *pCollision);
	void DetectWayblock(const CCollision *pCollision, const char *pMapName);
	bool IsHazardPos(const CCollision *pCollision, vec2 Pos) const;
	bool IsFreezePos(const CCollision *pCollision, vec2 Pos) const;
	bool IsDeathPos(const CCollision *pCollision, vec2 Pos) const;
	bool IsUnfreezePos(const CCollision *pCollision, vec2 Pos) const;
	bool IsNoHookPos(const CCollision *pCollision, vec2 Pos) const;
	bool IsGroundedPos(const CCollision *pCollision, vec2 Pos) const;
	float FreezeGapPx(const CCollision *pCollision, vec2 Pos) const;

	void EncodeObs(
		const CCollision *pCollision,
		const SSimTee &Self,
		const SSimTee &Enemy,
		int SelfId,
		int EnemyId,
		int Tick,
		const std::vector<SArgonAiProjectile> &vProjectiles,
		float *pOut) const;

	static void EncodeHumanTarget(const CNetObj_PlayerInput &Input, bool Fired, int ActiveWeapon, float *pOut);
	int PredictOpponentDir(
		const CCollision *pCollision,
		const SSimTee &Self,
		const SSimTee &Enemy,
		int SelfId,
		int EnemyId,
		int Tick,
		const CNetObj_PlayerInput &EnemyInput,
		const std::vector<SArgonAiProjectile> &vProjectiles) const;

	static CNetObj_PlayerInput DecodeAction(const float *pRaw, const CNetObj_PlayerInput &Prev, bool Airborne);
	CNetObj_PlayerInput StepToInput(
		CCollision *pCollision,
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
		const SArgonAiConfig &Cfg) const;

	bool HookWouldReach(const CCollision *pCollision, const SSimTee &Me, const SSimTee &En, float Angle) const;
	bool RopeCatchesSpare(const CCollision *pCollision, const SSimTee &Me, const SSimTee &En, float Angle, const std::vector<SArgonSpare> &vSpares) const;
	bool SnapAim(const CCollision *pCollision, const SSimTee &Me, const SSimTee &En, const SPlanStep &Step, const CNetObj_PlayerInput &Prev, float PlannedAim, float *pOutAngle) const;
	static bool HammerWouldHit(vec2 MePos, vec2 EnPos, vec2 EnVel, int TargetX, int TargetY);
	float LaunchLandsInHazard(const CCollision *pCollision, vec2 At, vec2 From, float Sep) const;
	float LaunchFlightLandsInHazard(const CCollision *pCollision, vec2 At, vec2 From, float Sep, vec2 Vel) const;
	float FreezeMemoryRisk(vec2 Pos) const;
	float FreezeContextSafety(vec2 Pos, vec2 Vel) const;
	float DragCrossesHazard(const CCollision *pCollision, vec2 At, vec2 From, float Sep) const;
	bool InRopeThreat(const CCollision *pCollision, const SSimTee &Me, const SSimTee &En, int EnSimId, int SelfSimId, float Sep) const;
	float RestsInFreeze(const CCollision *pCollision, vec2 Pos, vec2 Vel) const;
	float FlightEndsInHazard(const CCollision *pCollision, vec2 Pos, vec2 Vel) const;
	static vec2 RopeIntercept(const CCollision *pCollision, vec2 From, vec2 EnPos, vec2 EnVel);
	bool ThawEscapable(CCollision *pCollision, const CTuningParams &Tuning, const SSimTee &En, vec2 MePos, bool Strict = true) const;
	int CeilingRiskKind(const CCollision *pCollision, const SSimTee &Me, const SSimTee &En) const;
	static CNetObj_PlayerInput ReactiveOpponentInput(const CCollision *pCollision, const SSimTee &En, const SSimTee &Me, const CNetObj_PlayerInput &Prev);
	CNetObj_PlayerInput AdversarialOpponentInput(
		const CCollision *pCollision,
		const SSimTee &En,
		const SSimTee &Me,
		const CNetObj_PlayerInput &Held,
		int RolloutTick,
		bool &InOutReleasedHook,
		bool &InOutThrewHook,
		bool &InOutPressedFire,
		int &InOutFireState) const;

	void StepSimPair(
		CCollision *pCollision,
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
		SSimTee *pThirds = nullptr,
		const CNetObj_PlayerInput *pThirdIns = nullptr,
		int NumThirds = 0) const;

	float EvaluatePlan(
		CCollision *pCollision,
		const CTuningParams &Tuning,
		const SSimTee &StartMe,
		const SSimTee &StartEn,
		const SSimTee *pStartPartner,
		bool PartnerStartFrozen,
		const CNetObj_PlayerInput &PrevInput,
		const std::vector<SPlanStep> &vPlan,
		const std::vector<int> &vStepTicks,
		const CNetObj_PlayerInput &EnemyInput,
		int EnemyMode, // 0=predicted/hold, 1=reactive, 2=adversarial hammerBack
		int LateTicks, // 0=on-time, 1=lateGuard 1-tick lag probe
		const SArgonAiConfig &Cfg,
		float SelfFreezeBias,
		int *pOutSelfOut = nullptr,
		int *pOutEnemyOut = nullptr,
		bool *pOutEnemySealed = nullptr,
		float *pOutMinGap = nullptr,
		int *pOutSelfOutAt = nullptr) const;

	void BuildDist(std::vector<SStepDist> &vDist, int Steps, float AimAt, bool TrackAim) const;
	void SamplePlan(const std::vector<SStepDist> &vDist, std::vector<SPlanStep> &vOut);
	void Refit(std::vector<SStepDist> &vDist, const std::vector<std::vector<SPlanStep>> &vElites) const;
	void BuildSeedPlans(
		const CCollision *pCollision,
		const SSimTee &Me,
		const SSimTee &En,
		float AimAt,
		int Steps,
		std::vector<std::vector<SPlanStep>> &vOut) const;

	void BuildThrowCandidates(
		const CCollision *pCollision,
		const SSimTee &Me,
		const SSimTee &En,
		int Steps,
		const std::vector<int> &vStepTicks,
		int WallDir,
		std::vector<std::vector<SPlanStep>> &vOut) const;

	bool EscapeExists(
		CCollision *pCollision,
		const CTuningParams &Tuning,
		const CCharacterCore &StartCore,
		const CNetObj_PlayerInput &Candidate,
		int HorizonTicks) const;

	CArgonMlp m_OpponentDirNet;
	SRng m_Rng;

	const CCollision *m_pCachedCollision = nullptr;
	int m_FieldW = 0;
	int m_FieldH = 0;
	std::vector<int> m_vHazardDist;
	std::vector<int> m_vUnfreezeDist;
	std::vector<uint8_t> m_vCeilingDist;

	// Cached BFS travel field (for full-map & WB navigation)
	ivec2 m_TravelGoalTile = ivec2(-1, -1);
	bool m_TravelRespectAvoid = false;
	int m_TravelNoRouteSide = 0;
	std::vector<int> m_vTravelDist;

	// Exact Copy Love Box physics crossing program (port of ddnet-ai/src/bot/crossing.ts)
	struct SCrossingProgram
	{
		bool m_Active = false;
		bool m_IsSwing = false; // true = hook swing, false = hop/drop
		bool m_IsDirect = false;
		bool m_IsDrop = false;
		bool m_IsWall = false;
		bool m_IsRoom = false;
		bool m_InAir = false;
		bool m_Froze = false;
		int m_Side = 0;
		int m_StartTick = 0;
		ivec2 m_Anchor = ivec2(0, 0);
		int m_Hold = 0;
		int m_RopeAt = 0;
		int m_PreDir = 0;
		int m_Dir = 0;
		int m_Push = 0;
		int m_Brake = 0;
		int m_Run = 0;
		float m_BrakeVx = 1e9f;
		int m_JumpAt = -1;
		int m_JumpHold = 0;
		int m_MaxTicks = 0;
	};

	bool StepCrossing(
		CCollision *pCol,
		const CTuningParams &Tuning,
		const CCharacterCore &SelfCore,
		const SArgonWbSide &Side,
		int WbSide,
		int CurrentTick,
		const CNetObj_PlayerInput &PrevInput,
		CNetObj_PlayerInput &OutInput,
		bool SelfFrozen = false,
		int SelfFreezeTicks = 0,
		vec2 GoalPos = vec2(0.0f, 0.0f));

	// Wayblock definition (Copy Love Box / Mega / TF / 2s or custom)
	SArgonWbDef m_Wb;
	int m_AutoWbSide = 0; // -1 = left, +1 = right, 0 = undecided
	int m_NavStuckTicks = 0;
	int m_NavNoPathTicks = 0;
	int m_NavSteps = 0;
	bool m_NavWantsRespawn = false;
	vec2 m_NavLastPos = vec2(0.0f, 0.0f);
	bool m_ClimbActive = false;
	vec2 m_ClimbAnchor = vec2(0.0f, 0.0f);
	int m_ClimbStartTick = -1;
	SCrossingProgram m_CrossingProgram;
	int m_CrossingApproachDir = 0;
	int m_CrossingStartTick = -1;
	bool m_CrossingRanOut = false;
	bool m_CrossingDirectEmpty = false;
	int m_CrossingHops = 0;
	int m_RoomDrops = 0;
	bool m_WallThrown = false;
	bool m_WallDropped = false;
	int m_CrossLapKind = 0;
	int m_CrossLapAt = 0;
	int m_WanderDir = 0;
	int m_WanderUntilTick = 0;
	float m_WanderLook = 0.0f;
	float m_WanderAim = 0.0f;
	int m_WanderJumpUntilTick = 0;
	int m_WanderHookUntilTick = 0;

	// Announce aimKeep + aimTidy + freeze velocity memory (planner.ts)
	bool m_HasAnnouncedKey = false;
	int m_AnnouncedTick = -1;
	float m_AnnouncedAim = 0.0f;
	int m_KeyedAtTick = -1;
	struct SFreezeCtxEntry
	{
		int m_Tx = 0;
		int m_Ty = 0;
		vec2 m_Dir = vec2(0.0f, 0.0f);
		int m_Count = 0;
	};
	std::vector<SFreezeCtxEntry> m_vFreezeCtxMemory;

	// Per-map bounded open-addressed physics memos (eliminates synchronous frame micro-lag)
	struct SThawMemoEntry
	{
		uint64_t m_Key = 0;
		bool m_Valid = false;
		bool m_Escapable = false;
	};
	struct SLaunchMemoEntry
	{
		uint64_t m_Key = 0;
		bool m_Valid = false;
		float m_Result = 0.0f;
	};
	mutable const CCollision *m_pMemoCollision = nullptr;
	mutable SThawMemoEntry m_aThawMemo[512];
	mutable SLaunchMemoEntry m_aLaunchMemo[512];

	std::vector<SPlanStep> m_vWarmPlan;
	std::vector<SPlanStep> m_vCarriedPlan;
	std::vector<int> m_vCarriedGrid;
	int m_CarriedAtTick = -1;
	std::vector<uint8_t> m_vFreezeMemory; // per-tile count of where self froze on this map
	CNetObj_PlayerInput m_CommittedInput = {};
	int m_CommitLeft = 0;
	int m_LastEnemyCid = -1;
	bool m_LastFrozen = false;
	int m_LastDir = 0;
	int m_DirSinceTick = -1;
};

#endif
