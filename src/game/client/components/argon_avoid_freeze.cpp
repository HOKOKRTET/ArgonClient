#include "argon_avoid_freeze.h"

#include <game/mapitems.h>

#include <algorithm>
#include <cmath>

namespace
{
	constexpr float DEATH_CORNER_RADIUS = CCharacterCore::PhysicalSize() / 3.0f;
	constexpr int POWERUP_FREEZE_TILE = ENTITY_OFFSET + ENTITY_HEALTH_1; // 198
	// Exact CPickup::Tick + CGameWorld::FindEntities radius (14 + 6 + 28 = 48.0f)
	constexpr float POWERUP_FREEZE_EXACT_RADIUS = 48.0f;
	// Small 0.25px safety margin for AvoidFreeze avoidance
	constexpr float POWERUP_FREEZE_RADIUS = 48.25f;

	bool IsDangerousTileCode(int Tile)
	{
		return Tile == TILE_FREEZE || Tile == TILE_DFREEZE || Tile == TILE_LFREEZE || Tile == TILE_DEATH;
	}

	bool HasPowerupFreezeAtTile(const CCollision *pCollision, const std::vector<SSwitchers> &vSwitchers, int Team, int tx, int ty)
	{
		const int W = pCollision->GetWidth();
		const int H = pCollision->GetHeight();
		if(tx < 0 || ty < 0 || tx >= W || ty >= H)
			return false;
		const int Idx = ty * W + tx;
		if(pCollision->GetTileIndex(Idx) == POWERUP_FREEZE_TILE ||
			pCollision->GetFrontTileIndex(Idx) == POWERUP_FREEZE_TILE)
		{
			return true;
		}
		if(pCollision->SwitchLayer() && pCollision->GetSwitchType(Idx) == POWERUP_FREEZE_TILE)
		{
			const int Number = pCollision->GetSwitchNumber(Idx);
			const int ClampedTeam = std::clamp(Team, 0, (int)NUM_DDRACE_TEAMS - 1);
			if(Number <= 0 || Number >= (int)vSwitchers.size() || vSwitchers[Number].m_aStatus[ClampedTeam])
				return true;
		}
		return false;
	}

	void ApplyExternalEnemyPuller(CCharacterCore &Core, vec2 EnemyPullerPos)
	{
		const float Dist = distance(EnemyPullerPos, Core.m_Pos);
		if(Dist <= 46.0f || Dist <= 0.0001f)
			return;
		vec2 PullVel = normalize(EnemyPullerPos - Core.m_Pos) * Core.m_Tuning.m_HookDragAccel;
		if(PullVel.y > 0.0f)
			PullVel.y *= 0.3f;
		const vec2 NewVel = Core.m_Vel + PullVel;
		const float NewVelLen = length(NewVel);
		if(NewVelLen < Core.m_Tuning.m_HookDragSpeed || NewVelLen < length(Core.m_Vel))
			Core.m_Vel = NewVel;
	}

	void SetupSimCore(
		CCharacterCore &Core,
		CWorldCore &World,
		CCollision *pCollision,
		CTeamsCore *pTeams,
		const std::vector<SSwitchers> &vSwitchers,
		int LocalId)
	{
		if(!vSwitchers.empty())
			World.m_vSwitchers = vSwitchers;
		Core.SetAntiPingInterfereCallback([](int, bool) {});
		Core.m_Id = LocalId;
		Core.SetCoreWorld(&World, pCollision, pTeams);
		World.m_apCharacters[LocalId] = &Core;
	}
}

namespace ArgonAvoidFreeze
{
	bool IsHazardTile(const CCollision *pCollision, const std::vector<SSwitchers> &vSwitchers, int Team, int MapIndex)
	{
		if(!pCollision || MapIndex < 0 || MapIndex >= pCollision->GetWidth() * pCollision->GetHeight())
			return false;

		if(IsDangerousTileCode(pCollision->GetTileIndex(MapIndex)) ||
			IsDangerousTileCode(pCollision->GetFrontTileIndex(MapIndex)) ||
			pCollision->GetTileIndex(MapIndex) == POWERUP_FREEZE_TILE ||
			pCollision->GetFrontTileIndex(MapIndex) == POWERUP_FREEZE_TILE)
		{
			return true;
		}

		if(pCollision->SwitchLayer())
		{
			const int SwitchType = pCollision->GetSwitchType(MapIndex);
			if(IsDangerousTileCode(SwitchType) || SwitchType == POWERUP_FREEZE_TILE)
			{
				const int Number = pCollision->GetSwitchNumber(MapIndex);
				const int ClampedTeam = std::clamp(Team, 0, (int)NUM_DDRACE_TEAMS - 1);
				if(Number <= 0 || Number >= (int)vSwitchers.size() || vSwitchers[Number].m_aStatus[ClampedTeam])
					return true;
			}
		}

		return false;
	}

	bool IsHazardPos(const CCollision *pCollision, const std::vector<SSwitchers> &vSwitchers, int Team, vec2 Pos)
	{
		if(!pCollision || pCollision->GetWidth() <= 0 || pCollision->GetHeight() <= 0)
			return false;

		const int PureIdx = pCollision->GetPureMapIndex(Pos);
		const int W = pCollision->GetWidth();
		const int H = pCollision->GetHeight();
		if(PureIdx >= 0 && PureIdx < W * H)
		{
			if(IsDangerousTileCode(pCollision->GetTileIndex(PureIdx)) ||
				IsDangerousTileCode(pCollision->GetFrontTileIndex(PureIdx)))
			{
				return true;
			}
			if(pCollision->SwitchLayer())
			{
				const int SwitchType = pCollision->GetSwitchType(PureIdx);
				if(IsDangerousTileCode(SwitchType))
				{
					const int Number = pCollision->GetSwitchNumber(PureIdx);
					const int ClampedTeam = std::clamp(Team, 0, (int)NUM_DDRACE_TEAMS - 1);
					if(Number <= 0 || Number >= (int)vSwitchers.size() || vSwitchers[Number].m_aStatus[ClampedTeam])
						return true;
				}
			}
		}

		// Check 5x5 neighborhood for ENTITY_HEALTH_1 (POWERUP_FREEZE pickup, radius 48px around tile center)
		const int BaseTx = std::clamp(round_to_int(Pos.x) / 32, 0, W - 1);
		const int BaseTy = std::clamp(round_to_int(Pos.y) / 32, 0, H - 1);
		for(int dy = -2; dy <= 2; ++dy)
		{
			for(int dx = -2; dx <= 2; ++dx)
			{
				const int tx = BaseTx + dx;
				const int ty = BaseTy + dy;
				if(HasPowerupFreezeAtTile(pCollision, vSwitchers, Team, tx, ty))
				{
					const vec2 PickupCenter(tx * 32.0f + 16.0f, ty * 32.0f + 16.0f);
					if(distance(Pos, PickupCenter) < POWERUP_FREEZE_RADIUS)
						return true;
				}
			}
		}

		for(float X : {-DEATH_CORNER_RADIUS, DEATH_CORNER_RADIUS})
		{
			for(float Y : {-DEATH_CORNER_RADIUS, DEATH_CORNER_RADIUS})
			{
				if(pCollision->GetCollisionAt(Pos.x + X, Pos.y + Y) == TILE_DEATH ||
					pCollision->GetFrontCollisionAt(Pos.x + X, Pos.y + Y) == TILE_DEATH)
				{
					return true;
				}
			}
		}
		return false;
	}

