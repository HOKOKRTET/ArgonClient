#ifndef GAME_CLIENT_COMPONENTS_ARGON_H
#define GAME_CLIENT_COMPONENTS_ARGON_H

#include <base/vmath.h>
#include <engine/client.h>
#include <engine/console.h>
#include <game/client/component.h>
#include <game/gamecore.h>
#include <generated/protocol.h>

#include <deque>
#include <vector>
#include "argon_ai.h"
#include "argon_ai_bridge.h"
#include "argon_tas.h"

class CArgon : public CComponent
{
public:
	CArgon();
	int Sizeof() const override { return sizeof(*this); }

	void OnConsoleInit() override;
	void OnInit() override;
	void OnReset() override;
	void OnRender() override;
	void OnMapLoad() override;
	void OnNewSnapshot() override;
	void OnServerSnapshot(int Conn, int Tick, const CSnapshot *pSnap);
	void OnServerEvent(int Conn, int Msg, const void *pRawMsg);
	void OnMessage(int Msg, void *pRawMsg) override;
	void OnStateChange(int NewState, int OldState) override;
	void OnShutdown() override;

	// Chat message handler for Auto Reply
	void OnChatMessage(int ClientId, int Team, const char *pLine, bool Highlighted);

	// Cosmetics & Visual Accessories rendering
	void RenderTeeGlow(vec2 BodyPos, int ClientId, float Alpha);
	void RenderTeeWings(vec2 BodyPos, vec2 Dir, int ClientId, float Alpha);
	void RenderTeeLaserWings(vec2 BodyPos, vec2 Dir, int ClientId, float Alpha, float Scale = 1.0f);
	void RenderTeeHalo(vec2 BodyPos, vec2 Dir, int ClientId, float Alpha, float Scale);
	void RenderTeeChinaHat(vec2 BodyPos, vec2 Dir, int ClientId, float Alpha, float Scale);
	void RenderTeeKatana(vec2 BodyPos, vec2 Dir, int ClientId, float Alpha, float Scale = 1.0f);
	void RenderTeeHorns(vec2 BodyPos, vec2 Dir, int ClientId, float Alpha, float Scale = 1.0f);
	void RenderTeeCrown(vec2 BodyPos, vec2 Dir, int ClientId, float Alpha, float Scale = 1.0f);
	void RenderTeeOrbiters(vec2 BodyPos, vec2 Dir, int ClientId, float Alpha, float Scale = 1.0f, bool InFront = false);
	void RenderTeeTail(vec2 BodyPos, vec2 Dir, int ClientId, float Alpha, float Scale = 1.0f);
	void RenderTeeBreasts(vec2 BodyPos, vec2 Dir, int ClientId, float Alpha, float Scale = 1.0f);

	// Minecraft & CS Cheat Visuals
	void RenderTargetCircle();
	void RenderOffscreenArrows();
	void RenderMovementTrail();

	// Extended Cyber Visuals & HUD
	void TriggerSoundEsp(vec2 Pos, int SoundId);
	void TriggerLaserShockwave(vec2 Pos);
	void TriggerAirJumpRings(vec2 Pos);
	void RenderSoundEsp();
	void RenderSpeedometer();
	void RenderAirJumpRings();
	void RenderLaserShockwaves();
	void RenderFreezeVignette();

	// General input automation features handler
	void HandleInputFeatures(CNetObj_PlayerInput *pInput, int DummyIndex);

	// Called from CControls::SnapInput for avoid-freeze protection
	void HandleAvoidFreeze(CNetObj_PlayerInput *pInput, int DummyIndex);

	// Called from CControls::SnapInput for the active controlled player
	void HandleAutoUnfreeze(CNetObj_PlayerInput *pInput, int DummyIndex);

	// Called from CGameClient::OnSnapInput for dummy player unfreeze assistance
	bool HandleDummyAutoUnfreeze(CNetObj_PlayerInput *pDummyInput, int DummyIndex);

	// Called from CGameClient::OnSnapInput for dummy evasion, anti-block, counter-pull, and edge balancing
	bool HandleDummyEvasion(CNetObj_PlayerInput *pDummyInput, int DummyIndex);

	// Called from CGameClient::OnSnapInput for dummy blocker / bodyguard
	bool HandleDummyBlocker(CNetObj_PlayerInput *pDummyInput, int DummyIndex);

