#ifndef GAME_CLIENT_COMPONENTS_ARGON_AVOID_FREEZE_H
#define GAME_CLIENT_COMPONENTS_ARGON_AVOID_FREEZE_H

#include <base/vmath.h>
#include <game/collision.h>
#include <game/gamecore.h>
#include <game/teamscore.h>
#include <generated/protocol.h>

#include <vector>

struct SAvoidFreezeConfig
{
	int m_LookaheadTicks = 18;
	bool m_AllowJump = true;
	bool m_AllowHook = true;
	bool m_CheckStartIgnore = true;
	bool m_StartIgnore = true;
	int m_StartDist = 6;
	bool m_InBlockCombat = false;
	bool m_HasEnemyPuller = false;
	vec2 m_EnemyPullerPos = vec2(0.0f, 0.0f);
	bool m_NoWeakHookAndBounce = false;
	bool m_StrictHorizon = false;
	bool m_AllowWallRescueInCombat = false;
	int m_PredTick = 0;
	int m_LocalCid = 0;
};

namespace ArgonAvoidFreeze
{
	bool IsHazardTile(const CCollision *pCollision, const std::vector<SSwitchers> &vSwitchers, int Team, int MapIndex);
	bool IsHazardPos(const CCollision *pCollision, const std::vector<SSwitchers> &vSwitchers, int Team, vec2 Pos);
	bool IsHazardStep(const CCollision *pCollision, const std::vector<SSwitchers> &vSwitchers, int Team, vec2 PrevPos, vec2 Pos);

	int SimulatePathEx(
		CCollision *pCollision,
		const CTeamsCore *pTeams,
		const std::vector<SSwitchers> &vSwitchers,
		const CCharacterCore &StartCore,
		int FirstDir,
		int FirstJump,
		int SecondJump,
		int FirstHook,
		int ContDir,
		int HoldFirstDirTicks,
		int MaxTicks,
		bool HasEnemyPuller = false,
		vec2 EnemyPullerPos = vec2(0.0f, 0.0f),
		bool NoWeakHookAndBounce = false,
		vec2 *pOutHitPos = nullptr,
		int DelayedAirJumpTick = 0,
		int ReleaseHookAtTick = 0,
		bool *pOutSettledSafe = nullptr);

	bool TryFreezeWallMovement(
		CCollision *pCollision,
		const CTeamsCore *pTeams,
		const std::vector<SSwitchers> &vSwitchers,
		const CCharacterCore &StartCore,
		CNetObj_PlayerInput &Input,
		vec2 DangerHitPos,
		int LookaheadTicks,
		bool NoWeakHookAndBounce = false);

	bool FindWallRescueHook(
		CCollision *pCollision,
		const CTeamsCore *pTeams,
		const std::vector<SSwitchers> &vSwitchers,
		const CCharacterCore &SelfCore,
		vec2 FreezePos,
		bool NoWeakHookAndBounce,
		int *pOutTargetX,
		int *pOutTargetY,
		int *pOutDir,
		int *pOutJump = nullptr);

	void ApplyAvoidFreeze(
		CCollision *pCollision,
		const CTeamsCore *pTeams,
		const std::vector<SSwitchers> &vSwitchers,
		const CCharacterCore &LocalChar,
		CNetObj_PlayerInput *pInput,
		const SAvoidFreezeConfig &Cfg,
		bool SelfUnfreezeActive = false,
		bool *pOutUnavoidable = nullptr);

	// Pure laser ricochet helpers (shared for SelfAutoUnfreeze + tests)
	enum
	{
		LASER_MAX_SEGS = 8,
		LASER_FAN_RES = 360,
		LASER_COARSE = 256,
		LASER_HOLD_TICKS = 14,
		LASER_JITTER = 1,
		LASER_FREEZE_NONE = 0,
		LASER_FREEZE_NORMAL,
		LASER_FREEZE_DEEP,
	};

	int FreezeKindAt(const CCollision *pCol, const std::vector<SSwitchers> &vSwitchers, vec2 Pos, int Team);
	int SweepFreezeKind(const CCollision *pCol, const std::vector<SSwitchers> &vSwitchers, vec2 Prev, vec2 Cur, int Team);
	int TraceLaserSegments(CCollision *pCol, vec2 Start, vec2 Dir, const CTuningParams &Tune, int MaxSegs, vec2 *pFrom, vec2 *pTo);
	bool FindRicochetAngle(
		CCollision *pCol,
		vec2 StartPos,
		const std::vector<vec2> &vTrajectory,
		const std::vector<int> &vFreeze,
		int FreezeIdx,
		int BounceTick,
		float LaserReach,
		float LaserBounceCost,
		int MaxBounces,
		vec2 *pOutDir,
		vec2 *pOutWallHit,
		vec2 *pOutBounceEnd,
		vec2 *pOutTargetPos);

	enum ECoopAledAction
	{
		COOP_ALED_NONE = 0,
		COOP_ALED_HAMMER_NOW,
		COOP_ALED_REPOSITION_FOR_HAMMER,
		COOP_ALED_HOOK_RESCUE,
	};

	struct SCoopAledPlan
	{
		ECoopAledAction m_Action = COOP_ALED_NONE;
		int m_Direction = 0;
		int m_Jump = 0;
		int m_Hook = 0;
		int m_TargetX = 0;
		int m_TargetY = -200;
		bool m_FireHammer = false;
	};

	bool PlanCoopAledRescue(
		CCollision *pCollision,
		const CTeamsCore *pTeams,
		const std::vector<SSwitchers> &vSwitchers,
		const CCharacterCore &SelfCore,
		const CCharacterCore &PartnerCore,
		bool PartnerCurrentlyFrozen,
		bool ForceTrigger,
		bool AllowHookRescue,
		int SelfHammerCooldown,
		bool NoWeakHookAndBounce,
		SCoopAledPlan *pOutPlan);

	bool PlanInstantKillHammer(
		CCollision *pCollision,
		const CTeamsCore *pTeams,
		const std::vector<SSwitchers> &vSwitchers,
		const CCharacterCore &SelfCore,
		const CCharacterCore &EnemyCore,
		bool EnemyCurrentlyFrozen,
		bool NoWeakHookAndBounce,
		int *pOutTargetX,
		int *pOutTargetY);

	bool ShouldReleaseHookOnFrozenEnemy(
		CCollision *pCollision,
		const CTeamsCore *pTeams,
		const std::vector<SSwitchers> &vSwitchers,
		const CCharacterCore &SelfCore,
		const CCharacterCore &EnemyCore,
		bool EnemyCurrentlyFrozen,
		int SelfDir,
		bool NoWeakHookAndBounce);

	bool ShouldSuppressUnfreezeHammer(
		CCollision *pCollision,
		const CTeamsCore *pTeams,
		const std::vector<SSwitchers> &vSwitchers,
		const CCharacterCore &SelfCore,
		const CCharacterCore &EnemyCore,
		bool EnemyCurrentlyFrozen,
		int AimTargetX,
		int AimTargetY,
		bool NoWeakHookAndBounce);
}

#endif