	bool IsHazardStep(const CCollision *pCollision, const std::vector<SSwitchers> &vSwitchers, int Team, vec2 PrevPos, vec2 Pos)
	{
		if(!pCollision || pCollision->GetWidth() <= 0 || pCollision->GetHeight() <= 0)
			return false;

		if(IsHazardPos(pCollision, vSwitchers, Team, Pos))
			return true;

		if(pCollision->GetPureMapIndex(PrevPos) != pCollision->GetPureMapIndex(Pos) || distance(PrevPos, Pos) > 1.0f)
		{
			const int W = pCollision->GetWidth();
			for(int Crossed : pCollision->GetMapIndices(PrevPos, Pos))
			{
				if(IsDangerousTileCode(pCollision->GetTileIndex(Crossed)) ||
					IsDangerousTileCode(pCollision->GetFrontTileIndex(Crossed)))
					return true;
				if(pCollision->SwitchLayer() && IsDangerousTileCode(pCollision->GetSwitchType(Crossed)))
				{
					const int Number = pCollision->GetSwitchNumber(Crossed);
					const int ClampedTeam = std::clamp(Team, 0, (int)NUM_DDRACE_TEAMS - 1);
					if(Number <= 0 || Number >= (int)vSwitchers.size() || vSwitchers[Number].m_aStatus[ClampedTeam])
						return true;
				}
				const int tx = Crossed % W;
				const int ty = Crossed / W;
				if(HasPowerupFreezeAtTile(pCollision, vSwitchers, Team, tx, ty))
				{
					const vec2 PickupCenter(tx * 32.0f + 16.0f, ty * 32.0f + 16.0f);
					vec2 Closest;
					if(closest_point_on_line(PrevPos, Pos, PickupCenter, Closest) && distance(Closest, PickupCenter) < POWERUP_FREEZE_RADIUS)
						return true;
				}
			}
		}
		return false;
	}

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
		bool HasEnemyPuller,
		vec2 EnemyPullerPos,
		bool NoWeakHookAndBounce,
		vec2 *pOutHitPos,
		int DelayedAirJumpTick,
		int ReleaseHookAtTick,
		bool *pOutSettledSafe)
	{
		if(pOutSettledSafe)
			*pOutSettledSafe = false;
		if(!pCollision || pCollision->GetWidth() <= 0 || pCollision->GetHeight() <= 0 || MaxTicks <= 0)
			return -1;

		CTeamsCore LocalTeams;
		if(pTeams)
			LocalTeams = *pTeams;
		else
			LocalTeams.Reset();

		const int LocalSimId = (StartCore.m_Id >= 0 && StartCore.m_Id < MAX_CLIENTS) ? StartCore.m_Id : 0;
		const int Team = LocalTeams.Team(LocalSimId);

		CWorldCore World;
		CCharacterCore Core = StartCore;
		Core.SetCoreWorld(nullptr, pCollision, &LocalTeams);

		// Keep player-hook state valid if FirstHook != 0 and we have a hooked player ID
		CCharacterCore HookTargetDummy;
		bool UseHookTargetDummy = false;
		const int HookedPid = StartCore.HookedPlayer();
		if(FirstHook != 0 && StartCore.m_HookState == HOOK_GRABBED && HookedPid >= 0 && HookedPid < MAX_CLIENTS && HookedPid != LocalSimId)
		{
			HookTargetDummy.Init(&World, pCollision, &LocalTeams);
			HookTargetDummy.SetAntiPingInterfereCallback([](int, bool) {});
			HookTargetDummy.m_Id = HookedPid;
			HookTargetDummy.m_Pos = StartCore.m_HookPos;
			HookTargetDummy.m_Vel = vec2(0.0f, 0.0f);
			HookTargetDummy.m_Tuning = StartCore.m_Tuning;
			World.m_apCharacters[HookedPid] = &HookTargetDummy;
			UseHookTargetDummy = true;
		}
		else if(FirstHook == 0 && Core.HookedPlayer() >= 0)
		{
			Core.SetHookedPlayer(-1);
		}

		SetupSimCore(Core, World, pCollision, &LocalTeams, vSwitchers, LocalSimId);
		if(Core.m_Input.m_TargetX == 0 && Core.m_Input.m_TargetY == 0)
			Core.m_Input.m_TargetY = -100;

		for(int t = 1; t <= MaxTicks; ++t)
		{
			const vec2 PrevPos = Core.m_Pos;
			const int CurDir = (t <= HoldFirstDirTicks) ? FirstDir : ContDir;
			int CurJump = 0;
			if(t == 1)
				CurJump = FirstJump;
			else if(t == 2 && SecondJump != 0)
				CurJump = SecondJump;
			else if(DelayedAirJumpTick >= 2 && t == DelayedAirJumpTick)
				CurJump = 1;
			else if(DelayedAirJumpTick >= 2 && t == DelayedAirJumpTick - 1)
				CurJump = 0;

			int CurHook = FirstHook;
			if(ReleaseHookAtTick > 0 && t >= ReleaseHookAtTick)
				CurHook = 0;

			Core.m_Input.m_Direction = CurDir;
			Core.m_Input.m_Jump = CurJump;
			Core.m_Input.m_Hook = CurHook;

			if(UseHookTargetDummy && CurHook == 0)
			{
				World.m_apCharacters[HookedPid] = nullptr;
				UseHookTargetDummy = false;
			}

			Core.Tick(true, !NoWeakHookAndBounce);
			if(NoWeakHookAndBounce)
				Core.TickDeferred();

			if(HasEnemyPuller && t <= 14)
				ApplyExternalEnemyPuller(Core, EnemyPullerPos);

			Core.Move();
			Core.Quantize();
			if(Core.m_EndlessHook)
				Core.m_HookTick = 0;

			// Handle DDNet jump state bits matching server DDRacePostCoreTick
			if(Core.m_Jumps == -1 || Core.m_Jumps == 0)
				Core.m_Jumped |= 2;
			else if(Core.m_Jumps == 1 && Core.m_Jumped > 0)
				Core.m_Jumped |= 2;

			if(IsHazardStep(pCollision, vSwitchers, Team, PrevPos, Core.m_Pos))
			{
				if(pOutHitPos)
					*pOutHitPos = Core.m_Pos;
				return t;
			}

			// Early settle check if requested: grounded and horizontal speed negligible with Dir == 0
			if(pOutSettledSafe && t >= 4 && CurDir == 0 && CurJump == 0 && CurHook == 0 &&
				pCollision->IsOnGround(Core.m_Pos, CCharacterCore::PhysicalSize()) &&
				std::fabs(Core.m_Vel.x) < 0.25f && std::fabs(Core.m_Vel.y) < 0.25f)
			{
				*pOutSettledSafe = true;
				return -1;
			}
		}

		if(pOutSettledSafe)
		{
			if(pCollision->IsOnGround(Core.m_Pos, CCharacterCore::PhysicalSize()) &&
				std::fabs(Core.m_Vel.x) < 1.0f && std::fabs(Core.m_Vel.y) < 1.0f)
			{
				*pOutSettledSafe = true;
			}
		}

		return -1;
	}

	bool TryFreezeWallMovement(
		CCollision *pCollision,
		const CTeamsCore *pTeams,
		const std::vector<SSwitchers> &vSwitchers,
		const CCharacterCore &StartCore,
		CNetObj_PlayerInput &Input,
		vec2 DangerHitPos,
		int LookaheadTicks,
		bool NoWeakHookAndBounce)
	{
		if(!pCollision || pCollision->GetWidth() <= 0 || pCollision->GetHeight() <= 0)
			return false;

		const int Width = pCollision->GetWidth();
		const int Height = pCollision->GetHeight();
		const int MapSize = Width * Height;
		const int StartIndex = pCollision->GetPureMapIndex(StartCore.m_Pos);
		const int HitIndex = pCollision->GetPureMapIndex(DangerHitPos);
		const int WallOffset = HitIndex % Width - StartIndex % Width;
		const bool AirApproach = Input.m_Jump || !pCollision->IsOnGround(StartCore.m_Pos, CCharacterCore::PhysicalSize());
		const int MaxWallOffset = AirApproach ? 4 : 1;
		if(WallOffset == 0 || std::abs(WallOffset) > MaxWallOffset)
			return false;
		const int WallDir = WallOffset > 0 ? 1 : -1;
		if(std::abs(WallOffset) > 1 && Input.m_Direction != WallDir)
			return false;

		CTeamsCore LocalTeams;
		if(pTeams)
			LocalTeams = *pTeams;
		else
			LocalTeams.Reset();
		const int LocalSimId = (StartCore.m_Id >= 0 && StartCore.m_Id < MAX_CLIENTS) ? StartCore.m_Id : 0;
		const int Team = LocalTeams.Team(LocalSimId);

		const auto IsWallFreeze = [&](int Index) {
			if(Index < 0 || Index >= MapSize)
				return false;
			return IsHazardTile(pCollision, vSwitchers, Team, Index);
		};

		const int WallIndex = AirApproach ? HitIndex : StartIndex + WallDir;
		if(!IsWallFreeze(WallIndex) || (!IsWallFreeze(WallIndex - Width) && !IsWallFreeze(WallIndex + Width)) ||
			IsHazardTile(pCollision, vSwitchers, Team, WallIndex - WallDir))
		{
			return false;
		}

		const auto CanContinue = [&](int FirstDir, bool BrakeAfterFirstTick) {
			CWorldCore World;
			CCharacterCore Core = StartCore;
			Core.SetCoreWorld(nullptr, pCollision, &LocalTeams);
			SetupSimCore(Core, World, pCollision, &LocalTeams, vSwitchers, LocalSimId);
			Core.m_Input = Input;
			if(Core.m_Input.m_TargetX == 0 && Core.m_Input.m_TargetY == 0)
				Core.m_Input.m_TargetY = -100;

			for(int Tick = 0; Tick < LookaheadTicks; ++Tick)
			{
				const vec2 PrevPos = Core.m_Pos;
				const bool Braking = BrakeAfterFirstTick && Tick > 0 && (AirApproach || Tick == 1) &&
					Core.m_Vel.x * WallDir > 0.0f;
				Core.m_Input.m_Direction = Tick == 0 ? FirstDir : (Braking ? -WallDir : 0);
				Core.Tick(true, !NoWeakHookAndBounce);
				if(NoWeakHookAndBounce)
					Core.TickDeferred();
				Core.Move();
				Core.Quantize();
				if(Braking && (Core.m_Pos.x - PrevPos.x) * WallDir < 0.0f)
					return false;
				if(IsHazardStep(pCollision, vSwitchers, Team, PrevPos, Core.m_Pos))
					return false;
			}
			return true;
		};

		if(CanContinue(Input.m_Direction, false) || CanContinue(Input.m_Direction, true))
			return true;

		if(Input.m_Direction == WallDir && (CanContinue(0, false) || CanContinue(0, true)))
		{
			Input.m_Direction = 0;
			return true;
		}

		if(StartCore.m_Vel.x * WallDir > 0.0f && (CanContinue(-WallDir, false) || (AirApproach && CanContinue(-WallDir, true))))
		{
			Input.m_Direction = -WallDir;
			return true;
		}
		return false;
	}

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
		int *pOutJump)
	{
		if(!pCollision || pCollision->GetWidth() <= 0 || pCollision->GetHeight() <= 0)
			return false;

		CTeamsCore LocalTeams;
		if(pTeams)
			LocalTeams = *pTeams;
		else
			LocalTeams.Reset();
		const int LocalSimId = (SelfCore.m_Id >= 0 && SelfCore.m_Id < MAX_CLIENTS) ? SelfCore.m_Id : 0;
		const int Team = LocalTeams.Team(LocalSimId);

		const int AwayDir = (SelfCore.m_Pos.x >= FreezePos.x) ? 1 : -1;
		const float HookLen = std::max(100.0f, SelfCore.m_Tuning.m_HookLength - 8.0f);

		// Build 32 candidate angles: upward fan first, then side-walls & diagonal walls
		// Prioritize away-from-freeze horizontal bias
		static const float aOffsets[32] = {
			0.0f, 0.25f, -0.25f, 0.5f, -0.5f, 0.75f, -0.75f, 1.0f, -1.0f,
			1.25f, -1.25f, 1.45f, -1.45f, 1.65f, -1.65f, 1.85f, -1.85f,
			2.1f, -2.1f, 2.35f, -2.35f, 2.6f, -2.6f, 2.85f, -2.85f,
			3.05f, -3.05f, 0.12f, -0.12f, 0.38f, -0.38f, 3.14159f
		};

		const int aDirOrder[3] = {AwayDir, 0, -AwayDir};
		const int aReleaseTicks[4] = {0, 12, 18, 26}; // 0 = keep holding; 12/18/26 = swing & release

		int BestScore = -1;
		int BestTx = 0, BestTy = -280, BestDir = AwayDir, BestJump = 0;

		const bool CanJumpNow = ((SelfCore.m_Jumped & 1) == 0) &&
			((SelfCore.m_Jumped & 2) == 0 || pCollision->IsOnGround(SelfCore.m_Pos, CCharacterCore::PhysicalSize()));

		for(float Off : aOffsets)
		{
			// Base angle -PI/2 (straight up), rotated toward AwayDir
			const float Ang = -pi * 0.5f + Off * (float)AwayDir;
			const vec2 Dir(std::cos(Ang), std::sin(Ang));
			vec2 HitPos;
			const int Flag = pCollision->IntersectLineTeleHook(SelfCore.m_Pos, SelfCore.m_Pos + Dir * HookLen, &HitPos, nullptr);
			if(Flag == 0 || Flag == TILE_NOHOOK || Flag == TILE_TELEINHOOK)
				continue;

			// Reject hook anchors embedded inside freeze if dragging directly toward freeze
			if(IsHazardPos(pCollision, vSwitchers, Team, HitPos) && distance(SelfCore.m_Pos, HitPos) < 90.0f)
				continue;

			const int Tx = round_to_int(Dir.x * 280.0f);
			const int Ty = round_to_int(Dir.y * 280.0f);
			if(Tx == 0 && Ty == 0)
				continue;

			for(int CandJump : {0, 1})
			{
				if(CandJump == 1 && !CanJumpNow)
					continue;
				for(int CandDir : aDirOrder)
				{
					for(int RelTick : aReleaseTicks)
					{
						CCharacterCore TestCore = SelfCore;
						TestCore.m_HookState = HOOK_IDLE;
						TestCore.SetHookedPlayer(-1);
						TestCore.m_Input.m_TargetX = Tx;
						TestCore.m_Input.m_TargetY = Ty;

						bool Settled = false;
						const int Hit = SimulatePathEx(
							pCollision,
							&LocalTeams,
							vSwitchers,
							TestCore,
							CandDir,
							CandJump,
							0,
							1,
							RelTick > 0 ? 0 : CandDir,
							RelTick > 0 ? RelTick : 40,
							40,
							false,
							vec2(0.0f, 0.0f),
							NoWeakHookAndBounce,
							nullptr,
							0,
							RelTick,
							&Settled);

						if(Hit == -1)
						{
							// Score prefers staying held without needed release, upward/away movement, and settled states
							int Score = 1000;
							if(Settled)
								Score += 200;
							if(RelTick == 0)
								Score += 50;
							if(CandJump == 0)
								Score += 20;
							if(CandDir == AwayDir)
								Score += 10;
							// Prefer upward hook angles when scores tie
							Score += (int)(std::max(0.0f, -Dir.y) * 15.0f);
							if(Score > BestScore)
							{
								BestScore = Score;
								BestTx = Tx;
								BestTy = Ty;
								BestDir = CandDir;
								BestJump = CandJump;
								// Immediate high-confidence match
								if(Settled && RelTick == 0 && CandJump == 0 && -Dir.y > 0.5f)
								{
									if(pOutTargetX) *pOutTargetX = BestTx;
									if(pOutTargetY) *pOutTargetY = BestTy;
									if(pOutDir) *pOutDir = BestDir;
									if(pOutJump) *pOutJump = BestJump;
									return true;
								}
							}
						}
					}
				}
			}
		}

		if(BestScore >= 0)
		{
			if(pOutTargetX) *pOutTargetX = BestTx;
			if(pOutTargetY) *pOutTargetY = BestTy;
			if(pOutDir) *pOutDir = BestDir;
			if(pOutJump) *pOutJump = BestJump;
			return true;
		}
		return false;
	}

	void ApplyAvoidFreeze(
		CCollision *pCollision,
		const CTeamsCore *pTeams,
		const std::vector<SSwitchers> &vSwitchers,
		const CCharacterCore &LocalChar,
		CNetObj_PlayerInput *pInput,
		const SAvoidFreezeConfig &Cfg,
		bool SelfUnfreezeActive,
		bool *pOutUnavoidable)
	{
		if(pOutUnavoidable)
			*pOutUnavoidable = false;
		if(!pCollision || pCollision->GetWidth() <= 0 || pCollision->GetHeight() <= 0 || !pInput)
			return;

		CTeamsCore LocalTeams;
		if(pTeams)
			LocalTeams = *pTeams;
		else
			LocalTeams.Reset();
		const int LocalSimId = (Cfg.m_LocalCid >= 0 && Cfg.m_LocalCid < MAX_CLIENTS) ? Cfg.m_LocalCid : ((LocalChar.m_Id >= 0 && LocalChar.m_Id < MAX_CLIENTS) ? LocalChar.m_Id : 0);
		const int Team = LocalTeams.Team(LocalSimId);

		// Only skip if genuinely frozen right now
		const bool FreezeTimerActive = (LocalChar.m_FreezeEnd < 0) || (LocalChar.m_FreezeEnd > Cfg.m_PredTick);
		if(LocalChar.m_IsInFreeze || LocalChar.m_DeepFrozen || FreezeTimerActive ||
			IsHazardPos(pCollision, vSwitchers, Team, LocalChar.m_Pos))
		{
			return;
		}

		if(Cfg.m_CheckStartIgnore && SelfUnfreezeActive)
			return;

		// Ignore Avoid Freeze within start distance of speedrun start blocks ONLY when not blocking an enemy
		if(Cfg.m_CheckStartIgnore && !Cfg.m_InBlockCombat && Cfg.m_StartIgnore)
		{
			const int DistTiles = std::clamp(Cfg.m_StartDist, 1, 20);
			const int CenterX = (int)std::round(LocalChar.m_Pos.x / 32.0f);
			const int CenterY = (int)std::round(LocalChar.m_Pos.y / 32.0f);
			const int MapW = pCollision->GetWidth();
			const int MapH = pCollision->GetHeight();

			bool NearStartTile = false;
			for(int dy = -DistTiles; dy <= DistTiles && !NearStartTile; ++dy)
			{
				for(int dx = -DistTiles; dx <= DistTiles && !NearStartTile; ++dx)
				{
					const int tx = CenterX + dx;
					const int ty = CenterY + dy;
					if(tx >= 0 && tx < MapW && ty >= 0 && ty < MapH)
					{
						const int Index = ty * MapW + tx;
						if(pCollision->GetTileIndex(Index) == TILE_START || pCollision->GetFrontTileIndex(Index) == TILE_START)
						{
							NearStartTile = true;
							break;
						}
					}
				}
			}
			if(NearStartTile)
				return;
		}

		const bool Grounded = pCollision->IsOnGround(LocalChar.m_Pos, CCharacterCore::PhysicalSize());
		const int BaseLookahead = std::clamp(Cfg.m_LookaheadTicks, 8, 32);
		const float Speed = length(LocalChar.m_Vel);
		// Keep block-combat lookahead tight so normal jumps/attacks over 1-tile pits are not hijacked,
		// while non-combat navigation uses long lookahead for full jump/fall arcs.
		const int LookaheadTicks = Cfg.m_InBlockCombat
			? (Cfg.m_HasEnemyPuller ? std::clamp(Cfg.m_LookaheadTicks, 10, 18) : std::clamp(Cfg.m_LookaheadTicks, 8, 16))
			: ((!Grounded || Cfg.m_HasEnemyPuller)
				? std::max(44, BaseLookahead)
				: (Speed > 11.0f ? std::max(36, BaseLookahead) : std::max(18, BaseLookahead)));

		CCharacterCore SimStart = LocalChar;
		SimStart.m_Id = LocalSimId;
		SimStart.m_Input.m_TargetX = pInput->m_TargetX;
		SimStart.m_Input.m_TargetY = pInput->m_TargetY;

		// Check if current user input held continuously is safe
		vec2 DangerHitPos = LocalChar.m_Pos;
		const int DangerTick = SimulatePathEx(
			pCollision, &LocalTeams, vSwitchers, SimStart,
			pInput->m_Direction, pInput->m_Jump, 0, pInput->m_Hook,
			pInput->m_Direction, 1, LookaheadTicks,
			Cfg.m_HasEnemyPuller, Cfg.m_EnemyPullerPos, Cfg.m_NoWeakHookAndBounce,
			&DangerHitPos);
		if(DangerTick == -1)
			return;

		// Allow freeze-wall sliding/hugging when safe (disabled in active combat so we never delay escapes)
		if(Cfg.m_CheckStartIgnore && !Cfg.m_InBlockCombat && !Cfg.m_HasEnemyPuller &&
			TryFreezeWallMovement(pCollision, &LocalTeams, vSwitchers, SimStart, *pInput, DangerHitPos, LookaheadTicks, Cfg.m_NoWeakHookAndBounce))
		{
			return;
		}

		// Step 1 tick with user's exact input to see if advancing 1 tick STILL leaves a safe non-hook escape!
		// This lets the player walk cleanly to the very edge of freeze AND jump over freeze pits onto narrow platforms
		// without premature cancellation just because holding Dir forever walks off the far side.
		if(Cfg.m_CheckStartIgnore && !Cfg.m_InBlockCombat && !Cfg.m_HasEnemyPuller && DangerTick > 1)
		{
			CWorldCore StepWorld;
			CCharacterCore NextCore = SimStart;
			NextCore.SetCoreWorld(nullptr, pCollision, &LocalTeams);
			SetupSimCore(NextCore, StepWorld, pCollision, &LocalTeams, vSwitchers, LocalSimId);
			NextCore.m_Input = *pInput;
			if(NextCore.m_Input.m_TargetX == 0 && NextCore.m_Input.m_TargetY == 0)
				NextCore.m_Input.m_TargetY = -100;
			NextCore.Tick(true, !Cfg.m_NoWeakHookAndBounce);
			if(Cfg.m_NoWeakHookAndBounce)
				NextCore.TickDeferred();
			NextCore.Move();
			NextCore.Quantize();
			if(NextCore.m_EndlessHook)
				NextCore.m_HookTick = 0;

			if(!IsHazardStep(pCollision, vSwitchers, Team, SimStart.m_Pos, NextCore.m_Pos))
			{
				const bool NextGrounded = pCollision->IsOnGround(NextCore.m_Pos, CCharacterCore::PhysicalSize());
				const int NextLook = (!NextGrounded || pInput->m_Jump != 0) ? std::max(44, LookaheadTicks) : LookaheadTicks;
				const int NextHook = pInput->m_Hook;
				const int RevDir = (pInput->m_Direction != 0) ? -pInput->m_Direction : ((NextCore.m_Vel.x > 0.3f) ? -1 : ((NextCore.m_Vel.x < -0.3f) ? 1 : 0));

				bool NextHasSafe =
					SimulatePathEx(pCollision, &LocalTeams, vSwitchers, NextCore, 0, 0, 0, NextHook, 0, 1, NextLook, false, vec2(0.0f, 0.0f), Cfg.m_NoWeakHookAndBounce) == -1 ||
					(RevDir != 0 && SimulatePathEx(pCollision, &LocalTeams, vSwitchers, NextCore, RevDir, 0, 0, NextHook, 0, 3, NextLook, false, vec2(0.0f, 0.0f), Cfg.m_NoWeakHookAndBounce) == -1) ||
					(pInput->m_Direction != 0 && SimulatePathEx(pCollision, &LocalTeams, vSwitchers, NextCore, pInput->m_Direction, 0, 0, NextHook, 0, 2, NextLook, false, vec2(0.0f, 0.0f), Cfg.m_NoWeakHookAndBounce) == -1);

				// If user is jumping or mid-air clearing a pit, check if holding direction briefly + braking or air-jumping clears safely
				if(!NextHasSafe && (pInput->m_Jump != 0 || !Grounded))
				{
					const int HoldA = pInput->m_Direction;
					for(int HoldT : {4, 8, 12})
					{
						if(SimulatePathEx(pCollision, &LocalTeams, vSwitchers, NextCore, HoldA, 0, 0, NextHook, 0, HoldT, NextLook, false, vec2(0.0f, 0.0f), Cfg.m_NoWeakHookAndBounce) == -1)
						{
							NextHasSafe = true;
							break;
						}
					}
					if(!NextHasSafe && Cfg.m_AllowJump && (NextCore.m_Jumped & 2) == 0)
					{
						const int AirDir = (HoldA != 0) ? HoldA : RevDir;
						for(int AirT : {2, 5, 8, 11})
						{
							if(SimulatePathEx(pCollision, &LocalTeams, vSwitchers, NextCore, AirDir, 0, 0, NextHook, 0, AirT + 2, NextLook, false, vec2(0.0f, 0.0f), Cfg.m_NoWeakHookAndBounce, nullptr, AirT) == -1 ||
								SimulatePathEx(pCollision, &LocalTeams, vSwitchers, NextCore, AirDir, 0, 0, NextHook, AirDir, AirT, NextLook, false, vec2(0.0f, 0.0f), Cfg.m_NoWeakHookAndBounce, nullptr, AirT) == -1)
							{
								NextHasSafe = true;
								break;
							}
						}
					}
				}

				if(NextHasSafe)
					return;
			}
		}

		const int AwayDir = (LocalChar.m_Pos.x >= DangerHitPos.x) ? 1 : -1;
		int BrakeDir = AwayDir;
		if(pInput->m_Direction != 0 && pInput->m_Direction != AwayDir)
			BrakeDir = -pInput->m_Direction;
		else if(LocalChar.m_Vel.x > 0.5f)
			BrakeDir = -1;
		else if(LocalChar.m_Vel.x < -0.5f)
			BrakeDir = 1;

		const int aDirOrder[3] = {AwayDir, 0, -AwayDir};
		const int aHoldTicks[5] = {1, 2, 3, 5, 8};
		const bool AllowJump = Cfg.m_AllowJump;
		const bool WantJump = (pInput->m_Jump != 0);
		const bool JumpHeldWithAirReady = ((LocalChar.m_Jumped & 1) != 0) && ((LocalChar.m_Jumped & 2) == 0);
		const bool HasAirJump = ((LocalChar.m_Jumped & 2) == 0) && (LocalChar.m_Jumps != 0) && (LocalChar.m_Jumps != -1);

		auto TryNoJumpEscapes = [&](int HookVal) -> bool {
			// 1. Passive stop (Dir = 0, Jump = 0)
			if(SimulatePathEx(pCollision, &LocalTeams, vSwitchers, SimStart, 0, 0, 0, HookVal, 0, 1, LookaheadTicks,
				Cfg.m_HasEnemyPuller, Cfg.m_EnemyPullerPos, Cfg.m_NoWeakHookAndBounce) == -1)
			{
				pInput->m_Direction = 0;
				pInput->m_Jump = 0;
				pInput->m_Hook = HookVal;
				return true;
			}
			// 2. Counter-brake (hold BrakeDir for 1..8 ticks, then coast 0)
			if(BrakeDir != 0)
			{
				for(int HoldT : aHoldTicks)
				{
					if(SimulatePathEx(pCollision, &LocalTeams, vSwitchers, SimStart, BrakeDir, 0, 0, HookVal, 0, HoldT, LookaheadTicks,
						Cfg.m_HasEnemyPuller, Cfg.m_EnemyPullerPos, Cfg.m_NoWeakHookAndBounce) == -1)
					{
						pInput->m_Direction = BrakeDir;
						pInput->m_Jump = 0;
						pInput->m_Hook = HookVal;
						return true;
					}
				}
			}
			// 3. Alternative strafe without jump (continuous or brief hold then coast)
			for(int CandDir : aDirOrder)
			{
				if(SimulatePathEx(pCollision, &LocalTeams, vSwitchers, SimStart, CandDir, 0, 0, HookVal, CandDir, 1, LookaheadTicks,
					Cfg.m_HasEnemyPuller, Cfg.m_EnemyPullerPos, Cfg.m_NoWeakHookAndBounce) == -1 ||
					(CandDir != 0 && SimulatePathEx(pCollision, &LocalTeams, vSwitchers, SimStart, CandDir, 0, 0, HookVal, 0, 4, LookaheadTicks,
						Cfg.m_HasEnemyPuller, Cfg.m_EnemyPullerPos, Cfg.m_NoWeakHookAndBounce) == -1) ||
					(CandDir != 0 && SimulatePathEx(pCollision, &LocalTeams, vSwitchers, SimStart, CandDir, 0, 0, HookVal, 0, 8, LookaheadTicks,
						Cfg.m_HasEnemyPuller, Cfg.m_EnemyPullerPos, Cfg.m_NoWeakHookAndBounce) == -1))
				{
					pInput->m_Direction = CandDir;
					pInput->m_Jump = 0;
					pInput->m_Hook = HookVal;
					return true;
				}
			}
			return false;
		};

		auto TryJumpEscapes = [&](int HookVal) -> bool {
			if(!AllowJump)
				return false;
			if((LocalChar.m_Jumped & 1) == 0)
			{
				for(int CandDir : aDirOrder)
				{
					if(SimulatePathEx(pCollision, &LocalTeams, vSwitchers, SimStart, CandDir, 1, 0, HookVal, CandDir, 1, LookaheadTicks,
						Cfg.m_HasEnemyPuller, Cfg.m_EnemyPullerPos, Cfg.m_NoWeakHookAndBounce) == -1 ||
						SimulatePathEx(pCollision, &LocalTeams, vSwitchers, SimStart, CandDir, 1, 0, HookVal, 0, 4, LookaheadTicks,
							Cfg.m_HasEnemyPuller, Cfg.m_EnemyPullerPos, Cfg.m_NoWeakHookAndBounce) == -1 ||
						SimulatePathEx(pCollision, &LocalTeams, vSwitchers, SimStart, CandDir, 1, 0, HookVal, 0, 8, LookaheadTicks,
							Cfg.m_HasEnemyPuller, Cfg.m_EnemyPullerPos, Cfg.m_NoWeakHookAndBounce) == -1)
					{
						pInput->m_Direction = CandDir;
						pInput->m_Jump = 1;
						pInput->m_Hook = HookVal;
						return true;
					}
					// Ground jump + delayed air-jump to clear wide freeze pits
					if(HasAirJump)
					{
						for(int AirT : {4, 7, 10})
						{
							if(SimulatePathEx(pCollision, &LocalTeams, vSwitchers, SimStart, CandDir, 1, 0, HookVal, CandDir, 1, LookaheadTicks,
								Cfg.m_HasEnemyPuller, Cfg.m_EnemyPullerPos, Cfg.m_NoWeakHookAndBounce, nullptr, AirT) == -1 ||
								SimulatePathEx(pCollision, &LocalTeams, vSwitchers, SimStart, CandDir, 1, 0, HookVal, 0, AirT, LookaheadTicks,
									Cfg.m_HasEnemyPuller, Cfg.m_EnemyPullerPos, Cfg.m_NoWeakHookAndBounce, nullptr, AirT) == -1)
							{
								pInput->m_Direction = CandDir;
								pInput->m_Jump = 1;
								pInput->m_Hook = HookVal;
								return true;
							}
						}
					}
				}
			}
			else if(JumpHeldWithAirReady)
			{
				for(int CandDir : aDirOrder)
				{
					if(SimulatePathEx(pCollision, &LocalTeams, vSwitchers, SimStart, CandDir, 0, 1, HookVal, CandDir, 1, LookaheadTicks,
						Cfg.m_HasEnemyPuller, Cfg.m_EnemyPullerPos, Cfg.m_NoWeakHookAndBounce) == -1 ||
						SimulatePathEx(pCollision, &LocalTeams, vSwitchers, SimStart, CandDir, 0, 1, HookVal, 0, 4, LookaheadTicks,
							Cfg.m_HasEnemyPuller, Cfg.m_EnemyPullerPos, Cfg.m_NoWeakHookAndBounce) == -1)
					{
						pInput->m_Direction = CandDir;
						pInput->m_Jump = 0; // Release Space for 1 tick so next tick fires air-jump!
						pInput->m_Hook = HookVal;
						return true;
					}
				}
			}

			// Delayed air-jump (e.g. falling below a freeze ceiling overhang first, then air-jumping safely onto a ledge)
			if(HasAirJump)
			{
				for(int CandDir : aDirOrder)
				{
					for(int AirT : {2, 3, 4, 5, 6, 8, 10, 12})
					{
						if(SimulatePathEx(pCollision, &LocalTeams, vSwitchers, SimStart, CandDir, 0, 0, HookVal, CandDir, 1, LookaheadTicks,
							Cfg.m_HasEnemyPuller, Cfg.m_EnemyPullerPos, Cfg.m_NoWeakHookAndBounce, nullptr, AirT) == -1 ||
							SimulatePathEx(pCollision, &LocalTeams, vSwitchers, SimStart, CandDir, 0, 0, HookVal, 0, AirT + 2, LookaheadTicks,
								Cfg.m_HasEnemyPuller, Cfg.m_EnemyPullerPos, Cfg.m_NoWeakHookAndBounce, nullptr, AirT) == -1 ||
							SimulatePathEx(pCollision, &LocalTeams, vSwitchers, SimStart, CandDir, 0, 0, HookVal, 0, AirT + 5, LookaheadTicks,
								Cfg.m_HasEnemyPuller, Cfg.m_EnemyPullerPos, Cfg.m_NoWeakHookAndBounce, nullptr, AirT) == -1)
						{
							pInput->m_Direction = CandDir;
							pInput->m_Jump = 0;
							pInput->m_Hook = HookVal;
							return true;
						}
					}
				}
			}
			return false;
		};

		auto TrySafeEscapes = [&](int HookVal) -> bool {
			if(WantJump)
			{
				if(TryJumpEscapes(HookVal))
					return true;
				return TryNoJumpEscapes(HookVal);
			}
			if(TryNoJumpEscapes(HookVal))
				return true;
			return TryJumpEscapes(HookVal);
		};

		// Keep current hook state first
		if(TrySafeEscapes(pInput->m_Hook))
			return;

		// If a rescue/terrain hook is already flying or grabbed while user released Hook, try preserving it!
		if(pInput->m_Hook == 0 && LocalChar.HookedPlayer() < 0 &&
			(LocalChar.m_HookState == HOOK_FLYING || LocalChar.m_HookState == HOOK_GRABBED) &&
			TrySafeEscapes(1))
		{
			return;
		}

		// Drop terrain hook, or in block combat drop a player hook if keeping it failed all safe escapes
		const bool AllowDropHook = ((LocalChar.HookedPlayer() < 0) || Cfg.m_InBlockCombat) &&
			(LocalChar.m_HookState == HOOK_GRABBED || LocalChar.m_HookState == HOOK_FLYING);
		if(pInput->m_Hook != 0 && AllowDropHook && TrySafeEscapes(0))
			return;

		// If dummy is assisting outside combat (CheckStartIgnore == false), never jump/walk into freeze
		if(!Cfg.m_CheckStartIgnore && !Cfg.m_InBlockCombat)
		{
			pInput->m_Direction = 0;
			pInput->m_Jump = 0;
			return;
		}

		// Wall / Ceiling Rescue Hook whenever no movement/jump escape exists and hook is available
		if(Cfg.m_AllowHook)
		{
			if(LocalChar.m_HookState == HOOK_IDLE)
			{
				int Hx = 0, Hy = 0, HDir = 0, HJump = 0;
				if(FindWallRescueHook(pCollision, &LocalTeams, vSwitchers, SimStart, DangerHitPos, Cfg.m_NoWeakHookAndBounce, &Hx, &Hy, &HDir, &HJump))
				{
					pInput->m_Hook = 1;
					pInput->m_TargetX = Hx;
					pInput->m_TargetY = Hy;
					pInput->m_Direction = HDir;
					pInput->m_Jump = (AllowJump && HJump) ? 1 : 0;
					return;
				}
			}
			else if(((LocalChar.HookedPlayer() < 0) || Cfg.m_InBlockCombat) &&
				(LocalChar.m_HookState == HOOK_RETRACTED || LocalChar.m_HookState == HOOK_RETRACT_END || LocalChar.m_HookState == HOOK_GRABBED))
			{
				// Check if releasing hook for 1 tick lets us grab a rescue hook on tick 2
				CCharacterCore RelCore = SimStart;
				RelCore.SetHookedPlayer(-1);
				RelCore.m_HookState = HOOK_IDLE;
				int Hx = 0, Hy = 0, HDir = 0, HJump = 0;
				if(DangerTick > 2 &&
					FindWallRescueHook(pCollision, &LocalTeams, vSwitchers, RelCore, DangerHitPos, Cfg.m_NoWeakHookAndBounce, &Hx, &Hy, &HDir, &HJump))
				{
					pInput->m_Hook = 0;
					pInput->m_Direction = HDir;
					pInput->m_Jump = 0;
					return;
				}
			}
		}

		// Fallback: everything touches freeze eventually -> pick (Dir, Jump, Hook) that survives longest
		int MaxSurvival = -1;
		int BestDir = AwayDir;
		int BestJump = 0;
		int BestHook = pInput->m_Hook;
		const int HookChoices[2] = {pInput->m_Hook, 0};
		const int NumHooks = (pInput->m_Hook != 0 && AllowDropHook) ? 2 : 1;

		for(int hi = 0; hi < NumHooks; hi++)
		{
			const int CandHook = HookChoices[hi];
			for(int CandDir : aDirOrder)
			{
				if(WantJump && AllowJump)
				{
					if((LocalChar.m_Jumped & 1) == 0)
					{
						const int SurvJump = SimulatePathEx(pCollision, &LocalTeams, vSwitchers, SimStart, CandDir, 1, 0, CandHook, CandDir, 1, LookaheadTicks,
							Cfg.m_HasEnemyPuller, Cfg.m_EnemyPullerPos, Cfg.m_NoWeakHookAndBounce);
						if(SurvJump > MaxSurvival)
						{
							MaxSurvival = SurvJump;
							BestDir = CandDir;
							BestJump = 1;
							BestHook = CandHook;
						}
					}
					else if(JumpHeldWithAirReady)
					{
						const int SurvAir = SimulatePathEx(pCollision, &LocalTeams, vSwitchers, SimStart, CandDir, 0, 1, CandHook, CandDir, 1, LookaheadTicks,
							Cfg.m_HasEnemyPuller, Cfg.m_EnemyPullerPos, Cfg.m_NoWeakHookAndBounce);
						if(SurvAir > MaxSurvival)
						{
							MaxSurvival = SurvAir;
							BestDir = CandDir;
							BestJump = 0;
							BestHook = CandHook;
						}
					}
				}
				const int SurvNoJump = SimulatePathEx(pCollision, &LocalTeams, vSwitchers, SimStart, CandDir, 0, 0, CandHook, CandDir, 1, LookaheadTicks,
					Cfg.m_HasEnemyPuller, Cfg.m_EnemyPullerPos, Cfg.m_NoWeakHookAndBounce);
				if(SurvNoJump > MaxSurvival)
				{
					MaxSurvival = SurvNoJump;
					BestDir = CandDir;
					BestJump = 0;
					BestHook = CandHook;
				}
				if(!WantJump && AllowJump)
				{
					if((LocalChar.m_Jumped & 1) == 0)
					{
						const int SurvJump = SimulatePathEx(pCollision, &LocalTeams, vSwitchers, SimStart, CandDir, 1, 0, CandHook, CandDir, 1, LookaheadTicks,
							Cfg.m_HasEnemyPuller, Cfg.m_EnemyPullerPos, Cfg.m_NoWeakHookAndBounce);
						if(SurvJump > MaxSurvival)
						{
							MaxSurvival = SurvJump;
							BestDir = CandDir;
							BestJump = 1;
							BestHook = CandHook;
						}
					}
					else if(JumpHeldWithAirReady)
					{
						const int SurvAir = SimulatePathEx(pCollision, &LocalTeams, vSwitchers, SimStart, CandDir, 0, 1, CandHook, CandDir, 1, LookaheadTicks,
							Cfg.m_HasEnemyPuller, Cfg.m_EnemyPullerPos, Cfg.m_NoWeakHookAndBounce);
						if(SurvAir > MaxSurvival)
						{
							MaxSurvival = SurvAir;
							BestDir = CandDir;
							BestJump = 0;
							BestHook = CandHook;
						}
					}
				}
			}
		}

		if(pOutUnavoidable)
			*pOutUnavoidable = true;
		pInput->m_Direction = BestDir;
		pInput->m_Jump = BestJump;
		pInput->m_Hook = BestHook;
	}

	int FreezeKindAt(const CCollision *pCol, const std::vector<SSwitchers> &vSwitchers, vec2 Pos, int Team)
	{
		if(!pCol || pCol->GetWidth() <= 0 || pCol->GetHeight() <= 0)
			return LASER_FREEZE_NONE;
		const int W = pCol->GetWidth();
		const int H = pCol->GetHeight();
		const int PureIdx = pCol->GetPureMapIndex(Pos);
		if(PureIdx >= 0 && PureIdx < W * H)
		{
			const int G = pCol->GetTileIndex(PureIdx);
			const int F = pCol->GetFrontTileIndex(PureIdx);
			int S = 0;
			if(pCol->SwitchLayer())
			{
				S = pCol->GetSwitchType(PureIdx);
				if(S == TILE_FREEZE || S == TILE_DFREEZE || S == TILE_LFREEZE || S == TILE_DEATH)
				{
					const int Num = pCol->GetSwitchNumber(PureIdx);
					const int ClampedTeam = std::clamp(Team, 0, (int)NUM_DDRACE_TEAMS - 1);
					if(Num > 0 && Num < (int)vSwitchers.size() && !vSwitchers[Num].m_aStatus[ClampedTeam])
						S = 0;
				}
			}
			if(G == TILE_DFREEZE || F == TILE_DFREEZE || S == TILE_DFREEZE ||
				G == TILE_DEATH || F == TILE_DEATH || S == TILE_DEATH ||
				G == TILE_LFREEZE || F == TILE_LFREEZE || S == TILE_LFREEZE)
				return LASER_FREEZE_DEEP;
			if(G == TILE_FREEZE || F == TILE_FREEZE || S == TILE_FREEZE)
				return LASER_FREEZE_NORMAL;
		}
		// Check 5x5 neighborhood for POWERUP_FREEZE (198)
		const int BaseTx = std::clamp(round_to_int(Pos.x) / 32, 0, W - 1);
		const int BaseTy = std::clamp(round_to_int(Pos.y) / 32, 0, H - 1);
		for(int dy = -2; dy <= 2; ++dy)
		{
			for(int dx = -2; dx <= 2; ++dx)
			{
				const int tx = BaseTx + dx, ty = BaseTy + dy;
				if(HasPowerupFreezeAtTile(pCol, vSwitchers, Team, tx, ty) &&
					distance(Pos, vec2(tx * 32.0f + 16.0f, ty * 32.0f + 16.0f)) < POWERUP_FREEZE_EXACT_RADIUS)
				{
					return LASER_FREEZE_NORMAL;
				}
			}
		}
		return LASER_FREEZE_NONE;
	}

	int SweepFreezeKind(const CCollision *pCol, const std::vector<SSwitchers> &vSwitchers, vec2 Prev, vec2 Cur, int Team)
	{
		const float d = distance(Prev, Cur);
		const int Steps = (d == 0.0f) ? 1 : (int)(d + 1.0f);
		int Worst = LASER_FREEZE_NONE;
		for(int i = 0; i < Steps; i++)
		{
			const vec2 P = mix(Prev, Cur, (d == 0.0f) ? 0.0f : (float)i / d);
			const int K = FreezeKindAt(pCol, vSwitchers, P, Team);
			if(K == LASER_FREEZE_DEEP)
				return LASER_FREEZE_DEEP;
			if(K == LASER_FREEZE_NORMAL)
				Worst = LASER_FREEZE_NORMAL;
		}
		return Worst;
	}

	int TraceLaserSegments(CCollision *pCol, vec2 Start, vec2 Dir, const CTuningParams &Tune, int MaxSegs, vec2 *pFrom, vec2 *pTo)
	{
		if(!pCol || length(Dir) < 0.001f)
			return 0;
		Dir = normalize(Dir);
		MaxSegs = std::clamp(MaxSegs, 1, (int)LASER_MAX_SEGS);
		const float BounceCost = (float)Tune.m_LaserBounceCost;
		const int MaxBounces = std::min((int)Tune.m_LaserBounceNum, MaxSegs - 1);
		vec2 Pos = Start;
		float Energy = (float)Tune.m_LaserReach;
		bool ZeroLast = false;
		int n = 0;
		for(int Seg = 0; Seg <= MaxBounces && Energy > 0.0f && n < MaxSegs; ++Seg)
		{
			const vec2 To = Pos + Dir * Energy;
			vec2 Coltile = To, Before = To;
			int TeleNr = 0;
			const int Res = pCol->IntersectLineTeleWeapon(Pos, To, &Coltile, &Before, &TeleNr);
			pFrom[n] = Pos;
			pTo[n] = Res ? Before : To;
			n++;
			if(!Res || Res == TILE_TELEINWEAPON)
				break;
			vec2 TempPos = Before;
			vec2 TempDir = Dir * 4.0f;
			int f = 0;
			if(Res == -1)
			{
				f = pCol->GetTile(round_to_int(Coltile.x), round_to_int(Coltile.y));
				pCol->SetCollisionAt(round_to_int(Coltile.x), round_to_int(Coltile.y), TILE_SOLID);
			}
			pCol->MovePoint(&TempPos, &TempDir, 1.0f, nullptr);
			if(Res == -1)
			{
				pCol->SetCollisionAt(round_to_int(Coltile.x), round_to_int(Coltile.y), f);
			}
			const float Dist = distance(Pos, TempPos);
			if(Dist == 0.0f && ZeroLast)
				break;
			ZeroLast = (Dist == 0.0f);
			Energy -= Dist + BounceCost;
			Pos = TempPos;
			if(length(TempDir) < 0.001f)
				break;
			Dir = normalize(TempDir);
		}
		return n;
	}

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
		vec2 *pOutTargetPos)
	{
		if(!pCol || pCol->GetWidth() <= 0 || pCol->GetHeight() <= 0 || vTrajectory.empty() || BounceTick < 1)
			return false;

		const int TrajLen = (int)vTrajectory.size();
		MaxBounces = std::clamp(MaxBounces, 1, (int)LASER_MAX_SEGS - 1);

		auto Sticks = [&](int From) -> bool {
			// Verify the tee remains completely out of freeze for LASER_HOLD_TICKS and until end of predicted horizon
			const int End = TrajLen - 1;
			if(End - From < std::min((int)LASER_HOLD_TICKS, 8))
				return false;
			for(int k = From; k <= End; ++k)
			{
				if(vFreeze[k] != LASER_FREEZE_NONE)
					return false;
			}
			return true;
		};

		int MaxViableSeg = -1;
		for(int Seg = 1; Seg <= MaxBounces; ++Seg)
		{
			// ENTTYPE_LASER ticks before ENTTYPE_CHARACTER, so CLaser::DoBounce() for segment Seg
			// tests against the tee's position after (Seg * BounceTick - 1) character ticks = vTrajectory[Seg * BounceTick].
			// Sticks(ArrivalIdx) ensures vFreeze[ArrivalIdx] is also NONE so CCharacter::Tick()'s
			// HandleTiles(vTrajectory[ArrivalIdx - 1], vTrajectory[ArrivalIdx]) does NOT re-freeze immediately after Unfreeze().
			const int ArrivalIdx = Seg * BounceTick;
			const int Lo = ArrivalIdx - LASER_JITTER;
			const int Hi = ArrivalIdx + LASER_JITTER;
			if(Lo < 1 || Hi >= TrajLen)
				continue;
			if(FreezeIdx < 0 || FreezeIdx > Lo)
				continue;
			if(!Sticks(ArrivalIdx))
				continue;
			MaxViableSeg = Seg;
		}

		if(MaxViableSeg < 1)
			return false;

		CTuningParams Tune;
		Tune.m_LaserReach = (int)LaserReach;
		Tune.m_LaserBounceCost = (int)LaserBounceCost;
		Tune.m_LaserBounceNum = MaxBounces;

		auto TraceSelfShot = [&](vec2 Dir, int *pOutHitIdx, float *pOutMiss, vec2 *pWallHit, vec2 *pBounceEnd) -> bool {
			vec2 aFrom[LASER_MAX_SEGS], aTo[LASER_MAX_SEGS];
			const int NumSegs = TraceLaserSegments(pCol, StartPos, Dir, Tune, MaxViableSeg + 1, aFrom, aTo);
			if(NumSegs < 2)
				return false;

			for(int Seg = 1; Seg < NumSegs; ++Seg)
			{
				const int ArrivalIdx = Seg * BounceTick;
				const int Lo = ArrivalIdx - LASER_JITTER;
				const int Hi = ArrivalIdx + LASER_JITTER;
				if(Lo < 1 || Hi >= TrajLen)
					continue;

				bool ValidUnfreezeSeg = (FreezeIdx >= 0 && FreezeIdx <= Lo && Sticks(ArrivalIdx));

				int NumHit = 0;
				float Worst = 0.0f;
				float Centre = 1e18f;
				bool AnyEarlyTouch = false;

				for(int k = Lo; k <= Hi; ++k)
				{
					vec2 Hit;
					if(!closest_point_on_line(aFrom[Seg], aTo[Seg], vTrajectory[k], Hit))
						continue;
					const float d = distance(vTrajectory[k], Hit);
					if(d < 29.0f)
						AnyEarlyTouch = true;
					if(d >= 28.0f)
						continue;
					NumHit++;
					Worst = std::max(Worst, d);
					if(k == ArrivalIdx)
						Centre = d;
				}

				if(ValidUnfreezeSeg && NumHit == (Hi - Lo + 1) && Centre <= 16.0f)
				{
					*pOutHitIdx = ArrivalIdx;
					*pOutMiss = Worst;
					if(pWallHit)
						*pWallHit = aTo[0];
					if(pBounceEnd)
						*pBounceEnd = aTo[Seg];
					return true;
				}

				// Because m_Bounces >= 1 can hit the owner, any contact on segment Seg consumes m_Energy = -1
				// and prevents all later segments (Seg+1 .. NumSegs-1) from ever firing.
				if(AnyEarlyTouch)
					break;
			}
			return false;
		};

		struct SSeed
		{
			vec2 m_Dir;
			int m_Idx;
			float m_Miss;
		};
		SSeed aSeed[4];
		int NumSeed = 0;

		float BestMiss = 1e18f;
		int BestIdx = 1 << 30;
		vec2 BestDir(0.0f, 0.0f);
		vec2 BestWallHit(0.0f, 0.0f);
		vec2 BestBounceEnd(0.0f, 0.0f);
		bool Found = false;

		const float Step = 2.0f * pi / (float)LASER_COARSE;
		for(int i = 0; i < LASER_COARSE; ++i)
		{
			const float a = (float)i * Step;
			const vec2 Dir(std::cos(a), std::sin(a));
			int HitIdx = 0;
			float Miss = 0.0f;
			vec2 WallHit, BounceEnd;
			if(TraceSelfShot(Dir, &HitIdx, &Miss, &WallHit, &BounceEnd))
			{
				if(!Found || HitIdx < BestIdx || (HitIdx == BestIdx && Miss < BestMiss))
				{
					Found = true;
					BestIdx = HitIdx;
					BestMiss = Miss;
					BestDir = Dir;
					BestWallHit = WallHit;
					BestBounceEnd = BounceEnd;
				}
				if(NumSeed < 4)
					aSeed[NumSeed++] = SSeed{Dir, HitIdx, Miss};
			}
		}

		if(!Found)
			return false;

		for(int s = 0; s < NumSeed; ++s)
		{
			const float Base = std::atan2(aSeed[s].m_Dir.y, aSeed[s].m_Dir.x);
			for(int i = -32; i <= 32; ++i)
			{
				if(i == 0)
					continue;
				const float Ang = Base + (float)i * (Step / 16.0f);
				const vec2 Dir(std::cos(Ang), std::sin(Ang));
				int HitIdx = 0;
				float Miss = 0.0f;
				vec2 WallHit, BounceEnd;
				if(TraceSelfShot(Dir, &HitIdx, &Miss, &WallHit, &BounceEnd))
				{
					if(HitIdx < BestIdx || (HitIdx == BestIdx && Miss < BestMiss))
					{
						BestIdx = HitIdx;
						BestMiss = Miss;
						BestDir = Dir;
						BestWallHit = WallHit;
						BestBounceEnd = BounceEnd;
					}
				}
			}
		}

		const int Tx = round_to_int(BestDir.x * 500.0f);
		const int Ty = round_to_int(BestDir.y * 500.0f);
		if(Tx == 0 && Ty == 0)
			return false;

		const vec2 QuantDir = normalize(vec2((float)Tx, (float)Ty));
		int FinalHitIdx = 0;
		float FinalMiss = 0.0f;
		vec2 FinalWallHit, FinalBounceEnd;
		if(TraceSelfShot(QuantDir, &FinalHitIdx, &FinalMiss, &FinalWallHit, &FinalBounceEnd))
		{
			BestWallHit = FinalWallHit;
			BestBounceEnd = FinalBounceEnd;
			BestIdx = FinalHitIdx;
			BestDir = QuantDir;
		}

		if(pOutDir) *pOutDir = BestDir;
		if(pOutWallHit) *pOutWallHit = BestWallHit;
		if(pOutBounceEnd) *pOutBounceEnd = BestBounceEnd;
		if(pOutTargetPos) *pOutTargetPos = vTrajectory[std::clamp(BestIdx, 0, TrajLen - 1)];
		return true;
	}

	namespace
	{
		struct SCoopPartnerSim
		{
			bool m_StartedInHazard = false;
			int m_FirstNewHazardTick = 0; // First tick hitting hazard when starting safe, or after escaping start hazard
			bool m_EscapedStartHazard = false;
			int m_EscapeTick = 0;
			bool m_EndSafe = false;
			int m_SafeTicks = 0;
			int m_CleanRunAfterEscape = 0;
			vec2 m_EndPos = vec2(0.0f, 0.0f);
		};

		bool TryComputeHammerAim(vec2 SelfPos, vec2 PartnerPos, int *pOutTargetX, int *pOutTargetY)
		{
			const vec2 Candidates[2] = {
				PartnerPos - SelfPos + vec2(0.0f, -14.0f),
				PartnerPos - SelfPos,
			};
			for(const vec2 &Raw : Candidates)
			{
				const vec2 Dir = length(Raw) > 0.001f ? normalize(Raw) : vec2(0.0f, -1.0f);
				const int Tx = round_to_int(Dir.x * 200.0f);
				const int Ty = round_to_int(Dir.y * 200.0f);
				if(Tx == 0 && Ty == 0)
					continue;
				const vec2 QDir = normalize(vec2((float)Tx, (float)Ty));
				const vec2 ProjStartPos = SelfPos + QDir * (CCharacterCore::PhysicalSize() * 0.75f);
				// DDNet FindEntities radius = GetProximityRadius()*0.5f (14) + Target->ProximityRadius (28) = 42.0f
				if(distance(ProjStartPos, PartnerPos) < 41.25f)
				{
					if(pOutTargetX) *pOutTargetX = Tx;
					if(pOutTargetY) *pOutTargetY = Ty;
					return true;
				}
			}
			return false;
		}

		vec2 ComputeServerHammerVel(const CCharacterCore &PartnerCore, vec2 SelfPos, float HammerStrength)
		{
			const vec2 KickDir = length(PartnerCore.m_Pos - SelfPos) > 0.001f
				? normalize(PartnerCore.m_Pos - SelfPos)
				: vec2(0.0f, -1.0f);
			const vec2 Temp = PartnerCore.m_Vel + normalize(KickDir + vec2(0.0f, -1.1f)) * 10.0f;
			const vec2 Delta = Temp - PartnerCore.m_Vel;
			return PartnerCore.m_Vel + (vec2(0.0f, -1.0f) + Delta) * HammerStrength;
		}

		SCoopPartnerSim SimPartnerTrajectory(
			CCollision *pCollision,
			const CTeamsCore *pTeams,
			const std::vector<SSwitchers> &vSwitchers,
			const CCharacterCore &StartPartner,
			int PartnerTeam,
			bool StartsFrozenOrHitFreeze,
			int MaxTicks,
			bool NoWeakHookAndBounce)
		{
			SCoopPartnerSim Res;
			CWorldCore World;
			CTeamsCore LocalTeams = pTeams ? *pTeams : CTeamsCore();
			CCharacterCore Sim = StartPartner;
			SetupSimCore(Sim, World, pCollision, &LocalTeams, vSwitchers, 1);
			Sim.m_Input = {};
			Sim.SetHookedPlayer(-1);
			if(Sim.m_HookState != HOOK_IDLE)
			{
				Sim.m_HookState = HOOK_IDLE;
				Sim.m_HookPos = Sim.m_Pos;
			}

			Res.m_StartedInHazard = IsHazardPos(pCollision, vSwitchers, PartnerTeam, Sim.m_Pos);
			bool CurrentlyFrozen = StartsFrozenOrHitFreeze || Res.m_StartedInHazard;
			bool InStartHazard = Res.m_StartedInHazard;
			int CurCleanRun = 0;

			for(int t = 1; t <= MaxTicks; ++t)
			{
				const vec2 Prev = Sim.m_Pos;
				Sim.m_Input = {};
				Sim.Tick(true, !NoWeakHookAndBounce);
				if(NoWeakHookAndBounce)
					Sim.TickDeferred();
				Sim.Move();
				Sim.Quantize();

				const bool StepHazard = IsHazardStep(pCollision, vSwitchers, PartnerTeam, Prev, Sim.m_Pos);
				const bool PosHazard = IsHazardPos(pCollision, vSwitchers, PartnerTeam, Sim.m_Pos);
				if(StepHazard || PosHazard)
					CurrentlyFrozen = true;

				if(InStartHazard)
				{
					if(!StepHazard && !PosHazard)
					{
						InStartHazard = false;
						Res.m_EscapedStartHazard = true;
						Res.m_EscapeTick = t;
						Res.m_SafeTicks++;
						CurCleanRun = 1;
						Res.m_CleanRunAfterEscape = std::max(Res.m_CleanRunAfterEscape, CurCleanRun);
					}
				}
				else
				{
					if(StepHazard || PosHazard)
					{
						if(Res.m_FirstNewHazardTick == 0)
							Res.m_FirstNewHazardTick = t;
						CurCleanRun = 0;
					}
					else
					{
						Res.m_SafeTicks++;
						CurCleanRun++;
						Res.m_CleanRunAfterEscape = std::max(Res.m_CleanRunAfterEscape, CurCleanRun);
					}
				}
				(void)CurrentlyFrozen;
			}

			Res.m_EndPos = Sim.m_Pos;
			Res.m_EndSafe = !IsHazardPos(pCollision, vSwitchers, PartnerTeam, Sim.m_Pos);
			return Res;
		}

		bool IsHammerRescueImprovement(const SCoopPartnerSim &HammerSim, const SCoopPartnerSim &BaseSim, bool PartnerStartedInHazard, bool PartnerCurrentlyFrozen)
		{
			const bool HammerClean = HammerSim.m_EndSafe &&
				(PartnerStartedInHazard ? (HammerSim.m_EscapedStartHazard && HammerSim.m_FirstNewHazardTick == 0) : (HammerSim.m_FirstNewHazardTick == 0));

			if(HammerClean)
			{
				// Even if Partner started frozen inside freeze or safe on floor, a trajectory that escapes and stays safe for the entire window is good,
				// UNLESS Baseline ALSO already escaped safely without touching freeze AND isn't even frozen anymore.
				if(!PartnerCurrentlyFrozen && !PartnerStartedInHazard && BaseSim.m_FirstNewHazardTick == 0 && BaseSim.m_EndSafe)
					return false;
				return true;
			}

			// Do NOT slam Partner into freeze earlier or ruin an already-safe Baseline!
			const bool BaseClean = BaseSim.m_EndSafe &&
				(PartnerStartedInHazard ? (BaseSim.m_EscapedStartHazard && BaseSim.m_FirstNewHazardTick == 0) : (BaseSim.m_FirstNewHazardTick == 0));
			if(BaseClean)
				return false;

			// If Partner started in hazard and Hammer at least launches them onto safe ground at end while Base stays trapped:
			if(PartnerStartedInHazard && HammerSim.m_EscapedStartHazard && HammerSim.m_EndSafe && !BaseSim.m_EndSafe)
				return true;

			// Or strictly avoid imminent freeze much longer (>= 6 extra safe ticks and no immediate <= 4 tick freeze)
			if(!PartnerStartedInHazard && HammerSim.m_SafeTicks >= BaseSim.m_SafeTicks + 6 &&
				(HammerSim.m_FirstNewHazardTick == 0 || HammerSim.m_FirstNewHazardTick > 8) &&
				HammerSim.m_EndSafe)
			{
				return true;
			}

			return false;
		}
	}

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
		SCoopAledPlan *pOutPlan)
	{
		if(!pCollision || !pOutPlan)
			return false;
		*pOutPlan = SCoopAledPlan{};

		const int SelfId = SelfCore.m_Id >= 0 ? SelfCore.m_Id : 0;
		const int PartnerId = (PartnerCore.m_Id >= 0 && PartnerCore.m_Id != SelfId) ? PartnerCore.m_Id : (SelfId == 0 ? 1 : 0);
		const int SelfTeam = pTeams ? pTeams->Team(SelfId) : 0;
		const int PartnerTeam = pTeams ? pTeams->Team(PartnerId) : 0;

		if(SelfCore.m_DeepFrozen || PartnerCore.m_DeepFrozen || IsHazardPos(pCollision, vSwitchers, SelfTeam, SelfCore.m_Pos))
			return false;

		const float Dist = distance(SelfCore.m_Pos, PartnerCore.m_Pos);
		if(Dist > 380.0f)
			return false;

		const SCoopPartnerSim BaseSim = SimPartnerTrajectory(
			pCollision, pTeams, vSwitchers, PartnerCore, PartnerTeam, PartnerCurrentlyFrozen, 22, NoWeakHookAndBounce);

		bool PartnerImminentDanger = false;
		if(!PartnerCurrentlyFrozen && !BaseSim.m_StartedInHazard)
		{
			if(BaseSim.m_FirstNewHazardTick > 0 && BaseSim.m_FirstNewHazardTick <= 5)
				PartnerImminentDanger = true;
			else
			{
				const vec2 FuturePos = PartnerCore.m_Pos + PartnerCore.m_Vel * 1.5f;
				vec2 SolidHit(0.0f, 0.0f);
				if(IsHazardStep(pCollision, vSwitchers, PartnerTeam, PartnerCore.m_Pos, FuturePos) &&
					pCollision->IntersectLine(PartnerCore.m_Pos, FuturePos, &SolidHit, nullptr) == 0)
				{
					PartnerImminentDanger = true;
				}
				else if(PartnerCore.m_Vel.y >= 0.0f)
				{
					const vec2 DownCheck = PartnerCore.m_Pos + vec2(0.0f, 26.0f);
					if(IsHazardStep(pCollision, vSwitchers, PartnerTeam, PartnerCore.m_Pos, DownCheck) &&
						pCollision->IntersectLine(PartnerCore.m_Pos, DownCheck, &SolidHit, nullptr) == 0)
					{
						PartnerImminentDanger = true;
					}
				}
			}
		}

		const bool ShouldAssist = PartnerCurrentlyFrozen || BaseSim.m_StartedInHazard || PartnerImminentDanger || ForceTrigger;
		if(!ShouldAssist)
			return false;

		// 1. Evaluate Hammer NOW (exact DDNet HitCircle + post-hammer trajectory check)
		if(!SelfCore.m_HammerHitDisabled && SelfHammerCooldown <= 0)
		{
			int AimTx = 0, AimTy = 0;
			if(TryComputeHammerAim(SelfCore.m_Pos, PartnerCore.m_Pos, &AimTx, &AimTy))
			{
				CCharacterCore AfterHit = PartnerCore;
				AfterHit.m_Vel = ComputeServerHammerVel(PartnerCore, SelfCore.m_Pos, SelfCore.m_Tuning.m_HammerStrength);
				const SCoopPartnerSim HammerNowSim = SimPartnerTrajectory(
					pCollision, pTeams, vSwitchers, AfterHit, PartnerTeam, BaseSim.m_StartedInHazard, 22, NoWeakHookAndBounce);

				if(IsHammerRescueImprovement(HammerNowSim, BaseSim, BaseSim.m_StartedInHazard, PartnerCurrentlyFrozen) ||
					(ForceTrigger && HammerNowSim.m_FirstNewHazardTick == 0 && HammerNowSim.m_EndSafe))
				{
					pOutPlan->m_Action = COOP_ALED_HAMMER_NOW;
					pOutPlan->m_TargetX = AimTx;
					pOutPlan->m_TargetY = AimTy;
					pOutPlan->m_FireHammer = true;
					return true;
				}
			}
		}

		// 2. If close enough to reposition into a safe hammer side/range within 1..4 ticks (without hitting Partner into freeze),
		// prefer stepping/jumping to the safe angle before giving up or hooking.
		if(!SelfCore.m_HammerHitDisabled && Dist <= 120.0f)
		{
			struct SRepositionCandidate
			{
				int m_Dir;
				int m_Jump;
			};
			const SRepositionCandidate aCand[5] = {
				{-1, 0}, {1, 0}, {-1, 1}, {1, 1}, {0, 1},
			};

			int BestScore = -1;
			int BestDir = 0;
			int BestJump = 0;
			int BestTx = 0;
			int BestTy = -200;

			for(const SRepositionCandidate &C : aCand)
			{
				CWorldCore World;
				CTeamsCore LocalTeams = pTeams ? *pTeams : CTeamsCore();
				CCharacterCore SimSelf = SelfCore;
				CCharacterCore SimPartner = PartnerCore;
				SetupSimCore(SimSelf, World, pCollision, &LocalTeams, vSwitchers, SelfId);
				// Keep Partner independent if not hooked, same collision/world
				SimPartner.m_Id = PartnerId;
				SimPartner.SetAntiPingInterfereCallback([](int, bool) {});
				SimPartner.SetCoreWorld(&World, pCollision, &LocalTeams);
				World.m_apCharacters[PartnerId] = &SimPartner;

				bool SelfSafe = true;
				for(int Step = 1; Step <= 4; ++Step)
				{
					const vec2 PrevSelf = SimSelf.m_Pos;
					SimSelf.m_Input = {};
					SimSelf.m_Input.m_Direction = C.m_Dir;
					SimSelf.m_Input.m_Jump = (Step <= 2) ? C.m_Jump : 0;
					SimPartner.m_Input = {};

					SimSelf.Tick(true, !NoWeakHookAndBounce);
					SimPartner.Tick(true, !NoWeakHookAndBounce);
					if(NoWeakHookAndBounce)
					{
						SimSelf.TickDeferred();
						SimPartner.TickDeferred();
					}
					SimSelf.Move();
					SimPartner.Move();
					SimSelf.Quantize();
					SimPartner.Quantize();

					if(IsHazardStep(pCollision, vSwitchers, SelfTeam, PrevSelf, SimSelf.m_Pos))
					{
						SelfSafe = false;
						break;
					}

					if(Step < SelfHammerCooldown)
						continue;

					int AimTx = 0, AimTy = 0;
					if(!TryComputeHammerAim(SimSelf.m_Pos, SimPartner.m_Pos, &AimTx, &AimTy))
						continue;

					// Verify Self remains safe briefly after reaching hammer spot
					if(SimulatePathEx(pCollision, &LocalTeams, vSwitchers, SimSelf, 0, 0, 0, 0, 0, 0, 8, false, vec2(0.0f, 0.0f), NoWeakHookAndBounce) > 0)
						continue;

					CCharacterCore AfterHit = SimPartner;
					AfterHit.m_Vel = ComputeServerHammerVel(SimPartner, SimSelf.m_Pos, SimSelf.m_Tuning.m_HammerStrength);
					const bool PartnerAtHazardNow = IsHazardPos(pCollision, vSwitchers, PartnerTeam, SimPartner.m_Pos);
					const SCoopPartnerSim FutureHammerSim = SimPartnerTrajectory(
						pCollision, pTeams, vSwitchers, AfterHit, PartnerTeam, PartnerAtHazardNow, 20, NoWeakHookAndBounce);

					if(IsHammerRescueImprovement(FutureHammerSim, BaseSim, BaseSim.m_StartedInHazard, PartnerCurrentlyFrozen) && SelfSafe)
					{
						const int CleanBonus = (FutureHammerSim.m_FirstNewHazardTick == 0 && FutureHammerSim.m_EndSafe) ? 1000 : 0;
						const int Score = CleanBonus + FutureHammerSim.m_SafeTicks * 10 - Step * 15;
						if(Score > BestScore)
						{
							BestScore = Score;
							BestDir = C.m_Dir;
							BestJump = C.m_Jump;
							BestTx = AimTx;
							BestTy = AimTy;
						}
						break;
					}
				}
			}

			if(BestScore > 0)
			{
				pOutPlan->m_Action = COOP_ALED_REPOSITION_FOR_HAMMER;
				pOutPlan->m_Direction = BestDir;
				pOutPlan->m_Jump = BestJump;
				pOutPlan->m_TargetX = BestTx;
				pOutPlan->m_TargetY = BestTy;
				return true;
			}
		}

		// 3. Simulated 2-tee Hook Rescue (works even OVER freeze pits as long as solid walls don't block hook!)
		if(AllowHookRescue && Dist <= SelfCore.m_Tuning.m_HookLength)
		{
			const bool BaseNeedsHook = BaseSim.m_StartedInHazard || !BaseSim.m_EndSafe || BaseSim.m_FirstNewHazardTick > 0;
			if(BaseNeedsHook || ForceTrigger)
			{
				// Check solid line-of-sight only (hooks fly across freeze tiles!)
				if(pCollision->IntersectLine(SelfCore.m_Pos, PartnerCore.m_Pos, nullptr, nullptr) == 0)
				{
					const vec2 LeadPos = PartnerCore.m_Pos + PartnerCore.m_Vel * std::clamp(Dist / 80.0f, 0.0f, 3.5f);
					const vec2 HookCandidates[2] = {LeadPos, PartnerCore.m_Pos};

					struct SHookManeuver
					{
						int m_Dir;
						int m_Jump;
					};
					const SHookManeuver aMoves[6] = {
						{(SelfCore.m_Pos.x >= PartnerCore.m_Pos.x) ? 1 : -1, 0},
						{(SelfCore.m_Pos.x >= PartnerCore.m_Pos.x) ? 1 : -1, 1},
						{0, 0},
						{0, 1},
						{(SelfCore.m_Pos.x >= PartnerCore.m_Pos.x) ? -1 : 1, 0},
						{(SelfCore.m_Pos.x >= PartnerCore.m_Pos.x) ? -1 : 1, 1},
					};

					int BestHookScore = -100000;
					int BestDir = 0;
					int BestJump = 0;
					int BestHookInput = 1;
					int BestTx = 0;
					int BestTy = 0;

					for(const vec2 &AimTarget : HookCandidates)
					{
						const vec2 AimRaw = AimTarget - SelfCore.m_Pos;
						const vec2 AimDir = length(AimRaw) > 0.001f ? normalize(AimRaw) : vec2(0.0f, -1.0f);
						const int Tx = round_to_int(AimDir.x * 250.0f);
						const int Ty = round_to_int(AimDir.y * 250.0f);

						for(const SHookManeuver &M : aMoves)
						{
							CWorldCore World;
							CTeamsCore LocalTeams = pTeams ? *pTeams : CTeamsCore();
							CCharacterCore SimSelf = SelfCore;
							CCharacterCore SimPartner = PartnerCore;
							SetupSimCore(SimSelf, World, pCollision, &LocalTeams, vSwitchers, SelfId);
							SimPartner.m_Id = PartnerId;
							SimPartner.SetAntiPingInterfereCallback([](int, bool) {});
							SimPartner.SetCoreWorld(&World, pCollision, &LocalTeams);
							World.m_apCharacters[PartnerId] = &SimPartner;

							bool SelfSafe = true;
							bool LatchedPartner = (SimSelf.HookedPlayer() == PartnerId);
							bool ReleasedOnceSafe = false;
							int PartnerSafeTicks = 0;
							bool PartnerEscaped = !BaseSim.m_StartedInHazard;
							const bool NeedRetractFirst = (SimSelf.m_HookState != HOOK_IDLE && SimSelf.HookedPlayer() != PartnerId);
							const int FirstTickHook = NeedRetractFirst ? 0 : 1;

							for(int t = 1; t <= 22; ++t)
							{
								const vec2 PrevSelf = SimSelf.m_Pos;
								const vec2 PrevPartner = SimPartner.m_Pos;

								SimSelf.m_Input = {};
								SimSelf.m_Input.m_Direction = M.m_Dir;
								SimSelf.m_Input.m_Jump = (t <= 3) ? M.m_Jump : 0;
								SimSelf.m_Input.m_TargetX = Tx;
								SimSelf.m_Input.m_TargetY = Ty;
								if(t == 1)
									SimSelf.m_Input.m_Hook = FirstTickHook;
								else
									SimSelf.m_Input.m_Hook = ReleasedOnceSafe ? 0 : 1;

								SimPartner.m_Input = {};

								SimSelf.Tick(true, !NoWeakHookAndBounce);
								SimPartner.Tick(true, !NoWeakHookAndBounce);
								if(NoWeakHookAndBounce)
								{
									SimSelf.TickDeferred();
									SimPartner.TickDeferred();
								}
								SimSelf.Move();
								SimPartner.Move();
								SimSelf.Quantize();
								SimPartner.Quantize();

								if(SimSelf.HookedPlayer() == PartnerId)
									LatchedPartner = true;

								if(IsHazardStep(pCollision, vSwitchers, SelfTeam, PrevSelf, SimSelf.m_Pos))
								{
									SelfSafe = false;
									break;
								}

								const bool PStepHaz = IsHazardStep(pCollision, vSwitchers, PartnerTeam, PrevPartner, SimPartner.m_Pos);
								const bool PPosHaz = IsHazardPos(pCollision, vSwitchers, PartnerTeam, SimPartner.m_Pos);
								if(!PStepHaz && !PPosHaz)
								{
									PartnerSafeTicks++;
									PartnerEscaped = true;
									// Release if partner is now close/safe and moving safely toward us rather than yanking past us
									if(LatchedPartner && distance(SimSelf.m_Pos, SimPartner.m_Pos) <= 56.0f &&
										length(SimPartner.m_Vel) < 8.5f)
									{
										ReleasedOnceSafe = true;
									}
								}
							}

							if(!SelfSafe || !LatchedPartner)
								continue;

							const bool PartnerEndSafe = !IsHazardPos(pCollision, vSwitchers, PartnerTeam, SimPartner.m_Pos);
							if(!PartnerEndSafe && PartnerSafeTicks <= BaseSim.m_SafeTicks + 2)
								continue;

							const int Score =
								(PartnerEndSafe ? 2000 : 0) +
								(PartnerEscaped ? 500 : 0) +
								PartnerSafeTicks * 20 -
								(int)std::abs(M.m_Jump) * 5;

							if(Score > BestHookScore)
							{
								BestHookScore = Score;
								BestDir = M.m_Dir;
								BestJump = M.m_Jump;
								BestHookInput = FirstTickHook;
								BestTx = Tx;
								BestTy = Ty;
							}
						}
					}

					if(BestHookScore > 0)
					{
						pOutPlan->m_Action = COOP_ALED_HOOK_RESCUE;
						pOutPlan->m_Direction = BestDir;
						pOutPlan->m_Jump = BestJump;
						pOutPlan->m_Hook = BestHookInput;
						pOutPlan->m_TargetX = BestTx;
						pOutPlan->m_TargetY = BestTy;
						return true;
					}
				}
			}
		}

		return false;
	}

	bool PlanInstantKillHammer(
		CCollision *pCollision,
		const CTeamsCore *pTeams,
		const std::vector<SSwitchers> &vSwitchers,
		const CCharacterCore &SelfCore,
		const CCharacterCore &EnemyCore,
		bool EnemyCurrentlyFrozen,
		bool NoWeakHookAndBounce,
		int *pOutTargetX,
		int *pOutTargetY)
	{
		if(!pCollision || !pOutTargetX || !pOutTargetY)
			return false;
		if(EnemyCurrentlyFrozen || SelfCore.m_HammerHitDisabled || SelfCore.m_DeepFrozen || EnemyCore.m_DeepFrozen)
			return false;

		const int SelfId = SelfCore.m_Id >= 0 ? SelfCore.m_Id : 0;
		const int EnemyId = (EnemyCore.m_Id >= 0 && EnemyCore.m_Id != SelfId) ? EnemyCore.m_Id : (SelfId == 0 ? 1 : 0);
		const int SelfTeam = pTeams ? pTeams->Team(SelfId) : 0;
		const int EnemyTeam = pTeams ? pTeams->Team(EnemyId) : 0;

		if(IsHazardPos(pCollision, vSwitchers, SelfTeam, SelfCore.m_Pos) ||
			IsHazardPos(pCollision, vSwitchers, EnemyTeam, EnemyCore.m_Pos))
		{
			return false;
		}
		if(distance(SelfCore.m_Pos, EnemyCore.m_Pos) > 62.5f)
			return false;

		int AimTx = 0, AimTy = 0;
		if(!TryComputeHammerAim(SelfCore.m_Pos, EnemyCore.m_Pos, &AimTx, &AimTy))
			return false;

		CCharacterCore AfterHit = EnemyCore;
		AfterHit.m_Vel = ComputeServerHammerVel(EnemyCore, SelfCore.m_Pos, SelfCore.m_Tuning.m_HammerStrength);

		// Check both neutral enemy air drift AND counter-strafe back toward Self to ensure inescapable freeze throw
		const int CounterDir = (SelfCore.m_Pos.x < EnemyCore.m_Pos.x) ? -1 : 1;
		for(int EDir : {0, CounterDir})
		{
			CWorldCore World;
			CTeamsCore LocalTeams = pTeams ? *pTeams : CTeamsCore();
			CCharacterCore Sim = AfterHit;
			SetupSimCore(Sim, World, pCollision, &LocalTeams, vSwitchers, 1);
			Sim.SetHookedPlayer(-1);
			Sim.m_HookState = HOOK_IDLE;
			Sim.m_HookPos = Sim.m_Pos;

			bool HitFreeze = false;
			for(int t = 1; t <= 15; ++t)
			{
				const vec2 Prev = Sim.m_Pos;
				Sim.m_Input = {};
				Sim.m_Input.m_Direction = EDir;
				Sim.Tick(true, !NoWeakHookAndBounce);
				if(NoWeakHookAndBounce)
					Sim.TickDeferred();
				Sim.Move();
				Sim.Quantize();
				if(IsHazardStep(pCollision, vSwitchers, EnemyTeam, Prev, Sim.m_Pos) ||
					IsHazardPos(pCollision, vSwitchers, EnemyTeam, Sim.m_Pos))
				{
					HitFreeze = true;
					break;
				}
			}
			if(!HitFreeze)
				return false;
		}

		// Ensure Self isn't walking off into freeze while swinging
		CTeamsCore LocalTeams = pTeams ? *pTeams : CTeamsCore();
		if(SimulatePathEx(pCollision, &LocalTeams, vSwitchers, SelfCore, 0, 0, 0, 0, 0, 0, 8, false, vec2(0.0f, 0.0f), NoWeakHookAndBounce) > 0)
			return false;

		*pOutTargetX = AimTx;
		*pOutTargetY = AimTy;
		return true;
	}

	bool ShouldReleaseHookOnFrozenEnemy(
		CCollision *pCollision,
		const CTeamsCore *pTeams,
		const std::vector<SSwitchers> &vSwitchers,
		const CCharacterCore &SelfCore,
		const CCharacterCore &EnemyCore,
		bool EnemyCurrentlyFrozen,
		int SelfDir,
		bool NoWeakHookAndBounce)
	{
		if(!pCollision || !EnemyCurrentlyFrozen)
			return false;
		const int SelfId = SelfCore.m_Id >= 0 ? SelfCore.m_Id : 0;
		const int EnemyId = (EnemyCore.m_Id >= 0 && EnemyCore.m_Id != SelfId) ? EnemyCore.m_Id : (SelfId == 0 ? 1 : 0);
		if(SelfCore.m_HookState != HOOK_GRABBED || SelfCore.HookedPlayer() != EnemyId)
			return false;

		const int EnemyTeam = pTeams ? pTeams->Team(EnemyId) : 0;

		auto SimPullEndSafe = [&](int HookHeld) -> bool {
			CWorldCore World;
			CTeamsCore LocalTeams = pTeams ? *pTeams : CTeamsCore();
			CCharacterCore S = SelfCore;
			CCharacterCore E = EnemyCore;
			SetupSimCore(S, World, pCollision, &LocalTeams, vSwitchers, SelfId);
			E.m_Id = EnemyId;
			E.SetAntiPingInterfereCallback([](int, bool) {});
			E.SetCoreWorld(&World, pCollision, &LocalTeams);
			World.m_apCharacters[EnemyId] = &E;
			if(!HookHeld)
			{
				S.SetHookedPlayer(-1);
				S.m_HookState = HOOK_RETRACTED;
			}
			for(int t = 1; t <= 16; ++t)
			{
				S.m_Input = {};
				S.m_Input.m_Direction = SelfDir;
				S.m_Input.m_Hook = HookHeld;
				E.m_Input = {};
				S.Tick(true, !NoWeakHookAndBounce);
				E.Tick(true, !NoWeakHookAndBounce);
				if(NoWeakHookAndBounce)
				{
					S.TickDeferred();
					E.TickDeferred();
				}
				S.Move();
				E.Move();
				S.Quantize();
				E.Quantize();
			}
			return !IsHazardPos(pCollision, vSwitchers, EnemyTeam, E.m_Pos);
		};

		const bool DropSafe = SimPullEndSafe(0);
		const bool HoldSafe = SimPullEndSafe(1);
		// If dropping keeps enemy sealed in freeze (!DropSafe) while holding pulls them onto dry ground (HoldSafe), release!
		return !DropSafe && HoldSafe;
	}

	bool ShouldSuppressUnfreezeHammer(
		CCollision *pCollision,
		const CTeamsCore *pTeams,
		const std::vector<SSwitchers> &vSwitchers,
		const CCharacterCore &SelfCore,
		const CCharacterCore &EnemyCore,
		bool EnemyCurrentlyFrozen,
		int AimTargetX,
		int AimTargetY,
		bool NoWeakHookAndBounce)
	{
		if(!pCollision || !EnemyCurrentlyFrozen || EnemyCore.m_DeepFrozen)
			return false;
		const int SelfId = SelfCore.m_Id >= 0 ? SelfCore.m_Id : 0;
		const int EnemyId = (EnemyCore.m_Id >= 0 && EnemyCore.m_Id != SelfId) ? EnemyCore.m_Id : (SelfId == 0 ? 1 : 0);
		const int EnemyTeam = pTeams ? pTeams->Team(EnemyId) : 0;

		const vec2 RawAim((float)AimTargetX, (float)AimTargetY);
		const vec2 QDir = length(RawAim) > 0.001f ? normalize(RawAim) : vec2(0.0f, -1.0f);
		const vec2 ProjStartPos = SelfCore.m_Pos + QDir * (CCharacterCore::PhysicalSize() * 0.75f);
		if(distance(ProjStartPos, EnemyCore.m_Pos) >= 42.0f)
			return false;

		// Simulate server hammer hit + unfreeze; suppress if enemy can air-strafe either way onto dry ground!
		for(int EscapeDir : {-1, 1})
		{
			CWorldCore World;
			CTeamsCore LocalTeams = pTeams ? *pTeams : CTeamsCore();
			CCharacterCore Sim = EnemyCore;
			Sim.m_Vel = ComputeServerHammerVel(EnemyCore, SelfCore.m_Pos, SelfCore.m_Tuning.m_HammerStrength);
			SetupSimCore(Sim, World, pCollision, &LocalTeams, vSwitchers, 1);
			Sim.SetHookedPlayer(-1);
			Sim.m_HookState = HOOK_IDLE;
			Sim.m_HookPos = Sim.m_Pos;
			bool TouchedHazard = false;
			for(int t = 1; t <= 16; ++t)
			{
				const vec2 Prev = Sim.m_Pos;
				Sim.m_Input = {};
				Sim.m_Input.m_Direction = EscapeDir;
				Sim.Tick(true, !NoWeakHookAndBounce);
				if(NoWeakHookAndBounce)
					Sim.TickDeferred();
				Sim.Move();
				Sim.Quantize();
				if(t >= 2 && (IsHazardStep(pCollision, vSwitchers, EnemyTeam, Prev, Sim.m_Pos) ||
					   IsHazardPos(pCollision, vSwitchers, EnemyTeam, Sim.m_Pos)))
				{
					TouchedHazard = true;
					break;
				}
			}
			if(!TouchedHazard)
				return true;
		}
		return false;
	}
}