	// Called from CControls::SnapInput for main player autonomous blocker bot
	bool HandleMainBlocker(CNetObj_PlayerInput *pInput, int DummyIndex);

	// Unified Blocker Bot implementation (used by both Dummy and Main)
	bool ExecuteBlockerBot(CNetObj_PlayerInput *pInput, int ClientId, int GuardClientId, bool IsDummy);

	// Manual Block PvP Assist (Copy Love Box helpers: Kill Hammer, Auto Throw, Anti-Hook, Edge Guard, No Accidental Unfreeze)
	void HandleBlockAssist(CNetObj_PlayerInput *pInput, int DummyIndex);
	void RenderBlockAssist();

	// Called from CGameClient::OnSnapInput for dummy parkour trail following to rejoin main
	bool HandleDummyParkourTrail(CNetObj_PlayerInput *pDummyInput, int DummyIndex);

	// Records continuous breadcrumb trail from main player for dummy to follow
	void UpdateMainTrail(const CNetObj_PlayerInput *pInput, int DummyIndex);

	// Sends kill packet for dummy on 10s freeze reset
	void SendDummyKill();

	// A* Pathfinding through obstacles and freeze locator
	bool FindPathAStar(vec2 StartPos, vec2 EndPos, std::vector<vec2> &vOutPath);
	vec2 FindClosestFreeze(vec2 AroundPos, float MaxDistTiles = 15.0f);

	// Avoid-freeze core application
	bool TryFreezeWallMovement(const CCharacterCore &StartCore, CNetObj_PlayerInput &Input, vec2 DangerHitPos, int LookaheadTicks) const;
	void ApplyAvoidFreeze(
		const CCharacterCore &Char,
		CNetObj_PlayerInput *pInput,
		bool CheckStartIgnore = true,
		int DummyIndex = 0,
		bool InBlockCombat = false,
		bool HasEnemyPuller = false,
		vec2 EnemyPullerPos = vec2(0.0f, 0.0f),
		bool *pOutUnavoidable = nullptr);
	void TrySelfAutoUnfreeze(const CCharacterCore &LocalChar, CNetObj_PlayerInput *pInput, int DummyIndex, bool HasLaser);

	// Auto Aled: hammer unfreeze / rescue partner when falling or at freeze line
	bool HandleDummyAutoAled(CNetObj_PlayerInput *pDummyInput, int DummyIndex);
	bool HandleMainAutoAled(CNetObj_PlayerInput *pInput, int DummyIndex);

	// Rocketgun save
	void HandleRocketSave(CNetObj_PlayerInput *pInput, int DummyIndex);
	bool HandleDummyRocketSave(CNetObj_PlayerInput *pDummyInput, int DummyIndex);

	// Aimbot
	void HandleAimbot(CNetObj_PlayerInput *pInput, int DummyIndex);

	bool CollisionIsValid() const;
	bool IsFreezeTile(int MapIndex) const;
	bool IsFreezeAt(vec2 Pos) const;
	bool CheckFreezePath(vec2 From, vec2 To) const;
	bool GetPlayerFreezeState(int ClientId, int *pRemainingTicks = nullptr, bool *pInsideFreezeTile = nullptr) const;
	int GetFriendBlockingPlayer(int TargetCid, int Slot, int ClientId, int GuardClientId) const;
	int SimulatePath(
		const CCharacterCore &StartCore,
		int FirstDir, int FirstJump, int FirstHook,
		int ContDir, int ContJump,
		int MaxTicks) const;
	int SimulatePathEx(
		const CCharacterCore &StartCore,
		int FirstDir, int FirstJump, int SecondJump, int FirstHook,
		int ContDir, int HoldFirstDirTicks,
		int MaxTicks,
		bool HasEnemyPuller = false,
		vec2 EnemyPullerPos = vec2(0.0f, 0.0f),
		vec2 *pOutHitPos = nullptr) const;

	// DDNet-AI inspired navigation hazard lookahead and ballistic intercept prediction
	bool HazardWithinPx(vec2 Pos, int Direction, float DistancePx) const;
	vec2 PredictIntercept(vec2 Origin, vec2 TargetPos, vec2 TargetVel, float ProjectileSpeed) const;

	// Console callbacks
	static void ConKeyRocketSave(IConsole::IResult *pResult, void *pUserData);
	static void ConRocketSave(IConsole::IResult *pResult, void *pUserData);
	static void ConToggleRocketSave(IConsole::IResult *pResult, void *pUserData);
	static void ConKeyDummyRocketSave(IConsole::IResult *pResult, void *pUserData);
	static void ConDummyRocketSave(IConsole::IResult *pResult, void *pUserData);
	static void ConToggleDummyRocketSave(IConsole::IResult *pResult, void *pUserData);

	static void ConKeyAvoidFreeze(IConsole::IResult *pResult, void *pUserData);
	static void ConAvoidFreeze(IConsole::IResult *pResult, void *pUserData);

	static void ConKeyAimbot(IConsole::IResult *pResult, void *pUserData);
	static void ConAimbot(IConsole::IResult *pResult, void *pUserData);

	static void ConKeyAutoUnfreeze(IConsole::IResult *pResult, void *pUserData);
	static void ConAutoUnfreeze(IConsole::IResult *pResult, void *pUserData);

	static void ConKeySelfUnfreeze(IConsole::IResult *pResult, void *pUserData);
	static void ConSelfUnfreeze(IConsole::IResult *pResult, void *pUserData);

	static void ConKeyDummyAssist(IConsole::IResult *pResult, void *pUserData);
	static void ConDummyAssist(IConsole::IResult *pResult, void *pUserData);
	static void ConToggleMainAssistDummy(IConsole::IResult *pResult, void *pUserData);

	static void ConKeyDummyAssistMove(IConsole::IResult *pResult, void *pUserData);
	static void ConDummyAssistMove(IConsole::IResult *pResult, void *pUserData);

	static void ConKeyDummyAssistHook(IConsole::IResult *pResult, void *pUserData);
	static void ConDummyAssistHook(IConsole::IResult *pResult, void *pUserData);

	static void ConKeyDummyEvasion(IConsole::IResult *pResult, void *pUserData);
	static void ConDummyEvasion(IConsole::IResult *pResult, void *pUserData);

	static void ConKeyDummyBlocker(IConsole::IResult *pResult, void *pUserData);
	static void ConDummyBlocker(IConsole::IResult *pResult, void *pUserData);
	static void ConKeyBlockBot(IConsole::IResult *pResult, void *pUserData);
	static void ConBlockBot(IConsole::IResult *pResult, void *pUserData);
	static void ConClearBlockLearning(IConsole::IResult *pResult, void *pUserData);
	static void ConBlockLearningInfo(IConsole::IResult *pResult, void *pUserData);
	static void ConAddLearnedBlock(IConsole::IResult *pResult, void *pUserData);
	static void ConClearDangerZones(IConsole::IResult *pResult, void *pUserData);
	static void ConDangerInfo(IConsole::IResult *pResult, void *pUserData);
	static void ConAddDangerZone(IConsole::IResult *pResult, void *pUserData);
	static void ConPruneGarbage(IConsole::IResult *pResult, void *pUserData);
	static void ConOpponentProfiles(IConsole::IResult *pResult, void *pUserData);
	static void ConClearOpponentProfiles(IConsole::IResult *pResult, void *pUserData);
	static void ConfigSaveCallback(class IConfigManager *pConfigManager, void *pUserData);

	static void ConKeyAutoAled(IConsole::IResult *pResult, void *pUserData);
	static void ConAutoAled(IConsole::IResult *pResult, void *pUserData);

	static void ConVisuals(IConsole::IResult *pResult, void *pUserData);
	static void ConBlockVisuals(IConsole::IResult *pResult, void *pUserData);
	static void ConToggleSilentAim(IConsole::IResult *pResult, void *pUserData);
	static void ConToggleHookAim(IConsole::IResult *pResult, void *pUserData);
	static void ConToggleTargetBoxes(IConsole::IResult *pResult, void *pUserData);
	static void ConToggleWallCheck(IConsole::IResult *pResult, void *pUserData);
	static void ConWar(IConsole::IResult *pResult, void *pUserData);
	static void ConUnwar(IConsole::IResult *pResult, void *pUserData);
	static void ConWarList(IConsole::IResult *pResult, void *pUserData);
	static void ConTeam(IConsole::IResult *pResult, void *pUserData);
	static void ConUnteam(IConsole::IResult *pResult, void *pUserData);
	static void ConOptimize(IConsole::IResult *pResult, void *pUserData);

	// Multi-Dummy profiles (1-4) & launcher
	void SwitchDummyPreset(int Slot);
	void CycleDummyPreset();
	void LaunchDummyInstance(int Slot);
	static void ConDummySlot(IConsole::IResult *pResult, void *pUserData);
	static void ConSwitchDummy(IConsole::IResult *pResult, void *pUserData);
	static void ConCycleDummy(IConsole::IResult *pResult, void *pUserData);
	static void ConDummyControl(IConsole::IResult *pResult, void *pUserData);
	static void ConLaunchDummy(IConsole::IResult *pResult, void *pUserData);

	bool OnChatCommand(const char *pLine);
	void AddWarPlayer(const char *pName);
	void RemoveWarPlayer(const char *pName);
	void ClearWarList();
	void PrintWarList();
	bool IsWarPlayer(int ClientId) const;

	void AddTeamPlayer(const char *pName);
	void RemoveTeamPlayer(const char *pName);
	void ClearTeamList();
	void PrintTeamList();
	bool IsTeamPlayer(int ClientId) const;
	bool IsThirdBotClient(int ClientId, const char *pNameOverride = nullptr) const;

	void Notify(const char *pMsg, ColorRGBA Color = ColorRGBA(0.3f, 0.9f, 1.0f, 1.0f), const char *pTitle = "Argon");

	struct SNotificationItem
	{
		char m_aTitle[64];
		char m_aText[128];
		float m_TimeRemaining;
		float m_TotalDuration;
		ColorRGBA m_Color;
		float m_SlideProgress;
	};
	std::vector<SNotificationItem> m_vNotifications;
	CArgonTas m_Tas;

	// Automation state variables
	int m_aFreezeKillTimer[NUM_DUMMIES] = {0, 0};
	int64_t m_LastAfkActionTime = 0;
	int m_PixelWalkTick = 0;
	int m_GhostMoveTick = 0;
	int m_aHookTicks[NUM_DUMMIES] = {0, 0};
	int64_t m_LastEmoteTime = 0;
	int m_DummyFlyTick = 0;
	int64_t m_LastKickVoteTime = 0;
	vec2 m_JetRidePos = vec2(0, 0);
	vec2 m_HookRidePos = vec2(0, 0);
	bool m_JetRideActive = false;
	bool m_HookRideActive = false;
	int64_t m_LastAutoReplyTime = 0;
	int64_t m_LastHookClosestTime = 0;
	bool m_PendingAutoVote = false;
	int64_t m_AutoVoteTriggerTime = 0;
	int m_AutoVoteVal = 0;
	CArgonDdnetAiPlanner m_aAiPlanner[NUM_DUMMIES];
	CArgonAiNodeBridge m_AiNodeBridge;
	struct SBridgeState
	{
		int m_Tick = -1;
		int m_OwnId = -1;
		int m_LastDecision = -1;
		int m_ExtraTicks = 0;
		std::vector<CNetMsg_Sv_KillMsg> m_vKills;
		std::vector<CNetMsg_Sv_PreInput> m_vPreInputs;
		struct SApplied
		{
			int m_Tick;
			CNetObj_PlayerInput m_Input;
		};
		std::deque<SApplied> m_Applied;
	};
	SBridgeState m_aBridge[NUM_DUMMIES];
	int m_aBridgeFireRevision[NUM_DUMMIES] = {};
	int m_aAiHammerHelperCd[NUM_DUMMIES] = {};
	bool m_aAiHammerHelperNeedRelease[NUM_DUMMIES] = {};
	int m_aAiClientId[NUM_DUMMIES] = {-1, -1};
	int m_aLastBridgeFire[NUM_DUMMIES] = {0, 0};
	CNetObj_PlayerInput m_aPrevAiInput[NUM_DUMMIES] = {};
	int m_aLastAiTick[NUM_DUMMIES] = {-1, -1};
	CNetObj_PlayerInput m_aLastAiOut[NUM_DUMMIES] = {};
	bool m_aLastAiActive[NUM_DUMMIES] = {false, false};
	int m_aAiFrozenTicks[NUM_DUMMIES] = {0, 0};
	int64_t m_aAiLastKillTime[NUM_DUMMIES] = {0, 0};
	bool m_aAiPendingSlashKill[NUM_DUMMIES] = {false, false};
	int64_t m_aAiKillSentTime[NUM_DUMMIES] = {0, 0};
	int m_aAiAtUsTick[NUM_DUMMIES][MAX_CLIENTS] = {};
	int m_aAiAtFriendTick[NUM_DUMMIES][MAX_CLIENTS] = {};
	int m_aAiFrozenSinceTick[NUM_DUMMIES][MAX_CLIENTS] = {};
	int m_aAiInputFirstSeenTick[NUM_DUMMIES][MAX_CLIENTS] = {};
	int m_aAiInputChangedTick[NUM_DUMMIES][MAX_CLIENTS] = {};
	float m_aAiLastSeenDist[NUM_DUMMIES][MAX_CLIENTS] = {};
	struct SAiInputSig
	{
		bool m_Valid = false;
		float m_PosX = 0.0f;
		float m_VelX = 0.0f;
		float m_VelY = 0.0f;
		int m_HookState = 0;
		int m_Angle = 0;
		int m_AttackTick = 0;
	};
	SAiInputSig m_aAiLastInputSig[NUM_DUMMIES][MAX_CLIENTS] = {};
	std::vector<CNetObj_PlayerInput> m_aAiSentHistory[NUM_DUMMIES];
	bool m_aWbLowerRole[NUM_DUMMIES] = {false, false};
	int m_aWbLowerHeldTick[NUM_DUMMIES] = {-10000, -10000};
	int m_aWbWantSince[NUM_DUMMIES] = {-1, -1};

	// Block PvP Assist state & visuals (50Hz tick-locked)
	struct SBlockAssistTickCache
	{
		int m_Tick = -1;
		bool m_SetDir = false;
		int m_Dir = 0;
		bool m_SetJump = false;
		int m_Jump = 0;
		bool m_SetHook = false;
		int m_Hook = 0;
		bool m_SetAim = false;
		int m_TargetX = 0;
		int m_TargetY = 0;
		bool m_SetWeapon = false;
		int m_WantedWeapon = 0;
		bool m_CancelFire = false;
	};
	SBlockAssistTickCache m_aBlockAssistCache[NUM_DUMMIES];
	int m_aBlockAssistCooldown[NUM_DUMMIES] = {0, 0};
	bool m_aBlockAssistNeedRelease[NUM_DUMMIES] = {false, false};
	int m_aBlockAssistRestoreWeapon[NUM_DUMMIES] = {-1, -1};
	int m_aBlockAssistRestoreTimer[NUM_DUMMIES] = {0, 0};
	bool m_aAutoThrowHoldRelease[NUM_DUMMIES] = {false, false};
	bool m_AssistHasLethal = false;
	bool m_AssistGuaranteed = false;
	vec2 m_AssistFreezePos = vec2(0.0f, 0.0f);
	std::vector<vec2> m_vAssistArc;
	int m_AssistDangerCid = -1;
	vec2 m_AssistDangerPos = vec2(0.0f, 0.0f);

private:
	int m_aFireCooldown[NUM_DUMMIES];
	bool m_aNeedReleaseFire[NUM_DUMMIES];
	int m_aSelfUnfreezeFiring[NUM_DUMMIES];
	bool m_aSelfUnfreezeFiredThisTick[NUM_DUMMIES] = {false, false};
	vec2 m_aSelfUnfreezeAim[NUM_DUMMIES];
	int m_DummyFireCooldown;
	bool m_DummyNeedReleaseFire;
	bool m_DummyAssistedMove;

	// Weapon restoration after unfreeze
	int m_aRestoreWeapon[NUM_DUMMIES];
	int m_aRestoreWeaponTimer[NUM_DUMMIES];
	int m_aRestoreTimeout[NUM_DUMMIES];
	bool m_aUnfreezingTeammate[NUM_DUMMIES];
	int m_aUnfreezeTargetCid[NUM_DUMMIES];
	bool m_aSelfUnfreezing[NUM_DUMMIES];
	int m_DummyRestoreWeapon;
	int m_DummyRestoreWeaponTimer;
	int m_DummyRestoreTimeout;

	// Key hold states
	bool m_aAvoidFreezeKeyHeld[NUM_DUMMIES];
	bool m_aRespawnTransit[NUM_DUMMIES] = {false, false};
	bool m_aAvoidWasAlive[NUM_DUMMIES] = {false, false};
	vec2 m_aAvoidLastPos[NUM_DUMMIES] = {vec2(0.0f, 0.0f), vec2(0.0f, 0.0f)};
	vec2 m_aAvoidSpawnPos[NUM_DUMMIES] = {vec2(0.0f, 0.0f), vec2(0.0f, 0.0f)};
	int m_aAvoidSpawnTick[NUM_DUMMIES] = {0, 0};
	bool m_aAimbotKeyHeld[NUM_DUMMIES];
	bool m_aAutoUnfreezeKeyHeld[NUM_DUMMIES];
	bool m_aSelfUnfreezeKeyHeld[NUM_DUMMIES];
	bool m_DummyAssistKeyHeld;
	bool m_DummyAssistMoveKeyHeld;
	bool m_DummyAssistHookKeyHeld;
	bool m_DummyEvasionKeyHeld;
	bool m_DummyBlockKeyHeld;
	bool m_MainBlockKeyHeld;

	// Blocker Bot common state
	int m_BlockTargetCid[NUM_DUMMIES];
	int m_BlockAggroTimer[NUM_DUMMIES];
	int m_BlockHookPulseTimer[NUM_DUMMIES];
	std::vector<vec2> m_vBlockPath[NUM_DUMMIES];
	vec2 m_BlockPathTarget[NUM_DUMMIES];
	int m_BlockPathUpdateTimer[NUM_DUMMIES];
	bool m_BlockCelebrating[NUM_DUMMIES];
	int m_BlockFriendAssistCooldown[NUM_DUMMIES];
	int m_BlockFriendAssistTicks[NUM_DUMMIES];
	int m_BlockHookHoldTimer[NUM_DUMMIES];
	int m_BlockLastHookTarget[NUM_DUMMIES];

	// Adaptive Block Learning System
	struct CBlockManeuver
	{
		vec2 m_PerchPos;           // Safe position where the blocker stood
		vec2 m_VictimPos;          // Position where victim was grabbed / hooked
		vec2 m_FreezePos;          // Landing position where victim fell into freeze
		vec2 m_AnchorPos;          // Wall/ceiling anchor hook used by blocker
		bool m_HadAnchor;          // Whether blocker hooked a wall/ceiling
		bool m_Jumped;             // Whether blocker jumped during the throw
		bool m_Hammered;           // Whether blocker used hammer

		// Detailed telemetry:
		vec2 m_ThrowAim;           // Attacker aim direction during release/throw
		vec2 m_ThrowVel;           // Release impulse velocity of victim into freeze
		vec2 m_RepositionOffset;   // Repositioning footwork (offset blocker moved during throw)
		int m_HookHoldTicks;       // How many ticks the hook was held before release
		float m_HookReleaseDist;   // Distance at hook release
		float m_HammerStrikeDist;  // Distance from victim when hammer struck
		int m_HammerDelayTicks;    // Ticks into hold before hammer struck
		vec2 m_VictimInitialVel;   // Velocity of victim when first grabbed
		vec2 m_AttackerVel;        // Velocity of blocker at throw release
		int m_AttemptCount;        // Total observed attempts from this zone
		int m_SuccessCount;        // Total successful throws into freeze
		int m_FailCount;           // Total failed executions/escapes from this zone
		int m_StrafingPattern;     // Footwork pattern (0=none, 1=AD-strafe, 2=retreat)
		char m_aMap[64];           // Map where maneuver was learned
		int64_t m_LastSeenTick;

		float SuccessRate() const
		{
			if(m_AttemptCount <= 0)
				return (m_SuccessCount > 0) ? 1.0f : 0.0f;
			return std::clamp((float)m_SuccessCount / (float)m_AttemptCount, 0.0f, 1.0f);
		}

		float QualityScore() const
		{
			float WinChance = SuccessRate();
			float FlingKinetics = std::clamp(length(m_ThrowVel) * 4.0f, 0.0f, 35.0f);
			float ConfidenceBonus = std::min((float)m_SuccessCount * 5.0f, 40.0f);
			float FailPenalty = (float)m_FailCount * 12.0f;
			return (WinChance * 100.0f) + FlingKinetics + ConfidenceBonus - FailPenalty;
		}
	};

	struct CDangerZone
	{
		vec2 m_VulnerablePos;     // Position where bot was caught / made a mistake
		vec2 m_ThreatPos;         // Position from where enemy attacked/hooked the bot
		vec2 m_FreezeLanding;     // Freeze tile where bot landed
		vec2 m_ThreatDir;         // Vector towards the threat
		int m_OccurrenceCount;    // How many times bot got frozen from this spot
		char m_aMap[64];          // Map name
		char m_aKillerName[64];   // Name of enemy who trapped the bot
		int64_t m_LastDeathTick;
	};

	struct COpponentProfile
	{
		char m_aName[64];
		float m_Aggression;       // 0.0 to 1.0 (approaching velocity / charge ratio)
		float m_JumpFrequency;    // ratio of airborne combat ticks
		float m_HammerPref;       // hammer vs hook preference ratio
		int m_TimesEncountered;
		int m_TimesFrozenUs;
		int m_TimesWeFrozeThem;
		int64_t m_LastSeenTick;
	};

	struct CPlayerBlockSample
	{
		vec2 m_Pos;
		vec2 m_Vel;
		vec2 m_Aim;
		int m_HookState;
		vec2 m_HookPos;
		int m_HookedPlayer;
		int m_HookHoldTicks;
		int m_Jumped;
		int m_Weapon;
		bool m_HammerFired;
		bool m_InFreeze;
		int64_t m_Tick;
	};

	struct CActiveGrapple
	{
		int m_AttackerCid;
		int m_VictimCid;
		vec2 m_AttackerStartPos;
		vec2 m_VictimStartPos;
		vec2 m_LastAttackerPos;
		vec2 m_LastVictimPos;
		vec2 m_LastAttackerAim;
		vec2 m_LastVictimVel;
		vec2 m_VictimInitialVel;
		vec2 m_AttackerInitialVel;
		int m_HoldTicks;
		int64_t m_ReleaseTick;
		bool m_Released;
		bool m_HadAnchor;
		vec2 m_AnchorPos;
		bool m_Jumped;
		bool m_Hammered;
		float m_HammerStrikeDist;
		int m_HammerDelayTicks;
		int m_HammerTick;
		const CBlockManeuver *m_pUsedManeuver; // Maneuver being executed if initiated by our bot
	};

	enum { MAX_LEARNED_MANEUVERS = 256, MAX_DANGER_ZONES = 128, MAX_OPPONENT_PROFILES = 128, SAMPLE_HISTORY_SIZE = 80 };
	std::vector<CBlockManeuver> m_vLearnedBlockManeuvers;
	std::vector<CDangerZone> m_vLearnedDangerZones;
	std::vector<COpponentProfile> m_vOpponentProfiles;
	std::vector<CActiveGrapple> m_vActiveGrapples;
	std::vector<CPlayerBlockSample> m_aPlayerHistory[MAX_CLIENTS];
	bool m_aPrevPlayerFrozen[MAX_CLIENTS];
	char m_aCurrentMap[64];

	void UpdateBlockLearning();
	const CBlockManeuver *FindBestLearnedManeuver(vec2 VictimPos, float MaxDist = 350.0f) const;
	void RecordLearnedManeuver(const CBlockManeuver &Maneuver, const char *pAttackerName);
	void RecordLearnedAttempt(vec2 AttackerPos, vec2 VictimPos);
	void RecordLearnedMistake(vec2 VulnerablePos, vec2 ThreatPos, vec2 FreezeLanding, const char *pKillerName, int VictimCid = -1, int AttackerCid = -1);
	bool IsPositionInDangerZone(vec2 Pos, float Radius = 65.0f, const vec2 *pThreatPos = nullptr) const;

	bool IsHighQualityManeuver(const CBlockManeuver &Maneuver) const;
	bool IsLegitimateDangerZone(vec2 VulnerablePos, vec2 ThreatPos, vec2 FreezeLanding, int VictimCid, int AttackerCid) const;
	void PruneGarbageManeuvers();
	COpponentProfile *GetOrCreateOpponentProfile(int ClientId);
	const COpponentProfile *FindOpponentProfile(const char *pName) const;
	void RecordManeuverOutcome(vec2 AttackerPos, vec2 VictimPos, bool Success, bool BotDied = false);

	// Breadcrumb trail & 10s freeze reset parkour state
	struct SBreadcrumb
	{
		vec2 m_Pos;
		vec2 m_Vel;
		int m_Jump;
		int m_Hook;
		vec2 m_HookTarget;
		int m_Weapon;
	};
	std::vector<SBreadcrumb> m_vMainTrail;
	int m_MainOutOfFreezeTicks;
	int m_DummyFrozenTicks;
	bool m_DummyParkouring;
	int m_DummyParkourIndex;
	int m_DummyParkourStuckTimer;

	// Aimbot target tracking
	bool m_aAimbotLocked[NUM_DUMMIES];
	int m_aAimbotTargetCid[NUM_DUMMIES];
	vec2 m_aAimbotTargetPos[NUM_DUMMIES];

	struct STargetBoxInfo
	{
		vec2 m_Pos;
		bool m_IsLocked;
		bool m_HasLineOfSight;
		bool m_CanHook;
		float m_Distance;
		int m_Cid;
	};
	std::vector<STargetBoxInfo> m_vTargetBoxes;



	// Auto Aled states
	bool m_aAutoAledKeyHeld[NUM_DUMMIES];
	int m_aAutoAledCooldown[NUM_DUMMIES];
	bool m_aAutoAledNeedRelease[NUM_DUMMIES];
	bool m_DummyAutoAledNeedRelease;
	int m_DummyAutoAledCooldown;

	// Rocket save states
	bool m_aRocketSaveKeyHeld[NUM_DUMMIES];
	bool m_aRocketSaveOneShot[NUM_DUMMIES];
	int m_aRocketSaveCooldown[NUM_DUMMIES];
	bool m_aRocketSaveNeedRelease[NUM_DUMMIES];
	bool m_DummyRocketSaveKeyHeld;
	bool m_DummyRocketSaveOneShot;
	int m_DummyRocketSaveCooldown;
	bool m_DummyRocketSaveNeedRelease;

	struct SVisualIndicator
	{
		bool m_Active = false;
		int m_Timeout = 0;
		vec2 m_RayStart = vec2(0, 0);
		vec2 m_WallHit = vec2(0, 0);
		vec2 m_BounceEnd = vec2(0, 0);
		vec2 m_TargetPos = vec2(0, 0);
		vec2 m_FreezePos = vec2(0, 0);
		std::vector<vec2> m_vTrajectory;
	} m_Visual;

	struct STrailPoint
	{
		vec2 m_Pos;
		float m_Time;
	};
	std::vector<STrailPoint> m_vMovementTrail;

	struct SSoundPulse
	{
		vec2 m_Pos;
		float m_Time;
		int m_SoundId;
	};
	std::vector<SSoundPulse> m_vSoundPulses;

	struct SAirJumpShockwave
	{
		vec2 m_Pos;
		float m_Time;
	};
	std::vector<SAirJumpShockwave> m_vAirJumpRings;

	struct SLaserShockwave
	{
		vec2 m_Pos;
		float m_Time;
	};
	std::vector<SLaserShockwave> m_vLaserShockwaves;

	int m_aPrevJumped[MAX_CLIENTS];
	float m_PrevSpeed = 0.0f;
	float m_SmoothSpeed = 0.0f;
	float m_SmoothAccel = 0.0f;
	float m_MaxRecordedSpeed = 0.0f;
	float m_FreezeVignetteAlpha = 0.0f;
	IGraphics::CTextureHandle m_FrostVignetteTexture;
	IGraphics::CTextureHandle m_CyberHudTexture;


	enum
	{
		MAX_LASER_SEGS = 8,
		FAN_RES = 360,
		LU_COARSE = 256,
		LU_HOLD_TICKS = 5,
		LU_JITTER = 1,
		LU_FREEZE_NONE = 0,
		LU_FREEZE_NORMAL,
		LU_FREEZE_DEEP,
	};

	struct SRay
	{
		int m_NumSegs = 0;
		vec2 m_aFrom[MAX_LASER_SEGS];
		vec2 m_aTo[MAX_LASER_SEGS];
	};

	struct SShot
	{
		bool m_Ok = false;
		vec2 m_Dir = vec2(0.0f, 0.0f);
		int m_Bounces = 0;
		int m_At = 0;
		float m_Margin = 0.0f;
	};

	SRay m_aFan[FAN_RES];
	bool m_FanValid = false;
	vec2 m_FanOrigin = vec2(0.0f, 0.0f);
	int m_FanKey = -1;

	int FreezeKindAt(vec2 Pos, int Team) const;
	int SweepFreezeKind(vec2 Prev, vec2 Cur, int Team) const;
	int TraceLaserSegments(vec2 Start, vec2 Dir, const CTuningParams &Tune, int MaxSegs, vec2 *pFrom, vec2 *pTo) const;
	bool LaserBlockedByTees(vec2 A, vec2 B, float MaxLen, int DummyId, int MainId) const;

	bool FindRicochetAngle(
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
};

#endif
